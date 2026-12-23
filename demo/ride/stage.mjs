// What the engines are asked to make. Everything seen comes from these calls:
// the host draws what they return and adds nothing of its own to the world.
export const SIZE = 385, LANE = 290, DT = 1 / 60;
export const PACES = { 1: 1.8, 2: 4.5, 3: 9.5 };  // m/s: the engine picks walk, trot or gallop

const WEATHER = { cloud: 0.82, wind_speed: 4, wind_dir: Math.PI, hour: 11, day_of_year: 196, rain: 0, humidity: 0.55, fog: 0.12 };

export function build(w, say = () => {}) {
  const path = (x0, x1, z0, z1) => [[x0, z0], [x1, z0], [x1, z1], [x0, z1]];
  say("地形");
  w.call("terrain.generate", { preset: "plains", amplitude: 0.8, scale: 90, erode: 0, paint: true });
  w.call("terrain.region", { tool: "level", target: 0, circle: { x: 190, z: LANE, r: 190 }, radius: 40, soft: 1 });
  w.call("terrain.brush", { tool: "sand", x: 190, z: LANE, radius: 230, soft: 0.5, amount: 0.2 });
  w.call("terrain.route", { tool: "sand", path: [[20, LANE - 16], [120, LANE - 13], [220, LANE - 18], [360, LANE - 14]], radius: 1.5, soft: 0.7 });
  say("岩脊");
  w.call("stone.bedding", { dip: 52, toward: 0 });
  // A far range, long enough to stay in sight for the whole run.
  const ridge = (path, height, width, teeth, bed, seed) => w.call("stone.hogback", { path, height, width, teeth, bed, seed });
  ridge([[66, 78], [98, 68], [128, 76]], 12, 19, 3.2, 6, 9);
  ridge([[118, 72], [150, 62], [182, 66], [214, 74]], 17, 24, 3.8, 6, 11);
  ridge([[150, 56], [166, 53]], 30, 17, 2.4, 4, 5);
  ridge([[210, 66], [240, 58], [262, 70]], 13, 18, 3.4, 5, 17);
  ridge([[252, 80], [286, 66], [322, 76]], 18, 23, 3.6, 6, 23);
  ridge([[286, 62], [298, 60]], 27, 15, 2.2, 4, 31);
  for (let x = 70; x <= 320; x += 25) w.call("terrain.brush", { tool: "rock", x, z: 68, radius: 34, soft: 0.35, amount: 0.8 });
  w.call("stone.scatter", { path: [[80, 86], [320, 86], [320, 108], [80, 108]], count: 320, rock: "limestone", size: [0.6, 3.2] });
  say("草地");
  w.call("weather.set", WEATHER);
  w.call("flora.look", { kind: "grass", plant: { preset: "grass", params: { height: 0.34, blade_width: 0.09, blades: 30, spread: 0.95 }, colors: { leaves: 0xbfb862 } } });
  w.call("flora.look", { kind: "bloom", plant: { preset: "bloom", params: { height: 0.4, flower_size: 0.3, flowers: 9 }, colors: { flowers: 0xf4f2e6, leaves: 0x8e9a4c } } });
  w.call("flora.detail", { level: 0.15 });
  for (let k = 0; k < 16; ++k)
    w.call("flora.scatter", { circle: { x: 72 + 17 * k, z: LANE + [2, 6, -5, 4][k % 4], r: 2.4 }, kind: "bloom", density: 10, sward: 0.3, cluster: 2, seed: 40 + k, avoid_cover: false });
  for (let k = 0; k < 14; ++k)
    w.call("flora.plant", { points: [[66 + 21 * k + (k * 7) % 9, LANE + [7, -5, 8.5, -7, 6][k % 5]]], kind: "bush", size: 0.8 + 0.18 * (k % 3) });
  w.call("flora.scatter", { path: path(56, 344, LANE - 11, LANE + 10), kind: "grass", density: 10, sward: 0.34, cluster: 2, seed: 0, avoid_cover: false });
  w.call("flora.scatter", { path: path(56, 344, LANE - 45, LANE - 20), kind: "grass", density: 10, sward: 0.9, cluster: 3, seed: 1, avoid_cover: false });
  say("马与骑手");
  const coat = { base: 0x6e3a1f, belly: 0x74452a, legs: 0x1c1411, accent: 0x120d0b, face: 0x5f301a };
  w.call("fauna.ride", {
    path: [[84, LANE], [316, LANE]], speed: PACES[3], at: 16, loop: true,
    horse: { preset: "horse", colors: coat },
    rider: { preset: "man", params: { hair_length: 0.34, hair: 0.6 }, colors: { shirt: 0x2d3f66, trousers: 0x3b3844, shoes: 0x3a2e24, hair: 0x2a1c12 } },
    cloth: 0xa8281e,
  });
}

// The sky as the engine renders it, seen with the same lens as the demo's
// camera, from a second world that holds nothing but the weather.
export function sky(T, camera, width, height) {
  const w = T.open("world");
  w.call("terrain.reset", { size: 65 });
  w.call("weather.set", WEATHER);
  const shot = w.call("render.image", {
    width, height, yaw: 0, pitch: camera.pitch, distance: camera.distance, fov: camera.fov,
    target: [32, camera.aim, 32], supersample: 1, shadows: 0, fog: 0.0015, encode: "base64",
  });
  w.close?.();
  return shot;
}
