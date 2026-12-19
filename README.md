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
| `weather` | Weather and clock: day and night, seasons, cloud, rain, wind, temperature, snow cover. Outputs lighting; rain feeds `hydro` | `libtessera_weather` |
| `hydro` | Shallow-water flow: pour, rain, sources, drains, emptying. Map edges can open onto a virtual sea, a virtual downstream or a virtual upstream. Outputs sea areas and a current field; rains with the weather, and the water surface ripples in the wind. Steps in real time or bakes to rest; Metal GPU | `libtessera_hydro` |
| `flora` | Vegetation: 27 species in six archetypes (broadleaf, conifer, palm, shrub, herb, succulent), grown from branch skeletons with ages, seasons and detail levels; layered woodland by climate; scattered by style mix, density, clustering, and slope, altitude and shoreline rules; avenues, thinning, replacing, clearing. `look` changes how any species looks; plants sway with the wind speed | `libtessera_flora` |
| `settlement` | Roads and buildings: `develop` grows a farmstead, village, town or city from the population density and climate at the planet location (graded road network, plots along the roads, front doors facing the road with a path to it, levelled road beds and foundations). Facades place windows by floor and keep doors and windows apart; single buildings, added roads, castles | `libtessera_settlement` |
| `navigation` | Walkable grid, A* path finding, reachability checks | `libtessera_navigation` |
| `fauna` | Animals: deer, sheep, foxes, flocks of birds, shoals of fish and sea fish. Placed by habitat; they roam in groups, graze, rest at night and flee from people. Sea fish swim in and out from the virtual sea and drift with the current. Looks come from the body archetypes (quadruped, winged, finned) and can be changed with `look`; motion clips follow speed | `libtessera_fauna` |
| `people` | Residents: they live in settlement buildings, sleep, go to work, gather at the village centre in the evening and go home, walking along A* paths. Each is a biped body (men, women, young and old, build, clothing); `looks` replaces the pool of looks | `libtessera_people` |
| `physics` | Boxes, spheres, materials, collision, buoyancy, impulses, rays and sleeping | `libtessera_physics` |
| `render` | Shared renderer: draws the render packets of every engine into an image; CPU software rasteriser or Metal GPU | `libtessera_render` |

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

With both Jolt and Manifold enabled, `engine.branches.physics.building_collision` in `describe` reads `mesh`. Bodies of a suitable size can pass through door and window openings and collide with walls and floors indoors. Doors and glass are for display only, and no building export is needed first. Other configurations read `box`, and buildings remain solid collision boxes.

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

The Metal backend currently covers water simulation and rendering. `tessera devices` shows what was detected.

## Layout

```
include/tessera/   C ABI (tessera.h), kernel headers (kernel/, gathered in kernel.hpp), body module (body/), plant module (plant/)
src/kernel/        JSON, context, host, skinning, device layer; io/ holds the file formats
src/body/          Creature archetypes: standard skeletons, bodies and motion for bipeds, quadrupeds, winged and finned
src/plant/         Plant archetypes: standard growth for broadleaf, conifer, palm, shrub, herb and succulent
engines/<id>/      One directory per engine; larger engines split into files by responsibility
tools/             Command line and documentation generator
bindings/          Python, C#, Godot, Unreal, Unity, WASM
examples/          Recipes and an example external engine
tests/             Test suite
docs/              Architecture, engine reference, adapters, recipes
```
