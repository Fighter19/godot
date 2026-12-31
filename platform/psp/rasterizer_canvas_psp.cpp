/**************************************************************************/
/*  rasterizer_canvas_psp.cpp                                             */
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

#include "rasterizer_canvas_psp.h"

#include "rasterizer_psp.h"
#include "texture_storage_psp.h"

#include "core/math/math_funcs.h"
#include "servers/rendering/rendering_server_default.h"
#include "servers/rendering/rendering_server_globals.h"

#include <pspgu.h>

// Coordinates far outside of the screen overflow the GE's fixed point rasterizer, geometry
// is clipped on the CPU before it gets there.
static constexpr float GUARD_MIN = -1024.0f;
static constexpr float GUARD_MAX = 2047.0f;

static _FORCE_INLINE_ uint32_t mul_colors(uint32_t p_a, uint32_t p_b) {
	if (p_a == 0xFFFFFFFF) {
		return p_b;
	}
	if (p_b == 0xFFFFFFFF) {
		return p_a;
	}
	uint32_t r = 0;
	for (int i = 0; i < 32; i += 8) {
		const uint32_t v = ((p_a >> i) & 0xFF) * ((p_b >> i) & 0xFF) + 128;
		r |= ((v + (v >> 8)) >> 8) << i;
	}
	return r;
}

RasterizerCanvasPSP::PolygonID RasterizerCanvasPSP::request_polygon(const Vector<int> &p_indices, const Vector<Point2> &p_points, const Vector<Color> &p_colors, const Vector<Point2> &p_uvs, const Vector<int> &p_bones, const Vector<float> &p_weights, int p_count) {
	ERR_FAIL_COND_V(p_points.is_empty() || p_points.size() > 65535, 0);
	PolygonData *polygon = memnew(PolygonData);
	polygon->points.resize(p_points.size());
	memcpy(polygon->points.ptr(), p_points.ptr(), p_points.size() * sizeof(Vector2));
	if (p_uvs.size() == p_points.size()) {
		polygon->uvs.resize(p_uvs.size());
		memcpy(polygon->uvs.ptr(), p_uvs.ptr(), p_uvs.size() * sizeof(Vector2));
	}
	const int colors = p_colors.size() == p_points.size() ? p_colors.size() : 1;
	polygon->colors.resize(colors);
	for (int i = 0; i < colors; i++) {
		polygon->colors[i] = p_colors.is_empty() ? 0xFFFFFFFF : GuContext::pack_color(p_colors[i]);
	}
	const int count = p_count < 0 ? p_indices.size() : MIN(p_count, (int)p_indices.size());
	polygon->indices.resize(count);
	for (int i = 0; i < count; i++) {
		const int index = p_indices[i];
		polygon->indices[i] = index >= 0 && index < p_points.size() ? index : 0;
	}
	return (PolygonID)(uintptr_t)polygon;
}

void RasterizerCanvasPSP::free_polygon(PolygonID p_polygon) {
	memdelete((PolygonData *)(uintptr_t)p_polygon);
}

void RasterizerCanvasPSP::_set_texture(RID p_texture, const Item *p_item, bool p_force_repeat) {
	TextureStoragePSP *storage = TextureStoragePSP::get_singleton();

	RSE::CanvasItemTextureFilter filter = p_item && p_item->texture_filter != RSE::CANVAS_ITEM_TEXTURE_FILTER_DEFAULT ? p_item->texture_filter : default_filter;
	RSE::CanvasItemTextureRepeat repeat = p_item && p_item->texture_repeat != RSE::CANVAS_ITEM_TEXTURE_REPEAT_DEFAULT ? p_item->texture_repeat : default_repeat;

	RID rid = p_texture;
	if (rid.is_valid()) {
		const TextureStoragePSP::CanvasTexture *ct = storage->get_canvas_texture(rid);
		if (ct) {
			rid = ct->diffuse;
			if (ct->filter != RSE::CANVAS_ITEM_TEXTURE_FILTER_DEFAULT) {
				filter = ct->filter;
			}
			if (ct->repeat != RSE::CANVAS_ITEM_TEXTURE_REPEAT_DEFAULT) {
				repeat = ct->repeat;
			}
		}
	}

	const TextureStoragePSP::Texture *texture = rid.is_valid() ? storage->get_texture(rid) : nullptr;
	if (!texture || !texture->gu.data) {
		state.texture = nullptr;
		state.texture_version = 0;
		state.repeat = false;
		state.linear = false;
		tex_scale_x = 1.0f;
		tex_scale_y = 1.0f;
		tex_size = Size2(1, 1);
		tex_can_wrap = true;
		return;
	}
	state.texture = &texture->gu;
	state.texture_version = texture->version;
	state.linear = filter != RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST && filter != RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS && filter != RSE::CANVAS_ITEM_TEXTURE_FILTER_NEAREST_WITH_MIPMAPS_ANISOTROPIC;
	state.repeat = p_force_repeat || repeat == RSE::CANVAS_ITEM_TEXTURE_REPEAT_ENABLED || repeat == RSE::CANVAS_ITEM_TEXTURE_REPEAT_MIRROR;
	tex_scale_x = texture->scale_x;
	tex_scale_y = texture->scale_y;
	tex_texels_w = texture->gu.content_w;
	tex_texels_h = texture->gu.content_h;
	tex_size = Size2(tex_texels_w / tex_scale_x, tex_texels_h / tex_scale_y);
	tex_can_wrap = texture->gu.can_wrap();
}

void RasterizerCanvasPSP::_set_clip(const Rect2i &p_rect) {
	const Rect2i rect = p_rect.intersection(target_rect);
	clip = rect;
	gu->set_scissor(rect);
}

void RasterizerCanvasPSP::_draw_triangle(const Corner &p_a, const Corner &p_b, const Corner &p_c) {
	const float min_x = MIN(p_a.x, MIN(p_b.x, p_c.x));
	const float max_x = MAX(p_a.x, MAX(p_b.x, p_c.x));
	const float min_y = MIN(p_a.y, MIN(p_b.y, p_c.y));
	const float max_y = MAX(p_a.y, MAX(p_b.y, p_c.y));
	if (max_x <= clip.position.x || max_y <= clip.position.y || min_x >= clip.position.x + clip.size.x || min_y >= clip.position.y + clip.size.y) {
		return;
	}
	if (min_x >= GUARD_MIN && min_y >= GUARD_MIN && max_x <= GUARD_MAX && max_y <= GUARD_MAX) {
		GuVertex *v = gu->add_vertices(GU_TRIANGLES, 3, state);
		v[0] = { p_a.u, p_a.v, p_a.color, p_a.x, p_a.y, 0.0f };
		v[1] = { p_b.u, p_b.v, p_b.color, p_b.x, p_b.y, 0.0f };
		v[2] = { p_c.u, p_c.v, p_c.color, p_c.x, p_c.y, 0.0f };
		return;
	}

	// Sutherland-Hodgman against the four guard planes.
	Corner buffers[2][8] = { { p_a, p_b, p_c } };
	int count = 3;
	int which = 0;
	for (int plane = 0; plane < 4 && count; plane++) {
		const Corner *in = buffers[which];
		Corner *out = buffers[which ^ 1];
		int out_count = 0;
		auto distance = [plane](const Corner &c) -> float {
			switch (plane) {
				case 0:
					return c.x - GUARD_MIN;
				case 1:
					return GUARD_MAX - c.x;
				case 2:
					return c.y - GUARD_MIN;
				default:
					return GUARD_MAX - c.y;
			}
		};
		for (int i = 0; i < count; i++) {
			const Corner &from = in[i];
			const Corner &to = in[(i + 1) % count];
			const float d0 = distance(from);
			const float d1 = distance(to);
			if (d0 >= 0.0f) {
				out[out_count++] = from;
			}
			if ((d0 >= 0.0f) != (d1 >= 0.0f)) {
				const float t = d0 / (d0 - d1);
				Corner c;
				c.x = from.x + (to.x - from.x) * t;
				c.y = from.y + (to.y - from.y) * t;
				c.u = from.u + (to.u - from.u) * t;
				c.v = from.v + (to.v - from.v) * t;
				c.color = 0;
				for (int s = 0; s < 32; s += 8) {
					const float a = (from.color >> s) & 0xFF;
					const float b = (to.color >> s) & 0xFF;
					c.color |= (uint32_t)(a + (b - a) * t) << s;
				}
				out[out_count++] = c;
			}
		}
		count = out_count;
		which ^= 1;
	}
	const Corner *c = buffers[which];
	for (int i = 2; i < count; i++) {
		GuVertex *v = gu->add_vertices(GU_TRIANGLES, 3, state);
		v[0] = { c[0].u, c[0].v, c[0].color, c[0].x, c[0].y, 0.0f };
		v[1] = { c[i - 1].u, c[i - 1].v, c[i - 1].color, c[i - 1].x, c[i - 1].y, 0.0f };
		v[2] = { c[i].u, c[i].v, c[i].color, c[i].x, c[i].y, 0.0f };
	}
}

void RasterizerCanvasPSP::_draw_line(Corner p_a, Corner p_b) {
	// Liang-Barsky against the visible area plus a pixel.
	const float dx = p_b.x - p_a.x;
	const float dy = p_b.y - p_a.y;
	const float p[4] = { -dx, dx, -dy, dy };
	const float q[4] = {
		p_a.x - (clip.position.x - 1.0f),
		clip.position.x + clip.size.x + 1.0f - p_a.x,
		p_a.y - (clip.position.y - 1.0f),
		clip.position.y + clip.size.y + 1.0f - p_a.y,
	};
	float t0 = 0.0f;
	float t1 = 1.0f;
	for (int i = 0; i < 4; i++) {
		if (p[i] == 0.0f) {
			if (q[i] < 0.0f) {
				return;
			}
			continue;
		}
		const float t = q[i] / p[i];
		if (p[i] < 0.0f) {
			t0 = MAX(t0, t);
		} else {
			t1 = MIN(t1, t);
		}
	}
	if (t0 > t1) {
		return;
	}
	GuVertex *v = gu->add_vertices(GU_LINES, 2, state);
	const float du = p_b.u - p_a.u;
	const float dv = p_b.v - p_a.v;
	v[0] = { p_a.u + du * t0, p_a.v + dv * t0, p_a.color, p_a.x + dx * t0, p_a.y + dy * t0, 0.0f };
	v[1] = { p_a.u + du * t1, p_a.v + dv * t1, p_b.color, p_a.x + dx * t1, p_a.y + dy * t1, 0.0f };
}

void RasterizerCanvasPSP::_draw_point(const Corner &p_a) {
	if (!clip.has_point(Point2(p_a.x, p_a.y))) {
		return;
	}
	GuVertex *v = gu->add_vertices(GU_POINTS, 1, state);
	v[0] = { p_a.u, p_a.v, p_a.color, p_a.x, p_a.y, 0.0f };
}

void RasterizerCanvasPSP::_draw_primitives(RSE::PrimitiveType p_primitive, const Corner *p_corners, const uint16_t *p_indices, uint32_t p_count) {
#define CORNER(m_i) p_corners[p_indices ? p_indices[m_i] : (m_i)]
	switch (p_primitive) {
		case RSE::PRIMITIVE_POINTS:
			for (uint32_t i = 0; i < p_count; i++) {
				_draw_point(CORNER(i));
			}
			break;
		case RSE::PRIMITIVE_LINES:
			for (uint32_t i = 0; i + 1 < p_count; i += 2) {
				_draw_line(CORNER(i), CORNER(i + 1));
			}
			break;
		case RSE::PRIMITIVE_LINE_STRIP:
			for (uint32_t i = 0; i + 1 < p_count; i++) {
				_draw_line(CORNER(i), CORNER(i + 1));
			}
			break;
		case RSE::PRIMITIVE_TRIANGLES:
			for (uint32_t i = 0; i + 2 < p_count; i += 3) {
				_draw_triangle(CORNER(i), CORNER(i + 1), CORNER(i + 2));
			}
			break;
		case RSE::PRIMITIVE_TRIANGLE_STRIP:
			for (uint32_t i = 0; i + 2 < p_count; i++) {
				_draw_triangle(CORNER(i), CORNER(i + 1), CORNER(i + 2));
			}
			break;
		default:
			break;
	}
#undef CORNER
}

void RasterizerCanvasPSP::_draw_rect_cell(const Transform2D &p_xform, const Rect2 &p_rect, float p_u0, float p_v0, float p_u1, float p_v1, uint32_t p_color) {
	const Vector2 a = p_xform.xform(p_rect.position);
	const Vector2 b = p_xform.xform(p_rect.position + p_rect.size);

	if (p_xform.columns[0].y == 0.0f && p_xform.columns[1].x == 0.0f) {
		// Screen aligned: two vertices, and the GE fills these twice as fast.
		float x0 = a.x, y0 = a.y, x1 = b.x, y1 = b.y;
		float u0 = p_u0, v0 = p_v0, u1 = p_u1, v1 = p_v1;
		if (snap) {
			x0 = Math::floor(x0 + 0.5f);
			y0 = Math::floor(y0 + 0.5f);
			x1 = Math::floor(x1 + 0.5f);
			y1 = Math::floor(y1 + 0.5f);
		}
		// Positions of a sprite must ascend: the GE rotates the texture if only one of the
		// axes is flipped.
		if (x0 > x1) {
			SWAP(x0, x1);
			SWAP(u0, u1);
		}
		if (y0 > y1) {
			SWAP(y0, y1);
			SWAP(v0, v1);
		}
		const float cx0 = clip.position.x;
		const float cy0 = clip.position.y;
		const float cx1 = cx0 + clip.size.x;
		const float cy1 = cy0 + clip.size.y;
		if (x1 <= cx0 || y1 <= cy0 || x0 >= cx1 || y0 >= cy1 || x1 <= x0 || y1 <= y0) {
			return;
		}
		// Only clip what may overflow, clipping everything would move texels by rounding.
		if (x0 < GUARD_MIN || x1 > GUARD_MAX) {
			const float du = (u1 - u0) / (x1 - x0);
			if (x0 < cx0) {
				u0 += (cx0 - x0) * du;
				x0 = cx0;
			}
			if (x1 > cx1) {
				u1 += (cx1 - x1) * du;
				x1 = cx1;
			}
		}
		if (y0 < GUARD_MIN || y1 > GUARD_MAX) {
			const float dv = (v1 - v0) / (y1 - y0);
			if (y0 < cy0) {
				v0 += (cy0 - y0) * dv;
				y0 = cy0;
			}
			if (y1 > cy1) {
				v1 += (cy1 - y1) * dv;
				y1 = cy1;
			}
		}

		// The GE draws in rows. With 8 KiB of texture cache, wide sprites are several times
		// faster in strips of at most 64 pixels.
		constexpr float STRIP = 64.0f;
		if (state.texture && x1 - x0 > STRIP) {
			const float du = (u1 - u0) / (x1 - x0);
			float x = MAX(x0, x0 + Math::floor((cx0 - x0) / STRIP) * STRIP);
			const float end = MIN(x1, cx1);
			while (x < end) {
				const float next = MIN(x + STRIP, x1);
				GuVertex *v = gu->add_vertices(GU_SPRITES, 2, state);
				v[0] = { u0 + (x - x0) * du, v0, p_color, x, y0, 0.0f };
				v[1] = { next == x1 ? u1 : u0 + (next - x0) * du, v1, p_color, next, y1, 0.0f };
				x = next;
			}
			return;
		}
		GuVertex *v = gu->add_vertices(GU_SPRITES, 2, state);
		v[0] = { u0, v0, p_color, x0, y0, 0.0f };
		v[1] = { u1, v1, p_color, x1, y1, 0.0f };
		return;
	}

	const Vector2 tr = p_xform.xform(Vector2(p_rect.position.x + p_rect.size.x, p_rect.position.y));
	const Vector2 bl = p_xform.xform(Vector2(p_rect.position.x, p_rect.position.y + p_rect.size.y));
	const Corner c[4] = {
		{ (float)a.x, (float)a.y, p_u0, p_v0, p_color },
		{ (float)tr.x, (float)tr.y, p_u1, p_v0, p_color },
		{ (float)b.x, (float)b.y, p_u1, p_v1, p_color },
		{ (float)bl.x, (float)bl.y, p_u0, p_v1, p_color },
	};
	_draw_triangle(c[0], c[1], c[2]);
	_draw_triangle(c[0], c[2], c[3]);
}

void RasterizerCanvasPSP::_draw_rect(const Transform2D &p_xform, const Rect2 &p_rect, float p_u0, float p_v0, float p_u1, float p_v1, uint32_t p_color) {
	if (p_rect.size.x <= 0.0f || p_rect.size.y <= 0.0f || !clip.has_area()) {
		return;
	}

	const float w = tex_texels_w;
	const float h = tex_texels_h;
	const bool out_x = MIN(p_u0, p_u1) < -0.01f || MAX(p_u0, p_u1) > w + 0.01f;
	const bool out_y = MIN(p_v0, p_v1) < -0.01f || MAX(p_v0, p_v1) > h + 0.01f;
	const bool large = Math::abs(p_u1 - p_u0) > 1024.0f || Math::abs(p_v1 - p_v0) > 1024.0f;
	if (!state.texture || !state.repeat || !(out_x || out_y) || (tex_can_wrap && !large)) {
		_draw_rect_cell(p_xform, p_rect, p_u0, p_v0, p_u1, p_v1, p_color);
		return;
	}

	// Repeat by hand: the GE only wraps at powers of two.
	if (Math::is_zero_approx(p_xform.determinant()) || p_u0 == p_u1 || p_v0 == p_v1) {
		return;
	}
	const Rect2 visible = p_xform.affine_inverse().xform(clip).intersection(p_rect);
	if (!visible.has_area()) {
		return;
	}
	const float du = (p_u1 - p_u0) / p_rect.size.x;
	const float dv = (p_v1 - p_v0) / p_rect.size.y;
	const float vu0 = p_u0 + (visible.position.x - p_rect.position.x) * du;
	const float vu1 = p_u0 + (visible.position.x + visible.size.x - p_rect.position.x) * du;
	const float vv0 = p_v0 + (visible.position.y - p_rect.position.y) * dv;
	const float vv1 = p_v0 + (visible.position.y + visible.size.y - p_rect.position.y) * dv;
	const int first_x = (int)Math::floor(MIN(vu0, vu1) / w);
	const int last_x = (int)Math::ceil(MAX(vu0, vu1) / w);
	const int first_y = (int)Math::floor(MIN(vv0, vv1) / h);
	const int last_y = (int)Math::ceil(MAX(vv0, vv1) / h);
	for (int ty = first_y; ty < last_y; ty++) {
		// The part of this repetition that is inside the rectangle, in texels.
		const float cv0 = MAX(ty * h, MIN(p_v0, p_v1));
		const float cv1 = MIN((ty + 1) * h, MAX(p_v0, p_v1));
		if (cv1 <= cv0) {
			continue;
		}
		const float va = dv > 0.0f ? cv0 : cv1; // At the top.
		const float vb = dv > 0.0f ? cv1 : cv0;
		const float ya = p_rect.position.y + (va - p_v0) / dv;
		const float yb = p_rect.position.y + (vb - p_v0) / dv;
		for (int tx = first_x; tx < last_x; tx++) {
			const float cu0 = MAX(tx * w, MIN(p_u0, p_u1));
			const float cu1 = MIN((tx + 1) * w, MAX(p_u0, p_u1));
			if (cu1 <= cu0) {
				continue;
			}
			const float ua = du > 0.0f ? cu0 : cu1;
			const float ub = du > 0.0f ? cu1 : cu0;
			const float xa = p_rect.position.x + (ua - p_u0) / du;
			const float xb = p_rect.position.x + (ub - p_u0) / du;
			_draw_rect_cell(p_xform, Rect2(xa, ya, xb - xa, yb - ya), ua - tx * w, va - ty * h, ub - tx * w, vb - ty * h, p_color);
		}
	}
}

void RasterizerCanvasPSP::_draw_ninepatch(const Transform2D &p_xform, const Item::CommandNinePatch *p_patch, uint32_t p_color) {
	const Rect2 source = p_patch->source != Rect2() ? p_patch->source : Rect2(Point2(), tex_size);
	const Rect2 &rect = p_patch->rect;

	// Positions and source coordinates along both axes.
	float pos[2][4];
	float src[2][4];
	int tiles[2] = { 1, 1 };
	float tile_size[2] = {}; // Drawn size of a tile, 0 to stretch.
	for (int axis = 0; axis < 2; axis++) {
		const float size = rect.size[axis];
		float begin = p_patch->margin[axis]; // Left, top, right, bottom.
		float end = p_patch->margin[axis + 2];
		pos[axis][0] = rect.position[axis];
		pos[axis][3] = pos[axis][0] + size;
		pos[axis][1] = pos[axis][0] + MIN(begin, size);
		pos[axis][2] = MAX(pos[axis][3] - end, pos[axis][1]);
		src[axis][0] = source.position[axis];
		src[axis][3] = src[axis][0] + source.size[axis];
		src[axis][1] = src[axis][0] + (pos[axis][1] - pos[axis][0]);
		src[axis][2] = src[axis][3] - (pos[axis][3] - pos[axis][2]);

		const RSE::NinePatchAxisMode mode = axis == 0 ? p_patch->axis_x : p_patch->axis_y;
		const float src_middle = src[axis][2] - src[axis][1];
		const float middle = pos[axis][2] - pos[axis][1];
		if (mode != RSE::NINE_PATCH_STRETCH && src_middle > 0.5f && middle > 0.0f) {
			if (mode == RSE::NINE_PATCH_TILE) {
				tile_size[axis] = src_middle;
			} else {
				tile_size[axis] = middle / MAX(1.0f, Math::floor(middle / src_middle + 0.5f));
			}
			tiles[axis] = CLAMP((int)Math::ceil(middle / tile_size[axis] - 0.001f), 1, 256);
		}
	}

	for (int y = 0; y < 3; y++) {
		for (int x = 0; x < 3; x++) {
			if (x == 1 && y == 1 && !p_patch->draw_center) {
				continue;
			}
			if (pos[0][x + 1] <= pos[0][x] || pos[1][y + 1] <= pos[1][y]) {
				continue;
			}
			const int count_x = x == 1 ? tiles[0] : 1;
			const int count_y = y == 1 ? tiles[1] : 1;
			for (int ty = 0; ty < count_y; ty++) {
				float y0 = pos[1][y], y1 = pos[1][y + 1];
				float v0 = src[1][y], v1 = src[1][y + 1];
				if (y == 1 && tile_size[1] > 0.0f) {
					y0 += ty * tile_size[1];
					const float full = y0 + tile_size[1];
					if (full > y1) {
						v1 = v0 + (v1 - v0) * (y1 - y0) / tile_size[1];
					} else {
						y1 = full;
					}
				}
				for (int tx = 0; tx < count_x; tx++) {
					float x0 = pos[0][x], x1 = pos[0][x + 1];
					float u0 = src[0][x], u1 = src[0][x + 1];
					if (x == 1 && tile_size[0] > 0.0f) {
						x0 += tx * tile_size[0];
						const float full = x0 + tile_size[0];
						if (full > x1) {
							u1 = u0 + (u1 - u0) * (x1 - x0) / tile_size[0];
						} else {
							x1 = full;
						}
					}
					_draw_rect_cell(p_xform, Rect2(x0, y0, x1 - x0, y1 - y0), u0 * tex_scale_x, v0 * tex_scale_y, u1 * tex_scale_x, v1 * tex_scale_y, p_color);
				}
			}
		}
	}
}

void RasterizerCanvasPSP::_draw_mesh(const Transform2D &p_xform, RID p_mesh, uint32_t p_color) {
	const RendererDummy::DummyMesh *mesh = MeshStoragePSP::get_singleton()->get_mesh(p_mesh);
	if (!mesh) {
		return;
	}
	for (const RenderingServerTypes::SurfaceData &surface : mesh->surfaces) {
		if (surface.format & RSE::ARRAY_FLAG_COMPRESS_ATTRIBUTES) {
			WARN_PRINT_ONCE("Meshes with compressed attributes can't be drawn on the PSP.");
			continue;
		}
		const uint32_t count = surface.vertex_count;
		const int vertex_stride = (surface.format & RSE::ARRAY_FLAG_USE_2D_VERTICES) ? 8 : 12;
		if (count == 0 || (uint32_t)surface.vertex_data.size() < count * vertex_stride) {
			continue;
		}
		uint32_t attribute_stride = 0;
		int color_offset = -1;
		int uv_offset = -1;
		if (surface.format & RSE::ARRAY_FORMAT_COLOR) {
			color_offset = 0;
			attribute_stride += 4;
		}
		if (surface.format & RSE::ARRAY_FORMAT_TEX_UV) {
			uv_offset = attribute_stride;
		}
		attribute_stride = surface.attribute_data.size() / count;

		if (corners.size() < count) {
			corners.resize(count);
		}
		const uint8_t *vertices = surface.vertex_data.ptr();
		const uint8_t *attributes = surface.attribute_data.ptr();
		for (uint32_t i = 0; i < count; i++) {
			const float *p = (const float *)(vertices + i * vertex_stride);
			const Vector2 pos = p_xform.xform(Vector2(p[0], p[1]));
			Corner &c = corners[i];
			c.x = pos.x;
			c.y = pos.y;
			if (uv_offset >= 0) {
				const float *uv = (const float *)(attributes + i * attribute_stride + uv_offset);
				c.u = uv[0] * tex_texels_w;
				c.v = uv[1] * tex_texels_h;
			} else {
				c.u = 0.0f;
				c.v = 0.0f;
			}
			c.color = color_offset >= 0 ? mul_colors(*(const uint32_t *)(attributes + i * attribute_stride), p_color) : p_color;
		}
		if (surface.index_count) {
			if (count <= 65536) {
				_draw_primitives(surface.primitive, corners.ptr(), (const uint16_t *)surface.index_data.ptr(), surface.index_count);
			}
		} else {
			_draw_primitives(surface.primitive, corners.ptr(), nullptr, count);
		}
	}
}

void RasterizerCanvasPSP::_draw_item(const Item *p_item, const Color &p_modulate, const Item *p_clip_owner, const Vector2 &p_repeat_offset) {
	Transform2D base = p_item->final_transform;
	if (p_repeat_offset != Vector2()) {
		base.columns[2] += p_item->repeat_source_item->final_transform.basis_xform(p_repeat_offset);
	}
	base = target_offset * base;
	Transform2D xform = base;
	const Color base_color = p_item->final_modulate * p_modulate;
	const uint32_t packed_color = GuContext::pack_color(base_color);
	bool skipping = false;
	bool clip_ignored = false;

	for (const Item::Command *c = p_item->commands; c; c = c->next) {
		if (skipping && c->type != Item::Command::TYPE_ANIMATION_SLICE) {
			continue;
		}
		switch (c->type) {
			case Item::Command::TYPE_RECT: {
				const Item::CommandRect *rect = static_cast<const Item::CommandRect *>(c);
				Rect2 dst = rect->rect;
				if (dst.size.x < 0) {
					dst.position.x += dst.size.x;
					dst.size.x = -dst.size.x;
				}
				if (dst.size.y < 0) {
					dst.position.y += dst.size.y;
					dst.size.y = -dst.size.y;
				}
				const uint32_t color = GuContext::pack_color(rect->modulate * base_color);
				_set_texture(rect->texture, p_item, rect->flags & CANVAS_RECT_TILE);
				if (!state.texture) {
					if (rect->texture.is_null()) {
						_draw_rect_cell(xform, dst, 0, 0, 0, 0, color);
					}
					break;
				}

				float u0 = 0.0f;
				float v0 = 0.0f;
				float u1 = tex_texels_w;
				float v1 = tex_texels_h;
				if (rect->flags & CANVAS_RECT_REGION) {
					u0 = rect->source.position.x * tex_scale_x;
					v0 = rect->source.position.y * tex_scale_y;
					u1 = u0 + Math::abs(rect->source.size.x) * tex_scale_x;
					v1 = v0 + Math::abs(rect->source.size.y) * tex_scale_y;
					if ((rect->flags & CANVAS_RECT_CLIP_UV) && state.linear) {
						u0 += 0.5f;
						v0 += 0.5f;
						u1 = MAX(u1 - 0.5f, u0);
						v1 = MAX(v1 - 0.5f, v0);
					}
				}
				bool flip_h = rect->flags & CANVAS_RECT_FLIP_H;
				bool flip_v = rect->flags & CANVAS_RECT_FLIP_V;
				if (rect->flags & CANVAS_RECT_REGION) {
					flip_h = flip_h != (rect->source.size.x < 0);
					flip_v = flip_v != (rect->source.size.y < 0);
				}
				if (rect->flags & CANVAS_RECT_TRANSPOSE) {
					// The texture's x axis runs along the rectangle's y axis: draw the
					// rectangle with swapped axes.
					Transform2D swapped;
					swapped.columns[0] = Vector2(0, 1);
					swapped.columns[1] = Vector2(1, 0);
					// Flips are applied to the rectangle, not to the texture.
					if (flip_h) {
						SWAP(v0, v1);
					}
					if (flip_v) {
						SWAP(u0, u1);
					}
					_draw_rect(xform * swapped, Rect2(dst.position.y, dst.position.x, dst.size.y, dst.size.x), u0, v0, u1, v1, color);
					break;
				}
				if (flip_h) {
					SWAP(u0, u1);
				}
				if (flip_v) {
					SWAP(v0, v1);
				}
				_draw_rect(xform, dst, u0, v0, u1, v1, color);
			} break;

			case Item::Command::TYPE_NINEPATCH: {
				const Item::CommandNinePatch *patch = static_cast<const Item::CommandNinePatch *>(c);
				_set_texture(patch->texture, p_item);
				if (state.texture) {
					_draw_ninepatch(xform, patch, GuContext::pack_color(patch->color * base_color));
				}
			} break;

			case Item::Command::TYPE_POLYGON: {
				const Item::CommandPolygon *command = static_cast<const Item::CommandPolygon *>(c);
				const PolygonData *polygon = (const PolygonData *)(uintptr_t)command->polygon.polygon_id;
				if (!polygon) {
					break;
				}
				_set_texture(command->texture, p_item);
				const uint32_t count = polygon->points.size();
				if (corners.size() < count) {
					corners.resize(count);
				}
				const bool has_uvs = state.texture && !polygon->uvs.is_empty();
				const uint32_t first_color = mul_colors(polygon->colors[0], packed_color);
				const bool colors = polygon->colors.size() > 1;
				for (uint32_t i = 0; i < count; i++) {
					const Vector2 p = xform.xform(polygon->points[i]);
					corners[i] = {
						(float)p.x,
						(float)p.y,
						has_uvs ? (float)polygon->uvs[i].x * tex_texels_w : 0.0f,
						has_uvs ? (float)polygon->uvs[i].y * tex_texels_h : 0.0f,
						colors ? mul_colors(polygon->colors[i], packed_color) : first_color,
					};
				}
				if (polygon->indices.is_empty()) {
					_draw_primitives(command->primitive, corners.ptr(), nullptr, count);
				} else {
					_draw_primitives(command->primitive, corners.ptr(), polygon->indices.ptr(), polygon->indices.size());
				}
			} break;

			case Item::Command::TYPE_PRIMITIVE: {
				const Item::CommandPrimitive *primitive = static_cast<const Item::CommandPrimitive *>(c);
				_set_texture(primitive->texture, p_item);
				Corner v[4];
				for (uint32_t i = 0; i < MIN(primitive->point_count, 4u); i++) {
					const Vector2 p = xform.xform(primitive->points[i]);
					v[i] = {
						(float)p.x,
						(float)p.y,
						(float)primitive->uvs[i].x * tex_texels_w,
						(float)primitive->uvs[i].y * tex_texels_h,
						GuContext::pack_color(primitive->colors[i] * base_color),
					};
				}
				switch (primitive->point_count) {
					case 1:
						_draw_point(v[0]);
						break;
					case 2:
						_draw_line(v[0], v[1]);
						break;
					case 4:
						_draw_triangle(v[0], v[2], v[3]);
						[[fallthrough]];
					case 3:
						_draw_triangle(v[0], v[1], v[2]);
						break;
					default:
						break;
				}
			} break;

			case Item::Command::TYPE_MESH: {
				const Item::CommandMesh *mesh = static_cast<const Item::CommandMesh *>(c);
				_set_texture(mesh->texture, p_item);
				_draw_mesh(xform * mesh->transform, mesh->mesh, GuContext::pack_color(mesh->modulate * base_color));
			} break;

			case Item::Command::TYPE_MULTIMESH: {
				const Item::CommandMultiMesh *command = static_cast<const Item::CommandMultiMesh *>(c);
				const MeshStoragePSP::MultiMesh *multimesh = MeshStoragePSP::get_singleton()->get_multimesh(command->multimesh);
				if (!multimesh || multimesh->format != RSE::MULTIMESH_TRANSFORM_2D) {
					break;
				}
				_set_texture(command->texture, p_item);
				const int count = multimesh->visible_instances >= 0 ? MIN(multimesh->visible_instances, multimesh->instances) : multimesh->instances;
				const float *data = multimesh->buffer.ptr();
				for (int i = 0; i < count; i++, data += multimesh->stride) {
					uint32_t color = packed_color;
					if (multimesh->use_colors) {
						const float *cd = data + 8;
						if (cd[3] <= 0.0f) {
							continue;
						}
						color = GuContext::pack_color(Color(cd[0], cd[1], cd[2], cd[3]) * base_color);
					}
					const Transform2D instance(data[0], data[4], data[1], data[5], data[3], data[7]);
					if (instance.columns[0] == Vector2() && instance.columns[1] == Vector2()) {
						continue; // An inactive particle.
					}
					_draw_mesh(xform * instance, multimesh->mesh, color);
				}
			} break;

			case Item::Command::TYPE_PARTICLES: {
				WARN_PRINT_ONCE("GPUParticles2D is not supported on the PSP, use CPUParticles2D.");
			} break;

			case Item::Command::TYPE_TRANSFORM: {
				xform = base * static_cast<const Item::CommandTransform *>(c)->xform;
			} break;

			case Item::Command::TYPE_CLIP_IGNORE: {
				const bool ignore = static_cast<const Item::CommandClipIgnore *>(c)->ignore;
				if (p_clip_owner && ignore != clip_ignored) {
					clip_ignored = ignore;
					_set_clip(ignore ? target_rect : Rect2i(target_offset.xform(p_clip_owner->final_clip_rect)));
				}
			} break;

			case Item::Command::TYPE_ANIMATION_SLICE: {
				const Item::CommandAnimationSlice *slice = static_cast<const Item::CommandAnimationSlice *>(c);
				const double time = Math::fposmod(RSG::rasterizer->get_total_time() - slice->offset, slice->animation_length);
				skipping = !(time >= slice->slice_begin && time < slice->slice_end);
				RenderingServerDefault::redraw_request();
			} break;
		}
	}

	if (clip_ignored) {
		_set_clip(Rect2i(target_offset.xform(p_clip_owner->final_clip_rect)));
	}
}

void RasterizerCanvasPSP::canvas_render_items(RID p_to_render_target, Item *p_item_list, const Color &p_modulate, Light *p_light_list, Light *p_directional_list, const Transform2D &p_canvas_transform, RSE::CanvasItemTextureFilter p_default_filter, RSE::CanvasItemTextureRepeat p_default_repeat, bool p_snap_2d_vertices_to_pixel, bool &r_sdf_used, RenderingServerTypes::RenderInfo *r_render_info) {
	r_sdf_used = false;
	gu = GuContext::get_singleton();
	TextureStoragePSP *storage = TextureStoragePSP::get_singleton();
	TextureStoragePSP::RenderTarget *rt = storage->get_render_target(p_to_render_target);
	ERR_FAIL_NULL(rt);

	storage->render_target_do_clear_request(p_to_render_target);
	rt->used = true;
	if (!p_item_list || !storage->render_target_prepare(rt)) {
		return;
	}

	target_offset = Transform2D();
	if (rt->on_screen) {
		target_offset.columns[2] = rt->screen_position;
		target_rect = Rect2i(rt->screen_position, rt->size).intersection(Rect2i(0, 0, 480, 272));
		gu->set_target(gu->get_back_buffer());
	} else {
		target_rect = Rect2i(Point2i(), rt->size);
		gu->set_target(rt->gu);
	}
	default_filter = p_default_filter;
	default_repeat = p_default_repeat;
	snap = p_snap_2d_vertices_to_pixel;

	const Item *clip_owner = nullptr;
	Item *group_owner = nullptr;
	_set_clip(target_rect);

	const MaterialStoragePSP *materials = MaterialStoragePSP::get_singleton();
	RID last_material;
	state.blend = GuContext::BLEND_MIX;

	auto draw = [&](Item *p_item) {
		if (p_item->final_clip_owner != clip_owner) {
			clip_owner = p_item->final_clip_owner;
			_set_clip(clip_owner ? Rect2i(target_offset.xform(clip_owner->final_clip_rect)) : target_rect);
		}
		if (!clip.has_area()) {
			return;
		}
		const RID material = p_item->material_owner ? p_item->material_owner->material : p_item->material;
		if (material != last_material) {
			last_material = material;
			state.blend = materials->get_blend_mode(material);
		}

		if (p_item->repeat_size.x == 0 && p_item->repeat_size.y == 0) {
			_draw_item(p_item, p_modulate, clip_owner, Vector2());
			return;
		}
		const Vector2 start = p_item->repeat_size * -(p_item->repeat_times / 2);
		const int times_x = p_item->repeat_size.x ? p_item->repeat_times : 0;
		const int times_y = p_item->repeat_size.y ? p_item->repeat_times : 0;
		for (int y = 0; y <= times_y; y++) {
			for (int x = 0; x <= times_x; x++) {
				_draw_item(p_item, p_modulate, clip_owner, start + Vector2(x, y) * p_item->repeat_size);
			}
		}
	};

	for (Item *item = p_item_list; item; item = item->next) {
		// Canvas groups need a second render target of the size of the screen. Their items
		// are drawn one by one instead, without clipping to the parent.
		if (item->canvas_group_owner) {
			if (!group_owner) {
				group_owner = item->canvas_group_owner;
				if (group_owner->canvas_group && group_owner->canvas_group->mode == RSE::CANVAS_GROUP_MODE_CLIP_AND_DRAW) {
					draw(group_owner);
				}
			}
			item->canvas_group_owner = nullptr; // Must be cleared.
		}
		if (item == group_owner) {
			group_owner = nullptr;
			continue;
		}
		if (item->canvas_group && item->canvas_group->mode != RSE::CANVAS_GROUP_MODE_CLIP_AND_DRAW) {
			continue;
		}
		draw(item);
	}
	gu->flush();

	if (r_render_info) {
		r_render_info->info[RSE::VIEWPORT_RENDER_INFO_TYPE_CANVAS][RSE::VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME] = gu->get_batches_drawn();
	}
}

void RasterizerCanvasPSP::draw_texture(const GuTexture *p_texture, uint32_t p_version, const Rect2 &p_src_texels, const Rect2 &p_dst, bool p_linear, GuContext::BlendMode p_blend) {
	gu = GuContext::get_singleton();
	target_rect = Rect2i(0, 0, 480, 272);
	_set_clip(target_rect);
	state.texture = p_texture;
	state.texture_version = p_version;
	state.linear = p_linear;
	state.repeat = false;
	state.blend = p_blend;
	snap = false;
	_draw_rect_cell(Transform2D(), p_dst, p_src_texels.position.x, p_src_texels.position.y, p_src_texels.position.x + p_src_texels.size.x, p_src_texels.position.y + p_src_texels.size.y, 0xFFFFFFFF);
	gu->flush();
}
