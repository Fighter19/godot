/**************************************************************************/
/*  rasterizer_psp.cpp                                                    */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "rasterizer_psp.h"

#include "rasterizer_canvas_psp.h"
#include "texture_storage_psp.h"

#include "core/config/project_settings.h"
#include "servers/display/display_server.h"

#include <pspgu.h>

/* MATERIALS */

MaterialStoragePSP *MaterialStoragePSP::psp_singleton = nullptr;

GuContext::BlendMode MaterialStoragePSP::get_blend_mode(RID p_material) const {
	if (p_material.is_null()) {
		return GuContext::BLEND_MIX;
	}
	const RID *shader = material_shader.getptr(p_material);
	const GuContext::BlendMode *blend = shader ? shader_blend.getptr(*shader) : nullptr;
	return blend ? *blend : GuContext::BLEND_MIX;
}

void MaterialStoragePSP::shader_set_code(RID p_shader, const String &p_code) {
	// Compiling to GLSL for nothing would take seconds.
	GuContext::BlendMode blend = GuContext::BLEND_MIX;
	const int from = p_code.find("render_mode");
	if (from != -1) {
		const String modes = p_code.substr(from, p_code.find_char(';', from) - from);
		if (modes.contains("blend_add")) {
			blend = GuContext::BLEND_ADD;
		} else if (modes.contains("blend_sub")) {
			blend = GuContext::BLEND_SUB;
		} else if (modes.contains("blend_mul")) {
			blend = GuContext::BLEND_MUL;
		} else if (modes.contains("blend_premul_alpha")) {
			blend = GuContext::BLEND_PREMULT_ALPHA;
		} else if (modes.contains("blend_disabled")) {
			blend = GuContext::BLEND_DISABLED;
		}
	}
	shader_blend[p_shader] = blend;
	shader_code[p_shader] = p_code;
}

String MaterialStoragePSP::shader_get_code(RID p_shader) const {
	const String *code = shader_code.getptr(p_shader);
	return code ? *code : String();
}

void MaterialStoragePSP::shader_free(RID p_rid) {
	shader_blend.erase(p_rid);
	shader_code.erase(p_rid);
	MaterialStorage::shader_free(p_rid);
}

void MaterialStoragePSP::material_set_shader(RID p_material, RID p_shader) {
	material_shader[p_material] = p_shader;
	MaterialStorage::material_set_shader(p_material, p_shader);
}

void MaterialStoragePSP::material_free(RID p_rid) {
	material_shader.erase(p_rid);
	MaterialStorage::material_free(p_rid);
}

/* MESHES */

MeshStoragePSP *MeshStoragePSP::psp_singleton = nullptr;

void MeshStoragePSP::_update_region(Vector<uint8_t> &r_data, int p_offset, const Vector<uint8_t> &p_data) {
	ERR_FAIL_COND(p_offset < 0 || p_offset + p_data.size() > r_data.size());
	memcpy(r_data.ptrw() + p_offset, p_data.ptr(), p_data.size());
}

void MeshStoragePSP::mesh_free(RID p_rid) {
	custom_aabbs.erase(p_rid);
	MeshStorage::mesh_free(p_rid);
}

void MeshStoragePSP::mesh_surface_update_vertex_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	RendererDummy::DummyMesh *mesh = get_mesh(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_INDEX(p_surface, mesh->surfaces.size());
	_update_region(mesh->surfaces.write[p_surface].vertex_data, p_offset, p_data);
}

void MeshStoragePSP::mesh_surface_update_attribute_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	RendererDummy::DummyMesh *mesh = get_mesh(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_INDEX(p_surface, mesh->surfaces.size());
	_update_region(mesh->surfaces.write[p_surface].attribute_data, p_offset, p_data);
}

void MeshStoragePSP::mesh_set_custom_aabb(RID p_mesh, const AABB &p_aabb) {
	if (p_aabb == AABB()) {
		custom_aabbs.erase(p_mesh);
	} else {
		custom_aabbs[p_mesh] = p_aabb;
	}
}

AABB MeshStoragePSP::mesh_get_custom_aabb(RID p_mesh) const {
	const AABB *aabb = custom_aabbs.getptr(p_mesh);
	return aabb ? *aabb : AABB();
}

AABB MeshStoragePSP::mesh_get_aabb(RID p_mesh, RID p_skeleton) {
	const AABB *custom = custom_aabbs.getptr(p_mesh);
	if (custom) {
		return *custom;
	}
	const RendererDummy::DummyMesh *mesh = get_mesh(p_mesh);
	AABB aabb;
	if (mesh) {
		for (int i = 0; i < mesh->surfaces.size(); i++) {
			if (i == 0) {
				aabb = mesh->surfaces[i].aabb;
			} else {
				aabb.merge_with(mesh->surfaces[i].aabb);
			}
		}
	}
	return aabb;
}

void MeshStoragePSP::_multimesh_allocate_data(RID p_multimesh, int p_instances, RSE::MultimeshTransformFormat p_transform_format, bool p_use_colors, bool p_use_custom_data, bool p_use_indirect) {
	MultiMesh *mm = multimeshes.get_or_null(p_multimesh);
	ERR_FAIL_NULL(mm);
	mm->instances = p_instances;
	mm->format = p_transform_format;
	mm->use_colors = p_use_colors;
	mm->use_custom_data = p_use_custom_data;
	mm->color_offset = p_transform_format == RSE::MULTIMESH_TRANSFORM_2D ? 8 : 12;
	mm->custom_offset = mm->color_offset + (p_use_colors ? 4 : 0);
	mm->stride = mm->custom_offset + (p_use_custom_data ? 4 : 0);
	mm->buffer.resize(p_instances * mm->stride);
	if (!mm->buffer.is_empty()) {
		memset(mm->buffer.ptr(), 0, mm->buffer.size() * sizeof(float));
	}
	mm->aabb_dirty = true;
}

int MeshStoragePSP::_multimesh_get_instance_count(RID p_multimesh) const {
	const MultiMesh *mm = multimeshes.get_or_null(p_multimesh);
	return mm ? mm->instances : 0;
}

void MeshStoragePSP::_multimesh_set_mesh(RID p_multimesh, RID p_mesh) {
	MultiMesh *mm = multimeshes.get_or_null(p_multimesh);
	ERR_FAIL_NULL(mm);
	mm->mesh = p_mesh;
	mm->aabb_dirty = true;
}

#define MULTIMESH_ELEMENT(m_ret)                                   \
	MultiMesh *mm = multimeshes.get_or_null(p_multimesh);          \
	ERR_FAIL_NULL_V(mm, m_ret);                                    \
	ERR_FAIL_INDEX_V(p_index, mm->instances, m_ret);               \
	float *data = mm->buffer.ptr() + p_index * mm->stride;

void MeshStoragePSP::_multimesh_instance_set_transform(RID p_multimesh, int p_index, const Transform3D &p_transform) {
	MULTIMESH_ELEMENT();
	ERR_FAIL_COND(mm->format != RSE::MULTIMESH_TRANSFORM_3D);
	for (int row = 0; row < 3; row++) {
		data[row * 4 + 0] = p_transform.basis.rows[row][0];
		data[row * 4 + 1] = p_transform.basis.rows[row][1];
		data[row * 4 + 2] = p_transform.basis.rows[row][2];
		data[row * 4 + 3] = p_transform.origin[row];
	}
	mm->aabb_dirty = true;
}

void MeshStoragePSP::_multimesh_instance_set_transform_2d(RID p_multimesh, int p_index, const Transform2D &p_transform) {
	MULTIMESH_ELEMENT();
	ERR_FAIL_COND(mm->format != RSE::MULTIMESH_TRANSFORM_2D);
	data[0] = p_transform.columns[0][0];
	data[1] = p_transform.columns[1][0];
	data[2] = 0;
	data[3] = p_transform.columns[2][0];
	data[4] = p_transform.columns[0][1];
	data[5] = p_transform.columns[1][1];
	data[6] = 0;
	data[7] = p_transform.columns[2][1];
	mm->aabb_dirty = true;
}

void MeshStoragePSP::_multimesh_instance_set_color(RID p_multimesh, int p_index, const Color &p_color) {
	MULTIMESH_ELEMENT();
	ERR_FAIL_COND(!mm->use_colors);
	for (int i = 0; i < 4; i++) {
		data[mm->color_offset + i] = p_color[i];
	}
}

void MeshStoragePSP::_multimesh_instance_set_custom_data(RID p_multimesh, int p_index, const Color &p_color) {
	MULTIMESH_ELEMENT();
	ERR_FAIL_COND(!mm->use_custom_data);
	for (int i = 0; i < 4; i++) {
		data[mm->custom_offset + i] = p_color[i];
	}
}

void MeshStoragePSP::_multimesh_set_custom_aabb(RID p_multimesh, const AABB &p_aabb) {
	MultiMesh *mm = multimeshes.get_or_null(p_multimesh);
	ERR_FAIL_NULL(mm);
	mm->custom_aabb = p_aabb;
}

AABB MeshStoragePSP::_multimesh_get_custom_aabb(RID p_multimesh) const {
	const MultiMesh *mm = multimeshes.get_or_null(p_multimesh);
	return mm ? mm->custom_aabb : AABB();
}

RID MeshStoragePSP::_multimesh_get_mesh(RID p_multimesh) const {
	const MultiMesh *mm = multimeshes.get_or_null(p_multimesh);
	return mm ? mm->mesh : RID();
}

AABB MeshStoragePSP::_multimesh_get_aabb(RID p_multimesh) {
	MultiMesh *mm = multimeshes.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(mm, AABB());
	if (mm->custom_aabb != AABB()) {
		return mm->custom_aabb;
	}
	if (mm->aabb_dirty) {
		mm->aabb_dirty = false;
		const AABB mesh_aabb = mesh_get_aabb(mm->mesh);
		AABB total;
		const int count = mm->visible_instances >= 0 ? MIN(mm->visible_instances, mm->instances) : mm->instances;
		for (int i = 0; i < count; i++) {
			const float *d = mm->buffer.ptr() + i * mm->stride;
			Transform3D xform;
			if (mm->format == RSE::MULTIMESH_TRANSFORM_2D) {
				xform.basis.rows[0] = Vector3(d[0], d[1], 0);
				xform.basis.rows[1] = Vector3(d[4], d[5], 0);
				xform.origin = Vector3(d[3], d[7], 0);
			} else {
				xform = _multimesh_instance_get_transform(p_multimesh, i);
			}
			const AABB aabb = xform.xform(mesh_aabb);
			if (i == 0) {
				total = aabb;
			} else {
				total.merge_with(aabb);
			}
		}
		mm->aabb = total;
	}
	return mm->aabb;
}

Transform3D MeshStoragePSP::_multimesh_instance_get_transform(RID p_multimesh, int p_index) const {
	MULTIMESH_ELEMENT(Transform3D());
	ERR_FAIL_COND_V(mm->format != RSE::MULTIMESH_TRANSFORM_3D, Transform3D());
	Transform3D xform;
	for (int row = 0; row < 3; row++) {
		xform.basis.rows[row] = Vector3(data[row * 4 + 0], data[row * 4 + 1], data[row * 4 + 2]);
		xform.origin[row] = data[row * 4 + 3];
	}
	return xform;
}

Transform2D MeshStoragePSP::_multimesh_instance_get_transform_2d(RID p_multimesh, int p_index) const {
	MULTIMESH_ELEMENT(Transform2D());
	ERR_FAIL_COND_V(mm->format != RSE::MULTIMESH_TRANSFORM_2D, Transform2D());
	return Transform2D(data[0], data[4], data[1], data[5], data[3], data[7]);
}

Color MeshStoragePSP::_multimesh_instance_get_color(RID p_multimesh, int p_index) const {
	MULTIMESH_ELEMENT(Color());
	ERR_FAIL_COND_V(!mm->use_colors, Color());
	data += mm->color_offset;
	return Color(data[0], data[1], data[2], data[3]);
}

Color MeshStoragePSP::_multimesh_instance_get_custom_data(RID p_multimesh, int p_index) const {
	MULTIMESH_ELEMENT(Color());
	ERR_FAIL_COND_V(!mm->use_custom_data, Color());
	data += mm->custom_offset;
	return Color(data[0], data[1], data[2], data[3]);
}

void MeshStoragePSP::_multimesh_set_buffer(RID p_multimesh, const Vector<float> &p_buffer) {
	MultiMesh *mm = multimeshes.get_or_null(p_multimesh);
	ERR_FAIL_NULL(mm);
	ERR_FAIL_COND((uint32_t)p_buffer.size() != mm->buffer.size());
	if (!p_buffer.is_empty()) {
		memcpy(mm->buffer.ptr(), p_buffer.ptr(), p_buffer.size() * sizeof(float));
	}
	mm->aabb_dirty = true;
}

Vector<float> MeshStoragePSP::_multimesh_get_buffer(RID p_multimesh) const {
	const MultiMesh *mm = multimeshes.get_or_null(p_multimesh);
	ERR_FAIL_NULL_V(mm, Vector<float>());
	Vector<float> buffer;
	buffer.resize(mm->buffer.size());
	if (!buffer.is_empty()) {
		memcpy(buffer.ptrw(), mm->buffer.ptr(), buffer.size() * sizeof(float));
	}
	return buffer;
}

void MeshStoragePSP::_multimesh_set_visible_instances(RID p_multimesh, int p_visible) {
	MultiMesh *mm = multimeshes.get_or_null(p_multimesh);
	ERR_FAIL_NULL(mm);
	mm->visible_instances = p_visible;
	mm->aabb_dirty = true;
}

int MeshStoragePSP::_multimesh_get_visible_instances(RID p_multimesh) const {
	const MultiMesh *mm = multimeshes.get_or_null(p_multimesh);
	return mm ? mm->visible_instances : 0;
}

MeshStoragePSP::MultiMeshInterpolator *MeshStoragePSP::_multimesh_get_interpolator(RID p_multimesh) const {
	MultiMesh *mm = multimeshes.get_or_null(p_multimesh);
	return mm ? &mm->interpolator : nullptr;
}

/* UTILITIES */

RSE::InstanceType UtilitiesPSP::get_base_type(RID p_rid) const {
	if (MeshStoragePSP::get_singleton()->owns_psp_multimesh(p_rid)) {
		return RSE::INSTANCE_MULTIMESH;
	}
	return Utilities::get_base_type(p_rid);
}

bool UtilitiesPSP::free(RID p_rid) {
	if (TextureStoragePSP::get_singleton()->free_rid(p_rid)) {
		return true;
	}
	if (MeshStoragePSP::get_singleton()->owns_psp_multimesh(p_rid)) {
		MeshStoragePSP::get_singleton()->multimesh_free(p_rid);
		return true;
	}
	// The base class calls the virtual *_free() methods.
	return Utilities::free(p_rid);
}

uint64_t UtilitiesPSP::get_rendering_info(RSE::RenderingInfo p_info) {
	switch (p_info) {
		case RSE::RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME:
		case RSE::RENDERING_INFO_TOTAL_OBJECTS_IN_FRAME:
			return GuContext::get_singleton()->get_batches_drawn();
		case RSE::RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME:
			return GuContext::get_singleton()->get_vertices_drawn();
		case RSE::RENDERING_INFO_TEXTURE_MEM_USED:
		case RSE::RENDERING_INFO_VIDEO_MEM_USED:
			return TextureStoragePSP::get_singleton()->get_texture_memory();
		default:
			return 0;
	}
}

/* COMPOSITOR */

void RasterizerPSP::initialize() {
	const bool high_quality = GLOBAL_DEF_RST("rendering/psp/32_bit_framebuffer", true);
	gu.initialize(high_quality);
	gu.set_vsync(DisplayServer::get_singleton()->window_get_vsync_mode(DisplayServerEnums::MAIN_WINDOW_ID) != DisplayServerEnums::VSYNC_DISABLED);
	TextureStoragePSP::get_singleton()->set_force_16_bit(GLOBAL_DEF_RST("rendering/psp/16_bit_textures", false));
}

void RasterizerPSP::finalize() {
	gu.finalize();
}

void RasterizerPSP::begin_frame(double p_frame_step) {
	RasterizerDummy::begin_frame(p_frame_step);
	gu.begin_frame();
}

void RasterizerPSP::end_frame(bool p_present) {
	gu.end_frame(p_present);
}

void RasterizerPSP::blit_render_targets_to_screen(int p_screen, const RenderingServerTypes::BlitToScreen *p_render_targets, int p_amount) {
	TextureStoragePSP *storage = TextureStoragePSP::get_singleton();
	RasterizerCanvasPSP *canvas_psp = static_cast<RasterizerCanvasPSP *>(canvas);
	const Rect2i screen(0, 0, 480, 272);

	Rect2i covered;
	for (int i = 0; i < p_amount; i++) {
		const RenderingServerTypes::BlitToScreen &blit = p_render_targets[i];
		TextureStoragePSP::RenderTarget *rt = storage->get_render_target(blit.render_target);
		if (!rt) {
			continue;
		}
		const Rect2i dst = blit.dst_rect;
		covered = i == 0 ? dst : covered.merge(dst);

		if (!rt->on_screen && rt->vram) {
			gu.set_target(gu.get_back_buffer());
			const TextureStoragePSP::Texture *texture = storage->get_texture(rt->texture);
			const Rect2 src(blit.src_rect.position * Size2(rt->size), blit.src_rect.size * Size2(rt->size));
			canvas_psp->draw_texture(&texture->gu, texture->version, src, dst, dst.size != rt->size, GuContext::BLEND_DISABLED);
		}
		// A viewport shown 1:1 needs no memory of its own and no copy: from the next frame
		// on it draws straight to the back buffer.
		const bool direct = dst.size == rt->size && screen.encloses(dst) && !rt->transparent && blit.src_rect == Rect2(0, 0, 1, 1);
		storage->render_target_set_on_screen(blit.render_target, direct, dst.position);
	}

	// Black bars.
	if (p_amount > 0 && !covered.encloses(screen)) {
		gu.set_target(gu.get_back_buffer());
		const int right = covered.position.x + covered.size.x;
		const int bottom = covered.position.y + covered.size.y;
		const Rect2i bars[4] = {
			Rect2i(0, 0, 480, covered.position.y),
			Rect2i(0, bottom, 480, 272 - bottom),
			Rect2i(0, covered.position.y, covered.position.x, covered.size.y),
			Rect2i(right, covered.position.y, 480 - right, covered.size.y),
		};
		for (const Rect2i &bar : bars) {
			if (bar.size.x > 0 && bar.size.y > 0) {
				gu.set_scissor(bar);
				gu.clear(Color(0, 0, 0, 1));
			}
		}
	}
}

void RasterizerPSP::set_boot_image_with_stretch(const Ref<Image> &p_image, const Color &p_color, RSE::SplashStretchMode p_stretch_mode, bool p_use_filter) {
	if (p_image.is_null() || p_image->is_empty()) {
		return;
	}
	TextureStoragePSP *storage = TextureStoragePSP::get_singleton();
	Ref<Image> image = p_image;
	if (image->get_width() > 512 || image->get_height() > 512) {
		image = image->duplicate();
		while (image->get_width() > 512 || image->get_height() > 512) {
			image->shrink_x2();
		}
	}
	const RID rid = storage->texture_allocate();
	storage->texture_2d_initialize(rid, image);
	const TextureStoragePSP::Texture *texture = storage->get_texture(rid);

	gu.begin_frame();
	gu.clear(p_color);
	if (texture && texture->gu.data) {
		const Rect2 dst = RenderingServerTypes::get_splash_stretched_screen_rect(p_image->get_size(), Size2(480, 272), p_stretch_mode);
		static_cast<RasterizerCanvasPSP *>(canvas)->draw_texture(&texture->gu, texture->version, Rect2(0, 0, texture->gu.content_w, texture->gu.content_h), dst, p_use_filter, GuContext::BLEND_MIX);
	}
	gu.end_frame(true);
	storage->texture_free(rid);
	// Show it now, loading comes next.
	gu.begin_frame();
	gu.end_frame(false);
}

RasterizerPSP::RasterizerPSP() {
	memdelete(canvas);
	memdelete(texture_storage);
	memdelete(material_storage);
	memdelete(mesh_storage);
	memdelete(utilities);
	canvas = memnew(RasterizerCanvasPSP);
	texture_storage = memnew(TextureStoragePSP);
	material_storage = memnew(MaterialStoragePSP);
	mesh_storage = memnew(MeshStoragePSP);
	utilities = memnew(UtilitiesPSP);
}
