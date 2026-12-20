# 引擎参考

> 本文件由 `python3 tools/gen_docs.py` 从 `tessera describe` 生成，请勿手改。

## 宿主操作

任何宿主（世界引擎或单独的分支引擎）都支持：

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `describe` | Engines, operations and parameters, machine-readable. | — |
| `devices` | Detected compute devices and the device in use. | — |
| `export` | Write results as files: formats, editor profile, directory or zip. | `out`: directory or .zip path; omit to return files inline as base64<br>`profile`: generic\|unreal\|unity\|godot\|cocos\|gamemaker\|blender\|max\|c4d<br>`formats`: array of: package, heightmap, cover, water, glb, obj, instances, preview<br>`pack`: dir\|zip; default follows the out extension<br>`incremental`: directory only; skip identical files and return their paths in skipped, default false<br>`preview`: {width,height,yaw,pitch,distance} when preview is included |
| `save` | Snapshot the full state as JSON (lossless, for hybrid runtime). | `path`: optional file path |
| `channel` | Create or overwrite a grid channel, e.g. inputs for a branch engine used alone. | `name`: channel name, e.g. terrain.height<br>`comps`: components per cell, default 1<br>`values`: size*size*comps numbers<br>`path`: or a raw little-endian .f32 file<br>`fill`: or one value for every cell |
| `clock` | Read or set the game clock shared by every engine. | `hour`: 0..24<br>`day_of_year`: 1..year<br>`time_scale`: game seconds per simulated second, 0..100000 |
| `record` | Read a record, e.g. fauna.animals; without a name, list the records. | `name`: record name |
| `load` | Restore a snapshot made by save. | `path`: file path<br>`data`: or the snapshot object |

## world

World engine: manages branch engines, recipes, simulation modes and shared state.

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `world.reset` | New world: clears every channel and record and resets loaded engines. | `size`: samples per side, default 193<br>`seed`: world seed |
| `world.run` | Execute a recipe of steps in order. | `steps`: [{op:'terrain.generate', args:{...}}, ...]<br>`stop_on_error`: default true |
| `world.mode` | Simulation mode. | `value`: realtime\|bake\|hybrid |
| `world.bake` | Run every simulating engine to rest (or a time cap) and freeze the result. | `max_seconds`: default 600 |
| `world.simulate` | Advance realtime simulation by a fixed time. | `seconds`: default 1<br>`dt`: tick length, default 1/40 |
| `world.load_engine` | Load a builtin by id or an external engine library by path. | `id`: builtin id<br>`path`: shared library with ts_engine_entry |
| `world.unload_engine` | Unload an engine; its channels and records stay. | `id`: engine id |
| `world.engines` | Loaded and available engines. | — |
| `world.state` | Channels and records currently held. | — |

## fauna

Animals: herds, flocks and schools that graze, wander, rest at night and flee from people.

- 读取：`terrain.height`, `hydro.depth`, `hydro.sea`, `hydro.current`, `flora.instances`, `settlement.sites`, `people.agents`, `planet.state`, `game clock`
- 写入：`fauna.animals`
- 自带 present（渲染数据包）：是

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `fauna.reset` | Remove every animal. | — |
| `fauna.populate` | Place herds where each species likes to live. | `density`: herds per hectare of suitable ground, default 0.4<br>`species`: list, default all<br>`seed`: default world seed |
| `fauna.spawn` | Place one group near a point. | `kind`: deer\|sheep\|fox\|bird\|fish\|sea_fish<br>`count`: default herd size<br>`x`: metres<br>`z`: metres<br>`radius`: default 8 |
| `fauna.remove` | Remove animals by species and/or area. | `kind`: species, default all<br>`circle`: {x,z,r} |
| `fauna.ocean` | Exchange of sea fish schools with the virtual ocean through the sea edges. | `schools`: schools to keep in the map, or "auto" (sea area x density x planet.state ocean.fish)<br>`stay`: mean seconds a school stays, 10..36000, default 120<br>`exchange`: bool, default true |
| `fauna.stats` | Counts by species and state, and the ocean exchange. | — |
| `fauna.look` | Read or change how a species looks: a body of its archetype (quadruped on land, winged in the air, finned in water). Returns every look and the archetype catalogue. | `kind`: species to change, optional<br>`body`: preset name or {preset\|archetype, params, colors, pattern}<br>`reset`: bool: back to the default look |

## fire

Flames and smoke as a flow of hot gas: campfires, bonfires, burning houses, smouldering heaps and the smoke of chimneys, blown by the wind and turned aside by land and roofs.

- 读取：`terrain.height`, `hydro.depth`, `settlement.roof`, `settlement.flues`, `settlement.sites`, `weather.state`
- 写入：`fire.fires`, `fire.hearths`
- 自带 present（渲染数据包）：是
- GPU：Metal or Vulkan compute, same laws as the CPU
- kinds：`campfire`, `bonfire`, `blaze`, `smoulder`, `hearth`

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `fire.reset` | Put out every fire and clear its smoke. | — |
| `fire.light` | Light a fire. It stands on the ground at x, z, covers the roof of a building, or burns evenly over the surface of a mesh. | `kind`: campfire (default) \| bonfire \| blaze \| smoulder \| hearth<br>`x`: metres<br>`z`: metres<br>`y`: default the ground<br>`site`: or the zero-based settlement.sites index of a building to set on fire<br>`mesh`: or {positions[], indices[]} in world metres<br>`kw`: rate of heat, 0.5..50000; default by kind, for a building 250 for each square metre of floor<br>`radius`: metres, 0.05..20, default by kind<br>`smoke`: times the usual smoke of its kind, 0..20, default 1<br>`seconds`: how long it burns, default 0 for ever<br>`detail`: finer cells, 0.5..2, default 1; twice the detail costs about sixteen times as much |
| `fire.hearths` | Keep fires on the hearths of homes: smoke rises from settlement.flues. Which homes have one follows the hour and the cold, or a fixed share. | `on`: default true<br>`share`: of the homes, 0..1, or auto (default)<br>`most`: fires at a time, 1..64, default 10; each costs as much as a campfire |
| `fire.out` | Put fires out. Their smoke drifts off within half a minute. | `id`: one fire; default all but the hearths |
| `fire.simulate` | Let the fires burn for a while. | `seconds`: 0..600, default 8 |
| `fire.measure` | Let one fire burn and average what instruments in its air would read: flow in m/s, kelvin above the air, g/m3 of smoke; and the fire itself: kW, and the height of its flames. | `id`: default the first fire<br>`points`: [[x,y,z],...]<br>`seconds`: 0..120, default 5 |
| `fire.state` | Every fire as it is now. | — |

## flora

Vegetation placement by species mix, density, clustering and site rules.

- 读取：`terrain.height`, `terrain.cover`, `hydro.depth`, `settlement.sites`, `settlement.roads`, `stone.instances`, `planet.state`, `weather.state`, `weather.snow`, `weather.wind`
- 写入：`flora.instances`
- 自带 present（渲染数据包）：是
- kinds：`oak`, `cedar`, `cherry`, `bush`, `bloom`, `reed`, `birch`, `maple`, `willow`, `poplar`, `pine`, `spruce`, `fir`, `cypress`, `larch`, `palm`, `date_palm`, `juniper`, `rose`, `berry_bush`, `grass`, `fern`, `wheat`, `lavender`, `cactus`, `barrel_cactus`, `agave`
- styles：`mixed`, `pine`, `boreal`, `blossom`, `meadow`, `wetland`, `tropical`, `desert`, `garden`, `field`

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `flora.reset` | Remove all plants. | — |
| `flora.plant` | Plant at given points. | `points`: [[x,z],...]<br>`kind`: species<br>`size`: metres, optional |
| `flora.scatter` | Fill an area with a natural, clustered mix. | `path`: closed [[x,z],...]<br>`circle`: or {x,z,r}<br>`radius`: band along path instead of a closed area<br>`style`: see styles<br>`kind`: one species<br>`weights`: [number per kind] or {kind:weight}<br>`density`: 1..10<br>`cluster`: 0..10<br>`scale`: percent, default 100<br>`variation`: percent, default 22<br>`seed`: int<br>`avoid_cover`: skip painted ground, default true<br>`shore`: only near water<br>`slope`: max degrees, default 38<br>`min_height`: m<br>`max_height`: m |
| `flora.forest` | Grow natural woodland in layers: canopy trees of every age compete for room, the undergrowth follows their shade, shrubs line the edges, flowers and grass fill the clearings, waterside trees and reeds follow the shore. Species suit the climate and the height. | `path`: closed [[x,z],...]<br>`circle`: or {x,z,r}<br>`climate`: equatorial\|tropical\|desert\|subtropical\|mediterranean\|temperate\|boreal\|snowy\|subarctic\|polar; default from planet.state<br>`cover`: wooded share 0..1, default by climate<br>`density`: 1..10, undergrowth and clearings, default 5<br>`seed`: int<br>`avoid_cover`: skip painted ground, default true<br>`slope`: max degrees, default 38<br>`min_height`: m<br>`max_height`: m |
| `flora.detail` | Read or set how finely plants are modelled. Lower levels keep fewer, larger leaves. | `level`: 0.05..1, or auto: finer when there are few plants (default) |
| `flora.avenue` | Rows along a line. | `path`: [[x,z],...]<br>`spacing`: metres, default 6<br>`double`: two rows<br>`offset`: row distance from the line<br>`kind`: species |
| `flora.thin` | Remove a share of plants in an area. | `circle`: {x,z,r}<br>`path`: area<br>`percent`: default 40<br>`filter`: species only |
| `flora.replace` | Re-draw species and size in an area, keeping positions. | `circle`: {x,z,r}<br>`path`: area<br>`style`: or kind/weights<br>`filter`: species only |
| `flora.erase` | Remove plants in an area. | `circle`: {x,z,r}<br>`path`: area<br>`filter`: species only |
| `flora.stats` | Counts per species. | — |
| `flora.look` | Read or change how a species looks: any plant design (broadleaf, conifer, palm, shrub, herb, succulent). Returns every look and the archetype catalogue. | `kind`: species to change, optional<br>`plant`: preset name or {preset\|archetype, params, colors}<br>`reset`: bool: back to the default look |

## hydro

Shallow-water flow with momentum and bed friction: rivers from beyond the map, springs, pouring, outlets; the border is open. Swell that breaks on the shore, foam, and a wind sea on open water. Realtime ticks or baked to rest.

- 读取：`terrain.height`, `terrain.inflow`, `weather.state`, `weather.rain`, `planet.state`
- 写入：`hydro.depth`, `hydro.spring`, `hydro.bed`, `hydro.ports`, `hydro.edges`, `hydro.sea`, `hydro.current`, `hydro.foam`, `hydro.swell`, `hydro.rivers`, `hydro.falls`, `terrain.height (river beds)`
- 自带 present（渲染数据包）：是
- GPU：Metal or Vulkan compute for transport and falling water

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `hydro.reset` | Remove all water, ports, springs, edges and falling drops. | — |
| `hydro.pour` | Drop a volume from above a point; it lands and flows. | `x`: metres<br>`z`: metres<br>`amount`: cubic metres, default 4<br>`height`: metres above the surface, default 10 |
| `hydro.rain` | Add an even depth everywhere. | `depth`: metres, default 0.05 |
| `hydro.fill` | Fill every cell below a level that is connected to a point. A lake that reaches the border goes on outside at the same level. | `x`: metres<br>`z`: metres<br>`level`: water surface height |
| `hydro.port` | Place, change or remove a source or outlet (max 64). | `x`: metres<br>`z`: metres<br>`kind`: source\|outlet\|none<br>`rate`: cubic metres per second, 0.1..1000 |
| `hydro.edge` | What lies beyond a part of the map border. By default water runs on out of the map (outflow). The sea and a lake hold their level, give or take water and go on along the border wherever the ground lies lower; a river comes in; a wall stops everything. | `side`: north (z=0)\|south (z=max)\|west (x=0)\|east (x=max)\|all<br>`kind`: outflow\|sea\|lake\|inflow\|wall<br>`from`: metres along the side, default 0<br>`to`: metres along the side, default the whole side<br>`rate`: inflow, cubic metres per second, 0.1..1000<br>`level`: surface height; a lake needs one, the sea defaults to planet.state sea_level with tide, else 0 |
| `hydro.river` | One river: follows the land downhill to the map edge or the sea, carves its bed and fills the lakes on its way. Started on the border it comes in from outside, elsewhere it rises from a spring. | `x`: start, metres<br>`z`: start, metres<br>`rate`: cubic metres per second, 0.1..1000, default 5<br>`width`: half width of the bed, 0.5..30, default by rate<br>`depth`: bed depth, 0..10, default by rate and slope<br>`lakes`: fill the hollows on the way, default true |
| `hydro.rivers` | The rivers the land itself calls for: every valley that drains enough land gets water by its share, rivers from beyond the map (terrain.inflow) come in over the border, and all leave at the edge or in the sea. Replaces earlier springs and inflows. | `rate`: cubic metres per second of the largest river, 0.1..1000, default by the land it drains<br>`min_rate`: smallest stream drawn, default a 25th of rate<br>`carve`: cut beds that fit the water, default true<br>`lakes`: fill the hollows on the way, default true |
| `hydro.bed` | Roughness of the bed, Manning's n: about 0.03 for a clean stream, 0.1 for dense growth, 0 for none. | `roughness`: 0..0.3, default 0.035 |
| `hydro.swell` | Swell that comes in over the sea border, steepens over the shallows, breaks and runs up the shore: a long groundswell crossed by a weaker, shorter one, so that waves come in sets. Baking to rest leaves it out. | `height`: significant height at the border, metres, 0..6; 0 for a calm sea<br>`period`: seconds between crests, 4..25, default 8<br>`direction`: way the waves travel, radians in map axes, default straight in over the sea border<br>`regular`: share of the energy in the groundswell, 0.5..1, default 0.9<br>`crossing`: angle between the two, radians, 0..1.2, default 0.785 |
| `hydro.fall` | Water that leaves a lip as a sheet, falls, breaks up and splashes as particles in a box of air about it, and joins the flow where it comes to rest or sinks into it (at most 4). Baking to rest leaves it out. | `x`: middle of the lip, metres<br>`z`: metres<br>`height`: lip over the ground there, metres, 0..100, default 6<br>`y`: height of the lip instead, metres<br>`direction`: way the water leaves, radians in map axes, default 0<br>`speed`: m/s over the lip, 0..30, default 2<br>`rate`: cubic metres per second, 0.01..100, default 2; 0 removes the fall nearest the point<br>`width`: metres across, 0.1..30, default 2<br>`viscosity`: m2/s, 0..1, default 1e-6 (water); about 0.4 for lava<br>`cell`: metres, 0.05..1, default 0.15<br>`particles`: at most, 1000..4194304, default 262144 |
| `hydro.drain` | Empty the connected body of water at a point. | `x`: metres<br>`z`: metres |
| `hydro.simulate` | Advance time; bake until the water is at rest or for a fixed time. | `seconds`: default 10<br>`until`: time\|settled; default time<br>`max_seconds`: cap for settled, default 600 |
| `hydro.features` | Waterfalls and surface currents for effects. | `min_rate`: default 0.035 |
| `hydro.stats` | Volume, wet area, deepest point, ports, activity, and the water coming in and going out per second. | — |

## navigation

Walkable grid from terrain, water, buildings and large stones; shortest paths and reachability.

- 读取：`terrain.height`, `hydro.depth`, `settlement.sites`, `stone.instances`
- 写入：`navigation.blocked`
- 自带 present（渲染数据包）：否

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `navigation.build` | Rebuild the walkable grid (also done by every query). | `max_step`: highest climb between cells, default 1.65<br>`max_depth`: deepest wadeable water, default 0.08<br>`diagonal`: 8-way moves, default true |
| `navigation.path` | Shortest walkable path. | `from`: [x,z]<br>`to`: [x,z]<br>`slope_cost`: extra cost per metre climbed, default 0.5<br>`max_step`: highest climb between cells, default 1.65<br>`max_depth`: deepest wadeable water, default 0.08<br>`diagonal`: 8-way moves, default true |
| `navigation.reach` | Which points can be reached from a start. | `from`: [x,z]<br>`points`: [[x,z],...]<br>`max_step`: highest climb between cells, default 1.65<br>`max_depth`: deepest wadeable water, default 0.08<br>`diagonal`: 8-way moves, default true |

## people

Villagers living in the settlement: sleep, work, evening gathering and walks on paths.

- 读取：`terrain.height`, `hydro.depth`, `settlement.sites`, `stone.instances`, `game clock`
- 写入：`people.agents`
- 自带 present（渲染数据包）：是

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `people.reset` | Remove everyone. | — |
| `people.populate` | Give every home its residents. | `per_home`: people per home, default 2<br>`max`: cap, default 400<br>`seed`: default world seed |
| `people.spawn` | Add visitors without a home who wander around a point. | `x`: metres<br>`z`: metres<br>`count`: default 1 |
| `people.stats` | Counts by activity. | — |
| `people.looks` | Read or replace the pool of looks people are drawn from (biped bodies). Returns the pool and the biped catalogue. | `bodies`: list of preset names or {preset\|archetype:"biped", params, colors}<br>`reset`: bool: back to the pool made from the world seed |
| `people.schedule` | The day plan in hours. | — |
| `people.joints` | The biped joint table: every joint's degrees of freedom about anatomical axes in degrees from the default pose, with range, comfort angle and stiffness (null where not yet set), the couplings between them and the counts still unset. | — |
| `people.passive` | Passive mechanics of the biped at a pose: each degree of freedom's stiffness (N*m/rad, changing with the pose where the table has passive terms), the passive torque (N*m) where defined, coupled stiffness between degrees of freedom that share a two-joint term, and those still unset. | `pose`: object: degree of freedom (as in people.joints, e.g. "knee_r.flexion") -> degrees from the default pose; missing ones are 0 |

## physics

Rigid bodies with friction, terrain and building contacts, buoyancy and currents.

- 读取：`planet.state`, `terrain.height`, `hydro.depth`, `hydro.current`, `settlement.sites`, `physics.bodies`, `physics.constraints`
- 写入：`physics.bodies`, `physics.constraints`
- 自带 present（渲染数据包）：是

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `physics.add` | Create a body and return its state. | `position`: centre [x,y,z] in metres<br>`shape`: box (default) or sphere<br>`size`: full box [x,y,z], each 0.05..1000, default [1,1,1]<br>`radius`: sphere 0.025..500, default 0.5<br>`material`: wood (default), stone, metal, rubber or ice<br>`ccd`: Jolt linear cast + adaptive rotational substeps for boxes, default true; builtin uses discrete contacts<br>`velocity`: [x,y,z] m/s<br>`spin`: [x,y,z] rad/s<br>`rotation`: unit quaternion [x,y,z,w] |
| `physics.remove` | Remove one body. | `id`: body id |
| `physics.impulse` | Apply an impulse and wake a body. | `id`: body id<br>`impulse`: [x,y,z] N s<br>`point`: world [x,y,z], default centre |
| `physics.blast` | Radial impulse with linear falloff. | `center`: [x,y,z]<br>`radius`: positive metres<br>`strength`: peak impulse in N s |
| `physics.raycast` | Nearest rigid body on a ray. | `origin`: [x,y,z]<br>`direction`: nonzero [x,y,z]<br>`max_distance`: positive metres, default 10000 |
| `physics.stats` | Count total, active and sleeping bodies. | — |
| `physics.constrain` | Jolt: attach two bodies or pin one to the world. | `type`: fixed \| point \| hinge \| distance<br>`a`: body id<br>`b`: second body id; 0 or omitted = world<br>`anchor`: world [x,y,z], defaults to centre of a<br>`axis`: hinge world direction<br>`anchor_b`: distance only: world [x,y,z], defaults to centre of b; required for world<br>`length`: distance only: positive metres, default initial distance |
| `physics.unconstrain` | Remove a constraint and wake its bodies. | `id`: constraint id |
| `physics.reset` | Clear bodies and constraints. | — |

## planet

The planet under the map (virtual): place on the globe, sun, moon, tides, gravity, climate band, curvature.

- 读取：`game clock`
- 写入：`planet.state`, `game clock (day length, year length)`
- 自带 present（渲染数据包）：否

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `planet.configure` | Shape of the planet. Defaults are Earth at 1:1. | `mode`: virtual (real is not available yet)<br>`radius`: metres, 50..1e10, default 6371000<br>`gravity`: m/s2, default 9.81<br>`mass`: kg; sets gravity from radius instead<br>`day_hours`: length of a day in real hours, default 24<br>`year_days`: days per year, default 365<br>`tilt`: axial tilt in degrees, default 23.44<br>`moon`: bool, default true<br>`moon_days`: days from new moon to new moon, default 29.53<br>`tide`: spring tide amplitude in metres, default 0.6<br>`curvature`: bend the ground with the planet when presenting, default true<br>`ocean_current`: [east, north] drift of the open sea in m/s, or "auto" for the drift of the latitude band |
| `planet.anchor` | Place the map centre on the planet, by coordinates or by climate. | `latitude`: degrees -90..90<br>`longitude`: degrees -180..180<br>`heading`: degrees the map turns clockwise from north, default 0<br>`elevation`: altitude of map height 0 above mean sea level, metres, default 0<br>`climate`: equatorial\|tropical\|desert\|subtropical\|mediterranean\|temperate\|boreal\|snowy\|subarctic\|polar; picks a latitude<br>`hemisphere`: north\|south, with climate, default north<br>`seed`: longitude seed with climate<br>`population`: 0..1 how built-up the place is, or "auto" from the place on the globe |
| `planet.locate` | Map point to globe or globe to map point. | `x`: metres<br>`z`: metres<br>`latitude`: or degrees<br>`longitude`: degrees |
| `planet.sky` | Sun, moon and tide at another time without changing the clock. | `hour`: 0..24<br>`day_of_year`: 1..year |
| `planet.state` | Everything the planet publishes. | — |

## render

Shared renderer: draws render packets from all engines to PNG, CPU or GPU.

- 读取：`render packets from every presenting engine`, `weather.state`, `weather.mist`
- 写入：`render.exposure`
- 自带 present（渲染数据包）：否
- GPU：Metal 4x MSAA or Vulkan compute raster

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `render.image` | Render the current world (or submitted meshes) to an image. | `width`: default 1280<br>`height`: default 800<br>`yaw`: degrees around the target, default 20<br>`pitch`: degrees above the horizon, default 38<br>`distance`: metres, default 1.2 x size<br>`target`: [x,y,z], default world centre<br>`fov`: degrees, default 37<br>`projection`: perspective\|orthographic<br>`supersample`: cpu antialiasing factor 1..4, default 2<br>`path`: write a PNG here<br>`encode`: base64 to return the PNG inline<br>`fog`: exp2 density, default 0.55/distance, scaled by weather<br>`shadows`: samples per side of each cascade of the sun's shadow, 256..8192, 0 for none, default 2048<br>`cascades`: cascades of the sun's shadow, nearest first, 1..4, default 4; the last holds all in view<br>`exposure`: stops of gain, -16..16, default 0; or "auto" to meter the picture<br>`compensation`: auto: stops added to the metered gain, -16..16, default 0<br>`limits`: auto: [least, most] stops of gain, default [-2, 1.5], so that night stays darker than day<br>`low`: auto: share of the darkest pixels left out of the meter, default 0.1<br>`high`: auto: share of pixels up to the brightest counted, default 0.9<br>`seconds`: auto: since the last picture; the eye adapts from render.exposure towards the meter, 0 at once, default 0<br>`brighter`: auto: rate per second at which the eye adapts to more light, default 3<br>`darker`: auto: rate per second at which it adapts to less, default 1<br>`occlusion`: 0..1 darkening where the sky is hidden, default 0.75<br>`cloud_scale`: pixels to a ray through the clouds, each way, 1..8, default 2<br>`ignore_weather`: use the fixed daylight instead of weather.state, default false |
| `render.submit` | Add meshes or posed bodies for standalone use (no other engines needed). | `meshes`: [{name, positions[], colors[], indices[], material: {roughness, metal, sheen, specular} 0..1 each, default a plain matte surface}]<br>`bodies`: [{body: preset name or {preset\|archetype, params, colors, pattern}, x, y, z, yaw (degrees), clip, time (seconds)}]<br>`plants`: [{plant: preset name or {preset\|archetype, params, colors}, variant, x, y, z, yaw (degrees), clip: calm\|breeze\|gale (sway, not for succulents), time (seconds)}] |
| `render.clear` | Drop submitted meshes. | — |

## sand

Loose sand on the ground: slopes that slide to rest, damp sand that stands and dry sand that runs, beds that currents and surf carry along, ground water, digging and heaping. No sand is made or lost.

- 读取：`terrain.height`, `hydro.depth`, `hydro.current`, `hydro.sea`, `weather.state`, `weather.rain`, `planet.state`
- 写入：`sand.depth`, `sand.moisture`, `sand.packing`, `sand.table`, `sand.origin`, `sand.flow`, `terrain.height`, `hydro.depth (seepage)`
- 自带 present（渲染数据包）：否

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `sand.reset` | Turn all sand into solid ground; the surface stays. | — |
| `sand.lay` | Make the top of the ground sand. The surface stays as it is. | `where`: shore\|all\|region; shore is the default without a region<br>`circle`: {x,z,r}<br>`path`: [[x,z],...] closed, or with radius a band along it<br>`radius`: half width of a band, metres<br>`depth`: metres of sand, 0..50, default 2; 0 takes the layer away<br>`band`: shore: metres above the sea that still are beach, 0..20, default 2.5<br>`packing`: -1 stamped .. 0 as it grew .. 1 just poured, default 0 |
| `sand.pour` | Pour sand: it fills the ground up to a heap that rests at its own slope. | `x`: metres<br>`z`: metres<br>`volume`: cubic metres, 0..100000, default 5<br>`radius`: width of the stream, 0.5..30, default 1<br>`moisture`: 0 dry .. 1 soaked, default 0.05 |
| `sand.dig` | Dig sand out. The walls stand as steep as the sand they lay bare, so a deeper hole is a wider one; returns the volume that came out. | `x`: metres<br>`z`: metres<br>`volume`: cubic metres, 0..100000, default 2<br>`radius`: of the floor, 0.5..30, default 1.5 |
| `sand.press` | Stamp or loosen the surface. | `x`: metres<br>`z`: metres<br>`radius`: 0.5..100, default 2<br>`packing`: -1..1, default -1 |
| `sand.flow` | How fast the bed changes against the water: 1 is real time, more bakes months of scour and silting in minutes. | `pace`: 0..1000, default 1 |
| `sand.at` | The sand at a point: depth, moisture, packing, ground water, the steepest slope it holds and the highest wall that stands upright. | `x`: metres<br>`z`: metres |
| `sand.simulate` | Advance time with the water as it is now; until the sand rests or for a fixed time. | `seconds`: default 10<br>`until`: time\|settled; default time<br>`max_seconds`: cap for settled, default 600 |
| `sand.stats` | Volume, cells with sand, steepest slope, tiles at work. | — |

## settlement

Roads and buildings: whole places laid out by the planet's population and climate, single buildings, castles.

- 读取：`terrain.height`, `terrain.cover`, `hydro.depth`, `flora.instances`, `stone.instances`, `planet.state`, `weather.wet (display only)`, `weather.state (display only)`
- 写入：`settlement.sites`, `settlement.roads`, `settlement.lots`, `settlement.edge`, `settlement.spill`, `settlement.roof`, `settlement.flues`, `terrain.height (level roads and platforms)`, `flora.instances`, `stone.instances`
- 自带 present（渲染数据包）：是
- styles：`alpine`, `nordic`, `temperate`, `mediterranean`, `desert`, `tropical`, `brick`, `concrete`, `glass`
- types：`house`, `farmhouse`, `barn`, `terrace`, `shop`, `inn`, `chapel`, `apartment`, `office`, `gate`, `keep`, `tower`, `wall`, `well`

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `settlement.reset` | Remove all buildings and roads. | — |
| `settlement.develop` | Lay out a place: roads, the land between them cut into lots that all front a road, then a building on each lot that can take one. settlement.lots lists the lots; lots.coverage is the share of the land within reach of the roads that they take. | `density`: auto (planet.state population) \| rural \| village \| town \| city<br>`style`: auto (planet climate) \| alpine \| nordic \| temperate \| mediterranean \| desert \| tropical<br>`circle`: {x,z,r} area, default the whole map<br>`path`: or a closed area [[x,z],...]<br>`angle`: street grid direction in degrees (town, city)<br>`seed`: int<br>`clear`: remove plants in the way, default true<br>`level`: level road beds and building platforms, default true<br>`age`: years since the roads were built or repaired, 0..200, default 8 |
| `settlement.road` | Add one road. | `class`: arterial\|street\|road\|lane\|alley\|track\|path, default street<br>`path`: [[x,z],...]<br>`from`: or [x,z], routed over the land<br>`to`: [x,z]<br>`width`: metres, default by class<br>`level`: default true<br>`surface`: asphalt\|concrete\|stone\|gravel\|earth\|mud, default by class<br>`age`: years since it was built or repaired, 0..200, default 8 |
| `settlement.wear` | Let roads age or repair them: they crack, fray and shed more with the years, loose surfaces soonest. | `years`: years to add, -200..200<br>`age`: or the age to set, 0..200; 0 is as new<br>`group`: group id, default every road |
| `settlement.place` | Place one building, a castle or a rampart. | `mode`: single\|castle\|rampart<br>`x`: centre or start<br>`z`: centre or start<br>`to`: {x,z} end of a rampart<br>`type`: building type<br>`style`: building style<br>`w`: width<br>`d`: depth<br>`floors`: 1..40<br>`yaw`: degrees; without it a single building turns its door to the nearest road<br>`theme`: castle colours 0..2<br>`extent`: castle radius, default 16<br>`seed`: castle variant<br>`clear`: remove plants in the footprint<br>`fortify`: castle walls, default true<br>`strict`: reject if any piece fails |
| `settlement.solid` | Manifold: export one watertight building or a local terrain boolean, without editing the map. | `index`: zero-based settlement.sites index, default 0<br>`operation`: building (default), union, intersection, above (building minus terrain), cut (terrain minus building)<br>`margin`: local terrain patch margin in metres, 0..64, default 2<br>`format`: mesh (indexed positions and triangles), obj or glb (base64) |
| `settlement.remove` | Remove a group of buildings and roads. | `group`: group id |
| `settlement.stats` | Counts per type, roads per class. | — |

## stone

Loose stones: boulders, scree below steep faces and rounded stones in streams, each resting on the ground or on others; cliffs of bedded and jointed rock.

- 读取：`terrain.height`, `terrain.drainage`, `hydro.depth`, `settlement.sites`, `settlement.roads`, `settlement.edge`, `weather.snow`, `weather.wet`, `everything that colours the ground (display only)`
- 写入：`stone.instances`, `stone.face`, `terrain.height (cliffs and outcrops)`
- 自带 present（渲染数据包）：是

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `stone.reset` | Remove all stones and bare rock. The ground keeps its height. | — |
| `stone.cliff` | Raise the ground on one side of a line into a rock face. It runs out towards both ends and slopes away behind. | `path`: [[x,z],...]<br>`height`: metres, 1..24, default 6<br>`side`: high side seen along the path, left\|right, default left<br>`back`: metres over which the ground behind slopes away, default 4 x height<br>`seed`: variation<br>`rock`: granite\|sandstone\|limestone, default granite<br>`relief`: metres the rock departs from the ground, 0.1..0.9, default by height |
| `stone.outcrop` | Raise an area into a block of rock with faces all around. | `path`: closed [[x,z],...]<br>`circle`: or {x,z,r}<br>`height`: metres, 1..24, default 4<br>`seed`: variation<br>`rock`: granite\|sandstone\|limestone, default granite<br>`relief`: metres the rock departs from the ground, 0.1..0.9, default by height |
| `stone.expose` | Lay bare the rock of ground that is already steep. | `path`: closed [[x,z],...]<br>`circle`: or {x,z,r}; default the whole map<br>`steep`: rise per metre from which rock shows, 0.5..5, default 1<br>`rock`: granite\|sandstone\|limestone, default granite<br>`relief`: metres the rock departs from the ground, 0.1..0.9, default by height |
| `stone.place` | Lay stones at given points, one after another; later ones can lie on earlier ones. | `points`: [[x,z],...]<br>`yaw`: degrees, optional<br>`form`: boulder\|block\|slab\|shard\|pebble, default a mix<br>`rock`: granite\|sandstone\|limestone, default granite<br>`size`: metres or [least, most], 0.05..8<br>`wear`: 0..1, how far water has rounded them<br>`seed`: variation |
| `stone.scatter` | Strew an area with stones that keep clear of each other, roads, buildings and deep water. | `path`: closed [[x,z],...]<br>`circle`: or {x,z,r}<br>`radius`: band along path instead of a closed area<br>`count`: default by area<br>`form`: boulder\|block\|slab\|shard\|pebble, default a mix<br>`rock`: granite\|sandstone\|limestone, default granite<br>`size`: metres or [least, most], 0.05..8<br>`wear`: 0..1, how far water has rounded them<br>`seed`: variation |
| `stone.talus` | Let stones go over an area, usually a steep face. They roll down until the slope no longer carries them and pile up. | `path`: closed [[x,z],...]<br>`circle`: or {x,z,r}<br>`radius`: band along path, e.g. the foot of a cliff<br>`count`: default 120<br>`friction`: slope that just carries a stone, 0.2..1.5, default 0.65<br>`form`: boulder\|block\|slab\|shard\|pebble, default a mix<br>`rock`: granite\|sandstone\|limestone, default granite<br>`size`: metres or [least, most], 0.05..8<br>`wear`: 0..1, how far water has rounded them<br>`seed`: variation |
| `stone.natural` | Stones where nature leaves them: scree below steep ground, rounded stones along streams sized by what the water can move, boulders in the open, bare rock on the steepest slopes. | `path`: closed [[x,z],...]<br>`circle`: or {x,z,r}; default the whole map<br>`amount`: 0..5, default 1<br>`friction`: as for talus<br>`rock`: as for scatter<br>`seed`: variation |
| `stone.erase` | Remove stones and bare rock in an area. The ground keeps its height. | `circle`: {x,z,r}<br>`path`: area |
| `stone.list` | How stones lie: position, lean, top and bottom, what carries them. | `circle`: {x,z,r}, optional<br>`limit`: default 200 |
| `stone.look` | Read or change how a form of stone is made. Returns every form and the archetype catalogue. | `form`: form to change, optional<br>`stone`: {archetype, params, colors}<br>`reset`: bool: back to the default |
| `stone.stats` | Counts per form. | — |

## terrain

Height field and surface cover: brushes, regions, routes, generation and import.

- 读取：`weather.snow (display only)`, `weather.wet (display only)`, `settlement.edge (display only)`, `settlement.spill (display only)`, `sand.depth (display only)`, `sand.moisture (display only)`, `stone.face (display only)`
- 写入：`terrain.height`, `terrain.cover`, `terrain.drainage`, `terrain.inflow`
- 自带 present（渲染数据包）：是

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `terrain.reset` | Flat terrain. | `size`: samples per side, 17..8193<br>`height`: metres, default 0<br>`min`: lowest height, default -28<br>`max`: highest height, default 28 |
| `terrain.brush` | One soft dab. | `x`: metres<br>`z`: metres<br>`radius`: default 4<br>`soft`: edge softness 0.05..1, default 0.7<br>`amount`: strength, default 0.5<br>`tool`: raise\|lower\|smooth\|level\|rough\|reset\|grass\|dirt\|sand\|rock\|snow<br>`target`: height for level |
| `terrain.stroke` | Dabs along a path, spaced by arc length. | `path`: [[x,z],...]<br>`spacing`: default radius*0.3<br>`...`: same as brush |
| `terrain.region` | Shape a closed area once. | `tool`: area\|mesa\|hills\|terrace\|level\|reset\|smooth\|grass\|dirt\|sand\|rock\|snow<br>`path`: closed [[x,z],...]<br>`circle`: or {x,z,r}<br>`amount`: metres, positive raises, negative lowers<br>`radius`: edge falloff and relief scale, default 6<br>`soft`: default 0.7<br>`target`: height for level |
| `terrain.route` | Shape along a line once. | `tool`: ridge\|valley\|channel\|ramp\|grass\|dirt\|sand\|rock\|snow<br>`path`: [[x,z],...]<br>`radius`: half width, default 4<br>`soft`: default 0.7<br>`amount`: metres |
| `terrain.generate` | Procedural relief added to the current heights. A preset is a landscape cut by rivers that drain off the map, with its surface painted and terrain.drainage filled, rivers from beyond the map included; without one the relief is plain noise. | `preset`: plains\|hills\|mountains\|coast; optional<br>`side`: coast: north\|south\|east\|west where the sea is, default east<br>`amplitude`: metres above and below the middle, default 12 or by preset<br>`scale`: feature size in metres, default 64<br>`octaves`: default 5<br>`seed`: default world seed<br>`island`: sea all around, default false<br>`ridged`: default false<br>`erode`: droplets afterwards for fine gullies, default 0<br>`paint`: paint the surface afterwards, default true with a preset |
| `terrain.erode` | Droplet erosion: rain carves gullies and lays sediment in the valleys. | `droplets`: default size*size/2, at most 2000000<br>`strength`: 0..1, default 0.5<br>`seed`: default world seed |
| `terrain.paint` | Surface cover from the shape of the land: rock on steep ground, sand at the shore, dirt on scree, snow above the snow line, grass elsewhere. | `snowline`: altitude in metres; default from planet.state latitude<br>`shore`: sand band height above water, default 1.2<br>`rock_slope`: rise per metre for rock, default 0.9<br>`keep`: keep existing cover where it is stronger, default false |
| `terrain.set` | Replace heights from data or a file. | `heights`: size*size numbers<br>`path`: or a .r16 / .f32 file<br>`min`: r16 low<br>`max`: r16 high |
| `terrain.sample` | Heights at points. | `points`: [[x,z],...] |
| `terrain.drainage` | Where water runs on the land as it stands: writes the area drained by every cell, with that of rivers from beyond the map (terrain.inflow), to terrain.drainage and reports hollows, the share of land draining into them, and how fast rivers flatten downstream (concavity, about 0.45 in nature). | — |
| `terrain.stats` | Size, height range and covered cells. | — |

## weather

Weather that follows the climate of the place: dry and wet spells, drizzle, steady rain, showers, thunderstorms with lightning, snow, fog, wind shaped by the land, snow cover, light.

- 读取：`terrain.height`, `planet.state`, `hydro.depth`, `settlement.roof`, `settlement.edge`, `game clock`
- 写入：`weather.state`, `weather.temperature`, `weather.snow`, `weather.rain`, `weather.wet`, `weather.wind`, `weather.mist`
- 自带 present（渲染数据包）：是

| 操作 | 说明 | 参数 |
| --- | --- | --- |
| `weather.reset` | Restart the clock and the weather; clears snow and pinned fields. | `hour`: 0..24, default 9<br>`day_of_year`: 1..365, default 120<br>`time_scale`: game seconds per simulated second, default 60<br>`seed`: weather seed, default world seed |
| `weather.set` | Pin fields; give a field the value "auto" to release it. Also sets rain_kind, time_scale and clouds_visible. | `hour`: 0..24<br>`day_of_year`: 1..365<br>`cloud`: 0..1<br>`rain`: precipitation 0..1; 1 is 12 mm per hour, over the region<br>`rain_kind`: how rain falls: drizzle \| steady \| shower (moving shafts) \| auto<br>`temperature`: deg C at height 0<br>`wind_speed`: m/s<br>`wind_dir`: radians, direction the wind blows towards<br>`humidity`: 0..1<br>`fog`: 0..1<br>`lightning`: flashes a minute within 3.5 km, 0..15<br>`time_scale`: game seconds per simulated second<br>`clouds_visible`: bool |
| `weather.advance` | Advance the clock in coarse steps, also snow cover. | `hours`: game hours, default 1 |
| `weather.forecast` | The coming hours, as they will be unless fields are pinned or the place changes. | `hours`: default 24<br>`step`: hours between entries, default 3 |
| `weather.climate` | Monthly means of the place: temperatures, rain in mm, wet days, cloud, humidity, wind. With years, the same counted from that many generated years. | `years`: 0..200, default 0 |
| `weather.state` | Current weather. | — |
| `weather.strike` | Let lightning strike now. | `x`: metres, default the middle of the map<br>`z`: same<br>`ground`: false for a flash within the cloud, default true<br>`strength`: 0.1..1, default 1<br>`after`: seconds from now, 0..60, default 0 |
| `weather.strikes` | Flashes of the coming seconds and when their thunder is heard, for sound. Seconds are as shown, not of the game clock. | `seconds`: 0..600, default 10<br>`before`: seconds looked back, 0..60, default 0<br>`at`: [x,y,z] of the listener, default the middle of the map |
| `weather.sky` | Light of the clear sky in given directions, for hosts that draw their own. | `rays`: [[x,y,z],...], up to 100000<br>`sun`: [x,y,z] towards the sun, default now |
