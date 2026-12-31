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

#include "servers/rendering/dummy/rasterizer_dummy.h"
#include "servers/rendering/dummy/storage/material_storage.h"
#include "servers/rendering/dummy/storage/mesh_storage.h"
#include "servers/rendering/dummy/storage/utilities.h"

// There are no shaders on the GE. Only the blend mode is taken out of canvas item shaders.
class MaterialStoragePSP : public RendererDummy::MaterialStorage {
	static MaterialStoragePSP *psp_singleton;

	HashMap<RID, GuContext::BlendMode> shader_blend;
	HashMap<RID, RID> material_shader;
	HashMap<RID, String> shader_code;

public:
	static MaterialStoragePSP *get_singleton() { return psp_singleton; }

	GuContext::BlendMode get_blend_mode(RID p_material) const;

	virtual void shader_set_code(RID p_shader, const String &p_code) override;
	virtual String shader_get_code(RID p_shader) const override;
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

private:
	static MeshStoragePSP *psp_singleton;
	mutable RID_Owner<MultiMesh> multimeshes;
	HashMap<RID, AABB> custom_aabbs;

	static void _update_region(Vector<uint8_t> &r_data, int p_offset, const Vector<uint8_t> &p_data);

public:
	static MeshStoragePSP *get_singleton() { return psp_singleton; }

	const MultiMesh *get_multimesh(RID p_rid) const { return multimeshes.get_or_null(p_rid); }
	bool owns_psp_multimesh(RID p_rid) const { return multimeshes.owns(p_rid); }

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
