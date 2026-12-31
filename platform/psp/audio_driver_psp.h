/**************************************************************************/
/*  audio_driver_psp.h                                                    */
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

#include "servers/audio/audio_driver.h"

// The engine is single-threaded, so AudioServer mixes on the main thread (pump(), once per
// frame) into a ring buffer. A small kernel thread, which runs no Godot code, feeds it to
// the hardware. A frame longer than the buffer makes a gap in the sound, nothing worse.
class AudioDriverPSP : public AudioDriver {
	static constexpr int OUTPUT_FRAMES = 256; // Frames per hardware buffer.

	static AudioDriverPSP *psp_singleton;

	int16_t *ring = nullptr; // Interleaved stereo.
	uint32_t ring_frames = 0; // Power of two.
	volatile uint32_t write_pos = 0; // In frames, free running.
	volatile uint32_t read_pos = 0;
	int32_t *mix_buffer = nullptr;
	uint32_t mix_frames = 0;
	int16_t *output[2] = { nullptr, nullptr };

	int mix_rate = 22050;
	int thread = -1;
	volatile bool exit_thread = false;
	bool active = false;
	bool pumping = false;

	static int _thread_func(unsigned int p_args, void *p_argp);

public:
	void pump();

	virtual const char *get_name() const override { return "PSP"; }
	virtual Error init() override;
	virtual void start() override;
	virtual int get_mix_rate() const override { return mix_rate; }
	virtual SpeakerMode get_speaker_mode() const override { return SPEAKER_MODE_STEREO; }
	virtual float get_latency() override;
	virtual void lock() override {}
	virtual void unlock() override {}
	virtual void finish() override;

	AudioDriverPSP();
};
