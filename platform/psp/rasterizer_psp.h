/**************************************************************************/
/*  rasterizer_psp.h                                                      */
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

#include "gu_context_psp.h"
#include "light_storage_psp.h"

#include "servers/rendering/dummy/rasterizer_dummy.h"
#include "servers/rendering/dummy/storage/material_storage.h"
#include "servers/rendering/dummy/storage/mesh_storage.h"
#include "servers/rendering/dummy/storage/utilities.h"

// There are no shaders on the GE. Only the blend mode is taken out of canvas item shaders.
class MaterialStoragePSP : public RendererDummy::MaterialStorage {
public:
	// All that can be done without shaders.
	struct Shader {
		GuContext::BlendMode blend = GuContext::BLEND_MIX;
#ifndef _3D_DISABLED
		bool unshaded = false;
		bool alpha = false;
		bool alpha_scissor = false;
		bool vertex_color = false;
		bool emission = false;
		bool nearest = false;
		bool no_fog = false;
		bool no_depth_test = false;
		bool depth_draw_always = false;
		bool depth_draw_never = false;
		uint8_t billboard = 0; // 1: all axes, 2: Y only.
		RSE::CullMode cull = RSE::CULL_MODE_BACK;
#endif
	};

	struct Material {
		RID shader;
#ifndef _3D_DISABLED
		RID texture;
		RID next_pass;
		Color albedo = Color(1, 1, 1, 1);
		Color emission = Color(0, 0, 0, 1);
		float emission_energy = 1.0f;
		float alpha_scissor = 0.5f;
		float metallic = 0.0f;
		float roughness = 1.0f;
		float specular = 0.5f;
		float uv_scale[2] = { 1.0f, 1.0f };
		float uv_offset[2] = { 0.0f, 0.0f };
		int priority = 0;
#endif
	};

private:
	static MaterialStoragePSP *psp_singleton;

	HashMap<RID, Shader> shaders;
	HashMap<RID, Material> materials;

public:
#ifndef _3D_DISABLED
	const Shader *get_shader(RID p_rid) const { return shaders.getptr(p_rid); }
	const Material *get_material(RID p_rid) const { return materials.getptr(p_rid); }
	virtual void material_set_param(RID p_material, const StringName &p_param, const Variant &p_value) override;
	virtual void material_set_render_priority(RID p_material, int p_priority) override { materials[p_material].priority = p_priority; }
	virtual void material_set_next_pass(RID p_material, RID p_next_material) override { materials[p_material].next_pass = p_next_material; }
#endif

	static MaterialStoragePSP *get_singleton() { return psp_singleton; }

	GuContext::BlendMode get_blend_mode(RID p_material) const;

	virtual void shader_set_code(RID p_shader, const String &p_code) override;
	virtual void shader_free(RID p_rid) override;
	virtual void material_set_shader(RID p_material, RID p_shader) override;
	virtual void material_free(RID p_rid) override;

	MaterialStoragePSP() { psp_singleton = this; }
	~MaterialStoragePSP() { psp_singleton = nullptr; }
};

class MeshStoragePSP : public RendererDummy::MeshStorage {
public:
	struct MultiMesh {
		RID mesh;
		int instances = 0;
		int visible_instances = -1;
		RSE::MultimeshTransformFormat format = RSE::MULTIMESH_TRANSFORM_2D;
		bool use_colors = false;
		bool use_custom_data = false;
		int stride = 0;
		int color_offset = 0;
		int custom_offset = 0;
		LocalVector<float> buffer;
		AABB custom_aabb;
		AABB aabb;
		bool aabb_dirty = true;
		MultiMeshInterpolator interpolator;
	};

#ifndef _3D_DISABLED
	// A surface in the layout of the GE. The CPU's copy is dropped after the conversion.
	// Neighboring triangles, to cull parts of large surfaces.
	struct Cluster {
		Vector3 center;
		Vector3 half;
		uint32_t start = 0; // Index, or vertex without indices.
		uint32_t count = 0;
	};
	struct Surface3D {
		void *vertices = nullptr;
		void *lightmap_vertices = nullptr; // Second UV and the same positions.
		uint16_t *indices = nullptr;
		uint32_t vertex_count = 0;
		uint32_t index_count = 0;
		int vertex_type = 0;
		int primitive = 0;
		bool has_colors = false;
		RID material;
		LocalVector<Cluster> clusters; // Empty for small surfaces.
	};
	struct Geometry {
		LocalVector<Surface3D> surfaces;
		AABB aabb;
		bool dirty = true;
	};
#endif

private:
	static MeshStoragePSP *psp_singleton;
#ifndef _3D_DISABLED
	HashMap<RID, Geometry> geometries;
	uint64_t geometry_memory = 0;

	void _free_geometry(Geometry &r_geometry);
	static void _sort_triangles(const PackedVector3Array &p_vertices, PackedInt32Array &r_indices);
	static void _build_clusters(const PackedVector3Array &p_vertices, const PackedInt32Array &p_indices, Surface3D &r_surface);
	bool _convert_surface(RenderingServerTypes::SurfaceData &r_source, Surface3D &r_surface);
	void _set_dirty(RID p_mesh);
#endif
	mutable RID_Owner<MultiMesh> multimeshes;
	HashMap<RID, AABB> custom_aabbs;

	static void _update_region(Vector<uint8_t> &r_data, int p_offset, const Vector<uint8_t> &p_data);

public:
	static MeshStoragePSP *get_singleton() { return psp_singleton; }

	const MultiMesh *get_multimesh(RID p_rid) const { return multimeshes.get_or_null(p_rid); }
	bool owns_psp_multimesh(RID p_rid) const { return multimeshes.owns(p_rid); }

#ifndef _3D_DISABLED
	const Geometry *get_geometry(RID p_mesh); // Converts the mesh when it is first used in 3D.
	uint64_t get_geometry_memory() const { return geometry_memory; }

	virtual void mesh_add_surface(RID p_mesh, const RenderingServerTypes::SurfaceData &p_surface) override;
	virtual void mesh_surface_remove(RID p_mesh, int p_surface) override;
	virtual void mesh_clear(RID p_mesh) override;
	virtual void mesh_surface_set_material(RID p_mesh, int p_surface, RID p_material) override;
#endif
	virtual void mesh_free(RID p_rid) override;
	virtual void mesh_surface_update_vertex_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) override;
	virtual void mesh_surface_update_attribute_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) override;
	virtual void mesh_set_custom_aabb(RID p_mesh, const AABB &p_aabb) override;
	virtual AABB mesh_get_custom_aabb(RID p_mesh) const override;
	virtual AABB mesh_get_aabb(RID p_mesh, RID p_skeleton = RID()) override;

	virtual RID _multimesh_allocate() override { return multimeshes.allocate_rid(); }
	virtual void _multimesh_initialize(RID p_rid) override { multimeshes.initialize_rid(p_rid); }
	virtual void _multimesh_free(RID p_rid) override { multimeshes.free(p_rid); }
	virtual void _multimesh_allocate_data(RID p_multimesh, int p_instances, RSE::MultimeshTransformFormat p_transform_format, bool p_use_colors = false, bool p_use_custom_data = false, bool p_use_indirect = false) override;
	virtual int _multimesh_get_instance_count(RID p_multimesh) const override;
	virtual void _multimesh_set_mesh(RID p_multimesh, RID p_mesh) override;
	virtual void _multimesh_instance_set_transform(RID p_multimesh, int p_index, const Transform3D &p_transform) override;
	virtual void _multimesh_instance_set_transform_2d(RID p_multimesh, int p_index, const Transform2D &p_transform) override;
	virtual void _multimesh_instance_set_color(RID p_multimesh, int p_index, const Color &p_color) override;
	virtual void _multimesh_instance_set_custom_data(RID p_multimesh, int p_index, const Color &p_color) override;
	virtual void _multimesh_set_custom_aabb(RID p_multimesh, const AABB &p_aabb) override;
	virtual AABB _multimesh_get_custom_aabb(RID p_multimesh) const override;
	virtual RID _multimesh_get_mesh(RID p_multimesh) const override;
	virtual AABB _multimesh_get_aabb(RID p_multimesh) override;
	virtual Transform3D _multimesh_instance_get_transform(RID p_multimesh, int p_index) const override;
	virtual Transform2D _multimesh_instance_get_transform_2d(RID p_multimesh, int p_index) const override;
	virtual Color _multimesh_instance_get_color(RID p_multimesh, int p_index) const override;
	virtual Color _multimesh_instance_get_custom_data(RID p_multimesh, int p_index) const override;
	virtual void _multimesh_set_buffer(RID p_multimesh, const Vector<float> &p_buffer) override;
	virtual Vector<float> _multimesh_get_buffer(RID p_multimesh) const override;
	virtual void _multimesh_set_visible_instances(RID p_multimesh, int p_visible) override;
	virtual int _multimesh_get_visible_instances(RID p_multimesh) const override;
	virtual MultiMeshInterpolator *_multimesh_get_interpolator(RID p_multimesh) const override;

	MeshStoragePSP() { psp_singleton = this; }
	~MeshStoragePSP() { psp_singleton = nullptr; }
};

class UtilitiesPSP : public RendererDummy::Utilities {
public:
	virtual RSE::InstanceType get_base_type(RID p_rid) const override;
	virtual bool free(RID p_rid) override;
	virtual bool has_os_feature(const String &p_feature) const override { return p_feature == "s3tc"; }
	virtual uint64_t get_rendering_info(RSE::RenderingInfo p_info) override;
	virtual String get_video_adapter_name() const override { return "PSP Graphics Engine"; }
	virtual String get_video_adapter_vendor() const override { return "Sony"; }
	virtual Size2i get_maximum_viewport_size() const override { return Size2i(512, 512); }
};

class RasterizerPSP : public RasterizerDummy {
	GuContext gu;

public:
	virtual void initialize() override;
	virtual void finalize() override;
	virtual void begin_frame(double p_frame_step) override;
	virtual void end_frame(bool p_present) override;
	virtual void blit_render_targets_to_screen(int p_screen, const RenderingServerTypes::BlitToScreen *p_render_targets, int p_amount) override;
	virtual void set_boot_image_with_stretch(const Ref<Image> &p_image, const Color &p_color, RSE::SplashStretchMode p_stretch_mode, bool p_use_filter = true) override;

	static RendererCompositor *_create_current() { return memnew(RasterizerPSP); }
	static void make_current() {
		_create_func = _create_current;
		low_end = true;
	}

	RasterizerPSP();
};
