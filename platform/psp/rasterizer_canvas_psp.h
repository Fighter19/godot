/**************************************************************************/
/*  rasterizer_canvas_psp.h                                               */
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

#include "servers/rendering/dummy/rasterizer_canvas_dummy.h"

class RasterizerCanvasPSP : public RasterizerCanvasDummy {
	struct PolygonData {
		LocalVector<Vector2> points;
		LocalVector<Vector2> uvs;
		LocalVector<uint32_t> colors; // One, or one per point.
		LocalVector<uint16_t> indices;
	};

	// A corner in screen space. Texture coordinates in texels.
	struct Corner {
		float x, y, u, v;
		uint32_t color;
	};

	GuContext *gu = nullptr;
	GuContext::State state;

	RSE::CanvasItemTextureFilter default_filter = RSE::CANVAS_ITEM_TEXTURE_FILTER_LINEAR;
	RSE::CanvasItemTextureRepeat default_repeat = RSE::CANVAS_ITEM_TEXTURE_REPEAT_DISABLED;
	bool snap = false;
	Transform2D target_offset;
	Rect2i target_rect; // The part of the target that can be drawn to.
	Rect2 clip; // Current scissor, in target coordinates.

	// The texture set by _set_texture().
	float tex_scale_x = 1.0f; // Texels per project pixel.
	float tex_scale_y = 1.0f;
	Size2 tex_size = Size2(1, 1); // In project pixels.
	float tex_texels_w = 1.0f;
	float tex_texels_h = 1.0f;
	bool tex_can_wrap = true;

	void _set_texture(RID p_texture, const Item *p_item, bool p_force_repeat = false);
	void _set_clip(const Rect2i &p_rect);
	void _draw_item(const Item *p_item, const Color &p_modulate, const Item *p_clip_owner, const Vector2 &p_repeat_offset);

	void _draw_rect(const Transform2D &p_xform, const Rect2 &p_rect, float p_u0, float p_v0, float p_u1, float p_v1, uint32_t p_color);
	void _draw_rect_cell(const Transform2D &p_xform, const Rect2 &p_rect, float p_u0, float p_v0, float p_u1, float p_v1, uint32_t p_color);
	void _draw_ninepatch(const Transform2D &p_xform, const Item::CommandNinePatch *p_patch, uint32_t p_color);
	void _draw_triangle(const Corner &p_a, const Corner &p_b, const Corner &p_c);
	void _draw_line(Corner p_a, Corner p_b);
	void _draw_point(const Corner &p_a);
	void _draw_primitives(RSE::PrimitiveType p_primitive, const Corner *p_corners, const uint16_t *p_indices, uint32_t p_count);
	void _draw_mesh(const Transform2D &p_xform, RID p_mesh, uint32_t p_color);

	LocalVector<Corner> corners; // Scratch, kept to not allocate every frame.
	LocalVector<uint16_t> mesh_indices;

public:
	PolygonID request_polygon(const Vector<int> &p_indices, const Vector<Point2> &p_points, const Vector<Color> &p_colors, const Vector<Point2> &p_uvs = Vector<Point2>(), const Vector<int> &p_bones = Vector<int>(), const Vector<float> &p_weights = Vector<float>(), int p_count = -1) override;
	void free_polygon(PolygonID p_polygon) override;

	void canvas_render_items(RID p_to_render_target, Item *p_item_list, const Color &p_modulate, Light *p_light_list, Light *p_directional_list, const Transform2D &p_canvas_transform, RSE::CanvasItemTextureFilter p_default_filter, RSE::CanvasItemTextureRepeat p_default_repeat, bool p_snap_2d_vertices_to_pixel, bool &r_sdf_used, RenderingServerTypes::RenderInfo *r_render_info = nullptr) override;

	bool free(RID p_rid) override { return false; }

	// Draws a whole texture to a rectangle of the current target.
	void draw_texture(const GuTexture *p_texture, uint32_t p_version, const Rect2 &p_src_texels, const Rect2 &p_dst, bool p_linear, GuContext::BlendMode p_blend);
};
