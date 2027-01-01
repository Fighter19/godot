# Tests

Each test runs on this PC and in PPSSPP, and compares pictures or text. The projects are plain Godot projects, so they also open in any other Godot 4 editor of about the same version.

## Set up

1. **Templates.** Build both, or only the one you need. See [the guide](../README.md#3-toolchain-and-compiler-flags).

```bash
scons platform=psp target=template_release scu_build=yes
```

```bash
scons platform=psp target=template_release build_profile=platform/psp/psp_3d.gdbuild scu_build=yes
```

2. **Editor**, from the same commit:

```bash
scons platform=linuxbsd target=editor scu_build=yes
```

3. **PPSSPP without a window.** Its name is `ppsspp-headless`. Build PPSSPP with `-DHEADLESS=ON`, or take it from Nix, which was used here (version 2.0.1):

```bash
nix --extra-experimental-features 'nix-command flakes' build -o ppsspp nixpkgs#ppsspp-sdl
```

4. Python 3.9 or later with Pillow. A PC without a screen also needs `xvfb`. `softfp` needs `g++`.

## Run

From the root of the repository:

```bash
python3 platform/psp/porting_guide/tests/run_tests.py --editor bin/godot.linuxbsd.editor.x86_64 --ppsspp ppsspp/bin/ppsspp-headless
```

| Option | Meaning |
| --- | --- |
| `page2d lightmap …` | Only these tests |
| `--memory 24` | The memory of a PSP-1000 |
| `--template-2d FILE`, `--template-3d FILE` | Other EBOOTs, for example to compare an older build |
| `--out DIR` | Where pictures, logs and the packaged tests go |
| `--jobs 3` | How many run at the same time. `speed` always runs alone, at the end |
| `--xvfb` | Use a virtual screen even if there is a real one |

## What they check, and the results to expect

"Difference" is the mean difference of all colour values to the PC, from 0 to 255. The limits only notice when something breaks, so look at the pictures too.

| Test | Checks | Result here |
| --- | --- | --- |
| `softfp` | Double precision functions against the FPU of this PC | 0 failures |
| `page2d` | Flips, repeated textures, rotation, lines, polygons, nine patches, blending, text, DXT | Difference 1.9 |
| `page3d` | Materials, blending, billboards, lights, fog | 8.0, 10.7 |
| `lightmap` | A baked room, and a ball with light probes | 3.2, 4.4 |
| `clipping` | Large triangles near the camera | 3.2, 2.5, 1.1, 1.7 |
| `reflections` | Reflection probe, metallic and rough materials | 13.1, 14.5 |
| `script_results` | 66 lines from calls of built-in methods, operators, signals, files | All the same |
| `controls` | Creates each class, draws all controls, sends input | 166 created, no error |
| `speed` | The table in [the guide](../README.md#11-speed-of-the-cpu) | No limit |

All nine pass with 52 MiB. With `--memory 24`, seven were run and pass: all but `softfp`, which does not use the console, and `speed`.

**Does `clipping` find the error?** Yes. With a template from before that fix, the differences are 62, 84, 24 and 141, and it fails.

Pictures are in `../images`, with the PC on the left.

## On a real console

1. Run the tests once. The packaged ones are in `<out>/memstick/PSP/GAME/`.
2. Copy their folders to `/PSP/GAME/` on the Memory Stick and start them.
3. Compare `userdata/shot0.png` and so on in each folder with `../images`. `godot_log.txt` has the text.

This was not done yet. `page2d` is a good first one.

## Bake the lightmap again

The result is included. To repeat it in `projects/lightmap`, with an editor of this branch and Vulkan:

```bash
godot --headless --path . --import
```

```bash
godot --editor --path . -- --bake
```

With any other editor, open `room.tscn`, select the `LightmapGI` node and press *Bake Lightmaps*.
