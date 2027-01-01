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
#include "servers/rendering/rendering_server.h"

#include <pspgu.h>

/* MATERIALS */

MaterialStoragePSP *MaterialStoragePSP::psp_singleton = nullptr;

GuContext::BlendMode MaterialStoragePSP::get_blend_mode(RID p_material) const {
	if (p_material.is_null()) {
		return GuContext::BLEND_MIX;
	}
	const Material *material = materials.getptr(p_material);
	const Shader *shader = material ? shaders.getptr(material->shader) : nullptr;
	return shader ? shader->blend : GuContext::BLEND_MIX;
}

void MaterialStoragePSP::shader_set_code(RID p_shader, const String &p_code) {
	// Compiling to GLSL for nothing would take seconds.
	Shader shader;
	GuContext::BlendMode &blend = shader.blend;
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
#ifndef _3D_DISABLED
		shader.unshaded = modes.contains("unshaded");
		shader.no_fog = modes.contains("fog_disabled");
		shader.no_depth_test = modes.contains("depth_test_disabled");
		shader.depth_draw_always = modes.contains("depth_draw_always");
		shader.depth_draw_never = modes.contains("depth_draw_never");
		if (modes.contains("cull_disabled")) {
			shader.cull = RSE::CULL_MODE_DISABLED;
		} else if (modes.contains("cull_front")) {
			shader.cull = RSE::CULL_MODE_FRONT;
		}
#endif
	}
#ifndef _3D_DISABLED
	// The rest is a guess from the names used. BaseMaterial3D writes these on purpose.
	shader.alpha_scissor = p_code.contains("ALPHA_SCISSOR_THRESHOLD");
	shader.alpha = !shader.alpha_scissor && (blend != GuContext::BLEND_MIX || p_code.contains("ALPHA =") || p_code.contains("ALPHA *="));
	shader.vertex_color = p_code.contains("COLOR");
	shader.emission = p_code.contains("EMISSION");
	shader.nearest = p_code.contains("filter_nearest");
	shader.billboard = p_code.contains("billboard_y;") ? 2 : (p_code.contains("billboard;") ? 1 : 0);
#endif
	shaders[p_shader] = shader;
}

void MaterialStoragePSP::shader_free(RID p_rid) {
	shaders.erase(p_rid);
	MaterialStorage::shader_free(p_rid);
}

void MaterialStoragePSP::material_set_shader(RID p_material, RID p_shader) {
	materials[p_material].shader = p_shader;
	MaterialStorage::material_set_shader(p_material, p_shader);
}

void MaterialStoragePSP::material_free(RID p_rid) {
	materials.erase(p_rid);
	MaterialStorage::material_free(p_rid);
}

#ifndef _3D_DISABLED
void MaterialStoragePSP::material_set_param(RID p_material, const StringName &p_param, const Variant &p_value) {
	Material &m = materials[p_material];
	if (p_param == SNAME("albedo")) {
		m.albedo = p_value;
	} else if (p_param == SNAME("texture_albedo")) {
		m.texture = p_value;
	} else if (p_param == SNAME("uv1_scale")) {
		const Vector3 scale = p_value;
		m.uv_scale[0] = scale.x;
		m.uv_scale[1] = scale.y;
	} else if (p_param == SNAME("uv1_offset")) {
		const Vector3 offset = p_value;
		m.uv_offset[0] = offset.x;
		m.uv_offset[1] = offset.y;
	} else if (p_param == SNAME("emission")) {
		m.emission = p_value;
	} else if (p_param == SNAME("emission_energy")) {
		m.emission_energy = p_value;
	} else if (p_param == SNAME("metallic")) {
		m.metallic = p_value;
	} else if (p_param == SNAME("roughness")) {
		m.roughness = p_value;
	} else if (p_param == SNAME("specular")) {
		m.specular = p_value;
	} else if (p_param == SNAME("alpha_scissor_threshold")) {
		m.alpha_scissor = p_value;
	}
}
#endif

/* MESHES */

MeshStoragePSP *MeshStoragePSP::psp_singleton = nullptr;

void MeshStoragePSP::_update_region(Vector<uint8_t> &r_data, int p_offset, const Vector<uint8_t> &p_data) {
	ERR_FAIL_COND(p_offset < 0 || p_offset + p_data.size() > r_data.size());
	memcpy(r_data.ptrw() + p_offset, p_data.ptr(), p_data.size());
}

#ifndef _3D_DISABLED
void MeshStoragePSP::_free_geometry(Geometry &r_geometry) {
	GuContext *gu = GuContext::get_singleton();
	for (Surface3D &surface : r_geometry.surfaces) {
		gu->free_deferred(surface.vertices);
		gu->free_deferred(surface.lightmap_vertices);
		gu->free_deferred(surface.indices);
		geometry_memory -= surface.vertex_count * 28;
	}
	r_geometry.surfaces.clear();
}

void MeshStoragePSP::_set_dirty(RID p_mesh) {
	Geometry *geometry = geometries.getptr(p_mesh);
	if (geometry) {
		geometry->dirty = true;
	}
}

static constexpr int CLUSTER_INDICES = 32 * 3;

// Puts triangles that are close to each other together, along a Z-order curve.
void MeshStoragePSP::_sort_triangles(const PackedVector3Array &p_vertices, PackedInt32Array &r_indices) {
	const int triangles = r_indices.size() / 3;
	const Vector3 *v = p_vertices.ptr();
	const int *source = r_indices.ptr();
	AABB aabb(v[0], Vector3());
	for (const Vector3 &vertex : p_vertices) {
		aabb.expand_to(vertex);
	}
	const float scale = 31.0f / MAX(aabb.get_longest_axis_size(), 0.0001f);
	LocalVector<uint32_t> keys;
	keys.resize(triangles);
	for (int i = 0; i < triangles; i++) {
		const Vector3 cell = ((v[source[i * 3]] + v[source[i * 3 + 1]] + v[source[i * 3 + 2]]) / 3.0f - aabb.position) * scale;
		uint32_t key = 0;
		for (int axis = 0; axis < 3; axis++) {
			const uint32_t c = (uint32_t)cell[axis];
			for (int bit = 0; bit < 5; bit++) {
				key |= ((c >> bit) & 1) << (bit * 3 + axis);
			}
		}
		keys[i] = key << 16 | i;
	}
	keys.sort();
	PackedInt32Array sorted;
	sorted.resize(r_indices.size());
	int *out = sorted.ptrw();
	for (int i = 0; i < triangles; i++) {
		memcpy(out + i * 3, source + (keys[i] & 0xFFFF) * 3, 3 * sizeof(int));
	}
	r_indices = sorted;
}

void MeshStoragePSP::_build_clusters(const PackedVector3Array &p_vertices, const PackedInt32Array &p_indices, Surface3D &r_surface) {
	const int count = p_indices.is_empty() ? p_vertices.size() : p_indices.size();
	const Vector3 *v = p_vertices.ptr();
	const int *indices = p_indices.is_empty() ? nullptr : p_indices.ptr();
	r_surface.clusters.reserve((count + CLUSTER_INDICES - 1) / CLUSTER_INDICES);
	for (int start = 0; start < count; start += CLUSTER_INDICES) {
		Cluster cluster;
		cluster.start = start;
		cluster.count = MIN(CLUSTER_INDICES, count - start);
		AABB aabb(v[indices ? indices[start] : start], Vector3());
		for (int i = start + 1; i < start + (int)cluster.count; i++) {
			aabb.expand_to(v[indices ? indices[i] : i]);
		}
		cluster.half = aabb.size * 0.5f;
		cluster.center = aabb.position + cluster.half;
		r_surface.clusters.push_back(cluster);
	}
}

bool MeshStoragePSP::_convert_surface(RenderingServerTypes::SurfaceData &r_source, Surface3D &r_surface) {
	const Array arrays = RenderingServer::get_singleton()->mesh_create_arrays_from_surface_data(r_source);
	ERR_FAIL_COND_V(arrays.size() != RSE::ARRAY_MAX, false);
	const PackedVector3Array vertices = arrays[RSE::ARRAY_VERTEX];
	const PackedVector3Array normals = arrays[RSE::ARRAY_NORMAL];
	const PackedColorArray colors = arrays[RSE::ARRAY_COLOR];
	const PackedVector2Array uvs = arrays[RSE::ARRAY_TEX_UV];
	const PackedVector2Array uv2s = arrays[RSE::ARRAY_TEX_UV2];
	PackedInt32Array indices = arrays[RSE::ARRAY_INDEX];
	const int count = vertices.size();
	if (count == 0) {
		return false; // 2D vertices.
	}
	ERR_FAIL_COND_V_MSG(count > 65535, false, "Mesh surfaces can have at most 65535 vertices on the PSP.");

	static const int primitives[] = { GU_POINTS, GU_LINES, GU_LINE_STRIP, GU_TRIANGLES, GU_TRIANGLE_STRIP };
	ERR_FAIL_INDEX_V(r_source.primitive, 5, false);
	GuContext *gu = GuContext::get_singleton();

	const bool has_uv = uvs.size() == count;
	const bool has_color = colors.size() == count;
	const bool has_normal = normals.size() == count;
	const int stride = (has_uv ? 8 : 0) + (has_color ? 4 : 0) + (has_normal ? 4 : 0) + 12;
	uint8_t *data = (uint8_t *)gu->allocate(count * stride);
	ERR_FAIL_NULL_V_MSG(data, false, "Out of memory for a mesh.");
	uint8_t *out = data;
	for (int i = 0; i < count; i++) {
		if (has_uv) {
			((float *)out)[0] = uvs[i].x;
			((float *)out)[1] = uvs[i].y;
			out += 8;
		}
		if (has_color) {
			*(uint32_t *)out = GuContext::pack_color(colors[i]);
			out += 4;
		}
		if (has_normal) {
			for (int j = 0; j < 3; j++) {
				((int8_t *)out)[j] = (int8_t)(normals[i][j] * 127.0f);
			}
			out[3] = 0;
			out += 4;
		}
		for (int j = 0; j < 3; j++) {
			((float *)out)[j] = vertices[i][j];
		}
		out += 12;
	}
	gu->write_back(data, count * stride);

	r_surface.vertices = data;
	r_surface.vertex_count = count;
	r_surface.primitive = primitives[r_source.primitive];
	r_surface.has_colors = has_color;
	r_surface.vertex_type = GU_VERTEX_32BITF | (has_uv ? GU_TEXTURE_32BITF : 0) | (has_color ? GU_COLOR_8888 : 0) | (has_normal ? GU_NORMAL_8BIT : 0);

	if (uv2s.size() == count) {
		float *f = (float *)gu->allocate(count * 20);
		if (f) {
			r_surface.lightmap_vertices = f;
			for (int i = 0; i < count; i++, f += 5) {
				f[0] = uv2s[i].x;
				f[1] = uv2s[i].y;
				f[2] = vertices[i].x;
				f[3] = vertices[i].y;
				f[4] = vertices[i].z;
			}
			gu->write_back(r_surface.lightmap_vertices, count * 20);
		}
	}
	const int corners = indices.is_empty() ? count : indices.size();
	if (r_surface.primitive == GU_TRIANGLES && corners >= CLUSTER_INDICES * 2 && corners % 3 == 0) {
		// Transparent triangles keep their order.
		const MaterialStoragePSP *materials = MaterialStoragePSP::get_singleton();
		const MaterialStoragePSP::Material *material = materials->get_material(r_source.material);
		const MaterialStoragePSP::Shader *shader = material ? materials->get_shader(material->shader) : nullptr;
		if (!indices.is_empty() && corners / 3 < 65536 && !(shader && shader->alpha)) {
			_sort_triangles(vertices, indices);
		}
		_build_clusters(vertices, indices, r_surface);
	}
	if (!indices.is_empty()) {
		r_surface.index_count = indices.size();
		r_surface.indices = (uint16_t *)gu->allocate(indices.size() * 2);
		ERR_FAIL_NULL_V_MSG(r_surface.indices, false, "Out of memory for a mesh.");
		for (int i = 0; i < indices.size(); i++) {
			r_surface.indices[i] = indices[i];
		}
		gu->write_back(r_surface.indices, indices.size() * 2);
	}
	geometry_memory += count * 28;
	return true;
}

const MeshStoragePSP::Geometry *MeshStoragePSP::get_geometry(RID p_mesh) {
	Geometry *geometry = geometries.getptr(p_mesh);
	if (geometry && !geometry->dirty) {
		return geometry;
	}
	RendererDummy::DummyMesh *mesh = get_mesh(p_mesh);
	if (!mesh) {
		return nullptr;
	}
	if (!geometry) {
		geometry = &geometries.insert(p_mesh, Geometry())->value;
	}
	geometry->dirty = false;

	// Surfaces that were converted before have no other data left.
	LocalVector<Surface3D> old;
	SWAP(old, geometry->surfaces);
	geometry->surfaces.resize(mesh->surfaces.size());
	for (int i = 0; i < mesh->surfaces.size(); i++) {
		RenderingServerTypes::SurfaceData &source = mesh->surfaces.write[i];
		Surface3D &surface = geometry->surfaces[i];
		if (source.vertex_data.is_empty()) {
			if (i < (int)old.size()) {
				surface = old[i];
				old[i] = Surface3D();
			}
		} else {
			// Small ones may be updated later, as Sprite3D does.
			const bool keep = source.vertex_count <= 64 || (source.format & RSE::ARRAY_FLAG_USE_DYNAMIC_UPDATE);
			if (_convert_surface(source, surface) && !keep) {
				source.vertex_data.clear();
				source.attribute_data.clear();
				source.index_data.clear();
				source.lods.clear();
			}
		}
		surface.material = source.material;
	}
	SWAP(old, geometry->surfaces);
	_free_geometry(*geometry);
	SWAP(old, geometry->surfaces);
	geometry->aabb = mesh_get_aabb(p_mesh);
	return geometry;
}

void MeshStoragePSP::mesh_add_surface(RID p_mesh, const RenderingServerTypes::SurfaceData &p_surface) {
	MeshStorage::mesh_add_surface(p_mesh, p_surface);
	_set_dirty(p_mesh);
}

void MeshStoragePSP::mesh_surface_remove(RID p_mesh, int p_surface) {
	Geometry *geometry = geometries.getptr(p_mesh);
	if (geometry && p_surface < (int)geometry->surfaces.size()) {
		Geometry removed;
		removed.surfaces.push_back(geometry->surfaces[p_surface]);
		_free_geometry(removed);
		geometry->surfaces.remove_at(p_surface);
		geometry->dirty = true;
	}
	MeshStorage::mesh_surface_remove(p_mesh, p_surface);
}

void MeshStoragePSP::mesh_clear(RID p_mesh) {
	Geometry *geometry = geometries.getptr(p_mesh);
	if (geometry) {
		_free_geometry(*geometry);
		geometry->dirty = true;
	}
	MeshStorage::mesh_clear(p_mesh);
}

void MeshStoragePSP::mesh_surface_set_material(RID p_mesh, int p_surface, RID p_material) {
	MeshStorage::mesh_surface_set_material(p_mesh, p_surface, p_material);
	Geometry *geometry = geometries.getptr(p_mesh);
	if (geometry && p_surface < (int)geometry->surfaces.size()) {
		geometry->surfaces[p_surface].material = p_material;
	}
}
#endif // _3D_DISABLED

void MeshStoragePSP::mesh_free(RID p_rid) {
#ifndef _3D_DISABLED
	Geometry *geometry = geometries.getptr(p_rid);
	if (geometry) {
		_free_geometry(*geometry);
		geometries.erase(p_rid);
	}
#endif
	custom_aabbs.erase(p_rid);
	MeshStorage::mesh_free(p_rid);
}

void MeshStoragePSP::mesh_surface_update_vertex_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	RendererDummy::DummyMesh *mesh = get_mesh(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_INDEX(p_surface, mesh->surfaces.size());
	_update_region(mesh->surfaces.write[p_surface].vertex_data, p_offset, p_data);
#ifndef _3D_DISABLED
	_set_dirty(p_mesh);
#endif
}

void MeshStoragePSP::mesh_surface_update_attribute_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) {
	RendererDummy::DummyMesh *mesh = get_mesh(p_mesh);
	ERR_FAIL_NULL(mesh);
	ERR_FAIL_INDEX(p_surface, mesh->surfaces.size());
	_update_region(mesh->surfaces.write[p_surface].attribute_data, p_offset, p_data);
#ifndef _3D_DISABLED
	_set_dirty(p_mesh);
#endif
}

void MeshStoragePSP::mesh_set_custom_aabb(RID p_mesh, const AABB &p_aabb) {
	if (p_aabb == AABB()) {
		custom_aabbs.erase(p_mesh);
	} else {
		custom_aabbs[p_mesh] = p_aabb;
	}
#ifndef _3D_DISABLED
	_set_dirty(p_mesh);
#endif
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

#define MULTIMESH_ELEMENT(m_ret) \
	MultiMesh *mm = multimeshes.get_or_null(p_multimesh); \
	ERR_FAIL_NULL_V(mm, m_ret); \
	ERR_FAIL_INDEX_V(p_index, mm->instances, m_ret); \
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
#ifndef _3D_DISABLED
	const LightStoragePSP *light_storage = LightStoragePSP::get_singleton();
	if (light_storage->get_light(p_rid)) {
		return RSE::INSTANCE_LIGHT;
	}
	if (light_storage->get_lightmap(p_rid)) {
		return RSE::INSTANCE_LIGHTMAP;
	}
	if (LightStoragePSP::get_singleton()->get_reflection_probe(p_rid)) {
		return RSE::INSTANCE_REFLECTION_PROBE;
	}
#endif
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
#ifndef _3D_DISABLED
	if (LightStoragePSP::get_singleton()->free_rid(p_rid)) {
		return true;
	}
#endif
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
#ifndef _3D_DISABLED
			return TextureStoragePSP::get_singleton()->get_texture_memory();
		case RSE::RENDERING_INFO_BUFFER_MEM_USED:
			return MeshStoragePSP::get_singleton()->get_geometry_memory();
#endif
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
#ifndef _3D_DISABLED
	TextureStoragePSP::get_singleton()->decode_lightmaps();
#endif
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
#ifndef _3D_DISABLED
	memdelete(light_storage);
	light_storage = memnew(LightStoragePSP);
#endif
}
