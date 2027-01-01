# Godot on the PlayStation Portable

This platform runs Godot 4 projects on the PSP as homebrew (custom firmware required). It is
a 2D port: the renderer draws canvas items with the PSP's Graphics Engine (GE) and everything
3D is compiled out of the default template. [3D games on the PSP](README_3D.md) describes the one with a 3D
renderer, lightmaps and a cache for assets, and [`garden/`](garden/README.md) is a small game made with it.

**To do this port again**, for another version of Godot or from nothing, read the [porting guide](porting_guide/README.md). It has
all changes as code, test projects and pictures.

- [What works](#what-works)
- [Building the template](#building-the-template)
- [Making a game](#making-a-game)
- [Rules for a fast game](#rules-for-a-fast-game)
- [Differences from other platforms](#differences-from-other-platforms)
- [How the port works, and why](#how-the-port-works-and-why)
- [Debugging](#debugging)
- [Testing status](#testing-status)

## What works

| Area | State |
| --- | --- |
| Hardware | All models. About 12 MiB are free for a game on a PSP-1000, 44 MiB on later ones, see [memory](#memory) |
| Scripting | GDScript. No C#, no GDExtension |
| 2D drawing | Sprites, animated sprites, tiles, text, nine patches, polygons, lines, `_draw()`, meshes, multimeshes, `CPUParticles2D`, parallax, clipping rectangles, blend modes, stretch modes |
| `SubViewport` | Up to 512x512, limited by about 900 KiB of free video memory. Transparent ones only have on/off alpha |
| Shaders, 2D lights | Not possible: the GE has no shaders. Only the `blend_*` render mode of a canvas shader is used |
| Physics | Godot Physics 2D |
| Audio | WAV, QOA/ADPCM and Ogg Vorbis, buses and effects, mixed in software |
| Input | All buttons and the analog nub, as joypad 0 |
| Files | `res://` from a PCK, `user://` in a `userdata` folder next to the EBOOT |
| UI | Labels, buttons, `LineEdit`, containers, scroll bars, `TextureRect`, `ProgressBar`... Larger controls such as `RichTextLabel`, `TabContainer`, `Tree` and `OptionButton` need [another build profile](#getting-features-back) |
| Networking, threads, navigation, video | Not included |

## Building the template

1. Install the [PSPDEV toolchain](https://github.com/pspdev/pspdev) and set `PSPDEV`. This
   port was written with its GCC 15.2 release.
2. From the root of the repository:

```bash
export PSPDEV=/usr/local/pspdev
export PATH="$PSPDEV/bin:$PATH"
```

```bash
scons platform=psp target=template_release scu_build=yes
```

The result is `bin/godot.psp.template_release.mips32.nothreads.EBOOT.PBP`. Use
`target=template_debug` for a build with full error messages, script backtraces and a log file.
`scu_build=yes` is optional and only makes the compilation several times faster.

Release templates are linked with link time optimization, which takes more than a minute each
time. Pass `lto=none` while you work on the engine itself.

**Develop with the debug template, on a PSP-2000 or later or in PPSSPP.** To save memory, release
templates say nothing when an engine function is used wrongly. Script errors are still written to
the log.

Options of this platform:

| Option | Default | Meaning |
| --- | --- | --- |
| `psp_stack_size` | 256 | Main thread stack in KiB. 200 nested GDScript calls take about 140 |
| `psp_kernel_reserve` | 128 | KiB kept out of the heap, for thread stacks and kernel objects |
| `psp_map` | no | Write `bin/godot.psp.map` to see what takes up space |
| `psp_title` | Godot Engine | Title of the bare template, `package.py` replaces it |
| `build_profile` | `platform/psp/psp.gdbuild` | Classes left out, see [getting features back](#getting-features-back) |

### Getting features back

The default leaves out everything that a small 2D game rarely needs. For PSP-2000 and later, or if
you have memory to spare, build with more classes:

```bash
scons platform=psp target=template_release scu_build=yes disable_advanced_gui=no build_profile=platform/psp/psp_full.gdbuild
```

| Missing by default | How to get it |
| --- | --- |
| `RichTextLabel`, `TabContainer`, `Tree`, `ItemList`, `OptionButton`, `SpinBox`, `PopupMenu`, dialogs, split containers | The command above |
| `AnimationTree` and its nodes, `XMLParser`, `HashingContext`, `AudioStreamGenerator`, some audio effects | `build_profile=platform/psp/psp_full.gdbuild`, or remove single lines from `psp.gdbuild` |
| Fonts in WOFF2 files | `brotli=yes`. TTF files always work |
| OpenType fonts with CFF outlines (most `.otf` files) | Convert them to TTF, or add the drivers to `ftmodule_psp.h` |
| `RegEx`, `FastNoiseLite`, MP3... | `module_regex_enabled=yes` and so on. `RegEx` also has to be removed from `psp.gdbuild` |

A scene or script that uses a missing class fails to load, with a message in the log.

## Making a game

You need a desktop editor built from the same commit as the template, because PCKs and
compiled scripts are not compatible between versions.

```bash
python platform/psp/package.py path/to/project path/to/godot_editor
```

This imports the project, exports it and writes a folder with `EBOOT.PBP` (the engine, with
your title and icon) and `EBOOT.pck` (your game). Copy the folder to `/PSP/GAME/` on the Memory
Stick. The toolchain is not needed for this step. `--icon` takes a 144x80 PNG, `--background` a
480x272 one, and `--single-file` puts the PCK into the EBOOT.

The first run adds an export preset named **PSP** to the project if there is none. It is a
Linux preset, since the editor has no PSP exporter: only its resource filters matter.

`platform/psp/sample` is a small project to start from, with a player, physics, sound,
particles, a `SubViewport` and a save file.

Recommended project settings:

| Setting | Value | Why |
| --- | --- | --- |
| Display > Window > Size | 480x272 | The size of the LCD, drawn 1:1 without a copy |
| Audio > Driver > Mix Rate | 22050 | Mixing costs CPU per sample, the hardware resamples for free |
| Audio > Driver > Output Latency | 60 or more | Frames longer than this make gaps in the sound |
| Physics > Common > Physics Ticks per Second | 30 if you can | Halves the physics cost. Combine it with physics interpolation |

Any of these can be set for the PSP only: *Project Settings > Add Feature Override* with the
custom feature `psp`. Scripts can check `OS.has_feature("psp")`.

Buttons map by position, like on any other pad:

| PSP | Godot |
| --- | --- |
| Cross, Circle, Square, Triangle | `JOY_BUTTON_A`, `B`, `X`, `Y` |
| L, R | `JOY_BUTTON_LEFT_SHOULDER`, `RIGHT_SHOULDER` |
| Start, Select | `JOY_BUTTON_START`, `BACK` |
| D-pad | `JOY_BUTTON_DPAD_*` |
| Analog nub | `JOY_AXIS_LEFT_X`, `LEFT_Y` |
| HOME, then "Yes" | `NOTIFICATION_WM_CLOSE_REQUEST` |

**Godot's `ui_accept` action has no joypad button by default**, so Cross does not press a focused
`Button` until you add `JOY_BUTTON_A` to it in the input map (`ui_cancel` and Circle likewise).
The D-pad already moves the focus.

### Textures

- 512x512 is the largest texture the GE can read. Larger ones are shrunk with a warning, so
  split large images and keep atlases below that.
- Memory use depends on the number of colours, which the loader counts: up to 16 colours take
  4 bits per pixel, up to 256 take 8, anything else 32. A 512x512 image is 128 KiB, 256 KiB or
  1 MiB. Reducing sprites to 256 colours in an image editor is the best optimisation there is.
- For photos and backgrounds with many colours, import as *VRAM Compressed*: 4 bits per pixel
  (8 with alpha), used as they are by the GE. Do not use it for pixel art.
- Widths and heights are padded to powers of two in memory. 256x128 is good, 260x130 takes
  four times as much.
- `rendering/psp/16_bit_textures=true` stores the remaining 32-bit textures with 16.
- Mipmaps are not used.

## Rules for a fast game

1. **GDScript `float` is slow.** The FPU only handles single precision, a script's `float` is
   a double and each operation runs in software. `Vector2`, `Color` and `Transform2D` are
   single precision and calculate on the FPU. Prefer `velocity * delta` with vectors over
   component by component maths, and `int` over `float`.
2. **Few draw calls.** Consecutive items with the same texture and blend mode become one.
   Atlases help, and so do groups of nodes that share a texture.
3. **Do not rotate what does not rotate.** Axis aligned sprites take two vertices, others six.
4. **Watch overdraw.** The GE fills the screen quickly when it samples 4 or 8 bit textures,
   and slowly for many layers of large, blended 32-bit ones.
5. **WAV over Ogg for short sounds**, and one Ogg stream at a time for music. Vorbis decoding
   uses floating point on the CPU.
6. **Load up front.** A Memory Stick reads a few MB per second, and there is no background
   loading. Do not call `load()` in the middle of the action.
7. `Performance` monitors, `OS.get_memory_info()` and *Debug > draw calls* style counters work,
   use them on the console.

Measured in PPSSPP with the release template. Use these to compare, not as real frame times: a
console is slower. A frame at 60 FPS has 16.7 ms.

| Scene | CPU time |
| --- | --- |
| Empty | 0.3 ms |
| 200 sprites that do not move | 2.0 ms |
| 200 sprites moved by one script | 4.6 ms |
| 30 rigid bodies | 0.9 ms |
| `CPUParticles2D` with 200 particles | 3.7 ms |
| 12 labels with 43 characters | 1.7 ms |
| Script loop, 100,000 additions of `Vector2` | 70 ms |
| Script loop, 100,000 times `n += i & 3` with `int` | 85 ms |
| Script loop, 100,000 times `x += i * 0.5` with `float` | 182 ms |

## Differences from other platforms

- **No threads.** `Thread`, `WorkerThreadPool` and `ResourceLoader.load_threaded_request` run
  on the main thread or fail, as in Godot's other `threads=no` builds.
- **Shaders compile to nothing.** A `ShaderMaterial` is accepted, but only `blend_add`,
  `blend_sub`, `blend_mul` and `blend_premul_alpha` have an effect. `CanvasModulate`,
  `modulate` and `self_modulate` work.
- **Colours clamp at 1.0.** No overbright `modulate`.
- **`CanvasGroup` and `clip_children`** draw their children without the group effect. Use
  `Control.clip_contents` for clipping, which is a hardware scissor rectangle.
- **Lights, occluders, normal maps, `GPUParticles2D`, `Polygon2D` with a skeleton, MSDF fonts
  and subpixel font antialiasing** have no effect or are drawn plain. Use `CPUParticles2D`.
- **`subtract` blending** ignores the alpha of what is behind, as there is none on the screen.
- **Optional modules are off:** no MP3 (use Ogg or WAV), `RegEx`, `FastNoiseLite`, and no JPEG or
  SVG loading at runtime (importing them in the editor works). Add for example
  `module_regex_enabled=yes` to the build command to get one back.
- **The fallback text server** is used. It has no right-to-left text and no complex scripts such as
  Arabic or Devanagari.
- **Mirrored repeat** repeats without mirroring.
- **Textures that are not powers of two repeat** through extra sprites, one per repetition.
- **The default font** only has Latin characters. Import a TTF for others, and a small one: a font is
  kept in memory as a whole.
- **`Color8()` and other deprecated functions** are missing (`deprecated=no`). Use `Color.from_rgba8()`.
- **No context menu** in `LineEdit`, no theme icons (such as the check mark of a `CheckBox`: set your own
  in a theme), and no names of languages and countries in `TranslationServer`.
- **`Image` can't save WebP** and nothing can compress with Zstandard. Reading both works, and
  `save_png()`, Deflate and GZip do too.
- **`Geometry3D`** and all 3D functions of `RenderingServer` are missing.
- **Clock and randomness:** `Crypto` is missing, and `OS.get_entropy()` is a clock seeded
  generator. Do not use it for security.
- **Suspend:** the console may sleep at any time. Files are reopened after it. There is no
  notification for it yet, so save at checkpoints and not when quitting.
- **File names** are not case sensitive on the Memory Stick, but they are inside the PCK.

## How the port works, and why

| File | Purpose |
| --- | --- |
| `godot_psp.cpp` | Entry point, module attributes, exit callback, arguments |
| `os_psp.*` | Paths, clock, input, log, main loop |
| `file_access_psp.*`, `dir_access_psp.*` | `sceIo` files with buffering |
| `audio_driver_psp.*` | Mixing on the main thread, output from a kernel thread |
| `display_server_psp.*` | The one 480x272 window |
| `gu_context_psp.*` | Display lists, vertex memory, batching, frame flow |
| `texture_storage_psp.*` | Texture conversion, render targets |
| `rasterizer_canvas_psp.*` | Canvas items to vertices |
| `rasterizer_psp.*` | Ties it together. Blend modes, meshes, blit to the screen |
| `libc_psp.cpp` | 64-bit atomics |
| `softfp_psp.cpp` | Double precision arithmetic |
| `psp.gdbuild` | Classes that are left out |

Many of these points come from the PSP layer of the x86Recomp project, which found them on real
hardware. PPSSPP is more forgiving than a console, so a change that works there proves little
for the points marked **HW**.

### CPU

- **HW: floating point exceptions are on by default.** Dividing by zero or calculating with NaN
  ends the program on a console, and not in PPSSPP. `main()` turns them off with
  `pspFpuSetEnable(0)`. The setting is per thread: any new thread that uses floats needs it.
- **No double FPU.** Code in this folder uses `float` literals and avoids helpers that calculate
  in double, for example `Color::to_abgr32()`.
- **`thread_local` is defined away.** GCC emulates it here with a function call that takes 10
  to 23 µs, and the engine uses it in hot paths. This is only correct because a single thread
  runs engine code, which is also why `threads=yes` is refused.
- **The kernel does not time-slice threads of equal priority.** A thread that waits by spinning
  hangs everything. The audio thread has a higher priority than the main one and blocks in
  `sceAudioSRCOutputBlocking`.
- **newlib shares state between threads,** so the audio thread calls no libc function that
  formats, parses or allocates.
- **No 64-bit atomics.** `libc_psp.cpp` implements `__atomic_*_8` as plain operations, and
  `SafeNumeric` skips its lock-free check in builds without threads.
- `sceKernelGetSystemTimeWide()` takes 0.8 µs, `std::chrono::steady_clock` 6 µs.
- **Doubles are calculated by `softfp_psp.cpp`** instead of libgcc, whose generic version for this
  CPU divides bit by bit. Particles take less than half the time and `float` loops in scripts 40% less.
  Results are identical. `sqrtf()` uses the FPU's instruction, newlib's does not.
- The clock is raised from 222 to 333 MHz at the start.

### Compiler

- **`int32_t` is a `long` in this toolchain.** `Variant`, `PtrToArg` and `GDVIRTUAL` need it to
  be an `int`. Instead of patching the core, `detect.py` redefines the `__INT32_TYPE__` macro
  that newlib builds its types from. Both are 32 bits wide, so libraries stay compatible.
- **`mips` is a macro** with the value 1 in the GNU dialects, and also a variable name in the
  engine: `-Umips`.
- `-G0`, `-Wl,-q` and the SDK's `prxspecs` and `linkfile.prx` are what a relocatable PRX needs.
  SCons must not pass `-s` to the linker, as that removes the relocations.
- PCRE2 is built without its JIT, which needs `mmap`.
- **The runtime replacements are compiled without LTO.** `libc_psp.cpp` and `softfp_psp.cpp` implement
  functions that the compiler calls on its own, after LTO decided what to keep.
- `-fno-threadsafe-statics` and `-mno-check-zero-division` save 1% of the code. An integer division
  by zero gives a wrong result instead of a crash. GDScript checks for it itself.

### Memory

Release template, measured in PPSSPP. "24 MiB" is what a PSP-1000 gives to programs.

| | First version | Now |
| --- | --- | --- |
| `EBOOT.PBP` | 21.1 MiB | 11.4 MiB |
| Code and data in memory | 16.1 MiB | 8.4 MiB |
| Free when an empty project starts, PSP-2000 and later | about 23 MiB | 44.4 MiB |
| Free when an empty project starts, PSP-1000 | does not start | 12.2 MiB |

The scripts, scenes, textures and sounds of a game share the free part. The debug template is much
larger and leaves about 9 MiB free on a PSP-1000.

**The engine itself is the largest user of memory**, as all code is loaded at the start. This is what
made it smaller:

- **Fewer classes and modules**, no 3D, `optimize=size_extra`. `psp.gdbuild` lists the classes that are
  left out.
- **`LAZY_CLASS_BINDING`:** Godot normally registers all methods, properties and signals of 500 classes at
  the start. Now a class registers its members when something asks for them the first time. Together with
  the smaller first allocations below, this freed about 10 MiB of heap, more than anything else.
- **`COMPACT_BINDINGS`:** each method has three or four generated ways to be called. Those for GDExtension and
  C# are gone, and built-in types share one path made from tables. Scripts run at the same speed.
- **`SILENT_ERROR_MACROS`** (release only) removes the texts of all `ERR_FAIL_*` checks. The checks remain.
- **Link time optimization**, 0.8 MiB.
- **Stubs for unused parts:** the 3D scene culling (`rendering_method_psp.h`), the shader compiler, the
  headless display driver, the dummy text server, WebP encoding, Brotli, FreeType drivers for old formats
  (`ftmodule_psp.h`).
- **Smaller first allocations:** `RID_ALLOC_MAX_CHUNK_BYTE_SIZE`, `PAGED_ALLOCATOR_DEFAULT_PAGE_SIZE`, the
  table of `StringName`, the command queue. The defaults are made for thousands of objects.
- **A subset of the default font** (`fonts/`), 24 KiB instead of 64 plus the Brotli decompressor.

To see what takes up space, build with `psp_map=yes lto=none` and use `psp-nm -S -C --size-sort` on the
`.elf` in `bin/`.

- **The heap is taken at once** and is as large as possible, minus `psp_kernel_reserve`. Static
  memory reduces it. A negative `PSP_HEAP_SIZE_KB`, which older homebrew uses for this, is ignored by the
  current SDK, `PSP_HEAP_THRESHOLD_SIZE_KB` works. `OS.get_memory_info()["free"]` includes the part not used yet.
- `MEMSIZE=1` in the EBOOT's PARAM.SFO asks for the large memory, `package.py` keeps it. A PSP-1000
  ignores it, so the same EBOOT works on all models.
- To test a game with the memory of a PSP-1000, set `MEMSIZE` to 0 in PARAM.SFO.
- Every group task leaked in builds without threads, and physics starts them in each step. This
  is fixed in `core/object/worker_thread_pool.cpp`.

### Graphics Engine

- **HW: load the palette after setting the texture mode**, and flush the texture cache after
  both. In the other order a console shows wrong colours.
- **HW: the GE reads memory behind the CPU's cache.** Everything it reads is written back with
  `GuContext::write_back()`, in whole 64-byte lines, and allocated with 64-byte alignment so
  that no other data shares a line. Display lists are written through the uncached mirror.
- **The GE draws frame N while the CPU builds N + 1.** Vertices are double buffered, and memory
  is not freed while a list may refer to it: use `GuContext::free_deferred()`. An updated
  texture gets new memory instead of overwriting the old.
- **Late frames do not wait for the vblank.** With strict V-Sync a frame of 17 ms takes 33. Only
  frames that made it in time wait, others are shown at once with a possible tear.
- **Through mode:** the CPU transforms all vertices to screen pixels. For 2D this is about as
  fast as the GE's matrices, and allows merging different items into one draw.
- **Sprites** (`GU_SPRITES`) are drawn from two corners. If one axis is flipped the GE rotates
  the texture instead, so corners are always sorted and flips go to the texture coordinates.
- **Wide sprites are cut into strips of 64 pixels**, which fit the 8 KiB texture cache.
- **Coordinates far outside of the screen wrap around.** Geometry beyond -1024 to 2047 is
  clipped on the CPU.
- **Textures are swizzled**, stored as blocks of 16 bytes by 8 rows. DXT blocks have the same
  content as in Direct3D, but the colour indices come before the end points, and in DXT5 the
  colour comes before the alpha.
- **No render target for the main viewport.** When a viewport covers its window 1:1, it draws to
  the back buffer directly from the second frame on. This saves 512 KiB of video memory and a
  full screen copy per frame. With a `viewport` stretch mode the game is drawn small and scaled.
- **Framebuffer alpha is the stencil buffer.** The GE can't write blended alpha, so pixels of a
  transparent `SubViewport` are either opaque or empty.
- `rendering/psp/32_bit_framebuffer=false` switches to 16 bits with dithering. It frees
  544 KiB of video memory for `SubViewport`s and fills faster.

### Audio

The engine mixes on the main thread, once per frame, into a ring buffer. A small kernel thread
copies from it to the hardware. A slow frame can only make a gap in the sound, and no lock is
needed. The SRC channel is the only one with a sample rate converter, so the mix rate is free.

### Files

- Each `sceIo` call is expensive, and the engine reads resources a few bytes at a time. Reads go
  through an 8 KiB buffer, larger ones straight to their destination.
- **HW: suspending the console closes all files.** `FileAccessPSP` opens the file again at the
  same position and retries once.
- `sceIo` knows no `..` and dislikes trailing slashes. `OS_PSP::absolute_path()` cleans paths.

### Changes outside of this folder

- `core/io/resource_keep_alive.*`, `resource_loader.*`: the cache for unused assets, see [3D games](README_3D.md).
- `core/os/memory.*`, `core/templates/cowdata.h`: free unused assets before an allocation fails.
- `core/io/compression.cpp`: the zstd context is `static`. `thread_local` is defined away here, so it was created
  for every file.
- `scene/3d/lightmap_gi.*`: `bake()` for scripts. `scene/resources/material.cpp`: no shaders for 3D materials.
- `platform_methods.py`, `core/config/engine.cpp`, `core/os/os.cpp`: the architecture `mips32`.
- `core/object/worker_thread_pool.cpp`: frees group tasks in builds without threads.
- `core/templates/safe_refcount.h`: no lock-free requirement in builds without threads.
- `core/object/gdtype.*`, `class_db.*`, `object.*`: `LAZY_CLASS_BINDING`.
- `core/object/method_bind*`, `core/variant/variant_*.cpp`: `COMPACT_BINDINGS`.
- `core/error/error_macros.h`: `SILENT_ERROR_MACROS`.
- `core/io/logger.*`: removes colour codes from log files without a regular expression.
- `scene/theme/default_theme.cpp`: skips the styles of classes that are not compiled in.
- `scene/register_scene_types.cpp`, `core/register_core_types.cpp`: no setup for disabled classes.
- Several files have small `PSP_ENABLED` blocks that leave something out. Search for that name to see them.

The first three groups are switched on by defines in `detect.py`. Without them the engine is built as
usual, so they can stay in when you merge a newer Godot version.

## Debugging

- `godot_log.txt` is written next to the EBOOT: everything in debug builds, only errors in
  release builds. The same text goes to the kernel's standard output, which PSPLink and
  PPSSPP show.
- `godot_args.txt` next to the EBOOT holds command line arguments, one per line. Useful ones are
  `--verbose`, `--print-fps` and `--main-pack` followed by a path on the next line.
- For automated tests, `ppsspp-headless` can press buttons and take screenshots:

```bash
ppsspp-headless --graphics=software --memstick=ms --timeout-emulated=10 --press=3:0x4000 --screenshot-at=8:shot.png ms/PSP/GAME/MyGame/EBOOT.PBP
```

- After a crash on a console, PSPLink prints the address. Subtract the module's load address,
  and pass it with the `.elf` from `bin/` to `psp-addr2line -Cfe`.

## Testing status

**On a real PSP, only the 3D example game was played so far.** It loads and is playable, slower than in the
emulator. Everything below was tested with PPSSPP (headless, software renderer), which does not show some errors a
console has, see the points marked **HW**. The [tests](porting_guide/tests/README.md) can be repeated, also on a console.

Tested in the emulator:

- The sample: sprites, text, tiled background, physics, particles, `SubViewport`, sound output,
  buttons, saving and loading.
- A page with all kinds of canvas items: flips, transposed and tiled regions, rotation, lines,
  polygons, meshes, multimeshes, nine patches, style boxes, clipping, blend modes, DXT5, reading
  textures back, screenshots with `get_viewport().get_texture().get_image()`.
- Stretch modes `viewport` with `keep` and `canvas_items` with `expand`.
- `package.py`, with a separate and with an included PCK, and the message for a missing one.
- The sample and the measurements above with 24 MiB, as on a PSP-1000.
- 66 lines of results from a script that calls built-in methods, operators, signals, properties, files,
  animations and scenes in many ways: the same as on a PC, with both templates and with `psp_full.gdbuild`.
- Creating every node and resource class of both profiles, drawing all controls and sending them input.
- `softfp_psp.cpp`, against the FPU of a PC (`tests/softfp_test.cpp`).

Not tested on a console:

- The 2D template, and a PSP-1000.
- Files after suspending, exiting with the HOME menu, the analog nub.
- The speed on hardware. PPSSPP does not simulate cache misses, slow memory or the time the GE
  needs, so a console is slower than the table above.
- Long sessions.
