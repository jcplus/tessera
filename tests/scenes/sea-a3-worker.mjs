import { createTessera } from "../../build/wasm/host.mjs";

const waterDepth = 14;
const size       = 193;
const dt         = .05;
const warmup     = 200;
const samples    = 240;

async function measure() {
	const engine = await createTessera();
	const w = engine.open("world", { size, seed: 1, device: "cpu" });
	try {
		w.call("channel", { name: "terrain.height", fill: -waterDepth });
		w.call("planet.configure", { ocean_current: [0, 0], tide: 0 });
		w.call("hydro.fill", { x: 5, z: 5, level: 0 });
		w.call("hydro.edge", { side: "all", kind: "sea", level: 0 });
		w.call("weather.set", { hour: 23, rain: 1, cloud: .9, humidity: .95, wind_speed: 14, wind_dir: Math.PI / 2, time_scale: 1 });
		w.call("hydro.swell", { height: 3.4, period: 7, direction: Math.PI / 2 });
		const hull = [];
		for (const y of [-1.3, 1.3])
			for (const [z, wide] of [[-10, .75], [0, 1], [6, .8], [10, .05]])
				for (const side of [-1, 1])
					hull.push([side * 2.75 * wide * (y < 0 ? .55 : 1), y, z]);
		for (let i = 0; i < 7; i++) {
			w.call("physics.add", {
				shape: "convex", points: hull, position: [24 + 36 * (i % 4), -.2, 40 + 50 * Math.floor(i / 4)],
				keel: 60, streamline: .8, ballast: 1.2, sail: { area: 60 }, rudder: { area: 8 },
				lamps: [{ name: "stern", at: [0, 2.5, -8], color: [1, .75, .45], cast: 6, reach: 12 }],
			});
		}
		for (let i = 0; i < warmup; i++)
			w.tick(dt);
		const tickMs = [];
		const counts = [];
		const countShips = () => w.call("record", { name: "physics.bodies" }).value.length;
		counts.push(countShips());
		for (let i = 0; i < samples; i++) {
			const t = performance.now();
			w.tick(dt);
			tickMs.push(performance.now() - t);
		}
		counts.push(countShips());
		const { hour, rain, wind_speed, snowing } = w.call("weather.state");
		postMessage({ size, waterDepth, dt, warmup, counts, hour, rain, wind_speed, snowing, tickMs });
	} finally {
		w.close();
	}
}

measure().catch(error => postMessage({ error: error.message }));
