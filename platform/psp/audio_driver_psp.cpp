/**************************************************************************/
/*  audio_driver_psp.cpp                                                  */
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

#include "audio_driver_psp.h"

#include "core/config/engine.h"
#include "core/math/math_funcs_binary.h"

#include <pspaudio.h>
#include <pspthreadman.h>

#include <malloc.h>

AudioDriverPSP *AudioDriverPSP::psp_singleton = nullptr;

int AudioDriverPSP::_thread_func(unsigned int p_args, void *p_argp) {
	AudioDriverPSP *ad = psp_singleton;
	int which = 0;
	while (!ad->exit_thread) {
		int16_t *out = ad->output[which];
		which ^= 1;
		const uint32_t available = ad->write_pos - ad->read_pos;
		const uint32_t frames = MIN(available, (uint32_t)OUTPUT_FRAMES);
		const uint32_t mask = ad->ring_frames - 1;
		for (uint32_t i = 0; i < frames; i++) {
			const int16_t *src = ad->ring + ((ad->read_pos + i) & mask) * 2;
			out[i * 2 + 0] = src[0];
			out[i * 2 + 1] = src[1];
		}
		memset(out + frames * 2, 0, (OUTPUT_FRAMES - frames) * 2 * sizeof(int16_t));
		__asm__ volatile("" ::: "memory");
		ad->read_pos = ad->read_pos + frames;
		// Blocks until the hardware can take the buffer. The library writes back the cache.
		if (sceAudioSRCOutputBlocking(PSP_AUDIO_VOLUME_MAX, out) < 0) {
			sceKernelDelayThread(5000);
		}
	}
	return 0;
}

void AudioDriverPSP::pump() {
	// Loading code may call this from inside a mix (a stream that reads its file).
	if (!active || pumping) {
		return;
	}
	pumping = true;
	const uint32_t mask = ring_frames - 1;
	while (ring_frames - (write_pos - read_pos) >= mix_frames) {
		audio_server_process(mix_frames, mix_buffer);
		int16_t *dst = ring + (write_pos & mask) * 2; // ring_frames is a multiple of mix_frames.
		for (uint32_t i = 0; i < mix_frames * 2; i++) {
			dst[i] = mix_buffer[i] >> 16;
		}
		__asm__ volatile("" ::: "memory");
		write_pos = write_pos + mix_frames;
	}
	pumping = false;
}

Error AudioDriverPSP::init() {
	// Rates the hardware can resample from. Lower rates cost proportionally less mixing.
	static const int rates[] = { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000 };
	const int wanted = _get_configured_mix_rate();
	mix_rate = rates[8];
	for (const int rate : rates) {
		if (rate >= wanted) {
			mix_rate = rate;
			break;
		}
	}

	const int latency = MAX(Engine::get_singleton()->get_audio_output_latency(), 20);
	mix_frames = 256;
	ring_frames = MAX(Math::next_power_of_2((uint32_t)(latency * mix_rate / 1000)), 1024u);

	ring = (int16_t *)memalloc(ring_frames * 2 * sizeof(int16_t));
	mix_buffer = (int32_t *)memalloc(mix_frames * 2 * sizeof(int32_t));
	for (int16_t *&buffer : output) {
		buffer = (int16_t *)memalign(64, OUTPUT_FRAMES * 2 * sizeof(int16_t));
		ERR_FAIL_NULL_V(buffer, ERR_OUT_OF_MEMORY);
		memset(buffer, 0, OUTPUT_FRAMES * 2 * sizeof(int16_t));
	}
	ERR_FAIL_COND_V(!ring || !mix_buffer, ERR_OUT_OF_MEMORY);

	// The SRC channel is the only one with a sample rate converter.
	ERR_FAIL_COND_V_MSG(sceAudioSRCChReserve(OUTPUT_FRAMES, mix_rate, 2) < 0, ERR_CANT_OPEN, "Can't reserve the PSP audio channel.");
	exit_thread = false;
	// Above the main thread (32), so that a busy frame can't starve the hardware.
	thread = sceKernelCreateThread("godot audio", _thread_func, 0x12, 0x1000, PSP_THREAD_ATTR_USER, nullptr);
	ERR_FAIL_COND_V(thread < 0, ERR_CANT_CREATE);
	return OK;
}

void AudioDriverPSP::start() {
	active = true;
	pump();
	sceKernelStartThread(thread, 0, nullptr);
}

float AudioDriverPSP::get_latency() {
	return (float)(write_pos - read_pos + 2 * OUTPUT_FRAMES) / mix_rate;
}

void AudioDriverPSP::finish() {
	active = false;
	exit_thread = true;
	if (thread >= 0) {
		SceUInt timeout = 200000;
		sceKernelWaitThreadEnd(thread, &timeout);
		sceKernelTerminateDeleteThread(thread);
		thread = -1;
	}
	while (sceAudioSRCChRelease() == (int)0x80260002) { // Still playing the last buffer.
		sceKernelDelayThread(1000);
	}
	if (ring) {
		memfree(ring);
		memfree(mix_buffer);
		ring = nullptr;
		mix_buffer = nullptr;
	}
	for (int16_t *&buffer : output) {
		::free(buffer);
		buffer = nullptr;
	}
}

AudioDriverPSP::AudioDriverPSP() {
	psp_singleton = this;
}
