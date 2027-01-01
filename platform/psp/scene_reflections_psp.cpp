/**************************************************************************/
/*  scene_reflections_psp.cpp                                              */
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

#include "scene_renderer_psp.h"

#ifndef _3D_DISABLED

#include "light_storage_psp.h"
#include "rasterizer_psp.h"

#include <malloc.h>
#include <pspgu.h>
#include <vramalloc.h>

// Reflection probes. The GE has no cube maps and no shaders, so the CPU finds out what each corner of a
// reflecting triangle mirrors, and the GE draws that over the surface.

static constexpr int FACE_SIZE = 128;
// Right, up and back of a camera for each face.
static const Vector3 face_axes[6][3] = {
	{ Vector3(0, 0, 1), Vector3(0, 1, 0), Vector3(-1, 0, 0) }, // +X
	{ Vector3(0, 0, -1), Vector3(0, 1, 0), Vector3(1, 0, 0) }, // -X
	{ Vector3(1, 0, 0), Vector3(0, 0, 1), Vector3(0, -1, 0) }, // +Y
	{ Vector3(1, 0, 0), Vector3(0, 0, -1), Vector3(0, 1, 0) }, // -Y
	{ Vector3(-1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, -1) }, // +Z
	{ Vector3(1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, 1) }, // -Z
};

static float to_linear(float p_srgb) {
	return p_srgb < 0.04045f ? p_srgb / 12.92f : powf((p_srgb + 0.055f) / 1.055f, 2.4f);
}

// The library's is a call, and checks for errors.
static _FORCE_INLINE_ float fast_sqrt(float p_value) {
	float result;
	__asm__("sqrt.s %0, %1" : "=f"(result) : "f"(p_value));
	return result;
}

// Textures are stored in blocks of 16 bytes by 8 lines, which the GE reads much faster.
static _FORCE_INLINE_ uint16_t *texel(const GuTexture &p_texture, int p_x, int p_y) {
	const int row = (p_y >> 3) << (p_texture.log2_w + 4);
	return (uint16_t *)(p_texture.data + row + ((p_x >> 3) << 7) + ((p_y & 7) << 4)) + (p_x & 7);
}

void SceneRendererPSP::_update_probe_instance(Instance *p_instance) {
	_free_reflection(p_instance);
	if (p_instance->base_type != RSE::INSTANCE_REFLECTION_PROBE) {
		return;
	}
	Reflection *reflection = memnew(Reflection);
	uint32_t bytes = 0;
	for (int i = 0; i < Reflection::LEVELS; i++) {
		bytes += 2 << ((Reflection::LOG2_SIZE - i) * 2);
	}
	reflection->memory = (uint8_t *)GuContext::get_singleton()->allocate(bytes);
	if (!reflection->memory) {
		memdelete(reflection);
		ERR_FAIL_MSG("Not enough memory for a reflection probe.");
	}
	uint8_t *data = reflection->memory;
	for (int i = 0; i < Reflection::LEVELS; i++) {
		GuTexture &level = reflection->levels[i];
		const int log2_size = Reflection::LOG2_SIZE - i;
		level.data = data;
		level.psm = GU_PSM_5650;
		level.log2_w = level.log2_h = log2_size;
		level.stride = level.content_w = level.content_h = 1 << log2_size;
		level.swizzled = true;
		data += 2 << (log2_size * 2);
	}
	p_instance->reflection = reflection;
	probes.push_back(p_instance);
}

void SceneRendererPSP::_free_reflection(Instance *p_instance) {
	if (!p_instance->reflection) {
		return;
	}
	if (face_probe == p_instance) {
		face_probe = nullptr;
	}
	probes.erase(p_instance);
	GuContext::get_singleton()->free_deferred(p_instance->reflection->memory);
	memdelete(p_instance->reflection);
	p_instance->reflection = nullptr;
}

// Called once per frame, before the viewports. Draws one side of one probe, and reads the one of the last
// frame, which the GE has finished by now. So nothing ever waits.
void SceneRendererPSP::render_probes() {
	_read_face();

	Instance *next = nullptr;
	const LightStoragePSP *storage = LightStoragePSP::get_singleton();
	for (uint32_t i = 0; i < probes.size(); i++) {
		Instance *probe = probes[i];
		Reflection *reflection = probe->reflection;
		const LightStoragePSP::ReflectionProbe *data = storage->get_reflection_probe(probe->base);
		if (!data || !probe->scenario || !probe->visible) {
			continue;
		}
		if (reflection->version != data->version) {
			reflection->version = data->version;
			reflection->next_face = 0;
		}
		if (reflection->next_face > 5 && data->update_mode == RSE::REFLECTION_PROBE_UPDATE_ALWAYS) {
			reflection->next_face = 0;
			if (next) {
				continue;
			}
			// Takes turns with the others.
			probes.remove_at(i);
			probes.push_back(probe);
			next = probe;
			break;
		}
		if (reflection->next_face < 6 && (!next || (next->reflection->ready && !reflection->ready))) {
			next = probe;
		}
	}
	if (next) {
		_render_face(next);
	} else if (face_memory) {
		vfree(face_memory);
		face_memory = nullptr;
	}
}

void SceneRendererPSP::_render_face(Instance *p_probe) {
	gu = GuContext::get_singleton();
	if (!gu->is_in_frame()) {
		return;
	}
	if (!face_memory) {
		face_memory = vramalloc(FACE_SIZE * FACE_SIZE * 2);
		if (!face_memory) {
			p_probe->reflection->next_face = 6;
			ERR_FAIL_MSG("Not enough video memory to update a reflection probe.");
		}
		face_target = GuTarget();
		face_target.vram_offset = (uint32_t)vGuPointer(face_memory);
		face_target.stride = face_target.width = face_target.height = FACE_SIZE;
		face_target.psm = GU_PSM_5650;
	}
	const LightStoragePSP::ReflectionProbe *data = LightStoragePSP::get_singleton()->get_reflection_probe(p_probe->base);
	const Scenario *scenario = p_probe->scenario;
	Camera view_from;
	view_from.fov = 90.0f;
	view_from.z_near = 0.1f;
	view_from.z_far = MAX(data->max_distance, data->size.length());
	view_from.cull_mask = data->cull_mask;
	view_from.transform.origin = p_probe->transform.xform(data->origin_offset);
	const Basis rotation = p_probe->transform.basis.orthonormalized();
	const Vector3 *axes = face_axes[p_probe->reflection->next_face];
	for (int i = 0; i < 3; i++) {
		view_from.transform.basis.set_column(i, rotation.xform(axes[i]));
	}
	camera = &view_from;

	bool has_background = false;
	Color background = _setup_environment(scenario->environment.is_valid() ? scenario->environment : scenario->fallback_environment, has_background);
	gu->set_target(face_target);
	gu->clear(data->interior ? Color() : background);
	if (gu->begin_3d(Rect2i(0, 0, FACE_SIZE, FACE_SIZE))) {
		rendering_probe = true;
		_render(scenario, Size2i(FACE_SIZE, FACE_SIZE));
		rendering_probe = false;
		gu->end_3d();
		face_probe = p_probe;
	}
	camera = nullptr;
}

// Copies the part of the sphere map that shows the face.
void SceneRendererPSP::_read_face() {
	if (!face_probe) {
		return;
	}
	Reflection *reflection = face_probe->reflection;
	const LightStoragePSP::ReflectionProbe *data = LightStoragePSP::get_singleton()->get_reflection_probe(face_probe->base);
	const bool smooth = !data || data->update_mode == RSE::REFLECTION_PROBE_UPDATE_ONCE;
	face_probe = nullptr;
	if (reflection->next_face > 5) {
		return;
	}
	const Vector3 *axes = face_axes[reflection->next_face];
	const uint16_t *face = (const uint16_t *)(0x44000000 + face_target.vram_offset); // Uncached.
	const GuTexture &map = reflection->levels[0];
	const int size = map.stride;
	for (int y = 0; y < size; y++) {
		for (int x = 0; x < size; x++) {
			float s = (x + 0.5f) * 2.0f / size - 1.0f;
			float t = (y + 0.5f) * 2.0f / size - 1.0f;
			float r2 = s * s + t * t;
			if (r2 > 0.998f) {
				const float scale = sqrtf(0.998f / r2);
				s *= scale;
				t *= scale;
				r2 = 0.998f;
			}
			const float n = sqrtf(1.0f - r2);
			const Vector3 direction(2.0f * s * n, 2.0f * n * n - 1.0f, 2.0f * t * n);
			const float depth = -direction.dot(axes[2]);
			if (depth < 0.577f) {
				continue; // Always smaller than another side's.
			}
			const float px = direction.dot(axes[0]) / depth;
			const float py = direction.dot(axes[1]) / depth;
			if (px < -1.0f || px > 1.0f || py < -1.0f || py > 1.0f) {
				continue;
			}
			const int fx = MIN((int)((px * 0.5f + 0.5f) * FACE_SIZE), FACE_SIZE - 1);
			const int fy = MIN((int)((0.5f - py * 0.5f) * FACE_SIZE), FACE_SIZE - 1);
			*texel(map, x, y) = face[fy * FACE_SIZE + fx];
		}
	}
	reflection->next_face++;
	if (reflection->next_face == 6) {
		_blur_reflection(reflection, smooth);
		reflection->ready = true;
	}
	GuContext::get_singleton()->write_back(reflection->memory, reflection->levels[Reflection::LEVELS - 1].data - reflection->memory + 128);
}

void SceneRendererPSP::_blur_reflection(Reflection *p_reflection, bool p_smooth) {
	if (p_smooth) {
		// Without this, edges look like stairs. In place: the left and upper pixels are already smooth.
		const GuTexture &map = p_reflection->levels[0];
		for (int y = 1; y < map.stride; y++) {
			for (int x = 1; x < map.stride; x++) {
				uint16_t *t = texel(map, x, y);
				const uint32_t a = *t, b = *texel(map, x - 1, y), c = *texel(map, x, y - 1);
				const uint32_t red_blue = ((a & 0xF81F) * 2 + (b & 0xF81F) + (c & 0xF81F)) >> 2 & 0xF81F;
				const uint32_t green = ((a & 0x7E0) * 2 + (b & 0x7E0) + (c & 0x7E0)) >> 2 & 0x7E0;
				*t = red_blue | green;
			}
		}
	}
	for (int level = 1; level < Reflection::LEVELS; level++) {
		const GuTexture &from = p_reflection->levels[level - 1];
		const GuTexture &to = p_reflection->levels[level];
		const int size = to.stride;
		const int last = from.stride - 1;
		for (int y = 0; y < size; y++) {
			for (int x = 0; x < size; x++) {
				// 4 x 4 pixels, the inner ones count three times as much in each direction.
				static const int weights[4] = { 1, 3, 3, 1 };
				int r = 0, g = 0, b = 0;
				for (int j = 0; j < 4; j++) {
					for (int i = 0; i < 4; i++) {
						const int c = *texel(from, CLAMP(x * 2 + i - 1, 0, last), CLAMP(y * 2 + j - 1, 0, last));
						const int weight = weights[i] * weights[j];
						r += (c & 31) * weight;
						g += ((c >> 5) & 63) * weight;
						b += (c >> 11) * weight;
					}
				}
				*texel(to, x, y) = ((r + 32) >> 6) | (((g + 32) >> 6) << 5) | (((b + 32) >> 6) << 11);
			}
		}
	}
	const GuTexture &smallest = p_reflection->levels[Reflection::LEVELS - 1];
	Color sum(0, 0, 0);
	for (int y = 0; y < smallest.stride; y++) {
		for (int x = 0; x < smallest.stride; x++) {
			const int c = *texel(smallest, x, y);
			sum += Color(to_linear((c & 31) / 31.0f), to_linear(((c >> 5) & 63) / 63.0f), to_linear((c >> 11) / 31.0f), 0.0f);
		}
	}
	p_reflection->average = sum / (smallest.stride * smallest.stride);
	p_reflection->average.a = 1.0f;
}

// The smallest one around a point.
const SceneRendererPSP::Instance *SceneRendererPSP::_find_probe(const Instance *p_instance, const Vector3 &p_point) const {
	const LightStoragePSP *storage = LightStoragePSP::get_singleton();
	const Instance *best = nullptr;
	float best_volume = 0.0f;
	for (const Instance *probe : reflecting) {
		const LightStoragePSP::ReflectionProbe *data = storage->get_reflection_probe(probe->base);
		if (!data || !(data->reflection_mask & p_instance->layers)) {
			continue;
		}
		const Vector3 local = probe->transform.xform_inv(p_point).abs();
		const float volume = data->size.x * data->size.y * data->size.z;
		if (local.x * 2.0f <= data->size.x && local.y * 2.0f <= data->size.y && local.z * 2.0f <= data->size.z && (!best || volume < best_volume)) {
			best = probe;
			best_volume = volume;
		}
	}
	return best;
}

bool SceneRendererPSP::_is_reflecting(const Draw &p_draw) {
	const MaterialStoragePSP::Material *m = p_draw.material;
	const MaterialStoragePSP::Shader *s = p_draw.shader;
	// Weak and blurred reflections are not worth the time.
	if (m->metallic < 0.05f && (m->roughness > 0.6f || m->specular < 0.01f)) {
		return false;
	}
	return !s->unshaded && !s->billboard && !s->alpha_scissor && s->blend == GuContext::BLEND_MIX && (p_draw.surface->vertex_type & GU_NORMAL_8BIT);
}

const SceneRendererPSP::Instance *SceneRendererPSP::_get_draw_probe(const Draw &p_draw) const {
	if (rendering_probe || reflecting.is_empty() || !_is_reflecting(p_draw)) {
		return nullptr;
	}
	return _find_probe(p_draw.instance, p_draw.transform.xform(p_draw.aabb->get_center()));
}

void SceneRendererPSP::_draw_reflection(const Draw &p_draw, bool p_transparent) {
	const Instance *probe = _get_draw_probe(p_draw);
	if (!probe || (!p_transparent && p_draw.shader->depth_draw_never)) {
		return;
	}
	const MaterialStoragePSP::Material *m = p_draw.material;
	const MaterialStoragePSP::Shader *s = p_draw.shader;
	const MeshStoragePSP::Surface3D &surface = *p_draw.surface;
	const Instance *instance = p_draw.instance;
	const Transform3D &transform = p_draw.transform;
	const LightStoragePSP::ReflectionProbe *data = LightStoragePSP::get_singleton()->get_reflection_probe(probe->base);

	bool restarted;
	GuVertex *vertices = gu->allocate_vertices(surface.vertex_count, restarted);
	GuVertex *large = nullptr;
	if (!vertices) {
		vertices = large = (GuVertex *)gu->allocate(surface.vertex_count * sizeof(GuVertex));
	}
	if (restarted) {
		_begin_state();
	}
	if (!vertices) {
		return;
	}

	// Everything in the space of the probe.
	const Transform3D to_probe = Transform3D(probe->transform.basis.orthonormalized(), probe->transform.origin).affine_inverse() * transform;
	const Basis normal_basis = to_probe.basis.inverse().transposed();
	const Vector3 eye = Transform3D(probe->transform.basis.orthonormalized(), probe->transform.origin).xform_inv(camera->transform.origin);
	const Vector3 forward = probe->transform.basis.orthonormalized().xform_inv(-camera->transform.basis.get_column(2));
	const bool orthogonal = camera->type == Camera::ORTHOGONAL;
	const Vector3 half = data->size * 0.5f;

	const Color albedo = (m->albedo * p_draw.color).clamp();
	// What is below a transparent surface is covered once, by the surface and the reflection together.
	const float opacity = CLAMP(data->intensity, 0.0f, 1.0f) * (p_transparent ? albedo.a * (1.0f - instance->transparency) : 1.0f);
	const float f0 = Math::lerp(0.16f * m->specular * m->specular, 1.0f, m->metallic);
	const float smoothness = (1.0f - m->roughness) * (1.0f - f0);

	const int stride = 12 + ((surface.vertex_type & GU_TEXTURE_32BITF) ? 8 : 0) + (surface.has_colors ? 4 : 0) + 4;
	const uint8_t *source = (const uint8_t *)surface.vertices + stride - 16;
	// Plain floats: this is the only part of a frame that runs for every vertex, and calls would cost more than the math.
	float position_matrix[3][4];
	float normal_matrix[3][3];
	for (int row = 0; row < 3; row++) {
		for (int column = 0; column < 3; column++) {
			position_matrix[row][column] = to_probe.basis.rows[row][column];
			normal_matrix[row][column] = normal_basis.rows[row][column];
		}
		position_matrix[row][3] = to_probe.origin[row];
	}
	const float eye_position[3] = { eye.x, eye.y, eye.z };
	const float forward_direction[3] = { forward.x, forward.y, forward.z };
	const float walls[3] = { half.x, half.y, half.z };
	const float offset[3] = { data->origin_offset.x, data->origin_offset.y, data->origin_offset.z };
	const bool box_projection = data->box_projection;
	const float metallic = m->metallic;
	const float color_255[3] = { (albedo.r - 1.0f) * 255.0f, (albedo.g - 1.0f) * 255.0f, (albedo.b - 1.0f) * 255.0f };
	for (uint32_t i = 0; i < surface.vertex_count; i++, source += stride) {
		const int8_t *packed = (const int8_t *)source;
		const float *position = (const float *)(source + 4);
		float at[3], normal[3], look[3];
		for (int axis = 0; axis < 3; axis++) {
			const float *p = position_matrix[axis];
			at[axis] = p[0] * position[0] + p[1] * position[1] + p[2] * position[2] + p[3];
			const float *n = normal_matrix[axis];
			normal[axis] = n[0] * packed[0] + n[1] * packed[1] + n[2] * packed[2];
			look[axis] = orthogonal ? forward_direction[axis] : at[axis] - eye_position[axis];
		}
		const float look_scale = 1.0f / fast_sqrt(look[0] * look[0] + look[1] * look[1] + look[2] * look[2] + 1e-12f);
		const float normal_scale = 1.0f / fast_sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2] + 1e-12f);
		const float facing = (look[0] * normal[0] + look[1] * normal[1] + look[2] * normal[2]) * look_scale * normal_scale;
		float mirrored[3];
		for (int axis = 0; axis < 3; axis++) {
			mirrored[axis] = look[axis] * look_scale - normal[axis] * (2.0f * facing * normal_scale);
		}
		if (box_projection) {
			// Where the reflection hits the walls of the box.
			float distance = 1e20f;
			for (int axis = 0; axis < 3; axis++) {
				const float d = mirrored[axis];
				if (d > 0.0001f || d < -0.0001f) {
					const float hit = ((d > 0.0f ? walls[axis] : -walls[axis]) - at[axis]) / d;
					distance = hit < distance ? hit : distance;
				}
			}
			distance = distance > 0.0f ? distance : 0.0f;
			float length = 1e-12f;
			for (int axis = 0; axis < 3; axis++) {
				mirrored[axis] = at[axis] + mirrored[axis] * distance - offset[axis];
				length += mirrored[axis] * mirrored[axis];
			}
			length = 1.0f / fast_sqrt(length);
			mirrored[0] *= length;
			mirrored[1] *= length;
			mirrored[2] *= length;
		}
		const float down = 1.0f + mirrored[1];
		const float scale = 0.5f / fast_sqrt(2.0f * (down > 0.0005f ? down : 0.0005f));
		GuVertex &v = vertices[i];
		v.u = mirrored[0] * scale + 0.5f;
		v.v = mirrored[2] * scale + 0.5f;

		// Surfaces reflect more at a flat angle.
		float away = 1.0f - (facing < 0.0f ? -facing : facing);
		away = away > 0.0f ? away : 0.0f;
		const float away2 = away * away;
		const float fresnel = away2 * away2 * away * smoothness;
		const float amount = f0 + fresnel;
		const float tint = metallic * (1.0f - fresnel);
		// The GE blends in sRGB, where little light is more than its share.
		const float glossy = (amount + fast_sqrt(amount)) * 0.5f;
		const float alpha = (glossy + (amount - glossy) * metallic) * opacity;
		// All of these are between 0 and 255, as long as the albedo is between 0 and 1.
		v.color = (uint32_t)(255.5f + color_255[0] * tint) | (uint32_t)(255.5f + color_255[1] * tint) << 8 | (uint32_t)(255.5f + color_255[2] * tint) << 16 | (uint32_t)((alpha < 1.0f ? alpha : 1.0f) * 255.0f + 0.5f) << 24;
		v.x = position[0];
		v.y = position[1];
		v.z = position[2];
	}
	gu->write_back(vertices, surface.vertex_count * sizeof(GuVertex));

	const int vertex_type = GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF;
	const bool clipped = _clip(p_draw, transform, vertices, vertex_type);
	if (gu->reserve_list(clipped ? _get_clip_list_size() : 0)) {
		_begin_state();
	}
	applied_material = nullptr;
	applied_texture = nullptr;
	sceGuDisable(GU_LIGHTING);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuEnable(GU_BLEND);
	gu->send_blend(GuContext::BLEND_MIX);
	sceGuDepthMask(GU_TRUE);
	sceGuDepthFunc(p_transparent ? (s->no_depth_test ? GU_ALWAYS : GU_LEQUAL) : GU_EQUAL);
	_set_fog(s->no_fog ? 0 : 1);
	sceGuEnable(GU_TEXTURE_2D);
	gu->send_texture(&probe->reflection->levels[CLAMP((int)(m->roughness * 5.0f + 0.25f), 0, Reflection::LEVELS - 1)]);
	sceGuTexWrap(GU_CLAMP, GU_CLAMP);
	sceGuTexFilter(GU_LINEAR, GU_LINEAR);
	sceGuTexScale(1.0f, 1.0f);
	sceGuTexOffset(0.0f, 0.0f);
	if (s->cull == RSE::CULL_MODE_DISABLED) {
		sceGuDisable(GU_CULL_FACE);
	} else {
		sceGuEnable(GU_CULL_FACE);
		sceGuFrontFace((s->cull == RSE::CULL_MODE_FRONT) != instance->mirrored ? GU_CCW : GU_CW);
	}
	_set_model_matrix(transform);
	_draw_surface(surface, vertices, vertex_type, clipped);
	if (large) {
		gu->free_deferred(large); // After the frame.
	}
}

#endif // _3D_DISABLED
