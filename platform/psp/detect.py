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
