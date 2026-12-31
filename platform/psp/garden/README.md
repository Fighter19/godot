# Puddling Garden

A small pet game that shows how to make a 3D game for the PSP with this port: baked lightmaps, loading behind
an effect, and the cache for unused assets. See [3D games on the PSP](../README_3D.md) for the engine's side.

You look after Puddlings, babies made of a drop of water. They have moods, get hungry and dirty, and learn to swim.

| Area | What is there |
| --- | --- |
| Aqua Meadow | Green hills, wind turbines and a waterfall that fills a pool |
| Splash Park | A big pool, a mushroom fountain and a water slide for you and your pets |
| Aurora Hollow | Night, glowing mushrooms, a lake and a hot spring |
| Bubble Shop | Food, soap, toys, hats and eggs |

## Controls

| PSP | PC | |
| --- | --- | --- |
| D-pad, nub | Arrow keys, WASD | Walk |
| L / R | Q / R | Turn the camera |
| Cross | Space | Pick up, put down, teleport, slide, talk |
| Circle | F | Stroke, back |
| Square | E | Bag |
| Triangle | Tab | How your pets are |
| Start | H | Help |

## How it plays

- **Bathing:** put a pet into any pool, or let it jump in by itself. Water washes it, soap does it at once.
- **Swimming** has five levels. A beginner flails on the spot, later it paddles, and in the end it swims laps lying flat.
  It learns by being in the water, faster while you stand next to it and with a swim ring. Each new level earns coins.
  From level 2 on, pets take the slide on their own.
- **Coins** lie around in all gardens.
- **The teleporter** takes you, and the pet in your arms, to another area.
- The game saves at each trip and once per minute.

## Running it

On a PC, open the folder with the editor of this branch. For the PSP, build the 3D template and package the project:

```bash
python3 platform/psp/package.py platform/psp/garden path/to/godot_editor --3d
```

## What to look at

| File | Shows |
| --- | --- |
| `scripts/main.gd`, `travel()` | The trip: the pad shakes and glows until the next area is in memory |
| `scripts/loader.gd` | Loading a scene one file per frame |
| `scripts/area.gd` | Walking on terrain without physics |
| `scripts/pet.gd` | What pets decide, and animation of rigid parts by code |
| `scripts/fx.gd` | Particles as a MultiMesh of billboards |
| `scripts/hud.gd` | A user interface that is one draw function |
| `addons/garden_builder/` | Builds all levels and bakes their lightmaps |
| `tools/` | Python scripts that draw the textures and synthesize the sounds |

### The trip between areas

The area you leave stays until the new one is loaded, so the pad can animate. When less than 4 MiB are free, as on a
PSP-1000, the screen turns white earlier: the old area is freed and the rest loads behind the light. Either way the
engine keeps what it can. On a PSP-2000 or later, all areas fit into memory, and going back to one loads nothing.

### Changing the levels

Levels are made by code, in `addons/garden_builder/builder.gd`. After a change, choose *Project > Tools > Build Garden*,
or run this without a screen (a software Vulkan driver is enough):

```bash
xvfb-run -a godot --editor --path platform/psp/garden -- --build-garden meadow
```

Names of areas and `models` limit what is built. You can also edit the scenes in `areas/` by hand and bake them with the
button of their `LightmapGI`, but the builder overwrites them.

All names, models, pictures and sounds were made for this example.
