/**************************************************************************/
/*  display_server_psp.cpp                                                */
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

#include "display_server_psp.h"

#include "gu_context_psp.h"
#include "rasterizer_psp.h"

#include <pspctrl.h>
#include <pspdebug.h>
#include <pspthreadman.h>

volatile bool DisplayServerPSP::close_requested = false;

Vector<String> DisplayServerPSP::get_rendering_drivers_func() {
	Vector<String> drivers;
	drivers.push_back("gu");
	return drivers;
}

DisplayServer *DisplayServerPSP::create_func(const String &p_rendering_driver, DisplayServerEnums::WindowMode p_mode, DisplayServerEnums::VSyncMode p_vsync_mode, uint32_t p_flags, const Vector2i *p_position, const Vector2i &p_resolution, int p_screen, DisplayServerEnums::Context p_context, int64_t p_parent_window, Error &r_error) {
	r_error = OK;
	RasterizerPSP::make_current();
	return memnew(DisplayServerPSP(p_vsync_mode));
}

void DisplayServerPSP::register_psp_driver() {
	register_create_function("psp", create_func, get_rendering_drivers_func);
}

void DisplayServerPSP::show_message(const String &p_message) {
	if (GuContext::get_singleton()) {
		GuContext::get_singleton()->sync();
	}
	pspDebugScreenInit();
	pspDebugScreenPrintf("\n%s\n\nPress X to continue.\n", p_message.utf8().get_data());
	SceCtrlData pad;
	do { // A button that is still held from before does not count.
		sceCtrlReadBufferPositive(&pad, 1);
	} while ((pad.Buttons & PSP_CTRL_CROSS) && !close_requested);
	do {
		sceCtrlReadBufferPositive(&pad, 1);
	} while (!(pad.Buttons & PSP_CTRL_CROSS) && !close_requested);
}

Vector<DisplayServerEnums::WindowID> DisplayServerPSP::get_window_list() const {
	Vector<DisplayServerEnums::WindowID> windows;
	windows.push_back(DisplayServerEnums::MAIN_WINDOW_ID);
	return windows;
}

void DisplayServerPSP::window_set_rect_changed_callback(const Callable &p_callable, DisplayServerEnums::WindowID p_window) {
	rect_changed_callback = p_callable;
	// The window never resizes: report its size once.
	if (rect_changed_callback.is_valid()) {
		rect_changed_callback.call(Rect2i(0, 0, WIDTH, HEIGHT));
	}
}

void DisplayServerPSP::window_set_vsync_mode(DisplayServerEnums::VSyncMode p_vsync_mode, DisplayServerEnums::WindowID p_window) {
	vsync_mode = p_vsync_mode;
	if (GuContext::get_singleton()) {
		GuContext::get_singleton()->set_vsync(p_vsync_mode != DisplayServerEnums::VSYNC_DISABLED);
	}
}

DisplayServerEnums::VSyncMode DisplayServerPSP::window_get_vsync_mode(DisplayServerEnums::WindowID p_window) const {
	return vsync_mode;
}

void DisplayServerPSP::process_events() {
	DisplayServerHeadless::process_events();
	if (close_requested && !close_sent) {
		close_sent = true;
		if (window_event_callback.is_valid()) {
			window_event_callback.call(DisplayServerEnums::WINDOW_EVENT_CLOSE_REQUEST);
		}
	}
}

DisplayServerPSP::DisplayServerPSP(DisplayServerEnums::VSyncMode p_vsync_mode) {
	size = Size2i(WIDTH, HEIGHT);
	vsync_mode = p_vsync_mode;
}
