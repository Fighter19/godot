# Porting Godot 4 to the PSP: a guide to do it again

Everything that had to be changed, in the order in which it makes sense to do it, with the reasons and the
traps. It is written for someone who has a clean copy of Godot and not this branch.

| File | Contents |
| --- | --- |
| This page | The plan, the reasons, the traps, measurements |
| [CORE_CHANGES.md](CORE_CHANGES.md) | Every change to existing files of the engine, as code |
| [PLATFORM_CODE.md](PLATFORM_CODE.md) | The difficult parts of `platform/psp`, with their headers, build profiles and scripts, as code |
| [tests/](tests/README.md) | Nine tests that compare a PC with the PSP, with projects and a script that runs them |
| [images/](images) | What the tests should look like |
| [Godot_PSP_Porting_Guide.pdf](Godot_PSP_Porting_Guide.pdf) | All of these texts and pictures in one file, for reading. Copy code from the Markdown files |

Both code files were made from the real sources by a script, so nothing was typed again. The code is under Godot's MIT licence.

**Base:** Godot 4.9-dev, commit [`b729a56c89`](https://github.com/godotengine/godot/commit/b729a56c899680fdc5093270d727c5c8f31479a9).
**Compiler:** the GCC 15.2 of PSPDEV. **Emulator:** PPSSPP 2.0.1.

![The village game's areas on a PC and on the PSP](images/garden_areas.jpg)

*Left: PC. Right: PSP in PPSSPP. The game is in the [`psp-garden-example`](https://github.com/Fighter19/godot/tree/psp-garden-example/platform/psp/garden) branch, its light is baked with `LightmapGI`.*

**How far this was tested:** all tests and measurements here come from PPSSPP. On a real PSP, only the 3D example game was
played, by the owner of this repository: it loads and is playable, with a lower frame rate than in the emulator. Points marked **HW** are errors that
only a console shows. Most of them come from the PSP layer of the x86Recomp project.

## Contents

1. [Plan and checkpoints](#1-plan-and-checkpoints)
2. [What the console gives you](#2-what-the-console-gives-you)
3. [Toolchain and compiler flags](#3-toolchain-and-compiler-flags)
4. [From ELF to EBOOT](#4-from-elf-to-eboot)
5. [Start, main loop, threads](#5-start-main-loop-threads)
6. [Files](#6-files)
7. [Sound](#7-sound)
8. [Drawing in 2D](#8-drawing-in-2d)
9. [Textures](#9-textures)
10. [Memory](#10-memory)
11. [Speed of the CPU](#11-speed-of-the-cpu)
12. [Drawing in 3D](#12-drawing-in-3d)
13. [Lightmaps and light probes](#13-lightmaps-and-light-probes)
14. [Clipping near the camera](#14-clipping-near-the-camera)
15. [Reflection probes](#15-reflection-probes)
16. [Cache and loading](#16-cache-and-loading)
17. [Packaging a game](#17-packaging-a-game)
18. [What looks different from a PC](#18-what-looks-different-from-a-pc)
19. [Symptom and cause](#19-symptom-and-cause)
20. [What PPSSPP does not show](#20-what-ppsspp-does-not-show)

## 1. Plan and checkpoints

Put this folder into `platform/psp/porting_guide` of your copy: the test script looks for `package.py` and the templates from there.

Each step ends with something you can see. Do not start the next one before.

| Step | Do | Checkpoint |
| --- | --- | --- |
| 1 | `platform/psp` with `detect.py`, `SCsub`, an entry point; groups 1 and 2 of [CORE_CHANGES.md](CORE_CHANGES.md) | It compiles and links |
| 2 | ELF → PRX → EBOOT, heap, exit callback, a log file | The log shows Godot's version in PPSSPP |
| 3 | `OS`, files, and a `DisplayServer` derived from `DisplayServerHeadless` | A script prints text and the test `script_results` passes |
| 4 | Display lists, textures, canvas items | The test `page2d` looks like the picture |
| 5 | Sound, buttons, `user://`, packaging | A small 2D game is playable |
| 6 | Memory: [section 10](#10-memory) | An empty project has 12 MiB free with 24 MiB in total |
| 7 | 3D, lightmaps, clipping | `page3d`, `lightmap`, `clipping` |
| 8 | Cache, loading step by step, reflections | Changing levels many times with 24 MiB |

Good shortcuts:

- Derive the renderer from Godot's **dummy renderer** (`servers/rendering/dummy`) and replace one storage class after the other.
  Everything that is missing does nothing, instead of crashing.
- Derive the display server from `DisplayServerHeadless`.
- Use `threads=no` from the first day.
- Put the whole port behind defines that only `detect.py` sets. Desktop builds stay as they were, and you need
  one of them: the editor must be **built from the same commit** to export games.

## 2. What the console gives you

| Part | Facts that decide the design |
| --- | --- |
| CPU | Allegrex, MIPS32 little endian, 222 MHz by default and 333 MHz on request, one core. Single precision FPU only |
| Memory | 24 MiB for programs on a PSP-1000, about 52 MiB later with `MEMSIZE=1` in PARAM.SFO |
| Video memory | 2 MiB. Two 480x272 pictures in 32 bits take 1088 KiB, a 16-bit depth buffer 272 KiB |
| GE (graphics) | No shaders. Textures up to 512x512. One texture per pass. Lines of a picture are 512 pixels apart in memory |
| Screen | 480x272, 59.94 Hz |
| Storage | Memory Stick, a few MB per second, each call is expensive |

## 3. Toolchain and compiler flags

Install [PSPDEV](https://github.com/pspdev/pspdev) and set `PSPDEV`. The container image
`ghcr.io/pspdev/pspdev` has the same files, if the release download is not reachable. It is made for Alpine, so its programs need the musl loader
and libraries on other systems.

```bash
export PSPDEV=/usr/local/pspdev
export PATH="$PSPDEV/bin:$PATH"
```

```bash
scons platform=psp target=template_release scu_build=yes
```

For 3D, add `build_profile=platform/psp/psp_3d.gdbuild`. The complete
[`detect.py`](PLATFORM_CODE.md#1-build-configuration-detectpy) is in the code file. These are the lines that cost time to find:

| Setting | Without it |
| --- | --- |
| `-U__INT32_TYPE__ -D__INT32_TYPE__=int` and the same for `__UINT32_TYPE__` | `int32_t` is a `long` in this toolchain. `Variant`, `PtrToArg` and `GDVIRTUAL` fail with hundreds of errors about ambiguous or missing overloads |
| `-Umips` | `mips` is a macro with the value 1, and a variable name in the engine |
| `-G0` for compiling and linking | Errors about relocations of small data |
| `-specs=…/prxspecs -Wl,-q -Wl,-T…/linkfile.prx …/prxexports.o` | No relocatable PRX |
| Remove `-s` from the linker flags | SCons adds it in release builds. It deletes the relocations that the PRX needs |
| `-Dthread_local=` | GCC emulates it with a function that takes 10 to 23 µs, in hot paths. Only correct since one thread runs all engine code |
| `-fno-lto` for `libc_psp.cpp` and `softfp_psp.cpp` | With LTO: missing symbols at the end of linking. The compiler adds calls to them when it has already decided what to keep |
| `psp-gcc-ar`, `psp-gcc-ranlib` | LTO objects do not get into the archives |
| `builtin_pcre2_with_jit=no` | The JIT needs `mmap` |
| `-Wl,--wrap=malloc,--wrap=calloc` | See [memory](#10-memory) |

Leave exceptions off, that is Godot's default. LTO makes each link take over a minute: use `lto=none` while you work on the engine.

**64-bit atomics** do not exist here. `libc_psp.cpp` has `__atomic_*_8` as plain functions, and `SafeNumeric` skips
its check in builds without threads.

## 4. From ELF to EBOOT

1. `psp-fixup-imports` on a copy of the ELF, as it edits in place.
2. `psp-prxgen` makes the PRX. It leaves out debug symbols by itself.
3. `mksfoex -d MEMSIZE=1 "Title" PARAM.SFO`. **Without `MEMSIZE=1` a PSP-2000 also gives only 24 MiB.** A PSP-1000 ignores the entry, so one EBOOT
   works on all models.
4. `pack-pbp` puts both into `EBOOT.PBP`.

Keep the ELF. `psp-addr2line -Cfe file.elf address` turns the address of a crash, minus the load address, into a line.

The PRX has 11 to 13 MiB, far more than usual homebrew. The 3D one starts on a real PSP.

## 5. Start, main loop, threads

The complete [`godot_psp.cpp`](PLATFORM_CODE.md#3-entry-point-godot_pspcpp).

- **HW: turn off floating point exceptions** with `pspFpuSetEnable(0)`. They are on by default: dividing by zero or a NaN ends the program. This is
  per thread, so each new thread that uses floats needs it. `pspFpuSetFS(1)` makes tiny numbers (denormals) zero, as these trap as well.
- **Heap:** use `PSP_HEAP_THRESHOLD_SIZE_KB`. Older homebrew uses a negative `PSP_HEAP_SIZE_KB`, which the current SDK ignores. Leave 128 KiB for
  thread stacks and kernel objects.
- **Stack:** 256 KiB for the main thread. 200 nested script calls take about 140.
- **Clock:** `scePowerSetClockFrequency(333, 333, 166)`.
- **Exit:** the HOME menu needs a thread of its own with a registered callback. It only sets a flag, which the main loop turns into
  `NOTIFICATION_WM_CLOSE_REQUEST`.
- **Equal priorities are not time-sliced.** A thread that waits by spinning stops everything else. Helper threads get a higher priority (a smaller number) than
  the main one and block in kernel calls.
- **newlib shares state between threads.** Helper threads must not allocate, format or parse.
- **Buttons:** map by position (Cross = `A`). Godot's `ui_accept` has no joypad button by default. The nub reaches about 90% of
  its range, so divide by 115 and not by 128.
- Call `scePowerTick()` in each frame, or the screen turns dark.
- **Free memory:** `mallinfo()` only knows what was taken from the heap so far. `get_memory_info()` grows the heap with `_sbrk()` as far as possible once,
  and gives it back.

**Fix the leak first.** In builds without threads, `WorkerThreadPool` never frees the record of a group task, and physics starts several
per step. This is a bug of Godot itself, see [group 2](CORE_CHANGES.md#2-fixes-for-builds-without-threads).

## 6. Files

- Godot reads resources a few bytes at a time and each `sceIo` call is expensive. Use an 8 KiB buffer, and let larger reads go straight to
  their destination.
- **HW: suspending the console closes all files**, also the PCK. Open the file again at the same position and retry once.
- `sceIo` knows no `..` and dislikes slashes at the end.
- `sceIoRename()` does not replace an existing file. Save to a new file, keep the old one as a backup, then rename.
- `user://` is a folder `userdata` next to the EBOOT, so a game and its saves stay together.

## 7. Sound

Godot mixes on the main thread, once per frame, into a ring buffer. A small thread copies from it to the hardware and blocks in
`sceAudioSRCOutputBlocking()`. A slow frame can only make a gap, and no lock is needed.

- Use the SRC channel. It is the only one that converts sample rates, so the game can mix at 22050 Hz, for half the CPU time.
- `sceAudioSRCChRelease()` fails while the last block still plays (`0x80260002`): wait and repeat.
- Set the output latency to 60 ms or more.
- If music stops after one round, look at the import settings: a loop that a tool script sets on the loaded resource is not in the exported game.

## 8. Drawing in 2D

[`gu_context_psp.cpp`](PLATFORM_CODE.md#9-the-ge-gu_context_pspcpp) owns the display lists, [`rasterizer_canvas_psp.cpp`](PLATFORM_CODE.md#11-2d-drawing-rasterizer_canvas_pspcpp) turns canvas items into
vertices.

![The 2D test page on a PC and on the PSP](images/page2d.png)

**Frames**

- The GE draws frame N while the CPU builds N + 1. So there are two display lists and two sets of vertices, and **nothing may be freed or overwritten while a
  list can refer to it**. Collect such memory per frame and free it after `sceGuSync()`. An updated texture gets new memory.
- Only frames that are in time wait for the vblank. With strict V-Sync, a frame of 17 ms would take 33.
- **Do not give the main viewport a render target.** If it covers the window 1:1, let it draw straight to the back buffer. This saves 512 KiB of video
  memory and a copy of the whole screen.

**Caches**

- **HW: the GE reads memory behind the CPU's cache.** Write back everything it reads, and allocate it in whole lines of 64 bytes, so that no other data shares one.
  Write display lists through the uncached address (`| 0x40000000`).
- **HW: the order is texture mode, image, palette mode, load the palette, flush the texture cache.** In another order a console shows wrong colours.

**Shapes**

- Transform vertices on the CPU and use `GU_TRANSFORM_2D`. For 2D it is about as fast as the GE's matrices, and different items become one draw call.
- Sprites with straight edges use `GU_SPRITES`, two corners each. **Sort the corners**: if one axis is flipped, the GE rotates the texture. Put
  flips into the texture coordinates.
- Cut wide sprites into strips of 64 pixels. They fit the texture cache of 8 KiB, and large pictures draw much faster.
- Coordinates far out of the screen wrap around. Clip everything beyond −1024 to 2047 on the CPU.
- Clearing: sprites of 64 pixels width in clear mode (command 211).

**Blending and transparency**

| Godot | Source factor | Destination factor |
| --- | --- | --- |
| Mix | source alpha | 1 − source alpha |
| Add | source alpha | fixed `FFFFFF` |
| Subtract (`GU_REVERSE_SUBTRACT`) | source alpha | fixed `FFFFFF` |
| Multiply | destination colour | fixed `000000` |
| Premultiplied | fixed `FFFFFF` | 1 − source alpha |

The alpha of the picture is the GE's stencil buffer, which can't store blended values. A transparent `SubViewport` therefore has only opaque and empty
pixels: stencil operation *replace* with 255, and an alpha test that drops empty ones.

## 9. Textures

[`texture_storage_psp.cpp`](PLATFORM_CODE.md#10-textures-texture_storage_pspcpp)

- **Largest size 512x512.** Use a smaller mipmap if there is one, or shrink the image.
- **Count the colours.** Up to 16: 4 bits per pixel with a palette. Up to 256: 8 bits. Others: 32 or, as an option, 16 bits. Nothing is lost, and many game textures shrink to
  an eighth.
- Font pictures (white with alpha) become 8 bits with a fixed palette.
- Sides are padded to powers of two. Repeat the last column and row over 4 texels, or filtering shows garbage at the edge.
- The colour of fully transparent pixels shows at filtered edges. Give the palette's clear entry the mean colour of the others.
- **Swizzle:** store blocks of 16 bytes by 8 rows. Several times faster for large textures.
- **DXT works** with the same blocks as on a PC, but their parts are in another order:

| Format | On a PC | For the GE |
| --- | --- | --- |
| DXT1, colour part | 2 end points, 4 bytes of indices | 4 bytes of indices, 2 end points |
| DXT3 | alpha, colour | colour (as above), alpha |
| DXT5 | alpha end points, alpha indices, colour | colour (as above), alpha indices, alpha end points |

- Repeating works in hardware only for powers of two. Others are drawn as several sprites.

## 10. Memory

All code is loaded at the start, so **the engine is the largest user of memory**. Release template for 2D:

| | First version | Now |
| --- | --- | --- |
| `EBOOT.PBP` | 21.1 MiB | 11.4 MiB |
| Code and data in memory | 16.1 MiB | 8.4 MiB |
| Free with an empty project, PSP-2000 and later | about 23 MiB | 44.4 MiB |
| Free with an empty project, PSP-1000 | does not start | about 12 MiB |

In the order of what they bring:

1. **Bind classes when they are used** (`LAZY_CLASS_BINDING`) and **smaller first allocations**: about 10 MiB of heap together. See groups
   [3](CORE_CHANGES.md#3-lazy_class_binding) and [6](CORE_CHANGES.md#6-smaller-first-allocations).
2. **Leave out classes and modules**: a build profile, `modules_enabled_by_default=no`, `disable_3d`, `disable_advanced_gui` and so on. The code and data fell by half together with
   the next three points.
3. **Fewer ways to call each method** (`COMPACT_BINDINGS`), [group 4](CORE_CHANGES.md#4-compact_bindings).
4. **No error texts** in release builds (`SILENT_ERROR_MACROS`), [group 5](CORE_CHANGES.md#5-silent_error_macros).
5. **LTO**: 0.8 MiB.
6. Many small ones: a default font of 24 KiB, no Zstandard compressor (260 KiB), no Brotli, TrueType only, WebP decoding only, no theme icons.

Find the next candidate with `psp-nm -S -C --size-sort file.elf`.

**The build profiles** (`*.gdbuild`) are JSON files with the list `disabled_classes`. Make your own with the editor: *Project > Tools > Engine Compilation Configuration Editor*. This port has
three: 256 classes left out for small 2D games, 118 with more controls, and 288 for 3D. The last one also sets
`disable_3d=False` and `module_bcdec_enabled=True`, which lightmaps need.

**What matters in a game on a PSP-1000**

- **Gaps are the problem, not the amount.** Loading failed with 5 MiB free, as no gap had 64 KiB.
- If an allocation fails, free unused assets and try again. `Memory::low_memory_handler` does this for the engine, the wrapped `malloc()` for libraries.
- Load what can be needed at any time at the start, and keep it.
- Before changing levels with little memory, let go of the old one first.
- Scripts that refer to each other are parsed together. 160 KB of GDScript was too much, until the syntax tree became smaller ([group 10](CORE_CHANGES.md#10-gdscript-smaller-syntax-trees)).
- Each font size has its own texture.

**To test with 24 MiB**, set `MEMSIZE` to 0 in PARAM.SFO, or use `run_tests.py --memory 24`.

## 11. Speed of the CPU

- **A script's `float` is a double**, and each operation is a function call. libgcc's functions divide bit by bit. [`softfp_psp.cpp`](PLATFORM_CODE.md#5-double-precision-arithmetic-softfp_pspcpp)
  replaces them with the same results: particles take less than half the time, and `float` loops in scripts 40% less.
- `Vector2`, `Vector3`, `Color` and transforms are single precision and fast. Prefer them, and `int`.
- In the platform code, write `1.0f` and `sqrtf()`, and avoid helpers that calculate in double, such as `Color::to_abgr32()`. newlib's `sqrtf()` does not use the FPU's instruction.
- `sceKernelGetSystemTimeWide()` takes 0.8 µs, `std::chrono::steady_clock` 6 µs.

Measured by the test `speed` in PPSSPP. Compare with these, they are not the times of a console:

| Scene | CPU time |
| --- | --- |
| Empty | 0.3 ms |
| 200 sprites that do not move | 2.0 ms |
| 200 sprites moved by a script | 4.6 ms |
| 30 rigid bodies | 0.9 ms |
| `CPUParticles2D`, 200 particles | 3.8 ms |
| 12 labels | 1.7 ms |
| 100,000 additions of `Vector2` in a script | 70 ms |
| 100,000 steps with `int` | 85 ms |
| 100,000 steps with `float` | 182 ms |

## 12. Drawing in 3D

[`scene_renderer_psp.cpp`](PLATFORM_CODE.md#13-3d-scene_renderer_pspcpp) takes the place of `RendererSceneCull`. It keeps its own list of cameras, objects and lights.

![The 3D test page on a PC and on the PSP](images/page3d.jpg)

- **Materials without shaders.** `BaseMaterial3D` writes a few words into its "shader" (`render_mode`, `ALPHA`, `EMISSION`, `billboard`), and `shader_set_code()` looks for them.
  Generating and reading the real code would take seconds.
- **Order of drawing:** opaque, lightmaps, reflections, transparent from back to front.
- **Meshes** are converted when they are drawn first: UV, colour, normal in 8 bits, position. Surfaces have at most 65535 vertices. Those with more than 64 drop
  Godot's own copy afterwards, so `surface_get_arrays()` returns nothing for them.
- **Light:** the GE has four lights per object. Choose the strongest four. It adds them in sRGB, so each colour is converted to the difference it makes there.
  The GE's attenuation for a Godot light of range *r* is about `7 / r²` in the square term.
- **Fog:** linear on the GE. For Godot's exponential fog, the end is at `1.5 / density`.
- **Depth buffer:** 16 bits. Keep the camera's near plane at 0.2 or more.
- Skeletons, blend shapes, shadows, sky and 3D physics are left out. Build characters from rigid parts.

## 13. Lightmaps and light probes

![The lightmap test on a PC and on the PSP](images/lightmap.jpg)

- **Draw the triangles a second time** with the lightmap: depth test *equal*, blending `2 × source × destination`
  (`sceGuBlendFunc(GU_ADD, GU_DST_COLOR, GU_SRC_COLOR, 0, 0)`). Values up to 2 are possible. Use the same positions and matrices, or the depth test fails in places.
- Store it in sRGB with half the brightness. With fog, the second pass needs the fog colour `0x808080`, which changes nothing.
- Layers up to 256x256 use 32 bits, larger ones 16 bits with dithering.
- Godot saves lightmaps as BC6H. Decoding takes the PSP a while: do a few rows per frame, and the rest when it is needed.
- **Light probes:** an ambient colour and one directional light, from the first four coefficients of the spherical harmonics.

Traps when baking:

- Turn off *Directional* in `LightmapGI`.
- Set the lights to *Static*, or they are added again.
- **Turn off *Detect 3D* for the textures** (`detect_3d/compress_to=0`). Otherwise the editor imports them again during the bake, and the bake ends with
  error 7, "can't create image".
- Baking needs Vulkan. Without a graphics card, Mesa's `lavapipe` works (`mesa-vulkan-drivers` on Debian and Ubuntu).
- Import the project once before you bake in a script.

## 14. Clipping near the camera

**The GE drops every triangle with a corner outside of its range of 4096 pixels**, instead of cutting it. Near the camera this is common: floors, water and walls disappear
when the camera turns. `GU_CLIP_PLANES` only helps for the near plane.

![Left PC, middle PSP without clipping, right with it](images/clipping.jpg)

*Left: PC. Middle: PSP without clipping on the CPU, whole boards and walls are missing. Right: with it.*

The first solution cut each large object in every frame, and made one scene 47% slower. What works:

1. When a mesh loads, sort its triangles by place and divide them into groups of 32, each with a bounding box.
2. For each frame, sort the groups into three kinds: out of view (skip), inside the safe range (draw as they are, neighbours in one call), and
   at its edge (cut on the CPU, in float).
3. Objects that are completely inside skip all of this.

Keep a margin of 10%: the limits are `(2048 − 240) × 0.9` pixels from the middle of the screen in x, and `(2048 − 136) × 0.9` in y. Do not sort the
triangles of transparent materials.

| One scene of the example game, per frame | |
| --- | --- |
| Without clipping (things disappear) | 4.7 ms |
| First solution | 6.9 ms |
| With groups | 5.3 ms |
| With groups and reflections | 5.8 ms |

## 15. Reflection probes

![The reflection test on a PC and on the PSP](images/reflections.jpg)

[`scene_reflections_psp.cpp`](PLATFORM_CODE.md#14-reflections-scene_reflections_pspcpp). The GE has no cube maps, so a probe becomes one round picture of all directions (a sphere map).

1. Draw the six sides into a small viewport, one per frame.
2. Combine them on the CPU into a 128x128 picture, and blur it into smaller ones, down to 8x8, for rough materials. 43 KiB.
3. For each vertex, calculate the mirrored direction *r* on the CPU, with box projection. The texture coordinate is
   `r.xz × 0.5 / sqrt(2 × (1 + r.y)) + 0.5`.
4. Draw the surface again with that texture, blended by how much the material reflects: `lerp(0.16 × specular², 1, metallic)`, more at flat angles.

Only materials with `metallic` ≥ 0.05 or `roughness` ≤ 0.6 take part, so the default material costs nothing. Flat mirrors need some vertices, about one per half meter.

## 16. Cache and loading

- Godot frees a resource with its last user, and going back to a level loads all again. [`ResourceKeepAlive`](CORE_CHANGES.md#7-asset-cache-and-trying-again-when-memory-runs-out) holds a reference to
  assets until memory runs low, and frees the one that was not requested for the longest time. Things in use are never freed.
- There are no loading threads. Look up what a scene needs with `ResourceLoader.get_dependencies()` and load one file per frame, behind an animation or during
  play. [`loader.gd`](PLATFORM_CODE.md#18-loading-one-file-per-frame-loadergd) does this.
- Show new meshes once while loading, or all of them are converted in the first frame of the level.
- **The start is mostly CPU work**, such as compiling scripts. A thread reads the PCK into memory meanwhile, if there is room for it and 24 MiB more.

## 17. Packaging a game

[`package.py`](PLATFORM_CODE.md#15-packaging-packagepy) needs no toolchain. It adds an export preset (the Linux one, with the custom feature `psp`), exports `EBOOT.pck`, and writes title and icon into the EBOOT.

```bash
python3 platform/psp/package.py path/to/project path/to/godot_editor --3d
```

Copy the folder to `/PSP/GAME/` on the Memory Stick. The console needs custom firmware.

## 18. What looks different from a PC

These are known and were accepted. The pictures above show them.

| What | Why |
| --- | --- |
| Several lights on one object are brighter or paler | The GE adds colours in sRGB |
| **Objects lit by light probes have less contrast**, and can look evenly lit on the dark side (the ball in the lightmap test) | One direction for all colours. If red, green and blue come from different sides, they cancel each other. Also the addition in sRGB |
| Rough reflections are sharper than on a PC, edges are jagged | 128x128 texels and five steps of blur |
| A small bright spot on round mirrors | The sphere map's edge, between two vertices |
| Distant textures flicker | No mipmaps |
| Water and light between vertices is less smooth | Everything is calculated per vertex |
| Shaders, 2D lights, normal maps have no effect | The GE has no shaders |
| `subtract` ignores the alpha behind | There is none |

## 19. Symptom and cause

| You see | Look at |
| --- | --- |
| Hundreds of errors with `long int` and `Variant` | `__INT32_TYPE__`, [section 3](#3-toolchain-and-compiler-flags) |
| The PRX tool complains about relocations, or the program crashes at once | `-s` or a missing `-Wl,-q` |
| `undefined reference` to `__adddf3` or `__atomic_…_8` only with LTO | `-fno-lto` for those two files |
| Only 24 MiB on a new console | `MEMSIZE=1` |
| Memory falls slowly while nothing happens | The leak of group tasks, [group 2](CORE_CHANGES.md#2-fixes-for-builds-without-threads) |
| Controls without theme values, or a crash in a constructor after `LAZY_CLASS_BINDING` | A missing `ensure_bound()`, [group 3](CORE_CHANGES.md#3-lazy_class_binding) |
| Works in PPSSPP, crashes on a console with calculations | Floating point exceptions, [section 5](#5-start-main-loop-threads) |
| Noise or old pixels in textures on a console | Write back the cache, allocate whole lines |
| Wrong colours on a console | Load the palette after the texture mode |
| Flickering triangles or pictures of something else | Memory was freed while the GE still used it |
| Flipped sprites are rotated | Corners of `GU_SPRITES` are not sorted |
| Floors and water disappear at the edges of the screen | [Section 14](#14-clipping-near-the-camera) |
| The lightmap is missing in spots | The passes use different positions or matrices, or fog |
| Loading fails with much free memory | Gaps, [section 10](#10-memory) |
| A level's data changes between visits | A script changed an array or material that the cache keeps. Use `duplicate()` |
| The game does not start after changing the engine | Editor and template from different commits |
| Everything stands still when a thread starts | It spins with the same priority |
| Nothing works after suspending | Open files again, [section 6](#6-files) |

## 20. What PPSSPP does not show

- Missing write backs of the cache, and the wrong order of texture commands.
- Floating point exceptions.
- Files that are closed by suspending.
- The speed: no cache misses, no slow memory, and almost no time for the GE. Measure on a console with
  `Engine.get_singleton("PSP").get_cpu_usec()` and `get_ge_wait_usec()`, which tell if the CPU or the GE is too slow.

Not tested on a console until now: the test projects of this guide, a PSP-1000, suspending, and long sessions.
