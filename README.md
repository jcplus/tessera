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
| `planet` | The planet under the map: latitude, longitude and heading, sun and moon directions, day length, tides and sea level, gravity, climate band, curvature of the ground. Defaults to a 1:1 Earth; radius, gravity, day length, year length and axial tilt can be changed. The default, virtual mode only supplies numbers; `planet.configure mode:"real"` gives the whole globe land and sea (`relief`, `sea`, `gullies`, `seed`), drawn around the map and seen from the ground up to space, and `terrain.generate preset:"planet"` takes the piece under the map | Loaded with `world` |
| `terrain` | Height field and ground cover: brushes, area shaping, routes (ridges, canyons, river channels, ramps, dirt tracks), procedural generation, import. Snow bears a body only once it is packed: people and animals leave footprints, `press` adds one for feet the host moves, bodies plough furrows with banks, and wind blows loose snow into hollows and drifts; new snow fills all of it, thaw removes it. `ribs` of `generate` cuts steep faces into ribs and gullies; `gully` cuts branching gullies into any land; `river` lays a river that wanders: bends grow and travel downstream on level ground, outer banks are cut deep, loops cut off stay as oxbow lakes, and the water never rises downstream | `libtessera_terrain` |
| `weather` | Weather that follows the climate of the place: monthly means for ten climates, wet and dry spells, drizzle, steady rain, showers, snow, fog, gales. The land shapes wind, rain and snow cover. `forecast` shows what will happen. Sunlight scattered in the air gives the colours of day, dusk and night; thunderstorms bring lightning, with the time its thunder arrives. Showers move with their clouds and hang below them as curtains that lightning lights up, roofs keep the rain off, and the ground gets wet and dries. Outputs lighting, clouds for `render`, and rain and meltwater for `hydro` | `libtessera_weather` |
| `hydro` | Shallow-water flow: pour, rain, sources, drains, emptying. Water with momentum and bed friction. Map edges are open: water runs on beyond them, rivers come in from outside, and the sea and lakes go on outside; `hydro.rivers` waters every valley of a landscape. Outputs sea areas and a current field; rains with the weather, and the wind raises a sea that is, at every place, as high as the open water upwind of it allows. `hydro.swell` sends in swell that breaks with foam and runs up the beach. Steps in real time or bakes to rest; Metal GPU | `libtessera_hydro` |
| `sand` | Loose sand on the ground: dry sand runs down to its slope of rest, damp sand stands. Currents and surf carry it, water soaks in and wells out, and digging and pouring move real volumes. No sand is made or lost. `dunes` heaps it across the wind, gentle to windward and at the slope of rest to leeward | `libtessera_sand` |
| `stone` | Loose stones cut along joints and bedding: boulders, blocks, slabs, shards and pebbles in granite, sandstone or limestone. Scree rolls down steep faces and gathers at the foot, streams sort and round what they move, and every stone rests on the ground or on others. Cliffs, outcrops and steep slopes are bare rock with beds, cracks and overhangs, joined to the ground without a seam | `libtessera_stone` |
| `flora` | Vegetation: 27 species in six archetypes (broadleaf, conifer, palm, shrub, herb, succulent), grown from branch skeletons with ages, seasons and detail levels; layered woodland by climate, in which two maps of one real planet grow the same tree in the same place; far plants are sheets that show what is seen from that side (`far` of `detail`); scattering by style, density and site rules; avenues, thinning, replacing, clearing. `turf` lays grass to a cover you ask for and reports what it reached; it is trodden down and rises again. `moss` settles on stones, rock and walls; `climb` sends ivy and creepers up them, clear of windows. Plants bend with the gusts | `libtessera_flora` |
| `settlement` | Roads and buildings: `develop` grows a farmstead, village, town or city from the population density and climate at the planet location (graded road network with bridges, the land between the roads cut into plots that all front a road, front doors facing the road, levelled road beds and foundations, mills, docks and fields). Buildings are rectangles, L, T, U or courtyards with windows by floor; walls and sills hold back water; windows and street lamps are lit at night. Single buildings, added roads, castles, flags. `settlement.furnish`, or `rooms` in `develop` and `place`, fits buildings out inside: rooms by what the building is for, furniture and a stair, and what stands behind a window is the room one walks into; residents sleep, sit and work there, bodies pass through the doorway, and each room has a lamp whose light stays between its walls. The record `settlement.rooms` lists rooms, openings, furniture, places to be and boxes to collide with. In `render.image` windows from 60 m out to 200 m still show the room behind them. | `libtessera_settlement` |
| `fire` | Flames and smoke as a flow of hot gas: campfires, bonfires, burning houses, chimneys that smoke when homes cook or heat. The wind carries the smoke, land and roofs turn it aside. Hosts that draw smoke themselves can read it | `libtessera_fire` |
| `navigation` | What it costs to walk where, for feet, hooves, paws and waders: slopes, water, roads, bridges, resting bodies, drops. A* paths, shared flow fields, reachability; people and animals keep out of each other’s way | `libtessera_navigation` |
| `flight` | Aircraft: take-off run, climb by spare thrust, banked turns, crabbing in wind, path following clear of terrain | `libtessera_flight` |
| `effects` | Light, fire and smoke to look at: bursts with flash, fireball, smoke and sparks; models that run along a given line with a jet and a trail | `libtessera_effects` |
| `sound` | Sound without recordings, worked out as it is needed: footsteps by ground, blows by material, weight and speed, splashes, thunder that arrives when the weather says, wind, rain, running water and fires. `listen` puts the ears somewhere and switches it on; each tick then leaves its stereo samples in `sound.block`. `play` adds one, such as a door; `sample` and `take` write WAV | `libtessera_sound` |
| `grime` | What gathers on things left alone: cobwebs in corners, and fans of thread that moor a creature to its surroundings and part when they are drawn out fast; a breath of wind or whoever passes stirs them, a strong gust tears them. `dense` lays finer threads between the main ones; whoever walks through tears them and carries them off. Slime is a thick fluid: it creeps down the skin, gathers below, goes into strings that thin, part and drip, spreads on the ground and dries, and none of it is lost; whoever treads or crawls through it smears it about, is held by the feet, slow and unable to run, and draws it up in strings where `feet` tells of the soles. `acid` spreads where it falls and eats pits, with bubbles and fumes, until it is used up, and none of it is lost. `wear` lets a wall, a floor or a table top grow old step by step, each step from what the last one left. Dust is swept aside by feet and by what is dragged. `web`, `slime`, `age` (dust and cobwebs of some years), `wear`, `spill`, `acid`, `feet`, `window` | `libtessera_grime` |
| `fauna` | Animals: deer, sheep, foxes, horses, flocks of birds, shoals of fish and sea fish; further species are data, with a body of any archetype, such as the six-legged `ant`, `giant_ant`, `beetle`, `giant_beetle` and `cricket`. They are placed by habitat, roam in groups, drink, graze, rest and flee; sea fish drift with the current. Gaits follow the speed. Six horse breeds can be ridden along a route, on hooves that stay where they are set down. `look` changes how a species looks. `embody` gives a grub that writhes in its cocoon or a jellyfish that strokes its bell, at any size, a body of its own, put in place or carried by a body of `physics`; `pace` sets how fast it stirs, `slime` coats a grub, and `firm` says how soft it is, so that its own weight flattens it where it lies and lets it sag where it hangs; with `roam` the body that carries a grub now and then crawls a little way or rolls over, within `range`; `provoke` lets grubs that somebody comes near to draw themselves together a few times and spit acid at them, the great ones downward, and more the greater they are | `libtessera_fauna` |
| `people` | Residents in households, with work, daily hours and shelter from rain. Bodies are fitted to sex, age, height, weight and other measures, with faces that move and blink. They walk in four gaits and run in three without sliding feet, and sink into snow; `people.steps` tells where each foot comes down, how fast and on what ground; `pose` puts a person into a pose from plain numbers, with hands that grip; `hold` can play a clip once, among them rolls to either side and ahead and a step back. `wear` dresses them in capes, scarves, skirts or sashes in nine fabrics; the body itself can have a knitted cap with hanging ears, a rucksack, wide striped sleeves, boots or laced shoes, a dress in one piece, patches and dirt, and `drawn` takes the face from a measured one to one as it is drawn | `libtessera_people` |
| `physics` | Boxes, spheres, capsules and convex shapes; collision, buoyancy, wind drag, sails, rudders, lasting forces, lamps on bodies, blasts that cover weakens, upright bodies that walk, bodies pinned in place, joints, and ropes that hang, trail in the wind and in the wake of what goes by, and hold what is tied to them; `gale` is the wind that parts a frail one, `firm` makes a body look as soft as it is. Contacts, splashes and hits are told as events. Built-in solver, or Jolt | `libtessera_physics` |
| `render` | Shared renderer: draws the render packets of every engine into an image, with cascaded sun shadows, volumetric clouds (a small network estimates the light scattered many times inside), stars, lamps, wet ground, valley mist with a rolling top, ripples on dry sand, glitter on snow, smoke and fire, and the view under water; CPU software rasteriser, Metal or Vulkan. `render.capture` photographs a room 25 times through its window, depth included, and `render.windows` sets up windows that show it as the eye sees it. `render.texture` makes nine seamless materials: concrete, the stones under its skin, floor, steel, rust, silk, knit, varnished and bare boards, and lays on them what `grime.wear` has worked out; web pages also have a [live renderer](#live-renderer) | `libtessera_render` |

`terrain`, `hydro`, `settlement`, `flora`, `weather`, `fauna` and `people` are the core engines of a world. Every world stands on a planet: `world` loads `planet` automatically. In virtual mode the planet only supplies parameters and boundaries and produces no mesh; in real mode it also draws the land and sea beyond the map. Simulation always stays inside the map. All engines share one game clock (host op `clock`). Host op `record` reads any record directly, for example `fauna.animals`, `people.agents` or `weather.state`.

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

The points of all ropes are in the table `physics.strands` (id, x, y, z, radius), renewed every step; `present` gives them a skin in the mesh `physics.ropes`, fine near by and coarse far off.

A rope can have a look and a nature: `laid=3` shows three strands wound about each other; `taper` thins it towards its end, `frill` gives it a ruffled edge, `curl` is the bow it grew with, `stiff` how hard it keeps it, `lift` how much of its weight is borne, `swirl` the strength of slow eddies about it. Ropes that float or have a frill come in the mesh `physics.feelers`:

```python
w.call("physics.rope", anchor=[12, 20, 12], length=8, segments=48, radius=.02, taper=.8, lift=.97, stiff=.4, curl=.2, swirl=.35)
```

#### Steps in water, and hair

`hydro.ripples` works out fine waves in a window that follows a body: feet and bodies that enter shallow water raise ripples and throw drops, and the waves turn back from the shore and die down. The amount of water stays as it was. What falls in raises a crown: its sheet `hydro.film` spreads, thins and tears into drops, and leaves foam. `hydro.gleam` tells how much sunlight the waves gather on each spot of the bed, and the foam on it.
For shoreline breaking spray, set `shore_spray=true` on the ripples window. Tessera converts rising water at wet/dry edges into foam and returns the ballistic particles from `hydro.drops`.
On steep coasts, a thin film on a high rock no longer pulls neighbouring sea triangles up the face; the shared water surface continues under the dry rock.
The optional ripples `shore_foam_gain` (0–4) adjusts foam and aeration at shore impacts independently of wave height and spray.

```python
w.call("hydro.ripples", follow=girl["id"], size=16, cell=.0625)
```

#### Snow in the air and on trees

`effects` starts with its first call. From then on bodies, feet and boughs throw up snow by themselves: tongues, clods that lie where they fall, and dust that sinks and rolls. Without a call to `effects` nothing flies. Falling flakes fill the air about the eye, and `weather.state` tells `ice`, crystals in cold clear air that draw a halo and sun dogs.

```python
w.call("effects.reset")
w.call("effects.snow", x=32, z=32, size=.3, power=1)
w.call("flora.shake", x=20, z=24)
```

`flora.shake` knocks the snow off conifers, the top first; a body that runs into the stem does the same, and new snow loads the boughs again.

`people.groom` dresses a person's hair: `style` is `strands` (hair by hair), `cards` or `tufts` (locks), and `tie` binds it up. `look` is `natural` or `drawn`; tufts are drawn unless told otherwise. Roots are spread over the scalp; the hair swings with its guides, hangs still when nothing moves it and keeps out of the head and shoulders:

```python
w.call("people.groom", person=0, style="strands", length=.42, density=.9, wave=.3, fringe=.75, part=.25)
```

Natural hair comes as the mesh `people.hair`, drawn hair as `people.hair_drawn`. The live renderer shades the first by how fibres mirror and pass light, and thins strands finer than a pixel by coverage; the second gets two tones, a ring of light round the head, a rim, ink lines and the shadow of the fringe on the face. Try seven cuts, wind and sudden turns on the [hair stand](demo/hair-1.html).

Drawn locks come from `tessera/body/locks.hpp`. Each is closed and thin as a lens, and painted along its strands: root to tip, fine strands, the shadow of the next lock, the edge. A wider layer beneath fills the gaps, the outer one gives the outline, and finer and loose locks go over it. For a head whose hair need not swing, `lay_locks` lays all of it: fringe, temples, top, back and nape, with roots spread over the scalp. `cut_lock` shortens a lock along its length and leaves its way as it was, and the toothed ring of light is painted on too. The explorer of Mistborne Depths wears hair made this way.

With both Jolt and Manifold enabled, `engine.branches.physics.building_collision` in `describe` reads `mesh`. Bodies of a suitable size can pass through door and window openings and collide with walls and floors indoors. Doors and glass are for display only, and no building export is needed first. Other configurations read `box`, and buildings are solid bodies, one for each wing and one for its pitched roof; those with rooms are boxes for walls, floors, stairs and furniture instead, so bodies can come in by the front door.

#### Years, weight and air

`grime.wear` does not paint a picture of age. It starts from a new surface and works it out step by step: damp gets in, water runs down and carries dirt, rust and lime along, cracks go on, skin comes off, what is bare is eaten. An hour goes by in minutes, a hundred years in years, a thousand in steps of ten, or in as many `steps` as you ask for. With its `id` a surface goes on from where it was, in another room if need be:

```python
table = w.call("grime.wear", material="wood", face="floor", size=1.5, years=60, damp=.7, open=.1)
w.call("grime.wear", id=table["id"], years=40, damp=.2)      # forty dry years after sixty damp ones
w.call("render.texture", kind="wood", worn=True, size=1024)  # the surface as it is now
```

What is soft gives under its own weight, by its density, its thickness and `firm`, the stress in Pa at which it gives: it lies flat below and bulges at its foot, sags between two ends, or fills out below when it hangs. This is how it looks; what it collides with keeps its shape:

```python
w.call("physics.add", shape="sphere", size=1, position=[8, .5, 8], density=1000, firm=4000)
w.call("fauna.embody", position=[8, 1, 8], body={"preset": "giant_grub", "params": {"length": 6}}, firm=12000, rest="floor", floor=1)
```

Whoever passes leaves air moving behind them, which stirs webs, ropes, hair and loose clothes near by. What is frail has a `gale`, the wind in m/s at which it parts.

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

A room of one's own can stand behind a window too (the opening is the whole front wall of the room's box):

```python
w.call("render.submit", meshes=room)          # the room's meshes
w.call("render.capture", name="study", at=[0, 1.5, 0], width=4, height=3, depth=4)
w.call("render.submit", clear=True)
w.call("render.windows", windows=[{"room": "study", "at": [0, 1.5, 0], "width": 4, "height": 3}])
```

Measured (CPU and Metal):

- A `render.windows` window differs from the real room by 1.1–1.5/255 per pixel; a flat photograph by 19–30. CPU and Metal differ by 0.2–0.5/255.
- Far windows of `settlement`: on the front of a house and of a shop, window pixels just beyond the 60 m line are compared with the real rooms just inside it. The mean difference is 6.5–8.9/255; the shut shell gives 28–101.
- In a town of some 40 buildings the first picture photographs about 20 rooms and takes about 0.6–0.9 s longer. Later pictures take 2–5% longer, on CPU and Metal.

Limits:

- The rooms stand still. They are seen from outside only; one cannot walk into a window.
- Each set of photos takes a whole wall. Thin lines and gaps that no photo saw come out rough.
- A picture shows at most 24 different far rooms; other windows are drawn as before. `far_rooms=False` in `render.image` turns far windows off.
- Shut doors stay opaque.
- The live renderer does not have it. The Vulkan code has not been compiled or run.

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
| `terrain` | On 257 m maps of mountains, valleys are less concave than real ones. `terrain.region` informs hosts only. Footprints and furrows form only in snow on open ground, none in mud, sand or on roads; 12000 prints at most, drawn within 50 m of the eye. An animal leaves the same round print whatever its hoof or paw. Hosts that draw the ground themselves must present `terrain` again to see new ones |
| `planet` | In real mode the land beyond the map is only to look at: no plants, buildings or weather of its own, and nobody walks there; a strip along the border of the map blends the two |
| `hydro` | One sample a metre: hulls narrower than about 2.5 m hardly part the water. Rivers that only graze the border are left out. Spray is told as events, not drawn |
| `sand` | One sample a metre, ripples are drawn only, no footprints; dunes do not travel once heaped; no suspended sand; rivers bring none in from outside |
| `stone` | Contacts between stones are a few centimetres off; talus only shows where stones come to rest |
| `weather` | Steady rain and snow fall alike over the whole map; lightning does no damage |
| `settlement` | On slopes many lots stay empty: about a third to two fifths in hills, seven tenths in mountains. Water does not push walls over. No tunnels. Interiors are made on request, for at most 300 buildings; castles, docks and wings narrower than 3 m have none; near windows have no glass (the renderer has no transparency), yet bodies do not pass through them; front doors always stand open; people indoors do not make way for each other or for loose bodies; for a city of 40 buildings `settlement.rooms` takes about 13 MB and the first picture takes about three times as long; collision indoors together with Manifold or Jolt is untested |
| `flora` | Only conifers carry snow of their own on their boughs, full-grown pines do not. Moss and climbers do not grow on trees or bridges; climbers and moss do not sway; blades of grass are drawn to about 40 m and are not exported. Neighbouring maps agree on their plants only within one climate band and away from a strip along the border. Far sheets replace whole plants at one distance without a blend, and never plants that carry snow |
| `fire` | Does not spread, does not burn bodies, and rain does not put it out |
| `navigation` | Dense crowds queue in narrow places |
| `flight` | No sideslip, spin or landing, and aircraft do not avoid each other |
| `effects` | For the eye only: no thrust, damage or guidance. Smoke does not drift with the wind. The dust of snow lives in one box about 2.4 m high that follows the strongest blow; the live renderer does not draw it, nor any other volume |
| `sound` | Walls do not muffle and rooms do not echo; one listener; nothing shifts in pitch as it passes. Animals, voices, explosions, aircraft, rolling and sliding are silent. Levels are set by judgement, not measured. Sounds under way are not saved. No binding plays `sound.block` yet: the host hands it to its audio device |
| `grime` | Threads neither pull bodies nor bar the way. Slime does not make anyone slip, and lies on the terrain only, not on floors and steps of buildings. Acid eats terrain only, and its pits are for drawing: the ground one walks on keeps its height. It hurts nobody; `grime.burns` tells whom it hit. Dust has one thickness for the whole map; how it looks is up to the live renderer, `render.image` shows webs and slime only. `wear` works out one square that repeats, not each wall by itself; its rates are chosen to look right, not measured |
| `people` hair | Hair does not meet loose clothes, and hairs do not push each other apart. Thin strands can cross the face when the head turns fast. A long drawn cut falls mostly to the front of the shoulders. Fibre and drawn shading exist in the live renderer only; `render.image` draws hair as plain surfaces. |
| `people`, `fauna` | Poses are not checked for balance; feet do not tilt with a slope; the ball of the foot sinks up to 2.5 cm in a run. Folds of cloth can pass through each other, most in seated skirts. Loose clothes do not meet a cap or a rucksack, so a scarf or cape goes through them. Of the bodies made by `embody`, a jellyfish is not driven by its strokes; a grub crawls and rolls on level ground and does not go round obstacles; neither changes the shape of the body that carries it. A soft one flattens on level ground only. A dress has its seam at the waist, where its skirt is held; patches do not wrinkle by themselves. Bodies that hit people are stopped as by a wall; there is no injury |
| `physics` | Nothing breaks. The built-in solver has discrete collision. A rope holds two ends by the straight line between them, also where it runs over an edge; bodies do not feel its weight, and ropes do not meet each other. `firm` changes how a body looks, not how it collides |
| `render` | In `render.image` water does not refract, hills and houses are a single dark tone in reflections, mist ends at the map border, and `render.texture` is not used. Ripples on sand, glitter on snow, rain curtains and the light the network estimates in clouds exist in `render.image` only, not in the live renderer. Mist does not burn off in the sun. The live renderer has one path, WebGL 2, and no CPU path to match; its reflections come from the screen and one cube of the surroundings, so near things out of view are missing from them; its surrounding light is taken from the scene itself and HDRI files cannot be loaded |

The Caligo offline motion study opts into indexed panels and swept vertex–face and edge–edge contacts in the body cloth solver. The body drives the cloth, not vice versa. Iterative contact response cannot guarantee separation; ordinary grid sheets keep their previous defaults.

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

Keep `host.mjs`, `three.mjs`, `live/`, `tessera.mjs` and `tessera.wasm` in one directory. `three.mjs` turns meshes and instances into three.js geometry, updates only what changed and blends between steps; see `examples/three/main.mjs`.

```js
import { createTessera } from "./host.mjs";
const world = (await createTessera()).open("world", { size: 65 });
world.call("physics.add", { position: [16, 4, 16] });
world.tick(0.05);
```

#### Offline character editor

Run `node tools/humanoit/offline.mjs` to use the locally installed character editor and its opt-in MCP channel. The session uses temporary loopback HTTP and a dedicated browser profile; it does not download character data. See the [local editor workflow](tools/humanoit/README.md).

#### Colossus

Open [Mistborne Depths](demo/mistborne-depths.html), a standalone offline demo. Recover three echoes and light the beacon on the original Mistborne walkway. Once the lower access opens, press G to descend, then cross the Colossus floor to the observation relay and press E to send the signal back. The lower floor opens in manual mode; Esc restores the guided tour. A direction key with space rolls to a side or ahead, or steps back, out of the way of the acid that the cocoons spit. The flat clip-on shoulder torch uses a 4.5 m cone and intermittent contact. Both floors share the female base and separate jacket, trousers, gloves and boots. The cloth solver relaxes the panels offline. Press Q to draw or return the weapon to the right thigh holster on either floor. Firing is not implemented. Other gear stays hidden; the torch beam remains active.

Tufted bangs on the portrait rig follow the forehead in head space. The nearest visible hair mesh casts a local shadow along the key light, softening with separation. This extra sky occlusion fades from 8 to 12 m.

The portrait rig lowers the head pivot and widens the neck towards the shoulders; the standing mesh may be shorter than the nominal collider. Painted faces use soft environmental fill that fades towards the collar.

The loading screen shows weighted stage progress, item counts, elapsed time and worker status. Ambient occlusion advances after the GPU confirms each batch of three directions. The cover fades after the first frame.

The live demo adds view-dependent portrait paint, lip clipping and outlines. This is a display correction, not a change to the neutral face. Depth and colour passes use the same outline and lip clipping. The head and torso share a neck profile and joint weights.

Female bipeds (sex=1, including woman and old_woman) start from the new neutral head, body and hands. Existing hair, garments and collision proxies stay separate. Only eyelid closure is mapped; use female_base=0 for the legacy face sliders and speech shapes. Beyond 4 m it is drawn with about a quarter of the triangles, beyond 13 m with a thirtieth. Pleated skirts (pleated=true) share motion between folds and limit stretch; plain skirts keep the previous solver path.

Wool remembers deep folds temporarily; other fabrics retain their original bending response. Opposite corners resist compression without adding tension to the weave. This does not prevent all self-intersections. See the [measurement notes](demo/colossus.md).

#### Live renderer

`piecesOf()` in `live/sheets.mjs` cuts a great still mesh into pieces by where they lie and adds coarser sets of indices; `coarserOf()` does the latter for skins that bend. Given to `live.mesh()` with their `pieces`, only what is in sight is drawn, and what is left out is smaller than half a pixel. Vertices stay as they are; at hard edges a gap of less than half a pixel can open.

Give `present` an `eye` and `pixel`, the radians a pixel spans (`2 * tan(fov / 2) / height of the picture`), and ropes that have moved by less than half a pixel keep the mesh they had. Without `pixel` only ropes that lie still keep theirs.

`live/live.mjs` draws the meshes, lamps, water and materials of the engines with WebGL 2 and no other library. Everything in a scene goes through the same steps: physically based materials with normal and roughness maps, high-range light from the scene's own surroundings, cascaded soft shadows and contact shadows, ambient occlusion, screen-space reflections, light in the air, water that refracts and absorbs, temporal antialiasing, motion blur by velocity, depth of field, bloom, automatic exposure and film tone mapping. Hair, soft bodies that let light through, silk and slime have laws of their own; dust lies on what is marked `dusty`, save where it is wet or swept. See `demo/colossus/main.mjs`.

**Shadows of lamps.** Each lamp that stays where it is has a table, 1024 directions by 128 distances, of how high its light must pass to clear what stands nearer. `render.image` makes them by itself for the 32 lamps nearest to the eye and the target, and keeps them until something near a lamp changes; 24 lamps take about 0.14 s on an M2 Pro. The edges of the shadows lie within 10 cm of traced rays, and CPU and GPU share the same laws. A host that draws for itself asks `render.lampshades` and reads the table `render.lampshade`; after `live.shades(result, table)`, a lamp given to `frame()` with `shade`, its place in the list, throws shadows, up to 24 at once. When a door or anything else has moved, ask again and give the answer in the same way: only the lamps near it are worked out anew, `changed` in the answer tells which tables are others than the last time, and only those are sent to the graphics card. The glow of a lamp in the air is looked up in the same table, so that it no longer goes through walls and cars; of lamps without a table the nearest four use their own shadow maps, and the rest glow through as before.

Limits: what hangs more than 0.5 m above the ground and is not joined to something below it, such as an awning, a bridge deck or the underside of a crown, throws no shadow from lamps; people, animals, aircraft and effects are left out of the tables; a thing less than 2.5 m wide right at a lamp counts as its mount and does not stand in its light. Lamps that move are treated as before: `render.image` takes a coarse look at the map from above, and the live renderer gives shadows to the nearest four of them.

**Snow.** A thing added with `snow: 0..1` is snow where its colour is white, as the ground of `terrain` is where snow lies. Shadows, light that soaks through the rim of a print, and the blue at the bottom of a hollow are worked out on maps of heights, 6 m across at 8 mm and 96 m at 12.5 cm; beyond that snow is lit plainly. Up close it is a heap of crystals, and glints flash as the eye moves. `live.style = { grain, sparkle, soak }` tells how much of each. After changing such a thing in place, call `live.next`, `live.stand` or add it anew, so that the maps follow.

**Water.** `live.waves(window, ripples, gleam)` with `hydro.gleam` puts the light the waves gather on the bed and foam on the water; `live.sheetsInAir(film)` draws `hydro.film`.


**Browser coastal water.** The WebGL 2 coastal context provides `gpu.createWater(weights, foam, scene, view)`. It runs independent transport, shoaling, froth, reflection, refraction and ray-bundle caustics. It needs numeric model weights and a foam texture, not the reference shaders. Physical wind-wave bands (about 1–12 m and 4–42 cm) use scene.weather wind_speed (m/s) and wind_dir (radians). They displace the visible surface and drive normals, roughness and foam, not bulk water depth or buoyancy. Its state is separate from the C++ world.

**Water solvers.** The default solver follows the shallow-water laws with dispersion for short waves and needs no weights. Steep waves over deep water keep their own speed: steep rings over 12, 28 and 80 m stay within about 10–25 % of linear theory, never gain energy, and run alike along the grid and across it. Dispersion is worked out for depths up to 240 m; deeper water counts as 240 m. Water that drops over a step or down a chute turns white by the power it brings, and crests too steep for deep water spill down their front. Limits: the breaking rule is unchanged in water up to 8 m and fades out between 8 and 11 m, so short steep waves near the shore still run too fast.

`hydro.solver kind="coastal"` selects the learned flux: with `layers` a model of your own, without them the weights a local build has packaged (`build/water-model.json`); without either it is refused. It knows neither bed roughness nor deep-water dispersion and is clearly less accurate for dam breaks, channels and deep waves, so it serves for comparison and is not the default. WebAssembly builds never package the weights. Rendering, rays and buoyancy always share the kernel water surface.

**Hydro water in the browser.** `createHydroWater` in `engines/render/live/hydro-water.mjs` reads only the channels of hydro, without weights or outside pictures. The fine bed cuts the shoreline between the cells; refraction, caustics, reflection, wet sand, drifting foam and whitecaps in a gale are worked out in the shader.

**Hydro in many hands.** Open `demo/hydro-styles.html` directly; it needs no server. Seven waters and eighteen styles (realistic, film, watercolour, oil, ink, anime, cartoon, comic, American retro poster, ukiyo-e and others) share one live solver. `sheet` and `lay` of the water split the view into layers for depth, foam, nearness of the shore, current, crests and glints; a style reads these data instead of filtering a finished picture. The sources are in `demo/hydro-styles/`; run `node demo/hydro-styles/pack.mjs` after a change. It needs WebGL 2, float render targets and `DecompressionStream`.

In builds with local weights, native `render.image` uses learned underwater light transfer, terrain/reef and sky reflection, refracted bottom sampling and the two-pass caustic model above the surface. CPU, Metal and Vulkan use the same optical laws; the Vulkan path has been exercised via MoltenVK on Apple M2 Pro. The native renderer takes its reflected/refracted geometry from a heightfield, not a general scene ray tracer; this does not reproduce overhangs, off-map objects or the finest ripples and foam texture of the WebGL material. Underwater views retain the existing Tessera dive path. Model data and native binaries that embed it remain local.

**Styles.** `live.style = LOOKS.cel` from `live/styles.mjs` turns water, sky, ground, spray and finish into another picture: `plain`, `clear`, `cel`, `woodblock`, `pixel`, `seaglow`, `synthwave`, `lava`, `ice`, `swamp`. Every number of `PLAIN` can be set by itself, such as `{ ...LOOKS.lava, net: 1 }`; unknown names and broken values are refused. Styles change the picture only; people and buildings keep their materials unless `flatLight` is set. Check snow, water and styles with `node tests/looks.mjs`.

Limits: the maps of snow see one height for each spot, so snow under a roof counts as the roof if both are marked `snow`; snow throws no light onto other things. Painted water covers all pools alike.

**Figures made of points.** `live.cast({ pixels, relief, w, h, cell, dot, foot, deep })` loads a sheet of figures; `reliefOf()` in `live/sheets.mjs` works `relief` out from outlines and drawn lines, or give normals of your own with the height in alpha. `live.figures` lists who is there: `{ cast, cell, at, flip, color, glow, casts, hidden, girth, owner }`. Figures stand upright and face the eye, are drawn taller when seen from above so that they keep the shape of their picture, stay square and sharp, and go through the same light, occlusion and air as the scene. The 32 nearest to what is looked at throw the outline of the pose they are in, from the great light and from every lamp, on the ground, on walls and on each other, starting at the feet that are seen; none shades itself. A lamp whose `id` is a figure's `owner` is not blocked by who carries it.

**A tilted lens in layers.** `live.look.lens = [0, strength, most pixels]` blurs by distance; `live.look.tilt = [middle, half that is sharp, half where it is full, how full]` adds blur above and below a band, as shares of the picture's height from its lower edge. What is before and what is behind are blurred apart: the near spreads over what is sharp, the far does not run into its edges. `focus` of `frame()` is a distance or a place, to which it moves smoothly.

Limits: the shadow of a figure is one outline turned to the light, without real thickness; with light from the side it is still the outline of the front. Figures throw no shadows in the picture of the surroundings or in beams of light; water, slime and other clear things take their shadows from lamps but not from the great light, and silk and fine threads take neither. Seen from more than about 51° above they are stretched no further and look shorter. Check with `node tests/figures.mjs`, which needs Playwright and Chrome.

**Keeping pace.** Call `live.keepUp(ms)` before each picture with the milliseconds since the last one, and the renderer goes down and up seven steps to hold 60 pictures a second:

| Step | Resolution | Lamps | Places looked up for the lens |
| --- | --- | --- | --- |
| 0 | 100% | 24 | 48 |
| 1 | 100% | 20 | 32 |
| 2 | 90% | 20 | 32 |
| 3 | 80% | 16 | 24 |
| 4 | 70% | 12 | 20 |
| 5 | 60% | 10 | 16 |
| 6 | 50% | 8 | 12 |

Lamps go dim one after the other, the farthest first. A stumble now and then changes nothing; a step up that proves too much is taken back and tried again only after a longer wait. If even the lowest step is no quicker, it is not the drawing that is slow, or the screen shows only 30 pictures a second: the picture goes back to what it was and stays so for a minute. For another aim, other steps or a finest step, put a `new Pace({ want, stair, at, top })` of `live/pace.mjs` into `live.pace`; without `keepUp` the finest step stays. The time between pictures does not tell a slow graphics card from a slow processor: with the latter, quality drops for some seconds before it comes back. Check with `node tests/pace.mjs`.

**Vulkan.** Off by default. Needs Vulkan headers, a loader, glslc and Python 3. Tested on one device only, an Apple M2 Pro through MoltenVK.

```sh
cmake -S . -B build/vulkan -DTESSERA_VULKAN=ON
cmake --build build/vulkan -j
python3 tests/run.py --bin build/vulkan --gpu-check vulkan
```

[A1 village integration exam](demo/village.md): the native measurements, offline WebAssembly preview build, and rain-night and bridge-gauge verification. The [A2 swarm retest](demo/swarm-a2-retest.md) retains the previous 300/300 arrival result. Route reopening, the covered impulse ratio, and foreground frame rate on the test machine passed; the web engine tick at 300+ live bugs still exceeds its budget.

[A3 naval retest](demo/sea-battle.md#a3-剩余指标复测): the retained fixtures passed the turning, pitch, deck wash, seven-ship browser tick, and wave-front thresholds. The original 72-second interactive scenario was not available for an end-to-end rerun.

## Layout

```
include/tessera/   C ABI (tessera.h), kernel headers (kernel/, gathered in kernel.hpp), body module (body/), plant module (plant/)
src/kernel/        JSON, context, host, skinning, device layer; io/ holds the file formats
src/body/          Creature archetypes: standard skeletons, bodies and motion for bipeds, quadrupeds, hexapods, winged, finned, larvae and medusae
src/plant/         Plant archetypes: standard growth for broadleaf, conifer, palm, shrub, herb and succulent; sheets for plants far away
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
