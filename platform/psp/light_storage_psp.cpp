/**************************************************************************/
/*  light_storage_psp.cpp                                                 */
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

#include "light_storage_psp.h"

#ifndef _3D_DISABLED

LightStoragePSP *LightStoragePSP::psp_singleton = nullptr;

void LightStoragePSP::_light_initialize(RID p_rid, RSE::LightType p_type) {
	Light light;
	light.type = p_type;
	light.params[RSE::LIGHT_PARAM_ENERGY] = 1.0f;
	light.params[RSE::LIGHT_PARAM_RANGE] = 1.0f;
	light.params[RSE::LIGHT_PARAM_ATTENUATION] = 1.0f;
	light.params[RSE::LIGHT_PARAM_SPOT_ANGLE] = 45.0f;
	light.params[RSE::LIGHT_PARAM_SPOT_ATTENUATION] = 1.0f;
	light.params[RSE::LIGHT_PARAM_INTENSITY] = 1.0f;
	lights.initialize_rid(p_rid, light);
}

bool LightStoragePSP::free_rid(RID p_rid) {
	if (lights.owns(p_rid)) {
		lights.free(p_rid);
		return true;
	}
	if (lightmaps.owns(p_rid)) {
		lightmaps.free(p_rid);
		return true;
	}
	if (reflection_probes.owns(p_rid)) {
		reflection_probes.free(p_rid);
		return true;
	}
	return false;
}

void LightStoragePSP::light_set_color(RID p_light, const Color &p_color) {
	Light *data = lights.get_or_null(p_light);
	ERR_FAIL_NULL(data);
	data->color = p_color;
}

void LightStoragePSP::light_set_param(RID p_light, RSE::LightParam p_param, float p_value) {
	Light *data = lights.get_or_null(p_light);
	ERR_FAIL_NULL(data);
	data->params[p_param] = p_value;
}

void LightStoragePSP::light_set_negative(RID p_light, bool p_enable) {
	Light *data = lights.get_or_null(p_light);
	ERR_FAIL_NULL(data);
	data->negative = p_enable;
}

void LightStoragePSP::light_set_cull_mask(RID p_light, uint32_t p_mask) {
	Light *data = lights.get_or_null(p_light);
	ERR_FAIL_NULL(data);
	data->cull_mask = p_mask;
}

void LightStoragePSP::light_set_bake_mode(RID p_light, RSE::LightBakeMode p_bake_mode) {
	Light *data = lights.get_or_null(p_light);
	ERR_FAIL_NULL(data);
	data->bake_mode = p_bake_mode;
}

RSE::LightType LightStoragePSP::light_get_type(RID p_light) const {
	const Light *data = lights.get_or_null(p_light);
	return data ? data->type : RSE::LIGHT_OMNI;
}

void LightStoragePSP::lightmap_set_textures(RID p_lightmap, RID p_light, bool p_uses_spherical_haromics) {
	LightmapData *data = lightmaps.get_or_null(p_lightmap);
	ERR_FAIL_NULL(data);
	data->texture = p_light;
	data->uses_spherical_harmonics = p_uses_spherical_haromics;
}

void LightStoragePSP::lightmap_set_probe_bounds(RID p_lightmap, const AABB &p_bounds) {
	LightmapData *data = lightmaps.get_or_null(p_lightmap);
	ERR_FAIL_NULL(data);
	data->bounds = p_bounds;
}

void LightStoragePSP::lightmap_set_probe_interior(RID p_lightmap, bool p_interior) {
	LightmapData *data = lightmaps.get_or_null(p_lightmap);
	ERR_FAIL_NULL(data);
	data->interior = p_interior;
}

void LightStoragePSP::lightmap_set_probe_capture_data(RID p_lightmap, const PackedVector3Array &p_points, const PackedColorArray &p_point_sh, const PackedInt32Array &p_tetrahedra, const PackedInt32Array &p_bsp_tree) {
	LightmapData *data = lightmaps.get_or_null(p_lightmap);
	ERR_FAIL_NULL(data);
	if (!p_points.is_empty()) {
		ERR_FAIL_COND(p_points.size() * 9 != p_point_sh.size());
		ERR_FAIL_COND((p_tetrahedra.size() % 4) != 0);
		ERR_FAIL_COND((p_bsp_tree.size() % 6) != 0);
	}
	data->points = p_points;
	data->point_sh = p_point_sh;
	data->tetrahedra = p_tetrahedra;
	data->bsp_tree = p_bsp_tree;
}

void LightStoragePSP::lightmap_set_baked_exposure_normalization(RID p_lightmap, float p_exposure) {
	LightmapData *data = lightmaps.get_or_null(p_lightmap);
	ERR_FAIL_NULL(data);
	data->exposure = p_exposure;
}

PackedVector3Array LightStoragePSP::lightmap_get_probe_capture_points(RID p_lightmap) const {
	const LightmapData *data = lightmaps.get_or_null(p_lightmap);
	return data ? data->points : PackedVector3Array();
}

PackedColorArray LightStoragePSP::lightmap_get_probe_capture_sh(RID p_lightmap) const {
	const LightmapData *data = lightmaps.get_or_null(p_lightmap);
	return data ? data->point_sh : PackedColorArray();
}

PackedInt32Array LightStoragePSP::lightmap_get_probe_capture_tetrahedra(RID p_lightmap) const {
	const LightmapData *data = lightmaps.get_or_null(p_lightmap);
	return data ? data->tetrahedra : PackedInt32Array();
}

PackedInt32Array LightStoragePSP::lightmap_get_probe_capture_bsp_tree(RID p_lightmap) const {
	const LightmapData *data = lightmaps.get_or_null(p_lightmap);
	return data ? data->bsp_tree : PackedInt32Array();
}

AABB LightStoragePSP::lightmap_get_aabb(RID p_lightmap) const {
	const LightmapData *data = lightmaps.get_or_null(p_lightmap);
	return data ? data->bounds : AABB();
}

bool LightStoragePSP::lightmap_is_interior(RID p_lightmap) const {
	const LightmapData *data = lightmaps.get_or_null(p_lightmap);
	return data ? data->interior : bool();
}

void LightStoragePSP::lightmap_tap_sh_light(RID p_lightmap, const Vector3 &p_point, Color *r_sh) {
	for (int i = 0; i < 9; i++) {
		r_sh[i] = Color(0, 0, 0, 0);
	}
	const LightmapData *data = lightmaps.get_or_null(p_lightmap);
	if (!data || data->points.is_empty() || data->bsp_tree.is_empty() || data->tetrahedra.is_empty()) {
		return;
	}

	struct BSP {
		float plane[4];
		int32_t over, under;
	};
	const BSP *bsp = (const BSP *)data->bsp_tree.ptr();
	int32_t node = 0;
	while (node >= 0) {
		const BSP &b = bsp[node];
		node = b.plane[0] * p_point.x + b.plane[1] * p_point.y + b.plane[2] * p_point.z > b.plane[3] ? b.over : b.under;
	}
	if (node == INT32_MIN) { // Empty leaf.
		return;
	}
	const int32_t *t = data->tetrahedra.ptr() + (-node - 1) * 4;
	const Vector3 *points = data->points.ptr();

	// Barycentric coordinates.
	const Vector3 a = points[t[0]];
	const Vector3 ab = points[t[1]] - a;
	const Vector3 ac = points[t[2]] - a;
	const Vector3 ad = points[t[3]] - a;
	const Vector3 ap = p_point - a;
	const float volume = ab.dot(ac.cross(ad));
	if (volume == 0.0f) {
		return;
	}
	float weights[4];
	weights[1] = ap.dot(ac.cross(ad)) / volume;
	weights[2] = ab.dot(ap.cross(ad)) / volume;
	weights[3] = ab.dot(ac.cross(ap)) / volume;
	weights[0] = 1.0f - weights[1] - weights[2] - weights[3];
	for (int i = 0; i < 4; i++) {
		const float w = CLAMP(weights[i], 0.0f, 1.0f);
		const Color *sh = data->point_sh.ptr() + t[i] * 9;
		for (int j = 0; j < 9; j++) {
			r_sh[j] += sh[j] * w;
		}
	}
}

void LightStoragePSP::reflection_probe_set_update_mode(RID p_probe, RSE::ReflectionProbeUpdateMode p_mode) {
	ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	ERR_FAIL_NULL(data);
	data->update_mode = p_mode;
	data->version++;
}

void LightStoragePSP::reflection_probe_set_intensity(RID p_probe, float p_intensity) {
	ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	ERR_FAIL_NULL(data);
	data->intensity = p_intensity;
}

void LightStoragePSP::reflection_probe_set_ambient_mode(RID p_probe, RSE::ReflectionProbeAmbientMode p_mode) {
	ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	ERR_FAIL_NULL(data);
	data->ambient_mode = p_mode;
}

void LightStoragePSP::reflection_probe_set_ambient_color(RID p_probe, const Color &p_color) {
	ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	ERR_FAIL_NULL(data);
	data->ambient_color = p_color;
}

void LightStoragePSP::reflection_probe_set_ambient_energy(RID p_probe, float p_energy) {
	ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	ERR_FAIL_NULL(data);
	data->ambient_energy = p_energy;
}

void LightStoragePSP::reflection_probe_set_max_distance(RID p_probe, float p_distance) {
	ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	ERR_FAIL_NULL(data);
	data->max_distance = p_distance;
	data->version++;
}

void LightStoragePSP::reflection_probe_set_size(RID p_probe, const Vector3 &p_size) {
	ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	ERR_FAIL_NULL(data);
	data->size = p_size;
	data->version++;
}

void LightStoragePSP::reflection_probe_set_origin_offset(RID p_probe, const Vector3 &p_offset) {
	ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	ERR_FAIL_NULL(data);
	data->origin_offset = p_offset;
	data->version++;
}

void LightStoragePSP::reflection_probe_set_as_interior(RID p_probe, bool p_enable) {
	ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	ERR_FAIL_NULL(data);
	data->interior = p_enable;
	data->version++;
}

void LightStoragePSP::reflection_probe_set_enable_box_projection(RID p_probe, bool p_enable) {
	ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	ERR_FAIL_NULL(data);
	data->box_projection = p_enable;
}

void LightStoragePSP::reflection_probe_set_cull_mask(RID p_probe, uint32_t p_layers) {
	ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	ERR_FAIL_NULL(data);
	data->cull_mask = p_layers;
	data->version++;
}

void LightStoragePSP::reflection_probe_set_reflection_mask(RID p_probe, uint32_t p_layers) {
	ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	ERR_FAIL_NULL(data);
	data->reflection_mask = p_layers;
}

AABB LightStoragePSP::reflection_probe_get_aabb(RID p_probe) const {
	const ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	return data ? AABB(data->size * -0.5f, data->size) : AABB();
}

RSE::ReflectionProbeUpdateMode LightStoragePSP::reflection_probe_get_update_mode(RID p_probe) const {
	const ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	return data ? data->update_mode : RSE::REFLECTION_PROBE_UPDATE_ONCE;
}

uint32_t LightStoragePSP::reflection_probe_get_cull_mask(RID p_probe) const {
	const ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	return data ? data->cull_mask : 0;
}

uint32_t LightStoragePSP::reflection_probe_get_reflection_mask(RID p_probe) const {
	const ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	return data ? data->reflection_mask : 0;
}

Vector3 LightStoragePSP::reflection_probe_get_size(RID p_probe) const {
	const ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	return data ? data->size : Vector3();
}

Vector3 LightStoragePSP::reflection_probe_get_origin_offset(RID p_probe) const {
	const ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	return data ? data->origin_offset : Vector3();
}

float LightStoragePSP::reflection_probe_get_origin_max_distance(RID p_probe) const {
	const ReflectionProbe *data = reflection_probes.get_or_null(p_probe);
	return data ? data->max_distance : 0.0f;
}

#endif // _3D_DISABLED
