/**************************************************************************/
/*  scene_renderer_psp.cpp                                                */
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

#include "texture_storage_psp.h"

#include "servers/rendering/rendering_server_globals.h"

#include <pspgu.h>

RenderingMethodPSP *RenderingMethodPSP::create() {
	return memnew(SceneRendererPSP);
}

static float to_srgb(float p_linear) {
	return p_linear < 0.0031308f ? 12.92f * MAX(p_linear, 0.0f) : 1.055f * powf(p_linear, 1.0f / 2.4f) - 0.055f;
}

static Color to_srgb(const Color &p_linear) {
	return Color(to_srgb(p_linear.r), to_srgb(p_linear.g), to_srgb(p_linear.b));
}

static float to_linear(float p_srgb) {
	return p_srgb < 0.04045f ? p_srgb / 12.92f : powf((p_srgb + 0.055f) / 1.055f, 2.4f);
}

static Color to_linear(const Color &p_srgb, float p_energy) {
	return Color(to_linear(p_srgb.r) * p_energy, to_linear(p_srgb.g) * p_energy, to_linear(p_srgb.b) * p_energy);
}

/* CAMERA */

void SceneRendererPSP::camera_set_perspective(RID p_camera, float p_fovy_degrees, float p_z_near, float p_z_far) {
	Camera *cam = cameras.get_or_null(p_camera);
	ERR_FAIL_NULL(cam);
	cam->type = Camera::PERSPECTIVE;
	cam->fov = p_fovy_degrees;
	cam->z_near = p_z_near;
	cam->z_far = p_z_far;
}

void SceneRendererPSP::camera_set_orthogonal(RID p_camera, float p_size, float p_z_near, float p_z_far) {
	Camera *cam = cameras.get_or_null(p_camera);
	ERR_FAIL_NULL(cam);
	cam->type = Camera::ORTHOGONAL;
	cam->size = p_size;
	cam->z_near = p_z_near;
	cam->z_far = p_z_far;
}

void SceneRendererPSP::camera_set_frustum(RID p_camera, float p_size, Vector2 p_offset, float p_z_near, float p_z_far) {
	Camera *cam = cameras.get_or_null(p_camera);
	ERR_FAIL_NULL(cam);
	cam->type = Camera::FRUSTUM;
	cam->size = p_size;
	cam->offset = p_offset;
	cam->z_near = p_z_near;
	cam->z_far = p_z_far;
}

void SceneRendererPSP::camera_set_transform(RID p_camera, const Transform3D &p_transform) {
	Camera *cam = cameras.get_or_null(p_camera);
	ERR_FAIL_NULL(cam);
	cam->transform = p_transform.orthonormalized();
}

void SceneRendererPSP::camera_set_cull_mask(RID p_camera, uint32_t p_layers) {
	Camera *cam = cameras.get_or_null(p_camera);
	ERR_FAIL_NULL(cam);
	cam->cull_mask = p_layers;
}

void SceneRendererPSP::camera_set_environment(RID p_camera, RID p_env) {
	Camera *cam = cameras.get_or_null(p_camera);
	ERR_FAIL_NULL(cam);
	cam->environment = p_env;
}

void SceneRendererPSP::camera_set_use_vertical_aspect(RID p_camera, bool p_enable) {
	Camera *cam = cameras.get_or_null(p_camera);
	ERR_FAIL_NULL(cam);
	cam->vertical_aspect = p_enable;
}

/* SCENARIO */

void SceneRendererPSP::scenario_set_environment(RID p_scenario, RID p_environment) {
	Scenario *scenario = scenarios.get_or_null(p_scenario);
	ERR_FAIL_NULL(scenario);
	scenario->environment = p_environment;
}

void SceneRendererPSP::scenario_set_fallback_environment(RID p_scenario, RID p_environment) {
	Scenario *scenario = scenarios.get_or_null(p_scenario);
	ERR_FAIL_NULL(scenario);
	scenario->fallback_environment = p_environment;
}

RID SceneRendererPSP::scenario_get_environment(RID p_scenario) {
	const Scenario *scenario = scenarios.get_or_null(p_scenario);
	ERR_FAIL_NULL_V(scenario, RID());
	return scenario->environment;
}

/* INSTANCES */

void SceneRendererPSP::instance_set_base(RID p_instance, RID p_base) {
	Instance *instance = instances.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	instance->base = p_base;
	instance->base_type = p_base.is_valid() ? RSG::utilities->get_base_type(p_base) : RSE::INSTANCE_NONE;
	_update_probe_instance(instance);
	instance->light_dirty = true;
	if (instance->base_type == RSE::INSTANCE_MESH) {
		// Convert it while loading, not when it comes into view.
		MeshStoragePSP::get_singleton()->get_geometry(p_base);
	}
}

void SceneRendererPSP::_instance_leave_scenario(Instance *p_instance) {
	if (!p_instance->scenario) {
		return;
	}
	LocalVector<Instance *> &list = p_instance->scenario->instances;
	list[p_instance->scenario_index] = list[list.size() - 1];
	list[p_instance->scenario_index]->scenario_index = p_instance->scenario_index;
	list.resize(list.size() - 1);
	p_instance->scenario = nullptr;
}

void SceneRendererPSP::instance_set_scenario(RID p_instance, RID p_scenario) {
	Instance *instance = instances.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	_instance_leave_scenario(instance);
	Scenario *scenario = scenarios.get_or_null(p_scenario);
	if (scenario) {
		instance->scenario = scenario;
		instance->scenario_index = scenario->instances.size();
		instance->light_dirty = true;
		scenario->instances.push_back(instance);
	}
}

void SceneRendererPSP::instance_set_layer_mask(RID p_instance, uint32_t p_mask) {
	Instance *instance = instances.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	instance->layers = p_mask;
}

void SceneRendererPSP::instance_set_pivot_data(RID p_instance, float p_sorting_offset, bool p_use_aabb_center) {
	Instance *instance = instances.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	instance->sorting_offset = p_sorting_offset;
}

void SceneRendererPSP::instance_set_transform(RID p_instance, const Transform3D &p_transform) {
	Instance *instance = instances.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	if (instance->reflection && !instance->transform.is_equal_approx(p_transform)) {
		instance->reflection->next_face = 0;
	}
	instance->transform = p_transform;
	instance->mirrored = p_transform.basis.rows[0].dot(p_transform.basis.rows[1].cross(p_transform.basis.rows[2])) < 0.0f;
	instance->light_dirty = true;
}

void SceneRendererPSP::instance_set_surface_override_material(RID p_instance, int p_surface, RID p_material) {
	Instance *instance = instances.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	while ((int)instance->materials.size() <= p_surface) {
		instance->materials.push_back(RID());
	}
	instance->materials[p_surface] = p_material;
}

void SceneRendererPSP::instance_set_visible(RID p_instance, bool p_visible) {
	Instance *instance = instances.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	instance->visible = p_visible;
}

void SceneRendererPSP::instance_geometry_set_transparency(RID p_instance, float p_transparency) {
	Instance *instance = instances.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	instance->transparency = p_transparency;
}

void SceneRendererPSP::instance_set_custom_aabb(RID p_instance, AABB p_aabb) {
	Instance *instance = instances.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	instance->custom_aabb = p_aabb;
}

void SceneRendererPSP::instance_geometry_set_material_override(RID p_instance, RID p_material) {
	Instance *instance = instances.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	instance->material_override = p_material;
}

void SceneRendererPSP::instance_geometry_set_visibility_range(RID p_instance, float p_min, float p_max, float p_min_margin, float p_max_margin, RSE::VisibilityRangeFadeMode p_fade_mode) {
	Instance *instance = instances.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	instance->range_begin = p_min;
	instance->range_end = p_max;
}

void SceneRendererPSP::instance_geometry_set_lightmap(RID p_instance, RID p_lightmap, const Rect2 &p_lightmap_uv_scale, int p_slice_index) {
	Instance *instance = instances.get_or_null(p_instance);
	ERR_FAIL_NULL(instance);
	instance->lightmap = p_lightmap;
	instance->lightmap_rect = p_lightmap_uv_scale;
	instance->lightmap_slice = p_slice_index;
}

bool SceneRendererPSP::free(RID p_rid) {
	if (instances.owns(p_rid)) {
		Instance *instance = instances.get_or_null(p_rid);
		_instance_leave_scenario(instance);
		_free_reflection(instance);
		instances.free(p_rid);
		return true;
	}
	if (cameras.owns(p_rid)) {
		cameras.free(p_rid);
		return true;
	}
	if (scenarios.owns(p_rid)) {
		Scenario *scenario = scenarios.get_or_null(p_rid);
		for (Instance *instance : scenario->instances) {
			instance->scenario = nullptr;
		}
		scenarios.free(p_rid);
		return true;
	}
	if (environments.is_environment(p_rid)) {
		environments.environment_free(p_rid);
		return true;
	}
	return false;
}

/* RENDERING */

bool SceneRendererPSP::_is_visible(const Transform3D &p_transform, const AABB &p_aabb) const {
	const Vector3 half = p_aabb.size * 0.5f;
	const Vector3 center = p_transform.xform(p_aabb.position + half);
	const Basis &b = p_transform.basis;
	for (const Plane &plane : frustum) {
		// The normals point outside.
		const Vector3 &n = plane.normal;
		const float radius = Math::abs((n.x * b.rows[0][0] + n.y * b.rows[1][0] + n.z * b.rows[2][0]) * half.x) +
				Math::abs((n.x * b.rows[0][1] + n.y * b.rows[1][1] + n.z * b.rows[2][1]) * half.y) +
				Math::abs((n.x * b.rows[0][2] + n.y * b.rows[1][2] + n.z * b.rows[2][2]) * half.z);
		if (n.dot(center) - plane.d > radius) {
			return false;
		}
	}
	return true;
}

void SceneRendererPSP::_add_draws(Instance *p_instance, const MeshStoragePSP::Geometry *p_geometry, const Transform3D &p_transform, const Color &p_color) {
	static const MaterialStoragePSP::Material default_material;
	static const MaterialStoragePSP::Shader default_shader;
	const MaterialStoragePSP *storage = MaterialStoragePSP::get_singleton();

	const Vector3 center = p_transform.xform(p_geometry->aabb.get_center());
	const float depth = -(view.basis.rows[2].dot(center) + view.origin.z) - p_instance->sorting_offset;

	for (uint32_t i = 0; i < p_geometry->surfaces.size(); i++) {
		const MeshStoragePSP::Surface3D &surface = p_geometry->surfaces[i];
		if (!surface.vertices) {
			continue;
		}
		RID rid = p_instance->material_override;
		if (rid.is_null() && i < p_instance->materials.size()) {
			rid = p_instance->materials[i];
		}
		if (rid.is_null()) {
			rid = surface.material;
		}
		for (int pass = 0; pass < 4; pass++) {
			const MaterialStoragePSP::Material *material = storage->get_material(rid);
			const MaterialStoragePSP::Shader *shader = material ? storage->get_shader(material->shader) : nullptr;

			Draw draw;
			draw.instance = p_instance;
			draw.surface = &surface;
			draw.aabb = &p_geometry->aabb;
			draw.material = material ? material : &default_material;
			draw.shader = shader ? shader : &default_shader;
			draw.transform = p_transform;
			draw.color = p_color;
			draw.depth = depth;
			draws.push_back(draw);

			if (!material || material->next_pass.is_null()) {
				break;
			}
			rid = material->next_pass;
		}
	}
}

void SceneRendererPSP::_update_probe_light(Instance *p_instance) {
	p_instance->light_dirty = false;
	p_instance->has_probe_light = false;
	LightStoragePSP *storage = LightStoragePSP::get_singleton();
	for (const Instance *lightmap : lightmaps) {
		const LightStoragePSP::LightmapData *data = storage->get_lightmap(lightmap->base);
		if (!data || data->points.is_empty()) {
			continue;
		}
		Color sh[9];
		storage->lightmap_tap_sh_light(lightmap->base, lightmap->transform.xform_inv(p_instance->transform.origin), sh);
		if (sh[0].r + sh[0].g + sh[0].b <= 0.0f) {
			continue;
		}
		// The irradiance from the first two bands: ambient + n.x * sh[3] + n.y * sh[1] + n.z * sh[2].
		const Vector3 direction(sh[3].get_luminance(), sh[1].get_luminance(), sh[2].get_luminance());
		const float length = direction.length();
		const Vector3 d = length > 0.0001f ? direction / length : Vector3(0, 1, 0);
		Color ambient_light;
		Color diffuse;
		for (int i = 0; i < 3; i++) {
			const float mean = sh[0][i] * 0.886227f * data->exposure;
			const float slope = MAX((sh[3][i] * d.x + sh[1][i] * d.y + sh[2][i] * d.z) * 1.023328f * data->exposure, 0.0f);
			// The GE's lights only add on the side that faces them.
			ambient_light[i] = MAX(mean - slope * 0.25f, 0.0f);
			diffuse[i] = slope * 1.25f;
		}
		p_instance->probe_ambient = ambient_light;
		p_instance->probe_diffuse = diffuse;
		p_instance->probe_direction = lightmap->transform.basis.xform(d).normalized();
		p_instance->has_probe_light = true;
		return;
	}
}

void SceneRendererPSP::_begin_state() {
	applied_material = nullptr;
	applied_texture = nullptr;
	applied_fog = -1;
	applied_light = 0;
	sceGuSetMatrix(GU_PROJECTION, (const ScePspFMatrix4 *)&projection);
	ScePspFMatrix4 m;
	float *f = (float *)&m;
	for (int column = 0; column < 3; column++) {
		f[column * 4 + 0] = view.basis.rows[0][column];
		f[column * 4 + 1] = view.basis.rows[1][column];
		f[column * 4 + 2] = view.basis.rows[2][column];
		f[column * 4 + 3] = 0.0f;
	}
	f[12] = view.origin.x;
	f[13] = view.origin.y;
	f[14] = view.origin.z;
	f[15] = 1.0f;
	sceGuSetMatrix(GU_VIEW, &m);
	sceGuLightMode(GU_SINGLE_COLOR);
	for (int i = 0; i < 4; i++) {
		sceGuDisable(GU_LIGHT0 + i);
	}
}

// 0: none, 1: the environment's, 2: for lightmaps, 3: for blending that adds light.
void SceneRendererPSP::_set_fog(int p_mode) {
	if (!fog_enabled) {
		p_mode = 0;
	}
	if (p_mode == applied_fog) {
		return;
	}
	applied_fog = p_mode;
	if (p_mode == 0) {
		sceGuDisable(GU_FOG);
		return;
	}
	sceGuEnable(GU_FOG);
	sceGuFog(fog_begin, fog_end, p_mode == 1 ? fog_color : (p_mode == 2 ? 0x808080 : 0));
}

void SceneRendererPSP::_set_model_matrix(const Transform3D &p_transform) {
	ScePspFMatrix4 m;
	float *f = (float *)&m;
	for (int column = 0; column < 3; column++) {
		f[column * 4 + 0] = p_transform.basis.rows[0][column];
		f[column * 4 + 1] = p_transform.basis.rows[1][column];
		f[column * 4 + 2] = p_transform.basis.rows[2][column];
		f[column * 4 + 3] = 0.0f;
	}
	f[12] = p_transform.origin.x;
	f[13] = p_transform.origin.y;
	f[14] = p_transform.origin.z;
	f[15] = 1.0f;
	sceGuSetMatrix(GU_MODEL, &m);
}

void SceneRendererPSP::_apply_material(const Draw &p_draw) {
	const MaterialStoragePSP::Material *m = p_draw.material;
	const MaterialStoragePSP::Shader *s = p_draw.shader;
	if (m == applied_material) {
		return;
	}
	applied_material = m;

	const bool transparent_pass = s->alpha || p_draw.instance->transparency > 0.0f;
	if (transparent_pass && s->blend != GuContext::BLEND_DISABLED) {
		sceGuEnable(GU_BLEND);
		gu->send_blend(s->blend);
	} else {
		sceGuDisable(GU_BLEND);
	}
	sceGuDepthMask(s->depth_draw_never || (transparent_pass && !s->depth_draw_always) ? GU_TRUE : GU_FALSE);
	sceGuDepthFunc(s->no_depth_test ? GU_ALWAYS : GU_LEQUAL);
	if (s->alpha_scissor) {
		sceGuEnable(GU_ALPHA_TEST);
		sceGuAlphaFunc(GU_GEQUAL, CLAMP((int)(m->alpha_scissor * 255.0f), 1, 255), 0xFF);
	} else {
		sceGuDisable(GU_ALPHA_TEST);
	}
	_set_fog(s->no_fog ? 0 : (s->blend == GuContext::BLEND_ADD || s->blend == GuContext::BLEND_SUB ? 3 : 1));

	const TextureStoragePSP::Texture *texture = m->texture.is_valid() ? TextureStoragePSP::get_singleton()->get_texture(m->texture) : nullptr;
	const GuTexture *t = texture && texture->gu.data && (p_draw.surface->vertex_type & GU_TEXTURE_32BITF) ? &texture->gu : nullptr;
	if (!t) {
		sceGuDisable(GU_TEXTURE_2D);
		return;
	}
	sceGuEnable(GU_TEXTURE_2D);
	if (t != applied_texture) {
		applied_texture = t;
		gu->send_texture(t);
		const int wrap = t->can_wrap() ? GU_REPEAT : GU_CLAMP;
		sceGuTexWrap(wrap, wrap);
	}
	const int filter = s->nearest ? GU_NEAREST : GU_LINEAR;
	sceGuTexFilter(filter, filter);
	const float scale_u = (float)t->content_w / (1 << t->log2_w);
	const float scale_v = (float)t->content_h / (1 << t->log2_h);
	sceGuTexScale(m->uv_scale[0] * scale_u, m->uv_scale[1] * scale_v);
	// Large offsets, from scrolling for a long time, lose precision in the GE's 24-bit floats.
	const float u = m->uv_offset[0];
	const float v = m->uv_offset[1];
	sceGuTexOffset((t->can_wrap() ? u - floorf(u) : u) * scale_u, (t->can_wrap() ? v - floorf(v) : v) * scale_v);
}

void SceneRendererPSP::_apply_light(const Draw &p_draw) {
	const MaterialStoragePSP::Material *m = p_draw.material;
	const MaterialStoragePSP::Shader *s = p_draw.shader;
	Instance *instance = p_draw.instance;
	Color albedo = m->albedo * p_draw.color;
	albedo.a *= 1.0f - instance->transparency;
	if (m->metallic > 0.0f && !s->unshaded) {
		// Metal only shows reflections.
		const float diffuse = 1.0f - m->metallic;
		albedo = Color(albedo.r * diffuse, albedo.g * diffuse, albedo.b * diffuse, albedo.a);
		if (s->alpha && _get_draw_probe(p_draw)) {
			albedo.a = 1.0f - (1.0f - albedo.a) / MAX(1.0f - albedo.a * m->metallic, 0.001f); // The reflection covers the rest.
		}
	}
	const bool has_colors = p_draw.surface->has_colors;
	const bool lit = !s->unshaded && instance->lightmap.is_null() && (p_draw.surface->vertex_type & GU_NORMAL_8BIT);

	if (!lit) {
		if (!has_colors) {
			sceGuDisable(GU_LIGHTING);
			sceGuColor(GuContext::pack_color(albedo));
			return;
		}
		// The GE uses vertex colors instead of the material's. To multiply both, the
		// material's is given as ambient light.
		applied_light = 0;
		sceGuEnable(GU_LIGHTING);
		sceGuColorMaterial(GU_AMBIENT);
		sceGuModelColor(0, 0xFFFFFFFF, 0, 0);
		sceGuAmbientColor(0xFFFFFFFF);
		sceGuAmbient(GuContext::pack_color(s->vertex_color || albedo != Color(1, 1, 1, 1) ? albedo : Color(1, 1, 1, 1)));
		for (int i = 0; i < 4; i++) {
			sceGuDisable(GU_LIGHT0 + i);
		}
		return;
	}

	if (instance->light_dirty) {
		_update_probe_light(instance);
	}

	struct LightValue {
		int type;
		Vector3 position;
		Color color; // Linear.
		float range;
		float weight;
	};
	LightValue values[4];
	int count = 0;
	Color total = instance->has_probe_light ? instance->probe_ambient : ambient;
	if (!instance->has_probe_light && !reflecting.is_empty()) {
		const Instance *probe = _find_probe(instance, p_draw.transform.origin);
		const LightStoragePSP::ReflectionProbe *data = probe ? LightStoragePSP::get_singleton()->get_reflection_probe(probe->base) : nullptr;
		if (data && data->ambient_mode == RSE::REFLECTION_PROBE_AMBIENT_ENVIRONMENT) {
			total = probe->reflection->average;
		} else if (data && data->ambient_mode == RSE::REFLECTION_PROBE_AMBIENT_COLOR) {
			total = to_linear(data->ambient_color, data->ambient_energy);
		}
	}
	if (instance->has_probe_light) {
		values[count++] = { GU_DIRECTIONAL, instance->probe_direction, instance->probe_diffuse, 0.0f, 1000.0f };
	}
	// Without lamps and light probes, the light is the same for everything.
	bool common = !has_colors && !s->emission && !instance->has_probe_light && total == ambient;
	if (common && applied_light == instance->layers) {
		const uint32_t base = GuContext::pack_color(albedo);
		sceGuEnable(GU_LIGHTING);
		sceGuModelColor(0xFF000000, base, base, 0);
		sceGuAmbientColor(base);
		return;
	}
	const LightStoragePSP *storage = LightStoragePSP::get_singleton();
	for (const Instance *light_instance : lights) {
		const LightStoragePSP::Light *light = storage->get_light(light_instance->base);
		if (!light || !(light->cull_mask & instance->layers) || light->negative) {
			continue;
		}
		const float energy = light->params[RSE::LIGHT_PARAM_ENERGY];
		LightValue value;
		value.color = to_linear(light->color, energy);
		value.range = 0.0f;
		value.weight = energy;
		if (light->type == RSE::LIGHT_DIRECTIONAL) {
			value.type = GU_DIRECTIONAL;
			value.position = light_instance->transform.basis.get_column(2).normalized();
			value.weight = 100.0f;
		} else {
			value.type = GU_POINTLIGHT; // Spot lights too.
			common = false;
			value.position = light_instance->transform.origin;
			value.range = MAX(light->params[RSE::LIGHT_PARAM_RANGE], 0.001f);
			const float distance = value.position.distance_to(p_draw.transform.origin);
			if (distance > value.range * 1.5f) {
				continue;
			}
			value.weight *= 1.0f - distance / (value.range * 1.5f);
		}
		if (count < 4) {
			values[count++] = value;
		} else {
			int weakest = 0;
			for (int i = 1; i < 4; i++) {
				if (values[i].weight < values[weakest].weight) {
					weakest = i;
				}
			}
			if (values[weakest].weight < value.weight) {
				values[weakest] = value;
			}
		}
	}

	applied_light = common ? instance->layers : 0;
	sceGuEnable(GU_LIGHTING);
	const uint32_t base = has_colors ? 0xFFFFFFFF : GuContext::pack_color(albedo);
	const Color tint = has_colors ? albedo : Color(1, 1, 1, 1);
	const Color ambient_srgb = to_srgb(total);
	Color ambient_color = ambient_srgb * tint;
	ambient_color.a = tint.a;
	sceGuColorMaterial(has_colors ? (GU_AMBIENT | GU_DIFFUSE) : 0);
	Color emission(0, 0, 0, 1);
	if (s->emission) {
		// Like the lights: what it adds to a typical amount of light.
		Color lit = total;
		for (int i = 0; i < count; i++) {
			lit += values[i].color * 0.5f;
		}
		emission = to_srgb(lit + to_linear(m->emission, m->emission_energy)) - to_srgb(lit);
	}
	sceGuModelColor(GuContext::pack_color(emission), base, base, 0);
	sceGuAmbientColor(base);
	sceGuAmbient(GuContext::pack_color(ambient_color));
	for (int i = 0; i < 4; i++) {
		if (i >= count) {
			sceGuDisable(GU_LIGHT0 + i);
			continue;
		}
		const LightValue &value = values[i];
		sceGuEnable(GU_LIGHT0 + i);
		const ScePspFVector3 position = { value.position.x, value.position.y, value.position.z };
		sceGuLight(i, value.type, GU_DIFFUSE, &position);
		// Lights add up in sRGB, so give each one what it adds to the ambient light.
		Color diffuse = (to_srgb(total + value.color) - ambient_srgb) * tint;
		sceGuLightColor(i, GU_DIFFUSE, GuContext::pack_color(diffuse));
		if (value.type == GU_POINTLIGHT) {
			// 1/8 of the light is left at the end of the range.
			sceGuLightAtt(i, 1.0f, 0.0f, 7.0f / (value.range * value.range));
		} else {
			sceGuLightAtt(i, 1.0f, 0.0f, 0.0f);
		}
	}
}

static int vertex_stride(int p_vertex_type) {
	return 12 + ((p_vertex_type & GU_TEXTURE_32BITF) ? 8 : 0) + ((p_vertex_type & GU_COLOR_8888) == GU_COLOR_8888 ? 4 : 0) + ((p_vertex_type & GU_NORMAL_8BIT) ? 4 : 0);
}

// Decides what of a surface is drawn: skips the parts outside of the screen, and cuts what the GE can't draw.
// It only clips at the near plane: a triangle with a corner outside of its 4096 x 4096 pixels of drawing space
// vanishes as a whole, which happens to everything large that passes the camera.
// Returns false if the surface can be drawn as it is.
bool SceneRendererPSP::_clip(const Draw &p_draw, const Transform3D &p_transform, const void *p_vertices, int p_vertex_type) {
	const MeshStoragePSP::Surface3D &surface = *p_draw.surface;
	if (surface.primitive != GU_TRIANGLES) {
		return false;
	}
	const bool split = !surface.clusters.is_empty();
	{
		// Most things are small and not at the edge. A box around them tells, without calculating the matrix below.
		const Vector3 half = p_draw.aabb->size * 0.5f;
		const Vector3 center = p_transform.xform(p_draw.aabb->position + half);
		float reach[3];
		for (int row = 0; row < 3; row++) {
			const Vector3 &r = p_transform.basis.rows[row];
			reach[row] = Math::abs(r.x) * half.x + Math::abs(r.y) * half.y + Math::abs(r.z) * half.z;
		}
		bool inside = true;
		for (int i = 0; i < 5; i++) {
			const float *p = inside_guard[i];
			const float *r = inside_guard_reach[i];
			if (p[0] * center.x + p[1] * center.y + p[2] * center.z + p[3] < r[0] * reach[0] + r[1] * reach[1] + r[2] * reach[2]) {
				inside = false;
				break;
			}
		}
		if (inside) {
			return false;
		}
	}
	// From the mesh to clip space.
	float m[4][4];
	for (int row = 0; row < 4; row++) {
		const float *v = view_projection[row];
		for (int i = 0; i < 3; i++) {
			m[row][i] = v[0] * p_transform.basis.rows[0][i] + v[1] * p_transform.basis.rows[1][i] + v[2] * p_transform.basis.rows[2][i];
		}
		m[row][3] = v[0] * p_transform.origin.x + v[1] * p_transform.origin.y + v[2] * p_transform.origin.z + v[3];
	}
	static constexpr int PLANES = 5;
	float planes[PLANES][4]; // Positive inside of what the GE can draw.
	float screen[PLANES][4]; // The same for what is visible.
	float planes_reach[PLANES][3]; // How far a box of size 1 reaches towards each.
	float screen_reach[PLANES][3];
	for (int i = 0; i < 4; i++) {
		planes[0][i] = screen[0][i] = m[3][i] + m[2][i];
		planes[1][i] = m[3][i] * guard_x + m[0][i];
		planes[2][i] = m[3][i] * guard_x - m[0][i];
		planes[3][i] = m[3][i] * guard_y + m[1][i];
		planes[4][i] = m[3][i] * guard_y - m[1][i];
		screen[1][i] = m[3][i] + m[0][i];
		screen[2][i] = m[3][i] - m[0][i];
		screen[3][i] = m[3][i] + m[1][i];
		screen[4][i] = m[3][i] - m[1][i];
	}
	for (int i = 0; i < PLANES; i++) {
		for (int k = 0; k < 3; k++) {
			planes_reach[i][k] = Math::abs(planes[i][k]);
			screen_reach[i][k] = Math::abs(screen[i][k]);
		}
	}
	// 1: can be drawn as it is, -1: not on the screen, 0: has to be looked at.
	const auto test = [&](const Vector3 &p_center, const Vector3 &p_half) {
		for (int i = 0; i < PLANES; i++) {
			const float *p = screen[i];
			const float *r = screen_reach[i];
			if (p[0] * p_center.x + p[1] * p_center.y + p[2] * p_center.z + p[3] < -(r[0] * p_half.x + r[1] * p_half.y + r[2] * p_half.z)) {
				return -1;
			}
		}
		for (int i = 0; i < PLANES; i++) {
			const float *p = planes[i];
			const float *r = planes_reach[i];
			if (p[0] * p_center.x + p[1] * p_center.y + p[2] * p_center.z + p[3] < r[0] * p_half.x + r[1] * p_half.y + r[2] * p_half.z) {
				return 0;
			}
		}
		return 1;
	};
	const uint32_t count = surface.indices ? surface.index_count : surface.vertex_count;
	MeshStoragePSP::Cluster whole;
	whole.half = p_draw.aabb->size * 0.5f;
	whole.center = p_draw.aabb->position + whole.half;
	whole.count = count - count % 3;
	if (test(whole.center, whole.half) == 1) {
		return false;
	}

	const int stride = vertex_stride(p_vertex_type);
	const uint8_t *data = (const uint8_t *)p_vertices;
	const auto add_run = [this](uint32_t p_start, uint32_t p_count) {
		if (!clip_runs.is_empty() && clip_runs[clip_runs.size() - 1].start + clip_runs[clip_runs.size() - 1].count == p_start) {
			clip_runs[clip_runs.size() - 1].count += p_count;
		} else {
			clip_runs.push_back({ p_start, p_count });
		}
	};

	struct Vertex {
		float position[3];
		float uv[2];
		float color[4];
		float normal[3];
		float distance;
	};
	static constexpr int FLOATS = 12; // All but the distance.
	static constexpr uint32_t MAX_BYTES = 32 * 1024; // A third of the display list.
	const bool has_uv = p_vertex_type & GU_TEXTURE_32BITF;
	const bool has_color = (p_vertex_type & GU_COLOR_8888) == GU_COLOR_8888;
	const bool has_normal = p_vertex_type & GU_NORMAL_8BIT;

	// Neighboring triangles share corners. Which planes each is outside of: those of the guard band, then those of the screen.
	struct Tested {
		uint32_t corner;
		uint32_t code;
	};
	static constexpr uint32_t TESTED = 64;
	Tested tested[TESTED];
	for (Tested &t : tested) {
		t.corner = UINT32_MAX;
	}

	clip_runs.clear();
	clip_vertices.clear();
	const uint32_t cluster_count = split ? surface.clusters.size() : 1;
	for (uint32_t c = 0; c < cluster_count; c++) {
		const MeshStoragePSP::Cluster &cluster = split ? surface.clusters[c] : whole;
		if (split) {
			const int result = test(cluster.center, cluster.half);
			if (result == -1) {
				continue;
			}
			if (result == 1) {
				add_run(cluster.start, cluster.count);
				continue;
			}
		}
		for (uint32_t i = cluster.start; i < cluster.start + cluster.count; i += 3) {
			uint32_t corners[3];
			uint32_t any = 0;
			uint32_t all = 0xFFFF;
			for (int j = 0; j < 3; j++) {
				const uint32_t corner = surface.indices ? surface.indices[i + j] : i + j;
				corners[j] = corner;
				Tested &known = tested[corner % TESTED];
				if (known.corner != corner) {
					const float *v = (const float *)(data + (corner + 1) * stride - 12);
					const float x = m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2] + m[0][3];
					const float y = m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2] + m[1][3];
					const float z = m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2] + m[2][3];
					const float w = m[3][0] * v[0] + m[3][1] * v[1] + m[3][2] * v[2] + m[3][3];
					const float wide = w * guard_x;
					const float high = w * guard_y;
					known.corner = corner;
					known.code = (z < -w) | (x < -wide) << 1 | (x > wide) << 2 | (y < -high) << 3 | (y > high) << 4 |
							(x < -w) << 5 | (x > w) << 6 | (y < -w) << 7 | (y > w) << 8;
				}
				any |= known.code;
				all &= known.code;
			}
			// With all corners beyond the same edge, nothing of it is on the screen.
			if (all) {
				continue;
			}
			const uint32_t outside = any & ((1 << PLANES) - 1);
			if (!outside) {
				add_run(i, 3);
				continue;
			}

			Vertex buffers[2][3 + PLANES];
			Vertex *polygon = buffers[0];
			Vertex *next = buffers[1];
			int size = 3;
			for (int j = 0; j < 3; j++) {
				const uint8_t *source = data + corners[j] * stride;
				Vertex &v = polygon[j];
				v = Vertex();
				if (has_uv) {
					memcpy(v.uv, source, 8);
					source += 8;
				}
				if (has_color) {
					for (int k = 0; k < 4; k++) {
						v.color[k] = source[k];
					}
					source += 4;
				}
				if (has_normal) {
					for (int k = 0; k < 3; k++) {
						v.normal[k] = ((const int8_t *)source)[k];
					}
					source += 4;
				}
				memcpy(v.position, source, 12);
			}
			for (int j = 0; j < PLANES && size; j++) {
				if (!(outside & (1 << j))) {
					continue;
				}
				const float *p = planes[j];
				for (int k = 0; k < size; k++) {
					const float *v = polygon[k].position;
					polygon[k].distance = p[0] * v[0] + p[1] * v[1] + p[2] * v[2] + p[3];
				}
				int kept = 0;
				for (int k = 0; k < size; k++) {
					const Vertex &a = polygon[k];
					const Vertex &b = polygon[(k + 1) % size];
					if (a.distance >= 0.0f) {
						next[kept++] = a;
					}
					if ((a.distance >= 0.0f) != (b.distance >= 0.0f)) {
						// Always from the inside, so that neighbors get the very same point.
						const Vertex &from = a.distance >= 0.0f ? a : b;
						const Vertex &to = a.distance >= 0.0f ? b : a;
						const float t = from.distance / (from.distance - to.distance);
						Vertex &v = next[kept++];
						for (int f = 0; f < FLOATS; f++) {
							((float *)&v)[f] = ((const float *)&from)[f] + (((const float *)&to)[f] - ((const float *)&from)[f]) * t;
						}
					}
				}
				SWAP(polygon, next);
				size = kept;
			}
			if (size < 3 || clip_vertices.size() + (size - 2) * 3 * stride > MAX_BYTES) {
				continue;
			}
			uint32_t at = clip_vertices.size();
			clip_vertices.resize(at + (size - 2) * 3 * stride);
			uint8_t *out = clip_vertices.ptr() + at;
			for (int j = 1; j + 1 < size; j++) {
				for (const int k : { 0, j, j + 1 }) {
					const Vertex &v = polygon[k];
					if (has_uv) {
						memcpy(out, v.uv, 8);
						out += 8;
					}
					if (has_color) {
						for (int f = 0; f < 4; f++) {
							out[f] = (uint8_t)(v.color[f] + 0.5f);
						}
						out += 4;
					}
					if (has_normal) {
						for (int f = 0; f < 3; f++) {
							((int8_t *)out)[f] = (int8_t)v.normal[f];
						}
						out[3] = 0;
						out += 4;
					}
					memcpy(out, v.position, 12);
					out += 12;
				}
			}
		}
	}
	return true;
}

void SceneRendererPSP::_draw_surface(const MeshStoragePSP::Surface3D &p_surface, const void *p_vertices, int p_vertex_type, bool p_clipped) {
	// A command takes 65535 vertices at most. Only triangle lists can be that long.
	static constexpr uint32_t MAX_COUNT = 65532;
	if (p_clipped) {
		const int stride = vertex_stride(p_vertex_type);
		for (const Run &run : clip_runs) {
			for (uint32_t i = 0; i < run.count; i += MAX_COUNT) {
				const int count = MIN(run.count - i, MAX_COUNT);
				if (p_surface.indices) {
					sceGuDrawArray(GU_TRIANGLES, p_vertex_type | GU_INDEX_16BIT | GU_TRANSFORM_3D, count, p_surface.indices + run.start + i, p_vertices);
				} else {
					sceGuDrawArray(GU_TRIANGLES, p_vertex_type | GU_TRANSFORM_3D, count, nullptr, (const uint8_t *)p_vertices + (run.start + i) * stride);
				}
			}
			gu->count_draw(run.count);
		}
		if (!clip_vertices.is_empty()) {
			void *copy = sceGuGetMemory(clip_vertices.size()); // Uncached, a part of the display list.
			memcpy(copy, clip_vertices.ptr(), clip_vertices.size());
			sceGuDrawArray(GU_TRIANGLES, p_vertex_type | GU_TRANSFORM_3D, clip_vertices.size() / stride, nullptr, copy);
			gu->count_draw(clip_vertices.size() / stride);
		}
		return;
	}
	if (p_surface.indices) {
		for (uint32_t i = 0; i < p_surface.index_count; i += MAX_COUNT) {
			sceGuDrawArray(p_surface.primitive, p_vertex_type | GU_INDEX_16BIT | GU_TRANSFORM_3D, MIN(p_surface.index_count - i, MAX_COUNT), p_surface.indices + i, p_vertices);
		}
		gu->count_draw(p_surface.index_count);
	} else {
		sceGuDrawArray(p_surface.primitive, p_vertex_type | GU_TRANSFORM_3D, p_surface.vertex_count, nullptr, p_vertices);
		gu->count_draw(p_surface.vertex_count);
	}
}

void SceneRendererPSP::_draw(const Draw &p_draw) {
	Transform3D transform = p_draw.transform;
	if (p_draw.shader->billboard) {
		const Vector3 scale = transform.basis.get_scale_abs();
		Basis facing = camera->transform.basis;
		if (p_draw.shader->billboard == 2) {
			const Vector3 back = facing.get_column(2);
			const Vector3 right = Vector3(0, 1, 0).cross(back).normalized();
			facing = Basis(right, Vector3(0, 1, 0), right.cross(Vector3(0, 1, 0)));
		}
		transform.basis = facing;
		transform.basis.scale_local(scale);
	}
	const bool clipped = _clip(p_draw, transform, p_draw.surface->vertices, p_draw.surface->vertex_type);
	if (gu->reserve_list(clipped ? _get_clip_list_size() : 0)) {
		_begin_state();
	}
	_apply_material(p_draw);
	_apply_light(p_draw);

	const RSE::CullMode cull = p_draw.shader->cull;
	if (cull == RSE::CULL_MODE_DISABLED) {
		sceGuDisable(GU_CULL_FACE);
	} else {
		sceGuEnable(GU_CULL_FACE);
		sceGuFrontFace((cull == RSE::CULL_MODE_FRONT) != p_draw.instance->mirrored ? GU_CCW : GU_CW);
	}

	_set_model_matrix(transform);
	_draw_surface(*p_draw.surface, p_draw.surface->vertices, p_draw.surface->vertex_type, clipped);
}

// Multiplies what was drawn with the lightmaps. The GE has a single texture unit.
void SceneRendererPSP::_draw_lightmaps() {
	bool begun = false;
	RID last_lightmap;
	const TextureStoragePSP::Texture *texture = nullptr;
	const GuTexture *applied = nullptr;
	for (const Draw *draw : opaque) {
		const Instance *instance = draw->instance;
		if (instance->lightmap.is_null() || !draw->surface->lightmap_vertices || draw->shader->unshaded || draw->shader->depth_draw_never) {
			continue;
		}
		if (instance->lightmap != last_lightmap) {
			last_lightmap = instance->lightmap;
			texture = nullptr;
			const Instance *lightmap = instances.get_or_null(instance->lightmap);
			const LightStoragePSP::LightmapData *data = lightmap ? LightStoragePSP::get_singleton()->get_lightmap(lightmap->base) : nullptr;
			if (data) {
				if (TextureStoragePSP::get_singleton()->has_pending_lightmaps()) {
					TextureStoragePSP::get_singleton()->finish_lightmap(data->texture);
				}
				texture = TextureStoragePSP::get_singleton()->get_texture(data->texture);
			}
		}
		if (!texture || instance->lightmap_slice < 0 || instance->lightmap_slice >= (int)texture->layers.size()) {
			continue;
		}
		const GuTexture &layer = texture->layers[instance->lightmap_slice];
		if (!layer.data) {
			continue;
		}
		// The same cuts as before, or the depths would differ.
		const int vertex_type = GU_TEXTURE_32BITF | GU_VERTEX_32BITF;
		const bool clipped = _clip(*draw, draw->transform, draw->surface->lightmap_vertices, vertex_type);
		if (gu->reserve_list(clipped ? _get_clip_list_size() : 0)) {
			_begin_state();
			begun = false;
		}
		if (!begun) {
			begun = true;
			applied = nullptr;
			applied_material = nullptr;
			applied_texture = nullptr;
			sceGuDisable(GU_LIGHTING);
			sceGuDisable(GU_ALPHA_TEST);
			sceGuColor(0xFFFFFFFF);
			sceGuEnable(GU_TEXTURE_2D);
			sceGuEnable(GU_BLEND);
			sceGuBlendFunc(GU_ADD, GU_DST_COLOR, GU_SRC_COLOR, 0, 0); // 2 * source * destination.
			sceGuDepthFunc(GU_EQUAL);
			sceGuDepthMask(GU_TRUE);
			sceGuTexFilter(GU_LINEAR, GU_LINEAR);
			_set_fog(2);
		}
		if (applied != &layer) {
			applied = &layer;
			gu->send_texture(&layer);
			sceGuTexWrap(GU_CLAMP, GU_CLAMP);
		}
		const float scale_u = (float)layer.content_w / (1 << layer.log2_w);
		const float scale_v = (float)layer.content_h / (1 << layer.log2_h);
		const Rect2 &rect = instance->lightmap_rect;
		sceGuTexScale(rect.size.x * scale_u, rect.size.y * scale_v);
		sceGuTexOffset(rect.position.x * scale_u, rect.position.y * scale_v);
		if (draw->shader->cull == RSE::CULL_MODE_DISABLED) {
			sceGuDisable(GU_CULL_FACE);
		} else {
			sceGuEnable(GU_CULL_FACE);
			sceGuFrontFace((draw->shader->cull == RSE::CULL_MODE_FRONT) != instance->mirrored ? GU_CCW : GU_CW);
		}
		_set_model_matrix(draw->transform);
		_draw_surface(*draw->surface, draw->surface->lightmap_vertices, vertex_type, clipped);
	}
}

// Returns the color behind everything.
Color SceneRendererPSP::_setup_environment(RID p_environment, bool &r_has_background) {
	Color result;
	ambient = Color(0, 0, 0);
	fog_enabled = false;
	if (environments.is_environment(p_environment)) {
		const RSE::EnvironmentBG background = environments.environment_get_background(p_environment);
		const Color bg_color = to_srgb(to_linear(environments.environment_get_bg_color(p_environment), environments.environment_get_bg_energy_multiplier(p_environment)));
		if (background == RSE::ENV_BG_COLOR) {
			r_has_background = true;
			result = bg_color;
		}
		const RSE::EnvironmentAmbientSource source = environments.environment_get_ambient_source(p_environment);
		const float energy = environments.environment_get_ambient_light_energy(p_environment);
		if (source == RSE::ENV_AMBIENT_SOURCE_BG && background == RSE::ENV_BG_COLOR) {
			ambient = to_linear(bg_color, energy);
		} else if (source != RSE::ENV_AMBIENT_SOURCE_DISABLED) {
			ambient = to_linear(environments.environment_get_ambient_light(p_environment), energy);
		}
		if (environments.environment_get_fog_enabled(p_environment)) {
			fog_enabled = true;
			fog_color = GuContext::pack_color(to_srgb(to_linear(environments.environment_get_fog_light_color(p_environment), environments.environment_get_fog_light_energy(p_environment)))) & 0xFFFFFF;
			if (environments.environment_get_fog_mode(p_environment) == RSE::ENV_FOG_MODE_DEPTH) {
				fog_begin = environments.environment_get_fog_depth_begin(p_environment);
				fog_end = environments.environment_get_fog_depth_end(p_environment);
			} else {
				// The GE's fog is linear. Same slope at the start as the exponential one.
				fog_begin = 0.0f;
				fog_end = 1.5f / MAX(environments.environment_get_fog_density(p_environment), 0.0001f);
			}
			if (fog_end <= fog_begin) {
				fog_end = fog_begin + 0.01f;
			}
		}
	}
	return result;
}

// Draws what the camera sees.
void SceneRendererPSP::_render(const Scenario *p_scenario, Size2i p_size) {
	// Camera.
	const float aspect = (float)p_size.x / p_size.y;
	switch (camera->type) {
		case Camera::PERSPECTIVE:
			projection.set_perspective(camera->fov, aspect, camera->z_near, camera->z_far, !camera->vertical_aspect);
			break;
		case Camera::ORTHOGONAL:
			projection.set_orthogonal(camera->size, aspect, camera->z_near, camera->z_far, !camera->vertical_aspect);
			break;
		case Camera::FRUSTUM:
			projection.set_frustum(camera->size, aspect, camera->offset, camera->z_near, camera->z_far, !camera->vertical_aspect);
			break;
	}
	view = camera->transform.affine_inverse();
	// The screen is in the middle of the drawing space, a viewport somewhere on the screen. With some distance to the edge.
	guard_x = MAX((2048 - 480 / 2) * 0.9f / (p_size.x * 0.5f), 1.0f);
	guard_y = MAX((2048 - 272 / 2) * 0.9f / (p_size.y * 0.5f), 1.0f);
	for (int i = 0; i < 4; i++) {
		float rows[4];
		for (int row = 0; row < 4; row++) {
			rows[row] = i == 3 ? projection.columns[3][row] : 0.0f;
			for (int k = 0; k < 3; k++) {
				rows[row] += projection.columns[k][row] * (i == 3 ? view.origin[k] : view.basis.rows[k][i]);
			}
		}
		for (int row = 0; row < 4; row++) {
			view_projection[row][i] = rows[row];
		}
		inside_guard[0][i] = rows[3] + rows[2];
		for (int axis = 0; axis < 2; axis++) {
			const float guard = rows[3] * (axis ? guard_y : guard_x);
			inside_guard[1 + axis * 2][i] = guard + rows[axis];
			inside_guard[2 + axis * 2][i] = guard - rows[axis];
		}
	}
	for (int i = 0; i < 5; i++) {
		for (int k = 0; k < 3; k++) {
			inside_guard_reach[i][k] = Math::abs(inside_guard[i][k]);
		}
	}
	const Vector<Plane> planes = projection.get_projection_planes(camera->transform);
	for (int i = 0; i < 6; i++) {
		frustum[i] = planes[i];
	}

	// Collect.
	draws.clear();
	opaque.clear();
	transparent.clear();
	lights.clear();
	lightmaps.clear();
	reflecting.clear();
	for (Instance *instance : p_scenario->instances) {
		if (instance->visible) {
			if (instance->base_type == RSE::INSTANCE_LIGHT) {
				lights.push_back(instance);
			} else if (instance->base_type == RSE::INSTANCE_LIGHTMAP) {
				lightmaps.push_back(instance);
			} else if (instance->reflection && instance->reflection->ready) {
				reflecting.push_back(instance);
			}
		}
	}
	MeshStoragePSP *meshes = MeshStoragePSP::get_singleton();
	for (Instance *instance : p_scenario->instances) {
		if (!instance->visible || !(instance->layers & camera->cull_mask) || instance->transparency >= 1.0f) {
			continue;
		}
		if (instance->base_type != RSE::INSTANCE_MESH && instance->base_type != RSE::INSTANCE_MULTIMESH) {
			continue;
		}
		if (instance->range_begin > 0.0f || instance->range_end > 0.0f) {
			const float distance = instance->transform.origin.distance_to(camera->transform.origin);
			if (distance < instance->range_begin || (instance->range_end > 0.0f && distance > instance->range_end)) {
				continue;
			}
		}
		if (instance->base_type == RSE::INSTANCE_MESH) {
			const MeshStoragePSP::Geometry *geometry = meshes->get_geometry(instance->base);
			if (geometry && _is_visible(instance->transform, instance->custom_aabb.has_volume() ? instance->custom_aabb : geometry->aabb)) {
				_add_draws(instance, geometry, instance->transform, Color(1, 1, 1, 1));
			}
			continue;
		}
		const MeshStoragePSP::MultiMesh *mm = meshes->get_multimesh(instance->base);
		const MeshStoragePSP::Geometry *geometry = mm && mm->format == RSE::MULTIMESH_TRANSFORM_3D ? meshes->get_geometry(mm->mesh) : nullptr;
		if (!geometry) {
			continue;
		}
		const int count = mm->visible_instances >= 0 ? MIN(mm->visible_instances, mm->instances) : mm->instances;
		for (int i = 0; i < count; i++) {
			const float *d = mm->buffer.ptr() + i * mm->stride;
			Transform3D transform;
			for (int row = 0; row < 3; row++) {
				transform.basis.rows[row] = Vector3(d[row * 4 + 0], d[row * 4 + 1], d[row * 4 + 2]);
				transform.origin[row] = d[row * 4 + 3];
			}
			transform = instance->transform * transform;
			if (!_is_visible(transform, geometry->aabb)) {
				continue;
			}
			const float *c = d + mm->color_offset;
			_add_draws(instance, geometry, transform, mm->use_colors ? Color(c[0], c[1], c[2], c[3]) : Color(1, 1, 1, 1));
		}
	}
	for (Draw &draw : draws) {
		if (draw.shader->alpha || draw.instance->transparency > 0.0f) {
			transparent.push_back(&draw);
		} else {
			opaque.push_back(&draw);
		}
	}
	opaque.sort_custom<SortOpaque>();
	transparent.sort_custom<SortTransparent>();

	// Draw.
	_begin_state();
	for (const Draw *draw : opaque) {
		_draw(*draw);
	}
	_draw_lightmaps();
	if (!rendering_probe) {
		for (const Draw *draw : opaque) {
			_draw_reflection(*draw, false);
		}
	}
	applied_material = nullptr; // A faded instance may share its material with an opaque one.
	for (const Draw *draw : transparent) {
		_draw(*draw);
		if (!rendering_probe) {
			_draw_reflection(*draw, true);
		}
	}
}

void SceneRendererPSP::render_camera(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_camera, RID p_scenario, RID p_viewport, Size2 p_viewport_size, uint32_t p_jitter_phase_count, float p_mesh_lod_threshold, RID p_shadow_atlas, float p_window_output_max_value, RenderingServerTypes::RenderInfo *r_render_info) {
	const Ref<RenderSceneBuffersPSP> buffers = p_render_buffers;
	ERR_FAIL_COND(buffers.is_null());
	TextureStoragePSP *storage = TextureStoragePSP::get_singleton();
	TextureStoragePSP::RenderTarget *rt = storage->get_render_target(buffers->render_target);
	const Scenario *scenario = scenarios.get_or_null(p_scenario);
	camera = cameras.get_or_null(p_camera);
	if (!rt || !scenario || !camera || !storage->render_target_prepare(rt)) {
		return;
	}
	gu = GuContext::get_singleton();

	RID env = camera->environment.is_valid() ? camera->environment : (scenario->environment.is_valid() ? scenario->environment : scenario->fallback_environment);
	bool has_background = false;
	const Color background_color = _setup_environment(env, has_background);
	if (has_background && rt->clear_requested) {
		rt->clear_color = background_color;
	}

	storage->render_target_do_clear_request(buffers->render_target);
	Rect2i rect;
	if (rt->on_screen) {
		gu->set_target(gu->get_back_buffer());
		rect = Rect2i(rt->screen_position, rt->size);
	} else {
		gu->set_target(rt->gu);
		rect = Rect2i(Point2i(), rt->size);
	}
	if (!gu->begin_3d(rect)) {
		return;
	}

	_render(scenario, rt->size);
	gu->end_3d();

	if (r_render_info) {
		r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME] = draws.size();
		r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME] = gu->get_vertices_drawn() / 3;
		r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_VISIBLE][RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME] = gu->get_batches_drawn();
	}
}

#endif // _3D_DISABLED
