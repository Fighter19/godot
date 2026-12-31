/**************************************************************************/
/*  godot_psp.cpp                                                         */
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
#include "os_psp.h"

#include "main/main.h"

#include <pspfpu.h>
#include <pspiofilemgr.h>
#include <pspkernel.h>
#include <psppower.h>

#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <cstring>

PSP_MODULE_INFO("Godot", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(PSP_MAIN_STACK_KB);
// Everything but this much goes to malloc. Thread stacks and module data come from the rest.
PSP_HEAP_THRESHOLD_SIZE_KB(PSP_KERNEL_RESERVE_KB); // A negative PSP_HEAP_SIZE_KB is ignored.

static int exit_callback(int, int, void *) {
	DisplayServerPSP::request_close();
	return 0;
}

static int callback_thread(SceSize, void *) {
	const int id = sceKernelCreateCallback("exit", exit_callback, nullptr);
	sceKernelRegisterExitCallback(id);
	sceKernelSleepThreadCB();
	return 0;
}

static constexpr int MAX_ARGS = 32;
static char *args[MAX_ARGS];
static int arg_count = 0;

static void add_arg(const char *p_arg) {
	if (arg_count < MAX_ARGS) {
		args[arg_count++] = strdup(p_arg);
	}
}

// Command line for a system that has none: one argument per line.
static void read_args_file(const char *p_base) {
	char path[280];
	snprintf(path, sizeof(path), "%s/godot_args.txt", p_base);
	const int fd = sceIoOpen(path, PSP_O_RDONLY, 0);
	if (fd < 0) {
		return;
	}
	static char buffer[2048];
	const int size = sceIoRead(fd, buffer, sizeof(buffer) - 1);
	sceIoClose(fd);
	if (size <= 0) {
		return;
	}
	buffer[size] = 0;
	for (char *line = strtok(buffer, "\r\n"); line; line = strtok(nullptr, "\r\n")) {
		if (*line && *line != '#') {
			add_arg(line);
		}
	}
}

int main(int argc, char *argv[]) {
	const int thread = sceKernelCreateThread("callbacks", callback_thread, 0x11, 0x1000, PSP_THREAD_ATTR_USER, nullptr);
	if (thread >= 0) {
		sceKernelStartThread(thread, 0, nullptr);
	}
	scePowerSetClockFrequency(333, 333, 166);

	// The PSP starts threads with floating point exceptions enabled: a division by zero or
	// an operation on NaN would end the game on hardware (PPSSPP does not show this).
	pspFpuSetEnable(0);
	pspFpuSetFS(1); // Flush denormals, these trap as well.

	char base[256] = "ms0:/PSP/GAME/godot";
	if (argc > 0 && argv[0] && strchr(argv[0], '/')) {
		strncpy(base, argv[0], sizeof(base) - 1);
		*strrchr(base, '/') = 0;
	}
	OS_PSP::set_base_path(base);

	for (int i = 1; i < argc; i++) {
		add_arg(argv[i]);
	}
	read_args_file(base);

	char executable[280];
	snprintf(executable, sizeof(executable), "%s/EBOOT.PBP", base);

	{
		OS_PSP os;
		Error err = Main::setup(executable, arg_count, args);
		if (err == OK) {
			if (Main::start() == EXIT_SUCCESS) {
				os.run();
			} else {
				os.alert("Godot could not start the project. Details are in godot_log.txt.");
			}
			Main::cleanup();
		} else if (err != ERR_HELP) {
			os.alert("Godot could not load a project.\n\nPlace the game's EBOOT.pck next to EBOOT.PBP.\nDetails are in godot_log.txt.");
		}
	}

	sceKernelExitGame();
	return 0;
}
