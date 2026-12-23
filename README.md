# Tessera

English | [中文](README.zh-CN.md)

Tessera is middleware for generating and simulating worlds: one world engine together with a set of branch engines, each usable on its own. Games can load it as runtime middleware, and editors and toolchains can load it as development middleware. Developers and agents call it through the same JSON interface. Results can be used directly, or exported for a target editor as files, a directory or a zip.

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
| `flora` | Vegetation: 27 species in six archetypes (broadleaf, conifer, palm, shrub, herb, succulent), grown from branch skeletons with ages, seasons and detail levels; layered woodland by climate; scattered by style mix, density, clustering, and slope, altitude and shoreline rules; avenues, thinning, replacing, clearing. `look` changes how any species looks; plants sway with the wind speed | `libtessera_flora` |
| `settlement` | Roads and buildings: `develop` grows a farmstead, village, town or city from the population density and climate at the planet location (graded road network, the land between the roads cut into plots that all front a road, front doors facing the road with a path to it, levelled road beds and foundations). Facades place windows by floor and keep doors and windows apart; single buildings, added roads, castles | `libtessera_settlement` |
| `fire` | Flames and smoke as a flow of hot gas: campfires, bonfires, burning houses, chimneys that smoke when homes cook or heat. The wind carries the smoke, land and roofs turn it aside | `libtessera_fire` |
| `navigation` | Walkable grid, A* path finding, reachability checks | `libtessera_navigation` |
| `flight` | Aircraft: take-off run, climb by spare thrust, banked turns, crabbing in wind, path following clear of terrain | `libtessera_flight` |
| `effects` | Light, fire and smoke to look at: bursts with flash, fireball, smoke and sparks; models that run along a given line with a jet and a trail | `libtessera_effects` |
| `fauna` | Animals: deer, sheep, foxes, flocks of birds, shoals of fish and sea fish. Placed by habitat; they roam in groups, graze, rest at night and flee from people. Sea fish swim in and out from the virtual sea and drift with the current. Looks come from the body archetypes (quadruped, winged, finned) and can be changed with `look`; motion clips follow speed | `libtessera_fauna` |
| `people` | Residents: they live in settlement buildings, sleep, go to work, gather at the village centre in the evening and go home, walking along A* paths. Each is a biped body (men, women, young and old, build, clothing); `looks` replaces the pool of looks, `wear` dresses a person in a cape, scarf, skirt or sash that moves with the body and the wind | `libtessera_people` |
| `physics` | Boxes, spheres, materials, collision, buoyancy, impulses, rays and sleeping | `libtessera_physics` |
| `render` | Shared renderer: draws the render packets of every engine into an image, with sun shadows and volumetric clouds that shade the ground; CPU software rasteriser or Metal GPU | `libtessera_render` |

`terrain`, `hydro`, `settlement`, `flora`, `weather`, `fauna` and `people` are the core engines of a world. Every world stands on a planet: `world` loads `planet` automatically. The planet only supplies parameters and boundaries and produces no mesh, so all computation stays inside the map. All engines share one game clock (host op `clock`). Host op `record` reads any record directly, for example `fauna.animals`, `people.agents` or `weather.state`.

Each engine has a core (the algorithms) and `present` (neutral render packets). Drawing is left to the `render` engine; a host can also skip it and take the render packets, glTF or OBJ into its own renderer. The design is described in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Building

Requires CMake 3.20+ and a C++20 compiler. On macOS the Metal GPU backend is enabled automatically. Optional Vulkan, WASM and a local Unity package are covered in the [integration notes](docs/EDITOR-BINDINGS.md). Directory exports accept `incremental:true` to skip files whose bytes are unchanged.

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

Constraint types are `fixed`, `point` (ball joint), `hinge` and `distance`. Pass `b` to connect another body; omit it or pass 0 to connect to the world. Anchors and axes are in world coordinates. A distance constraint takes the other end in `anchor_b`, which is required when connecting to the world. By default Jolt sweeps translation along a straight line, and subdivides the time step for rotating boxes by the speed of their corners, so long thin bodies spinning fast about a fixed axis do not miss contacts. Turn this off per body with `ccd:false`. The built-in backend has discrete collision only and no constraints.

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

C# (Unity and others): `bindings/csharp/Tessera.cs`. The full list of operations and parameters: `tessera describe`, or [docs/ENGINES.md](docs/ENGINES.md). Calling Tessera from an agent is covered in [docs/RECIPES.md](docs/RECIPES.md).

## Output

`export` supports `package` (lossless channels and records), `heightmap` (RAW16 and 16-bit PNG), `cover`, `water`, `glb`, `obj`, `instances` (JSON/CSV) and `preview`, converting axes and units by `profile`: `generic`, `unreal`, `unity`, `godot`, `cocos`, `gamemaker`, `blender`, `max`, `c4d`. Output can be written as a directory or a zip, or returned inline as Base64. Every export includes `manifest.json`, listing the files, the coordinate conventions and the import steps. How to bring the output into each editor is described in [docs/ADAPTERS.md](docs/ADAPTERS.md).

## Devices

CPU by default. Pass `device` when opening a host:

- `"gpu"`: the GPU is required. Opening detects the GPU and runs a self-test computation; if no GPU is found or the self-test fails, opening raises an error. A GPU failure while running also raises an error and never falls back to the CPU.
- `"auto"`: uses the GPU when available, otherwise the CPU, with a note in `notes`.
- `"cpu"`: CPU only.

The Metal backend currently covers water simulation, fire and rendering. `tessera devices` shows what was detected.

## Layout

```
include/tessera/   C ABI (tessera.h), kernel headers (kernel/, gathered in kernel.hpp), body module (body/), plant module (plant/)
src/kernel/        JSON, context, host, skinning, device layer; io/ holds the file formats
src/body/          Creature archetypes: standard skeletons, bodies and motion for bipeds, quadrupeds, winged and finned
src/plant/         Plant archetypes: standard growth for broadleaf, conifer, palm, shrub, herb and succulent
src/craft/         Craft archetypes: fighter, flying wing and missile, skinned over sections and trimmed where parts meet
engines/<id>/      One directory per engine; larger engines split into files by responsibility
tools/             Command line and documentation generator
bindings/          Python, C#, Godot, Unreal, Unity, WASM
examples/          Recipes, a three.js page and an example external engine
tests/             Test suite
docs/              Architecture, engine reference, adapters, recipes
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

**Ideas behind the planned motion engine.** Design only, not implemented yet; see [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

| Work | Title | Published in | Used for |
| --- | --- | --- | --- |
| Witkin, Kass 1988 | [Spacetime constraints](https://doi.org/10.1145/378456.378507) | Computer Graphics 22(4) | Motion as constraints plus least effort |
| Mordatch, Todorov, Popović 2012 | [Discovery of complex behaviors through contact-invariant optimization](https://doi.org/10.1145/2185520.2185539) | ACM Trans. Graphics 31(4) | Multi-contact motion without motion data |
| Yin, Loken, van de Panne 2007 | [SIMBICON: Simple Biped Locomotion Control](https://doi.org/10.1145/1276377.1276509) | ACM Trans. Graphics 26(3) | Balance by simple rules |
