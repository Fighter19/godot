/**************************************************************************/
/*  gu_context_psp.cpp                                                    */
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

#include "gu_context_psp.h"

#include "file_access_psp.h"

#include "core/io/resource_keep_alive.h"
#include "core/os/memory.h"

#include <malloc.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspthreadman.h>
#include <psputils.h>
#include <vramalloc.h>

#include <cstdlib>

GuContext *GuContext::singleton = nullptr;

static constexpr int SCREEN_WIDTH = 480;
static constexpr int SCREEN_HEIGHT = 272;
static constexpr int SCREEN_STRIDE = 512;

static constexpr int VERTEX_TYPE = GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D;

void GuContext::initialize(bool p_32_bit) {
	const int psm = p_32_bit ? GU_PSM_8888 : GU_PSM_5650;
	const uint32_t size = SCREEN_STRIDE * SCREEN_HEIGHT * (p_32_bit ? 4 : 2);
	for (GuTarget &buffer : screen) {
		void *memory = vramalloc(size);
		ERR_FAIL_NULL(memory);
		buffer.vram_offset = (uint32_t)vGuPointer(memory);
		buffer.stride = SCREEN_STRIDE;
		buffer.width = SCREEN_WIDTH;
		buffer.height = SCREEN_HEIGHT;
		buffer.psm = psm;
		memset((void *)((uint32_t)vCPUPointer(memory) | 0x40000000), 0, size);
	}
	for (FrameData &data : frames) {
		data.list = (uint32_t *)memalign(64, LIST_SIZE);
		CRASH_COND(!data.list);
		// The list is written through the uncached mirror: no line may stay in the cache.
		sceKernelDcacheWritebackInvalidateRange(data.list, LIST_SIZE);
	}

	sceGuInit();
	_start_list();
	sceGuOffset(2048 - SCREEN_WIDTH / 2, 2048 - SCREEN_HEIGHT / 2); // Only for 3D.
	sceGuDepthRange(0, 65535);
	sceGuDepthMask(GU_TRUE);
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_CULL_FACE);
	sceGuDisable(GU_LIGHTING);
	sceGuDisable(GU_CLIP_PLANES);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuShadeModel(GU_SMOOTH);
	sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
	sceGuTexScale(1.0f, 1.0f);
	sceGuTexOffset(0.0f, 0.0f);
	if (!p_32_bit) {
		static const ScePspIMatrix4 dither = {
			{ -4, 0, -3, 1 },
			{ 2, -2, 3, -1 },
			{ -3, 1, -4, 0 },
			{ 3, -1, 2, -2 },
		};
		sceGuSetDither(&dither);
		sceGuEnable(GU_DITHER);
	}
	sceGuFinish();
	sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);

	sceDisplaySetMode(0, SCREEN_WIDTH, SCREEN_HEIGHT);
	sceDisplaySetFrameBuf((void *)(0x04000000 + get_front_buffer().vram_offset), SCREEN_STRIDE, get_front_buffer().psm, PSP_DISPLAY_SETBUF_NEXTFRAME);
}

void GuContext::finalize() {
	sync();
	sceGuTerm();
	for (FrameData &data : frames) {
		for (void *memory : data.pending_frees) {
			::free(memory);
		}
		data.pending_frees.clear();
		for (GuVertex *memory : data.chunks) {
			::free(memory);
		}
		data.chunks.clear();
		::free(data.list);
		data.list = nullptr;
	}
}

void GuContext::_start_list() {
	sceGuStart(GU_DIRECT, (void *)((uint32_t)frames[frame].list | 0x40000000));
	applied_valid = false;
}

void GuContext::_wait_and_present() {
	if (!frame_submitted) {
		return;
	}
	frame_submitted = false;

	const uint64_t start = sceKernelGetSystemTimeWide();
	sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
	if (submitted_present) {
		// Only wait for a vblank if this frame has not already missed one: frames that take
		// 17 ms should not turn into frames of 33 ms.
		const bool late = sceDisplayGetVcount() - finish_vcount > 1;
		ge_wait_usec = sceKernelGetSystemTimeWide() - start;
		if (vsync && !late) {
			sceDisplayWaitVblankStart();
		}
		const GuTarget &shown = screen[back];
		sceDisplaySetFrameBuf((void *)(0x04000000 + shown.vram_offset), shown.stride, shown.psm, PSP_DISPLAY_SETBUF_IMMEDIATE);
		finish_vcount = sceDisplayGetVcount();
		back ^= 1;
	}
	const uint64_t end = sceKernelGetSystemTimeWide();
	wait_usec = end - start;
	cpu_usec = start - last_wait_end;
	last_wait_end = end;

	// The GE is idle: nothing freed so far is in use.
	_release_pending();
}

void GuContext::_release_pending() {
	for (FrameData &data : frames) {
		for (void *memory : data.pending_frees) {
			::free(memory);
		}
		data.pending_frees.clear();
	}
}

void GuContext::begin_frame() {
	if (in_frame) {
		return;
	}
	_wait_and_present();
	frame ^= 1;
	chunk = 0;
	chunk_used = 0;
	batch_prim = -1;
	batch_count = 0;
	stat_batches = 0;
	stat_vertices = 0;
	_start_list();
	in_frame = true;
	target = screen[back];
	scissor = Rect2i(0, 0, target.width, target.height);
	_apply_target();
}

void GuContext::end_frame(bool p_present) {
	if (!in_frame) {
		return;
	}
	flush();
	sceGuFinish();
	in_frame = false;
	frame_submitted = true;
	submitted_present = p_present;
	last_batches = stat_batches;
	last_vertices = stat_vertices;
}

void GuContext::sync() {
	if (in_frame) {
		flush();
		sceGuFinish();
		sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
		_start_list();
		_apply_target();
		// Vertex memory can be reused, the list starts over.
		chunk = 0;
		chunk_used = 0;
	} else if (frame_submitted) {
		sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
	}
}

bool GuContext::_check_list_space(uint32_t p_extra) {
	if ((uint32_t)sceGuCheckList() + p_extra > LIST_SIZE - LIST_MARGIN) {
		sceGuFinish();
		sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
		_start_list();
		_apply_target();
		return true;
	}
	return false;
}

void GuContext::_apply_target() {
	sceGuDrawBufferList(target.psm, (void *)target.vram_offset, target.stride);
	sceGuScissor(scissor.position.x, scissor.position.y, scissor.size.x, scissor.size.y);
	if (target.transparent) {
		// The GE never writes blended alpha, only the stencil value: opaque where drawn.
		sceGuEnable(GU_STENCIL_TEST);
		sceGuStencilFunc(GU_ALWAYS, 0xFF, 0xFF);
		sceGuStencilOp(GU_KEEP, GU_KEEP, GU_REPLACE);
		sceGuEnable(GU_ALPHA_TEST);
		sceGuAlphaFunc(GU_GREATER, 0, 0xFF);
	} else {
		sceGuDisable(GU_STENCIL_TEST);
		sceGuDisable(GU_ALPHA_TEST);
	}
}

void GuContext::set_target(const GuTarget &p_target) {
	flush();
	_check_list_space();
	target = p_target;
	scissor = Rect2i(0, 0, target.width, target.height);
	_apply_target();
}

void GuContext::set_scissor(const Rect2i &p_rect) {
	Rect2i rect = p_rect.intersection(Rect2i(0, 0, target.width, target.height));
	if (rect == scissor) {
		return;
	}
	flush();
	scissor = rect;
	if (rect.has_area()) {
		sceGuScissor(rect.position.x, rect.position.y, rect.size.x, rect.size.y);
	}
}

void GuContext::clear(const Color &p_color) {
	flush();
	if (!scissor.has_area()) {
		return;
	}
	_check_list_space();
	// The alpha of an opaque viewport matters too, when its texture is drawn.
	const uint32_t color = pack_color(p_color) | (target.transparent ? 0 : 0xFF000000);
	sceGuClearColor(color);
	sceGuClearStencil(color >> 24);
	// sceGuClear covers the size given to sceGuDispBuffer, which is unset here, so the clear
	// is drawn by hand: clear mode sprites, 64 pixels wide, the GE's fastest fill.
	const int columns = (target.width + 63) / 64;
	struct ClearVertex {
		uint32_t color;
		int16_t x, y, z, pad;
	};
	ClearVertex *v = (ClearVertex *)sceGuGetMemory(columns * 2 * sizeof(ClearVertex));
	for (int i = 0; i < columns; i++) {
		v[i * 2 + 0] = { color, (int16_t)(i * 64), 0, 0, 0 };
		v[i * 2 + 1] = { color, (int16_t)MIN((i + 1) * 64, (int)target.width), (int16_t)target.height, 0, 0 };
	}
	sceGuSendCommandi(211, ((GU_COLOR_BUFFER_BIT | GU_STENCIL_BUFFER_BIT) << 8) | 1);
	sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, columns * 2, nullptr, v);
	sceGuSendCommandi(211, 0);
}

// True if the list was restarted.
bool GuContext::_next_chunk() {
	bool restarted = false;
	FrameData &data = frames[frame];
	if (!data.chunks.is_empty()) {
		chunk++;
	}
	if (chunk >= data.chunks.size()) {
		GuVertex *memory = (GuVertex *)memalign(64, CHUNK_VERTICES * sizeof(GuVertex));
		if (!memory) {
			// Out of memory: reuse the first chunk after the GE is done with it.
			CRASH_COND_MSG(data.chunks.is_empty(), "Out of memory for vertices.");
			sceGuFinish();
			sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
			_start_list();
			_apply_target();
			restarted = true;
			chunk = 0;
		} else {
			data.chunks.push_back(memory);
			chunk = data.chunks.size() - 1;
		}
	}
	chunk_used = 0;
	return restarted;
}

#ifndef _3D_DISABLED
GuVertex *GuContext::allocate_vertices(uint32_t p_count, bool &r_list_restarted) {
	r_list_restarted = false;
	if (p_count > CHUNK_VERTICES) {
		return nullptr;
	}
	if (frames[frame].chunks.is_empty() || chunk_used + p_count > CHUNK_VERTICES) {
		r_list_restarted = _next_chunk();
	}
	GuVertex *v = frames[frame].chunks[chunk] + chunk_used;
	chunk_used += p_count;
	return v;
}
#endif

GuVertex *GuContext::add_vertices(int p_prim, uint32_t p_count, const State &p_state) {
	CRASH_COND(p_count > CHUNK_VERTICES);
	// Strips and fans can't be joined.
	const bool joinable = p_prim == GU_SPRITES || p_prim == GU_TRIANGLES || p_prim == GU_LINES || p_prim == GU_POINTS;
	const bool same = joinable && p_prim == batch_prim &&
			p_state.texture == batch_state.texture && p_state.texture_version == batch_state.texture_version &&
			p_state.blend == batch_state.blend && p_state.linear == batch_state.linear && p_state.repeat == batch_state.repeat;
	const bool fits = !frames[frame].chunks.is_empty() && chunk_used + p_count <= CHUNK_VERTICES;
	if (!same || !fits) {
		flush();
		if (!fits) {
			_next_chunk();
		}
		batch_prim = p_prim;
		batch_state = p_state;
		batch_start = frames[frame].chunks[chunk] + chunk_used;
		batch_count = 0;
	}
	GuVertex *v = batch_start + batch_count;
	batch_count += p_count;
	chunk_used += p_count;
	return v;
}

void GuContext::_send_blend(BlendMode p_blend) {
	switch (p_blend) {
		case BLEND_ADD:
			sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFF);
			break;
		case BLEND_SUB:
			sceGuBlendFunc(GU_REVERSE_SUBTRACT, GU_SRC_ALPHA, GU_FIX, 0, 0xFFFFFF);
			break;
		case BLEND_MUL:
			sceGuBlendFunc(GU_ADD, GU_DST_COLOR, GU_FIX, 0, 0);
			break;
		case BLEND_PREMULT_ALPHA:
			sceGuBlendFunc(GU_ADD, GU_FIX, GU_ONE_MINUS_SRC_ALPHA, 0xFFFFFF, 0);
			break;
		default:
			sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
			break;
	}
}

void GuContext::_send_texture(const GuTexture *p_texture) {
	const GuTexture *t = p_texture;
	sceGuTexMode(t->psm, 0, 0, t->swizzled ? GU_TRUE : GU_FALSE);
	sceGuTexImage(0, 1 << t->log2_w, 1 << t->log2_h, t->stride, t->data);
	// After the texture mode: real hardware reads wrong entries if the palette is
	// loaded first (PPSSPP accepts both).
	if (t->clut) {
		sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
		sceGuClutLoad(t->clut_entries / 8, t->clut);
	}
	sceGuTexFlush();
}

void GuContext::_apply_state() {
	const State &s = batch_state;
	const bool all = !applied_valid;

	if (all || s.blend != applied.blend) {
		if (s.blend == BLEND_DISABLED) {
			sceGuDisable(GU_BLEND);
		} else {
			sceGuEnable(GU_BLEND);
			_send_blend(s.blend);
		}
	}

	const GuTexture *t = s.texture;
	if (all || (t != nullptr) != applied_texturing) {
		if (t) {
			sceGuEnable(GU_TEXTURE_2D);
		} else {
			sceGuDisable(GU_TEXTURE_2D);
		}
		applied_texturing = t != nullptr;
	}
	if (t) {
		if (all || s.texture != applied.texture || s.texture_version != applied.texture_version) {
			_send_texture(t);
		}
		if (all || !applied.texture || s.linear != applied.linear) {
			const int filter = s.linear ? GU_LINEAR : GU_NEAREST;
			sceGuTexFilter(filter, filter);
		}
		if (all || s.texture != applied.texture || s.repeat != applied.repeat) {
			// Repeating other sizes is up to the caller. With GU_REPEAT, filtering would blend
			// in the padding from the opposite side.
			const int wrap = s.repeat && t->can_wrap() ? GU_REPEAT : GU_CLAMP;
			sceGuTexWrap(wrap, wrap);
		}
		applied = s;
	} else {
		// Keep the texture part: the GE still has it.
		applied.blend = s.blend;
		if (all) {
			applied.texture = nullptr;
		}
	}
	applied_valid = true;
}

void GuContext::flush() {
	if (batch_count == 0) {
		batch_prim = -1;
		return;
	}
	if (scissor.has_area()) {
		_check_list_space();
		_apply_state();
		write_back(batch_start, batch_count * sizeof(GuVertex));
		sceGuDrawArray(batch_prim, VERTEX_TYPE, batch_count, nullptr, batch_start);
		stat_batches++;
		stat_vertices += batch_count;
	}
	batch_prim = -1;
	batch_count = 0;
}

void *GuContext::allocate(uint32_t p_size) {
	void *memory = memalign(64, p_size);
	while (!memory && (release_unused() || FileAccessPSP::stop_prefetch() || ResourceKeepAlive::evict_one())) {
		memory = memalign(64, p_size);
	}
	return memory;
}

bool GuContext::release_unused() {
	if (frames[0].pending_frees.is_empty() && frames[1].pending_frees.is_empty()) {
		return false;
	}
	sync();
	_release_pending();
	return true;
}

void GuContext::free_deferred(void *p_memory) {
	if (!p_memory) {
		return;
	}
	if (!in_frame && !frame_submitted) {
		::free(p_memory);
		return;
	}
	frames[frame].pending_frees.push_back(p_memory);
}

void GuContext::write_back(const void *p_memory, uint32_t p_size) {
	const uint32_t start = (uint32_t)p_memory & ~63u;
	const uint32_t end = ((uint32_t)p_memory + p_size + 63) & ~63u;
	sceKernelDcacheWritebackRange((const void *)start, end - start);
}

#ifndef _3D_DISABLED
bool GuContext::begin_3d(const Rect2i &p_viewport) {
	flush();
	if (!depth_buffer) {
		if (depth_buffer_failed) {
			return false;
		}
		depth_buffer = vramalloc(SCREEN_STRIDE * SCREEN_HEIGHT * 2);
		if (!depth_buffer) {
			depth_buffer_failed = true;
			ERR_FAIL_V_MSG(false, "Not enough video memory for a depth buffer.");
		}
	}
	ERR_FAIL_COND_V_MSG(target.height > SCREEN_HEIGHT, false, "3D viewports can be at most 272 pixels high on the PSP.");
	set_scissor(p_viewport);
	if (!scissor.has_area()) {
		return false;
	}
	_check_list_space();

	sceGuDepthBuffer(vGuPointer(depth_buffer), SCREEN_STRIDE);
	sceGuDepthMask(GU_FALSE);
	const int columns = (target.width + 63) / 64;
	struct ClearVertex {
		uint32_t color;
		uint16_t x, y, z, pad;
	};
	ClearVertex *v = (ClearVertex *)sceGuGetMemory(columns * 2 * sizeof(ClearVertex));
	for (int i = 0; i < columns; i++) {
		v[i * 2 + 0] = { 0, (uint16_t)(i * 64), 0, 65535, 0 };
		v[i * 2 + 1] = { 0, (uint16_t)((i + 1) * 64), target.height, 65535, 0 };
	}
	sceGuSendCommandi(211, (GU_DEPTH_BUFFER_BIT << 8) | 1);
	sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, columns * 2, nullptr, v);
	sceGuSendCommandi(211, 0);

	sceGuViewport(2048 - SCREEN_WIDTH / 2 + p_viewport.position.x + p_viewport.size.x / 2, 2048 - SCREEN_HEIGHT / 2 + p_viewport.position.y + p_viewport.size.y / 2, p_viewport.size.x, p_viewport.size.y);
	sceGuDepthRange(0, 65535);
	sceGuDepthFunc(GU_LEQUAL);
	sceGuEnable(GU_DEPTH_TEST);
	sceGuEnable(GU_CLIP_PLANES);
	return true;
}

void GuContext::end_3d() {
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDepthMask(GU_TRUE);
	sceGuDisable(GU_CLIP_PLANES);
	sceGuDisable(GU_CULL_FACE);
	sceGuDisable(GU_LIGHTING);
	sceGuDisable(GU_FOG);
	sceGuTexScale(1.0f, 1.0f);
	sceGuTexOffset(0.0f, 0.0f);
	_apply_target(); // The alpha test.
	applied_valid = false;
}
#endif

GuContext::GuContext() {
	singleton = this;
}

GuContext::~GuContext() {
	singleton = nullptr;
}
