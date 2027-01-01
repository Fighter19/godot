/**************************************************************************/
/*  scene_renderer_psp.h                                                  */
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

#include "rasterizer_psp.h"
#include "rendering_method_psp.h"

#include "servers/rendering/storage/environment_storage.h"

class RenderSceneBuffersPSP : public RenderSceneBuffers {
	GDSOFTCLASS(RenderSceneBuffersPSP, RenderSceneBuffers);

public:
	RID render_target;

	virtual void configure(const RenderSceneBuffersConfiguration *p_config) override { render_target = p_config->get_render_target(); }
	virtual void set_fsr_sharpness(float p_fsr_sharpness) override {}
	virtual void set_texture_mipmap_bias(float p_texture_mipmap_bias) override {}
	virtual void set_anisotropic_filtering_level(RSE::ViewportAnisotropicFiltering p_anisotropic_filtering_level) override {}
	virtual void set_use_debanding(bool p_use_debanding) override {}
};

// 3D scenes for the GE: frustum culling, hardware transform and lighting, lightmaps in a
// second pass. See the README for what it leaves out.
class SceneRendererPSP : public RenderingMethodPSP {
	struct Camera {
		enum Type {
			PERSPECTIVE,
			ORTHOGONAL,
			FRUSTUM,
		};
		Type type = PERSPECTIVE;
		float fov = 75.0f;
		float size = 1.0f;
		float z_near = 0.05f;
		float z_far = 4000.0f;
		Vector2 offset;
		bool vertical_aspect = true;
		uint32_t cull_mask = 0xFFFFFFFF;
		Transform3D transform;
		RID environment;
	};

	struct Instance;
	struct Reflection;
	struct Scenario {
		RID environment;
		RID fallback_environment;
		LocalVector<Instance *> instances;
	};

	struct Instance {
		RID base;
		RSE::InstanceType base_type = RSE::INSTANCE_NONE;
		Scenario *scenario = nullptr;
		uint32_t scenario_index = 0;
		Transform3D transform;
		bool visible = true;
		bool mirrored = false;
		bool light_dirty = true;
		uint32_t layers = 1;
		LocalVector<RID> materials;
		RID material_override;
		float transparency = 0.0f;
		float sorting_offset = 0.0f;
		float range_begin = 0.0f;
		float range_end = 0.0f;
		AABB custom_aabb;

		RID lightmap; // Instance.
		Rect2 lightmap_rect;
		int lightmap_slice = 0;

		// From the light probes: ambient light, and the direction most of it comes from.
		bool has_probe_light = false;
		Color probe_ambient;
		Color probe_diffuse;
		Vector3 probe_direction;

		Reflection *reflection = nullptr; // Of reflection probes.
	};

	// What a reflection probe sees, in every direction: a sphere map. Up is in the middle, down at the edge.
	// Smaller and smoother ones for rough materials follow.
	struct Reflection {
		static constexpr int LEVELS = 5; // 128 to 8 pixels.
		static constexpr int LOG2_SIZE = 7;
		uint8_t *memory = nullptr;
		GuTexture levels[LEVELS];
		bool ready = false;
		int next_face = 0; // 6: done.
		uint32_t version = 0;
		Color average; // Linear.
	};

	struct Draw {
		Instance *instance;
		const MeshStoragePSP::Surface3D *surface;
		const AABB *aabb; // Of the whole mesh.
		const MaterialStoragePSP::Material *material;
		const MaterialStoragePSP::Shader *shader;
		Transform3D transform; // Without billboarding.
		Color color; // Of MultiMesh instances, and transparency.
		float depth;
	};

	struct SortOpaque {
		_FORCE_INLINE_ bool operator()(const Draw *a, const Draw *b) const {
			return a->material != b->material ? a->material < b->material : a->depth < b->depth;
		}
	};
	struct SortTransparent {
		_FORCE_INLINE_ bool operator()(const Draw *a, const Draw *b) const {
			return a->material->priority != b->material->priority ? a->material->priority < b->material->priority : a->depth > b->depth;
		}
	};

	mutable RID_Owner<Camera> cameras;
	mutable RID_Owner<Scenario> scenarios;
	mutable RID_Owner<Instance> instances;
	RendererEnvironmentStorage environments;

	// Scratch memory, kept between frames.
	LocalVector<Draw> draws;
	LocalVector<Draw *> opaque;
	LocalVector<Draw *> transparent;
	LocalVector<Instance *> lights;
	LocalVector<Instance *> lightmaps;
	LocalVector<Instance *> reflecting; // Probes of the scenario that have a picture.
	struct Run {
		uint32_t start;
		uint32_t count;
	};
	LocalVector<Run> clip_runs; // What is drawn as it is.
	LocalVector<uint8_t> clip_vertices; // The pieces of those that do.

	// The frame being drawn.
	GuContext *gu = nullptr;
	const Camera *camera = nullptr;
	Plane frustum[6];
	Color ambient; // Linear.
	bool fog_enabled = false;
	uint32_t fog_color = 0;
	float fog_begin = 0.0f;
	float fog_end = 0.0f;
	Projection projection;
	Transform3D view;
	float guard_x = 1.0f; // How far vertices may be outside of the screen, in half screens.
	float view_projection[4][4] = {}; // Rows.
	float inside_guard[5][4] = {}; // In world space, positive where the GE can draw. What is inside needs no clipping.
	float inside_guard_reach[5][3] = {}; // How far a box of size 1 reaches towards each.
	float guard_y = 1.0f;

	// What the GE has.
	const MaterialStoragePSP::Material *applied_material = nullptr;
	const GuTexture *applied_texture = nullptr;
	int applied_fog = -1;
	uint32_t applied_light = 0; // The layers of what was lit, if only by lights that are the same for everything.

	void _instance_leave_scenario(Instance *p_instance);
	bool _is_visible(const Transform3D &p_transform, const AABB &p_aabb) const;
	void _add_draws(Instance *p_instance, const MeshStoragePSP::Geometry *p_geometry, const Transform3D &p_transform, const Color &p_color);
	void _update_probe_light(Instance *p_instance);
	void _begin_state();
	void _set_fog(int p_mode);
	void _set_model_matrix(const Transform3D &p_transform);
	void _apply_material(const Draw &p_draw);
	void _apply_light(const Draw &p_draw);
	bool _clip(const Draw &p_draw, const Transform3D &p_transform, const void *p_vertices, int p_vertex_type);
	uint32_t _get_clip_list_size() const { return clip_vertices.size() + clip_runs.size() * 48; }
	void _draw_surface(const MeshStoragePSP::Surface3D &p_surface, const void *p_vertices, int p_vertex_type, bool p_clipped);
	void _draw(const Draw &p_draw);
	void _draw_lightmaps();
	void _render(const Scenario *p_scenario, Size2i p_size);
	Color _setup_environment(RID p_environment, bool &r_has_background);

	// Reflections, in scene_reflections_psp.cpp.
	LocalVector<Instance *> probes;
	void *face_memory = nullptr; // Video memory that a probe's picture is drawn to.
	GuTarget face_target;
	Instance *face_probe = nullptr; // Whose picture was drawn in the last frame.
	bool rendering_probe = false;
	void _update_probe_instance(Instance *p_instance);
	void _free_reflection(Instance *p_instance);
	void _read_face();
	void _render_face(Instance *p_probe);
	static void _blur_reflection(Reflection *p_reflection, bool p_smooth);
	const Instance *_find_probe(const Instance *p_instance, const Vector3 &p_point) const;
	static bool _is_reflecting(const Draw &p_draw);
	const Instance *_get_draw_probe(const Draw &p_draw) const;
	void _draw_reflection(const Draw &p_draw, bool p_transparent);

public:
	virtual void render_probes() override;

	virtual RID camera_allocate() override { return cameras.allocate_rid(); }
	virtual void camera_initialize(RID p_rid) override { cameras.initialize_rid(p_rid); }
	virtual void camera_set_perspective(RID p_camera, float p_fovy_degrees, float p_z_near, float p_z_far) override;
	virtual void camera_set_orthogonal(RID p_camera, float p_size, float p_z_near, float p_z_far) override;
	virtual void camera_set_frustum(RID p_camera, float p_size, Vector2 p_offset, float p_z_near, float p_z_far) override;
	virtual void camera_set_transform(RID p_camera, const Transform3D &p_transform) override;
	virtual void camera_set_cull_mask(RID p_camera, uint32_t p_layers) override;
	virtual void camera_set_environment(RID p_camera, RID p_env) override;
	virtual void camera_set_use_vertical_aspect(RID p_camera, bool p_enable) override;
	virtual bool is_camera(RID p_camera) const override { return cameras.owns(p_camera); }

	virtual RID scenario_allocate() override { return scenarios.allocate_rid(); }
	virtual void scenario_initialize(RID p_rid) override { scenarios.initialize_rid(p_rid); }
	virtual void scenario_set_environment(RID p_scenario, RID p_environment) override;
	virtual void scenario_set_fallback_environment(RID p_scenario, RID p_environment) override;
	virtual bool is_scenario(RID p_scenario) const override { return scenarios.owns(p_scenario); }
	virtual RID scenario_get_environment(RID p_scenario) override;

	virtual RID instance_allocate() override { return instances.allocate_rid(); }
	virtual void instance_initialize(RID p_rid) override { instances.initialize_rid(p_rid); }
	virtual void instance_set_base(RID p_instance, RID p_base) override;
	virtual void instance_set_scenario(RID p_instance, RID p_scenario) override;
	virtual void instance_set_layer_mask(RID p_instance, uint32_t p_mask) override;
	virtual void instance_set_pivot_data(RID p_instance, float p_sorting_offset, bool p_use_aabb_center) override;
	virtual void instance_set_transform(RID p_instance, const Transform3D &p_transform) override;
	virtual void instance_set_surface_override_material(RID p_instance, int p_surface, RID p_material) override;
	virtual void instance_set_visible(RID p_instance, bool p_visible) override;
	virtual void instance_geometry_set_transparency(RID p_instance, float p_transparency) override;
	virtual void instance_set_custom_aabb(RID p_instance, AABB p_aabb) override;
	virtual void instance_geometry_set_material_override(RID p_instance, RID p_material) override;
	virtual void instance_geometry_set_visibility_range(RID p_instance, float p_min, float p_max, float p_min_margin, float p_max_margin, RSE::VisibilityRangeFadeMode p_fade_mode) override;
	virtual void instance_geometry_set_lightmap(RID p_instance, RID p_lightmap, const Rect2 &p_lightmap_uv_scale, int p_slice_index) override;

	virtual RID environment_allocate() override { return environments.environment_allocate(); }
	virtual void environment_initialize(RID p_rid) override { environments.environment_initialize(p_rid); }
	virtual bool is_environment(RID p_environment) const override { return environments.is_environment(p_environment); }
	virtual void environment_set_background(RID p_env, RSE::EnvironmentBG p_bg) override { environments.environment_set_background(p_env, p_bg); }
	virtual void environment_set_bg_color(RID p_env, const Color &p_color) override { environments.environment_set_bg_color(p_env, p_color); }
	virtual void environment_set_bg_energy(RID p_env, float p_multiplier, float p_exposure_value) override { environments.environment_set_bg_energy(p_env, p_multiplier, p_exposure_value); }
	virtual void environment_set_canvas_max_layer(RID p_env, int p_max_layer) override { environments.environment_set_canvas_max_layer(p_env, p_max_layer); }
	virtual void environment_set_ambient_light(RID p_env, const Color &p_color, RSE::EnvironmentAmbientSource p_ambient, float p_energy, float p_sky_contribution, RSE::EnvironmentReflectionSource p_reflection_source) override { environments.environment_set_ambient_light(p_env, p_color, p_ambient, p_energy, p_sky_contribution, p_reflection_source); }
	virtual RSE::EnvironmentBG environment_get_background(RID p_env) const override { return environments.environment_get_background(p_env); }
	virtual int environment_get_canvas_max_layer(RID p_env) const override { return environments.environment_get_canvas_max_layer(p_env); }
	virtual void environment_set_fog(RID p_env, bool p_enable, const Color &p_light_color, float p_light_energy, float p_sun_scatter, float p_density, float p_height, float p_height_density, float p_aerial_perspective, float p_sky_affect, RSE::EnvironmentFogMode p_mode) override { environments.environment_set_fog(p_env, p_enable, p_light_color, p_light_energy, p_sun_scatter, p_density, p_height, p_height_density, p_aerial_perspective, p_sky_affect, p_mode); }
	virtual void environment_set_fog_depth(RID p_env, float p_curve, float p_begin, float p_end) override { environments.environment_set_fog_depth(p_env, p_curve, p_begin, p_end); }

	virtual Ref<RenderSceneBuffers> render_buffers_create() override { return memnew(RenderSceneBuffersPSP); }
	virtual void render_camera(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_camera, RID p_scenario, RID p_viewport, Size2 p_viewport_size, uint32_t p_jitter_phase_count, float p_mesh_lod_threshold, RID p_shadow_atlas, float p_window_output_max_value, RenderingServerTypes::RenderInfo *r_render_info) override;

	virtual bool free(RID p_rid) override;
};

#endif // _3D_DISABLED
