// A village on a shore with ships off it, stepped by Tessera and drawn by three.js.
import * as THREE from "three";
import { createTessera } from "./host.mjs";
import { createView, LAMP } from "./three.mjs";

const SIZE = 129, STEP = 0.05;
const HULL = [];
for (const [z, top, keel] of [[-0.5, 0.78, 0.34], [0, 1, 0.55], [0.35, 0.7, 0.3], [0.5, 0.08, 0.04]])
  for (const [y, wide] of [[-0.5, keel], [0.5, top]]) for (const side of [-1, 1]) HULL.push([side * 2.7 * wide, y * 3.6, z * 19]);

function build(world) {
  const ground = [];
  for (let z = 0; z < SIZE; ++z) for (let x = 0; x < SIZE; ++x) ground.push(Math.min(4, (z - 58) * 0.16) + (z < 58 ? -1.5 : 0) + 0.3 * Math.sin(x * 0.13));
  world.call("channel", { name: "terrain.height", values: ground });
  world.call("terrain.paint");
  world.call("hydro.fill", { x: 5, z: 5, level: 0 });
  world.call("hydro.edge", { side: "north", kind: "sea", level: 0 });
  world.call("hydro.swell", { height: 1, period: 6, direction: 1.57 });
  world.call("weather.set", { wind_speed: 7, wind_dir: 1.2 });
  for (const [type, x, z] of [["house", 40, 96], ["house", 62, 100], ["house", 86, 96]]) world.call("settlement.place", { type, x, z });
  world.call("flora.scatter", { path: [[8, 104], [120, 104], [120, 122], [8, 122]], kind: "oak", density: 4 });
  for (const x of [40, 84]) world.call("physics.add", { shape: "convex", points: HULL, keel: 60, ballast: 1.2, streamline: 0.9, position: [x, -0.4, 28], velocity: [0, 0, 2], lamps: [{ name: "bow", at: [0, 3.4, 8], lit: "dusk" }, { name: "stern", at: [0, 3.8, -8], lit: "dusk" }] });
}

const world = (await createTessera()).open("world", { size: SIZE, seed: 4 });
build(world);

const renderer = new THREE.WebGLRenderer({ antialias: true, preserveDrawingBuffer: true });
const scene = new THREE.Scene(), camera = new THREE.PerspectiveCamera(37, 1, 0.5, 1000);
scene.background = new THREE.Color(0xbfd4e6);
scene.add(new THREE.HemisphereLight(0xdfefff, 0x8a8070, 2));
const sun = new THREE.DirectionalLight(0xfff2dd, 2.5);
sun.position.set(-60, 90, -40);
scene.add(sun);
document.body.append(renderer.domElement);

const view = createView(THREE, world, {
  material: ({ material: [roughness, metalness], double_sided, glows }) => glows
    ? new THREE.MeshBasicMaterial({ vertexColors: true })
    : new THREE.MeshStandardMaterial({ vertexColors: true, roughness, metalness, side: double_sided ? THREE.DoubleSide : THREE.FrontSide }),
});
scene.add(view.group);
view.update();

// The nearest of the lamps as lights of three.js.
const lights = Array.from({ length: 8 }, () => new THREE.PointLight(0, 0, 0, 2));
scene.add(...lights);
function shine() {
  const all = [];
  for (let i = 0; i < view.lamps.length; i += LAMP) if (view.lamps[i + 11] > 0) all.push(view.lamps.subarray(i, i + LAMP));
  const off = ([x, y, z]) => camera.position.distanceToSquared({ x, y, z });
  all.sort((a, b) => off(a) - off(b));
  lights.forEach((light, i) => {
    const l = all[i];
    light.intensity = l ? l[11] : 0;
    if (l) light.position.set(l[0], l[1], l[2]), light.color.setRGB(l[3], l[4], l[5]), light.distance = l[12];
  });
}

function look({ yaw = 20, pitch = 16, distance = 130, target = [64, 2, 64] } = {}) {
  const a = yaw * Math.PI / 180, b = pitch * Math.PI / 180, [x, y, z] = target;
  camera.position.set(x + distance * Math.cos(b) * Math.sin(a), y + distance * Math.sin(b), z + distance * Math.cos(b) * Math.cos(a));
  camera.lookAt(x, y, z);
}
look();

function fit() {
  camera.aspect = innerWidth / innerHeight, camera.updateProjectionMatrix();
  renderer.setSize(innerWidth, innerHeight);
}
addEventListener("resize", fit), fit();

let last = performance.now(), rest = 0;
const clock = { running: true };
renderer.setAnimationLoop(now => {
  if (clock.running) {
    for (rest = Math.min(rest + (now - last) / 1000, 2 * STEP); rest >= STEP; rest -= STEP) world.tick(STEP), view.update({ engines: ["hydro", "physics", "weather", "flora"] });
    view.blend(rest / STEP);
  }
  last = now;
  shine();
  renderer.render(scene, camera);
});
Object.assign(globalThis, { tessera: { world, view, look, clock, renderer, scene, camera } });
