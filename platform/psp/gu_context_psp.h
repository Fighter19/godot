/**************************************************************************/
/*  gu_context_psp.h                                                      */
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

#include "core/math/color.h"
#include "core/math/rect2i.h"
#include "core/templates/local_vector.h"
#include "core/typedefs.h"

// A texture as the GE sees it.
struct GuTexture {
	uint8_t *data = nullptr;
	uint32_t *clut = nullptr; // 8888 palette, 16-byte aligned, in the same allocation as data.
	uint32_t data_size = 0; // Bytes at data, palette included.
	uint16_t clut_entries = 0;
	uint8_t psm = 0;
	uint8_t log2_w = 0; // Power of two size given to the GE.
	uint8_t log2_h = 0;
	bool swizzled = false;
	bool vram = false; // Render target memory, not owned by the texture.
	uint16_t stride = 0; // Buffer width in pixels.
	uint16_t content_w = 0; // Used part of the power of two area.
	uint16_t content_h = 0;

	_FORCE_INLINE_ bool can_wrap() const { return content_w == (1 << log2_w) && content_h == (1 << log2_h); }
};

// Through mode vertex, positions in screen pixels and texture coordinates in texels.
struct GuVertex {
	float u, v;
	uint32_t color; // ABGR
	float x, y, z;
};

struct GuTarget {
	uint32_t vram_offset = 0;
	uint16_t stride = 0; // Buffer width in pixels.
	uint16_t width = 0;
	uint16_t height = 0;
	uint8_t psm = 0;
	bool transparent = false; // Alpha is written (through the stencil).
};

// Owns the GE: display list and vertex memory for two frames, cached state, batching, and
// memory that the GE may still be reading.
//
// The CPU builds frame N + 1 while the GE draws frame N: end_frame() only closes the list,
// and begin_frame() waits for it, shows it and frees what it used.
class GuContext {
public:
	static constexpr uint32_t CHUNK_VERTICES = 2048; // 48 KiB

	enum BlendMode : uint8_t {
		BLEND_MIX,
		BLEND_ADD,
		BLEND_SUB,
		BLEND_MUL,
		BLEND_PREMULT_ALPHA,
		BLEND_DISABLED,
	};

	struct State {
		const GuTexture *texture = nullptr;
		uint32_t texture_version = 0;
		BlendMode blend = BLEND_MIX;
		bool linear = false;
		bool repeat = false;
	};

private:
	static constexpr uint32_t LIST_SIZE = 96 * 1024;
	static constexpr uint32_t LIST_MARGIN = 2 * 1024;

	static GuContext *singleton;

	struct FrameData {
		uint32_t *list = nullptr;
		LocalVector<GuVertex *> chunks;
		LocalVector<void *> pending_frees;
	};
	FrameData frames[2];
	int frame = 0;
	bool in_frame = false;
	bool frame_submitted = false; // A finished list that was not shown yet.
	bool submitted_present = false;
	bool vsync = true;
	uint32_t finish_vcount = 0;

	uint32_t chunk = 0;
	uint32_t chunk_used = 0;

	// The batch being built.
	int batch_prim = -1;
	GuVertex *batch_start = nullptr;
	uint32_t batch_count = 0;
	State batch_state;

	// What the GE has.
	State applied;
	bool applied_valid = false;
	bool applied_texturing = false;

	GuTarget screen[2]; // Back buffer: screen[back].
	int back = 0;
	GuTarget target;
	Rect2i scissor;

	uint32_t stat_batches = 0;
	uint32_t stat_vertices = 0;
	uint32_t last_batches = 0;
	uint32_t last_vertices = 0;
	uint64_t wait_usec = 0;
	uint64_t ge_wait_usec = 0;
	uint64_t cpu_usec = 0;
	uint64_t last_wait_end = 0;

#ifndef _3D_DISABLED
	void *depth_buffer = nullptr;
	bool depth_buffer_failed = false;
#endif

	void _start_list();
	static void _send_blend(BlendMode p_blend);
	static void _send_texture(const GuTexture *p_texture);
	void _release_pending();
	void _apply_state();
	void _apply_target();
	bool _check_list_space(uint32_t p_extra = 0);
	bool _next_chunk();
	void _wait_and_present();

public:
	static GuContext *get_singleton() { return singleton; }

	void initialize(bool p_32_bit);
	void finalize();

	bool is_in_frame() const { return in_frame; }
	void begin_frame();
	void end_frame(bool p_present);
	void set_vsync(bool p_enable) { vsync = p_enable; }
	bool get_vsync() const { return vsync; }
	// Waits until the GE has read everything submitted so far.
	void sync();

	const GuTarget &get_back_buffer() const { return screen[back]; }
	const GuTarget &get_front_buffer() const { return screen[back ^ 1]; }

	void set_target(const GuTarget &p_target);
	void set_scissor(const Rect2i &p_rect);
	void clear(const Color &p_color);

	// Space for p_count vertices of a GU_SPRITES, GU_LINES, GU_TRIANGLES... batch. Vertices
	// of consecutive calls with equal state are drawn with a single command.
	GuVertex *add_vertices(int p_prim, uint32_t p_count, const State &p_state);
	void flush();

#ifndef _3D_DISABLED
	// Between these, sceGu*() may be called directly. Add no 2D vertices in there.
	bool begin_3d(const Rect2i &p_viewport);
	void end_3d();
	// Call before each draw. True if the list was restarted.
	bool reserve_list(uint32_t p_extra = 0) { return _check_list_space(p_extra); }
	// Memory for vertices of the frame, up to CHUNK_VERTICES. Call before reserve_list().
	GuVertex *allocate_vertices(uint32_t p_count, bool &r_list_restarted);
	void send_blend(BlendMode p_blend) { _send_blend(p_blend); }
	void send_texture(const GuTexture *p_texture) { _send_texture(p_texture); }
	void count_draw(uint32_t p_vertices) {
		stat_batches++;
		stat_vertices += p_vertices;
	}
#endif

	// memalign() that frees unused assets when there is no memory left.
	void *allocate(uint32_t p_size);
	// Frees memory (from memalign) once the GE can't be reading it any more.
	void free_deferred(void *p_memory);
	bool release_unused(); // Frees deferred memory now. Waits for the GE.
	void write_back(const void *p_memory, uint32_t p_size);

	uint32_t get_batches_drawn() const { return last_batches; }
	uint32_t get_vertices_drawn() const { return last_vertices; }
	uint64_t get_wait_usec() const { return wait_usec; }
	// Of the last frame: how long the CPU worked, and how long it then waited for the GE.
	uint64_t get_cpu_usec() const { return cpu_usec; }
	uint64_t get_ge_wait_usec() const { return ge_wait_usec; }

	static _FORCE_INLINE_ uint32_t pack_color(const Color &p_color) {
		// Float only: there is no double precision FPU, and Color::to_abgr32() rounds in double.
		const uint32_t r = (uint32_t)(CLAMP(p_color.r, 0.0f, 1.0f) * 255.0f + 0.5f);
		const uint32_t g = (uint32_t)(CLAMP(p_color.g, 0.0f, 1.0f) * 255.0f + 0.5f);
		const uint32_t b = (uint32_t)(CLAMP(p_color.b, 0.0f, 1.0f) * 255.0f + 0.5f);
		const uint32_t a = (uint32_t)(CLAMP(p_color.a, 0.0f, 1.0f) * 255.0f + 0.5f);
		return (a << 24) | (b << 16) | (g << 8) | r;
	}

	GuContext();
	~GuContext();
};
