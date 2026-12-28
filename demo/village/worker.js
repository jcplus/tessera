// Only the live engine mutates the world. Observers and cameras read it.
const at = (x, z) => Math.round(z) * fixture.size + Math.round(x);
const rec = name => world.call("record", { name }).value ?? [];
const n = value => Number(value.toFixed(3));
const roadZ = fixture.road.path[0][1];
const viewpoints = {
	overview: { target: [32, 3.6, 32], distance: 82, pitch: 48, yaw: -17, fov: 45 },
	bridge: { target: [34, 3.4, 32], distance: 29, pitch: 22, yaw: -17, fov: 49 },
	village: { target: [43, 4, 31], distance: 29, pitch: 28, yaw: 26, fov: 52 },
};
let world, clock, night, storm, camera = "overview", tally;

function setup() {
	world?.close();
	world = engine.open("world", { size: fixture.size, seed: fixture.seed, device: "cpu" });
	clock = 0;
	night = storm = false;
	const { river, size } = fixture;
	const row = Array.from({ length: size }, (_, x) =>
		river.bank_height - river.cut * Math.max(0, 1 - ((x - river.x) / river.half_width) ** 2));
	world.call("terrain.set", { heights: Array.from({ length: size }, () => row).flat() });
	world.call("weather.set", fixture.day);
	world.call("hydro.edge", { side: "all", kind: "wall" });
	world.call("hydro.fill", { x: river.x, z: roadZ, level: river.initial_level });
	const pathBefore = world.call("navigation.path", fixture.walking_query).found;
	world.call("settlement.road", fixture.road);
	const pathAfter = world.call("navigation.path", fixture.walking_query).found;
	for (const building of fixture.buildings)
		world.call("settlement.place", building);
	const population = world.call("people.populate", fixture.villagers);
	world.call("physics.add", fixture.obstacle);
	const soil = world.channel("terrain.height").values.slice();
	const gauge = world.channel("hydro.depth").values[at(...fixture.upstream_gauge)];
	tally = {
		total: population.total, pathBefore, pathAfter, bridge: new Set(), fled: new Set(),
		soil, gauge, peak: gauge,
	};
}

function observe() {
	const water = world.channel("hydro.depth").values.slice();
	tally.peak = Math.max(tally.peak, water[at(...fixture.upstream_gauge)]);
	for (const [i, [x, y, z, , activity]] of rec("people.agents").entries()) {
		if (Math.abs(x - fixture.river.x) <= 1 && Math.abs(z - roadZ) <= 3) {
			const k = at(x, z);
			if (y > tally.soil[k] + water[k])
				tally.bridge.add(i);
		}
		if (activity === "flee")
			tally.fled.add(i);
	}
}

function advance(target) {
	while (clock < target && clock < fixture.end_s) {
		if (!storm && clock >= fixture.hazard_s) {
			storm = true;
			world.call("weather.set", fixture.storm);
			world.call("hydro.port", fixture.inflow);
			world.call("fire.light", fixture.fire);
		}
		world.call("simulate", { seconds: fixture.sample_s, dt: fixture.step_s });
		clock += fixture.sample_s;
		observe();
	}
}

function audit() {
	const water = world.channel("hydro.depth").values.slice();
	const solid = world.channel("settlement.solid")?.values ?? [];
	const x = fixture.river.x, z = roadZ, k = at(x, z);
	const faces = [
		["west", k - 1, 0, k - 1], ["east", k, 0, k + 1],
		["north", k - fixture.size, 1, k - fixture.size], ["south", k, 1, k + fixture.size],
	].map(([side, i, axis, other]) => {
		const height = solid[i * 2 + axis] ?? 0;
		return {
			side, barrier_m: n(height),
			crest_m: height > 0 ? n(Math.max(tally.soil[k], tally.soil[other]) + height) : null,
		};
	});
	const gauges = [[x, z], [x - 1, z], [x + 1, z], [x, z - 1], [x, z + 1], fixture.upstream_gauge]
		.map(([a, b]) => {
			const i = at(a, b);
			return { x: a, z: b, depth_m: n(water[i]), surface_m: n(water[i] + tally.soil[i]) };
		});
	const bridge = rec("settlement.bridges")[0];
	return { time_s: clock, gauges, faces, piers: bridge?.piers, clearance_m: bridge?.clearance };
}

function frame() {
	const rain = world.channel("weather.rain")?.values[at(...fixture.rain_gauge)] ?? 0;
	const residents = world.call("people.stats");
	const fires = world.call("fire.state").fires.filter(f => f.out < 0);
	const weather = world.call("weather.state");
	const shown = world.call("present", { engines: ["weather", "settlement", "fire"] });
	const rainMesh = shown.meshes.find(mesh => mesh.name === "raindrop");
	const lamps = world.view("", "lamps")?.count ?? 0;
	const r = world.call("render.image", {
		width: 580, height: 346, ...viewpoints[camera], encode: "base64", supersample: 1,
		shadows: 256, cascades: 1, cloud_scale: 4, exposure: "auto", limits: [-2, 2.5],
	});
	return {
		picture: r.png_base64,
		readout: {
			time: clock, night, storm, camera, rain: n(rain), rise: n(tally.peak - tally.gauge),
			crossers: tally.bridge.size, indoors: residents.activities.indoors ?? 0, fled: tally.fled.size,
			fires: fires.length, rainInstances: rainMesh?.instances ?? 0, lamps,
			renderDevice: r.device, hour: weather.hour, total: tally.total,
			pathBefore: tally.pathBefore, pathAfter: tally.pathAfter,
		},
	};
}

setup();
postMessage(frame());
onmessage = ({ data }) => {
	try {
		if (data.action === "audit") {
			postMessage({ audit: audit() });
			return;
		}
		if (data.action === "reset")
			setup();
		else if (data.action === "camera" && Object.hasOwn(viewpoints, data.value))
			camera = data.value;
		else if (data.action === "night") {
			night = !night;
			world.call("weather.set", { hour: night ? 23 : fixture.day.hour });
		} else if (data.action === "step")
			advance(clock + fixture.sample_s);
		else if (data.action === "storm")
			advance(fixture.hazard_s + 4);
		else if (data.action === "finish")
			advance(fixture.end_s);
		postMessage(frame());
	} catch (err) {
		postMessage({ error: err.message });
	}
};
