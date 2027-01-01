# Puddling Garden

A small pet game that shows how to make a 3D game for the PSP with this port: baked lightmaps, loading behind
an effect, and the cache for unused assets. See [3D games on the PSP](../README_3D.md) for the engine's side.

You look after Puddlings, creatures made of a drop of water, and watch what becomes of them. There is nothing to win.
They found a village on an island that grows out of the sea.

| Area | What is there |
| --- | --- |
| Sprout Isle | The village. Its land is made by those who live there |
| Aqua Meadow | Green hills, wind turbines and a waterfall that fills a pool |
| Splash Park | A big pool, a mushroom fountain, a water slide and a water gun |
| Aurora Hollow | Night, glowing mushrooms, a lake and a hot spring |
| Bubble Shop | Food, soap, toys, hats and eggs |

## Controls

| PSP | PC | |
| --- | --- | --- |
| D-pad, nub | Arrow keys, WASD | Walk |
| L / R | Q / R | Turn the camera |
| Cross | Space | Use what is in front of you, pick up the young, talk to the grown ones |
| Circle | F | Stroke, back |
| Triangle | Tab | Talk, or look at everybody if nobody is close |
| Square | E | Bag |
| Select | B | Build, on the island |
| Start | H | Help |

## How it plays

- **Land:** creatures wander to the shore and raise land from the sea. What somebody ate decides which: berries make
  meadows, melons beaches, glowcaps glowing groves, peppers warm rocks and cake cotton hills. Every kind of land grows
  another food and another material, which feed the village and its buildings.
- **Building:** you can only make benches, lamps and flower beds. For anything else you mark a place, and those who
  build do the rest. You can lend a hand. The village also plans on its own.
- **Growing up:** droplet, trickle, stream, river. A trickle looks for somebody to learn from who has no junior yet, and
  fills a gap in the village otherwise. Roles are gardener, builder, cook, cleaner, crafter and carer.
- **Hobbies** depend on what stands nearby. Play the piano, carve or look at the stars next to somebody, and they may
  take it up. Artists leave statues, and inspire others.
- **Moods** hover as weather above their heads. Who feels bad works less, throws tantrums or stays alone.
- **Goals and fears:** everybody has one of each. Living with a fear all the time makes anxious, then depressed.
- **Upbringing** stays. Warmth in the first days makes steady adults. Neglected ones hide in a single habit.
- **Minds:** some are autistic or have ADHD, which is inborn. Trauma comes from what happened, borderline and
  narcissistic traits from temperament and upbringing together. They come with strengths, with needs, and with a note
  about what helps, which you see once you know somebody. Several of them can get better.
- **Talking:** ask how they are, about their dreams and about the others. Triangle, then *(Look closer)*, shows their
  needs, life and friends.
- **Trading:** the best presents are not sold. Pebbles lie under things you collect. Somebody will want one.
  A pearl gives the courage to confess a crush, tools unlock skills.
- **Farewells:** old ones die at some point. Those who knew them gather and speak, and mention them later.
- **Leaving:** time stands still while the game is off, and everybody is fed and glad when you return after some hours.
  There is no way to lose the village.
- **The water gun** in the Splash Park shows who somebody is.
- **Swimming** has five levels, learned in any pool, faster while you stand next to it. From level 2 on they take the slide.

### How they talk

Puddlings have no gender, and the texts use neither gendered words nor made-up pronouns. Instead it is part of how they
speak: "this drop" is oneself, others are called by name, by what they do or "that drop", and you are the Tall One.
Feelings are weather. The dead "went back to the rain". Keep to this in `scripts/talk.gd` when you add lines.

## Running it

On a PC, open the folder with the editor of this branch. For the PSP, build the 3D template and package the project:

```bash
python3 platform/psp/package.py platform/psp/garden path/to/godot_editor --3d
```

## What to look at

| File | Shows |
| --- | --- |
| `scripts/life.gd` | The village as pure data: needs, roles, relationships, land. It knows nothing about the screen |
| `scripts/isle.gd` | Ground that is rebuilt while the game runs, a piece per frame, and day and night |
| `scripts/talk.gd` | Everything they say |
| `scripts/main.gd`, `travel()` | The trip: the pad shakes and glows until the next area is in memory |
| `scripts/loader.gd` | Loading a scene one file per frame |
| `scripts/area.gd` | Walking on terrain without physics |
| `scripts/pet.gd` | What pets decide, and animation of rigid parts by code |
| `scripts/fx.gd` | Particles as a MultiMesh of billboards |
| `scripts/hud.gd` | A user interface that is one draw function |
| `addons/garden_builder/` | Builds all levels and bakes their lightmaps |
| `tools/` | Python scripts that draw the textures and synthesize the sounds |

### Trying out the simulation

`scripts/life.gd` runs without the game. This plays 60 days in a second, with how much the player cares (0 to 1) and a
seed, and prints what became of the village:

```bash
godot --headless --path platform/psp/garden -s tools/simulate.gd -- 60 1.0 7
```

Use several seeds when you change numbers. In 24 villages, the average mood was 86 to 94 with full care, 64 to 90 with
some, and 34 to 62 with none.

### The trip between areas

The area you leave stays until the new one is loaded, so the pad can animate. When less than 4 MiB are free, as on a
PSP-1000, the screen turns white earlier: the old area is freed and the rest loads behind the light. Either way the
engine keeps what it can. On a PSP-2000 or later, all areas fit into memory, and going back to one loads nothing. There, `_preload()` also loads
the areas you have not seen yet, file by file during about the first minute of play, so even the first trip has nothing left to load.

The pools and glossy things mirror the area, with one `ReflectionProbe` each that takes its picture once.

**Eggs:** a couple of adults in a fairly good mood has an egg about every three days (a day takes four minutes), as long as there
are fewer than nine creatures. When there is no room, they say so.

**Moving buildings:** Select in front of a building or statue picks it up. A see-through preview follows, red where there is no
room. X puts it down, O cancels. The building stays in its old place until then, so nothing is lost if the game ends meanwhile.

**Start** opens a menu with the help, a switch for reflections, and a speed display: pictures per second, how long the CPU works on
each, and how long it then still waits for the graphics chip. If the last number is near 0, only less work for the CPU helps.

The game saves by itself: every two minutes of play, when a trip starts, after buying something, when somebody reaches a new
swimming level, and when it is left through the HOME menu. Not when the console goes to sleep, as the game simply continues afterwards. The file is
`userdata/garden.json` in the game's folder. The one before stays as `garden.json.old`, and is used if the new one is broken.

### Changing the levels

Levels are made by code, in `addons/garden_builder/builder.gd`. After a change, choose *Project > Tools > Build Garden*,
or run this without a screen (a software Vulkan driver is enough):

```bash
xvfb-run -a godot --editor --path platform/psp/garden -- --build-garden meadow
```

Names of areas and `models` limit what is built. You can also edit the scenes in `areas/` by hand and bake them with the
button of their `LightmapGI`, but the builder overwrites them.

All names, models, pictures and sounds were made for this example.
