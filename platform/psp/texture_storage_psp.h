/**************************************************************************/
/*  texture_storage_psp.h                                                 */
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

#include "servers/rendering/dummy/storage/texture_storage.h"

class TextureStoragePSP : public RendererDummy::TextureStorage {
public:
	struct Texture {
		GuTexture gu;
		uint32_t version = 0;
		int width = 0; // Size in the project, before any downscaling.
		int height = 0;
		int width_override = 0;
		int height_override = 0;
		Image::Format format = Image::FORMAT_RGBA8;
		uint16_t updates = 0;
		RID proxy_to;
		RID render_target;
		// Texels per project pixel.
		float scale_x = 1.0f;
		float scale_y = 1.0f;
#ifndef _3D_DISABLED
		LocalVector<GuTexture> layers; // Of a texture array, for lightmaps.
#endif
	};

	struct CanvasTexture {
		RID diffuse;
		RSE::CanvasItemTextureFilter filter = RSE::CANVAS_ITEM_TEXTURE_FILTER_DEFAULT;
		RSE::CanvasItemTextureRepeat repeat = RSE::CANVAS_ITEM_TEXTURE_REPEAT_DEFAULT;
	};

	struct RenderTarget {
		Size2i size;
		RID texture;
		GuTarget gu;
		void *vram = nullptr;
		bool allocation_failed = false;
		bool transparent = false;
		bool on_screen = false; // Draws straight to the back buffer.
		Point2i screen_position;
		bool clear_requested = false;
		Color clear_color;
		bool used = false;
	};

private:
	static TextureStoragePSP *psp_singleton;

	mutable RID_Owner<Texture> textures;
	mutable RID_Owner<CanvasTexture> canvas_textures;
	mutable RID_Owner<RenderTarget> render_targets;

	uint32_t next_version = 1;
	uint64_t texture_memory = 0;
	bool force_16_bit = false;

	void _free_data(Texture *p_texture);
	bool _alloc_data(Texture *p_texture, uint32_t p_bytes, uint32_t p_clut_entries);
#ifndef _3D_DISABLED
	static constexpr int LIGHTMAP_STRIP = 16; // Rows, a multiple of 8. Small, so that decoding needs no large buffer.
	static constexpr int LIGHTMAP_STRIPS_PER_FRAME = 4;
	struct PendingLightmap {
		RID texture;
		int layer = 0;
		int row = 0;
		Ref<Image> image;
	};
	LocalVector<PendingLightmap> pending_lightmaps;

	void _queue_lightmap(RID p_rid, Texture *p_texture, const Ref<Image> &p_image);
	bool _decode_lightmap_strip(PendingLightmap &p_pending);
#endif
	void _upload(Texture *p_texture, const Ref<Image> &p_image);
	void _upload_dxt(Texture *p_texture, const Ref<Image> &p_image, int p_level);
	void _update_render_target(RenderTarget *p_rt);
	void _free_render_target_memory(RenderTarget *p_rt);
	Ref<Image> _read_framebuffer(const GuTarget &p_target, const Rect2i &p_rect) const;

public:
	static TextureStoragePSP *get_singleton() { return psp_singleton; }

	uint64_t get_texture_memory() const { return texture_memory; }
	void set_force_16_bit(bool p_enable) { force_16_bit = p_enable; }

	Texture *get_texture(RID p_rid) const; // Follows proxies.
	CanvasTexture *get_canvas_texture(RID p_rid) const { return canvas_textures.get_or_null(p_rid); }
	RenderTarget *get_render_target(RID p_rid) const { return render_targets.get_or_null(p_rid); }
	void render_target_set_on_screen(RID p_rid, bool p_enable, const Point2i &p_position);
	bool render_target_prepare(RenderTarget *p_rt); // Allocates memory. False: can't be drawn to.

	bool free_rid(RID p_rid);

	/* CANVAS TEXTURE API */
	virtual RID canvas_texture_allocate() override { return canvas_textures.allocate_rid(); }
	virtual void canvas_texture_initialize(RID p_rid) override { canvas_textures.initialize_rid(p_rid); }
	virtual void canvas_texture_free(RID p_rid) override { canvas_textures.free(p_rid); }
	virtual void canvas_texture_set_channel(RID p_canvas_texture, RSE::CanvasTextureChannel p_channel, RID p_texture) override;
	virtual void canvas_texture_set_texture_filter(RID p_item, RSE::CanvasItemTextureFilter p_filter) override;
	virtual void canvas_texture_set_texture_repeat(RID p_item, RSE::CanvasItemTextureRepeat p_repeat) override;

	/* TEXTURE API */
	virtual RID texture_allocate() override { return textures.allocate_rid(); }
	virtual void texture_free(RID p_rid) override;
	virtual void texture_2d_initialize(RID p_texture, const Ref<Image> &p_image) override;
#ifndef _3D_DISABLED
	void decode_lightmaps(); // Some of what is left, called in each frame.
	void finish_lightmap(RID p_texture);
	bool has_pending_lightmaps() const { return !pending_lightmaps.is_empty(); }
	virtual void texture_2d_layered_initialize(RID p_texture, const Vector<Ref<Image>> &p_layers, RSE::TextureLayeredType p_layered_type) override;
#else
	virtual void texture_2d_layered_initialize(RID p_texture, const Vector<Ref<Image>> &p_layers, RSE::TextureLayeredType p_layered_type) override { textures.initialize_rid(p_texture); }
#endif
	virtual void texture_3d_initialize(RID p_texture, Image::Format, int p_width, int p_height, int p_depth, bool p_mipmaps, const Vector<Ref<Image>> &p_data) override { textures.initialize_rid(p_texture); }
	virtual void texture_external_initialize(RID p_texture, int p_width, int p_height, uint64_t p_external_buffer) override { textures.initialize_rid(p_texture); }
	virtual void texture_drawable_initialize(RID p_texture, int p_width, int p_height, RSE::TextureDrawableFormat p_format, const Color &p_color, bool p_with_mipmaps) override { textures.initialize_rid(p_texture); }
	virtual void texture_rd_initialize(RID p_texture, const RID &p_rd_texture, const RSE::TextureLayeredType p_layer_type = RSE::TEXTURE_LAYERED_2D_ARRAY) override { textures.initialize_rid(p_texture); }
	virtual void texture_proxy_initialize(RID p_texture, RID p_base) override;
	virtual void texture_2d_update(RID p_texture, const Ref<Image> &p_image, int p_layer = 0) override;
	virtual void texture_proxy_update(RID p_proxy, RID p_base) override;
	virtual void texture_2d_placeholder_initialize(RID p_texture) override;
	virtual void texture_2d_layered_placeholder_initialize(RID p_texture, RSE::TextureLayeredType p_layered_type) override { texture_2d_placeholder_initialize(p_texture); }
	virtual void texture_3d_placeholder_initialize(RID p_texture) override { texture_2d_placeholder_initialize(p_texture); }
	virtual Ref<Image> texture_2d_get(RID p_texture) const override;
	virtual void texture_replace(RID p_texture, RID p_by_texture) override;
	virtual void texture_replace_compatible(RID p_texture, RID p_by_texture) override { texture_replace(p_texture, p_by_texture); }
	virtual void texture_set_size_override(RID p_texture, int p_width, int p_height) override;
	virtual Image::Format texture_get_format(RID p_texture) const override;
	virtual Size2 texture_size_with_proxy(RID p_proxy) override;

	/* RENDER TARGET */
	virtual RID render_target_create() override;
	virtual void render_target_free(RID p_rid) override;
	virtual void render_target_set_size(RID p_render_target, int p_width, int p_height, uint32_t p_view_count) override;
	virtual Size2i render_target_get_size(RID p_render_target) const override;
	virtual void render_target_set_transparent(RID p_render_target, bool p_is_transparent) override;
	virtual bool render_target_get_transparent(RID p_render_target) const override;
	virtual bool render_target_was_used(RID p_render_target) const override;
	virtual void render_target_set_as_unused(RID p_render_target) override;
	virtual void render_target_request_clear(RID p_render_target, const Color &p_clear_color) override;
	virtual bool render_target_is_clear_requested(RID p_render_target) override;
	virtual Color render_target_get_clear_request_color(RID p_render_target) override;
	virtual void render_target_disable_clear_request(RID p_render_target) override;
	virtual void render_target_do_clear_request(RID p_render_target) override;
	virtual RID render_target_get_texture(RID p_render_target) override;

	TextureStoragePSP();
	~TextureStoragePSP();
};
