import assert from "node:assert/strict";
import { pathToFileURL } from "node:url";

const { createTessera } = await import(pathToFileURL(process.argv[2]));
const api = await createTessera();
assert.throws(() => api.open("world", { device: "gpu" }), /gpu requested/);
const world = api.open("world", { size: 33 });
try {
  assert.equal(world.call("devices").in_use, "cpu");
  assert.throws(() => world.call("world.load_engine", {path: "external.so"}), /WebAssembly/);
  world.call("physics.add", { position: [16, 4, 16] });
  assert(world.tick(0.05));
  const opts  = { out: "/map", formats: ["package"], incremental: true };
  const first = world.call("export", opts);
  assert.deepEqual(first.skipped, []);
  assert.equal(world.call("export", opts).skipped.length, first.files.length);
  const saved = world.call("save");
  world.call("physics.reset");
  world.call("load", { data: saved });
  assert.equal(world.call("physics.stats").total, 1);
  assert(world.call("export", { formats: ["obj"] }).files.some(f => f.path === "scene.obj"));
} finally {
  world.close();
}
assert.throws(() => world.tick(0.05), /closed/);
