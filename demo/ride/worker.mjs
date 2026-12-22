import { createTessera } from "../../build/wasm/host.mjs";
import { build, sky, DT, PACES } from "./stage.mjs";

const say = text => postMessage({ say: text });
const T = await createTessera();
const w = T.open("world", { size: 385, seed: 11 });
const CAMERA = { pitch: 5.5, distance: 17, fov: 36, aim: 2.1 };

build(w, say);
w.tick(DT);

const list = (name, part) => w.view(name, part)?.values.slice() ?? null;
function still(engines) {
  const { meshes } = w.call("present", { engines });
  return meshes.map(m => ({
    name: m.name, engine: m.engine, count: m.instances ?? null,
    positions: list(m.name, "positions"), normals: list(m.name, "normals"), colors: list(m.name, "colors"),
    indices: list(m.name, "indices"), instances: m.instances === undefined ? null : list(m.name, "instances"),
  }));
}
say("生成画面数据");
const scenery = still(["terrain", "stone", "flora"]);
say("渲染天空");
const shot = sky(T, CAMERA, 450, 800);
const light = w.call("weather.state").light;
postMessage({ start: { camera: CAMERA, light, sky: shot, scenery } });

let paused = false, busy = 0;
onmessage = e => {
  if (e.data.pace) w.call("fauna.pace", { speed: PACES[e.data.pace] });
  if ("pause" in e.data) paused = e.data.pause;
  if (e.data.drawn) busy = 0;
};

// Things that move: the mount and its rider, what streams from them, the dust.
function frame(ms) {
  const { meshes } = w.call("present", { engines: ["fauna"] });
  // The list still names what was shown before; only the riders' engine moves.
  const moving = meshes.filter(m => m.engine === "fauna").map(m => m.instances === undefined
    ? { name: m.name, positions: list(m.name, "positions"), normals: list(m.name, "normals"), colors: list(m.name, "colors"), indices: list(m.name, "indices") }
    : { name: m.name, instances: list(m.name, "instances"), positions: list(m.name, "posed"), normals: list(m.name, "posed_normals"), colors: list(m.name, "colors"), indices: list(m.name, "indices") });
  const rider = w.call("record", { name: "fauna.riders" });
  return { moving, rider: (rider.value ?? rider)[0], dust: list("fauna.dust"), ms };
}

let last = performance.now(), owed = 0, mean = 0;
function step() {
  const now = performance.now();
  owed = Math.min(owed + (now - last) / 1000, 4 * DT);
  last = now;
  // As many steps of the world as time has passed, then one picture of it.
  if (!paused && !busy && owed >= DT) {
    const t0 = performance.now();
    let n = 0;
    while (owed >= DT) w.tick(DT), owed -= DT, ++n;
    const f = frame(0);
    mean += ((performance.now() - t0) - mean) * 0.05;
    f.ms = mean, f.steps = n, busy = 1;
    postMessage({ frame: f });
  }
  setTimeout(step, 4);
}
step();
