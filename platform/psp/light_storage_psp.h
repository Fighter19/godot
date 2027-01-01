/**************************************************************************/
/*  light_storage_psp.h                                                   */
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

#pragma once

#ifndef _3D_DISABLED

#include "servers/rendering/dummy/storage/light_storage.h"

// Realtime lights only reach objects without a lightmap, through the GE's vertex lighting.
class LightStoragePSP : public RendererDummy::LightStorage {
public:
	struct Light {
		RSE::LightType type = RSE::LIGHT_DIRECTIONAL;
		Color color = Color(1, 1, 1, 1);
		float params[RSE::LIGHT_PARAM_MAX] = {};
		uint32_t cull_mask = 0xFFFFFFFF;
		bool negative = false;
		RSE::LightBakeMode bake_mode = RSE::LIGHT_BAKE_DYNAMIC;
	};

	struct LightmapData {
		RID texture;
		bool uses_spherical_harmonics = false;
		AABB bounds;
		bool interior = false;
		float exposure = 1.0f;
		PackedVector3Array points;
		PackedColorArray point_sh;
		PackedInt32Array tetrahedra;
		PackedInt32Array bsp_tree;
	};

	struct ReflectionProbe {
		RSE::ReflectionProbeUpdateMode update_mode = RSE::REFLECTION_PROBE_UPDATE_ONCE;
		RSE::ReflectionProbeAmbientMode ambient_mode = RSE::REFLECTION_PROBE_AMBIENT_ENVIRONMENT;
		float intensity = 1.0f;
		Color ambient_color;
		float ambient_energy = 1.0f;
		float max_distance = 0.0f;
		Vector3 size = Vector3(20, 20, 20);
		Vector3 origin_offset;
		bool interior = false;
		bool box_projection = false;
		uint32_t cull_mask = (1 << 20) - 1;
		uint32_t reflection_mask = (1 << 20) - 1;
		uint32_t version = 0; // Changes that need a new picture.
	};

private:
	static LightStoragePSP *psp_singleton;
	mutable RID_Owner<Light> lights;
	mutable RID_Owner<LightmapData> lightmaps;
	mutable RID_Owner<ReflectionProbe> reflection_probes;

	void _light_initialize(RID p_rid, RSE::LightType p_type);

public:
	static LightStoragePSP *get_singleton() { return psp_singleton; }

	const Light *get_light(RID p_rid) const { return lights.get_or_null(p_rid); }
	const LightmapData *get_lightmap(RID p_rid) const { return lightmaps.get_or_null(p_rid); }
	const ReflectionProbe *get_reflection_probe(RID p_rid) const { return reflection_probes.get_or_null(p_rid); }
	bool free_rid(RID p_rid);

	virtual RID directional_light_allocate() override { return lights.allocate_rid(); }
	virtual void directional_light_initialize(RID p_rid) override { _light_initialize(p_rid, RSE::LIGHT_DIRECTIONAL); }
	virtual RID omni_light_allocate() override { return lights.allocate_rid(); }
	virtual void omni_light_initialize(RID p_rid) override { _light_initialize(p_rid, RSE::LIGHT_OMNI); }
	virtual RID spot_light_allocate() override { return lights.allocate_rid(); }
	virtual void spot_light_initialize(RID p_rid) override { _light_initialize(p_rid, RSE::LIGHT_SPOT); }
	virtual void light_free(RID p_rid) override { lights.free(p_rid); }
	virtual void light_set_color(RID p_light, const Color &p_color) override;
	virtual void light_set_param(RID p_light, RSE::LightParam p_param, float p_value) override;
	virtual void light_set_negative(RID p_light, bool p_enable) override;
	virtual void light_set_cull_mask(RID p_light, uint32_t p_mask) override;
	virtual void light_set_bake_mode(RID p_light, RSE::LightBakeMode p_bake_mode) override;
	virtual RSE::LightType light_get_type(RID p_light) const override;

	virtual RID lightmap_allocate() override { return lightmaps.allocate_rid(); }
	virtual void lightmap_initialize(RID p_rid) override { lightmaps.initialize_rid(p_rid); }
	virtual void lightmap_free(RID p_rid) override { lightmaps.free(p_rid); }
	virtual void lightmap_set_textures(RID p_lightmap, RID p_light, bool p_uses_spherical_haromics) override;
	virtual void lightmap_set_probe_bounds(RID p_lightmap, const AABB &p_bounds) override;
	virtual void lightmap_set_probe_interior(RID p_lightmap, bool p_interior) override;
	virtual void lightmap_set_probe_capture_data(RID p_lightmap, const PackedVector3Array &p_points, const PackedColorArray &p_point_sh, const PackedInt32Array &p_tetrahedra, const PackedInt32Array &p_bsp_tree) override;
	virtual void lightmap_set_baked_exposure_normalization(RID p_lightmap, float p_exposure) override;
	virtual PackedVector3Array lightmap_get_probe_capture_points(RID p_lightmap) const override;
	virtual PackedColorArray lightmap_get_probe_capture_sh(RID p_lightmap) const override;
	virtual PackedInt32Array lightmap_get_probe_capture_tetrahedra(RID p_lightmap) const override;
	virtual PackedInt32Array lightmap_get_probe_capture_bsp_tree(RID p_lightmap) const override;
	virtual AABB lightmap_get_aabb(RID p_lightmap) const override;
	virtual void lightmap_tap_sh_light(RID p_lightmap, const Vector3 &p_point, Color *r_sh) override;
	virtual bool lightmap_is_interior(RID p_lightmap) const override;

	virtual RID reflection_probe_allocate() override { return reflection_probes.allocate_rid(); }
	virtual void reflection_probe_initialize(RID p_rid) override { reflection_probes.initialize_rid(p_rid); }
	virtual void reflection_probe_free(RID p_rid) override { reflection_probes.free(p_rid); }
	virtual void reflection_probe_set_update_mode(RID p_probe, RSE::ReflectionProbeUpdateMode p_mode) override;
	virtual void reflection_probe_set_intensity(RID p_probe, float p_intensity) override;
	virtual void reflection_probe_set_ambient_mode(RID p_probe, RSE::ReflectionProbeAmbientMode p_mode) override;
	virtual void reflection_probe_set_ambient_color(RID p_probe, const Color &p_color) override;
	virtual void reflection_probe_set_ambient_energy(RID p_probe, float p_energy) override;
	virtual void reflection_probe_set_max_distance(RID p_probe, float p_distance) override;
	virtual void reflection_probe_set_size(RID p_probe, const Vector3 &p_size) override;
	virtual void reflection_probe_set_origin_offset(RID p_probe, const Vector3 &p_offset) override;
	virtual void reflection_probe_set_as_interior(RID p_probe, bool p_enable) override;
	virtual void reflection_probe_set_enable_box_projection(RID p_probe, bool p_enable) override;
	virtual void reflection_probe_set_cull_mask(RID p_probe, uint32_t p_layers) override;
	virtual void reflection_probe_set_reflection_mask(RID p_probe, uint32_t p_layers) override;
	virtual AABB reflection_probe_get_aabb(RID p_probe) const override;
	virtual RSE::ReflectionProbeUpdateMode reflection_probe_get_update_mode(RID p_probe) const override;
	virtual uint32_t reflection_probe_get_cull_mask(RID p_probe) const override;
	virtual uint32_t reflection_probe_get_reflection_mask(RID p_probe) const override;
	virtual Vector3 reflection_probe_get_size(RID p_probe) const override;
	virtual Vector3 reflection_probe_get_origin_offset(RID p_probe) const override;
	virtual float reflection_probe_get_origin_max_distance(RID p_probe) const override;

	LightStoragePSP() { psp_singleton = this; }
	~LightStoragePSP() { psp_singleton = nullptr; }
};

#endif // _3D_DISABLED
