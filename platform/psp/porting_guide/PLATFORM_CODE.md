# Platform code

The parts of `platform/psp` that are hard to get right, copied from the sources. Files marked as complete can be used as they are. What is not here is plain: getters and setters, storage for handles, and small overrides of Godot's virtual functions. The [guide](README.md) explains the reasons.

1. [Build configuration: detect.py](#1-build-configuration-detectpy)
2. [From ELF to EBOOT: SCsub, platform_psp_builders.py](#2-from-elf-to-eboot-scsub-platform_psp_builderspy)
3. [Entry point: godot_psp.cpp](#3-entry-point-godot_pspcpp)
4. [C library: libc_psp.cpp](#4-c-library-libc_pspcpp)
5. [Double precision arithmetic: softfp_psp.cpp](#5-double-precision-arithmetic-softfp_pspcpp)
6. [Main loop, memory, buttons: os_psp.cpp](#6-main-loop-memory-buttons-os_pspcpp)
7. [Files: file_access_psp.cpp](#7-files-file_access_pspcpp)
8. [Sound: audio_driver_psp.cpp](#8-sound-audio_driver_pspcpp)
9. [The GE: gu_context_psp.cpp](#9-the-ge-gu_context_pspcpp)
10. [Textures: texture_storage_psp.cpp](#10-textures-texture_storage_pspcpp)
11. [2D drawing: rasterizer_canvas_psp.cpp](#11-2d-drawing-rasterizer_canvas_pspcpp)
12. [Putting it on the screen: rasterizer_psp.cpp](#12-putting-it-on-the-screen-rasterizer_pspcpp)
13. [3D: scene_renderer_psp.cpp](#13-3d-scene_renderer_pspcpp)
14. [Reflections: scene_reflections_psp.cpp](#14-reflections-scene_reflections_pspcpp)
15. [Packaging: package.py](#15-packaging-packagepy)
16. [Headers](#16-headers)
17. [Build profiles: *.gdbuild](#17-build-profiles-gdbuild)
18. [Loading one file per frame: loader.gd](#18-loading-one-file-per-frame-loadergd)
19. [Test of the double precision arithmetic: tests/softfp_test.cpp](#19-test-of-the-double-precision-arithmetic-testssoftfp_testcpp)

## 1. Build configuration: `detect.py`

Complete. The defines and flags here are the first thing to get right.

```python
import os
import sys
from typing import TYPE_CHECKING

from methods import print_error
from platform_methods import validate_arch

if TYPE_CHECKING:
    from SCons.Script.SConscript import SConsEnvironment

def get_name():
    return "PSP"

def get_pspdev():
    return os.environ.get("PSPDEV", "")

def can_build():
    pspdev = get_pspdev()
    return bool(pspdev) and os.path.exists(os.path.join(pspdev, "bin", "psp-g++"))

def get_tools(env: "SConsEnvironment"):
    return ["cc", "c++", "ar", "link", "textfile", "zip"]

def get_opts():
    from SCons.Variables import BoolVariable

    return [
        ("psp_title", "Default title shown in the XMB (PARAM.SFO)", "Godot Engine"),
        ("psp_stack_size", "Main thread stack size (in KiB)", "256"),
        ("psp_kernel_reserve", "Memory left outside the heap for thread stacks and kernel objects (in KiB)", "128"),
        BoolVariable("psp_map", "Write a linker map next to the binary (for size analysis)", False),
    ]

def get_doc_classes():
    return []

def get_doc_path():
    return "doc_classes"

def get_flags():
    # Every default here is a memory or CPU decision, see platform/psp/README.md.
    return {
        "arch": "mips32",
        "build_profile": "platform/psp/psp.gdbuild",
        "target": "template_release",
        "lto": "auto",
        "supported": [],
        "optimize": "size_extra",
        "threads": False,
        "deprecated": False,
        "rendering_device": False,
        "vulkan": False,
        "opengl3": False,
        "accesskit": False,
        "sdl": False,
        "minizip": False,
        "builtin_pcre2_with_jit": False,
        "disable_3d": True,
        "disable_physics_3d": True,
        "disable_navigation_2d": True,
        "disable_navigation_3d": True,
        "disable_xr": True,
        "disable_advanced_gui": True,
        "brotli": False,
        "modules_enabled_by_default": False,
        "module_freetype_enabled": True,
        "module_gdscript_enabled": True,
        "module_godot_physics_2d_enabled": True,
        "module_ogg_enabled": True,
        "module_text_server_fb_enabled": True,
        "module_vorbis_enabled": True,
        "module_webp_enabled": True,
    }

def configure(env: "SConsEnvironment"):
    validate_arch(env["arch"], get_name(), ["mips32"])

    if env["target"] == "editor":
        print_error("The PSP platform only builds export templates (target=template_release or template_debug).")
        sys.exit(255)
    if env["threads"]:
        # `thread_local` is defined away and 64-bit atomics are plain operations below.
        print_error("The PSP platform only supports single-threaded builds (threads=no).")
        sys.exit(255)
    if not env["disable_exceptions"]:
        print_error("The PSP platform must be built with disable_exceptions=yes.")
        sys.exit(255)

    pspdev = get_pspdev()
    bin_path = os.path.join(pspdev, "bin")
    env["PSPDEV"] = pspdev
    env["ENV"]["PSPDEV"] = pspdev
    env.PrependENVPath("PATH", bin_path)

    env["CC"] = os.path.join(bin_path, "psp-gcc")
    env["CXX"] = os.path.join(bin_path, "psp-g++")
    env["LINK"] = env["CXX"]
    # The gcc- wrappers load the LTO plugin.
    env["AR"] = os.path.join(bin_path, "psp-gcc-ar")
    env["RANLIB"] = os.path.join(bin_path, "psp-gcc-ranlib")
    env["OBJCOPY"] = os.path.join(bin_path, "psp-objcopy")
    env["STRIP"] = os.path.join(bin_path, "psp-strip")

    env["PROGSUFFIX"] = ".elf"
    if not env["disable_3d"] and not env.extra_suffix:
        env.extra_suffix = ".3d"  # Lives next to the smaller template for 2D games.

    if env["lto"] == "auto":
        # Saves 0.8 MiB of memory, but every build links for more than a minute.
        env["lto"] = "full" if env["target"] == "template_release" else "none"
    if env["lto"] != "none":
        env.Append(CCFLAGS=["-flto"])
        env.Append(LINKFLAGS=["-flto=auto"])

    env.Prepend(
        CPPPATH=[
            "#platform/psp",
            os.path.join(pspdev, "psp", "sdk", "include"),
        ]
    )

    env.Append(
        CPPDEFINES=[
            "PSP_ENABLED",
            "__PSP__",
            ("_PSP_FW_VERSION", 600),
            "_GNU_SOURCE",
            # libgcc emulates TLS with pthread keys, 10-23 us per access on the PSP.
            # Only one thread ever runs Godot code, so plain globals are correct.
        ]
    )
    env.Append(CXXFLAGS=["-Dthread_local="])
    env.Append(
        CPPDEFINES=[
            "LAZY_CLASS_BINDING",  # Register the members of a class when they are used.
            "COMPACT_BINDINGS",  # No call paths for GDExtension and C#.
            ("RID_ALLOC_MAX_CHUNK_BYTE_SIZE", 1024),  # Instead of 64 KiB for each type.
            ("PAGED_ALLOCATOR_DEFAULT_PAGE_SIZE", 128),  # Instead of 4096 elements.
        ]
    )
    if env["target"] == "template_release":
        env.Append(CPPDEFINES=["SILENT_ERROR_MACROS"])

    # newlib makes int32_t a `long` here, while Godot (Variant, PtrToArg, GDVIRTUAL...) assumes
    # that it is an `int` and that `long` is another type. Both are 32 bits wide, so no
    # library function changes its calling convention.
    env.Append(CCFLAGS=["-U__INT32_TYPE__", "-D__INT32_TYPE__=int"])
    env.Append(CCFLAGS=["-U__UINT32_TYPE__", "-D__UINT32_TYPE__=unsigned int"])

    # -G0: no gp-relative small data, required for objects that end up in a PRX with
    # more than 64 KiB of small data (and what the PSPSDK itself is built with).
    env.Append(CCFLAGS=["-G0", "-ffunction-sections", "-fdata-sections", "-fno-ident"])
    env.Append(CCFLAGS=["-mno-check-zero-division"])
    env.Append(CXXFLAGS=["-fno-use-cxa-atexit", "-fno-threadsafe-statics"])
    # The GNU dialects predefine `mips` as 1, which is a variable name in the engine.
    env.Append(CCFLAGS=["-Umips"])

    sdk_lib = os.path.join(pspdev, "psp", "sdk", "lib")
    env.Append(
        LINKFLAGS=[
            "-G0",
            f"-specs={sdk_lib}/prxspecs",
            "-Wl,-q",
            f"-Wl,-T{sdk_lib}/linkfile.prx",
            f"{sdk_lib}/prxexports.o",
            "-Wl,-zmax-page-size=128",
            "-Wl,--gc-sections",
            "-Wl,--wrap=malloc,--wrap=calloc",
            f"-L{sdk_lib}",
        ]
    )
    if env["psp_map"]:
        env.Append(LINKFLAGS=["-Wl,-Map=bin/godot.psp.map"])

    env.Append(
        LIBS=[
            "pspdebug",
            "pspgu",
            "pspge",
            "pspvramalloc",
            "pspvram",
            "pspdisplay",
            "pspctrl",
            "pspaudio",
            "psppower",
            "psputility",
            "psprtc",
            "pspfpu",
            "pspvfpu",
        ]
    )
```

## 2. From ELF to EBOOT: `SCsub`, `platform_psp_builders.py`

Complete.

`SCsub`:

```python
#!/usr/bin/env python
from misc.utility.scons_hints import *

import platform_psp_builders

Import("env")

psp_files = [
    "audio_driver_psp.cpp",
    "dir_access_psp.cpp",
    "display_server_psp.cpp",
    "file_access_psp.cpp",
    "godot_psp.cpp",
    "os_psp.cpp",
    "system_psp.cpp",
    "rasterizer_psp.cpp",
    "rasterizer_canvas_psp.cpp",
    "texture_storage_psp.cpp",
    "gu_context_psp.cpp",
]

if not env["disable_3d"]:
    psp_files += ["light_storage_psp.cpp", "scene_renderer_psp.cpp", "scene_reflections_psp.cpp"]

env_psp = env.Clone()
env_psp.Append(
    CPPDEFINES=[
        ("PSP_MAIN_STACK_KB", env["psp_stack_size"]),
        ("PSP_KERNEL_RESERVE_KB", env["psp_kernel_reserve"]),
    ]
)

# These replace functions of the compiler's runtime. Link time optimization adds calls to them
# when it is too late to bring their code back, so they are always compiled to machine code.
env_runtime = env_psp.Clone()
env_runtime.Append(CCFLAGS=["-fno-lto"])
psp_files += [env_runtime.Object(f) for f in ["libc_psp.cpp", "softfp_psp.cpp"]]

# -s would drop the relocations a PRX needs; psp-prxgen leaves debug info out by itself.
env_psp["LINKFLAGS"] = [f for f in env_psp["LINKFLAGS"] if f != "-s"]

base = "#bin/godot" + env_psp["PROGSUFFIX"].removesuffix(".elf")
prog = env_psp.add_program("#bin/godot", psp_files)

# ELF -> relocatable PRX -> EBOOT.PBP
prx = env_psp.CommandNoCache(
    base + ".prx", prog, env_psp.Run(platform_psp_builders.make_prx)
)
eboot = env_psp.CommandNoCache(
    base + ".EBOOT.PBP", prx, env_psp.Run(platform_psp_builders.make_eboot)
)
```

`platform_psp_builders.py`:

```python
"""Functions used to turn the linked ELF into a PRX and an EBOOT.PBP."""

import os
import shutil
import subprocess

def _tool(env, name):
    return os.path.join(env["PSPDEV"], "bin", name)

def make_prx(target, source, env):
    dst = str(target[0])
    # psp-fixup-imports edits in place: work on a copy so that SCons' target stays intact.
    fixed = dst + ".fixed.elf"
    shutil.copyfile(str(source[0]), fixed)
    try:
        subprocess.check_call([_tool(env, "psp-fixup-imports"), fixed])
        subprocess.check_call([_tool(env, "psp-prxgen"), fixed, dst])
    finally:
        os.remove(fixed)

def make_eboot(target, source, env):
    dst = str(target[0])
    sfo = dst + ".sfo"
    # MEMSIZE=1 gives the program the whole user partition of a PSP-2000 or later. A PSP-1000 ignores it.
    subprocess.check_call([_tool(env, "mksfoex"), "-d", "MEMSIZE=1", env["psp_title"], sfo])
    try:
        subprocess.check_call(
            [_tool(env, "pack-pbp"), dst, sfo, "NULL", "NULL", "NULL", "NULL", "NULL", str(source[0]), "NULL"],
            stdout=subprocess.DEVNULL,
        )
    finally:
        os.remove(sfo)
```

## 3. Entry point: `godot_psp.cpp`

Complete.

```cpp
#include "display_server_psp.h"
#include "file_access_psp.h"
#include "os_psp.h"
#include "system_psp.h"

#include "main/main.h"

#include <pspdisplay.h>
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

// Games get this much at least, the data of larger ones is read when it is needed.
static constexpr uint32_t PREFETCH_MIN_FREE = 24 * 1024 * 1024;

// Starting takes seconds of work for the CPU, mostly compiling scripts, without a frame being drawn.
// This draws a turning circle of dots over whatever is shown, so that nobody thinks it hangs.
static volatile bool starting = true;
static int indicator_thread(SceSize, void *) {
	static const int8_t dots[8][2] = { { 0, -11 }, { 8, -8 }, { 11, 0 }, { 8, 8 }, { 0, 11 }, { -8, 8 }, { -11, 0 }, { -8, -8 } };
	for (int step = 0; starting; step++) {
		void *frame = nullptr;
		int stride = 0;
		int format = 0;
		sceDisplayGetFrameBuf(&frame, &stride, &format, PSP_DISPLAY_SETBUF_IMMEDIATE);
		if (frame && stride) {
			for (int i = 0; i < 8; i++) {
				const int level = 240 - ((step - i) & 7) * 20;
				for (int y = -2; y < 2; y++) {
					for (int x = -2; x < 2; x++) {
						if ((x == -2 || x == 1) && (y == -2 || y == 1)) {
							continue;
						}
						const int at = (242 + dots[i][1] + y) * stride + 450 + dots[i][0] + x;
						uint8_t *memory = (uint8_t *)((uint32_t)frame | 0x40000000);
						if (format == PSP_DISPLAY_PIXEL_FORMAT_8888) {
							((uint32_t *)memory)[at] = 0xFF000000 | level << 16 | level << 8 | level;
						} else {
							((uint16_t *)memory)[at] = (level >> 3) << 11 | (level >> 2) << 5 | level >> 3;
						}
					}
				}
			}
		}
		sceKernelDelayThread(100000);
	}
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

	const int indicator = sceKernelCreateThread("indicator", indicator_thread, 0x17, 0x1000, PSP_THREAD_ATTR_USER, nullptr);
	if (indicator >= 0) {
		sceKernelStartThread(indicator, 0, nullptr);
	}

	// The engine needs a while to start. Meanwhile, the game's data can be read.
	char pack[280];
	snprintf(pack, sizeof(pack), "%s/EBOOT.pck", base);
	FileAccessPSP::start_prefetch(pack, PREFETCH_MIN_FREE);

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
			SystemPSP::create();
			if (Main::start() == EXIT_SUCCESS) {
				starting = false;
				os.run();
			} else {
				starting = false;
				os.alert("Godot could not start the project. Details are in godot_log.txt.");
			}
			Main::cleanup();
		} else if (err != ERR_HELP) {
			starting = false;
			os.alert("Godot could not load a project.\n\nPlace the game's EBOOT.pck next to EBOOT.PBP.\nDetails are in godot_log.txt.");
		}
	}

	sceKernelExitGame();
	return 0;
}
```

## 4. C library: `libc_psp.cpp`

Complete. Compile it with `-fno-lto`.

```cpp
// Pieces the toolchain's C and C++ libraries lack or do too slowly on the PSP.

#include <pspthreadman.h>
#include <psputils.h>

#include <cstddef>
#include <cstdint>

// malloc() and calloc() of all code outside of core/os/memory.cpp, by the linker's --wrap. Large
// buffers of decoders often fail although enough memory is free, but in pieces.
namespace Memory {
extern bool (*low_memory_handler)();
}
extern "C" {
void *__real_malloc(size_t p_bytes);
void *__real_calloc(size_t p_count, size_t p_bytes);

void *__wrap_malloc(size_t p_bytes) {
	void *memory = __real_malloc(p_bytes);
	while (!memory && p_bytes >= 1024 && Memory::low_memory_handler && Memory::low_memory_handler()) {
		memory = __real_malloc(p_bytes);
	}
	return memory;
}

void *__wrap_calloc(size_t p_count, size_t p_bytes) {
	void *memory = __real_calloc(p_count, p_bytes);
	while (!memory && p_count * p_bytes >= 1024 && Memory::low_memory_handler && Memory::low_memory_handler()) {
		memory = __real_calloc(p_count, p_bytes);
	}
	return memory;
}
}

// 64-bit atomics. The CPU has none, and libatomic would lock a mutex. Only the main thread
// runs engine code (threads=no), and the audio thread uses no 64-bit atomics, so these are
// plain operations.
extern "C" {
uint64_t __atomic_load_8(const volatile void *p_ptr, int) {
	return *(const volatile uint64_t *)p_ptr;
}

void __atomic_store_8(volatile void *p_ptr, uint64_t p_value, int) {
	*(volatile uint64_t *)p_ptr = p_value;
}

uint64_t __atomic_exchange_8(volatile void *p_ptr, uint64_t p_value, int) {
	volatile uint64_t *ptr = (volatile uint64_t *)p_ptr;
	const uint64_t old = *ptr;
	*ptr = p_value;
	return old;
}

bool __atomic_compare_exchange_8(volatile void *p_ptr, void *p_expected, uint64_t p_desired, bool, int, int) {
	volatile uint64_t *ptr = (volatile uint64_t *)p_ptr;
	uint64_t *expected = (uint64_t *)p_expected;
	if (*ptr == *expected) {
		*ptr = p_desired;
		return true;
	}
	*expected = *ptr;
	return false;
}

#define ATOMIC_OP(m_name, m_op)                                                            \
	uint64_t __atomic_fetch_##m_name##_8(volatile void *p_ptr, uint64_t p_value, int) {    \
		volatile uint64_t *ptr = (volatile uint64_t *)p_ptr;                               \
		const uint64_t old = *ptr;                                                         \
		*ptr = old m_op p_value;                                                           \
		return old;                                                                        \
	}                                                                                      \
	uint64_t __atomic_##m_name##_fetch_8(volatile void *p_ptr, uint64_t p_value, int) {    \
		volatile uint64_t *ptr = (volatile uint64_t *)p_ptr;                               \
		const uint64_t value = *ptr m_op p_value;                                          \
		*ptr = value;                                                                      \
		return value;                                                                      \
	}

ATOMIC_OP(add, +)
ATOMIC_OP(sub, -)
ATOMIC_OP(and, &)
ATOMIC_OP(or, |)
ATOMIC_OP(xor, ^)
}

// Only the default terminate handler uses the real one, which takes up 50 KiB.
extern "C" char *__cxa_demangle(const char *, char *, size_t *, int *r_status) {
	if (r_status) {
		*r_status = -2;
	}
	return nullptr;
}
```

## 5. Double precision arithmetic: `softfp_psp.cpp`

Complete. Compile it with `-fno-lto`. `porting_guide/tests/run_tests.py softfp` compares it with the FPU of a PC.

```cpp
// Double precision arithmetic in integer code, in place of libgcc's.
//
// The FPU only has single precision, so each operation on a double, which is what GDScript's
// float is, becomes a call to one of these functions. libgcc's version for this CPU unpacks
// numbers to structures and divides bit by bit. These give the same results (IEEE 754, round
// to nearest even, subnormals included) in a fraction of the time: the linker finds them
// before it looks into libgcc.
//
// They can be tested against a PC's FPU: see tests/softfp_test.cpp.

#include <cstdint>
#include <cstring>

#ifdef SOFTFP_TEST
#define SOFTFP(m_name) test_##m_name
#else
#define SOFTFP(m_name) m_name
#endif

#define LIKELY(m_x) __builtin_expect(!!(m_x), 1)
#define UNLIKELY(m_x) __builtin_expect(!!(m_x), 0)
#define INLINE static inline __attribute__((always_inline))

static constexpr uint64_t SIGN = 0x8000000000000000ull;
static constexpr uint64_t ABS = 0x7FFFFFFFFFFFFFFFull;
static constexpr uint64_t INF = 0x7FF0000000000000ull;
static constexpr uint64_t IMPLICIT = 0x0010000000000000ull;
static constexpr uint64_t FRACTION = 0x000FFFFFFFFFFFFFull;
static constexpr uint64_t QNAN = 0x7FF7FFFFFFFFFFFFull; // This CPU's quiet bit is inverted.

INLINE uint64_t bits(double p_value) {
	uint64_t u;
	memcpy(&u, &p_value, 8);
	return u;
}

INLINE double value(uint64_t p_bits) {
	double d;
	memcpy(&d, &p_bits, 8);
	return d;
}

INLINE uint32_t bits32(float p_value) {
	uint32_t u;
	memcpy(&u, &p_value, 4);
	return u;
}

INLINE float value32(uint32_t p_bits) {
	float f;
	memcpy(&f, &p_bits, 4);
	return f;
}

INLINE uint32_t high(uint64_t p_value) {
	return (uint32_t)(p_value >> 32);
}

INLINE int clz64(uint64_t p_value) { // Not for 0.
	const uint32_t h = high(p_value);
	return h ? __builtin_clz(h) : 32 + __builtin_clz((uint32_t)p_value);
}

// Zero, infinity or NaN.
INLINE bool is_special(uint64_t p_bits) {
	return (p_bits << 1) == 0 || (high(p_bits) & 0x7FF00000) == 0x7FF00000;
}

INLINE bool is_nan(uint64_t p_bits) {
	return (p_bits & ABS) > INF;
}

// Splits a finite number that is not 0. The exponent of subnormals goes below 1.
INLINE uint64_t unpack(uint64_t p_bits, int &r_exponent) {
	r_exponent = (high(p_bits) >> 20) & 0x7FF;
	uint64_t fraction = p_bits & FRACTION;
	if (LIKELY(r_exponent)) {
		return fraction | IMPLICIT;
	}
	const int shift = clz64(fraction) - 11;
	r_exponent = 1 - shift;
	return fraction << shift;
}

INLINE uint64_t shift_right_sticky(uint64_t p_value, int p_shift) {
	if (p_shift == 0) {
		return p_value;
	}
	if (p_shift > 63) {
		return p_value != 0;
	}
	return (p_value >> p_shift) | ((p_value << (64 - p_shift)) != 0);
}

// p_fraction has the implicit bit at 55 and three bits to round with, the last one sticky.
INLINE uint64_t round_pack(uint64_t p_sign, int p_exponent, uint64_t p_fraction) {
	if (UNLIKELY(p_exponent >= 0x7FF)) {
		return p_sign | INF;
	}
	if (UNLIKELY(p_exponent <= 0)) {
		p_fraction = shift_right_sticky(p_fraction, 1 - p_exponent);
		p_exponent = 0;
	} else {
		p_exponent--; // The implicit bit adds one.
	}
	const uint32_t round = (uint32_t)p_fraction & 7;
	uint64_t result = (p_fraction >> 3) + ((uint64_t)((uint32_t)p_exponent << 20) << 32);
	result += (round > 4) || (round == 4 && (result & 1));
	return p_sign | result;
}

static __attribute__((noinline)) uint64_t add_special(uint64_t p_a, uint64_t p_b) {
	if (is_nan(p_a)) {
		return p_a;
	}
	if (is_nan(p_b)) {
		return p_b;
	}
	if ((p_a & ABS) == INF) {
		return (p_b & ABS) == INF && p_a != p_b ? QNAN : p_a;
	}
	if ((p_b & ABS) == INF) {
		return p_b;
	}
	if ((p_a & ABS) == 0) {
		return (p_b & ABS) == 0 ? (p_a & p_b) : p_b; // -0 only from two negative zeros.
	}
	return p_a;
}

INLINE uint64_t add(uint64_t p_a, uint64_t p_b) {
	if (UNLIKELY(is_special(p_a) || is_special(p_b))) {
		return add_special(p_a, p_b);
	}
	if ((p_b & ABS) > (p_a & ABS)) {
		const uint64_t t = p_a;
		p_a = p_b;
		p_b = t;
	}
	int exponent, exponent_b;
	uint64_t a = unpack(p_a, exponent) << 3;
	uint64_t b = shift_right_sticky(unpack(p_b, exponent_b) << 3, 0);
	b = shift_right_sticky(b, exponent - exponent_b);
	const uint64_t sign = p_a & SIGN;
	if ((high(p_a) ^ high(p_b)) >> 31) {
		a -= b;
		if (a == 0) {
			return 0;
		}
		const int shift = clz64(a) - 8;
		a <<= shift;
		exponent -= shift;
	} else {
		a += b;
		if (a >> 56) {
			a = (a >> 1) | (a & 1);
			exponent++;
		}
	}
	return round_pack(sign, exponent, a);
}

static __attribute__((noinline)) uint64_t mul_special(uint64_t p_a, uint64_t p_b, uint64_t p_sign) {
	if (is_nan(p_a)) {
		return p_a;
	}
	if (is_nan(p_b)) {
		return p_b;
	}
	const bool has_inf = (p_a & ABS) == INF || (p_b & ABS) == INF;
	const bool has_zero = (p_a & ABS) == 0 || (p_b & ABS) == 0;
	return has_inf ? (has_zero ? QNAN : (p_sign | INF)) : p_sign;
}

static __attribute__((noinline)) uint64_t div_special(uint64_t p_a, uint64_t p_b, uint64_t p_sign) {
	if (is_nan(p_a)) {
		return p_a;
	}
	if (is_nan(p_b)) {
		return p_b;
	}
	const bool inf_a = (p_a & ABS) == INF;
	const bool inf_b = (p_b & ABS) == INF;
	const bool zero_a = (p_a & ABS) == 0;
	const bool zero_b = (p_b & ABS) == 0;
	if ((inf_a && inf_b) || (zero_a && zero_b)) {
		return QNAN;
	}
	return p_sign | (inf_a || zero_b ? INF : 0);
}

extern "C" {

double SOFTFP(__adddf3)(double p_a, double p_b) {
	return value(add(bits(p_a), bits(p_b)));
}

double SOFTFP(__subdf3)(double p_a, double p_b) {
	const uint64_t b = bits(p_b);
	return value(add(bits(p_a), is_nan(b) ? b : b ^ SIGN));
}

double SOFTFP(__muldf3)(double p_a, double p_b) {
	const uint64_t ua = bits(p_a);
	const uint64_t ub = bits(p_b);
	const uint64_t sign = (ua ^ ub) & SIGN;
	if (UNLIKELY(is_special(ua) || is_special(ub))) {
		return value(mul_special(ua, ub, sign));
	}
	int exponent_a, exponent_b;
	// 53 + 61 bits: the upper word of the product holds 49 or 50 bits... moved so that it
	// ends with the implicit bit at 55, or one below.
	const uint64_t a = unpack(ua, exponent_a) << 3;
	const uint64_t b = unpack(ub, exponent_b) << 11;
	int exponent = exponent_a + exponent_b - 1022;

	const uint32_t a0 = (uint32_t)a, a1 = high(a);
	const uint32_t b0 = (uint32_t)b, b1 = high(b);
	const uint64_t p00 = (uint64_t)a0 * b0;
	const uint64_t p01 = (uint64_t)a0 * b1;
	const uint64_t p10 = (uint64_t)a1 * b0;
	const uint64_t p11 = (uint64_t)a1 * b1;
	const uint64_t middle = (uint64_t)high(p00) + (uint32_t)p01 + (uint32_t)p10;
	uint64_t product = p11 + high(p01) + high(p10) + high(middle);
	const uint32_t rest = (uint32_t)middle | (uint32_t)p00;
	if (!(product >> 55)) {
		product = (product << 1) | ((uint32_t)middle >> 31);
		product |= (((uint32_t)middle << 1) | (uint32_t)p00) != 0;
		exponent--;
	} else {
		product |= rest != 0;
	}
	return value(round_pack(sign, exponent, product));
}

double SOFTFP(__divdf3)(double p_a, double p_b) {
	const uint64_t ua = bits(p_a);
	const uint64_t ub = bits(p_b);
	const uint64_t sign = (ua ^ ub) & SIGN;
	if (UNLIKELY(is_special(ua) || is_special(ub))) {
		return value(div_special(ua, ub, sign));
	}
	int exponent_a, exponent_b;
	uint64_t r = unpack(ua, exponent_a);
	const uint64_t b = unpack(ub, exponent_b);
	int exponent = exponent_a - exponent_b + 1023;
	if (r < b) {
		r <<= 1;
		exponent--;
	}
	r -= b; // The first bit of the quotient, which is in [1, 2).

	// x = 2^63 / d, never too large. The FPU delivers the first 20 bits, and a Newton step in
	// integers the other ones.
	const uint32_t d = (uint32_t)(b >> 21); // 32 bits, the highest one set.
	const float estimate = (9223372036854775808.0f / 2.0f * (1.0f - 1.0f / 1048576.0f)) / (float)(int32_t)(d >> 1);
	uint32_t x = (uint32_t)(int32_t)(estimate * 0.5f) << 1;
	const uint64_t error = 0x8000000000000000ull - (uint64_t)x * d - x;
	x += (uint32_t)(((uint64_t)x * (uint32_t)(error >> 20)) >> 43);

	// Two digits of 27 bits. The remainder is exact: whatever overflows cancels out.
	uint32_t digits[2];
	for (uint32_t &digit : digits) {
		digit = (uint32_t)(((uint64_t)(uint32_t)(r >> 21) * x) >> 36);
		const uint64_t product = (uint64_t)digit * (uint32_t)b + ((uint64_t)(digit * high(b)) << 32);
		r = (r << 27) - product;
		while (r >= b) {
			r -= b;
			digit++;
		}
	}
	const uint64_t quotient = (1ull << 54) + ((uint64_t)digits[0] << 27) + digits[1];
	return value(round_pack(sign, exponent, (quotient << 1) | (r != 0)));
}

/* Comparisons */

// Less than 0, 0, or more than 0. p_unordered is the result if one is NaN.
INLINE int compare(uint64_t p_a, uint64_t p_b, int p_unordered) {
	if (UNLIKELY(is_nan(p_a) || is_nan(p_b))) {
		return p_unordered;
	}
	if (p_a == p_b) {
		return 0;
	}
	if (((p_a | p_b) & ABS) == 0) {
		return 0;
	}
	if ((int64_t)(p_a & p_b) >= 0) { // At least one is positive.
		return (int64_t)p_a < (int64_t)p_b ? -1 : 1;
	}
	return (int64_t)p_a > (int64_t)p_b ? -1 : 1;
}

int SOFTFP(__eqdf2)(double p_a, double p_b) {
	return compare(bits(p_a), bits(p_b), 1);
}
int SOFTFP(__nedf2)(double p_a, double p_b) {
	return compare(bits(p_a), bits(p_b), 1);
}
int SOFTFP(__ltdf2)(double p_a, double p_b) {
	return compare(bits(p_a), bits(p_b), 1);
}
int SOFTFP(__ledf2)(double p_a, double p_b) {
	return compare(bits(p_a), bits(p_b), 1);
}
int SOFTFP(__gtdf2)(double p_a, double p_b) {
	return compare(bits(p_a), bits(p_b), -1);
}
int SOFTFP(__gedf2)(double p_a, double p_b) {
	return compare(bits(p_a), bits(p_b), -1);
}
int SOFTFP(__unorddf2)(double p_a, double p_b) {
	return is_nan(bits(p_a)) || is_nan(bits(p_b));
}

/* Conversions */

double SOFTFP(__extendsfdf2)(float p_value) {
	const uint32_t u = bits32(p_value);
	const uint64_t sign = (uint64_t)(u & 0x80000000) << 32;
	const uint32_t a = u & 0x7FFFFFFF;
	if (LIKELY(a - 0x00800000 < 0x7F000000)) {
		return value(sign | (((uint64_t)a << 29) + (896ull << 52)));
	}
	if (a >= 0x7F800000) {
		return value(sign | INF | ((uint64_t)(a & 0x007FFFFF) << 29) | (a & 0x007FFFFF ? 0x1FFFFFFF : 0));
	}
	if (a == 0) {
		return value(sign);
	}
	const int shift = __builtin_clz(a) - 8;
	return value(sign | (((uint64_t)(a << shift) << 29) + ((uint64_t)(896 - shift) << 52)));
}

float SOFTFP(__truncdfsf2)(double p_value) {
	const uint64_t u = bits(p_value);
	const uint32_t sign = high(u) & 0x80000000;
	const uint64_t a = u & ABS;
	int exponent = (int)(high(a) >> 20) - 896;
	if (UNLIKELY(exponent >= 255)) {
		if (a > INF) {
			return value32(sign | 0x7FBFFFFF);
		}
		return value32(sign | 0x7F800000);
	}
	// 24 bits, three more to round with, the last one sticky.
	uint32_t fraction = (uint32_t)(a >> 26) & 0x03FFFFFF;
	fraction |= ((uint32_t)a & 0x03FFFFFF) != 0;
	if (LIKELY(exponent > 0)) {
		exponent--;
		fraction |= 0x04000000;
	} else {
		if (exponent < -25) {
			return value32(sign);
		}
		fraction |= 0x04000000;
		const int shift = 1 - exponent;
		fraction = (fraction >> shift) | ((fraction << (32 - shift)) != 0);
		exponent = 0;
	}
	const uint32_t round = fraction & 7;
	uint32_t result = (fraction >> 3) + ((uint32_t)exponent << 23);
	result += (round > 4) || (round == 4 && (result & 1));
	return value32(sign | result);
}

double SOFTFP(__floatunsidf)(unsigned int p_value) {
	if (p_value == 0) {
		return value(0);
	}
	const int shift = __builtin_clz(p_value);
	return value(((uint64_t)(p_value << shift) << 21) + ((uint64_t)(1023 + 30 - shift) << 52));
}

double SOFTFP(__floatsidf)(int p_value) {
	const uint32_t a = p_value < 0 ? 0u - (uint32_t)p_value : (uint32_t)p_value;
	const uint64_t result = bits(SOFTFP(__floatunsidf)(a));
	return value(p_value < 0 ? result | SIGN : result);
}

double SOFTFP(__floatundidf)(unsigned long long p_value) {
	if (LIKELY(high(p_value) == 0)) {
		return SOFTFP(__floatunsidf)((uint32_t)p_value);
	}
	const int shift = clz64(p_value) - 8;
	const uint64_t fraction = shift >= 0 ? (uint64_t)p_value << shift : shift_right_sticky(p_value, -shift);
	return value(round_pack(0, 1023 + 55 - shift, fraction));
}

double SOFTFP(__floatdidf)(long long p_value) {
	const uint64_t a = p_value < 0 ? 0ull - (uint64_t)p_value : (uint64_t)p_value;
	const uint64_t result = bits(SOFTFP(__floatundidf)(a));
	return value(p_value < 0 ? result | SIGN : result);
}

// Out of range values saturate, NaN gives 0.
unsigned long long SOFTFP(__fixunsdfdi)(double p_value) {
	const uint64_t u = bits(p_value);
	const int exponent = (int)((high(u) >> 20) & 0x7FF) - 1023;
	if (exponent < 0 || (u & SIGN) || is_nan(u)) {
		return 0;
	}
	if (exponent > 63) {
		return ~0ull;
	}
	const uint64_t fraction = (u & FRACTION) | IMPLICIT;
	return exponent >= 52 ? fraction << (exponent - 52) : fraction >> (52 - exponent);
}

long long SOFTFP(__fixdfdi)(double p_value) {
	const uint64_t u = bits(p_value);
	const int exponent = (int)((high(u) >> 20) & 0x7FF) - 1023;
	if (exponent < 0 || is_nan(u)) {
		return 0;
	}
	const bool negative = high(u) >> 31;
	if (exponent > 62) {
		return negative ? (long long)SIGN : (long long)ABS;
	}
	const uint64_t fraction = (u & FRACTION) | IMPLICIT;
	const uint64_t a = exponent >= 52 ? fraction << (exponent - 52) : fraction >> (52 - exponent);
	return (long long)(negative ? 0 - a : a);
}

int SOFTFP(__fixdfsi)(double p_value) {
	const uint64_t u = bits(p_value);
	const int exponent = (int)((high(u) >> 20) & 0x7FF) - 1023;
	if (exponent < 0 || is_nan(u)) {
		return 0;
	}
	const bool negative = high(u) >> 31;
	if (exponent > 30) {
		return negative ? (int)0x80000000 : 0x7FFFFFFF;
	}
	const uint32_t a = (((uint32_t)(u >> 21) & 0x7FFFFFFF) | 0x80000000) >> (31 - exponent);
	return (int)(negative ? 0 - a : a);
}

unsigned int SOFTFP(__fixunsdfsi)(double p_value) {
	const uint64_t u = bits(p_value);
	const int exponent = (int)((high(u) >> 20) & 0x7FF) - 1023;
	if (exponent < 0 || (u & SIGN) || is_nan(u)) {
		return 0;
	}
	if (exponent > 31) {
		return ~0u;
	}
	return (((uint32_t)(u >> 21) & 0x7FFFFFFF) | 0x80000000) >> (31 - exponent);
}

#ifndef SOFTFP_TEST
// newlib calculates square roots bit by bit, the FPU has an instruction.
float sqrtf(float p_value) {
	float result;
	__asm__("sqrt.s %0, %1" : "=f"(result) : "f"(p_value));
	return result;
}
float __ieee754_sqrtf(float p_value) {
	return sqrtf(p_value);
}
#endif
}
```

## 6. Main loop, memory, buttons: `os_psp.cpp`

The parts that are specific to the console. `OS_PSP` derives from `OS`, the rest are small overrides.

```cpp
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
```

## 7. Files: `file_access_psp.cpp`

Reading, with the recovery after suspending, and reading ahead at the start.

```cpp
static struct Prefetch {
	char path[280] = {};
	uint8_t *data = nullptr;
	uint32_t size = 0;
	volatile uint32_t ready = 0; // Bytes at data that are valid.
	volatile bool stop = false;
	int thread = -1;
} prefetch;

static int prefetch_thread(SceSize, void *) {
	// Small enough that the main thread never waits long for a read of its own.
	static constexpr uint32_t STEP = 32 * 1024;
	const int file = sceIoOpen(prefetch.path, PSP_O_RDONLY, 0);
	while (file >= 0 && !prefetch.stop && prefetch.ready < prefetch.size) {
		const int n = sceIoRead(file, prefetch.data + prefetch.ready, MIN(STEP, prefetch.size - prefetch.ready));
		if (n <= 0) {
			break; // The console was suspended, for example. The rest is read when it is needed.
		}
		prefetch.ready = prefetch.ready + n;
	}
	if (file >= 0) {
		sceIoClose(file);
	}
	return 0;
}

void FileAccessPSP::start_prefetch(const char *p_path, uint32_t p_min_free) {
	SceIoStat st = {};
	if (sceIoGetstat(p_path, &st) < 0 || st.st_size <= 0 || (uint64_t)st.st_size > 64 * 1024 * 1024) {
		return;
	}
	const uint32_t size = (uint32_t)st.st_size;
	void *probe = memalign(64, size + p_min_free);
	if (!probe) {
		return; // A PSP-1000, or a large game.
	}
	::free(probe);
	prefetch.data = (uint8_t *)memalign(64, (size + 63) & ~63);
	if (!prefetch.data) {
		return;
	}
	// The reads bypass the CPU's cache, which must not write over them later.
	sceKernelDcacheWritebackInvalidateRange(prefetch.data, (size + 63) & ~63);
	strncpy(prefetch.path, p_path, sizeof(prefetch.path) - 1);
	prefetch.size = size;
	// Above the main thread (32), it mostly waits for the Memory Stick.
	prefetch.thread = sceKernelCreateThread("godot prefetch", prefetch_thread, 0x18, 0x1000, PSP_THREAD_ATTR_USER, nullptr);
	if (prefetch.thread < 0 || sceKernelStartThread(prefetch.thread, 0, nullptr) < 0) {
		stop_prefetch();
	}
}

bool FileAccessPSP::stop_prefetch() {
	if (!prefetch.data) {
		return false;
	}
	prefetch.stop = true;
	if (prefetch.thread >= 0) {
		sceKernelWaitThreadEnd(prefetch.thread, nullptr);
		sceKernelDeleteThread(prefetch.thread);
		prefetch.thread = -1;
	}
	prefetch.ready = 0;
	::free(prefetch.data);
	prefetch.data = nullptr;
	return true;
}

bool FileAccessPSP::_seek_fd(int64_t p_position) const {
	if (fd_position == p_position) {
		return true;
	}
	// The 32-bit seek is a cheaper kernel call, and FAT files on the PSP stay below 4 GiB.
	int result = sceIoLseek32(fd, (int)p_position, PSP_SEEK_SET);
	if (result < 0) {
		last_error = FAILED;
		return false;
	}
	fd_position = p_position;
	return true;
}

int FileAccessPSP::_read(uint8_t *p_dst, uint32_t p_size) const {
	if (prefetched) {
		const uint32_t size = MIN((uint64_t)p_size, length - position);
		if (prefetch.data && position + size <= prefetch.ready) {
			memcpy(p_dst, prefetch.data + position, size);
			fd_position = position; // As if it had been read from there.
			return size;
		}
		if (fd < 0) {
			fd = sceIoOpen(path.utf8().get_data(), PSP_O_RDONLY, 0777);
		}
		fd_position = -1;
	}
	int result = _seek_fd(position) ? sceIoRead(fd, p_dst, p_size) : -1;
	if (result < 0) {
		// Suspending the console invalidates open files, even if it resumes right away. The
		// game's PCK stays open all the time: open the file again and retry once.
		const int new_fd = sceIoOpen(path.utf8().get_data(), (flags & WRITE) ? PSP_O_RDWR : PSP_O_RDONLY, 0777);
		if (new_fd < 0) {
			return result;
		}
		sceIoClose(fd);
		fd = new_fd;
		fd_position = 0;
		last_error = OK;
		result = _seek_fd(position) ? sceIoRead(fd, p_dst, p_size) : -1;
	}
	return result;
}

uint64_t FileAccessPSP::get_buffer(uint8_t *p_dst, uint64_t p_length) const {
	ERR_FAIL_COND_V_MSG(!is_open(), -1, "File must be opened before use.");
	ERR_FAIL_COND_V(!p_dst && p_length > 0, -1);

	if (buffer_dirty && !_flush_buffer()) {
		return 0;
	}

	last_error = OK;
	uint32_t done = 0;
	const uint32_t wanted = (uint32_t)p_length;
	while (done < wanted) {
		if (position >= buffer_start && position < buffer_start + buffer_size) {
			const uint32_t offset = position - buffer_start;
			const uint32_t n = MIN(wanted - done, buffer_size - offset);
			memcpy(p_dst + done, buffer + offset, n);
			done += n;
			position += n;
			continue;
		}
		if (position >= length) {
			break;
		}
		const uint32_t left = wanted - done;
		if (left >= BUFFER_SIZE) {
			// Large reads skip the buffer.
			const int n = _read(p_dst + done, left);
			if (n <= 0) {
				last_error = n < 0 ? ERR_FILE_CANT_READ : last_error;
				fd_position = -1;
				break;
			}
			fd_position += n;
			position += n;
			done += n;
			continue;
		}
		if (!buffer) {
			buffer = (uint8_t *)memalloc(BUFFER_SIZE);
		}
		const int n = _read(buffer, BUFFER_SIZE);
		buffer_size = 0;
		if (n <= 0) {
			last_error = n < 0 ? ERR_FILE_CANT_READ : last_error;
			fd_position = -1;
			break;
		}
		fd_position += n;
		buffer_start = position;
		buffer_size = n;
	}
	if (done < wanted) {
		eof = true;
		if (last_error == OK) {
			last_error = ERR_FILE_EOF;
		}
	}
	return done;
}
```

## 8. Sound: `audio_driver_psp.cpp`

```cpp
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
```

## 9. The GE: `gu_context_psp.cpp`

Frames, display lists, batches and states. Everything in 2D is drawn through `add_vertices()`.

```cpp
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
```

## 10. Textures: `texture_storage_psp.cpp`

Conversion to the GE's formats, DXT blocks, lightmaps, and video memory for viewports.

```cpp
static constexpr int MAX_TEXTURE_SIZE = 512;
static constexpr int EDGE = 4; // Texels of the last column and row that are repeated, so that filtering at the edge finds no garbage.

// Up to 256 distinct colors.
struct ColorSet {
	uint32_t keys[1024];
	int16_t values[1024];
	uint32_t colors[256];
	int count = 0;
	bool has_alpha = false;
	bool binary_alpha = true;

	ColorSet() { memset(values, 0xFF, sizeof(values)); }

	_FORCE_INLINE_ int find_or_add(uint32_t p_color) {
		uint32_t slot = (p_color * 2654435761u) >> 22;
		while (values[slot] >= 0) {
			if (keys[slot] == p_color) {
				return values[slot];
			}
			slot = (slot + 1) & 1023;
		}
		if (count == 256) {
			return -1;
		}
		keys[slot] = p_color;
		values[slot] = count;
		colors[count] = p_color;
		return count++;
	}
};

void TextureStoragePSP::_upload_dxt(Texture *p_texture, const Ref<Image> &p_image, int p_level) {
	int64_t ofs, size;
	int w, h;
	p_image->get_mipmap_offset_size_and_dimensions(p_level, ofs, size, w, h);
	const bool dxt1 = p_image->get_format() == Image::FORMAT_DXT1;
	const bool dxt3 = p_image->get_format() == Image::FORMAT_DXT3;
	const int block_bytes = dxt1 ? 8 : 16;

	GuTexture &gu = p_texture->gu;
	gu.log2_w = MAX(log2_ceil(w), 2);
	gu.log2_h = MAX(log2_ceil(h), 2);
	gu.stride = 1 << gu.log2_w;
	const int blocks_w = (w + 3) / 4;
	const int blocks_h = (h + 3) / 4;
	const int dst_blocks_w = gu.stride / 4;
	if (!_alloc_data(p_texture, dst_blocks_w * blocks_h * block_bytes, 0)) {
		return;
	}
	gu.psm = dxt1 ? GU_PSM_DXT1 : (dxt3 ? GU_PSM_DXT3 : GU_PSM_DXT5);
	gu.content_w = w;
	gu.content_h = h;

	// The GE wants the same blocks as Direct3D with their parts in another order: color
	// indices before the end points, and color before alpha.
	const uint16_t *src = (const uint16_t *)(p_image->ptr() + ofs);
	for (int y = 0; y < blocks_h; y++) {
		uint16_t *dst = (uint16_t *)(gu.data + y * dst_blocks_w * block_bytes);
		for (int x = 0; x < dst_blocks_w; x++) {
			const uint16_t *s = src + MIN(x, blocks_w - 1) * (block_bytes / 2);
			const uint16_t *color = dxt1 ? s : s + 4;
			dst[0] = color[2];
			dst[1] = color[3];
			dst[2] = color[0];
			dst[3] = color[1];
			if (dxt3) {
				memcpy(dst + 4, s, 8);
			} else if (!dxt1) {
				dst[4] = s[1];
				dst[5] = s[2];
				dst[6] = s[3];
				dst[7] = s[0];
			}
			dst += block_bytes / 2;
		}
		src += blocks_w * (block_bytes / 2);
	}
}

void TextureStoragePSP::_upload(Texture *p_texture, const Ref<Image> &p_image) {
	_free_data(p_texture);
	p_texture->version = next_version++;
	p_texture->updates++;
	ERR_FAIL_COND(p_image.is_null() || p_image->is_empty());

	p_texture->width = p_image->get_width();
	p_texture->height = p_image->get_height();
	p_texture->format = p_image->get_format();

	Ref<Image> image = p_image;

	// The GE reads at most 512x512: use a smaller mipmap, or shrink.
	int level = 0;
	int w = image->get_width();
	int h = image->get_height();
	while (level < image->get_mipmap_count() && (w > MAX_TEXTURE_SIZE || h > MAX_TEXTURE_SIZE)) {
		level++;
		w = MAX(w / 2, 1);
		h = MAX(h / 2, 1);
	}

	const Image::Format source_format = image->get_format();
	if ((source_format == Image::FORMAT_DXT1 || source_format == Image::FORMAT_DXT3 || source_format == Image::FORMAT_DXT5) && w <= MAX_TEXTURE_SIZE && h <= MAX_TEXTURE_SIZE) {
		_upload_dxt(p_texture, image, level);
	} else {
		if (image->is_compressed()) {
			image = image->duplicate();
			ERR_FAIL_COND_MSG(image->decompress() != OK, vformat("Textures in the %s format can't be used on the PSP, import them as Lossless or as VRAM Compressed (S3TC).", Image::get_format_name(source_format)));
		}
		if (w > MAX_TEXTURE_SIZE || h > MAX_TEXTURE_SIZE) {
			if (w > 8 && h > 8) { // The default theme has an 800 pixels long strip.
				WARN_PRINT(vformat("A %dx%d texture was shrunk: the PSP's limit is 512x512.", p_texture->width, p_texture->height));
			}
			if (image == p_image) {
				image = image->duplicate();
			}
			image->clear_mipmaps();
			while (image->get_width() > MAX_TEXTURE_SIZE || image->get_height() > MAX_TEXTURE_SIZE) {
				image->shrink_x2();
			}
			w = image->get_width();
			h = image->get_height();
			level = 0;
		}
		if (!can_read_rows(image->get_format())) {
			if (image == p_image) {
				image = image->duplicate();
			}
			image->convert(Image::FORMAT_RGBA8);
		}

		int64_t ofs, size;
		image->get_mipmap_offset_size_and_dimensions(level, ofs, size, w, h);
		const uint8_t *src = image->ptr() + ofs;
		const Image::Format format = image->get_format();
		const int pixel_size = Image::get_format_pixel_size(format);

		uint32_t row[MAX_TEXTURE_SIZE + EDGE];

		// Pick the smallest format that loses nothing. Textures that keep changing skip the
		// search, except white text (font atlases), whose palette is known.
		static ColorSet *colors = nullptr; // 7 KiB, too much for the stack.
		int psm = GU_PSM_8888;
		bool alpha_ramp = false;
		if (format == Image::FORMAT_LA8) {
			alpha_ramp = true;
			for (int i = 0; i < w * h && alpha_ramp; i++) {
				alpha_ramp = src[i * 2] == 255 || src[i * 2 + 1] == 0;
			}
		}
		if (alpha_ramp) {
			psm = GU_PSM_T8;
		} else {
			bool has_alpha = false;
			bool binary_alpha = true;
			bool indexed = p_texture->updates <= 2;
			if (indexed || force_16_bit) {
				if (!colors) {
					colors = memnew(ColorSet);
				} else {
					*colors = ColorSet();
				}
				uint32_t last = 0;
				bool first = true;
				for (int y = 0; y < h; y++) {
					read_row(src + y * w * pixel_size, format, w, row);
					for (int x = 0; x < w; x++) {
						const uint32_t c = normalize(row[x]);
						if (c == last && !first) {
							continue;
						}
						first = false;
						last = c;
						const uint32_t a = c >> 24;
						has_alpha = has_alpha || a != 255;
						binary_alpha = binary_alpha && (a == 0 || a == 255);
						indexed = indexed && colors->find_or_add(c) >= 0;
					}
					if (!indexed && (!force_16_bit || !binary_alpha)) {
						break;
					}
				}
			}
			if (indexed) {
				psm = colors->count <= 16 ? GU_PSM_T4 : GU_PSM_T8;
			} else if (force_16_bit) {
				psm = !has_alpha ? GU_PSM_5650 : (binary_alpha ? GU_PSM_5551 : GU_PSM_4444);
			}
		}

		GuTexture &gu = p_texture->gu;
		gu.log2_w = log2_ceil(w);
		gu.log2_h = log2_ceil(h);
		const int bits = psm_bits(psm);
		// The buffer width must be a multiple of 16 bytes, and of a swizzle block's rows.
		const int row_bytes = MAX(((1 << gu.log2_w) * bits + 7) / 8, 16);
		const int pot_h = 1 << gu.log2_h;
		const int rows = MIN(h + EDGE, pot_h);
		const int cols = MIN(w + EDGE, 1 << gu.log2_w);
		const int swizzled_rows = (rows + 7) & ~7;

		if (!_alloc_data(p_texture, row_bytes * swizzled_rows, psm == GU_PSM_T4 ? 16 : (psm == GU_PSM_T8 ? 256 : 0))) {
			return;
		}
		gu.psm = psm;
		gu.stride = row_bytes * 8 / bits;
		gu.content_w = w;
		gu.content_h = h;
		// 16 bytes by 8 rows blocks: several times faster to sample for large textures.
		gu.swizzled = true;

		if (alpha_ramp) {
			for (uint32_t i = 0; i < 256; i++) {
				gu.clut[i] = (i << 24) | 0xFFFFFF;
			}
		} else if (gu.clut) {
			memset(gu.clut, 0, gu.clut_entries * 4);
			memcpy(gu.clut, colors->colors, colors->count * 4);
			// Clear texels share an entry. Filtering blends its color into the edges, where black
			// would show as a dark outline, so use the mean of the other colors.
			uint32_t sum[4] = {};
			int clear = -1;
			for (int i = 0; i < colors->count; i++) {
				const uint32_t c = colors->colors[i];
				const uint32_t a = c >> 24;
				if (a == 0) {
					clear = i;
				}
				for (int j = 0; j < 3; j++) {
					sum[j] += ((c >> (j * 8)) & 0xFF) * a;
				}
				sum[3] += a;
			}
			if (clear >= 0 && sum[3] > 0) {
				gu.clut[clear] = (sum[0] / sum[3]) | ((sum[1] / sum[3]) << 8) | ((sum[2] / sum[3]) << 16);
			}
		}

		memset(gu.data, 0, row_bytes * swizzled_rows);
		alignas(16) uint8_t line[MAX_TEXTURE_SIZE * 4];
		for (int y = 0; y < rows; y++) {
			const uint8_t *src_row = src + MIN(y, h - 1) * w * pixel_size;
			if (alpha_ramp) {
				for (int x = 0; x < w; x++) {
					line[x] = src_row[x * 2 + 1];
				}
				for (int x = w; x < cols; x++) {
					line[x] = line[w - 1];
				}
			} else {
				read_row(src_row, format, w, row);
				for (int x = w; x < cols; x++) {
					row[x] = row[w - 1];
				}
				switch (psm) {
					case GU_PSM_T4: {
						memset(line, 0, row_bytes);
						for (int x = 0; x < cols; x++) {
							line[x >> 1] |= colors->find_or_add(normalize(row[x])) << ((x & 1) * 4);
						}
					} break;
					case GU_PSM_T8: {
						for (int x = 0; x < cols; x++) {
							line[x] = colors->find_or_add(normalize(row[x]));
						}
					} break;
					case GU_PSM_5650: {
						for (int x = 0; x < cols; x++) {
							((uint16_t *)line)[x] = to_5650(row[x]);
						}
					} break;
					case GU_PSM_5551: {
						for (int x = 0; x < cols; x++) {
							((uint16_t *)line)[x] = to_5551(row[x]);
						}
					} break;
					case GU_PSM_4444: {
						for (int x = 0; x < cols; x++) {
							((uint16_t *)line)[x] = to_4444(row[x]);
						}
					} break;
					default: {
						memcpy(line, row, cols * 4);
					} break;
				}
			}
			const int used_bytes = (cols * bits + 7) / 8;
			uint8_t *dst = gu.data + (y & ~7) * row_bytes + (y & 7) * 16;
			for (int b = 0; b < used_bytes; b += 16) {
				memcpy(dst, line + b, MIN(16, used_bytes - b));
				dst += 128;
			}
		}
	}

	if (p_texture->gu.data) {
		p_texture->scale_x = (float)p_texture->gu.content_w / p_texture->width;
		p_texture->scale_y = (float)p_texture->gu.content_h / p_texture->height;
		GuContext::get_singleton()->write_back(p_texture->gu.data, p_texture->gu.data_size);
	}
}

bool TextureStoragePSP::_decode_lightmap_strip(PendingLightmap &p_pending) {
	static uint8_t *lut = nullptr; // Indexed by the exponent and 6 bits of the mantissa.
	static constexpr int LUT_SIZE = 0x7C00 >> 4;
	if (!lut) {
		lut = (uint8_t *)memalloc(LUT_SIZE);
		for (int i = 0; i < LUT_SIZE; i++) {
			const float linear = Math::half_to_float((i << 4) | 8);
			const float srgb = linear < 0.0031308f ? 12.92f * linear : 1.055f * powf(linear, 1.0f / 2.4f) - 0.055f;
			lut[i] = (uint8_t)MIN(srgb * 127.5f + 0.5f, 255.0f);
		}
	}

	Ref<Image> image = p_pending.image;
	const int w = image->get_width();
	const int h = image->get_height();
	const int first = p_pending.row;
	int strip_offset = first; // Of the strip in the decoded image.
	int count = MIN(LIGHTMAP_STRIP, h - first);
	if (image->is_compressed()) {
		const Image::Format format = image->get_format();
		if (format == Image::FORMAT_BPTC_RGBF || format == Image::FORMAT_BPTC_RGBFU) {
			const int block_row = ((w + 3) / 4) * 16;
			const int strip_height = (count + 3) & ~3;
			Vector<uint8_t> blocks;
			blocks.resize(block_row * (strip_height / 4));
			memcpy(blocks.ptrw(), image->ptr() + first / 4 * block_row, blocks.size());
			image = Image::create_from_data(w, strip_height, false, format, blocks);
			strip_offset = 0;
		} else {
			image = image->duplicate();
			strip_offset = 0;
			count = h;
		}
		ERR_FAIL_COND_V_MSG(image->decompress() != OK || image->is_compressed(), true, vformat("Can't read a lightmap in the %s format.", Image::get_format_name(format)));
	}
	if (image->get_format() != Image::FORMAT_RGBH && image->get_format() != Image::FORMAT_RGBAH) {
		if (image == p_pending.image) {
			image = image->duplicate();
		}
		image->convert(Image::FORMAT_RGBH);
		if (strip_offset == first && count < h) {
			p_pending.image = image; // Once is enough.
		}
	}

	const GuTexture &gu = textures.get_or_null(p_pending.texture)->layers[p_pending.layer];
	const int channels = image->get_format() == Image::FORMAT_RGBAH ? 4 : 3;
	const bool high_quality = gu.psm == GU_PSM_8888;
	const int pot_w = 1 << gu.log2_w;
	const int row_bytes = pot_w * (high_quality ? 4 : 2);
	const bool last = first + count >= h;
	const int end = last ? (MIN(h + EDGE, 1 << gu.log2_h) + 7) & ~7 : first + count;

	static const uint8_t dither[4][4] = { { 0, 4, 1, 5 }, { 6, 2, 7, 3 }, { 1, 5, 0, 4 }, { 7, 3, 6, 2 } };
	const uint16_t *src = (const uint16_t *)image->ptr() + strip_offset * w * channels;
	alignas(16) uint8_t line[MAX_TEXTURE_SIZE * 4];
	for (int y = first; y < end; y++) {
		const uint16_t *row = src + (MIN(y, h - 1) - first) * w * channels;
		for (int x = 0; x < pot_w; x++) {
			const uint16_t *pixel = row + MIN(x, w - 1) * channels;
			uint32_t c[3];
			for (int i = 0; i < 3; i++) {
				const uint32_t v = pixel[i];
				c[i] = (v & 0x8000) ? 0 : (v >= 0x7C00 ? 255 : lut[v >> 4]);
			}
			if (high_quality) {
				((uint32_t *)line)[x] = 0xFF000000 | (c[2] << 16) | (c[1] << 8) | c[0];
			} else {
				const uint32_t d = dither[y & 3][x & 3];
				((uint16_t *)line)[x] = (MIN(c[0] + d, 255u) >> 3) | ((MIN(c[1] + d / 2, 255u) >> 2) << 5) | ((MIN(c[2] + d, 255u) >> 3) << 11);
			}
		}
		// Blocks of 16 bytes by 8 rows.
		uint8_t *dst = gu.data + (y & ~7) * row_bytes + (y & 7) * 16;
		for (int x = 0; x < row_bytes; x += 16) {
			memcpy(dst, line + x, 16);
			dst += 128;
		}
	}
	p_pending.row = first + count;
	if (last) {
		GuContext::get_singleton()->write_back(gu.data, gu.data_size);
	}
	return last;
}

bool TextureStoragePSP::render_target_prepare(RenderTarget *p_rt) {
	if (p_rt->on_screen || p_rt->vram) {
		return true;
	}
	if (p_rt->allocation_failed || p_rt->size.x <= 0 || p_rt->size.y <= 0) {
		return false;
	}
	p_rt->allocation_failed = true;
	ERR_FAIL_COND_V_MSG(p_rt->size.x > MAX_TEXTURE_SIZE || p_rt->size.y > MAX_TEXTURE_SIZE, false, "SubViewports can be at most 512x512 on the PSP.");

	// The GE only draws to its 2 MiB of video memory. Alpha needs 32 bits.
	const int log2_w = MAX(log2_ceil(p_rt->size.x), 6);
	int psm = GU_PSM_8888;
	void *vram = vramalloc((1 << log2_w) * p_rt->size.y * 4);
	if (!vram && !p_rt->transparent) {
		psm = GU_PSM_5650;
		vram = vramalloc((1 << log2_w) * p_rt->size.y * 2);
	}
	ERR_FAIL_NULL_V_MSG(vram, false, vformat("Not enough video memory for a %dx%d viewport.", p_rt->size.x, p_rt->size.y));
	p_rt->allocation_failed = false;
	p_rt->vram = vram;
	p_rt->gu.vram_offset = (uint32_t)vGuPointer(vram);
	p_rt->gu.stride = 1 << log2_w;
	p_rt->gu.width = p_rt->size.x;
	p_rt->gu.height = p_rt->size.y;
	p_rt->gu.psm = psm;
	p_rt->gu.transparent = p_rt->transparent;

	Texture *texture = textures.get_or_null(p_rt->texture);
	GuTexture &gu = texture->gu;
	gu.data = (uint8_t *)(0x04000000 + p_rt->gu.vram_offset);
	gu.vram = true;
	gu.psm = psm;
	gu.log2_w = log2_w;
	gu.log2_h = log2_ceil(p_rt->size.y);
	gu.stride = p_rt->gu.stride;
	gu.content_w = p_rt->size.x;
	gu.content_h = p_rt->size.y;
	texture->width = p_rt->size.x;
	texture->height = p_rt->size.y;
	texture->scale_x = 1.0f;
	texture->scale_y = 1.0f;
	texture->version = next_version++;
	return true;
}
```

## 11. 2D drawing: `rasterizer_canvas_psp.cpp`

Triangles with clipping, sprites, and repeated textures. The rest turns Godot's canvas commands into calls of these.

```cpp
static constexpr float GUARD_MIN = -1024.0f;
static constexpr float GUARD_MAX = 2047.0f;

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
```

## 12. Putting it on the screen: `rasterizer_psp.cpp`

How the main viewport avoids a render target, what of a material is read, and how meshes are converted and divided.

```cpp
void MaterialStoragePSP::shader_set_code(RID p_shader, const String &p_code) {
	// Compiling to GLSL for nothing would take seconds.
	Shader shader;
	GuContext::BlendMode &blend = shader.blend;
	const int from = p_code.find("render_mode");
	if (from != -1) {
		const String modes = p_code.substr(from, p_code.find_char(';', from) - from);
		if (modes.contains("blend_add")) {
			blend = GuContext::BLEND_ADD;
		} else if (modes.contains("blend_sub")) {
			blend = GuContext::BLEND_SUB;
		} else if (modes.contains("blend_mul")) {
			blend = GuContext::BLEND_MUL;
		} else if (modes.contains("blend_premul_alpha")) {
			blend = GuContext::BLEND_PREMULT_ALPHA;
		} else if (modes.contains("blend_disabled")) {
			blend = GuContext::BLEND_DISABLED;
		}
#ifndef _3D_DISABLED
		shader.unshaded = modes.contains("unshaded");
		shader.no_fog = modes.contains("fog_disabled");
		shader.no_depth_test = modes.contains("depth_test_disabled");
		shader.depth_draw_always = modes.contains("depth_draw_always");
		shader.depth_draw_never = modes.contains("depth_draw_never");
		if (modes.contains("cull_disabled")) {
			shader.cull = RSE::CULL_MODE_DISABLED;
		} else if (modes.contains("cull_front")) {
			shader.cull = RSE::CULL_MODE_FRONT;
		}
#endif
	}
#ifndef _3D_DISABLED
	// The rest is a guess from the names used. BaseMaterial3D writes these on purpose.
	shader.alpha_scissor = p_code.contains("ALPHA_SCISSOR_THRESHOLD");
	shader.alpha = !shader.alpha_scissor && (blend != GuContext::BLEND_MIX || p_code.contains("ALPHA =") || p_code.contains("ALPHA *="));
	shader.vertex_color = p_code.contains("COLOR");
	shader.emission = p_code.contains("EMISSION");
	shader.nearest = p_code.contains("filter_nearest");
	shader.billboard = p_code.contains("billboard_y;") ? 2 : (p_code.contains("billboard;") ? 1 : 0);
#endif
	shaders[p_shader] = shader;
}

// Puts triangles that are close to each other together, along a Z-order curve.
void MeshStoragePSP::_sort_triangles(const PackedVector3Array &p_vertices, PackedInt32Array &r_indices) {
	const int triangles = r_indices.size() / 3;
	const Vector3 *v = p_vertices.ptr();
	const int *source = r_indices.ptr();
	AABB aabb(v[0], Vector3());
	for (const Vector3 &vertex : p_vertices) {
		aabb.expand_to(vertex);
	}
	const float scale = 31.0f / MAX(aabb.get_longest_axis_size(), 0.0001f);
	LocalVector<uint32_t> keys;
	keys.resize(triangles);
	for (int i = 0; i < triangles; i++) {
		const Vector3 cell = ((v[source[i * 3]] + v[source[i * 3 + 1]] + v[source[i * 3 + 2]]) / 3.0f - aabb.position) * scale;
		uint32_t key = 0;
		for (int axis = 0; axis < 3; axis++) {
			const uint32_t c = (uint32_t)cell[axis];
			for (int bit = 0; bit < 5; bit++) {
				key |= ((c >> bit) & 1) << (bit * 3 + axis);
			}
		}
		keys[i] = key << 16 | i;
	}
	keys.sort();
	PackedInt32Array sorted;
	sorted.resize(r_indices.size());
	int *out = sorted.ptrw();
	for (int i = 0; i < triangles; i++) {
		memcpy(out + i * 3, source + (keys[i] & 0xFFFF) * 3, 3 * sizeof(int));
	}
	r_indices = sorted;
}

void MeshStoragePSP::_build_clusters(const PackedVector3Array &p_vertices, const PackedInt32Array &p_indices, Surface3D &r_surface) {
	const int count = p_indices.is_empty() ? p_vertices.size() : p_indices.size();
	const Vector3 *v = p_vertices.ptr();
	const int *indices = p_indices.is_empty() ? nullptr : p_indices.ptr();
	r_surface.clusters.reserve((count + CLUSTER_INDICES - 1) / CLUSTER_INDICES);
	for (int start = 0; start < count; start += CLUSTER_INDICES) {
		Cluster cluster;
		cluster.start = start;
		cluster.count = MIN(CLUSTER_INDICES, count - start);
		AABB aabb(v[indices ? indices[start] : start], Vector3());
		for (int i = start + 1; i < start + (int)cluster.count; i++) {
			aabb.expand_to(v[indices ? indices[i] : i]);
		}
		cluster.half = aabb.size * 0.5f;
		cluster.center = aabb.position + cluster.half;
		r_surface.clusters.push_back(cluster);
	}
}

bool MeshStoragePSP::_convert_surface(RenderingServerTypes::SurfaceData &r_source, Surface3D &r_surface) {
	const Array arrays = RenderingServer::get_singleton()->mesh_create_arrays_from_surface_data(r_source);
	ERR_FAIL_COND_V(arrays.size() != RSE::ARRAY_MAX, false);
	const PackedVector3Array vertices = arrays[RSE::ARRAY_VERTEX];
	const PackedVector3Array normals = arrays[RSE::ARRAY_NORMAL];
	const PackedColorArray colors = arrays[RSE::ARRAY_COLOR];
	const PackedVector2Array uvs = arrays[RSE::ARRAY_TEX_UV];
	const PackedVector2Array uv2s = arrays[RSE::ARRAY_TEX_UV2];
	PackedInt32Array indices = arrays[RSE::ARRAY_INDEX];
	const int count = vertices.size();
	if (count == 0) {
		return false; // 2D vertices.
	}
	ERR_FAIL_COND_V_MSG(count > 65535, false, "Mesh surfaces can have at most 65535 vertices on the PSP.");

	static const int primitives[] = { GU_POINTS, GU_LINES, GU_LINE_STRIP, GU_TRIANGLES, GU_TRIANGLE_STRIP };
	ERR_FAIL_INDEX_V(r_source.primitive, 5, false);
	GuContext *gu = GuContext::get_singleton();

	const bool has_uv = uvs.size() == count;
	const bool has_color = colors.size() == count;
	const bool has_normal = normals.size() == count;
	const int stride = (has_uv ? 8 : 0) + (has_color ? 4 : 0) + (has_normal ? 4 : 0) + 12;
	uint8_t *data = (uint8_t *)gu->allocate(count * stride);
	ERR_FAIL_NULL_V_MSG(data, false, "Out of memory for a mesh.");
	uint8_t *out = data;
	for (int i = 0; i < count; i++) {
		if (has_uv) {
			((float *)out)[0] = uvs[i].x;
			((float *)out)[1] = uvs[i].y;
			out += 8;
		}
		if (has_color) {
			*(uint32_t *)out = GuContext::pack_color(colors[i]);
			out += 4;
		}
		if (has_normal) {
			for (int j = 0; j < 3; j++) {
				((int8_t *)out)[j] = (int8_t)(normals[i][j] * 127.0f);
			}
			out[3] = 0;
			out += 4;
		}
		for (int j = 0; j < 3; j++) {
			((float *)out)[j] = vertices[i][j];
		}
		out += 12;
	}
	gu->write_back(data, count * stride);

	r_surface.vertices = data;
	r_surface.vertex_count = count;
	r_surface.primitive = primitives[r_source.primitive];
	r_surface.has_colors = has_color;
	r_surface.vertex_type = GU_VERTEX_32BITF | (has_uv ? GU_TEXTURE_32BITF : 0) | (has_color ? GU_COLOR_8888 : 0) | (has_normal ? GU_NORMAL_8BIT : 0);

	if (uv2s.size() == count) {
		float *f = (float *)gu->allocate(count * 20);
		if (f) {
			r_surface.lightmap_vertices = f;
			for (int i = 0; i < count; i++, f += 5) {
				f[0] = uv2s[i].x;
				f[1] = uv2s[i].y;
				f[2] = vertices[i].x;
				f[3] = vertices[i].y;
				f[4] = vertices[i].z;
			}
			gu->write_back(r_surface.lightmap_vertices, count * 20);
		}
	}
	const int corners = indices.is_empty() ? count : indices.size();
	if (r_surface.primitive == GU_TRIANGLES && corners >= CLUSTER_INDICES * 2 && corners % 3 == 0) {
		// Transparent triangles keep their order.
		const MaterialStoragePSP *materials = MaterialStoragePSP::get_singleton();
		const MaterialStoragePSP::Material *material = materials->get_material(r_source.material);
		const MaterialStoragePSP::Shader *shader = material ? materials->get_shader(material->shader) : nullptr;
		if (!indices.is_empty() && corners / 3 < 65536 && !(shader && shader->alpha)) {
			_sort_triangles(vertices, indices);
		}
		_build_clusters(vertices, indices, r_surface);
	}
	if (!indices.is_empty()) {
		r_surface.index_count = indices.size();
		r_surface.indices = (uint16_t *)gu->allocate(indices.size() * 2);
		ERR_FAIL_NULL_V_MSG(r_surface.indices, false, "Out of memory for a mesh.");
		for (int i = 0; i < indices.size(); i++) {
			r_surface.indices[i] = indices[i];
		}
		gu->write_back(r_surface.indices, indices.size() * 2);
	}
	geometry_memory += count * 28;
	return true;
}

void RasterizerPSP::blit_render_targets_to_screen(int p_screen, const RenderingServerTypes::BlitToScreen *p_render_targets, int p_amount) {
	TextureStoragePSP *storage = TextureStoragePSP::get_singleton();
	RasterizerCanvasPSP *canvas_psp = static_cast<RasterizerCanvasPSP *>(canvas);
	const Rect2i screen(0, 0, 480, 272);

	Rect2i covered;
	for (int i = 0; i < p_amount; i++) {
		const RenderingServerTypes::BlitToScreen &blit = p_render_targets[i];
		TextureStoragePSP::RenderTarget *rt = storage->get_render_target(blit.render_target);
		if (!rt) {
			continue;
		}
		const Rect2i dst = blit.dst_rect;
		covered = i == 0 ? dst : covered.merge(dst);

		if (!rt->on_screen && rt->vram) {
			gu.set_target(gu.get_back_buffer());
			const TextureStoragePSP::Texture *texture = storage->get_texture(rt->texture);
			const Rect2 src(blit.src_rect.position * Size2(rt->size), blit.src_rect.size * Size2(rt->size));
			canvas_psp->draw_texture(&texture->gu, texture->version, src, dst, dst.size != rt->size, GuContext::BLEND_DISABLED);
		}
		// A viewport shown 1:1 needs no memory of its own and no copy: from the next frame
		// on it draws straight to the back buffer.
		const bool direct = dst.size == rt->size && screen.encloses(dst) && !rt->transparent && blit.src_rect == Rect2(0, 0, 1, 1);
		storage->render_target_set_on_screen(blit.render_target, direct, dst.position);
	}

	// Black bars.
	if (p_amount > 0 && !covered.encloses(screen)) {
		gu.set_target(gu.get_back_buffer());
		const int right = covered.position.x + covered.size.x;
		const int bottom = covered.position.y + covered.size.y;
		const Rect2i bars[4] = {
			Rect2i(0, 0, 480, covered.position.y),
			Rect2i(0, bottom, 480, 272 - bottom),
			Rect2i(0, covered.position.y, covered.position.x, covered.size.y),
			Rect2i(right, covered.position.y, 480 - right, covered.size.y),
		};
		for (const Rect2i &bar : bars) {
			if (bar.size.x > 0 && bar.size.y > 0) {
				gu.set_scissor(bar);
				gu.clear(Color(0, 0, 0, 1));
			}
		}
	}
}
```

## 13. 3D: `scene_renderer_psp.cpp`

Light probes, fog, materials, light, clipping, and the lightmap pass.

```cpp
void SceneRendererPSP::_update_probe_light(Instance *p_instance) {
	p_instance->light_dirty = false;
	p_instance->has_probe_light = false;
	LightStoragePSP *storage = LightStoragePSP::get_singleton();
	for (const Instance *lightmap : lightmaps) {
		const LightStoragePSP::LightmapData *data = storage->get_lightmap(lightmap->base);
		if (!data || data->points.is_empty()) {
			continue;
		}
		Color sh[9];
		storage->lightmap_tap_sh_light(lightmap->base, lightmap->transform.xform_inv(p_instance->transform.origin), sh);
		if (sh[0].r + sh[0].g + sh[0].b <= 0.0f) {
			continue;
		}
		// The irradiance from the first two bands: ambient + n.x * sh[3] + n.y * sh[1] + n.z * sh[2].
		const Vector3 direction(sh[3].get_luminance(), sh[1].get_luminance(), sh[2].get_luminance());
		const float length = direction.length();
		const Vector3 d = length > 0.0001f ? direction / length : Vector3(0, 1, 0);
		Color ambient_light;
		Color diffuse;
		for (int i = 0; i < 3; i++) {
			const float mean = sh[0][i] * 0.886227f * data->exposure;
			const float slope = MAX((sh[3][i] * d.x + sh[1][i] * d.y + sh[2][i] * d.z) * 1.023328f * data->exposure, 0.0f);
			// The GE's lights only add on the side that faces them.
			ambient_light[i] = MAX(mean - slope * 0.25f, 0.0f);
			diffuse[i] = slope * 1.25f;
		}
		p_instance->probe_ambient = ambient_light;
		p_instance->probe_diffuse = diffuse;
		p_instance->probe_direction = lightmap->transform.basis.xform(d).normalized();
		p_instance->has_probe_light = true;
		return;
	}
}

void SceneRendererPSP::_begin_state() {
	applied_material = nullptr;
	applied_texture = nullptr;
	applied_fog = -1;
	applied_light = 0;
	sceGuSetMatrix(GU_PROJECTION, (const ScePspFMatrix4 *)&projection);
	ScePspFMatrix4 m;
	float *f = (float *)&m;
	for (int column = 0; column < 3; column++) {
		f[column * 4 + 0] = view.basis.rows[0][column];
		f[column * 4 + 1] = view.basis.rows[1][column];
		f[column * 4 + 2] = view.basis.rows[2][column];
		f[column * 4 + 3] = 0.0f;
	}
	f[12] = view.origin.x;
	f[13] = view.origin.y;
	f[14] = view.origin.z;
	f[15] = 1.0f;
	sceGuSetMatrix(GU_VIEW, &m);
	sceGuLightMode(GU_SINGLE_COLOR);
	for (int i = 0; i < 4; i++) {
		sceGuDisable(GU_LIGHT0 + i);
	}
}

// 0: none, 1: the environment's, 2: for lightmaps, 3: for blending that adds light.
void SceneRendererPSP::_set_fog(int p_mode) {
	if (!fog_enabled) {
		p_mode = 0;
	}
	if (p_mode == applied_fog) {
		return;
	}
	applied_fog = p_mode;
	if (p_mode == 0) {
		sceGuDisable(GU_FOG);
		return;
	}
	sceGuEnable(GU_FOG);
	sceGuFog(fog_begin, fog_end, p_mode == 1 ? fog_color : (p_mode == 2 ? 0x808080 : 0));
}

void SceneRendererPSP::_apply_material(const Draw &p_draw) {
	const MaterialStoragePSP::Material *m = p_draw.material;
	const MaterialStoragePSP::Shader *s = p_draw.shader;
	if (m == applied_material) {
		return;
	}
	applied_material = m;

	const bool transparent_pass = s->alpha || p_draw.instance->transparency > 0.0f;
	if (transparent_pass && s->blend != GuContext::BLEND_DISABLED) {
		sceGuEnable(GU_BLEND);
		gu->send_blend(s->blend);
	} else {
		sceGuDisable(GU_BLEND);
	}
	sceGuDepthMask(s->depth_draw_never || (transparent_pass && !s->depth_draw_always) ? GU_TRUE : GU_FALSE);
	sceGuDepthFunc(s->no_depth_test ? GU_ALWAYS : GU_LEQUAL);
	if (s->alpha_scissor) {
		sceGuEnable(GU_ALPHA_TEST);
		sceGuAlphaFunc(GU_GEQUAL, CLAMP((int)(m->alpha_scissor * 255.0f), 1, 255), 0xFF);
	} else {
		sceGuDisable(GU_ALPHA_TEST);
	}
	_set_fog(s->no_fog ? 0 : (s->blend == GuContext::BLEND_ADD || s->blend == GuContext::BLEND_SUB ? 3 : 1));

	const TextureStoragePSP::Texture *texture = m->texture.is_valid() ? TextureStoragePSP::get_singleton()->get_texture(m->texture) : nullptr;
	const GuTexture *t = texture && texture->gu.data && (p_draw.surface->vertex_type & GU_TEXTURE_32BITF) ? &texture->gu : nullptr;
	if (!t) {
		sceGuDisable(GU_TEXTURE_2D);
		return;
	}
	sceGuEnable(GU_TEXTURE_2D);
	if (t != applied_texture) {
		applied_texture = t;
		gu->send_texture(t);
		const int wrap = t->can_wrap() ? GU_REPEAT : GU_CLAMP;
		sceGuTexWrap(wrap, wrap);
	}
	const int filter = s->nearest ? GU_NEAREST : GU_LINEAR;
	sceGuTexFilter(filter, filter);
	const float scale_u = (float)t->content_w / (1 << t->log2_w);
	const float scale_v = (float)t->content_h / (1 << t->log2_h);
	sceGuTexScale(m->uv_scale[0] * scale_u, m->uv_scale[1] * scale_v);
	// Large offsets, from scrolling for a long time, lose precision in the GE's 24-bit floats.
	const float u = m->uv_offset[0];
	const float v = m->uv_offset[1];
	sceGuTexOffset((t->can_wrap() ? u - floorf(u) : u) * scale_u, (t->can_wrap() ? v - floorf(v) : v) * scale_v);
}

void SceneRendererPSP::_apply_light(const Draw &p_draw) {
	const MaterialStoragePSP::Material *m = p_draw.material;
	const MaterialStoragePSP::Shader *s = p_draw.shader;
	Instance *instance = p_draw.instance;
	Color albedo = m->albedo * p_draw.color;
	albedo.a *= 1.0f - instance->transparency;
	if (m->metallic > 0.0f && !s->unshaded) {
		// Metal only shows reflections.
		const float diffuse = 1.0f - m->metallic;
		albedo = Color(albedo.r * diffuse, albedo.g * diffuse, albedo.b * diffuse, albedo.a);
		if (s->alpha && _get_draw_probe(p_draw)) {
			albedo.a = 1.0f - (1.0f - albedo.a) / MAX(1.0f - albedo.a * m->metallic, 0.001f); // The reflection covers the rest.
		}
	}
	const bool has_colors = p_draw.surface->has_colors;
	const bool lit = !s->unshaded && instance->lightmap.is_null() && (p_draw.surface->vertex_type & GU_NORMAL_8BIT);

	if (!lit) {
		if (!has_colors) {
			sceGuDisable(GU_LIGHTING);
			sceGuColor(GuContext::pack_color(albedo));
			return;
		}
		// The GE uses vertex colors instead of the material's. To multiply both, the
		// material's is given as ambient light.
		applied_light = 0;
		sceGuEnable(GU_LIGHTING);
		sceGuColorMaterial(GU_AMBIENT);
		sceGuModelColor(0, 0xFFFFFFFF, 0, 0);
		sceGuAmbientColor(0xFFFFFFFF);
		sceGuAmbient(GuContext::pack_color(s->vertex_color || albedo != Color(1, 1, 1, 1) ? albedo : Color(1, 1, 1, 1)));
		for (int i = 0; i < 4; i++) {
			sceGuDisable(GU_LIGHT0 + i);
		}
		return;
	}

	if (instance->light_dirty) {
		_update_probe_light(instance);
	}

	struct LightValue {
		int type;
		Vector3 position;
		Color color; // Linear.
		float range;
		float weight;
	};
	LightValue values[4];
	int count = 0;
	Color total = instance->has_probe_light ? instance->probe_ambient : ambient;
	if (!instance->has_probe_light && !reflecting.is_empty()) {
		const Instance *probe = _find_probe(instance, p_draw.transform.origin);
		const LightStoragePSP::ReflectionProbe *data = probe ? LightStoragePSP::get_singleton()->get_reflection_probe(probe->base) : nullptr;
		if (data && data->ambient_mode == RSE::REFLECTION_PROBE_AMBIENT_ENVIRONMENT) {
			total = probe->reflection->average;
		} else if (data && data->ambient_mode == RSE::REFLECTION_PROBE_AMBIENT_COLOR) {
			total = to_linear(data->ambient_color, data->ambient_energy);
		}
	}
	if (instance->has_probe_light) {
		values[count++] = { GU_DIRECTIONAL, instance->probe_direction, instance->probe_diffuse, 0.0f, 1000.0f };
	}
	// Without lamps and light probes, the light is the same for everything.
	bool common = !has_colors && !s->emission && !instance->has_probe_light && total == ambient;
	if (common && applied_light == instance->layers) {
		const uint32_t base = GuContext::pack_color(albedo);
		sceGuEnable(GU_LIGHTING);
		sceGuModelColor(0xFF000000, base, base, 0);
		sceGuAmbientColor(base);
		return;
	}
	const LightStoragePSP *storage = LightStoragePSP::get_singleton();
	for (const Instance *light_instance : lights) {
		const LightStoragePSP::Light *light = storage->get_light(light_instance->base);
		if (!light || !(light->cull_mask & instance->layers) || light->negative) {
			continue;
		}
		const float energy = light->params[RSE::LIGHT_PARAM_ENERGY];
		LightValue value;
		value.color = to_linear(light->color, energy);
		value.range = 0.0f;
		value.weight = energy;
		if (light->type == RSE::LIGHT_DIRECTIONAL) {
			value.type = GU_DIRECTIONAL;
			value.position = light_instance->transform.basis.get_column(2).normalized();
			value.weight = 100.0f;
		} else {
			value.type = GU_POINTLIGHT; // Spot lights too.
			common = false;
			value.position = light_instance->transform.origin;
			value.range = MAX(light->params[RSE::LIGHT_PARAM_RANGE], 0.001f);
			const float distance = value.position.distance_to(p_draw.transform.origin);
			if (distance > value.range * 1.5f) {
				continue;
			}
			value.weight *= 1.0f - distance / (value.range * 1.5f);
		}
		if (count < 4) {
			values[count++] = value;
		} else {
			int weakest = 0;
			for (int i = 1; i < 4; i++) {
				if (values[i].weight < values[weakest].weight) {
					weakest = i;
				}
			}
			if (values[weakest].weight < value.weight) {
				values[weakest] = value;
			}
		}
	}

	applied_light = common ? instance->layers : 0;
	sceGuEnable(GU_LIGHTING);
	const uint32_t base = has_colors ? 0xFFFFFFFF : GuContext::pack_color(albedo);
	const Color tint = has_colors ? albedo : Color(1, 1, 1, 1);
	const Color ambient_srgb = to_srgb(total);
	Color ambient_color = ambient_srgb * tint;
	ambient_color.a = tint.a;
	sceGuColorMaterial(has_colors ? (GU_AMBIENT | GU_DIFFUSE) : 0);
	Color emission(0, 0, 0, 1);
	if (s->emission) {
		// Like the lights: what it adds to a typical amount of light.
		Color lit = total;
		for (int i = 0; i < count; i++) {
			lit += values[i].color * 0.5f;
		}
		emission = to_srgb(lit + to_linear(m->emission, m->emission_energy)) - to_srgb(lit);
	}
	sceGuModelColor(GuContext::pack_color(emission), base, base, 0);
	sceGuAmbientColor(base);
	sceGuAmbient(GuContext::pack_color(ambient_color));
	for (int i = 0; i < 4; i++) {
		if (i >= count) {
			sceGuDisable(GU_LIGHT0 + i);
			continue;
		}
		const LightValue &value = values[i];
		sceGuEnable(GU_LIGHT0 + i);
		const ScePspFVector3 position = { value.position.x, value.position.y, value.position.z };
		sceGuLight(i, value.type, GU_DIFFUSE, &position);
		// Lights add up in sRGB, so give each one what it adds to the ambient light.
		Color diffuse = (to_srgb(total + value.color) - ambient_srgb) * tint;
		sceGuLightColor(i, GU_DIFFUSE, GuContext::pack_color(diffuse));
		if (value.type == GU_POINTLIGHT) {
			// 1/8 of the light is left at the end of the range.
			sceGuLightAtt(i, 1.0f, 0.0f, 7.0f / (value.range * value.range));
		} else {
			sceGuLightAtt(i, 1.0f, 0.0f, 0.0f);
		}
	}
}

// Decides what of a surface is drawn: skips the parts outside of the screen, and cuts what the GE can't draw.
// It only clips at the near plane: a triangle with a corner outside of its 4096 x 4096 pixels of drawing space
// vanishes as a whole, which happens to everything large that passes the camera.
// Returns false if the surface can be drawn as it is.
bool SceneRendererPSP::_clip(const Draw &p_draw, const Transform3D &p_transform, const void *p_vertices, int p_vertex_type) {
	const MeshStoragePSP::Surface3D &surface = *p_draw.surface;
	if (surface.primitive != GU_TRIANGLES) {
		return false;
	}
	const bool split = !surface.clusters.is_empty();
	{
		// Most things are small and not at the edge. A box around them tells, without calculating the matrix below.
		const Vector3 half = p_draw.aabb->size * 0.5f;
		const Vector3 center = p_transform.xform(p_draw.aabb->position + half);
		float reach[3];
		for (int row = 0; row < 3; row++) {
			const Vector3 &r = p_transform.basis.rows[row];
			reach[row] = Math::abs(r.x) * half.x + Math::abs(r.y) * half.y + Math::abs(r.z) * half.z;
		}
		bool inside = true;
		for (int i = 0; i < 5; i++) {
			const float *p = inside_guard[i];
			const float *r = inside_guard_reach[i];
			if (p[0] * center.x + p[1] * center.y + p[2] * center.z + p[3] < r[0] * reach[0] + r[1] * reach[1] + r[2] * reach[2]) {
				inside = false;
				break;
			}
		}
		if (inside) {
			return false;
		}
	}
	// From the mesh to clip space.
	float m[4][4];
	for (int row = 0; row < 4; row++) {
		const float *v = view_projection[row];
		for (int i = 0; i < 3; i++) {
			m[row][i] = v[0] * p_transform.basis.rows[0][i] + v[1] * p_transform.basis.rows[1][i] + v[2] * p_transform.basis.rows[2][i];
		}
		m[row][3] = v[0] * p_transform.origin.x + v[1] * p_transform.origin.y + v[2] * p_transform.origin.z + v[3];
	}
	static constexpr int PLANES = 5;
	float planes[PLANES][4]; // Positive inside of what the GE can draw.
	float screen[PLANES][4]; // The same for what is visible.
	float planes_reach[PLANES][3]; // How far a box of size 1 reaches towards each.
	float screen_reach[PLANES][3];
	for (int i = 0; i < 4; i++) {
		planes[0][i] = screen[0][i] = m[3][i] + m[2][i];
		planes[1][i] = m[3][i] * guard_x + m[0][i];
		planes[2][i] = m[3][i] * guard_x - m[0][i];
		planes[3][i] = m[3][i] * guard_y + m[1][i];
		planes[4][i] = m[3][i] * guard_y - m[1][i];
		screen[1][i] = m[3][i] + m[0][i];
		screen[2][i] = m[3][i] - m[0][i];
		screen[3][i] = m[3][i] + m[1][i];
		screen[4][i] = m[3][i] - m[1][i];
	}
	for (int i = 0; i < PLANES; i++) {
		for (int k = 0; k < 3; k++) {
			planes_reach[i][k] = Math::abs(planes[i][k]);
			screen_reach[i][k] = Math::abs(screen[i][k]);
		}
	}
	// 1: can be drawn as it is, -1: not on the screen, 0: has to be looked at.
	const auto test = [&](const Vector3 &p_center, const Vector3 &p_half) {
		for (int i = 0; i < PLANES; i++) {
			const float *p = screen[i];
			const float *r = screen_reach[i];
			if (p[0] * p_center.x + p[1] * p_center.y + p[2] * p_center.z + p[3] < -(r[0] * p_half.x + r[1] * p_half.y + r[2] * p_half.z)) {
				return -1;
			}
		}
		for (int i = 0; i < PLANES; i++) {
			const float *p = planes[i];
			const float *r = planes_reach[i];
			if (p[0] * p_center.x + p[1] * p_center.y + p[2] * p_center.z + p[3] < r[0] * p_half.x + r[1] * p_half.y + r[2] * p_half.z) {
				return 0;
			}
		}
		return 1;
	};
	const uint32_t count = surface.indices ? surface.index_count : surface.vertex_count;
	MeshStoragePSP::Cluster whole;
	whole.half = p_draw.aabb->size * 0.5f;
	whole.center = p_draw.aabb->position + whole.half;
	whole.count = count - count % 3;
	if (test(whole.center, whole.half) == 1) {
		return false;
	}

	const int stride = vertex_stride(p_vertex_type);
	const uint8_t *data = (const uint8_t *)p_vertices;
	const auto add_run = [this](uint32_t p_start, uint32_t p_count) {
		if (!clip_runs.is_empty() && clip_runs[clip_runs.size() - 1].start + clip_runs[clip_runs.size() - 1].count == p_start) {
			clip_runs[clip_runs.size() - 1].count += p_count;
		} else {
			clip_runs.push_back({ p_start, p_count });
		}
	};

	struct Vertex {
		float position[3];
		float uv[2];
		float color[4];
		float normal[3];
		float distance;
	};
	static constexpr int FLOATS = 12; // All but the distance.
	static constexpr uint32_t MAX_BYTES = 32 * 1024; // A third of the display list.
	const bool has_uv = p_vertex_type & GU_TEXTURE_32BITF;
	const bool has_color = (p_vertex_type & GU_COLOR_8888) == GU_COLOR_8888;
	const bool has_normal = p_vertex_type & GU_NORMAL_8BIT;

	// Neighboring triangles share corners. Which planes each is outside of: those of the guard band, then those of the screen.
	struct Tested {
		uint32_t corner;
		uint32_t code;
	};
	static constexpr uint32_t TESTED = 64;
	Tested tested[TESTED];
	for (Tested &t : tested) {
		t.corner = UINT32_MAX;
	}

	clip_runs.clear();
	clip_vertices.clear();
	const uint32_t cluster_count = split ? surface.clusters.size() : 1;
	for (uint32_t c = 0; c < cluster_count; c++) {
		const MeshStoragePSP::Cluster &cluster = split ? surface.clusters[c] : whole;
		if (split) {
			const int result = test(cluster.center, cluster.half);
			if (result == -1) {
				continue;
			}
			if (result == 1) {
				add_run(cluster.start, cluster.count);
				continue;
			}
		}
		for (uint32_t i = cluster.start; i < cluster.start + cluster.count; i += 3) {
			uint32_t corners[3];
			uint32_t any = 0;
			uint32_t all = 0xFFFF;
			for (int j = 0; j < 3; j++) {
				const uint32_t corner = surface.indices ? surface.indices[i + j] : i + j;
				corners[j] = corner;
				Tested &known = tested[corner % TESTED];
				if (known.corner != corner) {
					const float *v = (const float *)(data + (corner + 1) * stride - 12);
					const float x = m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2] + m[0][3];
					const float y = m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2] + m[1][3];
					const float z = m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2] + m[2][3];
					const float w = m[3][0] * v[0] + m[3][1] * v[1] + m[3][2] * v[2] + m[3][3];
					const float wide = w * guard_x;
					const float high = w * guard_y;
					known.corner = corner;
					known.code = (z < -w) | (x < -wide) << 1 | (x > wide) << 2 | (y < -high) << 3 | (y > high) << 4 |
							(x < -w) << 5 | (x > w) << 6 | (y < -w) << 7 | (y > w) << 8;
				}
				any |= known.code;
				all &= known.code;
			}
			// With all corners beyond the same edge, nothing of it is on the screen.
			if (all) {
				continue;
			}
			const uint32_t outside = any & ((1 << PLANES) - 1);
			if (!outside) {
				add_run(i, 3);
				continue;
			}

			Vertex buffers[2][3 + PLANES];
			Vertex *polygon = buffers[0];
			Vertex *next = buffers[1];
			int size = 3;
			for (int j = 0; j < 3; j++) {
				const uint8_t *source = data + corners[j] * stride;
				Vertex &v = polygon[j];
				v = Vertex();
				if (has_uv) {
					memcpy(v.uv, source, 8);
					source += 8;
				}
				if (has_color) {
					for (int k = 0; k < 4; k++) {
						v.color[k] = source[k];
					}
					source += 4;
				}
				if (has_normal) {
					for (int k = 0; k < 3; k++) {
						v.normal[k] = ((const int8_t *)source)[k];
					}
					source += 4;
				}
				memcpy(v.position, source, 12);
			}
			for (int j = 0; j < PLANES && size; j++) {
				if (!(outside & (1 << j))) {
					continue;
				}
				const float *p = planes[j];
				for (int k = 0; k < size; k++) {
					const float *v = polygon[k].position;
					polygon[k].distance = p[0] * v[0] + p[1] * v[1] + p[2] * v[2] + p[3];
				}
				int kept = 0;
				for (int k = 0; k < size; k++) {
					const Vertex &a = polygon[k];
					const Vertex &b = polygon[(k + 1) % size];
					if (a.distance >= 0.0f) {
						next[kept++] = a;
					}
					if ((a.distance >= 0.0f) != (b.distance >= 0.0f)) {
						// Always from the inside, so that neighbors get the very same point.
						const Vertex &from = a.distance >= 0.0f ? a : b;
						const Vertex &to = a.distance >= 0.0f ? b : a;
						const float t = from.distance / (from.distance - to.distance);
						Vertex &v = next[kept++];
						for (int f = 0; f < FLOATS; f++) {
							((float *)&v)[f] = ((const float *)&from)[f] + (((const float *)&to)[f] - ((const float *)&from)[f]) * t;
						}
					}
				}
				SWAP(polygon, next);
				size = kept;
			}
			if (size < 3 || clip_vertices.size() + (size - 2) * 3 * stride > MAX_BYTES) {
				continue;
			}
			uint32_t at = clip_vertices.size();
			clip_vertices.resize(at + (size - 2) * 3 * stride);
			uint8_t *out = clip_vertices.ptr() + at;
			for (int j = 1; j + 1 < size; j++) {
				for (const int k : { 0, j, j + 1 }) {
					const Vertex &v = polygon[k];
					if (has_uv) {
						memcpy(out, v.uv, 8);
						out += 8;
					}
					if (has_color) {
						for (int f = 0; f < 4; f++) {
							out[f] = (uint8_t)(v.color[f] + 0.5f);
						}
						out += 4;
					}
					if (has_normal) {
						for (int f = 0; f < 3; f++) {
							((int8_t *)out)[f] = (int8_t)v.normal[f];
						}
						out[3] = 0;
						out += 4;
					}
					memcpy(out, v.position, 12);
					out += 12;
				}
			}
		}
	}
	return true;
}

void SceneRendererPSP::_draw_surface(const MeshStoragePSP::Surface3D &p_surface, const void *p_vertices, int p_vertex_type, bool p_clipped) {
	// A command takes 65535 vertices at most. Only triangle lists can be that long.
	static constexpr uint32_t MAX_COUNT = 65532;
	if (p_clipped) {
		const int stride = vertex_stride(p_vertex_type);
		for (const Run &run : clip_runs) {
			for (uint32_t i = 0; i < run.count; i += MAX_COUNT) {
				const int count = MIN(run.count - i, MAX_COUNT);
				if (p_surface.indices) {
					sceGuDrawArray(GU_TRIANGLES, p_vertex_type | GU_INDEX_16BIT | GU_TRANSFORM_3D, count, p_surface.indices + run.start + i, p_vertices);
				} else {
					sceGuDrawArray(GU_TRIANGLES, p_vertex_type | GU_TRANSFORM_3D, count, nullptr, (const uint8_t *)p_vertices + (run.start + i) * stride);
				}
			}
			gu->count_draw(run.count);
		}
		if (!clip_vertices.is_empty()) {
			void *copy = sceGuGetMemory(clip_vertices.size()); // Uncached, a part of the display list.
			memcpy(copy, clip_vertices.ptr(), clip_vertices.size());
			sceGuDrawArray(GU_TRIANGLES, p_vertex_type | GU_TRANSFORM_3D, clip_vertices.size() / stride, nullptr, copy);
			gu->count_draw(clip_vertices.size() / stride);
		}
		return;
	}
	if (p_surface.indices) {
		for (uint32_t i = 0; i < p_surface.index_count; i += MAX_COUNT) {
			sceGuDrawArray(p_surface.primitive, p_vertex_type | GU_INDEX_16BIT | GU_TRANSFORM_3D, MIN(p_surface.index_count - i, MAX_COUNT), p_surface.indices + i, p_vertices);
		}
		gu->count_draw(p_surface.index_count);
	} else {
		sceGuDrawArray(p_surface.primitive, p_vertex_type | GU_TRANSFORM_3D, p_surface.vertex_count, nullptr, p_vertices);
		gu->count_draw(p_surface.vertex_count);
	}
}

// Multiplies what was drawn with the lightmaps. The GE has a single texture unit.
void SceneRendererPSP::_draw_lightmaps() {
	bool begun = false;
	RID last_lightmap;
	const TextureStoragePSP::Texture *texture = nullptr;
	const GuTexture *applied = nullptr;
	for (const Draw *draw : opaque) {
		const Instance *instance = draw->instance;
		if (instance->lightmap.is_null() || !draw->surface->lightmap_vertices || draw->shader->unshaded || draw->shader->depth_draw_never) {
			continue;
		}
		if (instance->lightmap != last_lightmap) {
			last_lightmap = instance->lightmap;
			texture = nullptr;
			const Instance *lightmap = instances.get_or_null(instance->lightmap);
			const LightStoragePSP::LightmapData *data = lightmap ? LightStoragePSP::get_singleton()->get_lightmap(lightmap->base) : nullptr;
			if (data) {
				if (TextureStoragePSP::get_singleton()->has_pending_lightmaps()) {
					TextureStoragePSP::get_singleton()->finish_lightmap(data->texture);
				}
				texture = TextureStoragePSP::get_singleton()->get_texture(data->texture);
			}
		}
		if (!texture || instance->lightmap_slice < 0 || instance->lightmap_slice >= (int)texture->layers.size()) {
			continue;
		}
		const GuTexture &layer = texture->layers[instance->lightmap_slice];
		if (!layer.data) {
			continue;
		}
		// The same cuts as before, or the depths would differ.
		const int vertex_type = GU_TEXTURE_32BITF | GU_VERTEX_32BITF;
		const bool clipped = _clip(*draw, draw->transform, draw->surface->lightmap_vertices, vertex_type);
		if (gu->reserve_list(clipped ? _get_clip_list_size() : 0)) {
			_begin_state();
			begun = false;
		}
		if (!begun) {
			begun = true;
			applied = nullptr;
			applied_material = nullptr;
			applied_texture = nullptr;
			sceGuDisable(GU_LIGHTING);
			sceGuDisable(GU_ALPHA_TEST);
			sceGuColor(0xFFFFFFFF);
			sceGuEnable(GU_TEXTURE_2D);
			sceGuEnable(GU_BLEND);
			sceGuBlendFunc(GU_ADD, GU_DST_COLOR, GU_SRC_COLOR, 0, 0); // 2 * source * destination.
			sceGuDepthFunc(GU_EQUAL);
			sceGuDepthMask(GU_TRUE);
			sceGuTexFilter(GU_LINEAR, GU_LINEAR);
			_set_fog(2);
		}
		if (applied != &layer) {
			applied = &layer;
			gu->send_texture(&layer);
			sceGuTexWrap(GU_CLAMP, GU_CLAMP);
		}
		const float scale_u = (float)layer.content_w / (1 << layer.log2_w);
		const float scale_v = (float)layer.content_h / (1 << layer.log2_h);
		const Rect2 &rect = instance->lightmap_rect;
		sceGuTexScale(rect.size.x * scale_u, rect.size.y * scale_v);
		sceGuTexOffset(rect.position.x * scale_u, rect.position.y * scale_v);
		if (draw->shader->cull == RSE::CULL_MODE_DISABLED) {
			sceGuDisable(GU_CULL_FACE);
		} else {
			sceGuEnable(GU_CULL_FACE);
			sceGuFrontFace((draw->shader->cull == RSE::CULL_MODE_FRONT) != instance->mirrored ? GU_CCW : GU_CW);
		}
		_set_model_matrix(draw->transform);
		_draw_surface(*draw->surface, draw->surface->lightmap_vertices, vertex_type, clipped);
	}
}

// Returns the color behind everything.
Color SceneRendererPSP::_setup_environment(RID p_environment, bool &r_has_background) {
	Color result;
	ambient = Color(0, 0, 0);
	fog_enabled = false;
	if (environments.is_environment(p_environment)) {
		const RSE::EnvironmentBG background = environments.environment_get_background(p_environment);
		const Color bg_color = to_srgb(to_linear(environments.environment_get_bg_color(p_environment), environments.environment_get_bg_energy_multiplier(p_environment)));
		if (background == RSE::ENV_BG_COLOR) {
			r_has_background = true;
			result = bg_color;
		}
		const RSE::EnvironmentAmbientSource source = environments.environment_get_ambient_source(p_environment);
		const float energy = environments.environment_get_ambient_light_energy(p_environment);
		if (source == RSE::ENV_AMBIENT_SOURCE_BG && background == RSE::ENV_BG_COLOR) {
			ambient = to_linear(bg_color, energy);
		} else if (source != RSE::ENV_AMBIENT_SOURCE_DISABLED) {
			ambient = to_linear(environments.environment_get_ambient_light(p_environment), energy);
		}
		if (environments.environment_get_fog_enabled(p_environment)) {
			fog_enabled = true;
			fog_color = GuContext::pack_color(to_srgb(to_linear(environments.environment_get_fog_light_color(p_environment), environments.environment_get_fog_light_energy(p_environment)))) & 0xFFFFFF;
			if (environments.environment_get_fog_mode(p_environment) == RSE::ENV_FOG_MODE_DEPTH) {
				fog_begin = environments.environment_get_fog_depth_begin(p_environment);
				fog_end = environments.environment_get_fog_depth_end(p_environment);
			} else {
				// The GE's fog is linear. Same slope at the start as the exponential one.
				fog_begin = 0.0f;
				fog_end = 1.5f / MAX(environments.environment_get_fog_density(p_environment), 0.0001f);
			}
			if (fog_end <= fog_begin) {
				fog_end = fog_begin + 0.01f;
			}
		}
	}
	return result;
}

// Draws what the camera sees.
void SceneRendererPSP::_render(const Scenario *p_scenario, Size2i p_size) {
	// Camera.
	const float aspect = (float)p_size.x / p_size.y;
	switch (camera->type) {
		case Camera::PERSPECTIVE:
			projection.set_perspective(camera->fov, aspect, camera->z_near, camera->z_far, !camera->vertical_aspect);
			break;
		case Camera::ORTHOGONAL:
			projection.set_orthogonal(camera->size, aspect, camera->z_near, camera->z_far, !camera->vertical_aspect);
			break;
		case Camera::FRUSTUM:
			projection.set_frustum(camera->size, aspect, camera->offset, camera->z_near, camera->z_far, !camera->vertical_aspect);
			break;
	}
	view = camera->transform.affine_inverse();
	// The screen is in the middle of the drawing space, a viewport somewhere on the screen. With some distance to the edge.
	guard_x = MAX((2048 - 480 / 2) * 0.9f / (p_size.x * 0.5f), 1.0f);
	guard_y = MAX((2048 - 272 / 2) * 0.9f / (p_size.y * 0.5f), 1.0f);
	for (int i = 0; i < 4; i++) {
		float rows[4];
		for (int row = 0; row < 4; row++) {
			rows[row] = i == 3 ? projection.columns[3][row] : 0.0f;
			for (int k = 0; k < 3; k++) {
				rows[row] += projection.columns[k][row] * (i == 3 ? view.origin[k] : view.basis.rows[k][i]);
			}
		}
		for (int row = 0; row < 4; row++) {
			view_projection[row][i] = rows[row];
		}
		inside_guard[0][i] = rows[3] + rows[2];
		for (int axis = 0; axis < 2; axis++) {
			const float guard = rows[3] * (axis ? guard_y : guard_x);
			inside_guard[1 + axis * 2][i] = guard + rows[axis];
			inside_guard[2 + axis * 2][i] = guard - rows[axis];
		}
	}
	for (int i = 0; i < 5; i++) {
		for (int k = 0; k < 3; k++) {
			inside_guard_reach[i][k] = Math::abs(inside_guard[i][k]);
		}
	}
	const Vector<Plane> planes = projection.get_projection_planes(camera->transform);
	for (int i = 0; i < 6; i++) {
		frustum[i] = planes[i];
	}

	// Collect.
	draws.clear();
	opaque.clear();
	transparent.clear();
	lights.clear();
	lightmaps.clear();
	reflecting.clear();
	for (Instance *instance : p_scenario->instances) {
		if (instance->visible) {
			if (instance->base_type == RSE::INSTANCE_LIGHT) {
				lights.push_back(instance);
			} else if (instance->base_type == RSE::INSTANCE_LIGHTMAP) {
				lightmaps.push_back(instance);
			} else if (instance->reflection && instance->reflection->ready) {
				reflecting.push_back(instance);
			}
		}
	}
	MeshStoragePSP *meshes = MeshStoragePSP::get_singleton();
	for (Instance *instance : p_scenario->instances) {
		if (!instance->visible || !(instance->layers & camera->cull_mask) || instance->transparency >= 1.0f) {
			continue;
		}
		if (instance->base_type != RSE::INSTANCE_MESH && instance->base_type != RSE::INSTANCE_MULTIMESH) {
			continue;
		}
		if (instance->range_begin > 0.0f || instance->range_end > 0.0f) {
			const float distance = instance->transform.origin.distance_to(camera->transform.origin);
			if (distance < instance->range_begin || (instance->range_end > 0.0f && distance > instance->range_end)) {
				continue;
			}
		}
		if (instance->base_type == RSE::INSTANCE_MESH) {
			const MeshStoragePSP::Geometry *geometry = meshes->get_geometry(instance->base);
			if (geometry && _is_visible(instance->transform, instance->custom_aabb.has_volume() ? instance->custom_aabb : geometry->aabb)) {
				_add_draws(instance, geometry, instance->transform, Color(1, 1, 1, 1));
			}
			continue;
		}
		const MeshStoragePSP::MultiMesh *mm = meshes->get_multimesh(instance->base);
		const MeshStoragePSP::Geometry *geometry = mm && mm->format == RSE::MULTIMESH_TRANSFORM_3D ? meshes->get_geometry(mm->mesh) : nullptr;
		if (!geometry) {
			continue;
		}
		const int count = mm->visible_instances >= 0 ? MIN(mm->visible_instances, mm->instances) : mm->instances;
		for (int i = 0; i < count; i++) {
			const float *d = mm->buffer.ptr() + i * mm->stride;
			Transform3D transform;
			for (int row = 0; row < 3; row++) {
				transform.basis.rows[row] = Vector3(d[row * 4 + 0], d[row * 4 + 1], d[row * 4 + 2]);
				transform.origin[row] = d[row * 4 + 3];
			}
			transform = instance->transform * transform;
			if (!_is_visible(transform, geometry->aabb)) {
				continue;
			}
			const float *c = d + mm->color_offset;
			_add_draws(instance, geometry, transform, mm->use_colors ? Color(c[0], c[1], c[2], c[3]) : Color(1, 1, 1, 1));
		}
	}
	for (Draw &draw : draws) {
		if (draw.shader->alpha || draw.instance->transparency > 0.0f) {
			transparent.push_back(&draw);
		} else {
			opaque.push_back(&draw);
		}
	}
	opaque.sort_custom<SortOpaque>();
	transparent.sort_custom<SortTransparent>();

	// Draw.
	_begin_state();
	for (const Draw *draw : opaque) {
		_draw(*draw);
	}
	_draw_lightmaps();
	if (!rendering_probe) {
		for (const Draw *draw : opaque) {
			_draw_reflection(*draw, false);
		}
	}
	applied_material = nullptr; // A faded instance may share its material with an opaque one.
	for (const Draw *draw : transparent) {
		_draw(*draw);
		if (!rendering_probe) {
			_draw_reflection(*draw, true);
		}
	}
}
```

## 14. Reflections: `scene_reflections_psp.cpp`

Complete.

```cpp
#include "scene_renderer_psp.h"

#ifndef _3D_DISABLED

#include "light_storage_psp.h"
#include "rasterizer_psp.h"

#include <malloc.h>
#include <pspgu.h>
#include <vramalloc.h>

// Reflection probes. The GE has no cube maps and no shaders, so the CPU finds out what each corner of a
// reflecting triangle mirrors, and the GE draws that over the surface.

static constexpr int FACE_SIZE = 128;
// Right, up and back of a camera for each face.
static const Vector3 face_axes[6][3] = {
	{ Vector3(0, 0, 1), Vector3(0, 1, 0), Vector3(-1, 0, 0) }, // +X
	{ Vector3(0, 0, -1), Vector3(0, 1, 0), Vector3(1, 0, 0) }, // -X
	{ Vector3(1, 0, 0), Vector3(0, 0, 1), Vector3(0, -1, 0) }, // +Y
	{ Vector3(1, 0, 0), Vector3(0, 0, -1), Vector3(0, 1, 0) }, // -Y
	{ Vector3(-1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, -1) }, // +Z
	{ Vector3(1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, 1) }, // -Z
};

static float to_linear(float p_srgb) {
	return p_srgb < 0.04045f ? p_srgb / 12.92f : powf((p_srgb + 0.055f) / 1.055f, 2.4f);
}

// The library's is a call, and checks for errors.
static _FORCE_INLINE_ float fast_sqrt(float p_value) {
	float result;
	__asm__("sqrt.s %0, %1" : "=f"(result) : "f"(p_value));
	return result;
}

// Textures are stored in blocks of 16 bytes by 8 lines, which the GE reads much faster.
static _FORCE_INLINE_ uint16_t *texel(const GuTexture &p_texture, int p_x, int p_y) {
	const int row = (p_y >> 3) << (p_texture.log2_w + 4);
	return (uint16_t *)(p_texture.data + row + ((p_x >> 3) << 7) + ((p_y & 7) << 4)) + (p_x & 7);
}

void SceneRendererPSP::_update_probe_instance(Instance *p_instance) {
	_free_reflection(p_instance);
	if (p_instance->base_type != RSE::INSTANCE_REFLECTION_PROBE) {
		return;
	}
	Reflection *reflection = memnew(Reflection);
	uint32_t bytes = 0;
	for (int i = 0; i < Reflection::LEVELS; i++) {
		bytes += 2 << ((Reflection::LOG2_SIZE - i) * 2);
	}
	reflection->memory = (uint8_t *)GuContext::get_singleton()->allocate(bytes);
	if (!reflection->memory) {
		memdelete(reflection);
		ERR_FAIL_MSG("Not enough memory for a reflection probe.");
	}
	uint8_t *data = reflection->memory;
	for (int i = 0; i < Reflection::LEVELS; i++) {
		GuTexture &level = reflection->levels[i];
		const int log2_size = Reflection::LOG2_SIZE - i;
		level.data = data;
		level.psm = GU_PSM_5650;
		level.log2_w = level.log2_h = log2_size;
		level.stride = level.content_w = level.content_h = 1 << log2_size;
		level.swizzled = true;
		data += 2 << (log2_size * 2);
	}
	p_instance->reflection = reflection;
	probes.push_back(p_instance);
}

void SceneRendererPSP::_free_reflection(Instance *p_instance) {
	if (!p_instance->reflection) {
		return;
	}
	if (face_probe == p_instance) {
		face_probe = nullptr;
	}
	probes.erase(p_instance);
	GuContext::get_singleton()->free_deferred(p_instance->reflection->memory);
	memdelete(p_instance->reflection);
	p_instance->reflection = nullptr;
}

// Called once per frame, before the viewports. Draws one side of one probe, and reads the one of the last
// frame, which the GE has finished by now. So nothing ever waits.
void SceneRendererPSP::render_probes() {
	_read_face();

	Instance *next = nullptr;
	const LightStoragePSP *storage = LightStoragePSP::get_singleton();
	for (uint32_t i = 0; i < probes.size(); i++) {
		Instance *probe = probes[i];
		Reflection *reflection = probe->reflection;
		const LightStoragePSP::ReflectionProbe *data = storage->get_reflection_probe(probe->base);
		if (!data || !probe->scenario || !probe->visible) {
			continue;
		}
		if (reflection->version != data->version) {
			reflection->version = data->version;
			reflection->next_face = 0;
		}
		if (reflection->next_face > 5 && data->update_mode == RSE::REFLECTION_PROBE_UPDATE_ALWAYS) {
			reflection->next_face = 0;
			if (next) {
				continue;
			}
			// Takes turns with the others.
			probes.remove_at(i);
			probes.push_back(probe);
			next = probe;
			break;
		}
		if (reflection->next_face < 6 && (!next || (next->reflection->ready && !reflection->ready))) {
			next = probe;
		}
	}
	if (next) {
		_render_face(next);
	} else if (face_memory) {
		vfree(face_memory);
		face_memory = nullptr;
	}
}

void SceneRendererPSP::_render_face(Instance *p_probe) {
	gu = GuContext::get_singleton();
	if (!gu->is_in_frame()) {
		return;
	}
	if (!face_memory) {
		face_memory = vramalloc(FACE_SIZE * FACE_SIZE * 2);
		if (!face_memory) {
			p_probe->reflection->next_face = 6;
			ERR_FAIL_MSG("Not enough video memory to update a reflection probe.");
		}
		face_target = GuTarget();
		face_target.vram_offset = (uint32_t)vGuPointer(face_memory);
		face_target.stride = face_target.width = face_target.height = FACE_SIZE;
		face_target.psm = GU_PSM_5650;
	}
	const LightStoragePSP::ReflectionProbe *data = LightStoragePSP::get_singleton()->get_reflection_probe(p_probe->base);
	const Scenario *scenario = p_probe->scenario;
	Camera view_from;
	view_from.fov = 90.0f;
	view_from.z_near = 0.1f;
	view_from.z_far = MAX(data->max_distance, data->size.length());
	view_from.cull_mask = data->cull_mask;
	view_from.transform.origin = p_probe->transform.xform(data->origin_offset);
	const Basis rotation = p_probe->transform.basis.orthonormalized();
	const Vector3 *axes = face_axes[p_probe->reflection->next_face];
	for (int i = 0; i < 3; i++) {
		view_from.transform.basis.set_column(i, rotation.xform(axes[i]));
	}
	camera = &view_from;

	bool has_background = false;
	Color background = _setup_environment(scenario->environment.is_valid() ? scenario->environment : scenario->fallback_environment, has_background);
	gu->set_target(face_target);
	gu->clear(data->interior ? Color() : background);
	if (gu->begin_3d(Rect2i(0, 0, FACE_SIZE, FACE_SIZE))) {
		rendering_probe = true;
		_render(scenario, Size2i(FACE_SIZE, FACE_SIZE));
		rendering_probe = false;
		gu->end_3d();
		face_probe = p_probe;
	}
	camera = nullptr;
}

// Copies the part of the sphere map that shows the face.
void SceneRendererPSP::_read_face() {
	if (!face_probe) {
		return;
	}
	Reflection *reflection = face_probe->reflection;
	const LightStoragePSP::ReflectionProbe *data = LightStoragePSP::get_singleton()->get_reflection_probe(face_probe->base);
	const bool smooth = !data || data->update_mode == RSE::REFLECTION_PROBE_UPDATE_ONCE;
	face_probe = nullptr;
	if (reflection->next_face > 5) {
		return;
	}
	const Vector3 *axes = face_axes[reflection->next_face];
	const uint16_t *face = (const uint16_t *)(0x44000000 + face_target.vram_offset); // Uncached.
	const GuTexture &map = reflection->levels[0];
	const int size = map.stride;
	for (int y = 0; y < size; y++) {
		for (int x = 0; x < size; x++) {
			float s = (x + 0.5f) * 2.0f / size - 1.0f;
			float t = (y + 0.5f) * 2.0f / size - 1.0f;
			float r2 = s * s + t * t;
			if (r2 > 0.998f) {
				const float scale = sqrtf(0.998f / r2);
				s *= scale;
				t *= scale;
				r2 = 0.998f;
			}
			const float n = sqrtf(1.0f - r2);
			const Vector3 direction(2.0f * s * n, 2.0f * n * n - 1.0f, 2.0f * t * n);
			const float depth = -direction.dot(axes[2]);
			if (depth < 0.577f) {
				continue; // Always smaller than another side's.
			}
			const float px = direction.dot(axes[0]) / depth;
			const float py = direction.dot(axes[1]) / depth;
			if (px < -1.0f || px > 1.0f || py < -1.0f || py > 1.0f) {
				continue;
			}
			const int fx = MIN((int)((px * 0.5f + 0.5f) * FACE_SIZE), FACE_SIZE - 1);
			const int fy = MIN((int)((0.5f - py * 0.5f) * FACE_SIZE), FACE_SIZE - 1);
			*texel(map, x, y) = face[fy * FACE_SIZE + fx];
		}
	}
	reflection->next_face++;
	if (reflection->next_face == 6) {
		_blur_reflection(reflection, smooth);
		reflection->ready = true;
	}
	GuContext::get_singleton()->write_back(reflection->memory, reflection->levels[Reflection::LEVELS - 1].data - reflection->memory + 128);
}

void SceneRendererPSP::_blur_reflection(Reflection *p_reflection, bool p_smooth) {
	if (p_smooth) {
		// Without this, edges look like stairs. In place: the left and upper pixels are already smooth.
		const GuTexture &map = p_reflection->levels[0];
		for (int y = 1; y < map.stride; y++) {
			for (int x = 1; x < map.stride; x++) {
				uint16_t *t = texel(map, x, y);
				const uint32_t a = *t, b = *texel(map, x - 1, y), c = *texel(map, x, y - 1);
				const uint32_t red_blue = ((a & 0xF81F) * 2 + (b & 0xF81F) + (c & 0xF81F)) >> 2 & 0xF81F;
				const uint32_t green = ((a & 0x7E0) * 2 + (b & 0x7E0) + (c & 0x7E0)) >> 2 & 0x7E0;
				*t = red_blue | green;
			}
		}
	}
	for (int level = 1; level < Reflection::LEVELS; level++) {
		const GuTexture &from = p_reflection->levels[level - 1];
		const GuTexture &to = p_reflection->levels[level];
		const int size = to.stride;
		const int last = from.stride - 1;
		for (int y = 0; y < size; y++) {
			for (int x = 0; x < size; x++) {
				// 4 x 4 pixels, the inner ones count three times as much in each direction.
				static const int weights[4] = { 1, 3, 3, 1 };
				int r = 0, g = 0, b = 0;
				for (int j = 0; j < 4; j++) {
					for (int i = 0; i < 4; i++) {
						const int c = *texel(from, CLAMP(x * 2 + i - 1, 0, last), CLAMP(y * 2 + j - 1, 0, last));
						const int weight = weights[i] * weights[j];
						r += (c & 31) * weight;
						g += ((c >> 5) & 63) * weight;
						b += (c >> 11) * weight;
					}
				}
				*texel(to, x, y) = ((r + 32) >> 6) | (((g + 32) >> 6) << 5) | (((b + 32) >> 6) << 11);
			}
		}
	}
	const GuTexture &smallest = p_reflection->levels[Reflection::LEVELS - 1];
	Color sum(0, 0, 0);
	for (int y = 0; y < smallest.stride; y++) {
		for (int x = 0; x < smallest.stride; x++) {
			const int c = *texel(smallest, x, y);
			sum += Color(to_linear((c & 31) / 31.0f), to_linear(((c >> 5) & 63) / 63.0f), to_linear((c >> 11) / 31.0f), 0.0f);
		}
	}
	p_reflection->average = sum / (smallest.stride * smallest.stride);
	p_reflection->average.a = 1.0f;
}

// The smallest one around a point.
const SceneRendererPSP::Instance *SceneRendererPSP::_find_probe(const Instance *p_instance, const Vector3 &p_point) const {
	const LightStoragePSP *storage = LightStoragePSP::get_singleton();
	const Instance *best = nullptr;
	float best_volume = 0.0f;
	for (const Instance *probe : reflecting) {
		const LightStoragePSP::ReflectionProbe *data = storage->get_reflection_probe(probe->base);
		if (!data || !(data->reflection_mask & p_instance->layers)) {
			continue;
		}
		const Vector3 local = probe->transform.xform_inv(p_point).abs();
		const float volume = data->size.x * data->size.y * data->size.z;
		if (local.x * 2.0f <= data->size.x && local.y * 2.0f <= data->size.y && local.z * 2.0f <= data->size.z && (!best || volume < best_volume)) {
			best = probe;
			best_volume = volume;
		}
	}
	return best;
}

bool SceneRendererPSP::_is_reflecting(const Draw &p_draw) {
	const MaterialStoragePSP::Material *m = p_draw.material;
	const MaterialStoragePSP::Shader *s = p_draw.shader;
	// Weak and blurred reflections are not worth the time.
	if (m->metallic < 0.05f && (m->roughness > 0.6f || m->specular < 0.01f)) {
		return false;
	}
	return !s->unshaded && !s->billboard && !s->alpha_scissor && s->blend == GuContext::BLEND_MIX && (p_draw.surface->vertex_type & GU_NORMAL_8BIT);
}

const SceneRendererPSP::Instance *SceneRendererPSP::_get_draw_probe(const Draw &p_draw) const {
	if (rendering_probe || reflecting.is_empty() || !_is_reflecting(p_draw)) {
		return nullptr;
	}
	return _find_probe(p_draw.instance, p_draw.transform.xform(p_draw.aabb->get_center()));
}

void SceneRendererPSP::_draw_reflection(const Draw &p_draw, bool p_transparent) {
	const Instance *probe = _get_draw_probe(p_draw);
	if (!probe || (!p_transparent && p_draw.shader->depth_draw_never)) {
		return;
	}
	const MaterialStoragePSP::Material *m = p_draw.material;
	const MaterialStoragePSP::Shader *s = p_draw.shader;
	const MeshStoragePSP::Surface3D &surface = *p_draw.surface;
	const Instance *instance = p_draw.instance;
	const Transform3D &transform = p_draw.transform;
	const LightStoragePSP::ReflectionProbe *data = LightStoragePSP::get_singleton()->get_reflection_probe(probe->base);

	bool restarted;
	GuVertex *vertices = gu->allocate_vertices(surface.vertex_count, restarted);
	GuVertex *large = nullptr;
	if (!vertices) {
		vertices = large = (GuVertex *)gu->allocate(surface.vertex_count * sizeof(GuVertex));
	}
	if (restarted) {
		_begin_state();
	}
	if (!vertices) {
		return;
	}

	// Everything in the space of the probe.
	const Transform3D to_probe = Transform3D(probe->transform.basis.orthonormalized(), probe->transform.origin).affine_inverse() * transform;
	const Basis normal_basis = to_probe.basis.inverse().transposed();
	const Vector3 eye = Transform3D(probe->transform.basis.orthonormalized(), probe->transform.origin).xform_inv(camera->transform.origin);
	const Vector3 forward = probe->transform.basis.orthonormalized().xform_inv(-camera->transform.basis.get_column(2));
	const bool orthogonal = camera->type == Camera::ORTHOGONAL;
	const Vector3 half = data->size * 0.5f;

	const Color albedo = (m->albedo * p_draw.color).clamp();
	// What is below a transparent surface is covered once, by the surface and the reflection together.
	const float opacity = CLAMP(data->intensity, 0.0f, 1.0f) * (p_transparent ? albedo.a * (1.0f - instance->transparency) : 1.0f);
	const float f0 = Math::lerp(0.16f * m->specular * m->specular, 1.0f, m->metallic);
	const float smoothness = (1.0f - m->roughness) * (1.0f - f0);

	const int stride = 12 + ((surface.vertex_type & GU_TEXTURE_32BITF) ? 8 : 0) + (surface.has_colors ? 4 : 0) + 4;
	const uint8_t *source = (const uint8_t *)surface.vertices + stride - 16;
	// Plain floats: this is the only part of a frame that runs for every vertex, and calls would cost more than the math.
	float position_matrix[3][4];
	float normal_matrix[3][3];
	for (int row = 0; row < 3; row++) {
		for (int column = 0; column < 3; column++) {
			position_matrix[row][column] = to_probe.basis.rows[row][column];
			normal_matrix[row][column] = normal_basis.rows[row][column];
		}
		position_matrix[row][3] = to_probe.origin[row];
	}
	const float eye_position[3] = { eye.x, eye.y, eye.z };
	const float forward_direction[3] = { forward.x, forward.y, forward.z };
	const float walls[3] = { half.x, half.y, half.z };
	const float offset[3] = { data->origin_offset.x, data->origin_offset.y, data->origin_offset.z };
	const bool box_projection = data->box_projection;
	const float metallic = m->metallic;
	const float color_255[3] = { (albedo.r - 1.0f) * 255.0f, (albedo.g - 1.0f) * 255.0f, (albedo.b - 1.0f) * 255.0f };
	for (uint32_t i = 0; i < surface.vertex_count; i++, source += stride) {
		const int8_t *packed = (const int8_t *)source;
		const float *position = (const float *)(source + 4);
		float at[3], normal[3], look[3];
		for (int axis = 0; axis < 3; axis++) {
			const float *p = position_matrix[axis];
			at[axis] = p[0] * position[0] + p[1] * position[1] + p[2] * position[2] + p[3];
			const float *n = normal_matrix[axis];
			normal[axis] = n[0] * packed[0] + n[1] * packed[1] + n[2] * packed[2];
			look[axis] = orthogonal ? forward_direction[axis] : at[axis] - eye_position[axis];
		}
		const float look_scale = 1.0f / fast_sqrt(look[0] * look[0] + look[1] * look[1] + look[2] * look[2] + 1e-12f);
		const float normal_scale = 1.0f / fast_sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2] + 1e-12f);
		const float facing = (look[0] * normal[0] + look[1] * normal[1] + look[2] * normal[2]) * look_scale * normal_scale;
		float mirrored[3];
		for (int axis = 0; axis < 3; axis++) {
			mirrored[axis] = look[axis] * look_scale - normal[axis] * (2.0f * facing * normal_scale);
		}
		if (box_projection) {
			// Where the reflection hits the walls of the box.
			float distance = 1e20f;
			for (int axis = 0; axis < 3; axis++) {
				const float d = mirrored[axis];
				if (d > 0.0001f || d < -0.0001f) {
					const float hit = ((d > 0.0f ? walls[axis] : -walls[axis]) - at[axis]) / d;
					distance = hit < distance ? hit : distance;
				}
			}
			distance = distance > 0.0f ? distance : 0.0f;
			float length = 1e-12f;
			for (int axis = 0; axis < 3; axis++) {
				mirrored[axis] = at[axis] + mirrored[axis] * distance - offset[axis];
				length += mirrored[axis] * mirrored[axis];
			}
			length = 1.0f / fast_sqrt(length);
			mirrored[0] *= length;
			mirrored[1] *= length;
			mirrored[2] *= length;
		}
		const float down = 1.0f + mirrored[1];
		const float scale = 0.5f / fast_sqrt(2.0f * (down > 0.0005f ? down : 0.0005f));
		GuVertex &v = vertices[i];
		v.u = mirrored[0] * scale + 0.5f;
		v.v = mirrored[2] * scale + 0.5f;

		// Surfaces reflect more at a flat angle.
		float away = 1.0f - (facing < 0.0f ? -facing : facing);
		away = away > 0.0f ? away : 0.0f;
		const float away2 = away * away;
		const float fresnel = away2 * away2 * away * smoothness;
		const float amount = f0 + fresnel;
		const float tint = metallic * (1.0f - fresnel);
		// The GE blends in sRGB, where little light is more than its share.
		const float glossy = (amount + fast_sqrt(amount)) * 0.5f;
		const float alpha = (glossy + (amount - glossy) * metallic) * opacity;
		// All of these are between 0 and 255, as long as the albedo is between 0 and 1.
		v.color = (uint32_t)(255.5f + color_255[0] * tint) | (uint32_t)(255.5f + color_255[1] * tint) << 8 | (uint32_t)(255.5f + color_255[2] * tint) << 16 | (uint32_t)((alpha < 1.0f ? alpha : 1.0f) * 255.0f + 0.5f) << 24;
		v.x = position[0];
		v.y = position[1];
		v.z = position[2];
	}
	gu->write_back(vertices, surface.vertex_count * sizeof(GuVertex));

	const int vertex_type = GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF;
	const bool clipped = _clip(p_draw, transform, vertices, vertex_type);
	if (gu->reserve_list(clipped ? _get_clip_list_size() : 0)) {
		_begin_state();
	}
	applied_material = nullptr;
	applied_texture = nullptr;
	sceGuDisable(GU_LIGHTING);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuEnable(GU_BLEND);
	gu->send_blend(GuContext::BLEND_MIX);
	sceGuDepthMask(GU_TRUE);
	sceGuDepthFunc(p_transparent ? (s->no_depth_test ? GU_ALWAYS : GU_LEQUAL) : GU_EQUAL);
	_set_fog(s->no_fog ? 0 : 1);
	sceGuEnable(GU_TEXTURE_2D);
	gu->send_texture(&probe->reflection->levels[CLAMP((int)(m->roughness * 5.0f + 0.25f), 0, Reflection::LEVELS - 1)]);
	sceGuTexWrap(GU_CLAMP, GU_CLAMP);
	sceGuTexFilter(GU_LINEAR, GU_LINEAR);
	sceGuTexScale(1.0f, 1.0f);
	sceGuTexOffset(0.0f, 0.0f);
	if (s->cull == RSE::CULL_MODE_DISABLED) {
		sceGuDisable(GU_CULL_FACE);
	} else {
		sceGuEnable(GU_CULL_FACE);
		sceGuFrontFace((s->cull == RSE::CULL_MODE_FRONT) != instance->mirrored ? GU_CCW : GU_CW);
	}
	_set_model_matrix(transform);
	_draw_surface(surface, vertices, vertex_type, clipped);
	if (large) {
		gu->free_deferred(large); // After the frame.
	}
}

#endif // _3D_DISABLED
```

## 15. Packaging: `package.py`

Complete. Works without the toolchain.

```python
#!/usr/bin/env python3
"""Turn a Godot project into a folder that runs on the PSP.

Needs a PSP export template (scons platform=psp, see README.md) and a desktop editor of the
same Godot version, which imports the assets and writes the PCK. The PSP toolchain is not
needed here.

    python platform/psp/package.py path/to/project path/to/godot_editor

creates path/to/project/build/psp/<name>/ with EBOOT.PBP and EBOOT.pck. Copy that folder to
/PSP/GAME/ on the Memory Stick.
"""

import argparse
import re
import struct
import subprocess
import sys
from pathlib import Path

PRESET = """
[preset.{index}]

name="PSP"
platform="Linux"
runnable=false
dedicated_server=false
custom_features="psp"
export_filter="all_resources"
include_filter=""
exclude_filter="build/*"
export_path=""
script_export_mode=1

[preset.{index}.options]

binary_format/embed_pck=false
texture_format/s3tc_bptc=true
texture_format/etc2_astc=false
binary_format/architecture="x86_64"
"""

def ensure_preset(project: Path) -> None:
    presets = project / "export_presets.cfg"
    text = presets.read_text(encoding="utf-8") if presets.exists() else ""
    if re.search(r'^name="PSP"$', text, re.MULTILINE):
        return
    used = [int(i) for i in re.findall(r"^\[preset\.(\d+)\]$", text, re.MULTILINE)]
    with presets.open("a", encoding="utf-8") as f:
        f.write(PRESET.format(index=max(used, default=-1) + 1))
    print(f'Added an export preset named "PSP" to {presets}')

def make_sfo(title: str) -> bytes:
    def text(value: str, size: int):
        # Cut at a whole character: the XMB shows nothing if the UTF-8 is broken.
        data = value.encode("utf-8")[: size - 1].decode("utf-8", "ignore").encode("utf-8") + b"\0"
        return (0x0204, len(data), size, data.ljust(size, b"\0"))

    def number(value: int):
        return (0x0404, 4, 4, struct.pack("<I", value))

    entries = {  # Keys must be sorted.
        "BOOTABLE": number(1),
        "CATEGORY": text("MG", 4),
        "DISC_ID": text("UCJS10041", 16),
        "DISC_VERSION": text("1.00", 8),
        "MEMSIZE": number(1),  # All 52 MiB of a PSP-2000 or later. A PSP-1000 ignores it.
        "PARENTAL_LEVEL": number(1),
        "PSP_SYSTEM_VER": text("1.00", 8),
        "REGION": number(0x8000),
        "TITLE": text(title, 128),
    }
    keys = b""
    data = b""
    index = b""
    for key, (kind, length, size, value) in entries.items():
        index += struct.pack("<HHIII", len(keys), kind, length, size, len(data))
        keys += key.encode() + b"\0"
        data += value
    keys = keys.ljust((len(keys) + 3) & ~3, b"\0")
    key_offset = 20 + len(index)
    header = struct.pack("<4sIIII", b"\0PSF", 0x0101, key_offset, key_offset + len(keys), len(entries))
    return header + index + keys + data

def read_program(eboot: Path) -> bytes:
    """DATA.PSP, the program inside an EBOOT.PBP."""
    pbp = eboot.read_bytes()
    if pbp[:4] != b"\0PBP":
        sys.exit(f"{eboot} is not an EBOOT.PBP")
    offsets = struct.unpack_from("<8I", pbp, 8)
    return pbp[offsets[6] : offsets[7]]

def write_pbp(path: Path, sections: list) -> None:
    offset = 40
    offsets = []
    body = b""
    for section in sections:
        offsets.append(offset + len(body))
        body += section
    path.write_bytes(struct.pack("<4sI8I", b"\0PBP", 0x00010000, *offsets) + body)

def png(path, size) -> bytes:
    if not path:
        return b""
    data = Path(path).read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        sys.exit(f"{path} is not a PNG")
    actual = struct.unpack_from(">II", data, 16)
    if actual != size:
        sys.exit(f"{path} is {actual[0]}x{actual[1]}, the PSP needs {size[0]}x{size[1]}")
    return data

def find_template(three_d: bool) -> Path:
    bin_dir = Path(__file__).resolve().parents[2] / "bin"
    # Release first, then the shortest name: the one without an extra_suffix.
    found = [p for p in bin_dir.glob("godot.psp.template_*.EBOOT.PBP") if (".3d." in p.name) == three_d]
    found.sort(key=lambda p: ("release" not in p.name, len(p.name)))
    if not found:
        kind = "3D" if three_d else "2D"
        sys.exit(f"No PSP template for {kind} games in {bin_dir}, build one or pass --template")
    return found[0]

def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("project", type=Path, help="folder with the project.godot")
    parser.add_argument("editor", type=Path, help="desktop Godot editor of the same version")
    parser.add_argument("-o", "--output", type=Path, help="folder to create")
    parser.add_argument("--template", type=Path, help="EBOOT.PBP made by scons (default: the one in bin/)")
    parser.add_argument("--3d", dest="three_d", action="store_true", help="use the template for 3D games")
    parser.add_argument("--title", help="title in the XMB (default: the project's name)")
    parser.add_argument("--icon", help="144x80 PNG for the XMB")
    parser.add_argument("--background", help="480x272 PNG for the XMB")
    parser.add_argument("--single-file", action="store_true", help="put the PCK inside of EBOOT.PBP")
    args = parser.parse_args()

    project = args.project.resolve()
    settings = project / "project.godot"
    if not settings.exists():
        sys.exit(f"No project.godot in {project}")
    title = args.title
    if not title:
        match = re.search(r'^config/name="(.*)"$', settings.read_text(encoding="utf-8"), re.MULTILINE)
        title = match.group(1) if match else project.name

    template = args.template or find_template(args.three_d)
    folder = re.sub(r"[^A-Za-z0-9_-]+", "_", title).strip("_") or "godot_game"
    output = (args.output or project / "build" / "psp" / folder).resolve()
    output.mkdir(parents=True, exist_ok=True)
    build_dir = project / "build"
    if build_dir in output.parents and not (build_dir / ".gdignore").exists():
        (build_dir / ".gdignore").touch()  # Keeps the editor from importing the output.
    ensure_preset(project)

    pck = output / "EBOOT.pck"
    if pck.exists():
        pck.unlink()
    editor = str(args.editor.resolve())
    # A project that was never opened has no imported assets yet.
    subprocess.run([editor, "--headless", "--path", str(project), "--import"], check=True)
    subprocess.run([editor, "--headless", "--path", str(project), "--export-pack", "PSP", str(pck)], check=True)
    if not pck.exists():
        sys.exit("The editor did not write a PCK, see its messages above")

    archive = b""
    if args.single_file:
        data = pck.read_bytes()
        data = data.ljust((len(data) + 7) & ~7, b"\0")
        archive = data + struct.pack("<Q4s", len(data), b"GDPC")
        pck.unlink()

    icon = png(args.icon, (144, 80))
    background = png(args.background, (480, 272))
    # PARAM.SFO, ICON0.PNG, ICON1.PMF, PIC0.PNG, PIC1.PNG, SND0.AT3, DATA.PSP, DATA.PSAR
    write_pbp(
        output / "EBOOT.PBP", [make_sfo(title), icon, b"", b"", background, b"", read_program(template), archive]
    )
    total = sum(f.stat().st_size for f in output.iterdir() if f.is_file())
    print(f"\nCreated {output} ({total / 1024 / 1024:.1f} MiB) from {template.name}")
    print("Copy the folder to /PSP/GAME/ on the Memory Stick, or open its EBOOT.PBP in PPSSPP.")

if __name__ == "__main__":
    main()
```

## 16. Headers

The declarations that the code above uses. Complete.

`gu_context_psp.h`:

```cpp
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
```

`texture_storage_psp.h`:

```cpp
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
```

`rasterizer_psp.h`:

```cpp
#pragma once

#include "gu_context_psp.h"
#include "light_storage_psp.h"

#include "servers/rendering/dummy/rasterizer_dummy.h"
#include "servers/rendering/dummy/storage/material_storage.h"
#include "servers/rendering/dummy/storage/mesh_storage.h"
#include "servers/rendering/dummy/storage/utilities.h"

// There are no shaders on the GE. Only the blend mode is taken out of canvas item shaders.
class MaterialStoragePSP : public RendererDummy::MaterialStorage {
public:
	// All that can be done without shaders.
	struct Shader {
		GuContext::BlendMode blend = GuContext::BLEND_MIX;
#ifndef _3D_DISABLED
		bool unshaded = false;
		bool alpha = false;
		bool alpha_scissor = false;
		bool vertex_color = false;
		bool emission = false;
		bool nearest = false;
		bool no_fog = false;
		bool no_depth_test = false;
		bool depth_draw_always = false;
		bool depth_draw_never = false;
		uint8_t billboard = 0; // 1: all axes, 2: Y only.
		RSE::CullMode cull = RSE::CULL_MODE_BACK;
#endif
	};

	struct Material {
		RID shader;
#ifndef _3D_DISABLED
		RID texture;
		RID next_pass;
		Color albedo = Color(1, 1, 1, 1);
		Color emission = Color(0, 0, 0, 1);
		float emission_energy = 1.0f;
		float alpha_scissor = 0.5f;
		float metallic = 0.0f;
		float roughness = 1.0f;
		float specular = 0.5f;
		float uv_scale[2] = { 1.0f, 1.0f };
		float uv_offset[2] = { 0.0f, 0.0f };
		int priority = 0;
#endif
	};

private:
	static MaterialStoragePSP *psp_singleton;

	HashMap<RID, Shader> shaders;
	HashMap<RID, Material> materials;

public:
#ifndef _3D_DISABLED
	const Shader *get_shader(RID p_rid) const { return shaders.getptr(p_rid); }
	const Material *get_material(RID p_rid) const { return materials.getptr(p_rid); }
	virtual void material_set_param(RID p_material, const StringName &p_param, const Variant &p_value) override;
	virtual void material_set_render_priority(RID p_material, int p_priority) override { materials[p_material].priority = p_priority; }
	virtual void material_set_next_pass(RID p_material, RID p_next_material) override { materials[p_material].next_pass = p_next_material; }
#endif

	static MaterialStoragePSP *get_singleton() { return psp_singleton; }

	GuContext::BlendMode get_blend_mode(RID p_material) const;

	virtual void shader_set_code(RID p_shader, const String &p_code) override;
	virtual void shader_free(RID p_rid) override;
	virtual void material_set_shader(RID p_material, RID p_shader) override;
	virtual void material_free(RID p_rid) override;

	MaterialStoragePSP() { psp_singleton = this; }
	~MaterialStoragePSP() { psp_singleton = nullptr; }
};

class MeshStoragePSP : public RendererDummy::MeshStorage {
public:
	struct MultiMesh {
		RID mesh;
		int instances = 0;
		int visible_instances = -1;
		RSE::MultimeshTransformFormat format = RSE::MULTIMESH_TRANSFORM_2D;
		bool use_colors = false;
		bool use_custom_data = false;
		int stride = 0;
		int color_offset = 0;
		int custom_offset = 0;
		LocalVector<float> buffer;
		AABB custom_aabb;
		AABB aabb;
		bool aabb_dirty = true;
		MultiMeshInterpolator interpolator;
	};

#ifndef _3D_DISABLED
	// A surface in the layout of the GE. The CPU's copy is dropped after the conversion.
	// Neighboring triangles, to cull parts of large surfaces.
	struct Cluster {
		Vector3 center;
		Vector3 half;
		uint32_t start = 0; // Index, or vertex without indices.
		uint32_t count = 0;
	};
	struct Surface3D {
		void *vertices = nullptr;
		void *lightmap_vertices = nullptr; // Second UV and the same positions.
		uint16_t *indices = nullptr;
		uint32_t vertex_count = 0;
		uint32_t index_count = 0;
		int vertex_type = 0;
		int primitive = 0;
		bool has_colors = false;
		RID material;
		LocalVector<Cluster> clusters; // Empty for small surfaces.
	};
	struct Geometry {
		LocalVector<Surface3D> surfaces;
		AABB aabb;
		bool dirty = true;
	};
#endif

private:
	static MeshStoragePSP *psp_singleton;
#ifndef _3D_DISABLED
	HashMap<RID, Geometry> geometries;
	uint64_t geometry_memory = 0;

	void _free_geometry(Geometry &r_geometry);
	static void _sort_triangles(const PackedVector3Array &p_vertices, PackedInt32Array &r_indices);
	static void _build_clusters(const PackedVector3Array &p_vertices, const PackedInt32Array &p_indices, Surface3D &r_surface);
	bool _convert_surface(RenderingServerTypes::SurfaceData &r_source, Surface3D &r_surface);
	void _set_dirty(RID p_mesh);
#endif
	mutable RID_Owner<MultiMesh> multimeshes;
	HashMap<RID, AABB> custom_aabbs;

	static void _update_region(Vector<uint8_t> &r_data, int p_offset, const Vector<uint8_t> &p_data);

public:
	static MeshStoragePSP *get_singleton() { return psp_singleton; }

	const MultiMesh *get_multimesh(RID p_rid) const { return multimeshes.get_or_null(p_rid); }
	bool owns_psp_multimesh(RID p_rid) const { return multimeshes.owns(p_rid); }

#ifndef _3D_DISABLED
	const Geometry *get_geometry(RID p_mesh); // Converts the mesh when it is first used in 3D.
	uint64_t get_geometry_memory() const { return geometry_memory; }

	virtual void mesh_add_surface(RID p_mesh, const RenderingServerTypes::SurfaceData &p_surface) override;
	virtual void mesh_surface_remove(RID p_mesh, int p_surface) override;
	virtual void mesh_clear(RID p_mesh) override;
	virtual void mesh_surface_set_material(RID p_mesh, int p_surface, RID p_material) override;
#endif
	virtual void mesh_free(RID p_rid) override;
	virtual void mesh_surface_update_vertex_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) override;
	virtual void mesh_surface_update_attribute_region(RID p_mesh, int p_surface, int p_offset, const Vector<uint8_t> &p_data) override;
	virtual void mesh_set_custom_aabb(RID p_mesh, const AABB &p_aabb) override;
	virtual AABB mesh_get_custom_aabb(RID p_mesh) const override;
	virtual AABB mesh_get_aabb(RID p_mesh, RID p_skeleton = RID()) override;

	virtual RID _multimesh_allocate() override { return multimeshes.allocate_rid(); }
	virtual void _multimesh_initialize(RID p_rid) override { multimeshes.initialize_rid(p_rid); }
	virtual void _multimesh_free(RID p_rid) override { multimeshes.free(p_rid); }
	virtual void _multimesh_allocate_data(RID p_multimesh, int p_instances, RSE::MultimeshTransformFormat p_transform_format, bool p_use_colors = false, bool p_use_custom_data = false, bool p_use_indirect = false) override;
	virtual int _multimesh_get_instance_count(RID p_multimesh) const override;
	virtual void _multimesh_set_mesh(RID p_multimesh, RID p_mesh) override;
	virtual void _multimesh_instance_set_transform(RID p_multimesh, int p_index, const Transform3D &p_transform) override;
	virtual void _multimesh_instance_set_transform_2d(RID p_multimesh, int p_index, const Transform2D &p_transform) override;
	virtual void _multimesh_instance_set_color(RID p_multimesh, int p_index, const Color &p_color) override;
	virtual void _multimesh_instance_set_custom_data(RID p_multimesh, int p_index, const Color &p_color) override;
	virtual void _multimesh_set_custom_aabb(RID p_multimesh, const AABB &p_aabb) override;
	virtual AABB _multimesh_get_custom_aabb(RID p_multimesh) const override;
	virtual RID _multimesh_get_mesh(RID p_multimesh) const override;
	virtual AABB _multimesh_get_aabb(RID p_multimesh) override;
	virtual Transform3D _multimesh_instance_get_transform(RID p_multimesh, int p_index) const override;
	virtual Transform2D _multimesh_instance_get_transform_2d(RID p_multimesh, int p_index) const override;
	virtual Color _multimesh_instance_get_color(RID p_multimesh, int p_index) const override;
	virtual Color _multimesh_instance_get_custom_data(RID p_multimesh, int p_index) const override;
	virtual void _multimesh_set_buffer(RID p_multimesh, const Vector<float> &p_buffer) override;
	virtual Vector<float> _multimesh_get_buffer(RID p_multimesh) const override;
	virtual void _multimesh_set_visible_instances(RID p_multimesh, int p_visible) override;
	virtual int _multimesh_get_visible_instances(RID p_multimesh) const override;
	virtual MultiMeshInterpolator *_multimesh_get_interpolator(RID p_multimesh) const override;

	MeshStoragePSP() { psp_singleton = this; }
	~MeshStoragePSP() { psp_singleton = nullptr; }
};

class UtilitiesPSP : public RendererDummy::Utilities {
public:
	virtual RSE::InstanceType get_base_type(RID p_rid) const override;
	virtual bool free(RID p_rid) override;
	virtual bool has_os_feature(const String &p_feature) const override { return p_feature == "s3tc"; }
	virtual uint64_t get_rendering_info(RSE::RenderingInfo p_info) override;
	virtual String get_video_adapter_name() const override { return "PSP Graphics Engine"; }
	virtual String get_video_adapter_vendor() const override { return "Sony"; }
	virtual Size2i get_maximum_viewport_size() const override { return Size2i(512, 512); }
};

class RasterizerPSP : public RasterizerDummy {
	GuContext gu;

public:
	virtual void initialize() override;
	virtual void finalize() override;
	virtual void begin_frame(double p_frame_step) override;
	virtual void end_frame(bool p_present) override;
	virtual void blit_render_targets_to_screen(int p_screen, const RenderingServerTypes::BlitToScreen *p_render_targets, int p_amount) override;
	virtual void set_boot_image_with_stretch(const Ref<Image> &p_image, const Color &p_color, RSE::SplashStretchMode p_stretch_mode, bool p_use_filter = true) override;

	static RendererCompositor *_create_current() { return memnew(RasterizerPSP); }
	static void make_current() {
		_create_func = _create_current;
		low_end = true;
	}

	RasterizerPSP();
};
```

`rasterizer_canvas_psp.h`:

```cpp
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
```

`scene_renderer_psp.h`:

```cpp
#pragma once

#ifndef _3D_DISABLED

#include "rasterizer_psp.h"
#include "rendering_method_psp.h"

#include "servers/rendering/storage/environment_storage.h"

class RenderSceneBuffersPSP : public RenderSceneBuffers {
	GDSOFTCLASS(RenderSceneBuffersPSP, RenderSceneBuffers);

public:
	RID render_target;

	virtual void configure(const RenderSceneBuffersConfiguration *p_config) override { render_target = p_config->get_render_target(); }
	virtual void set_fsr_sharpness(float p_fsr_sharpness) override {}
	virtual void set_texture_mipmap_bias(float p_texture_mipmap_bias) override {}
	virtual void set_anisotropic_filtering_level(RSE::ViewportAnisotropicFiltering p_anisotropic_filtering_level) override {}
	virtual void set_use_debanding(bool p_use_debanding) override {}
};

// 3D scenes for the GE: frustum culling, hardware transform and lighting, lightmaps in a
// second pass. See the README for what it leaves out.
class SceneRendererPSP : public RenderingMethodPSP {
	struct Camera {
		enum Type {
			PERSPECTIVE,
			ORTHOGONAL,
			FRUSTUM,
		};
		Type type = PERSPECTIVE;
		float fov = 75.0f;
		float size = 1.0f;
		float z_near = 0.05f;
		float z_far = 4000.0f;
		Vector2 offset;
		bool vertical_aspect = true;
		uint32_t cull_mask = 0xFFFFFFFF;
		Transform3D transform;
		RID environment;
	};

	struct Instance;
	struct Reflection;
	struct Scenario {
		RID environment;
		RID fallback_environment;
		LocalVector<Instance *> instances;
	};

	struct Instance {
		RID base;
		RSE::InstanceType base_type = RSE::INSTANCE_NONE;
		Scenario *scenario = nullptr;
		uint32_t scenario_index = 0;
		Transform3D transform;
		bool visible = true;
		bool mirrored = false;
		bool light_dirty = true;
		uint32_t layers = 1;
		LocalVector<RID> materials;
		RID material_override;
		float transparency = 0.0f;
		float sorting_offset = 0.0f;
		float range_begin = 0.0f;
		float range_end = 0.0f;
		AABB custom_aabb;

		RID lightmap; // Instance.
		Rect2 lightmap_rect;
		int lightmap_slice = 0;

		// From the light probes: ambient light, and the direction most of it comes from.
		bool has_probe_light = false;
		Color probe_ambient;
		Color probe_diffuse;
		Vector3 probe_direction;

		Reflection *reflection = nullptr; // Of reflection probes.
	};

	// What a reflection probe sees, in every direction: a sphere map. Up is in the middle, down at the edge.
	// Smaller and smoother ones for rough materials follow.
	struct Reflection {
		static constexpr int LEVELS = 5; // 128 to 8 pixels.
		static constexpr int LOG2_SIZE = 7;
		uint8_t *memory = nullptr;
		GuTexture levels[LEVELS];
		bool ready = false;
		int next_face = 0; // 6: done.
		uint32_t version = 0;
		Color average; // Linear.
	};

	struct Draw {
		Instance *instance;
		const MeshStoragePSP::Surface3D *surface;
		const AABB *aabb; // Of the whole mesh.
		const MaterialStoragePSP::Material *material;
		const MaterialStoragePSP::Shader *shader;
		Transform3D transform; // Without billboarding.
		Color color; // Of MultiMesh instances, and transparency.
		float depth;
	};

	struct SortOpaque {
		_FORCE_INLINE_ bool operator()(const Draw *a, const Draw *b) const {
			return a->material != b->material ? a->material < b->material : a->depth < b->depth;
		}
	};
	struct SortTransparent {
		_FORCE_INLINE_ bool operator()(const Draw *a, const Draw *b) const {
			return a->material->priority != b->material->priority ? a->material->priority < b->material->priority : a->depth > b->depth;
		}
	};

	mutable RID_Owner<Camera> cameras;
	mutable RID_Owner<Scenario> scenarios;
	mutable RID_Owner<Instance> instances;
	RendererEnvironmentStorage environments;

	// Scratch memory, kept between frames.
	LocalVector<Draw> draws;
	LocalVector<Draw *> opaque;
	LocalVector<Draw *> transparent;
	LocalVector<Instance *> lights;
	LocalVector<Instance *> lightmaps;
	LocalVector<Instance *> reflecting; // Probes of the scenario that have a picture.
	struct Run {
		uint32_t start;
		uint32_t count;
	};
	LocalVector<Run> clip_runs; // What is drawn as it is.
	LocalVector<uint8_t> clip_vertices; // The pieces of those that do.

	// The frame being drawn.
	GuContext *gu = nullptr;
	const Camera *camera = nullptr;
	Plane frustum[6];
	Color ambient; // Linear.
	bool fog_enabled = false;
	uint32_t fog_color = 0;
	float fog_begin = 0.0f;
	float fog_end = 0.0f;
	Projection projection;
	Transform3D view;
	float guard_x = 1.0f; // How far vertices may be outside of the screen, in half screens.
	float view_projection[4][4] = {}; // Rows.
	float inside_guard[5][4] = {}; // In world space, positive where the GE can draw. What is inside needs no clipping.
	float inside_guard_reach[5][3] = {}; // How far a box of size 1 reaches towards each.
	float guard_y = 1.0f;

	// What the GE has.
	const MaterialStoragePSP::Material *applied_material = nullptr;
	const GuTexture *applied_texture = nullptr;
	int applied_fog = -1;
	uint32_t applied_light = 0; // The layers of what was lit, if only by lights that are the same for everything.

	void _instance_leave_scenario(Instance *p_instance);
	bool _is_visible(const Transform3D &p_transform, const AABB &p_aabb) const;
	void _add_draws(Instance *p_instance, const MeshStoragePSP::Geometry *p_geometry, const Transform3D &p_transform, const Color &p_color);
	void _update_probe_light(Instance *p_instance);
	void _begin_state();
	void _set_fog(int p_mode);
	void _set_model_matrix(const Transform3D &p_transform);
	void _apply_material(const Draw &p_draw);
	void _apply_light(const Draw &p_draw);
	bool _clip(const Draw &p_draw, const Transform3D &p_transform, const void *p_vertices, int p_vertex_type);
	uint32_t _get_clip_list_size() const { return clip_vertices.size() + clip_runs.size() * 48; }
	void _draw_surface(const MeshStoragePSP::Surface3D &p_surface, const void *p_vertices, int p_vertex_type, bool p_clipped);
	void _draw(const Draw &p_draw);
	void _draw_lightmaps();
	void _render(const Scenario *p_scenario, Size2i p_size);
	Color _setup_environment(RID p_environment, bool &r_has_background);

	// Reflections, in scene_reflections_psp.cpp.
	LocalVector<Instance *> probes;
	void *face_memory = nullptr; // Video memory that a probe's picture is drawn to.
	GuTarget face_target;
	Instance *face_probe = nullptr; // Whose picture was drawn in the last frame.
	bool rendering_probe = false;
	void _update_probe_instance(Instance *p_instance);
	void _free_reflection(Instance *p_instance);
	void _read_face();
	void _render_face(Instance *p_probe);
	static void _blur_reflection(Reflection *p_reflection, bool p_smooth);
	const Instance *_find_probe(const Instance *p_instance, const Vector3 &p_point) const;
	static bool _is_reflecting(const Draw &p_draw);
	const Instance *_get_draw_probe(const Draw &p_draw) const;
	void _draw_reflection(const Draw &p_draw, bool p_transparent);

public:
	virtual void render_probes() override;

	virtual RID camera_allocate() override { return cameras.allocate_rid(); }
	virtual void camera_initialize(RID p_rid) override { cameras.initialize_rid(p_rid); }
	virtual void camera_set_perspective(RID p_camera, float p_fovy_degrees, float p_z_near, float p_z_far) override;
	virtual void camera_set_orthogonal(RID p_camera, float p_size, float p_z_near, float p_z_far) override;
	virtual void camera_set_frustum(RID p_camera, float p_size, Vector2 p_offset, float p_z_near, float p_z_far) override;
	virtual void camera_set_transform(RID p_camera, const Transform3D &p_transform) override;
	virtual void camera_set_cull_mask(RID p_camera, uint32_t p_layers) override;
	virtual void camera_set_environment(RID p_camera, RID p_env) override;
	virtual void camera_set_use_vertical_aspect(RID p_camera, bool p_enable) override;
	virtual bool is_camera(RID p_camera) const override { return cameras.owns(p_camera); }

	virtual RID scenario_allocate() override { return scenarios.allocate_rid(); }
	virtual void scenario_initialize(RID p_rid) override { scenarios.initialize_rid(p_rid); }
	virtual void scenario_set_environment(RID p_scenario, RID p_environment) override;
	virtual void scenario_set_fallback_environment(RID p_scenario, RID p_environment) override;
	virtual bool is_scenario(RID p_scenario) const override { return scenarios.owns(p_scenario); }
	virtual RID scenario_get_environment(RID p_scenario) override;

	virtual RID instance_allocate() override { return instances.allocate_rid(); }
	virtual void instance_initialize(RID p_rid) override { instances.initialize_rid(p_rid); }
	virtual void instance_set_base(RID p_instance, RID p_base) override;
	virtual void instance_set_scenario(RID p_instance, RID p_scenario) override;
	virtual void instance_set_layer_mask(RID p_instance, uint32_t p_mask) override;
	virtual void instance_set_pivot_data(RID p_instance, float p_sorting_offset, bool p_use_aabb_center) override;
	virtual void instance_set_transform(RID p_instance, const Transform3D &p_transform) override;
	virtual void instance_set_surface_override_material(RID p_instance, int p_surface, RID p_material) override;
	virtual void instance_set_visible(RID p_instance, bool p_visible) override;
	virtual void instance_geometry_set_transparency(RID p_instance, float p_transparency) override;
	virtual void instance_set_custom_aabb(RID p_instance, AABB p_aabb) override;
	virtual void instance_geometry_set_material_override(RID p_instance, RID p_material) override;
	virtual void instance_geometry_set_visibility_range(RID p_instance, float p_min, float p_max, float p_min_margin, float p_max_margin, RSE::VisibilityRangeFadeMode p_fade_mode) override;
	virtual void instance_geometry_set_lightmap(RID p_instance, RID p_lightmap, const Rect2 &p_lightmap_uv_scale, int p_slice_index) override;

	virtual RID environment_allocate() override { return environments.environment_allocate(); }
	virtual void environment_initialize(RID p_rid) override { environments.environment_initialize(p_rid); }
	virtual bool is_environment(RID p_environment) const override { return environments.is_environment(p_environment); }
	virtual void environment_set_background(RID p_env, RSE::EnvironmentBG p_bg) override { environments.environment_set_background(p_env, p_bg); }
	virtual void environment_set_bg_color(RID p_env, const Color &p_color) override { environments.environment_set_bg_color(p_env, p_color); }
	virtual void environment_set_bg_energy(RID p_env, float p_multiplier, float p_exposure_value) override { environments.environment_set_bg_energy(p_env, p_multiplier, p_exposure_value); }
	virtual void environment_set_canvas_max_layer(RID p_env, int p_max_layer) override { environments.environment_set_canvas_max_layer(p_env, p_max_layer); }
	virtual void environment_set_ambient_light(RID p_env, const Color &p_color, RSE::EnvironmentAmbientSource p_ambient, float p_energy, float p_sky_contribution, RSE::EnvironmentReflectionSource p_reflection_source) override { environments.environment_set_ambient_light(p_env, p_color, p_ambient, p_energy, p_sky_contribution, p_reflection_source); }
	virtual RSE::EnvironmentBG environment_get_background(RID p_env) const override { return environments.environment_get_background(p_env); }
	virtual int environment_get_canvas_max_layer(RID p_env) const override { return environments.environment_get_canvas_max_layer(p_env); }
	virtual void environment_set_fog(RID p_env, bool p_enable, const Color &p_light_color, float p_light_energy, float p_sun_scatter, float p_density, float p_height, float p_height_density, float p_aerial_perspective, float p_sky_affect, RSE::EnvironmentFogMode p_mode) override { environments.environment_set_fog(p_env, p_enable, p_light_color, p_light_energy, p_sun_scatter, p_density, p_height, p_height_density, p_aerial_perspective, p_sky_affect, p_mode); }
	virtual void environment_set_fog_depth(RID p_env, float p_curve, float p_begin, float p_end) override { environments.environment_set_fog_depth(p_env, p_curve, p_begin, p_end); }

	virtual Ref<RenderSceneBuffers> render_buffers_create() override { return memnew(RenderSceneBuffersPSP); }
	virtual void render_camera(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_camera, RID p_scenario, RID p_viewport, Size2 p_viewport_size, uint32_t p_jitter_phase_count, float p_mesh_lod_threshold, RID p_shadow_atlas, float p_window_output_max_value, RenderingServerTypes::RenderInfo *r_render_info) override;

	virtual bool free(RID p_rid) override;
};

#endif // _3D_DISABLED
```

`light_storage_psp.h`:

```cpp
#pragma once

#ifndef _3D_DISABLED

#include "servers/rendering/dummy/storage/light_storage.h"

// Realtime lights only reach objects without a lightmap, through the GE's vertex lighting.
class LightStoragePSP : public RendererDummy::LightStorage {
public:
	struct Light {
		RSE::LightType type = RSE::LIGHT_DIRECTIONAL;
		Color color = Color(1, 1, 1, 1);
		float params[RSE::LIGHT_PARAM_MAX] = {};
		uint32_t cull_mask = 0xFFFFFFFF;
		bool negative = false;
		RSE::LightBakeMode bake_mode = RSE::LIGHT_BAKE_DYNAMIC;
	};

	struct LightmapData {
		RID texture;
		bool uses_spherical_harmonics = false;
		AABB bounds;
		bool interior = false;
		float exposure = 1.0f;
		PackedVector3Array points;
		PackedColorArray point_sh;
		PackedInt32Array tetrahedra;
		PackedInt32Array bsp_tree;
	};

	struct ReflectionProbe {
		RSE::ReflectionProbeUpdateMode update_mode = RSE::REFLECTION_PROBE_UPDATE_ONCE;
		RSE::ReflectionProbeAmbientMode ambient_mode = RSE::REFLECTION_PROBE_AMBIENT_ENVIRONMENT;
		float intensity = 1.0f;
		Color ambient_color;
		float ambient_energy = 1.0f;
		float max_distance = 0.0f;
		Vector3 size = Vector3(20, 20, 20);
		Vector3 origin_offset;
		bool interior = false;
		bool box_projection = false;
		uint32_t cull_mask = (1 << 20) - 1;
		uint32_t reflection_mask = (1 << 20) - 1;
		uint32_t version = 0; // Changes that need a new picture.
	};

private:
	static LightStoragePSP *psp_singleton;
	mutable RID_Owner<Light> lights;
	mutable RID_Owner<LightmapData> lightmaps;
	mutable RID_Owner<ReflectionProbe> reflection_probes;

	void _light_initialize(RID p_rid, RSE::LightType p_type);

public:
	static LightStoragePSP *get_singleton() { return psp_singleton; }

	const Light *get_light(RID p_rid) const { return lights.get_or_null(p_rid); }
	const LightmapData *get_lightmap(RID p_rid) const { return lightmaps.get_or_null(p_rid); }
	const ReflectionProbe *get_reflection_probe(RID p_rid) const { return reflection_probes.get_or_null(p_rid); }
	bool free_rid(RID p_rid);

	virtual RID directional_light_allocate() override { return lights.allocate_rid(); }
	virtual void directional_light_initialize(RID p_rid) override { _light_initialize(p_rid, RSE::LIGHT_DIRECTIONAL); }
	virtual RID omni_light_allocate() override { return lights.allocate_rid(); }
	virtual void omni_light_initialize(RID p_rid) override { _light_initialize(p_rid, RSE::LIGHT_OMNI); }
	virtual RID spot_light_allocate() override { return lights.allocate_rid(); }
	virtual void spot_light_initialize(RID p_rid) override { _light_initialize(p_rid, RSE::LIGHT_SPOT); }
	virtual void light_free(RID p_rid) override { lights.free(p_rid); }
	virtual void light_set_color(RID p_light, const Color &p_color) override;
	virtual void light_set_param(RID p_light, RSE::LightParam p_param, float p_value) override;
	virtual void light_set_negative(RID p_light, bool p_enable) override;
	virtual void light_set_cull_mask(RID p_light, uint32_t p_mask) override;
	virtual void light_set_bake_mode(RID p_light, RSE::LightBakeMode p_bake_mode) override;
	virtual RSE::LightType light_get_type(RID p_light) const override;

	virtual RID lightmap_allocate() override { return lightmaps.allocate_rid(); }
	virtual void lightmap_initialize(RID p_rid) override { lightmaps.initialize_rid(p_rid); }
	virtual void lightmap_free(RID p_rid) override { lightmaps.free(p_rid); }
	virtual void lightmap_set_textures(RID p_lightmap, RID p_light, bool p_uses_spherical_haromics) override;
	virtual void lightmap_set_probe_bounds(RID p_lightmap, const AABB &p_bounds) override;
	virtual void lightmap_set_probe_interior(RID p_lightmap, bool p_interior) override;
	virtual void lightmap_set_probe_capture_data(RID p_lightmap, const PackedVector3Array &p_points, const PackedColorArray &p_point_sh, const PackedInt32Array &p_tetrahedra, const PackedInt32Array &p_bsp_tree) override;
	virtual void lightmap_set_baked_exposure_normalization(RID p_lightmap, float p_exposure) override;
	virtual PackedVector3Array lightmap_get_probe_capture_points(RID p_lightmap) const override;
	virtual PackedColorArray lightmap_get_probe_capture_sh(RID p_lightmap) const override;
	virtual PackedInt32Array lightmap_get_probe_capture_tetrahedra(RID p_lightmap) const override;
	virtual PackedInt32Array lightmap_get_probe_capture_bsp_tree(RID p_lightmap) const override;
	virtual AABB lightmap_get_aabb(RID p_lightmap) const override;
	virtual void lightmap_tap_sh_light(RID p_lightmap, const Vector3 &p_point, Color *r_sh) override;
	virtual bool lightmap_is_interior(RID p_lightmap) const override;

	virtual RID reflection_probe_allocate() override { return reflection_probes.allocate_rid(); }
	virtual void reflection_probe_initialize(RID p_rid) override { reflection_probes.initialize_rid(p_rid); }
	virtual void reflection_probe_free(RID p_rid) override { reflection_probes.free(p_rid); }
	virtual void reflection_probe_set_update_mode(RID p_probe, RSE::ReflectionProbeUpdateMode p_mode) override;
	virtual void reflection_probe_set_intensity(RID p_probe, float p_intensity) override;
	virtual void reflection_probe_set_ambient_mode(RID p_probe, RSE::ReflectionProbeAmbientMode p_mode) override;
	virtual void reflection_probe_set_ambient_color(RID p_probe, const Color &p_color) override;
	virtual void reflection_probe_set_ambient_energy(RID p_probe, float p_energy) override;
	virtual void reflection_probe_set_max_distance(RID p_probe, float p_distance) override;
	virtual void reflection_probe_set_size(RID p_probe, const Vector3 &p_size) override;
	virtual void reflection_probe_set_origin_offset(RID p_probe, const Vector3 &p_offset) override;
	virtual void reflection_probe_set_as_interior(RID p_probe, bool p_enable) override;
	virtual void reflection_probe_set_enable_box_projection(RID p_probe, bool p_enable) override;
	virtual void reflection_probe_set_cull_mask(RID p_probe, uint32_t p_layers) override;
	virtual void reflection_probe_set_reflection_mask(RID p_probe, uint32_t p_layers) override;
	virtual AABB reflection_probe_get_aabb(RID p_probe) const override;
	virtual RSE::ReflectionProbeUpdateMode reflection_probe_get_update_mode(RID p_probe) const override;
	virtual uint32_t reflection_probe_get_cull_mask(RID p_probe) const override;
	virtual uint32_t reflection_probe_get_reflection_mask(RID p_probe) const override;
	virtual Vector3 reflection_probe_get_size(RID p_probe) const override;
	virtual Vector3 reflection_probe_get_origin_offset(RID p_probe) const override;
	virtual float reflection_probe_get_origin_max_distance(RID p_probe) const override;

	LightStoragePSP() { psp_singleton = this; }
	~LightStoragePSP() { psp_singleton = nullptr; }
};

#endif // _3D_DISABLED
```

`rendering_method_psp.h`:

```cpp
#pragma once

#include "servers/rendering/rendering_method.h"
#include "servers/rendering/storage/render_scene_buffers.h"

// Takes the place of RendererSceneCull, which renders 3D scenes. This one does nothing, for
// builds without 3D. SceneRendererPSP implements the parts that exist on the PSP.
class RenderingMethodPSP : public RenderingMethod {
public:
#ifdef _3D_DISABLED
	static RenderingMethodPSP *create() { return memnew(RenderingMethodPSP); }
#else
	static RenderingMethodPSP *create();
#endif

	virtual RID camera_allocate() override { return {}; }
	virtual void camera_initialize(RID p_rid) override {}
	virtual void camera_set_perspective(RID p_camera, float p_fovy_degrees, float p_z_near, float p_z_far) override {}
	virtual void camera_set_orthogonal(RID p_camera, float p_size, float p_z_near, float p_z_far) override {}
	virtual void camera_set_frustum(RID p_camera, float p_size, Vector2 p_offset, float p_z_near, float p_z_far) override {}
	virtual void camera_set_xr_projections(RID p_camera, TypedArray<Projection> p_projections, TypedArray<Transform3D> p_offsets) override {}
	virtual void camera_set_transform(RID p_camera, const Transform3D &p_transform) override {}
	virtual void camera_set_cull_mask(RID p_camera, uint32_t p_layers) override {}
	virtual void camera_set_environment(RID p_camera, RID p_env) override {}
	virtual void camera_set_camera_attributes(RID p_camera, RID p_attributes) override {}
	virtual void camera_set_compositor(RID p_camera, RID p_compositor) override {}
	virtual void camera_set_use_vertical_aspect(RID p_camera, bool p_enable) override {}
	virtual bool is_camera(RID p_camera) const override { return false; }
#ifndef XR_DISABLED
	virtual bool is_xr_camera(RID p_camera) const override { return false; }
#endif
	virtual RID occluder_allocate() override { return {}; }
	virtual void occluder_initialize(RID p_occluder) override {}
	virtual void occluder_set_mesh(RID p_occluder, const PackedVector3Array &p_vertices, const PackedInt32Array &p_indices) override {}
	virtual RID scenario_allocate() override { return {}; }
	virtual void scenario_initialize(RID p_rid) override {}
	virtual void scenario_set_environment(RID p_scenario, RID p_environment) override {}
	virtual void scenario_set_camera_attributes(RID p_scenario, RID p_attributes) override {}
	virtual void scenario_set_fallback_environment(RID p_scenario, RID p_environment) override {}
	virtual void scenario_set_compositor(RID p_scenario, RID p_compositor) override {}
	virtual void scenario_set_reflection_atlas_size(RID p_scenario, int p_reflection_size, int p_reflection_count) override {}
	virtual bool is_scenario(RID p_scenario) const override { return false; }
	virtual RID scenario_get_environment(RID p_scenario) override { return {}; }
	virtual void scenario_add_viewport_visibility_mask(RID p_scenario, RID p_viewport) override {}
	virtual void scenario_remove_viewport_visibility_mask(RID p_scenario, RID p_viewport) override {}
	virtual RID instance_allocate() override { return {}; }
	virtual void instance_initialize(RID p_rid) override {}
	virtual void instance_set_base(RID p_instance, RID p_base) override {}
	virtual void instance_set_scenario(RID p_instance, RID p_scenario) override {}
	virtual void instance_set_layer_mask(RID p_instance, uint32_t p_mask) override {}
	virtual void instance_set_pivot_data(RID p_instance, float p_sorting_offset, bool p_use_aabb_center) override {}
	virtual void instance_set_transform(RID p_instance, const Transform3D &p_transform) override {}
	virtual void instance_attach_object_instance_id(RID p_instance, ObjectID p_id) override {}
	virtual void instance_set_blend_shape_weight(RID p_instance, int p_shape, float p_weight) override {}
	virtual void instance_set_surface_override_material(RID p_instance, int p_surface, RID p_material) override {}
	virtual void instance_set_visible(RID p_instance, bool p_visible) override {}
	virtual void instance_geometry_set_transparency(RID p_instance, float p_transparency) override {}
	virtual void instance_teleport(RID p_instance) override {}
	virtual void instance_set_custom_aabb(RID p_instance, AABB p_aabb) override {}
	virtual void instance_attach_skeleton(RID p_instance, RID p_skeleton) override {}
	virtual void instance_set_extra_visibility_margin(RID p_instance, real_t p_margin) override {}
	virtual void instance_set_visibility_parent(RID p_instance, RID p_parent_instance) override {}
	virtual void instance_set_ignore_culling(RID p_instance, bool p_enabled) override {}
	virtual Vector<ObjectID> instances_cull_aabb(const AABB &p_aabb, RID p_scenario) const override { return {}; }
	virtual Vector<ObjectID> instances_cull_ray(const Vector3 &p_from, const Vector3 &p_to, RID p_scenario) const override { return {}; }
	virtual Vector<ObjectID> instances_cull_convex(const Vector<Plane> &p_convex, RID p_scenario) const override { return {}; }
	virtual void instance_geometry_set_flag(RID p_instance, RSE::InstanceFlags p_flags, bool p_enabled) override {}
	virtual void instance_geometry_set_cast_shadows_setting(RID p_instance, RSE::ShadowCastingSetting p_shadow_casting_setting) override {}
	virtual void instance_geometry_set_material_override(RID p_instance, RID p_material) override {}
	virtual void instance_geometry_set_material_overlay(RID p_instance, RID p_material) override {}
	virtual void instance_geometry_set_visibility_range(RID p_instance, float p_min, float p_max, float p_min_margin, float p_max_margin, RSE::VisibilityRangeFadeMode p_fade_mode) override {}
	virtual void instance_geometry_set_lightmap(RID p_instance, RID p_lightmap, const Rect2 &p_lightmap_uv_scale, int p_slice_index) override {}
	virtual void instance_geometry_set_lod_bias(RID p_instance, float p_lod_bias) override {}
	virtual void instance_geometry_set_shader_parameter(RID p_instance, const StringName &p_parameter, const Variant &p_value) override {}
	virtual void instance_geometry_get_shader_parameter_list(RID p_instance, List<PropertyInfo> *p_parameters) const override {}
	virtual Variant instance_geometry_get_shader_parameter(RID p_instance, const StringName &p_parameter) const override { return {}; }
	virtual Variant instance_geometry_get_shader_parameter_default_value(RID p_instance, const StringName &p_parameter) const override { return {}; }
	virtual void mesh_generate_pipelines(RID p_mesh, bool p_background_compilation) override {}
	virtual uint32_t get_pipeline_compilations(RSE::PipelineSource p_source) override { return 0; }
	virtual RID sky_allocate() override { return {}; }
	virtual void sky_initialize(RID p_rid) override {}
	virtual void sky_set_radiance_size(RID p_sky, int p_radiance_size) override {}
	virtual void sky_set_mode(RID p_sky, RSE::SkyMode p_samples) override {}
	virtual void sky_set_material(RID p_sky, RID p_material) override {}
	virtual Ref<Image> sky_bake_panorama(RID p_sky, float p_energy, bool p_bake_irradiance, const Size2i &p_size) override { return {}; }
	virtual RID compositor_effect_allocate() override { return {}; }
	virtual void compositor_effect_initialize(RID p_rid) override {}
	virtual bool is_compositor_effect(RID p_compositor) const override { return false; }
	virtual void compositor_effect_set_enabled(RID p_compositor, bool p_enabled) override {}
	virtual void compositor_effect_set_callback(RID p_compositor, RSE::CompositorEffectCallbackType p_callback_type, const Callable &p_callback) override {}
	virtual void compositor_effect_set_flag(RID p_compositor, RSE::CompositorEffectFlags p_flag, bool p_set) override {}
	virtual RID compositor_allocate() override { return {}; }
	virtual void compositor_initialize(RID p_rid) override {}
	virtual bool is_compositor(RID p_compositor) const override { return false; }
	virtual void compositor_set_compositor_effects(RID p_env, const TypedArray<RID> &p_effects) override {}
	virtual RID environment_allocate() override { return {}; }
	virtual void environment_initialize(RID p_rid) override {}
	virtual void environment_set_background(RID p_env, RSE::EnvironmentBG p_bg) override {}
	virtual void environment_set_sky(RID p_env, RID p_sky) override {}
	virtual void environment_set_sky_custom_fov(RID p_env, float p_scale) override {}
	virtual void environment_set_sky_orientation(RID p_env, const Basis &p_orientation) override {}
	virtual void environment_set_bg_color(RID p_env, const Color &p_color) override {}
	virtual void environment_set_bg_energy(RID p_env, float p_multiplier, float p_exposure_value) override {}
	virtual void environment_set_canvas_max_layer(RID p_env, int p_max_layer) override {}
	virtual void environment_set_ambient_light(RID p_env, const Color &p_color, RSE::EnvironmentAmbientSource p_ambient, float p_energy, float p_sky_contribution, RSE::EnvironmentReflectionSource p_reflection_source) override {}
	virtual void environment_set_camera_feed_id(RID p_env, int p_camera_feed_id) override {}
	virtual RSE::EnvironmentBG environment_get_background(RID p_Env) const override { return {}; }
	virtual RID environment_get_sky(RID p_env) const override { return {}; }
	virtual float environment_get_sky_custom_fov(RID p_env) const override { return 0; }
	virtual Basis environment_get_sky_orientation(RID p_env) const override { return {}; }
	virtual Color environment_get_bg_color(RID p_env) const override { return {}; }
	virtual float environment_get_bg_energy_multiplier(RID p_env) const override { return 0; }
	virtual float environment_get_bg_intensity(RID p_env) const override { return 0; }
	virtual int environment_get_canvas_max_layer(RID p_env) const override { return 0; }
	virtual RSE::EnvironmentAmbientSource environment_get_ambient_source(RID p_env) const override { return {}; }
	virtual Color environment_get_ambient_light(RID p_env) const override { return {}; }
	virtual float environment_get_ambient_light_energy(RID p_env) const override { return 0; }
	virtual float environment_get_ambient_sky_contribution(RID p_env) const override { return 0; }
	virtual RSE::EnvironmentReflectionSource environment_get_reflection_source(RID p_env) const override { return {}; }
	virtual void environment_set_tonemap(RID p_env, RSE::EnvironmentToneMapper p_tone_mapper, float p_exposure, float p_white) override {}
	virtual void environment_set_tonemap_agx_contrast(RID p_env, float p_agx_contrast) override {}
	virtual RSE::EnvironmentToneMapper environment_get_tone_mapper(RID p_env) const override { return {}; }
	virtual float environment_get_exposure(RID p_env) const override { return 0; }
	virtual float environment_get_white(RID p_env, bool p_limit_agx_white, float p_output_max_value) const override { return 0; }
	virtual void environment_set_fog(RID p_env, bool p_enable, const Color &p_light_color, float p_light_energy, float p_sun_scatter, float p_density, float p_height, float p_height_density, float p_aerial_perspective, float p_sky_affect, RSE::EnvironmentFogMode p_mode) override {}
	virtual bool environment_get_fog_enabled(RID p_env) const override { return false; }
	virtual RSE::EnvironmentFogMode environment_get_fog_mode(RID p_env) const override { return {}; }
	virtual Color environment_get_fog_light_color(RID p_env) const override { return {}; }
	virtual float environment_get_fog_light_energy(RID p_env) const override { return 0; }
	virtual float environment_get_fog_sun_scatter(RID p_env) const override { return 0; }
	virtual float environment_get_fog_density(RID p_env) const override { return 0; }
	virtual float environment_get_fog_height(RID p_env) const override { return 0; }
	virtual float environment_get_fog_height_density(RID p_env) const override { return 0; }
	virtual float environment_get_fog_aerial_perspective(RID p_env) const override { return 0; }
	virtual float environment_get_fog_sky_affect(RID p_env) const override { return 0; }
	virtual void environment_set_fog_depth(RID p_env, float p_curve, float p_begin, float p_end) override {}
	virtual float environment_get_fog_depth_curve(RID p_env) const override { return 0; }
	virtual float environment_get_fog_depth_begin(RID p_env) const override { return 0; }
	virtual float environment_get_fog_depth_end(RID p_env) const override { return 0; }
	virtual void environment_set_volumetric_fog(RID p_env, bool p_enable, float p_density, const Color &p_albedo, const Color &p_emission, float p_emission_energy, float p_anisotropy, float p_length, float p_detail_spread, float p_gi_inject, bool p_temporal_reprojection, float p_temporal_reprojection_amount, float p_ambient_inject, float p_sky_affect) override {}
	virtual bool environment_get_volumetric_fog_enabled(RID p_env) const override { return false; }
	virtual float environment_get_volumetric_fog_density(RID p_env) const override { return 0; }
	virtual Color environment_get_volumetric_fog_scattering(RID p_env) const override { return {}; }
	virtual Color environment_get_volumetric_fog_emission(RID p_env) const override { return {}; }
	virtual float environment_get_volumetric_fog_emission_energy(RID p_env) const override { return 0; }
	virtual float environment_get_volumetric_fog_anisotropy(RID p_env) const override { return 0; }
	virtual float environment_get_volumetric_fog_length(RID p_env) const override { return 0; }
	virtual float environment_get_volumetric_fog_detail_spread(RID p_env) const override { return 0; }
	virtual float environment_get_volumetric_fog_gi_inject(RID p_env) const override { return 0; }
	virtual float environment_get_volumetric_fog_sky_affect(RID p_env) const override { return 0; }
	virtual bool environment_get_volumetric_fog_temporal_reprojection(RID p_env) const override { return false; }
	virtual float environment_get_volumetric_fog_temporal_reprojection_amount(RID p_env) const override { return 0; }
	virtual float environment_get_volumetric_fog_ambient_inject(RID p_env) const override { return 0; }
	virtual void environment_set_volumetric_fog_volume_size(int p_size, int p_depth) override {}
	virtual void environment_set_volumetric_fog_filter_active(bool p_enable) override {}
	virtual void environment_set_glow(RID p_env, bool p_enable, Vector<float> p_levels, float p_intensity, float p_strength, float p_mix, float p_bloom_threshold, RSE::EnvironmentGlowBlendMode p_blend_mode, float p_hdr_bleed_threshold, float p_hdr_bleed_scale, float p_hdr_luminance_cap, float p_glow_map_strength, RID p_glow_map) override {}
	virtual bool environment_get_glow_enabled(RID p_env) const override { return false; }
	virtual Vector<float> environment_get_glow_levels(RID p_env) const override { return {}; }
	virtual float environment_get_glow_intensity(RID p_env) const override { return 0; }
	virtual float environment_get_glow_strength(RID p_env) const override { return 0; }
	virtual float environment_get_glow_bloom(RID p_env) const override { return 0; }
	virtual float environment_get_glow_mix(RID p_env) const override { return 0; }
	virtual RSE::EnvironmentGlowBlendMode environment_get_glow_blend_mode(RID p_env) const override { return {}; }
	virtual float environment_get_glow_hdr_bleed_threshold(RID p_env) const override { return 0; }
	virtual float environment_get_glow_hdr_luminance_cap(RID p_env) const override { return 0; }
	virtual float environment_get_glow_hdr_bleed_scale(RID p_env) const override { return 0; }
	virtual float environment_get_glow_map_strength(RID p_env) const override { return 0; }
	virtual RID environment_get_glow_map(RID p_env) const override { return {}; }
	virtual void environment_glow_set_use_bicubic_upscale(bool p_enable) override {}
	virtual void environment_set_ssr(RID p_env, bool p_enable, int p_max_steps, float p_fade_int, float p_fade_out, float p_depth_tolerance) override {}
	virtual bool environment_get_ssr_enabled(RID p_env) const override { return false; }
	virtual int environment_get_ssr_max_steps(RID p_env) const override { return 0; }
	virtual float environment_get_ssr_fade_in(RID p_env) const override { return 0; }
	virtual float environment_get_ssr_fade_out(RID p_env) const override { return 0; }
	virtual float environment_get_ssr_depth_tolerance(RID p_env) const override { return 0; }
	virtual void environment_set_ssr_half_size(bool p_half_size) override {}
	virtual void environment_set_ssr_roughness_quality(RSE::EnvironmentSSRRoughnessQuality p_quality) override {}
	virtual void environment_set_ssao(RID p_env, bool p_enable, float p_radius, float p_intensity, float p_power, float p_detail, float p_horizon, float p_sharpness, float p_light_affect, float p_ao_channel_affect) override {}
	virtual bool environment_get_ssao_enabled(RID p_env) const override { return false; }
	virtual float environment_get_ssao_radius(RID p_env) const override { return 0; }
	virtual float environment_get_ssao_intensity(RID p_env) const override { return 0; }
	virtual float environment_get_ssao_power(RID p_env) const override { return 0; }
	virtual float environment_get_ssao_detail(RID p_env) const override { return 0; }
	virtual float environment_get_ssao_horizon(RID p_env) const override { return 0; }
	virtual float environment_get_ssao_sharpness(RID p_env) const override { return 0; }
	virtual float environment_get_ssao_direct_light_affect(RID p_env) const override { return 0; }
	virtual float environment_get_ssao_ao_channel_affect(RID p_env) const override { return 0; }
	virtual void environment_set_ssao_quality(RSE::EnvironmentSSAOQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) override {}
	virtual void environment_set_ssil(RID p_env, bool p_enable, float p_radius, float p_intensity, float p_sharpness, float p_normal_rejection) override {}
	virtual bool environment_get_ssil_enabled(RID p_env) const override { return false; }
	virtual float environment_get_ssil_radius(RID p_env) const override { return 0; }
	virtual float environment_get_ssil_intensity(RID p_env) const override { return 0; }
	virtual float environment_get_ssil_sharpness(RID p_env) const override { return 0; }
	virtual float environment_get_ssil_normal_rejection(RID p_env) const override { return 0; }
	virtual void environment_set_ssil_quality(RSE::EnvironmentSSILQuality p_quality, bool p_half_size, float p_adaptive_target, int p_blur_passes, float p_fadeout_from, float p_fadeout_to) override {}
	virtual void environment_set_sdfgi(RID p_env, bool p_enable, int p_cascades, float p_min_cell_size, RSE::EnvironmentSDFGIYScale p_y_scale, bool p_use_occlusion, float p_bounce_feedback, bool p_read_sky, float p_energy, float p_normal_bias, float p_probe_bias) override {}
	virtual bool environment_get_sdfgi_enabled(RID p_env) const override { return false; }
	virtual int environment_get_sdfgi_cascades(RID p_env) const override { return 0; }
	virtual float environment_get_sdfgi_min_cell_size(RID p_env) const override { return 0; }
	virtual bool environment_get_sdfgi_use_occlusion(RID p_env) const override { return false; }
	virtual float environment_get_sdfgi_bounce_feedback(RID p_env) const override { return 0; }
	virtual bool environment_get_sdfgi_read_sky_light(RID p_env) const override { return false; }
	virtual float environment_get_sdfgi_energy(RID p_env) const override { return 0; }
	virtual float environment_get_sdfgi_normal_bias(RID p_env) const override { return 0; }
	virtual float environment_get_sdfgi_probe_bias(RID p_env) const override { return 0; }
	virtual RSE::EnvironmentSDFGIYScale environment_get_sdfgi_y_scale(RID p_env) const override { return {}; }
	virtual void environment_set_sdfgi_ray_count(RSE::EnvironmentSDFGIRayCount p_ray_count) override {}
	virtual void environment_set_sdfgi_frames_to_converge(RSE::EnvironmentSDFGIFramesToConverge p_frames) override {}
	virtual void environment_set_sdfgi_frames_to_update_light(RSE::EnvironmentSDFGIFramesToUpdateLight p_update) override {}
	virtual void environment_set_adjustment(RID p_env, bool p_enable, float p_brightness, float p_contrast, float p_saturation, bool p_use_1d_color_correction, RID p_color_correction) override {}
	virtual bool environment_get_adjustments_enabled(RID p_env) const override { return false; }
	virtual float environment_get_adjustments_brightness(RID p_env) const override { return 0; }
	virtual float environment_get_adjustments_contrast(RID p_env) const override { return 0; }
	virtual float environment_get_adjustments_saturation(RID p_env) const override { return 0; }
	virtual bool environment_get_use_1d_color_correction(RID p_env) const override { return false; }
	virtual RID environment_get_color_correction(RID p_env) const override { return {}; }
	virtual Ref<Image> environment_bake_panorama(RID p_env, bool p_bake_irradiance, const Size2i &p_size) override { return {}; }
	virtual bool is_environment(RID p_environment) const override { return false; }
	virtual void screen_space_roughness_limiter_set_active(bool p_enable, float p_amount, float p_limit) override {}
	virtual void sub_surface_scattering_set_quality(RSE::SubSurfaceScatteringQuality p_quality) override {}
	virtual void sub_surface_scattering_set_scale(float p_scale, float p_depth_scale) override {}
	virtual void positional_soft_shadow_filter_set_quality(RSE::ShadowQuality p_quality) override {}
	virtual void directional_soft_shadow_filter_set_quality(RSE::ShadowQuality p_quality) override {}
	virtual Ref<RenderSceneBuffers> render_buffers_create() override { return {}; }
	virtual void gi_set_use_half_resolution(bool p_enable) override {}
	virtual void set_debug_draw_mode(RSE::ViewportDebugDraw p_debug_draw) override {}
	virtual TypedArray<Image> bake_render_uv2(RID p_base, const TypedArray<RID> &p_material_overrides, const Size2i &p_image_size) override { return {}; }
	virtual PackedByteArray bake_render_area_light_atlas(const TypedArray<RID> &p_area_light_textures, const TypedArray<Rect2> &p_area_light_atlas_texture_rects, const Size2i &p_size, int p_mipmaps) override { return {}; }
	virtual void voxel_gi_set_quality(RSE::VoxelGIQuality) override {}
	virtual void sdfgi_set_debug_probe_select(const Vector3 &p_position, const Vector3 &p_dir) override {}
	virtual void render_empty_scene(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_scenario, RID p_shadow_atlas, float p_window_output_max_value) override {}
	virtual void render_camera(const Ref<RenderSceneBuffers> &p_render_buffers, RID p_camera, RID p_scenario, RID p_viewport, Size2 p_viewport_size, uint32_t p_jitter_phase_count, float p_mesh_lod_threshold, RID p_shadow_atlas, float p_window_output_max_value, RenderingServerTypes::RenderInfo *r_render_info) override {}
	virtual void update() override {}
	virtual void render_probes() override {}
	virtual void update_visibility_notifiers() override {}
	virtual void decals_set_filter(RSE::DecalFilter p_filter) override {}
	virtual void light_projectors_set_filter(RSE::LightProjectorFilter p_filter) override {}
	virtual void lightmaps_set_bicubic_filter(bool p_enable) override {}
	virtual void material_set_use_debanding(bool p_enable) override {}
	virtual bool free(RID p_rid) override { return false; }
	virtual void update_interpolation_tick(bool p_process) override {}
	virtual void set_physics_interpolation_enabled(bool p_enabled) override {}
	virtual void tick() override {}
	virtual void pre_draw(bool p_will_draw) override {}
};
```

`file_access_psp.h`:

```cpp
#pragma once

#include "core/io/file_access.h"

// File access straight on sceIo. Each sceIoRead/sceIoLseek costs a kernel call and a trip to
// the Memory Stick driver, and Godot reads resources a few bytes at a time, so reads go
// through a read-ahead buffer and small writes are gathered.
class FileAccessPSP : public FileAccess {
	GDSOFTCLASS(FileAccessPSP, FileAccess);

	static constexpr uint32_t BUFFER_SIZE = 8192;

	mutable int fd = -1;
	bool prefetched = false; // The file needs no descriptor while its data is in memory.
	int flags = 0;
	uint64_t length = 0;
	mutable uint64_t position = 0; // Logical position.
	mutable int64_t fd_position = 0; // Where the kernel's file pointer is.
	mutable uint8_t *buffer = nullptr;
	mutable uint64_t buffer_start = 0;
	mutable uint32_t buffer_size = 0; // Valid bytes: read ahead, or not yet written.
	mutable bool buffer_dirty = false;
	mutable bool eof = false;
	mutable Error last_error = OK;
	String path;
	String path_src;

	bool _seek_fd(int64_t p_position) const;
	bool _flush_buffer() const;
	int _read(uint8_t *p_dst, uint32_t p_size) const;
	void _close();

public:
	virtual Error open_internal(const String &p_path, int p_mode_flags) override;
	// Reads a whole file into memory, in the background. The Memory Stick is slow, and every read of the
	// main thread stops the picture. Call before any other thread runs.
	static void start_prefetch(const char *p_path, uint32_t p_min_free);
	static bool stop_prefetch(); // Frees the memory. False if there was none.

	virtual bool is_open() const override { return fd >= 0 || prefetched; }

	virtual String get_path() const override { return path_src; }
	virtual String get_path_absolute() const override { return path; }

	virtual void seek(uint64_t p_position) override;
	virtual void seek_end(int64_t p_position = 0) override;
	virtual uint64_t get_position() const override { return position; }
	virtual uint64_t get_length() const override { return length; }

	virtual bool eof_reached() const override { return eof; }
	virtual uint64_t get_buffer(uint8_t *p_dst, uint64_t p_length) const override;
	virtual Error get_error() const override { return last_error; }

	virtual Error resize(int64_t p_length) override;
	virtual void flush() override;
	virtual bool store_buffer(const uint8_t *p_src, uint64_t p_length) override;

	virtual bool file_exists(const String &p_path) override;

	virtual uint64_t _get_modified_time(const String &p_file) override;
	virtual uint64_t _get_access_time(const String &p_file) override;
	virtual int64_t _get_size(const String &p_file) override;
	virtual BitField<FileAccess::UnixPermissionFlags> _get_unix_permissions(const String &p_file) override { return 0; }
	virtual Error _set_unix_permissions(const String &p_file, BitField<FileAccess::UnixPermissionFlags> p_permissions) override { return ERR_UNAVAILABLE; }

	virtual bool _get_hidden_attribute(const String &p_file) override { return false; }
	virtual Error _set_hidden_attribute(const String &p_file, bool p_hidden) override { return ERR_UNAVAILABLE; }
	virtual bool _get_read_only_attribute(const String &p_file) override { return false; }
	virtual Error _set_read_only_attribute(const String &p_file, bool p_ro) override { return ERR_UNAVAILABLE; }

	virtual void close() override { _close(); }

	virtual ~FileAccessPSP() { _close(); }
};
```

`audio_driver_psp.h`:

```cpp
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
```

`os_psp.h`:

```cpp
#pragma once

#include "core/os/os.h"

#include <psptypes.h>

class AudioDriverPSP;

class OS_PSP : public OS {
	MainLoop *main_loop = nullptr;
	AudioDriverPSP *audio_driver = nullptr;

	static String base_path; // Directory of the EBOOT, e.g. "ms0:/PSP/GAME/mygame".

	void _poll_joypad();
	uint32_t last_buttons = 0;
	int last_axis[2] = { 0, 0 };

public:
	static OS_PSP *get_singleton() { return static_cast<OS_PSP *>(OS::get_singleton()); }

	// sceIo knows no "." or "..", and its relative paths depend on a per-thread directory.
	static String absolute_path(const String &p_path);
	static String get_base_path() { return base_path; }
	static void set_base_path(const String &p_path) { base_path = p_path; }
	static uint64_t to_unix_time(const ScePspDateTime &p_time);

	virtual void initialize() override;
	virtual void initialize_joypads() override;
	virtual void set_main_loop(MainLoop *p_main_loop) override { main_loop = p_main_loop; }
	virtual MainLoop *get_main_loop() const override { return main_loop; }
	virtual void delete_main_loop() override;
	virtual void finalize() override;
	virtual void finalize_core() override {}
	virtual bool _check_internal_feature_support(const String &p_feature) override;

	void run();

	virtual Vector<String> get_video_adapter_driver_info() const override { return Vector<String>(); }
	virtual String get_stdin_string(int64_t p_buffer_size = 1024) override { return ""; }
	virtual PackedByteArray get_stdin_buffer(int64_t p_buffer_size = 1024) override { return PackedByteArray(); }
	virtual Error get_entropy(uint8_t *r_buffer, int p_bytes) override;
	virtual void alert(const String &p_alert, const String &p_title = "ALERT!") override;

	virtual Error execute(const String &p_path, const List<String> &p_arguments, String *r_pipe = nullptr, int *r_exitcode = nullptr, bool p_read_stderr = false, Mutex *p_pipe_mutex = nullptr, bool p_open_console = false) override { return ERR_UNAVAILABLE; }
	virtual Error create_process(const String &p_path, const List<String> &p_arguments, ProcessID *r_child_id = nullptr, bool p_open_console = false) override { return ERR_UNAVAILABLE; }
	virtual Error kill(const ProcessID &p_pid) override { return ERR_UNAVAILABLE; }
	virtual int get_process_id() const override { return 1; }
	virtual bool is_process_running(const ProcessID &p_pid) const override { return false; }
	virtual int get_process_exit_code(const ProcessID &p_pid) const override { return -1; }

	virtual bool has_environment(const String &p_var) const override;
	virtual String get_environment(const String &p_var) const override;
	virtual void set_environment(const String &p_var, const String &p_value) const override;
	virtual void unset_environment(const String &p_var) const override;

	virtual String get_name() const override { return "PSP"; }
	virtual String get_distribution_name() const override { return "PSP"; }
	virtual String get_version() const override;
	virtual String get_model_name() const override;
	virtual String get_locale() const override;
	virtual int get_processor_count() const override { return 1; }
	virtual String get_processor_name() const override { return "Allegrex 333 MHz"; }
	virtual Dictionary get_memory_info() const override;

	virtual DateTime get_datetime(bool p_utc = false) const override;
	virtual TimeZoneInfo get_time_zone_info() const override;
	virtual double get_unix_time() const override;
	virtual void delay_usec(uint32_t p_usec) const override;
	virtual uint64_t get_ticks_usec() const override;

	virtual String get_executable_path() const override;
	virtual String get_data_path() const override { return base_path; }
	virtual String get_config_path() const override { return base_path; }
	virtual String get_cache_path() const override { return base_path; }
	virtual String get_temp_path() const override { return base_path; }
	virtual String get_user_data_dir(const String &p_user_dir) const override;

	OS_PSP();
	~OS_PSP();
};
```

`display_server_psp.h`:

```cpp
#pragma once

#include "servers/display/display_server_headless.h"

// One fixed 480x272 window that covers the LCD.
class DisplayServerPSP : public DisplayServerHeadless {
	Callable rect_changed_callback;
	Callable window_event_callback;
	ObjectID attached_instance;
	bool close_sent = false;

	static volatile bool close_requested;

	static Vector<String> get_rendering_drivers_func();
	static DisplayServer *create_func(const String &p_rendering_driver, DisplayServerEnums::WindowMode p_mode, DisplayServerEnums::VSyncMode p_vsync_mode, uint32_t p_flags, const Vector2i *p_position, const Vector2i &p_resolution, int p_screen, DisplayServerEnums::Context p_context, int64_t p_parent_window, Error &r_error);

public:
	static constexpr int WIDTH = 480;
	static constexpr int HEIGHT = 272;

	static void register_psp_driver();
	// Full screen text, for errors that end the game.
	static void show_message(const String &p_message);
	// Called from the exit callback thread.
	static void request_close() { close_requested = true; }

	virtual String get_name() const override { return "PSP"; }

	virtual int get_screen_count() const override { return 1; }
	virtual Size2i screen_get_size(int p_screen = DisplayServerEnums::SCREEN_OF_MAIN_WINDOW) const override { return Size2i(WIDTH, HEIGHT); }
	virtual Rect2i screen_get_usable_rect(int p_screen = DisplayServerEnums::SCREEN_OF_MAIN_WINDOW) const override { return Rect2i(0, 0, WIDTH, HEIGHT); }
	virtual int screen_get_dpi(int p_screen = DisplayServerEnums::SCREEN_OF_MAIN_WINDOW) const override { return 128; }
	virtual float screen_get_refresh_rate(int p_screen = DisplayServerEnums::SCREEN_OF_MAIN_WINDOW) const override { return 59.94f; }

	virtual Vector<DisplayServerEnums::WindowID> get_window_list() const override;
	virtual void window_attach_instance_id(ObjectID p_instance, DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) override { attached_instance = p_instance; }
	virtual ObjectID window_get_attached_instance_id(DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) const override { return attached_instance; }
	virtual void window_set_rect_changed_callback(const Callable &p_callable, DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) override;
	virtual void window_set_window_event_callback(const Callable &p_callable, DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) override { window_event_callback = p_callable; }
	virtual int window_get_current_screen(DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) const override { return 0; }
	virtual void window_set_size(const Size2i p_size, DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) override {}
	virtual DisplayServerEnums::WindowMode window_get_mode(DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) const override { return DisplayServerEnums::WINDOW_MODE_FULLSCREEN; }
	virtual void window_set_vsync_mode(DisplayServerEnums::VSyncMode p_vsync_mode, DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) override;
	virtual DisplayServerEnums::VSyncMode window_get_vsync_mode(DisplayServerEnums::WindowID p_window) const override;
	virtual bool window_can_draw(DisplayServerEnums::WindowID p_window = DisplayServerEnums::MAIN_WINDOW_ID) const override { return true; }
	virtual bool can_any_window_draw() const override { return true; }

	virtual void process_events() override;

	DisplayServerPSP(DisplayServerEnums::VSyncMode p_vsync_mode);

private:
	DisplayServerEnums::VSyncMode vsync_mode = DisplayServerEnums::VSYNC_ENABLED;
};
```

`ftmodule_psp.h`:

```cpp
// The FreeType modules in the program, instead of <freetype/config/ftmodule.h>. This one is
// included more than once. Only TrueType fonts work, without automatic hinting.

FT_USE_MODULE( FT_Driver_ClassRec, tt_driver_class )
FT_USE_MODULE( FT_Module_Class, sfnt_module_class )
FT_USE_MODULE( FT_Renderer_Class, ft_smooth_renderer_class )
```

`platform_config.h`:

```cpp
#pragma once

#include <alloca.h>
```

## 17. Build profiles: `*.gdbuild`

Complete. JSON.

`psp.gdbuild`:

```json
{"disabled_classes": ["AESContext", "AStar3D", "AcceptDialog", "AnimationNode", "AnimationNodeAdd2",
"AnimationNodeAdd3", "AnimationNodeAnimation", "AnimationNodeBlend2", "AnimationNodeBlend3",
"AnimationNodeBlendSpace1D", "AnimationNodeBlendSpace2D", "AnimationNodeBlendTree", "AnimationNodeExtension",
"AnimationNodeObserver", "AnimationNodeObserverBlendSpace", "AnimationNodeObserverOneShot",
"AnimationNodeObserverTransition", "AnimationNodeOneShot", "AnimationNodeOutput", "AnimationNodeStateMachine",
"AnimationNodeStateMachinePlayback", "AnimationNodeStateMachineTransition", "AnimationNodeSub2",
"AnimationNodeSync", "AnimationNodeTimeScale", "AnimationNodeTimeSeek", "AnimationNodeTransition",
"AnimationRootNode", "AnimationTree", "AspectRatioContainer", "AudioEffectCapture", "AudioEffectChorus",
"AudioEffectEQ10", "AudioEffectEQ21", "AudioEffectPhaser", "AudioEffectPitchShift", "AudioEffectRecord",
"AudioEffectSpectrumAnalyzer", "AudioEffectSpectrumAnalyzerInstance", "AudioSample", "AudioSamplePlayback",
"AudioStreamGenerator", "AudioStreamGeneratorPlayback", "AudioStreamMicrophone", "BaseMaterial3D",
"BlitMaterial", "BoneMap", "BoxMesh", "CameraAttributes", "CameraAttributesPhysical",
"CameraAttributesPractical", "CameraFeed", "CameraServer", "CameraTexture", "CapsuleMesh", "CodeEdit",
"CodeHighlighter", "ColorPalette", "ColorPicker", "ColorPickerButton", "Compositor", "CompositorEffect",
"CompressedCubemap", "CompressedCubemapArray", "CompressedTexture2DArray", "CompressedTexture3D",
"CompressedTextureLayered", "ConfirmationDialog", "Crypto", "CryptoKey", "Cubemap", "CubemapArray",
"CurveXYZTexture", "CylinderMesh", "DPITexture", "DTLSServer", "DirectionalLight2D", "DrawableTexture2D",
"EngineProfiler", "Environment", "ExternalTexture", "FileDialog", "FogMaterial", "FoldableContainer",
"FoldableGroup", "FuzzySearch", "FuzzySearchMatch", "GDExtension", "GPUParticles2D", "GradientTexture1D",
"GraphEdit", "GraphElement", "GraphFrame", "GraphNode", "HMACContext", "HSplitContainer", "HTTPClient",
"HTTPRequest", "HashingContext", "IP", "ImageFormatLoaderExtension", "ImageTexture3D", "ImageTextureLayered",
"ImmediateMesh", "ImporterMesh", "InputEventGesture", "InputEventMIDI", "InputEventMagnifyGesture",
"InputEventPanGesture", "InstancePlaceholder", "ItemList", "Light2D", "LightOccluder2D", "LightmapGIData",
"LinkButton", "MenuBar", "MenuButton", "MeshConvexDecompositionSettings", "MeshDataTool", "MeshLibrary",
"MeshTexture", "MissingNode", "MovieWriter", "MultiplayerAPI", "MultiplayerAPIExtension", "MultiplayerPeer",
"MultiplayerPeerExtension", "NativeMenu", "ORMMaterial3D", "OccluderPolygon2D", "OptionButton", "PCKPacker",
"PackedDataContainer", "PackedDataContainerRef", "PacketPeer", "PacketPeerDTLS", "PacketPeerExtension",
"PacketPeerStream", "PacketPeerUDP", "PanoramaSkyMaterial", "ParticleProcessMaterial", "PhysicalBone2D",
"PhysicalSkyMaterial", "PhysicsDirectBodyState2DExtension", "PhysicsDirectSpaceState2DExtension",
"PhysicsServer2DExtension", "PhysicsServer2DManager", "PlaceholderCubemap", "PlaceholderCubemapArray",
"PlaceholderMaterial", "PlaceholderMesh", "PlaceholderTexture2DArray", "PlaceholderTexture3D",
"PlaceholderTextureLayered", "PlaneMesh", "PointLight2D", "PointMesh", "PolygonPathFinder", "PopupMenu",
"PortableCompressedTexture2D", "PrimitiveMesh", "PrismMesh", "ProceduralSkyMaterial", "QuadMesh",
"RDAttachmentFormat", "RDFramebufferPass", "RDPipelineColorBlendState", "RDPipelineColorBlendStateAttachment",
"RDPipelineDepthStencilState", "RDPipelineMultisampleState", "RDPipelineRasterizationState",
"RDPipelineSpecializationConstant", "RDSamplerState", "RDShaderFile", "RDShaderSPIRV", "RDShaderSource",
"RDTextureFormat", "RDTextureView", "RDUniform", "RDVertexAttribute", "RegEx", "RegExMatch", "RenderData",
"RenderDataExtension", "RenderSceneBuffers", "RenderSceneBuffersConfiguration", "RenderSceneBuffersExtension",
"RenderSceneData", "RenderSceneDataExtension", "RibbonTrailMesh", "ScriptExtension",
"ScriptLanguageExtension", "ShaderGlobalsOverride", "ShaderInclude", "ShaderIncludeDB",
"SkeletonModification2D", "SkeletonModification2DCCDIK", "SkeletonModification2DFABRIK",
"SkeletonModification2DJiggle", "SkeletonModification2DLookAt", "SkeletonModification2DPhysicalBones",
"SkeletonModification2DStackHolder", "SkeletonModification2DTwoBoneIK", "SkeletonModificationStack2D",
"SkeletonProfile", "SkeletonProfileHumanoid", "Sky", "SocketServer", "SphereMesh", "SpinBox",
"SplitContainer", "StandardMaterial3D", "StatusIndicator", "StreamPeerExtension", "StreamPeerGZIP",
"StreamPeerSocket", "StreamPeerTCP", "StreamPeerTLS", "StreamPeerUDS", "SurfaceTool", "SyntaxHighlighter",
"SystemFont", "TCPServer", "TLSOptions", "TabBar", "TabContainer", "TextEdit", "TextMesh", "TextServerDummy",
"TextServerExtension", "Texture2DArray", "Texture2DArrayRD", "Texture2DRD", "Texture3D", "Texture3DRD",
"TextureCubemapArrayRD", "TextureCubemapRD", "TextureLayered", "TextureLayeredRD", "TorusMesh", "Tree",
"TreeItem", "TriangleMesh", "TubeTrailMesh", "UDPServer", "UDSServer", "UndoRedo", "VSplitContainer",
"VideoStream", "VideoStreamPlayback", "VideoStreamPlayer", "VirtualJoystick", "VisualShader",
"WorldEnvironment", "X509Certificate", "XMLParser"]}
```

`psp_3d.gdbuild`:

```json
{"disabled_classes": ["AESContext", "AStar3D", "AcceptDialog", "AimModifier3D", "AnimationNode",
"AnimationNodeAdd2", "AnimationNodeAdd3", "AnimationNodeAnimation", "AnimationNodeBlend2",
"AnimationNodeBlend3", "AnimationNodeBlendSpace1D", "AnimationNodeBlendSpace2D", "AnimationNodeBlendTree",
"AnimationNodeExtension", "AnimationNodeObserver", "AnimationNodeObserverBlendSpace",
"AnimationNodeObserverOneShot", "AnimationNodeObserverTransition", "AnimationNodeOneShot",
"AnimationNodeOutput", "AnimationNodeStateMachine", "AnimationNodeStateMachinePlayback",
"AnimationNodeStateMachineTransition", "AnimationNodeSub2", "AnimationNodeSync", "AnimationNodeTimeScale",
"AnimationNodeTimeSeek", "AnimationNodeTransition", "AnimationRootNode", "AnimationTree", "AreaLight3D",
"ArrayOccluder3D", "AspectRatioContainer", "AudioEffectCapture", "AudioEffectChorus", "AudioEffectEQ10",
"AudioEffectEQ21", "AudioEffectPhaser", "AudioEffectPitchShift", "AudioEffectRecord",
"AudioEffectSpectrumAnalyzer", "AudioEffectSpectrumAnalyzerInstance", "AudioSample", "AudioSamplePlayback",
"AudioStreamGenerator", "AudioStreamGeneratorPlayback", "AudioStreamMicrophone", "BlitMaterial",
"BoneAttachment3D", "BoneConstraint3D", "BoneMap", "BoneTwistDisperser3D", "BoxOccluder3D", "CCDIK3D",
"CameraAttributes", "CameraAttributesPhysical", "CameraAttributesPractical", "CameraFeed", "CameraServer",
"CameraTexture", "ChainIK3D", "CodeEdit", "CodeHighlighter", "ColorPalette", "ColorPicker",
"ColorPickerButton", "Compositor", "CompositorEffect", "CompressedCubemap", "CompressedCubemapArray",
"CompressedTexture3D", "ConfirmationDialog", "ConvertTransformModifier3D", "CopyTransformModifier3D",
"Crypto", "CryptoKey", "Cubemap", "CubemapArray", "CurveXYZTexture", "DPITexture", "DTLSServer", "Decal",
"DirectionalLight2D", "DrawableTexture2D", "EngineProfiler", "ExternalTexture", "FABRIK3D", "FileDialog",
"FogMaterial", "FogVolume", "FoldableContainer", "FoldableGroup", "FuzzySearch", "FuzzySearchMatch",
"GDExtension", "GPUParticles2D", "GPUParticles3D", "GPUParticlesAttractor3D", "GPUParticlesAttractorBox3D",
"GPUParticlesAttractorSphere3D", "GPUParticlesAttractorVectorField3D", "GPUParticlesCollision3D",
"GPUParticlesCollisionBox3D", "GPUParticlesCollisionHeightField3D", "GPUParticlesCollisionSDF3D",
"GPUParticlesCollisionSphere3D", "GradientTexture1D", "GraphEdit", "GraphElement", "GraphFrame", "GraphNode",
"HMACContext", "HSplitContainer", "HTTPClient", "HTTPRequest", "HashingContext", "IKModifier3D", "IP",
"ImageFormatLoaderExtension", "ImageTexture3D", "ImporterMesh", "ImporterMeshInstance3D", "InputEventGesture",
"InputEventMIDI", "InputEventMagnifyGesture", "InputEventPanGesture", "InstancePlaceholder", "ItemList",
"IterateIK3D", "JacobianIK3D", "JointLimitation3D", "JointLimitationCone3D", "Light2D", "LightOccluder2D",
"Lightmapper", "LimitAngularVelocityModifier3D", "LineBase3D", "LinkButton", "LookAtModifier3D", "MenuBar",
"MenuButton", "MeshConvexDecompositionSettings", "MeshDataTool", "MeshLibrary", "MeshTexture", "MissingNode",
"ModifierBoneTarget3D", "MovieWriter", "MultiplayerAPI", "MultiplayerAPIExtension", "MultiplayerPeer",
"MultiplayerPeerExtension", "NativeMenu", "Occluder3D", "OccluderInstance3D", "OccluderPolygon2D",
"OptionButton", "PCKPacker", "PackedDataContainer", "PackedDataContainerRef", "PacketPeer", "PacketPeerDTLS",
"PacketPeerExtension", "PacketPeerStream", "PacketPeerUDP", "PanoramaSkyMaterial", "ParticleProcessMaterial",
"PhysicalBone2D", "PhysicalSkyMaterial", "PhysicsDirectBodyState2DExtension",
"PhysicsDirectSpaceState2DExtension", "PhysicsServer2DExtension", "PhysicsServer2DManager",
"PlaceholderCubemap", "PlaceholderCubemapArray", "PlaceholderMaterial", "PlaceholderMesh",
"PlaceholderTexture2DArray", "PlaceholderTexture3D", "PlaceholderTextureLayered", "PointLight2D",
"PolygonOccluder3D", "PolygonPathFinder", "PopupMenu", "PortableCompressedTexture2D", "ProceduralSkyMaterial",
"QuadOccluder3D", "RDAttachmentFormat", "RDFramebufferPass", "RDPipelineColorBlendState",
"RDPipelineColorBlendStateAttachment", "RDPipelineDepthStencilState", "RDPipelineMultisampleState",
"RDPipelineRasterizationState", "RDPipelineSpecializationConstant", "RDSamplerState", "RDShaderFile",
"RDShaderSPIRV", "RDShaderSource", "RDTextureFormat", "RDTextureView", "RDUniform", "RDVertexAttribute",
"RegEx", "RegExMatch", "RenderData", "RenderDataExtension", "RenderSceneBuffersExtension", "RenderSceneData",
"RenderSceneDataExtension", "RetargetModifier3D", "RibbonTrailMesh", "RootMotionView", "ScriptExtension",
"ScriptLanguageExtension", "ShaderGlobalsOverride", "ShaderInclude", "ShaderIncludeDB", "Skeleton3D",
"SkeletonIK3D", "SkeletonModification2D", "SkeletonModification2DCCDIK", "SkeletonModification2DFABRIK",
"SkeletonModification2DJiggle", "SkeletonModification2DLookAt", "SkeletonModification2DPhysicalBones",
"SkeletonModification2DStackHolder", "SkeletonModification2DTwoBoneIK", "SkeletonModificationStack2D",
"SkeletonModifier3D", "SkeletonProfile", "SkeletonProfileHumanoid", "Skin", "SkinReference", "Sky",
"SocketServer", "SphereOccluder3D", "SpinBox", "SplineIK3D", "SplitContainer", "SpringBoneCollision3D",
"SpringBoneCollisionCapsule3D", "SpringBoneCollisionPlane3D", "SpringBoneCollisionSphere3D",
"SpringBoneSimulator3D", "StatusIndicator", "StreamPeerExtension", "StreamPeerGZIP", "StreamPeerSocket",
"StreamPeerTCP", "StreamPeerTLS", "StreamPeerUDS", "SyntaxHighlighter", "SystemFont", "TCPServer",
"TLSOptions", "TabBar", "TabContainer", "TextEdit", "TextMesh", "TextServerDummy", "TextServerExtension",
"Texture2DArrayRD", "Texture2DRD", "Texture3D", "Texture3DRD", "TextureCubemapArrayRD", "TextureCubemapRD",
"TextureLayeredRD", "Trail3D", "Tree", "TreeItem", "TriangleMesh", "TubeTrailMesh", "TwoBoneIK3D",
"UDPServer", "UDSServer", "UndoRedo", "VSplitContainer", "VideoStream", "VideoStreamPlayback",
"VideoStreamPlayer", "VirtualJoystick", "VisualShader", "VoxelGI", "VoxelGIData", "X509Certificate",
"XMLParser"], "disabled_build_options": {"disable_3d": false, "module_bcdec_enabled": true}}
```

`psp_full.gdbuild`:

```json
{"disabled_classes": ["AudioStreamMicrophone", "BaseMaterial3D", "BoneMap", "CameraAttributes",
"CameraAttributesPhysical", "CameraAttributesPractical", "CameraFeed", "CameraServer", "CameraTexture",
"CodeEdit", "CodeHighlighter", "ColorPalette", "ColorPicker", "ColorPickerButton", "Compositor",
"CompositorEffect", "CompressedCubemap", "CompressedCubemapArray", "CompressedTexture2DArray",
"CompressedTexture3D", "Cubemap", "CubemapArray", "CurveXYZTexture", "DrawableTexture2D", "ExternalTexture",
"FileDialog", "FogMaterial", "GDExtension", "GPUParticles2D", "GradientTexture1D", "GraphEdit",
"GraphElement", "GraphFrame", "GraphNode", "HTTPRequest", "ImporterMesh", "LightmapGIData", "MenuBar",
"MeshDataTool", "MovieWriter", "MultiplayerAPIExtension", "MultiplayerPeerExtension", "NativeMenu",
"ORMMaterial3D", "PacketPeerExtension", "PacketPeerStream", "PacketPeerUDP", "PanoramaSkyMaterial",
"ParticleProcessMaterial", "PhysicalBone2D", "PhysicalSkyMaterial", "PhysicsDirectBodyState2DExtension",
"PhysicsDirectSpaceState2DExtension", "PhysicsServer2DExtension", "PhysicsServer2DManager",
"PlaceholderCubemap", "PlaceholderCubemapArray", "PlaceholderMaterial", "PlaceholderTexture2DArray",
"PlaceholderTexture3D", "ProceduralSkyMaterial", "RDAttachmentFormat", "RDFramebufferPass",
"RDPipelineColorBlendState", "RDPipelineColorBlendStateAttachment", "RDPipelineDepthStencilState",
"RDPipelineMultisampleState", "RDPipelineRasterizationState", "RDPipelineSpecializationConstant",
"RDSamplerState", "RDShaderFile", "RDShaderSPIRV", "RDShaderSource", "RDTextureFormat", "RDTextureView",
"RDUniform", "RDVertexAttribute", "RenderDataExtension", "RenderSceneBuffersExtension",
"RenderSceneDataExtension", "ScriptExtension", "ScriptLanguageExtension", "ShaderInclude",
"SkeletonModification2D", "SkeletonModification2DCCDIK", "SkeletonModification2DFABRIK",
"SkeletonModification2DJiggle", "SkeletonModification2DLookAt", "SkeletonModification2DPhysicalBones",
"SkeletonModification2DStackHolder", "SkeletonModification2DTwoBoneIK", "SkeletonModificationStack2D",
"SkeletonProfile", "SkeletonProfileHumanoid", "Sky", "SocketServer", "StandardMaterial3D",
"StreamPeerExtension", "StreamPeerSocket", "StreamPeerTCP", "StreamPeerUDS", "SurfaceTool",
"SyntaxHighlighter", "TCPServer", "TextEdit", "TextServerDummy", "TextServerExtension", "Texture2DArray",
"Texture2DArrayRD", "Texture2DRD", "Texture3D", "UDPServer", "UDSServer", "VideoStream",
"VideoStreamPlayback", "VideoStreamPlayer", "VirtualJoystick", "VisualShader"]}
```

## 18. Loading one file per frame: `loader.gd`

Complete, from the example game.

```gdscript
class_name GardenLoader
extends RefCounted
## Loads a scene one resource at a time, so that something can move on the screen meanwhile.
## The PSP has no loading threads. Whatever is still in the engine's cache costs nothing.

var path: String
var loaded := 0
var reused := 0
var slowest_msec := 0
var failed := false

var _pending: Array[String] = [] # A stack.
var _expanded := {}
var _keep: Array[Resource] = [] # Until the scene holds them.

func _init(scene: String) -> void:
	path = scene
	_pending.append(scene)

## Loads one more resource. Returns the scene once everything is there.
func step() -> PackedScene:
	while not _pending.is_empty():
		var next := _pending[-1]
		if not _expanded.has(next):
			_expanded[next] = true
			if ResourceLoader.has_cached(next):
				# Its dependencies are in memory too.
				_pending.pop_back()
				_keep.append(ResourceLoader.load(next))
				reused += 1
				if _pending.is_empty():
					return _keep[-1]
				continue
			for dependency in ResourceLoader.get_dependencies(next):
				var file := dependency.get_slice("::", 2) if dependency.contains("::") else dependency
				if file and not _expanded.has(file):
					_pending.append(file)
			if _pending[-1] != next:
				continue
		_pending.pop_back()
		if ResourceLoader.has_cached(next) and not _pending.is_empty():
			continue
		var start := Time.get_ticks_msec()
		var resource := ResourceLoader.load(next)
		if not resource:
			failed = true
			printerr("Can't load %s, %d KB free." % [next, OS.get_memory_info().available / 1024])
			_pending.clear()
			_keep.clear()
			return null
		if resource is Mesh:
			# Makes the renderer convert it now, not all of them together when the scene appears.
			var node := MeshInstance3D.new()
			node.mesh = resource
			node.free()
		_keep.append(resource)
		slowest_msec = maxi(slowest_msec, Time.get_ticks_msec() - start)
		loaded += 1
		return _keep[-1] if _pending.is_empty() else null
	return null

## A guess, new dependencies turn up on the way.
func progress() -> float:
	return float(_expanded.size() - _pending.size()) / maxi(_expanded.size(), 1)
```

## 19. Test of the double precision arithmetic: `tests/softfp_test.cpp`

Complete. `run_tests.py` expects it in `platform/psp/tests`.

```cpp
// Compares softfp_psp.cpp to the FPU of a PC:
//
//   g++ -O2 -std=c++17 -o softfp_test platform/psp/tests/softfp_test.cpp && ./softfp_test

#define SOFTFP_TEST
#include "../softfp_psp.cpp"

#include <cstdio>

static uint64_t seed = 88172645463325252ull;
static uint64_t next_random() {
	seed ^= seed << 13;
	seed ^= seed >> 7;
	seed ^= seed << 17;
	return seed;
}

static int failures = 0;
static void check(const char *p_name, uint64_t p_a, uint64_t p_b, uint64_t p_got, uint64_t p_expected, uint64_t p_inf) {
	const uint64_t abs = p_inf | (p_inf - 1);
	const bool both_nan = (p_got & abs) > p_inf && (p_expected & abs) > p_inf;
	if (p_got != p_expected && !(p_inf && both_nan) && failures++ < 20) {
		printf("%s(%016llx, %016llx) = %016llx, expected %016llx\n", p_name, (unsigned long long)p_a, (unsigned long long)p_b, (unsigned long long)p_got, (unsigned long long)p_expected);
	}
}

static uint64_t operand(uint64_t p_other) {
	static const uint64_t edges[] = {
		0, 1, 2, FRACTION, IMPLICIT, IMPLICIT + 1, INF - 1, INF, INF + 1, QNAN, 0x3FF0000000000000ull, 0x3FF0000000000001ull,
		0x3FEFFFFFFFFFFFFFull, 0x4000000000000000ull, 0x36A0000000000000ull, 0x3690000000000000ull, 0x3690000000000001ull,
		0x380FFFFFFFFFFFFFull, 0x47EFFFFFF0000000ull, 0x47EFFFFFEFFFFFFFull, 0x41DFFFFFFFC00000ull, 0x41E0000000000000ull,
		0x41EFFFFFFFE00000ull, 0x41F0000000000000ull, 0x43E0000000000000ull, 0x43DFFFFFFFFFFFFFull, 0x43F0000000000000ull
	};
	const uint64_t r = next_random();
	const uint64_t kind = next_random() >> 60;
	switch (kind) {
		case 0:
			return edges[r % (sizeof(edges) / 8)] | (r & SIGN);
		case 1: // Close to the other operand: cancellation, ties.
			return p_other ^ (r & 7) ^ (r & SIGN);
		case 2: // Subnormal, or nearly.
			return (r & (SIGN | FRACTION)) | ((r >> 52 & 1) << 52);
		case 3: // Few bits: ties in products and sums.
			return r & 0xFFFFE00000000000ull;
		case 4: // Exponents near the other operand.
			return (p_other & INF) + ((r & 0x3F) << 52) + (r >> 12);
		case 5:
		case 6: // Around the range of floats and integers.
			return (r & SIGN) | (((uint64_t)860 + (r >> 52) % 320) << 52) | (r & FRACTION);
		case 7:
			return bits((double)value32((uint32_t)r)) | (kind & 0);
		default:
			return r;
	}
}

int main() {
	for (int i = 0; i < 60000000; i++) {
		const uint64_t a = operand(seed);
		const uint64_t b = operand(a);
		const double da = value(a);
		const double db = value(b);
#define BINARY(m_name, m_op) check(#m_name, a, b, bits(test_##m_name(da, db)), bits(da m_op db), INF);
		BINARY(__adddf3, +)
		BINARY(__subdf3, -)
		BINARY(__muldf3, *)
		BINARY(__divdf3, /)
		check("lt", a, b, test___ltdf2(da, db) < 0, da < db, 0);
		check("le", a, b, test___ledf2(da, db) <= 0, da <= db, 0);
		check("gt", a, b, test___gtdf2(da, db) > 0, da > db, 0);
		check("ge", a, b, test___gedf2(da, db) >= 0, da >= db, 0);
		check("eq", a, b, test___eqdf2(da, db) == 0, da == db, 0);
		check("ne", a, b, test___nedf2(da, db) != 0, da != db, 0);
		check("unord", a, b, test___unorddf2(da, db), da != da || db != db, 0);
		check("truncdfsf2", a, 0, bits32(test___truncdfsf2(da)), bits32((float)da), 0x7F800000);
		const float f = value32((uint32_t)b);
		check("extendsfdf2", (uint32_t)b, 0, bits(test___extendsfdf2(f)), bits((double)f), INF);
		check("floatdidf", a, 0, bits(test___floatdidf((long long)a)), bits((double)(int64_t)a), INF);
		check("floatundidf", a, 0, bits(test___floatundidf(a)), bits((double)a), INF);
		check("floatdidf", a >> 20, 0, bits(test___floatdidf((long long)(a >> 20))), bits((double)(int64_t)(a >> 20)), INF);
		check("floatsidf", a, 0, bits(test___floatsidf((int)a)), bits((double)(int)a), INF);
		check("floatunsidf", a, 0, bits(test___floatunsidf((unsigned)a)), bits((double)(unsigned)a), INF);
		if (da > -2147483649.0 && da < 2147483648.0) {
			check("fixdfsi", a, 0, (uint32_t)test___fixdfsi(da), (uint32_t)(int)da, 0);
		}
		if (da > -1.0 && da < 4294967296.0) {
			check("fixunsdfsi", a, 0, test___fixunsdfsi(da), (unsigned)da, 0);
		}
		if (da >= -9223372036854775808.0 && da < 9223372036854775808.0) {
			check("fixdfdi", a, 0, test___fixdfdi(da), (uint64_t)(int64_t)da, 0);
		}
		if (da > -1.0 && da < 18446744073709551616.0) {
			check("fixunsdfdi", a, 0, test___fixunsdfdi(da), (uint64_t)da, 0);
		}
	}
	printf("%d failures\n", failures);
	return failures != 0;
}
```
