# 3D games on the PSP

The PSP's Graphics Engine (GE) draws 3D well, but it has a fixed set of features instead of shaders.
This part of the port maps Godot's 3D nodes to them. It is a separate template, so that 2D games keep
their memory. [`garden/`](garden/README.md) is a small game made with it.

## Building

```bash
scons platform=psp target=template_release build_profile=platform/psp/psp_3d.gdbuild scu_build=yes
```

This writes `bin/godot.psp.template_release.mips32.nothreads.3d.EBOOT.PBP`. Package a project with it:

```bash
python3 platform/psp/package.py path/to/project path/to/godot_editor --3d
```

Set `rendering/renderer/rendering_method` to `gl_compatibility` in the project: it looks closest to what
the PSP draws. Baking lightmaps needs an editor with Vulkan on a PC, a software driver such as Mesa's
lavapipe is enough.

## What works

| Feature | Notes |
| --- | --- |
| `MeshInstance3D`, `MultiMeshInstance3D` | Triangles, lines and points. `material_override`, surface overrides, `next_pass`, transparency |
| `StandardMaterial3D` | Albedo colour and texture, vertex colours, UV1 offset and scale, unshaded, emission colour, cull modes, blend modes, alpha scissor, billboards, nearest or linear filter, no depth test, render priority |
| Lights | Directional and omni, four per object, computed per vertex. Spot lights shine in all directions |
| `LightmapGI` | One lightmap per scene, in sRGB with values up to 2, and light probes for things that move |
| `WorldEnvironment` | Background colour, ambient colour, linear depth fog |
| `Sprite3D`, `Label3D`, `CPUParticles3D`, `ImmediateMesh` | Checked side by side with a PC |
| `Camera3D` | Perspective, orthogonal and frustum, cull masks. Objects out of view are skipped |
| `SubViewport` | Up to 272 pixels high |

## What does not, and what to do instead

- **Shaders** of your own, normal maps, screen space effects: bake them into textures or
  vertex colours. Only the render modes and some properties of materials reach the GE.
- **Skeletons and blend shapes:** build characters from rigid parts and rotate those. The pets of the garden
  do it in a script, `AnimationPlayer` works too.
- **Realtime shadows:** lightmaps for the level, a dark quad below characters.
- **Sky resources:** a dome mesh with an unshaded material and fog disabled.
- **3D physics and navigation** are not compiled in, they are too slow for this CPU. The garden stores
  heights in a grid, and circles to walk around.
- **`GPUParticles3D` and decals** are left out. `CPUParticles3D`, `Sprite3D` and `Label3D` work, but
  each is an object of its own. A MultiMesh of billboards is faster for many small things, see [`fx.gd`](garden/scripts/fx.gd).
- **Mipmaps** are not used, so detailed textures flicker far away. Fog and soft textures hide it.
- **Large triangles near the camera** are cut by the CPU, as the GE drops any triangle with a corner too far outside of
  the screen. Surfaces of 64 triangles or more are divided into groups of 32 when they load: groups out of view are
  skipped, and only those at the edge are cut. One large mesh for a level is fine.
- **Reading a mesh back** (`surface_get_arrays()`) returns nothing on the console for surfaces with more
  than 64 vertices. They only stay in memory in the GE's format. Use `ArrayMesh.ARRAY_FLAG_USE_DYNAMIC_UPDATE`
  for meshes you want to read or change.
- **Light adds up in sRGB**, not in linear space. Several bright lights on one object look different from a PC.
- **Emission** of materials with a lightmap is ignored. Make glowing parts unshaded.


## Reflections

`ReflectionProbe` works, with box projection, `max_distance`, the masks, ambient modes and both update modes. What a
material shows of it depends on `metallic`, `roughness` and `metallic_specular`, as on a PC.

- **How:** the probe draws its six sides, one per frame, into a 128x128 picture of all directions (43 KiB with its blurred
  versions). For each vertex of a reflecting surface, the CPU calculates which part of it is mirrored, and the GE blends
  that over the surface. This costs time for each vertex, so use simple meshes for mirrors. Flat ones need some vertices
  too, about one per half meter, as the picture is stretched between them.
- **Only shiny materials reflect:** `metallic` of 0.05 or more, or `roughness` of 0.6 or less. The default material does
  not, so it costs nothing. Unshaded materials never do.
- **`UPDATE_ONCE`** probes are finished six frames after they appear, or after they are moved. `UPDATE_ALWAYS` draws an
  additional 128x128 view of the scene in every frame. Use the cull mask to leave out what moves, or what is too small to matter.
- **Without a probe**, metal is black, as on a PC without a sky.
- Only the smallest probe around the middle of an object is used, they are not blended. There are no screen space or planar reflections,
  and highlights of lights are not drawn.

## Measuring

`Engine.get_singleton("PSP")` exists on the console only (check with `Engine.has_singleton("PSP")`). `get_cpu_usec()` is how long the
CPU worked on the last frame, `get_ge_wait_usec()` how long it then waited for the GE. Measure on a real console: PPSSPP does not
imitate the speed of the GE or of the memory, and reports almost no waiting.

## Loading

- **The start:** the PCK is read into memory by a thread of its own, from the very beginning. Most of the start is work for
  the CPU (compiling scripts, above all), so the two overlap. This needs the size of the PCK and 24 MiB of free memory, and is
  skipped on a PSP-1000. The memory is given back when the game runs out of it. Meanwhile a turning circle shows that the console
  has not stopped.
- **While playing:** there are no loading threads, but a scene can be loaded one resource per frame. See
  [`loader.gd`](garden/scripts/loader.gd), and `_preload()` in [`main.gd`](garden/scripts/main.gd): the garden loads all other areas during about the first
  minute, with pauses between the files. The engine keeps them in memory, see below.
- **Meshes** are converted for the GE when a node first uses them. The loader does this right away with a temporary
  `MeshInstance3D`, or all of them would be converted together when the area appears.

## Lightmaps

They cost a second pass over the mesh and no lighting calculation, and are the best way to a good look here.

1. Give static meshes a second UV set: *Mesh > Unwrap UV2* in the editor, `ArrayMesh.lightmap_unwrap()` in a tool
   script, or the import option *Light Baking: Static Lightmaps*. Choose large texels, 0.2 to 0.5 m.
2. Add a `LightmapGI`. **Turn `directional` off**, the GE can't use it. Set the lights to *Static*, or they are
   added a second time in realtime.
3. For objects that move, choose *Generate Probes* and set their `gi_mode` to *Dynamic*. They get an ambient and
   one directional light from the nearest probes.
4. Bake. In a tool script, this branch adds `LightmapGI.bake(from_node, image_data_path)`, see
   [`builder.gd`](garden/addons/garden_builder/builder.gd). It only works while the editor runs, because the baked
   image has to be imported.

Layers of up to 256x256 texels use 32 bits, so gradients stay smooth, 256 KiB each. Larger ones, up to 512x512, use
dithered 16 bits. In the files they are compressed (BC6H, 64 KiB for 256x256). Decoding those takes the PSP a
while, so the renderer does four strips of 16 rows per frame, and the rest when something with that lightmap is drawn.

**Texture imports:** disable *Detect 3D* for textures, or the editor imports them again with mipmaps and
compression the first time a 3D material uses them. For games that load levels on a PSP-1000, set *Compress Mode* to
*VRAM Compressed* for everything from 128x128 texels on. The GE reads that format directly. A PNG with up to 256
colours looks a little better, but is unpacked to 32 bits first (64 KiB for 128x128) and shrunk to 16 KiB. This
leaves gaps in memory that are just too small for the next picture.

## The cache for unused assets

Godot frees a resource when nothing uses it anymore, and going back to a level loads everything again. On this
branch, `ResourceLoader` can hold on to textures, meshes, materials, scenes, sounds, fonts and lightmaps. They are
freed when memory runs low, starting with the one that was not requested for the longest time. What is in use is never
freed.

| Project setting | Default | Meaning |
| --- | --- | --- |
| `memory/resource_cache/keep_unused_assets` | on for the PSP, otherwise off | Turns it on |
| `memory/resource_cache/min_free_memory_kb` | 3072 | Below this, unused assets are freed |
| `memory/resource_cache/max_assets` | 4096 | More than this are not kept |

- It works in 2D games and in the 2D template too.
- Before a large allocation fails, more assets are freed and it is tried again. This covers textures, vertex buffers, arrays
  and the decoders (WebP, zstd, FreeType), by wrapping `malloc()`, see `libc_psp.cpp`.
- `ResourceLoader.get_kept_assets_info()` returns `count`, `hits` and `evictions`.
  `free_unused_assets()` empties the cache, `set_keep_unused_assets(false)` turns it off.
- **Changes stay.** A material that a script changed still has the change when it is loaded the next time. Call
  `duplicate()` first where that matters.

## Memory on a PSP-1000

The garden starts with 4.5 MiB free there, and 37 MiB on later models. What it took to change levels for as long as you like:

- **Free memory in pieces is the problem**, not the amount. Loads failed with 5 MiB free, as no gap had 64 KiB.
- Use compressed textures, see above, and keep single meshes below 100 KiB.
- **Hold on to what can be needed at any time**, such as the pets here. What is loaded in the middle of play may find no gap.
- When little is free, let go of the old level before loading the next one, and call `free_unused_assets()`: many small
  gaps become large ones. `travel()` in [`main.gd`](garden/scripts/main.gd) does it when less than 4 MiB are free.
- `load()` can return `null`. Check it.

## Loading without a loading screen

There are no threads, so `load()` blocks. [`loader.gd`](garden/scripts/loader.gd) looks up what a scene depends on with
`ResourceLoader.get_dependencies()` and loads one file per frame. Whatever is in the cache takes no time. The garden shows its
teleporter meanwhile, and the longest it stands still is the largest single file.

## Testing status

The garden was played on a real PSP: it loads and is playable, slower than in the emulator. These were tested in PPSSPP only:

- The garden played by a script through all areas, with the memory of a PSP-1000 and of later models, 15 trips each.
- The four baked areas and a page of 3D features, compared with pictures from a PC.

On a console, expect lower frame rates than in the emulator, which does not imitate the speed of the GE and of memory.

## How it works

- `scene_renderer_psp.cpp` is the renderer: culling, sorting, lights, state. `light_storage_psp.cpp` holds lights and
  lightmaps. Meshes are in `rasterizer_psp.cpp`.
- `StandardMaterial3D` normally generates a shader. On the PSP it only writes a few words into the code (`material.cpp`),
  which the renderer looks for.
- **Vertices** are converted when they are drawn first: UV, normal in 8 bits, position. Lightmapped surfaces have a second buffer
  with UV2 and position.
- **Lightmap pass:** the same triangles again, with the depth test at *equal* and the blending `2 * source * destination`. This
  is where the maximum of 2 comes from. It matches exactly as both passes use the same positions and matrices.
- **The depth buffer** takes 272 KiB of video memory, from the first 3D frame on. It has 16 bits: keep the camera's near
  plane at 0.2 or more.

## Lessons from the example's village

- **Scripts need memory while they load.** Scripts that refer to each other by type are parsed together, and all their
  syntax trees exist at the same time. 160 KB of GDScript was too much for a PSP-1000. This branch makes the nodes of the
  tree smaller (`GDScriptParser::Rare`), which made it fit. If a game stops before its first picture, look there.
- **Do not change packed arrays that come from a scene.** Equal values are stored once in an exported scene, so two empty
  `PackedFloat32Array` properties can be the same array, and the scene itself stays in the cache. Assign a new array
  or a `duplicate()` first. In the editor the bug does not show.
- **Every font size has its own glyph texture.** Use few sizes, and measure a text in each of them at the start, while
  there is still a large free block.
- **Land that changes cannot have a lightmap.** Vertex colours, one directional light and ambient light look close enough.
