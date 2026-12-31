/**************************************************************************/
/*  os_psp.cpp                                                            */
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

#include "os_psp.h"

#include "audio_driver_psp.h"
#include "dir_access_psp.h"
#include "display_server_psp.h"
#include "file_access_psp.h"
#include "gu_context_psp.h"

#include "core/input/input.h"
#include "core/io/ip.h"
#include "core/io/resource_keep_alive.h"
#include "core/os/main_loop.h"
#include "main/main.h"

#include <pspctrl.h>
#include <pspiofilemgr.h>
#include <psppower.h>
#include <psprtc.h>
#include <pspthreadman.h>
#include <psputility_sysparam.h>
#include <psputils.h>
#include <pspstdio.h>
#include <pspsysmem.h>

#include <malloc.h>
#include <cstdio>
#include <cstdlib>

extern "C" void *_sbrk(ptrdiff_t p_increment);

String OS_PSP::base_path;

// Writes to the kernel's standard output (PSPLink, PPSSPP's log) and to godot_log.txt next to
// the EBOOT, the only place an error can be read on a console without a PC attached.
// Release builds only create the file for errors.
class LoggerPSP : public Logger {
	int fd = -1;
	bool failed = false;

public:
	virtual void logv(const char *p_format, va_list p_list, bool p_err) override {
		if (!should_log(p_err)) {
			return;
		}
		char stack_buffer[512];
		char *buffer = stack_buffer;
		va_list list_copy;
		va_copy(list_copy, p_list);
		int length = vsnprintf(stack_buffer, sizeof(stack_buffer), p_format, p_list);
		if (length >= (int)sizeof(stack_buffer)) {
			buffer = (char *)Memory::alloc_static(length + 1);
			vsnprintf(buffer, length + 1, p_format, list_copy);
		}
		va_end(list_copy);
		if (length > 0) {
			sceIoWrite(sceKernelStdout(), buffer, length);
#ifndef DEBUG_ENABLED
			if (p_err)
#endif
			{
				_write_file(buffer, length, p_err);
			}
		}
		if (buffer != stack_buffer) {
			Memory::free_static(buffer);
		}
	}

private:
	void _write_file(const char *p_text, int p_length, bool p_err) {
		static bool created = false;
		// A second attempt, since suspending the console closes every file.
		for (int attempt = 0; attempt < 2 && !failed; attempt++) {
			if (fd < 0) {
				const CharString path = OS_PSP::get_base_path().path_join("godot_log.txt").utf8();
				fd = sceIoOpen(path.get_data(), PSP_O_WRONLY | PSP_O_CREAT | (created ? PSP_O_APPEND : PSP_O_TRUNC), 0777);
				failed = fd < 0; // Read-only media.
				created = true;
			}
			if (fd >= 0 && sceIoWrite(fd, p_text, p_length) == p_length) {
				break;
			}
			if (fd >= 0) {
				sceIoClose(fd);
				fd = -1;
			}
		}
		if (p_err && fd >= 0) {
			// The size is only stored when the file is closed: keep errors that precede a crash.
			sceIoClose(fd);
			fd = -1;
		}
	}
};

// No networking yet: names never resolve, sockets can't be created.
class IPPSP : public IP {
	GDSOFTCLASS(IPPSP, IP);

	static IP *_create_psp() { return memnew(IPPSP); }

protected:
	virtual void _resolve_hostname(List<IPAddress> &r_addresses, const String &p_hostname, Type p_type = TYPE_ANY) const override {}

public:
	virtual void get_local_interfaces(HashMap<String, Interface_Info> *r_interfaces) const override {}
	static void make_default() { _create = _create_psp; }
};

String OS_PSP::absolute_path(const String &p_path) {
	String path = p_path;
	if (path.find_char(':') == -1) {
		path = path.begins_with("/") ? get_base_path().substr(0, get_base_path().find_char(':') + 1) + path : get_base_path().path_join(path);
	}
	if (path.contains("//") || path.contains("./") || path.ends_with(".")) {
		path = path.simplify_path();
	}
	// sceIoGetstat fails on a trailing slash, except for the root of a drive.
	if (path.ends_with("/") && !path.ends_with(":/")) {
		path = path.substr(0, path.length() - 1);
	}
	return path;
}

uint64_t OS_PSP::to_unix_time(const ScePspDateTime &p_time) {
	time_t t = 0;
	sceRtcGetTime_t(&p_time, &t);
	return t;
}

// Called when memory runs out.
static SceUID main_thread = -1;
static bool free_unused_asset() {
	GuContext *gu = GuContext::get_singleton();
	// The audio thread must not touch resources, and a half built frame may point to them.
	if (sceKernelGetThreadId() != main_thread || !gu || gu->is_in_frame()) {
		return false;
	}
	// Buffers of the GE are freed when it is done with them. Get those first.
	return gu->release_unused() || ResourceKeepAlive::evict_one();
}

void OS_PSP::initialize() {
	main_thread = sceKernelGetThreadId();
	Memory::low_memory_handler = free_unused_asset;
	FileAccess::make_default<FileAccessPSP>(FileAccess::ACCESS_RESOURCES);
	FileAccess::make_default<FileAccessPSP>(FileAccess::ACCESS_USERDATA);
	FileAccess::make_default<FileAccessPSP>(FileAccess::ACCESS_FILESYSTEM);
	DirAccess::make_default<DirAccessPSP>(DirAccess::ACCESS_RESOURCES);
	DirAccess::make_default<DirAccessPSP>(DirAccess::ACCESS_USERDATA);
	DirAccess::make_default<DirAccessPSP>(DirAccess::ACCESS_FILESYSTEM);
	IPPSP::make_default();
}

void OS_PSP::initialize_joypads() {
	sceCtrlSetSamplingCycle(0);
	sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
	Input::get_singleton()->joy_connection_changed(0, true, "PSP", "", Dictionary());
}

void OS_PSP::_poll_joypad() {
	SceCtrlData pad;
	if (sceCtrlPeekBufferPositive(&pad, 1) <= 0) {
		return;
	}

	static const struct {
		uint32_t mask;
		JoyButton button;
	} map[] = {
		{ PSP_CTRL_CROSS, JoyButton::A },
		{ PSP_CTRL_CIRCLE, JoyButton::B },
		{ PSP_CTRL_SQUARE, JoyButton::X },
		{ PSP_CTRL_TRIANGLE, JoyButton::Y },
		{ PSP_CTRL_SELECT, JoyButton::BACK },
		{ PSP_CTRL_START, JoyButton::START },
		{ PSP_CTRL_LTRIGGER, JoyButton::LEFT_SHOULDER },
		{ PSP_CTRL_RTRIGGER, JoyButton::RIGHT_SHOULDER },
		{ PSP_CTRL_UP, JoyButton::DPAD_UP },
		{ PSP_CTRL_DOWN, JoyButton::DPAD_DOWN },
		{ PSP_CTRL_LEFT, JoyButton::DPAD_LEFT },
		{ PSP_CTRL_RIGHT, JoyButton::DPAD_RIGHT },
	};

	Input *input = Input::get_singleton();
	const uint32_t changed = pad.Buttons ^ last_buttons;
	if (changed) {
		for (const auto &E : map) {
			if (changed & E.mask) {
				input->joy_button(0, E.button, pad.Buttons & E.mask);
			}
		}
		last_buttons = pad.Buttons;
	}

	const int axis[2] = { pad.Lx, pad.Ly };
	for (int i = 0; i < 2; i++) {
		if (axis[i] != last_axis[i]) {
			last_axis[i] = axis[i];
			// The nub only reaches about 90% of its range on most units.
			const float value = CLAMP((axis[i] - 128) / 115.0f, -1.0f, 1.0f);
			input->joy_axis(0, i == 0 ? JoyAxis::LEFT_X : JoyAxis::LEFT_Y, value);
		}
	}
}

void OS_PSP::delete_main_loop() {
	if (main_loop) {
		memdelete(main_loop);
	}
	main_loop = nullptr;
}

void OS_PSP::finalize() {
	delete_main_loop();
}

bool OS_PSP::_check_internal_feature_support(const String &p_feature) {
	return p_feature == "psp" || p_feature == "console";
}

void OS_PSP::run() {
	if (!main_loop) {
		return;
	}
	main_loop->initialize();
	while (true) {
		_poll_joypad();
		DisplayServer::get_singleton()->process_events();
		audio_driver->pump();
		// Keeps the idle timer from dimming the screen or suspending during play.
		scePowerTick(PSP_POWER_TICK_DISPLAY);
		if (Main::iteration()) {
			break;
		}
	}
	main_loop->finalize();
}

Error OS_PSP::get_entropy(uint8_t *r_buffer, int p_bytes) {
	// There is no user mode source of real randomness. Good enough to seed gameplay, not
	// for cryptography.
	SceKernelUtilsMt19937Context ctx;
	u64 tick = 0;
	sceRtcGetCurrentTick(&tick);
	sceKernelUtilsMt19937Init(&ctx, (u32)tick ^ (u32)(tick >> 32) ^ sceKernelGetSystemTimeLow());
	for (int i = 0; i < p_bytes; i++) {
		r_buffer[i] = sceKernelUtilsMt19937UInt(&ctx) >> 13;
	}
	return OK;
}

void OS_PSP::alert(const String &p_alert, const String &p_title) {
	print_error("alert", "", 0, p_title.utf8().get_data(), p_alert.utf8().get_data());
	DisplayServerPSP::show_message(p_alert);
}

bool OS_PSP::has_environment(const String &p_var) const {
	return getenv(p_var.utf8().get_data()) != nullptr;
}

String OS_PSP::get_environment(const String &p_var) const {
	const char *value = getenv(p_var.utf8().get_data());
	return value ? String::utf8(value) : String();
}

void OS_PSP::set_environment(const String &p_var, const String &p_value) const {
	setenv(p_var.utf8().get_data(), p_value.utf8().get_data(), 1);
}

void OS_PSP::unset_environment(const String &p_var) const {
	unsetenv(p_var.utf8().get_data());
}

String OS_PSP::get_version() const {
	const int v = sceKernelDevkitVersion();
	return vformat("%d.%d%d", (v >> 24) & 0xFF, (v >> 16) & 0xFF, (v >> 8) & 0xFF);
}

String OS_PSP::get_model_name() const {
	return "PSP";
}

String OS_PSP::get_locale() const {
	int language = PSP_SYSTEMPARAM_LANGUAGE_ENGLISH;
	sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &language);
	static const char *locales[] = { "ja", "en", "fr", "es", "de", "it", "nl", "pt", "ru", "ko", "zh_TW", "zh_CN" };
	return language >= 0 && language < 12 ? locales[language] : "en";
}

Dictionary OS_PSP::get_memory_info() const {
	// mallinfo() only knows what malloc took from the heap so far. The heap's end is found
	// by growing it as far as possible, once, and giving everything back.
	static uint32_t heap_end = 0;
	if (heap_end == 0) {
		uint32_t growth = 0;
		for (int step = 64 * 1024 * 1024; step >= 4096; step /= 2) {
			if (_sbrk(step) != (void *)-1) {
				growth += step;
			}
		}
		_sbrk(-(int)growth);
		heap_end = (uint32_t)_sbrk(0) + growth;
	}
	const struct mallinfo info = mallinfo();
	const int64_t unused = heap_end - (uint32_t)_sbrk(0);
	Dictionary dict;
	dict["physical"] = (int64_t)info.arena + unused;
	dict["free"] = (int64_t)info.fordblks + unused;
	dict["available"] = (int64_t)info.fordblks + unused;
	dict["stack"] = (int64_t)sceKernelGetThreadStackFreeSize(0);
	return dict;
}

OS::DateTime OS_PSP::get_datetime(bool p_utc) const {
	ScePspDateTime now = {};
	if (p_utc) {
		sceRtcGetCurrentClock(&now, 0);
	} else {
		sceRtcGetCurrentClockLocalTime(&now);
	}
	DateTime ret;
	ret.year = now.year;
	ret.month = (Month)now.month;
	ret.day = now.day;
	ret.weekday = (Weekday)sceRtcGetDayOfWeek(now.year, now.month, now.day);
	ret.hour = now.hour;
	ret.minute = now.minute;
	ret.second = now.second;
	int dst = 0;
	sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_DAYLIGHTSAVINGS, &dst);
	ret.dst = !p_utc && dst;
	return ret;
}

OS::TimeZoneInfo OS_PSP::get_time_zone_info() const {
	int minutes = 0;
	sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_TIMEZONE, &minutes);
	int dst = 0;
	sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_DAYLIGHTSAVINGS, &dst);
	minutes += dst ? 60 : 0;
	TimeZoneInfo ret;
	ret.bias = minutes;
	ret.name = vformat("UTC%s%02d:%02d", minutes < 0 ? "-" : "+", Math::abs(minutes) / 60, Math::abs(minutes) % 60);
	return ret;
}

double OS_PSP::get_unix_time() const {
	u64 tick = 0;
	sceRtcGetCurrentTick(&tick); // Microseconds since 0001-01-01, UTC.
	return (double)((int64_t)tick - 62135596800000000LL) / 1000000.0;
}

void OS_PSP::delay_usec(uint32_t p_usec) const {
	sceKernelDelayThread(p_usec);
}

uint64_t OS_PSP::get_ticks_usec() const {
	// 0.8 us, against 6 us for std::chrono::steady_clock.
	return sceKernelGetSystemTimeWide();
}

String OS_PSP::get_executable_path() const {
	return base_path.path_join("EBOOT.PBP");
}

String OS_PSP::get_user_data_dir(const String &p_user_dir) const {
	return base_path.path_join("userdata");
}

OS_PSP::OS_PSP() {
	audio_driver = memnew(AudioDriverPSP);
	AudioDriverManager::add_driver(audio_driver);

	Vector<Logger *> loggers;
	loggers.push_back(memnew(LoggerPSP));
	_set_logger(memnew(CompositeLogger(loggers)));

	DisplayServerPSP::register_psp_driver();
}

OS_PSP::~OS_PSP() {
	memdelete(audio_driver);
}
