# Tessera

English | [中文](README.zh-CN.md)

Tessera is middleware for generating and simulating worlds: one world engine together with a set of branch engines, each usable on its own. Games can load it as runtime middleware, and editors and toolchains can load it as development middleware. Developers and agents call it through the same JSON interface. Results can be used directly, or exported for a target editor as files, a directory or a zip.

Play online: [*No Such Person*, night one](https://jcplus.github.io/tessera/no-such-person), an HD-2D horror game set in a small snowbound town. It runs in the browser, is in Chinese and has its own code, separate from the engines ([source](demo/no-such-person/)).

Watch online: [*Caligo Tempestas*](https://jcplus.github.io/tessera/caligo-tempestas), a three-minute film of an armoured convoy ambushed in a snowbound valley, played live in the browser. Its valley, fire and soldiers were made with these engines and baked into the page ([source](demo/caligo-tempestas/)).

Licence: Apache License 2.0.

## Components

| Engine | What it does | Standalone |
| --- | --- | --- |
| `world` | Loads, orders and drives the branch engines; runs recipes; realtime / bake / hybrid modes; loads external engines | `libtessera` |
| `planet` | The planet under the map (virtual mode): latitude, longitude and heading, sun and moon directions, day length, tides and sea level, gravity, climate band, curvature of the ground. Defaults to a 1:1 Earth; radius, gravity, day length, year length and axial tilt can be changed | Loaded with `world` |
| `terrain` | Height field and ground cover: brushes, area shaping, routes (ridges, canyons, river channels, ramps, dirt tracks), procedural generation, import | `libtessera_terrain` |
| `weather` | Weather that follows the climate of the place: monthly means for ten climates, wet and dry spells, drizzle, steady rain, showers, snow, fog, gales. The land shapes wind, rain and snow cover. `forecast` shows what will happen. Sunlight scattered in the air gives the colours of day, dusk and night; thunderstorms bring lightning, with the time its thunder arrives. Showers move with their clouds, roofs keep the rain off, and the ground gets wet and dries. Outputs lighting, clouds for `render`, and rain and meltwater for `hydro` | `libtessera_weather` |
| `hydro` | Shallow-water flow: pour, rain, sources, drains, emptying. Water with momentum and bed friction. Map edges are open: water runs on beyond them, rivers come in from outside, and the sea and lakes go on outside; `hydro.rivers` waters every valley of a landscape. Outputs sea areas and a current field; rains with the weather, and the wind raises a sea on open water. `hydro.swell` sends in swell that breaks with foam and runs up the beach. Steps in real time or bakes to rest; Metal GPU | `libtessera_hydro` |
| `sand` | Loose sand on the ground: dry sand runs down to its slope of rest, damp sand stands. Currents and surf carry it, water soaks in and wells out, and digging and pouring move real volumes. No sand is made or lost | `libtessera_sand` |
| `stone` | Loose stones cut along joints and bedding: boulders, blocks, slabs, shards and pebbles in granite, sandstone or limestone. Scree rolls down steep faces and gathers at the foot, streams sort and round what they move, and every stone rests on the ground or on others. Cliffs, outcrops and steep slopes are bare rock with beds, cracks and overhangs, joined to the ground without a seam | `libtessera_stone` |
| `flora` | Vegetation: 27 species in six archetypes (broadleaf, conifer, palm, shrub, herb, succulent), grown from branch skeletons with ages, seasons and detail levels; layered woodland by climate; scattering by style, density and site rules; avenues, thinning, replacing, clearing. `turf` lays grass to a cover you ask for and reports what it reached; it is trodden down and rises again. `moss` settles on stones, rock and walls; `climb` sends ivy and creepers up them, clear of windows. Plants bend with the gusts | `libtessera_flora` |
| `settlement` | Roads and buildings: `develop` grows a farmstead, village, town or city from the population density and climate at the planet location (graded road network with bridges, the land between the roads cut into plots that all front a road, front doors facing the road, levelled road beds and foundations, mills, docks and fields). Buildings are rectangles, L, T, U or courtyards with windows by floor; walls and sills hold back water; windows and street lamps are lit at night. Single buildings, added roads, castles, flags | `libtessera_settlement` |
| `fire` | Flames and smoke as a flow of hot gas: campfires, bonfires, burning houses, chimneys that smoke when homes cook or heat. The wind carries the smoke, land and roofs turn it aside. Hosts that draw smoke themselves can read it | `libtessera_fire` |
| `navigation` | What it costs to walk where, for feet, hooves, paws and waders: slopes, water, roads, bridges, resting bodies, drops. A* paths, shared flow fields, reachability; people and animals keep out of each other’s way | `libtessera_navigation` |
| `flight` | Aircraft: take-off run, climb by spare thrust, banked turns, crabbing in wind, path following clear of terrain | `libtessera_flight` |
| `effects` | Light, fire and smoke to look at: bursts with flash, fireball, smoke and sparks; models that run along a given line with a jet and a trail | `libtessera_effects` |
| `fauna` | Animals: deer, sheep, foxes, horses, flocks of birds, shoals of fish and sea fish; further species are data. They are placed by habitat, roam in groups, drink, graze, rest and flee; sea fish drift with the current. Gaits follow the speed. Six horse breeds can be ridden along a route, on hooves that stay where they are set down. `look` changes how a species looks | `libtessera_fauna` |
| `people` | Residents in households, with work, daily hours and shelter from rain. Bodies are fitted to sex, age, height, weight and other measures, with faces that move and blink. They walk in four gaits and run in three without sliding feet; `pose` puts a person into a pose from plain numbers, with hands that grip. `wear` dresses them in capes, scarves, skirts or sashes in nine fabrics; the body itself can have a knitted cap with hanging ears, a rucksack, wide striped sleeves and boots | `libtessera_people` |
| `physics` | Boxes, spheres, capsules and convex shapes; collision, buoyancy, wind drag, sails, rudders, lasting forces, lamps on bodies, blasts that cover weakens, upright bodies that walk, bodies pinned in place, joints, and ropes that hang, trail in the wind and hold what is tied to them. Contacts, splashes and hits are told as events. Built-in solver, or Jolt | `libtessera_physics` |
| `render` | Shared renderer: draws the render packets of every engine into an image, with cascaded sun shadows, volumetric clouds, stars, lamps, wet ground, valley mist, smoke and fire, and the view under water; CPU software rasteriser, Metal or Vulkan | `libtessera_render` |

`terrain`, `hydro`, `settlement`, `flora`, `weather`, `fauna` and `people` are the core engines of a world. Every world stands on a planet: `world` loads `planet` automatically. The planet only supplies parameters and boundaries and produces no mesh, so all computation stays inside the map. All engines share one game clock (host op `clock`). Host op `record` reads any record directly, for example `fauna.animals`, `people.agents` or `weather.state`.

Each engine has a core (the algorithms) and `present` (neutral render packets). Drawing is left to the `render` engine; a host can also skip it and take the render packets, glTF or OBJ into its own renderer. The design is described in [How it fits together](#how-it-fits-together).

## Building

Requires CMake 3.20+ and a C++20 compiler. On macOS the Metal GPU backend is enabled automatically. Optional Vulkan, WASM and a local Unity package are covered under [Editors and platforms](#editors-and-platforms). Directory exports accept `incremental:true` to skip files whose bytes are unchanged.

```bash
cmake -S . -B build
```

```bash
cmake --build build -j
```

```bash
python3 tests/run.py
```

Outputs in `build/`: `libtessera` (the full middleware), `libtessera_<branch>` (a single branch engine), `tessera` (command line) and `libtessera_example_external` (an example external engine).

### Optional physics and geometry backends

There are no external dependencies by default. The optional backends are Jolt Physics 5.3.0 and Manifold 3.2.1, compiled statically from local source trees and never downloaded by the default build. Unpack their sources into `build/deps/`, then enable one or both; nothing needs to be installed system-wide:

```sh
cmake -S . -B build/solid \
  -DTESSERA_WITH_JOLT=ON -DTESSERA_JOLT_SOURCE_DIR="$PWD/build/deps/JoltPhysics-5.3.0" \
  -DTESSERA_WITH_MANIFOLD=ON -DTESSERA_MANIFOLD_SOURCE_DIR="$PWD/build/deps/manifold-3.2.1"
cmake --build build/solid -j
ctest --test-dir build/solid --output-on-failure
```

Check `engine.branches.physics.dynamics` and `engine.branches.settlement.walls` with `build/solid/tessera describe`. When enabled they read `jolt` and `manifold`; otherwise `builtin`. To use an optional build from Python, point `TESSERA_LIBRARY` at `libtessera.dylib` or `libtessera.so` in that directory.

#### Rigid bodies and constraints

```python
body = w.call("physics.add", position=[12, 5, 12], size=[2, 1, 1], ccd=True)
pin  = w.call("physics.constrain", type="hinge", a=body["id"],
              anchor=[11, 5, 12], axis=[0, 0, 1])
w.tick(1 / 60)
w.call("physics.unconstrain", id=pin["id"])
```

Constraint types are `fixed`, `point` (ball joint), `hinge`, `distance` and `rope` (no farther apart than `length`); both backends have them. Pass `b` to connect another body; omit it or pass 0 to connect to the world. Anchors and axes are in world coordinates. A distance constraint takes the other end in `anchor_b`, which is required when connecting to the world. By default Jolt sweeps translation along a straight line, and subdivides the time step for rotating boxes by the speed of their corners, so long thin bodies spinning fast about a fixed axis do not miss contacts. Turn this off per body with `ccd:false`. The built-in backend has discrete collision only.

A body added with `pinned=True` stays where it is and bears others. `physics.rope` hangs a rope from a body, from a place or between two of them:

```python
shelf = w.call("physics.add", position=[12, 9, 12], size=[3, .3, 1], pinned=True)
lamp  = w.call("physics.add", position=[12, 6, 12], size=[.4, .3, .4], material="metal")
w.call("physics.rope", a=lamp["id"], anchor=[12, 6.15, 12], b=shelf["id"], anchor_b=[12, 8.85, 12], length=3)
w.call("physics.rope", anchor=[4, 8, 12], anchor_b=[10, 8, 12], length=7)   # a slack cable
w.call("physics.rope", a=lamp["id"], anchor=[12, 5.85, 12], length=1.5)     # a loose end
```

The points of all ropes are in the table `physics.strands` (id, x, y, z, radius), renewed every step; `present` gives them a skin in the mesh `physics.ropes`.

With both Jolt and Manifold enabled, `engine.branches.physics.building_collision` in `describe` reads `mesh`. Bodies of a suitable size can pass through door and window openings and collide with walls and floors indoors. Doors and glass are for display only, and no building export is needed first. Other configurations read `box`, and buildings are solid bodies, one for each wing and one for its pitched roof.

#### Watertight buildings and terrain booleans

```python
import base64
from pathlib import Path

w.call("settlement.place", mode="single", type="house", x=32, z=32)
solid = w.call("settlement.solid", index=0, operation="building", format="glb")
Path("house.glb").write_bytes(base64.b64decode(solid["base64"]))
```

`index` is the zero-based position in `settlement.sites`. The result is a single mesh in world coordinates, in metres, Y up, with its triangle count, volume (cubic metres) and a closure check. With `format` set to `mesh` it returns flat `positions` and `indices` arrays; `glb` and `obj` return Base64. Solid output uses one colour and is separate from the ordinary scene export, which keeps materials and instances.

| operation | Output |
| --- | --- |
| `building` | The whole building, including foundations and roof |
| `union` | Building united with the local terrain |
| `intersection` | The part buried in the terrain |
| `above` | Building minus the terrain |
| `cut` | Local terrain minus the building |

Terrain modes need `terrain.height`. The local area is the building's world bounding box grown by `margin` metres (default 2, range 0–64), snapped to the grid and clipped to the map edge. The operation never changes the terrain itself, and an empty result is an error.

## Usage

Run a recipe from the command line and export for Godot:

```bash
./build/tessera run examples/recipes/valley.json --out out/valley.zip --profile godot
```

Another example, `examples/recipes/harbour.json`, is a small fishing harbour joined to the virtual sea: the coast is dug out to the map edge, the east and north edges open onto the sea, and shoals of sea fish swim in and out.

Python (also works in the scripting environments of Blender, Maya, 3ds Max and C4D):

```python
import sys; sys.path.insert(0, "bindings/python")
from tessera import Tessera

with Tessera(size=257, seed=7, device="auto") as w:
    w.call("terrain.generate", amplitude=14, island=True)
    w.call("hydro.rain", depth=0.2)
    w.call("world.bake", max_seconds=300)
    w.call("flora.scatter", circle={"x": 128, "z": 128, "r": 60}, style="mixed")
    w.export("out/island", profile="unreal")
```

C:

```c
#include "tessera/tessera.h"
ts_host* w = ts_open("world", "{\"size\":193}", NULL);
char* r = ts_call(w, "terrain.brush", "{\"x\":96,\"z\":96,\"radius\":12,\"amount\":3}");
ts_free(r);
ts_close(w);
```

C# (Unity and others): `bindings/csharp/Tessera.cs`. The full list of operations and parameters: `tessera describe`, or run `python3 tools/gen_docs.py`, which writes it to `docs/ENGINES.md` together with every channel and record, their components, units and ranges.

### Recipes and agents

An agent needs three steps: `describe` lists every engine, operation and parameter; then call `"<engine>.<op>"`, or write several steps as a recipe; then `export`. Every call returns `{"ok":true,"result":...}` or `{"ok":false,"error":"..."}`.

```json
{
  "engine": "world",
  "options": {"size": 193, "seed": 21, "device": "auto"},
  "steps": [
    {"op": "terrain.generate", "args": {"amplitude": 12, "scale": 70}},
    {"op": "world.bake", "args": {"max_seconds": 300}},
    {"op": "settlement.develop", "args": {"density": "village"}}
  ],
  "export": {"profile": "unreal", "out": "out/valley.zip"}
}
```

Run it with `tessera run recipe.json` (`--out`, `--profile` and `--device` override it), or inside a host with `world.run`.

- Coordinates are metres from the corner of the grid, `x` and `z` from 0 to `size-1`.
- Areas are `circle: {x,z,r}`, a closed `path`, or a `path` with a `radius` for a strip along a line.
- Randomness comes only from `seed`. The same input on the same device gives the same output; CPU and GPU differ only by rounding.
- An operation that fails its checks changes nothing. A recipe stops at the step that fails; the steps before it stand.
- A branch engine on its own (`Tessera(engine="hydro")`) takes operations without the prefix. Write the inputs it lacks with the host op `channel`, for example `terrain.height`.
- `save` writes everything, down to the momentum of the water, and `load` goes on from there. On the command line, `tessera call ENGINE OP ARGS --state snapshot.json` keeps state between calls.

## Output

`export` supports `package` (lossless channels and records), `heightmap` (RAW16 and 16-bit PNG), `cover`, `water`, `glb`, `obj`, `instances` (JSON/CSV) and `preview`, converting axes and units by `profile`: `generic`, `unreal`, `unity`, `godot`, `cocos`, `gamemaker`, `blender`, `max`, `c4d`. Output can be written as a directory or a zip, or returned inline as Base64. Every export includes `manifest.json`, listing the files, the coordinate conventions and the import steps. How to bring the output into each editor is described under [Editors and platforms](#editors-and-platforms).

## Devices

CPU by default. Pass `device` when opening a host:

- `"gpu"`: the GPU is required. Opening detects the GPU and runs a self-test computation; if no GPU is found or the self-test fails, opening raises an error. A GPU failure while running also raises an error and never falls back to the CPU.
- `"auto"`: uses the GPU when available, otherwise the CPU, with a note in `notes`.
- `"cpu"`: CPU only.

Metal and Vulkan cover water, waterfalls, sand, fire and rendering; everything else runs on the CPU. Every GPU path has a CPU path with the same laws and a test that compares them. `tessera devices` shows what was detected.

## How it fits together

```
host (game, editor plug-in, command line, Python, agent)
   │  C ABI: ts_open / ts_call / ts_tick, JSON in and out; ts_channel / ts_view, binary reads
   ▼
root engine: world, or any one branch engine
   │  world routes "<engine>.<op>" and ticks the branches in order of what they need
   ▼
branch engines (engines/<id>/): read and write channels and records, never call each other
   ▼
kernel (src/kernel) and archetypes: bodies, plants, rock, craft
```

- **Channel**: a square grid of floats, one sample a metre, such as `terrain.height` or `hydro.depth`. `ts_channel` reads and writes it without a copy.
- **Record**: a JSON list or object, such as `settlement.sites` or `people.agents`.
- **Table**: rows of floats for hosts, such as `physics.poses`, read with `ts_view`.
- **Render packet**: neutral meshes, instances, lamps and volumes, right-handed, Y up, in metres. Skinned meshes carry joints and clips. The host op `present` makes them, for chosen engines or meshes only if asked; each list has a version that changes only with its content.

There is one water surface, used alike for drawing, buoyancy and queries.

**Queries.** `world.raycast` finds the nearest of land, water, buildings, stones, bodies, people, animals and aircraft, many rays to a call. `world.sample` gives ground, water, current, wind and whether a point is indoors. `world.events` tells contacts, hits, splashes, breakers, lightning, fires and people going through doors, once each. Rays do not see trees or bridge decks.

**Modes.** `realtime` advances with `ts_tick(dt)`. `world.bake` runs everything to rest and freezes it. `hybrid` bakes first and then goes on in real time.

**External engines.** Any language that exports C functions can supply one: export `ts_engine_entry` and return a `ts_engine_api`. It need not link the host library. Example: `examples/external/stones.c`.

## Known limits

| Engine | Limits |
| --- | --- |
| `terrain` | On 257 m maps of mountains, valleys are less concave than real ones. `terrain.region` informs hosts only |
| `hydro` | One sample a metre: hulls narrower than about 2.5 m hardly part the water. Rivers that only graze the border are left out. Spray is told as events, not drawn |
| `sand` | One sample a metre, no ripples or footprints; no suspended sand; rivers bring none in from outside |
| `stone` | Contacts between stones are a few centimetres off; talus only shows where stones come to rest |
| `weather` | No sound. Steady rain and snow fall alike over the whole map; lightning does no damage |
| `settlement` | On slopes many lots stay empty: about a third to two fifths in hills, seven tenths in mountains. Water does not push walls over. No interiors or tunnels |
| `flora` | Moss and climbers do not grow on trees or bridges; climbers and moss do not sway; blades of grass are drawn to about 40 m and are not exported |
| `fire` | Does not spread, does not burn bodies, and rain does not put it out |
| `navigation` | Dense crowds queue in narrow places |
| `flight` | No sideslip, spin or landing, and aircraft do not avoid each other |
| `effects` | For the eye only: no thrust, damage or guidance. Smoke does not drift with the wind |
| `people`, `fauna` | Poses are not checked for balance; feet do not tilt with a slope; the ball of the foot sinks up to 2.5 cm in a run. Folds of cloth can pass through each other, most in seated skirts. Loose clothes do not meet a cap or a rucksack, so a scarf or cape goes through them. Bodies that hit people are stopped as by a wall; there is no injury |
| `physics` | Nothing breaks. The built-in solver has discrete collision. A rope holds two ends by the straight line between them, also where it runs over an edge; bodies do not feel its weight, and ropes do not meet each other |
| `render` | Water does not refract, and hills and houses are a single dark tone in reflections. Mist ends at the map border |

## Editors and platforms

There are two ways in. A host can load the library and call it, or it can read the files that `export` writes for a `profile`. `manifest.json` states axes, handedness, units and import steps, so an engine without a profile can read them too.

| Target | Profile | At run time | From files | State |
| --- | --- | --- | --- | --- |
| Unreal Engine 5 | `unreal` | `bindings/unreal` plug-in | `heightmap.r16` as a Landscape, `scene.glb` by Interchange, `instances.csv` in centimetres, Z up | Files tested; plug-in assembled, not compiled in the editor |
| Unity | `unity` | `bindings/unity` package | Terrain Import Raw, `scene.glb` by glTFast | Component compiled and run with Unity 6 outside the editor |
| Godot 4 | `godot` | `bindings/godot` extension | Drop in `scene.glb`; `heightmap.png` for HeightMapShape3D | Files tested; extension not run in the editor |
| Cocos Creator | `cocos` | Native plug-in on the C ABI | `scene.glb` | Files tested |
| GameMaker | `gamemaker` | Extension on the C ABI | `preview.png` as the map, `instances.json` in pixels | Files tested |
| Blender | `blender` | `bindings/python/tessera.py` | `scene.glb`, `instances.json` with Z up | Files tested; binding tested outside Blender |
| 3ds Max, Cinema 4D | `max`, `c4d` | Python binding | `scene.glb` (2023 and later) or `scene.obj` | Files tested |
| Anything else | `generic` | Any language on the C ABI | `data/*.f32`, `records.json`, glTF | Tested |

"Files tested" means that the test suite checks their structure. No import inside an editor has been verified.

**Axes.** Inside, grid x is +X and grid z is +Z. glTF files always use glTF axes. Instance positions become:

| Profile | Position | Yaw |
| --- | --- | --- |
| `unreal` | (x·100, z·100, y·100) cm | negated |
| `unity` | (x, y, n−1−z) | negated |
| `blender`, `max` | (x, −z, y) | same |
| `c4d` | (x, y, −z) | negated |
| `gamemaker` | (x·px, z·px), px pixels a metre | same |
| others | (x, y, z) | same |

Instances face +Z and are turned by roll (right side down), then pitch (nose up), then yaw. Those that pitch or roll also carry a quaternion in `instances.json` and `instances.csv`.

**Godot.** The host project supplies a `godot-cpp` target that matches its editor (4.3 or later) and adds Tessera with `add_subdirectory`. Build `tessera_godot`, then put `godot/addons/tessera` from the build directory at `res://addons/tessera`. In GDScript: `TesseraWorld.new()`, `open_world`, `request`, `step`, `close_world`.

**Unreal.** `cmake --build build --target tessera_unreal`, then copy `build/unreal/Tessera` into the project's `Plugins/` and compile the project. Blueprints use a `TesseraWorld` object: Open World, Request, Step, Close World.

**Unity.** `cmake --build build --target tessera_unity`, then add `build/unity/com.tessera.world/package.json` from disk in the Package Manager. It holds the native library of the current platform only. Add the `TesseraWorld` component and call `Session.Call(op, json)`.

**WebAssembly.** Needs Emscripten and Node.js. The browser must support WebAssembly SIMD and native exceptions. CPU only.

```sh
emcmake cmake -S . -B build/wasm
cmake --build build/wasm -j
ctest --test-dir build/wasm --output-on-failure
```

Keep `host.mjs`, `three.mjs`, `tessera.mjs` and `tessera.wasm` in one directory. `three.mjs` turns meshes and instances into three.js geometry, updates only what changed and blends between steps; see `examples/three/main.mjs`.

```js
import { createTessera } from "./host.mjs";
const world = (await createTessera()).open("world", { size: 65 });
world.call("physics.add", { position: [16, 4, 16] });
world.tick(0.05);
```

**Vulkan.** Off by default. Needs Vulkan headers, a loader, glslc and Python 3. Tested on one device only, an Apple M2 Pro through MoltenVK.

```sh
cmake -S . -B build/vulkan -DTESSERA_VULKAN=ON
cmake --build build/vulkan -j
python3 tests/run.py --bin build/vulkan --gpu-check vulkan
```

## Layout

```
include/tessera/   C ABI (tessera.h), kernel headers (kernel/, gathered in kernel.hpp), body module (body/), plant module (plant/)
src/kernel/        JSON, context, host, skinning, device layer; io/ holds the file formats
src/body/          Creature archetypes: standard skeletons, bodies and motion for bipeds, quadrupeds, winged and finned
src/plant/         Plant archetypes: standard growth for broadleaf, conifer, palm, shrub, herb and succulent
src/rock/          Stone archetypes: boulders, blocks, slabs, shards and pebbles, cut and weathered; rock faces
src/craft/         Craft archetypes: fighter, flying wing and missile, skinned over sections and trimmed where parts meet
engines/<id>/      One directory per engine; larger engines split into files by responsibility
tools/             Command line and documentation generator
bindings/          Python, C#, Godot, Unreal, Unity, WASM
examples/          Recipes, a three.js page and an example external engine
tests/             Test suite
```

## Papers

**Methods in the code.** Independent implementations of published methods, adapted to this project.

| Work | Title | Published in | Used for |
| --- | --- | --- | --- |
| Runions, Lane, Prusinkiewicz 2007 | [Modeling Trees with a Space Colonization Algorithm](https://doi.org/10.2312/NPH/NPH07/063-070) | Eurographics Workshop on Natural Phenomena | Branch skeletons of trees and shrubs (`src/plant/skeleton.cpp`) |
| Gibson 1998 | [Constrained elastic surface nets: Generating smooth surfaces from binary segmented data](https://doi.org/10.1007/bfb0056277) | LNCS (MICCAI) | Continuous skin of bodies: one vertex per crossed cell (`src/kernel/shape.cpp`) |
| Magnenat-Thalmann, Laperrière, Thalmann 1988 | [Joint-dependent local deformations for hand animation and object grasping](https://doi.org/10.20380/GI1988.04) | Graphics Interface '88 | Linear blend skinning (`src/kernel/skinning.cpp`) |
| Reynolds 1987 | [Flocks, herds and schools: A distributed behavioral model](https://doi.org/10.1145/37402.37406) | Computer Graphics 21(4) | Separation, alignment and cohesion of flocks (`engines/fauna/`) |
| Hart, Nilsson, Raphael 1968 | [A Formal Basis for the Heuristic Determination of Minimum Cost Paths](https://doi.org/10.1109/tssc.1968.300136) | IEEE Trans. Systems Science and Cybernetics 4(2) | A* path search (`src/kernel/paths.cpp`) |

**Measurements in the human joint table** (`src/body/joints/biped.json`). Some entries are derived from the published numbers. The table also draws on references that are not papers, and joints without a reliable measurement stay unset.

| Work | Title | Published in | Used for |
| --- | --- | --- | --- |
| Ludewig et al. 2009 | [Motion of the Shoulder Complex During Multiplanar Humeral Elevation](https://doi.org/10.2106/jbjs.g.01483) | J Bone Joint Surg Am 91(2) | Shoulder, clavicle and scapula: ranges and shared motion |
| Mount, Whitmore, Stealey 2003 | Evaluation of Neutral Body Posture on Shuttle Mission STS-57 (SPACEHAB-1) | NASA TM-2003-104805 | Comfort angles |
| Abdelhafiz et al. 2023 | [Biomimetic Tendon-Based Mechanism for Finger Flexion and Extension in a Soft Hand Exoskeleton](https://doi.org/10.3390/s23042272) | Sensors 23(4) | Coupling of the last two finger joints |
| Xu et al. 2022 | [The 6 degrees-of-freedom range of motion of the L1–S1 vertebrae in young and middle-aged asymptomatic people](https://doi.org/10.3389/fsurg.2022.1002133) | Front Surg 9 | Lumbar ranges |
| Pearcy et al. 1984 † | [Three-Dimensional X-ray Analysis of Normal Movement in the Lumbar Spine](https://doi.org/10.1097/00007632-198404000-00013) | Spine 9(3) | Split between lumbar flexion and extension |
| Borkowski et al. 2016 | [Challenging the Conventional Standard for Thoracic Spine Range of Motion](https://doi.org/10.2106/jbjs.rvw.o.00048) | JBJS Reviews 4(4) | Thoracic ranges |
| Moroney et al. 1988 | [Load-displacement properties of lower cervical spine motion segments](https://doi.org/10.1016/0021-9290%2888%2990285-0) | J Biomech 21(9) | Cervical stiffness |
| Panjabi, Brand, White 1976 † | [Three-dimensional flexibility and stiffness properties of the human thoracic spine](https://doi.org/10.1016/0021-9290%2876%2990003-8) | J Biomech 9(4) | Thoracic stiffness |
| Schultz et al. 1979 †; Berkson et al. 1979 † | Mechanical Properties of Human Lumbar Spine Motion Segments, [Part I](https://doi.org/10.1115/1.3426223), [Part II](https://doi.org/10.1115/1.3426225) | J Biomech Eng 101(1) | Lumbar stiffness |
| Lin, Ju, Huang 2005 ‡ | [Gender and age effects on elbow joint stiffness in healthy subjects](https://doi.org/10.1016/j.apmr.2003.12.027) | Arch Phys Med Rehabil 86(1) | Elbow stiffness |
| Formica et al. 2012 ‡ | [The passive stiffness of the wrist and forearm](https://doi.org/10.1152/jn.01014.2011) | J Neurophysiol 108(4) | Wrist stiffness |
| Kuo, Deshpande 2010 | [Contribution of passive properties of muscle-tendon units to the metacarpophalangeal joint torque of the index finger](https://doi.org/10.1109/biorob.2010.5626918) | IEEE BioRob | Passive torque at the base of the index finger |
| Silder et al. 2007 | [Identification of passive elastic joint moment–angle relationships in the lower extremity](https://doi.org/10.1016/j.jbiomech.2006.12.017) | J Biomech 40(12) | Passive torque of hip, knee and ankle, with two sign corrections |
| Leite et al. 2012 | [Relationship between joint passive stiffness and hip lateral rotator concentric torque](https://www.scielo.br/j/rbfis/a/sCSqRpNntJmyhdDTsbmk8GS/?lang=en) | Rev Bras Fisioter 16(5) | Hip rotation stiffness |

† Taken from a later work that quotes it; the original was not read. ‡ Taken from the abstract or a search excerpt; the full text was not read.

**Ideas behind the motion work.** The pose solver for people (`src/body/motion/`) works frame by frame. Solving whole movements at once and keeping balance, which these papers are about, are not implemented.

| Work | Title | Published in | Used for |
| --- | --- | --- | --- |
| Witkin, Kass 1988 | [Spacetime constraints](https://doi.org/10.1145/378456.378507) | Computer Graphics 22(4) | Motion as constraints plus least effort |
| Mordatch, Todorov, Popović 2012 | [Discovery of complex behaviors through contact-invariant optimization](https://doi.org/10.1145/2185520.2185539) | ACM Trans. Graphics 31(4) | Multi-contact motion without motion data |
| Yin, Loken, van de Panne 2007 | [SIMBICON: Simple Biped Locomotion Control](https://doi.org/10.1145/1276377.1276509) | ACM Trans. Graphics 26(3) | Balance by simple rules |
