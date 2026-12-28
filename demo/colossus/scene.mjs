// What the engines are asked to make, all of it in metres. She is 1.32 m tall.
// All of it lies under the ground: one storey of hundreds, 330 m from its floor
// to the slab above, with walls to 290 m, grubs up to 104 m, floating bells up
// to 110 m across and shafts that go on through the storeys over and under it.
// Whatever is built into the place is a pinned body of the physics engine; what
// hangs or floats is carried by its ropes and forces. Grubs and bells are
// living forms of the fauna engine.
export const N = 257, DT = 1 / 15;
// The storey: under side of the slab over it, its thickness, and the way light
// comes down the shafts from the lamps of the storeys above.
export const ROOF = 330, SLAB = 42, LIGHT = [-0.12, 0.985, 0.09];
// How the air volume is laid that knows how open each place is.
export const ROOM = { from: [66, -10, 90], size: [132, 320, 164], cells: [44, 62, 54] };
export const START = [129, 240], DECK_EDGE = 92;
// The observation relay is on the floor beside the existing tour route.
export const RELAY = { x: 131.5, y: 0.65, z: 108, reach: 3, reachY: 1.5 };
const LOW = -395, WALL = 270, HALL = 170, BRIDGE = 21;
// The bend of the walkway: a share of its way 0..1 and metres outwards of its middle line.
const SPANS = 6, MIDDLE = [128, 256], RADIUS_OF_BEND = 62, FROM = -2.09, TO = -0.9;
const at = (a, r) => [MIDDLE[0] + r * Math.cos(a), MIDDLE[1] + r * Math.sin(a)];
const bend = share => at(FROM + (TO - FROM) * share, RADIUS_OF_BEND);

// Outlines for convex bodies.
const ring = (r, y, n, squash = 1) => Array.from({ length: n }, (_, i) => [r * Math.cos(i / n * Math.PI * 2), y, r * squash * Math.sin(i / n * Math.PI * 2)]);
const drum = (r, h, n = 24, top = r) => [...ring(r, -h / 2, n), ...ring(top, h / 2, n)];
// What a grub takes up, along z, a little less than its folds reach.
function sack(l, girth, rows, around) {
  const points = [], r = l * girth * 0.45;
  for (let j = 0; j < rows; ++j) {
    const t = Math.cos(j / (rows - 1) * Math.PI), a = r * Math.pow(Math.max(0.03, 1 - Math.abs(t) ** 2.5), 0.52);
    for (let i = 0; i < around; ++i) points.push([a * Math.cos(i / around * Math.PI * 2), a * 0.93 * Math.sin(i / around * Math.PI * 2), t * l * 0.48]);
  }
  return points;
}
const turn = yaw => [0, Math.sin(yaw / 2), 0, Math.cos(yaw / 2)];

// What each surface has gone through: its texture, what is under its skin, and
// for how long it has stood in what air. Damp, shut in, hardly any light.
export const YEARS = [
  ["concrete", "aggregate", { material: "concrete", size: 44, cells: 512, tall: 330, damp: 0.68, open: 0.06, dust: 0.6, years: 200, steps: 100, seed: 4 }],
  ["floor", "aggregate", { material: "concrete", face: "floor", size: 30, cells: 512, load: 60, damp: 0.7, open: 0.05, dust: 0.4, years: 220, steps: 110, seed: 9 }],
  ["steel", "rust", { material: "steel", size: 9, cells: 512, damp: 0.72, open: 0.06, dust: 0.6, years: 110, steps: 110, seed: 2 }],
];

export function build(w, say = () => {}) {
  w.call("world.reset", { size: N, seed: 5 });
  say("地面");
  // Whatever stands on the ground without a hollow under it is land: courts,
  // walls and their ledges, the towers in the depth. [x0, z0, x1, z1, top,
  // metres that the west, east, north and south sides lean back].
  const masses = [
    [100, 214, 123, 252, 30], [135, 214, 160, 252, 30], [123, 246, 135, 252, 30],
    [70, 158, 92, 214, 36], [70, 158, 85, 214, 74, 0, 5], [173, 158, 194, 214, 30], [179, 158, 194, 214, 290, 6],
    [70, 214, 100, 252, 58], [160, 214, 194, 252, 210],
    [70, 146, 120, 160, WALL, 0, 0, 0, 10], [140, 146, 194, 160, WALL, 0, 0, 0, 11], [121, 146, 123, 156, 44], [137, 146, 139, 156, 44],
    [151, 158, 157, 166, 190, 1, 1, 0, 5], [98, 158, 103, 165, 140, 1, 1, 0, 4],
    [70, 118, 112, 147, HALL], [148, 118, 194, 147, HALL], [70, 112, 120, 119, HALL], [140, 112, 194, 119, HALL], [121, 112, 123, 119, 44], [137, 112, 139, 119, 44],
    // A parapet along the drop, with one length missing.
    [67, 93, 138, 94, 1], [146, 93, 197, 94, 1],
    [72, 98, 98, 111, 12],
    [73, 98, 76, 101, 34], [73, 108, 76, 111, 34], [81, 98, 83, 101, 34], [82, 107, 85, 110, 34], [94, 98, 97, 101, 34], [94, 108, 97, 111, 34], [86, 99, 88, 101, 34],
  ];
  // Piers under the walkway that bends across the court.
  for (let i = 0; i <= SPANS; i += 2) { const [x, z] = bend(i / SPANS).map(Math.round); masses.push([x - 2, z - 3, x + 2, z + 3, BRIDGE]); }
  const heights = [];
  for (let z = 0; z < N; ++z) for (let x = 0; x < N; ++x) {
    let y = LOW;
    if (x >= 66 && x <= 198 && z >= DECK_EDGE && z <= 254) {
      // The open floor has settled unevenly: hollows of a few centimetres hold water.
      const open = (x0, z0, x1, z1) => Math.max(0, Math.min(1, Math.min(x - x0, x1 - x, z - z0, z1 - z) / 5));
      const sag = 0.05 * Math.sin(x * 0.31 + 1) * Math.cos(z * 0.27) + 0.05 * Math.sin(x * 0.13 - z * 0.19) - 0.06;
      y = sag * Math.max(open(104, 164, 162, 192), open(104, 199, 160, 213), open(123, 212, 135, 246), open(123, 119, 136.5, 138), open(102, 95, 188, 111));
      for (const [x0, z0, x1, z1, top, west = 0, east = 0, north = 0, south = 0] of masses) {
        const lean = (d, by) => by ? Math.max(0, Math.min(1, d / by)) : d >= 0 ? 1 : 0;
        const up = Math.min(lean(x - x0 + 0.01, west), lean(x1 - x + 0.01, east), lean(z - z0 + 0.01, north), lean(z1 - z + 0.01, south));
        if (up > 0) y = Math.max(y, top * up);
      }
    }
    heights.push(y);
  }
  w.call("terrain.reset", { size: N, min: -400, max: 400 });
  w.call("terrain.set", { heights });
  w.call("weather.set", { hour: 10.2, day_of_year: 100, cloud: 0.62, fog: 0.3, rain: 0, wind_speed: 1.2, wind_dir: 0.35, humidity: 0.9 });

  say("巨构");
  const bodies = [], roles = [], pinned = true;
  const add = (role, body) => { bodies.push({ material: role === "steel" || role === "rust" ? "metal" : "stone", ...body }); return roles.push(role) - 1; };
  // A box by its least corner on the ground plan, its foot and its size.
  const box = (role, x0, z0, x1, z1, y, h, more = {}) => add(role, { size: [x1 - x0, h, z1 - z0], position: [(x0 + x1) / 2, y + h / 2, (z0 + z1) / 2], pinned, ...more });
  const hull = (role, points, position, more = {}) => add(role, { shape: "convex", points, position, ...more });
  const lamp = (x, y, z, cast, reach, color, size = [0.5, 0.18], up = 0.5, more = {}) => add("lamp", { material: "metal", size: [0.5, 0.25, 0.5], position: [x, y + 0.14, z], pinned, lamps: [{ name: "a", at: [0, up, 0], color, bright: 5, cast, reach, size }], ...more });
  const BEAM = 292, cold = [0.86, 0.95, 1], warm = [1, 0.8, 0.5];

  // Over the passage she comes out of, and over the opening to the hall.
  box("concrete", 100, 214.6, 160, 252, 30, 50);
  box("concrete", 119, 146.6, 141, 153.4, 44, WALL - 44);
  // A viaduct that bends across the court on those piers.
  for (let i = 0; i < SPANS; ++i) {
    // The first and the last length run on past their pier to the walls.
    const a0 = i ? FROM + (TO - FROM) * i / SPANS : FROM - 0.03, a1 = i < SPANS - 1 ? FROM + (TO - FROM) * (i + 1) / SPANS : TO + 0.03;
    const straight = (r, wide, y, high, role) => {
      const [p, q] = [at(a0, r + wide / 2), at(a1, r + wide / 2)], c = at((a0 + a1) / 2, r * Math.cos((a1 - a0) / 2));
      add(role, { size: [wide, high, Math.hypot(q[0] - p[0], q[1] - p[1])], position: [c[0], y + high / 2, c[1]], rotation: turn(-(a0 + a1) / 2), pinned });
    };
    straight(RADIUS_OF_BEND, 8, BRIDGE, 3.4, "concrete");
    // A railing as high as her head: the measure of all the rest.
    for (const r of [-3.8, 3.8]) straight(RADIUS_OF_BEND + r, 0.1, BRIDGE + 4.4, 0.1, "steel"), straight(RADIUS_OF_BEND + r, 0.06, BRIDGE + 3.9, 0.06, "steel");
    straight(RADIUS_OF_BEND + 4.6, 0.9, BRIDGE + 1.7, 0.9, "rust"), straight(RADIUS_OF_BEND + 4.4, 0.5, BRIDGE + 0.6, 0.5, "rust");
  }
  // Two beams from wall to wall high over the court, and a mast of a crane between them.
  for (const [z, y, h] of [[201, 156, 10], [176, 240, 11]]) box("concrete", 74, z - 4, 182, z + 4, y, h), box("rust", 74, z + 4, 182, z + 5.2, y + 2, 1.2), box("concrete", 73, z - 5, 82, z + 5, 70, y - 70), box("concrete", 170, z - 5, 181, z + 5, 28, y - 28);

  // Pipes that stand along the walls, in rows and as single risers.
  const riser = (x, z, r, h, role = "rust", y = 0) => hull(role, drum(r, h, 18), [x, y + h / 2, z], { pinned });
  for (const [x, z, r, h] of [[171, 211, 1.3, 29], [171, 207.6, 1.3, 29], [171, 204.2, 1.3, 29], [94, 188, 1.5, 35], [93.4, 184.5, 0.7, 35], [93.6, 172, 1.1, 35], [171.2, 184, 1.4, 29], [109, 163, 1.6, 64], [157.8, 162, 1.7, 82]]) riser(x, z, r, h);
  // At the foot of the walls, by her own measure: doors, switch boxes, a step.
  for (const [x, z, sx, sy, sz] of [[92.3, 178, 0.7, 2.1, 1], [92.4, 191, 0.9, 1.6, 1.4], [115, 160.4, 1, 2.1, 0.7], [118.6, 160.5, 1.2, 1.5, 0.8], [172.7, 196, 0.7, 2.1, 1], [147, 160.4, 1.4, 1, 1]])
    add("rust", { size: [sx, sy, sz], position: [x, sy / 2, z], pinned });

  // The hall of silos.
  for (const [x, z, r] of [[117.2, 140, 4.4], [142.8, 137, 4.4], [117, 126.5, 4], [142.9, 125.5, 4]]) hull("rusted", drum(r, HALL, 28), [x, HALL / 2, z], { pinned });
  for (const [x, z, h] of [[122.6, 137.2, 90], [121.4, 132.4, 130], [138.2, 131.4, 150], [122, 121.4, 110], [138, 120.8, 140]]) riser(x, z, 0.55, h);
  // Catwalks across it, one over the other, with rails.
  for (const y of [28, 62, 104]) {
    box("steel", 112, 127.6, 148, 130.8, y, 0.4);
    for (const z of [127.7, 130.6]) box("steel", 112, z, 148, z + 0.08, y + 1.3, 0.08), box("steel", 112, z, 148, z + 0.06, y + 0.85, 0.06);
  }
  for (const [x, y] of [[124.5, 28.4], [135.5, 28.4], [130, 62.4], [127, 104.4]]) lamp(x, y, 129.2, 60, 70, cold, [0.6, 0.2]);
  box("steel", 132.6, 242.6, 133.1, 243.1, 0, 2.6);
  lamp(132.85, 2.6, 242.85, 12, 24, cold, [0.35, 0.15]);
  lamp(115, 2.2, 160.6, 6, 16, warm, [0.3, 0.2]);
	lamp(RELAY.x, 0.9, RELAY.z, 6, 12, [0.45, 1, 0.79], [0.24, 0.24], 0.24);
	box("steel", RELAY.x - 0.15, RELAY.z - 0.15, RELAY.x + 0.15, RELAY.z + 0.15, -0.18, 1.08);
  box("dark", 119, 112.4, 141, 118.4, 44, HALL - 44);
  // Its roof: two lengths that leave a slit between them.
  box("dark", 107, 112, 153, 128, HALL, 8), box("dark", 107, 134, 153, 147, HALL, 8);

  // The open deck at the edge of the drop, and the block that stands on it.
  const [bx, bz] = [85, 104];
  box("concrete", bx - 14.5, bz - 6.2, bx - 2, bz + 6.7, 34, 120), box("concrete", bx + 0.6, bz - 6.2, bx + 14.5, bz + 6.7, 34, 96);
  riser(bx - 0.7, bz - 7.7, 1.6, 150, "rust");
  for (const [y, l] of [[48, 9], [74, 6], [101, 11]]) box("steel", bx + 14.5, bz - 3, bx + 14.5 + l, bz + 3, y, 0.4), box("steel", bx + 14.5, bz - 3, bx + 14.5 + l, bz - 2.92, y + 1.3, 0.08);
  for (const x of [100.8, 104.4]) riser(x, 108.4, 1.5, 11);
  // Over the drop: towers that stand in the haze from far below, a beam from
  // pier to pier across all of the view, and what is behind them.
  for (const [x, z, sx, sz, top] of [[-150, -34, 74, 60, 262], [406, -34, 74, 60, 262], [262, -214, 40, 40, 330], [52, -222, 50, 40, 460], [158, -520, 96, 70, 700], [-170, -430, 120, 80, 560], [420, -470, 130, 90, 860], [300, -720, 90, 90, 900], [-20, -760, 150, 60, 640]])
    box(top > 600 ? "dark" : "concrete", x - sx / 2, z - sz / 2, x + sx / 2, z + sz / 2, Math.max(-390, top - 990), Math.min(990, 390 + top));
  box("concrete", -190, -48, 446, -20, BEAM, 26), box("rust", -190, -20, 446, -17, BEAM + 6, 3);
  for (const [x, y, z, s] of [[262, 331, -214, 3], [52, 461, -222, 4], [158, 701, -520, 6], [420, 861, -470, 7], [128, BEAM - 1, -34, 2], [230, BEAM - 1, -34, 2], [20, BEAM - 1, -34, 2]]) lamp(x, y, z, 0, 0, [1, 0.5, 0.34], [s, s], s);
  box("rusted", 262 - 60, -196, 262 + 160, -188, 150, 14);
  // Nobody gets as far as the rest: it is drawn, and takes no part in what moves.
  const scenery = [];
  storeys((role, x0, z0, x1, z1, y, h) => scenery.push({ role, size: [x1 - x0, h, z1 - z0], position: [(x0 + x1) / 2, y + h / 2, (z0 + z1) / 2] }));

  say("茧");
  // Each is a body of the size of the grub that lives in it, along z: its head
  // ahead, its back up. [length, thickness, folds, bend to its side, bend to its belly]
  const grubs = [];
  // Their flesh gives under its own weight; floor: metres from the middle down to what one lies on.
  const grub = (at, [l, girth = 0.4, folds = 13, curl = 0.4, arch = 0.2], more = {}, vigor = 0.7, hold = "middle", rest = "hangs", floor = 0) =>
    grubs.push({ rest, floor, firm: 2400 * l * girth / 0.5, i: hull("grub", l > 4 ? sack(l, girth, 10, 14) : sack(l, girth, 7, 8), at, more), length: l, vigor, hold, body: { preset: "giant_grub", params: { length: l, girth, folds, curl, arch: arch + grubs.length * 1e-4 } } });  // each a shape of its own
  // Head down or up on a wall that looks this way, turned by `lean` on it.
  const spin = (a, b) => [a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0], a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]];
  const about = ([x, y, z], a) => [x * Math.sin(a / 2), y * Math.sin(a / 2), z * Math.sin(a / 2), Math.cos(a / 2)];
  const upright = about([1, 0, 0], -Math.PI / 2);  // its head up, its back to -z... turned about by the wall
  const onto = (way, lean, tilt = 0) => spin(turn(way), spin(about([1, 0, 0], -tilt), spin(about([0, 0, 1], lean), spin(turn(Math.PI), upright))));
  // The wall across the court leans back: where its face is at a height.
  const face = (x, y) => 160.02 - (x < 130 ? 10 : 11) * y / WALL;
  for (const [x, y, lean, ...shape] of [[160, 72, 0.3, 54, 0.4, 13, 0.6], [102, 96, -0.55, 62, 0.38, 14, -0.6], [165, 160, 2.8, 68, 0.4, 14, 0.4], [108, 196, 0.45, 72, 0.38, 15, -0.5], [156, 246, 1.1, 76, 0.4, 14, 0.45]])
    grub([x, y, face(x, y) + shape[0] * shape[1] * 0.42], shape, { rotation: onto(0, lean, 0.038), pinned });
  grub([133, 122, 153.4 + 8.4], [48, 0.4, 12, -0.6], { rotation: onto(0, 2.5), pinned });
  grub([94, 60, 184], [52, 0.38, 14, 0.5], { rotation: onto(Math.PI / 2, 1.1), pinned }), grub([169, 222, 196], [60, 0.4, 13, -0.5], { rotation: onto(-Math.PI / 2, -0.4), pinned });
  // On the ground and on the ledges.
  grub([155, 9.2, 183], [50, 0.42, 13, 0.22, 0.05], { rotation: turn(0.6), pinned }, 0.5, "middle", "floor", 9.2);
  grub([118, 86.1, 228], [34, 0.4, 13, 0.3, 0.05], { rotation: turn(1.3), pinned }, 0.7, "middle", "floor", 6.1), grub([147, 85.4, 232], [30, 0.4, 12, -0.3, 0.05], { rotation: turn(0.4), pinned }, 0.7, "middle", "floor", 5.4);
  // By her own measure: this season's brood on the floor.
  for (const [x, z, l, yaw] of [[126, 214, 1.1, 1.2], [132.2, 210, 1.5, 0.5], [131.4, 208.2, 0.9, 2], [118, 204, 1.2, 1.9], [150, 203, 1.4, 0.7], [152, 200.6, 1.9, 1.6], [113, 187, 1.1, 0.3], [136, 186, 0.9, 1], [98, 184, 2.2, 2.2], [161, 184, 2.6, 0.4], [106, 172, 1.6, 1.4], [133.5, 156, 1.2, 0.9]])
    grub([x, l * 0.21, z], [l, 0.42, 9 + Math.round(x + z) % 3, 0.3, 0.1], { rotation: turn(yaw) }, 0.7, "middle", null, l * 0.21);
  // What hangs: its head up, by a rope from a beam to its head.
  const hung = [];
  const hang = (x, y, z, above, [l, ...shape], way, radius) => {
    grub([x, y, z], [l, ...shape], { rotation: spin(turn(way), upright), velocity: [l * 0.012, 0, l * 0.008], material: "wood" }, 0.85, "head");
    hung.push({ i: bodies.length - 1, anchor: [x, y + l * 0.47, z], anchor_b: [x, above, z], length: above - y - l * 0.47, radius });
  };
  hang(112, 84, 201, 156, [62, 0.4, 13, 0.35, 0.3], 0.4, 0.5), hang(137, 63, 201, 156, [52, 0.4, 12, -0.3, 0.35], 2.2, 0.45), hang(162, 106, 201, 156, [64, 0.38, 14, 0.3, 0.4], 1.1, 0.5);
  hang(136, 160, 176, 240, [70, 0.38, 14, 0.4, 0.2], 3, 0.55);
  hang(127, 17.6, 129.2, 28, [18, 0.38, 12, 0.3, 0.2], 0.7, 0.14), hang(133.4, 43, 129.2, 62, [26, 0.38, 13, -0.3, 0.2], 2.6, 0.2), hang(127.4, 82, 129.2, 104, [30, 0.38, 13, 0.3, 0.2], 4, 0.22);
  hang(152, 190, -34, BEAM, [100, 0.38, 15, 0.35, 0.3], 0.3, 0.9), hang(94, 214, -34, BEAM, [72, 0.4, 13, -0.4, 0.2], 1.7, 0.8), hang(214, 206, -34, BEAM, [84, 0.4, 14, 0.3, 0.35], 2.9, 0.8), hang(36, 176, -34, BEAM, [92, 0.38, 14, 0.4, 0.2], 4.2, 0.9), hang(286, 168, -34, BEAM, [104, 0.4, 15, -0.3, 0.3], 5.2, 0.9);

  // And some are slung by both ends between the walls: their middle hangs through.
  const sling = (x, y, z, above, [l, girth, ...shape], way, radius) => {
    const [ex, ez] = [Math.sin(way) * l * 0.46, Math.cos(way) * l * 0.46];
    grub([x, y, z], [l, girth, ...shape], { rotation: turn(way), material: "wood" }, 0.6, "middle", "ends");
    for (const s of [-1, 1]) hung.push({ i: bodies.length - 1, anchor: [x + s * ex, y + l * girth * 0.1, z + s * ez], anchor_b: [x + s * ex * 1.25, above, z + s * ez * 1.25], length: Math.hypot(ex * 0.25, ez * 0.25, above - y - l * girth * 0.1), radius });
  };
  sling(131, 34, 187, 240, [30, 0.36, 13, 0.05, -0.05], 1.35, 0.3), sling(110, 118, 176, 240, [46, 0.36, 14, 0.05, -0.05], 1.0, 0.42);
  sling(133.5, 7.4, 176.5, 156, [3.4, 0.34, 11, 0.05, -0.05], 1.2, 0.03);

  // Bolted to the walls: long mains on their brackets.
  const along = about([1, 0, 0], Math.PI / 2), across = [0, 0, Math.SQRT1_2, Math.SQRT1_2];
  for (const [x, y, r] of [[94, 22, 1.5], [93.4, 26, 0.8], [171.2, 19, 1.4], [171.8, 23, 0.8]]) {
    hull("rust", drum(r, 55, 18), [x, y, 186], { rotation: along, pinned });
    for (let z = 164; z <= 208; z += 11) x < 130 ? box("steel", 92, z - 0.3, x, z + 0.3, y - r - 0.5, 0.5) : box("steel", x, z - 0.3, 173, z + 0.3, y - r - 0.5, 0.5);
  }
  for (const [y, r] of [[52, 2.2], [57, 1.2], [128, 2.4]]) hull("rusted", drum(r, 34, 20), [103, y, face(104, y) + r + 0.2], { rotation: across, pinned });
  // Ledges with rails, a storey each, small against the wall they run along.
  for (const y of [44, 72, 116, 176, 224]) for (const [x0, x1] of [[72, 119.5], [140.5, 192]]) {
    const z = face(x0, y);
    box("concrete", x0, z - 0.5, x1, z + 1.5, y, 0.5), box("steel", x0, z + 1.4, x1, z + 1.48, y + 1.5, 0.08);
  }

  say("设备");
  fit(w, body => bodies.push({ material: "metal", ...body }) && roles.push("none"));

  say("放置");
  const ids = w.call("physics.add", { bodies }).bodies.map(b => b.id);
  // The floating bells, each as big as a house of many floors: a body that
  // carries each, as light as the air it holds up.
  const jellies = [[186, 66, 18, 36, 0.29], [157, 26, -222, 62, 0.26], [346, 44, -128, 48, 0.27], [214, 2, -390, 88, 0.25], [18, 34, -118, 44, 0.27]].map(([x, y, z, r, high]) => {
    const h = high * r * 2, points = [...ring(r * 0.94, 0, 20), ...ring(r * 0.72, h * 0.5, 20), ...ring(r * 0.35, h * 0.86, 14), [0, h, 0]];
    const b = w.call("physics.add", { shape: "convex", material: "wood", points, position: [x, y, z], lamps: [{ name: "heart", at: [0, 0, 0], color: [1, 0.80, 0.46], bright: 3, cast: r * 9, reach: 200, size: [0, 0] }] });
    ids.push(b.id), roles.push("jelly");
    return { id: b.id, mass: b.mass, home: w.call("record", { name: "physics.bodies" }).value.at(-1).position, r, h, high };
  });
  // The living forms on those bodies.
  const forms = [...grubs.map(g => ({ id: ids[g.i], length: g.length, vigor: g.vigor, hold: g.hold, pace: g.length > 10 ? 0.4 : 0.9, slime: g.length > 10 ? 0.54 : 0.62, body: g.body, firm: Math.round(g.firm), rest: g.rest, floor: g.floor })), ...jellies.map(j => ({ id: j.id, length: j.r * 2, vigor: 0.6, pace: 0.3, body: { preset: "bio_jellyfish", params: { width: j.r * 2, height: j.high } } }))];
  // What goes its own way: whales, gulls about the great one, and eggs in their
  // silk that hang from what is over them.
  const free = [];
  const goes = (body, length, more) => free.push({ length, vigor: 0.6, pace: 1, body, ...more });
  // Grown, as long as a carrier: round and round where the shaft opens over this
  // storey, above the beam and the slab, with one tower inside its ring. Lower
  // down there is no room for it to turn between the towers and what hangs.
  const GREAT = [[234, 417, -164], [208, 424, -63], [121, 432, 6], [6, 437, 16], [-92, 438, -36], [-136, 435, -131], [-110, 428, -233], [-22, 420, -302], [92, 415, -312], [190, 414, -259]];
  // It starts where it will be across the shaft, in sight, when she gets to the deck.
  goes({ preset: "bio_whale" }, 300, { way: GREAT, speed: 5.2, along: 0.33, pace: 0.55 });
  // Her young keep together out over the drop, one behind the other: all on one
  // way and at one speed, so that none ever meets another. The way keeps clear of
  // the beam, of what hangs from it, of the bells and of the great one.
  const YOUNG = [[8, 109, 33], [87, 113, 50], [185, 110, 45], [255, 99, 17], [269, 92, -35], [231, 90, -86], [156, 96, -109], [64, 97, -95], [-4, 98, -54], [-25, 101, -3]];
  goes({ preset: "bio_whale_young", params: { length: 110 } }, 110, { way: YOUNG, speed: 3.6, along: 0.62, pace: 0.6 });
  goes({ preset: "bio_whale_young", params: { length: 80, number: 9 } }, 80, { way: YOUNG, speed: 3.6, along: 0.3, pace: 0.65 });
  goes({ preset: "bio_whale_calf", params: { length: 50 } }, 50, { way: YOUNG, speed: 3.6, along: 0, pace: 0.7 });
  for (let i = 0; i < 14; ++i) { const a = i * 2.4, q = [18 * Math.sin(a), 46 + 9 * Math.cos(a * 1.7), 16 * Math.cos(a)]; goes({ preset: "gull", params: { span: 1.02 + i * 0.017 } }, 1.1, { clip: "fly", way: GREAT.map(([x, y, z], k) => [x + q[0] + 9 * Math.sin(k * 2.1 + a), y + q[1] + 6 * Math.sin(k * 1.7 + i), z + q[2] + 9 * Math.cos(k * 1.3 + a)]), speed: 9, along: (0.02 + i * 0.013) % 1 }); }
  const EGGS = [[121.4, 9.4, 226, 0.9, 5, 24], [137.5, 10.5, 222, 0.7, 4, 22], [116.5, 11, 209, 1.1, 6, 10], [139, 12.5, 196.6, 1, 5, 9], [148, 9, 172, 1.3, 6, 26], [112, 8, 168, 1.2, 5, 26], [125.2, 9.5, 155, 0.8, 6, 34], [134.4, 11, 152, 0.7, 4, 32], [123.8, 8.8, 140, 0.9, 5, 19], [135.2, 13, 134, 1, 6, 15], [126.6, 7.5, 117, 0.8, 5, 36], [133, 9, 115.4, 0.7, 4, 35], [106, 12.5, 107, 1.1, 5, 0], [150, 58, 205.8, 3.4, 7, 98], [114, 92, 205.8, 4.2, 8, 64], [140, 118, 180.2, 4.8, 7, 122]];
  for (const [i, [x, y, z, l, count, over]] of EGGS.entries()) goes({ preset: "silk_egg", params: { length: l, count, drop: l * 1.5 + (i % 3) * 0.3 + i * 0.011 } }, l * 4, { position: [x, y + l * 1.8, z], egg: true });
  for (const f of free) {
    const { length, egg, body, pace, vigor, ...more } = f;
    f.form = w.call("fauna.embody", { body, pace, vigor, ...more }).id, f.id = -f.form;
    if (!egg) continue;
    // The thread each bunch hangs by, and a little light that it throws on what is near.
    const l = body.params.length, over = EGGS[free.filter(o => o.egg).indexOf(f)][5];
    f.over = over;
    ids.push(w.call("physics.add", { size: [0.05, 0.05, 0.05], position: [more.position[0], more.position[1] - l * 2, more.position[2]], pinned: true, lamps: [{ name: "yolk", at: [0, 0, 0], color: [1, 0.46, 0.13], bright: 1, cast: 1.5 * l, reach: 9 * l + 4, size: [0, 0] }] }).id), roles.push("none");
  }
  // They live in this world too, so that what hangs on their skin goes with it.
  // The small ones that lie on the floor crawl about and roll over by themselves.
  forms.forEach((f, i) => {
    if (i >= grubs.length) return;
		say("生物", i, grubs.length, "巨茧");
    const loose = !bodies[grubs[i].i].pinned && f.rest === null;
    f.form = w.call("fauna.embody", { of: f.id, body: f.body, vigor: f.vigor, pace: f.pace, hold: f.hold, ...(loose ? { roam: 0.75, range: 3.5 } : {}) }).id, f.loose = loose;
  });
  say("绳索");
  const ROPE = 0x7d7058, ropes = [], rope = more => ropes.push(w.call("physics.rope", more));
  for (const { i, ...more } of hung) rope({ a: ids[i], color: ROPE, segments: 8, laid: 3, stiff: 0.2, ...more });
  for (const f of free) if (f.over) rope({ anchor: f.position, anchor_b: [f.position[0], f.position[1] + f.over, f.position[2]], length: f.over * 1.002, radius: 0.012 + f.length * 0.0016, segments: 6, laid: 2, color: 0xb9b5a6 });
  // Cables from wall to wall, and out to the beam over the drop.
  const cable = (from, to, slack, radius = 0.2, segments = 26) => rope({ anchor: from, anchor_b: to, length: Math.hypot(...from.map((v, k) => v - to[k])) * slack, radius, segments, laid: 6, color: 0x4a4740 });
  cable([116, 78, 214.5], [109, 150, face(109, 150)], 1.05), cable([121, 70, 214.5], [112, 118, face(112, 118)], 1.07), cable([144, 79, 214.5], [162, 176, face(162, 176)], 1.05);
  cable([88, 72, 182], [177, 88, 190], 1.05, 0.22, 32), cable([88, 70, 184], [177, 85, 192], 1.08, 0.16, 32);
  cable([99.6, 128, 101], [128, BEAM, -20], 1.05, 0.3, 32), cable([99.6, 120, 102], [240, BEAM, -20], 1.06, 0.3, 32), cable([112, 160, 112], [60, BEAM, -20], 1.05, 0.3, 32);
  // Ends that came loose.
  for (const [x, y, z, l, r] of [[122.3, HALL, 121.2, 96, 0.12], [137.2, HALL, 134.5, 120, 0.14], [126, 28, 127.6, 17, 0.06], [134.4, 28, 130.8, 22, 0.06], [112, 30, 214.4, 21, 0.08], [142, 100, face(142, 100) + 0.4, 60, 0.14], [128.6, 44, 146.4, 26, 0.07], [124, 156, 205.2, 118, 0.2], [150, 156, 197, 96, 0.18], [148, 240, 180.2, 150, 0.22]]) rope({ anchor: [x, y, z], length: l, radius: r, segments: 24, laid: 3, stiff: 0.15, color: ROPE });
  // Under the bells: many fine feelers from the rim, that hang in curves and
  // drift, and four broad frilled arms from the middle, wound at their ends.
  for (const j of jellies) {
    const [x, y, z] = j.home;
    // Hardly any weight and nothing that holds them straight: they go where the air goes.
    for (let i = 0; i < 26; ++i) {
      const a = (i + 0.3 * Math.sin(i * 5.1)) / 26 * Math.PI * 2, r = j.r * 0.955;
      rope({ a: j.id, anchor: [x + r * Math.cos(a), y - 0.02 * j.r, z + r * Math.sin(a)], length: j.r * (2.2 + 1.5 * Math.abs(Math.sin(i * 2.7))), radius: j.r * 0.0036, weight: 0.12, taper: 0.85, lift: 0.93, curl: 0.75 / j.r, swirl: 1.5, segments: z < -100 ? 10 : 16, color: 0xc9d0c2 });
    }
    for (let i = 0; i < 5; ++i) {
      const a = (i + 0.5) / 5 * Math.PI * 2, r = j.r * 0.07;
      rope({ a: j.id, anchor: [x + r * Math.cos(a), y + j.high * j.r * 2 * 0.42, z + r * Math.sin(a)], length: j.r * (2.7 + 0.35 * i), radius: j.r * 0.0085, weight: 0.4, taper: 0.8, frill: 13, lift: 0.93, stiff: 0, curl: 0.9 / j.r, swirl: 1.2, segments: z < -100 ? 14 : 22, color: 0xe6e4d2 });
    }
  }
  const girl = enter(w);
  say("积水");
  for (const [x, z] of [[132, 180], [118, 176], [146, 186], [112, 205], [128, 206], [145, 205], [129, 226], [130, 132], [128, 124], [112, 102], [130, 104], [150, 101], [170, 103], [182, 102]]) w.call("hydro.fill", { x, z, level: -0.055 });
  // What has dripped for ages has gathered in the hollows before she comes.
  w.call("hydro.rain", { depth: 0.008 }), w.call("hydro.simulate", { seconds: 14 });
  w.call("hydro.ripples", { follow: girl, size: 14, cell: 0.125 });
  say("蛛丝与粘液");
  w.tick(1 / 60);  // so that all forms lie as they will
  forms.forEach((f, i) => {
    if (i >= grubs.length) return;
		say("蛛丝与粘液", i, grubs.length, "巨茧");
    const l = f.length, far = l > 60 && poses(w).get(f.id)[2] < 0;
    if (f.loose) w.call("grime.web", { of: f.id, count: 12, over: 2, reach: l * 2.2, strength: 0.18, thick: 0.0004, dense: 6, old: 0.1 });
    else w.call("grime.web", { of: f.id, count: far ? 6 : 20, over: far ? 3 : 7, reach: l * (far ? 1.2 : 0.95), rise: 0.35, strength: 0.45, thick: 0.0008 + l * 0.00003, dense: far ? 1 : 5, old: 0.15 });
    w.call("grime.slime", { of: f.id, much: f.slime, drips: f.loose ? 5 : far ? 4 : 12, ...(f.loose ? { pool: 0.38 } : {}) });
  });
  say("蛛丝与粘液", grubs.length, grubs.length, "巨茧已完成 · 生成积尘与蛛网");
  // Years without anybody: dust on all, cobwebs in the corners along her way.
  for (const [x, z, radius, webs, reach, height, seed] of [[130, 230, 15, 90, 1.5, 5, 3], [130, 230, 15, 50, 3, 12, 11], [130, 186, 44, 170, 1.8, 5, 5], [130, 186, 44, 60, 4, 14, 13], [130, 154, 16, 70, 2, 9, 15], [130, 129, 20, 90, 1.7, 5, 7], [130, 129, 20, 40, 3.6, 14, 17], [130, 103, 40, 90, 1.6, 4, 9]]) w.call("grime.age", { years: 45, x, z, radius, webs, reach, height, seed, dense: reach > 2.5 ? 7 : 5 });
  // And right across her way, from side to side, where nobody has gone for long.
  WEBS.forEach(([x, y, z, reach], i) => [0, 1].forEach(k => w.call("grime.web", { at: [x + k * 0.8 - 0.4, y + k * 0.7 - 0.2, z - k * 0.9], reach, seed: 31 + i * 7 + k * 169, thick: 0.0004, dense: 14, old: 0.12, strength: 0.4 })));
  w.call("grime.window", { follow: girl, size: 72 }), w.call("fauna.provoke", { at: girl });
  w.call("hydro.port", { x: 128, z: 196, kind: "outlet", rate: 0.35 });
  w.call("hydro.fall", { x: 145.5, z: 164.5, y: 46, direction: Math.PI / 2, speed: 1.6, rate: 0.7, width: 3.2, cell: 0.8, particles: 2000 });
  return { scenery, ids, roles, pinned: roles.map((role, i) => i < bodies.length ? !!bodies[i].pinned : role === "none"), jellies, forms: [...forms, ...free], girl, ropes };
}

// What the works is fitted out with: great flanged mains, gratings, stairs and
// ladders, jibs of cranes, and plant all over the walls. `solid` takes what one
// could walk into.
function fit(w, solid) {
  const set = more => w.call("fittings.set", more).boxes.forEach(solid);
  const face = (x, y) => 160.02 - (x < 130 ? 10 : 11) * y / WALL;
  // Mains as thick as a house is high, that come down the walls and turn off.
  set({ kind: "pipe", radius: 4.2, joint: 17, bolts: 24, path: [[178, 232, 172], [178, 96, 172], [160, 78, 172], [160, 62, 172], [160, 46, 190], [181, 46, 190]] });
  set({ kind: "pipe", radius: 3, joint: 13, bolts: 20, path: [[86, 74, 176], [98, 74, 176], [98, 112, 176], [98, 126, face(98, 126) + 4], [98, 250, face(98, 250) + 4]] });
  set({ kind: "pipe", radius: 1.15, joint: 7, bolts: 14, path: [[91, 13.5, 205], [101, 13.5, 205], [101, 13.5, 212], [101, 31, 212]] });
  set({ kind: "pipe", radius: 0.55, joint: 4, bolts: 10, finish: "steel", path: [[123.6, 30, 238], [123.6, 6.6, 238], [123.6, 6.6, 219], [118, 6.6, 214.4], [101, 6.6, 214.4]] });
  set({ kind: "pipe", radius: 0.42, joint: 4, bolts: 10, path: [[134.4, 30, 236], [134.4, 4.6, 236], [134.4, 4.6, 217.5], [136, 4.6, 213.6], [158, 4.6, 213.6]] });
  set({ kind: "pipe", radius: 1.7, joint: 9, bolts: 16, path: [[113.5, 40, 134], [113.5, 60, 134], [121, 72, 134], [139, 72, 134], [146, 84, 134], [146, 168, 134]] });
  set({ kind: "pipe", radius: 6.5, joint: 30, bolts: 24, path: [[-120, 40, -62], [40, 40, -62], [70, 10, -62], [70, -190, -62]] });
  // Ways for whoever looked after it: along the walls, and up to them.
  const steel = more => set({ rail: 1.05, ...more });
  steel({ kind: "walkway", width: 1.3, path: [[93.3, 8.2, 160.6], [93.3, 8.2, 206]], rails: "left" }), steel({ kind: "stairs", width: 1.0, path: [[95.4, 0, 197.4], [95.4, 8.2, 206.2]] });
  steel({ kind: "walkway", width: 1.2, path: [[171.7, 12.4, 163], [171.7, 12.4, 201]], rails: "left" }), steel({ kind: "walkway", width: 1.2, path: [[171.7, 23.9, 163], [171.7, 23.9, 201]], rails: "left" });
  steel({ kind: "walkway", width: 1.4, path: [[123.8, 14.6, 215.5], [136.2, 14.6, 215.5]], hang: 15 }), steel({ kind: "walkway", width: 1.4, path: [[123.8, 17.2, 154.6], [136.2, 17.2, 154.6]], hang: 26 });
  for (const [x, y, z, h, yaw] of [[172.6, 0, 199.6, 12.4, -Math.PI / 2], [172.6, 12.4, 164.4, 11.5, -Math.PI / 2], [92.5, 8.2, 163, 26, Math.PI / 2], [117.3, 0, 160.5, 44, 0], [145.4, 0, 160.6, 44, 0], [123.4, 0, 230, 29, Math.PI / 2]]) set({ kind: "ladder", path: [[x, y, z], [x, y + h, z - (yaw ? 0 : 1.6 * h / 44)]], yaw, cage: true });
  for (const y of [72.5, 116.5, 176.5]) for (const x of [80, 114, 146, 186]) set({ kind: "ladder", path: [[x, y, face(x, y) + 0.4], [x, y + 28, face(x, y + 28) + 0.4]], yaw: 0, cage: true });
  // Jibs that reach out over the court and the drop.
  for (const [a, b, h, tip] of [[[176, 118, 206], [126, 128, 190], 3.4, 0.35], [[84, 186, 200], [132, 200, 186], 4, 0.3], [[99, 141, 101], [168, 158, 34], 4.4, 0.3], [[-114, 214, -40], [30, 236, 10], 9, 0.3], [[366, 118, -20], [262, 136, 14], 8, 0.3]]) set({ kind: "truss", path: [a, b], height: h, tip });
  // Thin masts that lean out of the walls.
  for (const [a, b] of [[[173, 66, 178], [150, 78, 172]], [[92, 104, 190], [116, 118, 182]], [[118, 156, face(118, 156)], [128, 172, 188]], [[150, 62, face(150, 62)], [141, 72, 186]]]) set({ kind: "truss", path: [a, b], height: 0.5, thick: 0.04, tip: 0.2 });
  // Plant all over the walls: on the scale of giants high up, on hers at the foot.
  const wall = (x, y, z, yaw, width, height, scale, seed, dense = 0.7) => set({ kind: "wall", position: [x, y, z], yaw, width, height, scale, seed, dense });
  wall(173, 26, 186, -Math.PI / 2, 50, 4, 0.5, 2), wall(178.8, 32, 186, -Math.PI / 2, 54, 250, 7, 3), wall(85, 80, 186, Math.PI / 2, 54, 1, 0.4, 4), wall(130, 82, 252, Math.PI, 58, 120, 5, 5);
  wall(181.5, 0, 98, -Math.PI / 2, 10, 1, 0.3, 6), wall(130, 45, 119.2, 0, 30, 120, 4, 7);
  wall(123.2, 1.2, 233, Math.PI / 2, 24, 26, 0.9, 8, 0.8), wall(134.8, 1.2, 233, -Math.PI / 2, 24, 26, 0.9, 9, 0.8), wall(148, 1, 213.8, Math.PI, 22, 27, 1.1, 10), wall(110, 9, 213.8, Math.PI, 16, 19, 1.1, 11);
  wall(120.2, 44, 153, Math.PI / 2, 12, 120, 3, 12), wall(139.8, 44, 153, -Math.PI / 2, 12, 120, 3, 13);
  // Across the drop: the towers and the walls of the shaft.
  wall(130, -300, -606, 0, 620, 560, 17, 14), wall(-112.5, -120, -34, Math.PI / 2, 58, 370, 9, 15), wall(368.5, -120, -34, -Math.PI / 2, 58, 370, 9, 16), wall(158, -300, -484.6, 0, 92, 900, 10, 17), wall(262, -200, -193.8, 0, 38, 500, 6, 18), wall(52, -200, -201.8, 0, 48, 600, 6, 19);
}

// The storeys: the slab over this one with its lamps, open where the shafts go
// through; walls and columns that carry it; and the next ones over and under.
function storeys(whole) {
  // A body may be 1000 m long at most: longer ones are laid in lengths.
  const box = (role, a, b, c, d, y, h) => {
    const nx = Math.ceil((c - a) / 960), nz = Math.ceil((d - b) / 960);
    for (let i = 0; i < nx; ++i) for (let j = 0; j < nz; ++j) whole(role, a + (c - a) * i / nx, b + (d - b) * j / nz, a + (c - a) * (i + 1) / nx, b + (d - b) * (j + 1) / nz, y, h);
  };
  const [x0, x1, z0, z1] = [-700, 900, -1000, 560], WELL = [-150, 400, -420, 70], HATCH = [-66, 84, 70, 272];  // least x, greatest x, least z, greatest z
  const slab = (y, thick, role, shift = 0) => {
    const [a, b, c, d] = WELL.map(v => v + shift), [e, f, , g] = HATCH.map(v => v + shift);
    box(role, x0, z0, a, z1, y, thick), box(role, b, z0, x1, z1, y, thick), box(role, a, z0, b, c, y, thick);
    box(role, a, d, e, g, y, thick), box(role, f, d, b, g, y, thick), box(role, a, g, b, z1, y, thick);
  };
  slab(ROOF, SLAB, "concrete");
  // Girders on the slab's under side, and rows of lamps between them.
  const open = (x, z) => (x > WELL[0] - 12 && x < WELL[1] + 12 && z > WELL[2] - 12 && z < WELL[3] + 12) || (x > HATCH[0] - 12 && x < HATCH[1] + 12 && z > 60 && z < HATCH[3] + 12);
  for (let z = -560; z <= 440; z += 100) for (const [a, b] of z > WELL[2] && z < WELL[3] ? [[-420, WELL[0]], [WELL[1], 660]] : z < HATCH[3] && z > 60 ? [[-420, HATCH[0]], [HATCH[1], 660]] : [[-420, 660]]) box("dark", a, z - 5, b, z + 5, ROOF - 13, 13);
  for (let x = -330; x <= 570; x += 75) for (let z = -510; z <= 390; z += 100) if (!open(x, z)) box("glow", x - 22, z - 2.5, x + 22, z + 2.5, ROOF - 3, 2.4);
  // The hatch over the court is barred: light falls through in broad beams.
  for (const [z, wide] of [[104, 12], [152, 9], [196, 14], [236, 8]]) box("dark", HATCH[0], z - wide / 2, HATCH[1], z + wide / 2, ROOF + 8, 16);
  for (const [x, wide] of [[-24, 9], [22, 13], [58, 7]]) box("dark", x - wide / 2, HATCH[2], x + wide / 2, HATCH[3], ROOF + 2, 12);
  // Walls of the storey far behind all, with a ledge each 30 m and lit openings.
  const face = (role, x, z, wide, deep, y, high, ledges, side) => {
    box(role, x - wide / 2, z - deep / 2, x + wide / 2, z + deep / 2, y, high);
    for (let k = 0, l = y + 24; l < y + high - 8; l += 30, ++k) if (ledges) box("dark", x - wide / 2 - 3, z - deep / 2 - 3, x + wide / 2 + 3, z + deep / 2 + 3, l, 2.2);
    for (let k = 0; k < side; ++k) { const u = ((k * 0.618) % 1 - 0.5) * 0.9, h = y + 27 + 30 * ((k * 7) % Math.max(1, Math.floor((high - 40) / 30))), long = wide > deep; const px = long ? x + u * wide : x - Math.sign(x - 130) * wide / 2, pz = long ? z - Math.sign(z - 100) * deep / 2 : z + u * deep; box("ember", px - (long ? 1.6 : 0.4), pz - (long ? 0.4 : 1.6), px + (long ? 1.6 : 0.4), pz + (long ? 0.4 : 1.6), h, 3.2); }
  };
  face("concrete", -230, 160, 60, 720, -395, 725, false, 16), face("concrete", 470, 160, 60, 720, -395, 725, false, 16);
  face("concrete", 130, 400, 640, 50, -395, 725, true, 10), face("concrete", 130, -640, 980, 60, -395, 725, true, 26);
  // Columns that go from storey to storey.
  for (const [x, z, s] of [[-96, 112, 46], [252, 150, 50], [300, 300, 44], [-110, 300, 40], [30, 330, 40], [-176, -200, 40], [428, -230, 44]]) face("concrete", x, z, s, s, -395, 725, true, 5);
  // Over it: the shaft goes on, storey upon storey, each a little aside.
  for (let k = 0; k < 3; ++k) {
    const y = ROOF + SLAB + 330 + k * 372, by = 40 + 44 * k;
    slab(y, SLAB, "above", by);
    for (let i = 0; i < 9; ++i) { const x = -330 + i * 112 + by; box("aglow", x - 26, WELL[2] + by - 34, x + 26, WELL[2] + by - 28, y - 3, 2.4), box("aglow", WELL[1] + by + 26, -420 + i * 60, WELL[1] + by + 32, -380 + i * 60, y - 3, 2.4); if (x < HATCH[0] || x > HATCH[1] + 60) box("aglow", x - 26, WELL[3] + by + 30, x + 26, WELL[3] + by + 36, y - 3, 2.4); }
    for (const [x, z, s] of [[-210, -470, 70], [90, -480, 90], [470, -460, 80], [460, 40, 60], [-220, 60, 60], [180, 330, 90]]) box("above", x - s / 2, z - s / 2, x + s / 2, z + s / 2, y - 330, 330);
    for (let l = 40; l < 320; l += 56) box("above", -260, -436, 520, -424, y - 330 + l, 5);
  }
  // Under it: ledges that stand out into the shaft, storey below storey, each with its lamps.
  for (let k = 0; k < 3; ++k) {
    const y = -120 - k * 190, by = 26 * k;
    box("concrete", -200, -430, -110 + by, 92, y, 16), box("concrete", 366 - by, -430, 440, 92, y, 16), box("concrete", -200, -440, 440, -372 + by, y, 16);
    if (y > LOW) box("concrete", 0, 66 - by, 256, 92, y, 14);
    for (let i = 0; i < 7; ++i) box("ember", -90 + i * 78, -372 + by, -76 + i * 78, -371 + by, y + 4, 3), box("ember", -110 + by, -330 + i * 60, -109 + by, -318 + i * 60, y + 4, 3), box("ember", 365 - by, -330 + i * 60, 366 - by, -318 + i * 60, y + 4, 3);
  }
  box("dark", -500, -800, 480, 0, -900, 40);
}

// How the floating bells keep up: a stroke, then a glide, as slow as they are
// big. The push is their choice, given while the bell closes; how they rise,
// sink and drift in the wind is the engine's.
export function swim(w, jellies, poses, time) {
  jellies.forEach((j, i) => {
    const p = poses.get(j.id);
    if (!p) return;
    const beat = (time / (3.6 * Math.sqrt(j.r * 2)) + i * 0.37) % 1, stroke = 1 + 0.035 * Math.sin(beat * 2 * Math.PI);
    const [dx, dy, dz] = j.home.map((v, k) => v - p[k]), hold = (d, v) => Math.max(-0.8, Math.min(0.8, d * 0.25 - v * 0.92));
    w.call("physics.force", { id: j.id, force: [j.mass * hold(dx, p[7]), j.mass * (9.81 * stroke + hold(dy, p[8])), j.mass * hold(dz, p[9])] });
  });
}
export function poses(w) {
  const { count, values } = w.view("physics.poses"), all = new Map();
  for (let i = 0; i < count; ++i) all.set(values[i * 15], values.slice(i * 15 + 1, i * 15 + 15));
  return all;
}

// The torch on her shoulder: where it sits as she stands, metres in the axes of
// her body from the floor; a bright middle of 12 degrees, a weak light to 76
// about it; the contact is bad.
export const TORCH = { at: [-0.058, 1.071, 0.109], lamp: { name: "torch", color: [0.93, 0.97, 1], bright: 1, cast: 18, reach: 4.5, size: [0.03, 0.03], beam: [5, 30], fault: 1 } };
// She is an upright body of her size; the engine keeps her out of all else.
export const TALL = 1.32, RADIUS = 0.2;
export const enter = (w, [x, z] = START) => w.call("physics.add", { shape: "capsule", radius: RADIUS, height: TALL - 2 * RADIUS, upright: true, lamps: [{ ...TORCH.lamp, at: [TORCH.at[0], TORCH.at[1] - TALL / 2, TORCH.at[2]] }], position: [x, TALL / 2 + 0.12, z] }).id;

// The same explorer wears the fitted suit on both floors.
export const GIRL = {
	archetype: "biped",
	params: {
		sex: 1, age: 11, height: TALL, weight: .34, shoulder: .96, female_base: 1, base_face: 1,
		hair: .95, hair_length: .2, head: 1, groomed: 1, hat: 0,
		clothes: 0, sleeves: 1, sleeve_width: .1, stripes: 0, dress: 0,
		boots: .62, laced: 0, patches: 0, soiled: .38, pack: 0, torch: 0,
	},
	colors: {
		shirt: 0x303842, sleeves: 0x262d36, trousers: 0x232b34, shoes: 0x1c222b,
		hair: 0x191d24, skin: 0xf0d3bd, eyes: 0x2c6f72,
	},
};
// Her hair, on guides that swing; H goes from one to the next.
export const HAIR = [
  { style: "strands", length: 0.067, density: 0.5, volume: 0, wave: 0, fringe: 0.48, stiff: 0.49, clump: 0.52, part: -0.22 },
  { style: "tufts", length: 0.36, density: 0.8, volume: 0.45, wave: 0.15, fringe: 0.5, stiff: 0.7, clump: 0.8, part: 0 },
  { style: "strands", tie: "twin", length: 0.6, density: 1, volume: 0.35, wave: 0.3, fringe: 0.5, stiff: 0.7, clump: 0.6, part: 0 },
];
// Where the tour goes, how fast, where the eye turns and how far back it
// stands: [x, z, pace, yaw, pitch, metres].
// Webs that hang across it: [x, y, z, reach].
export const WEBS = [[129, 1.4, 233, 8], [128.6, 1.1, 219, 8], [129.4, 1.5, 157, 9], [129.4, 1, 150, 9], [130, 1.3, 143, 9], [129.5, 1.2, 126, 13], [130, 1.4, 115, 8], [133, 1.2, 99, 8]];
export const TOUR = [[129, 224, 1, 0, 0.2, 7], [127, 204, 1, 0.1, 0.36, 8], [126.5, 186, 1, -0.3, 0.55, 13], [127, 173, 1, 0.3, 0.62, 13], [129.5, 160, 1, 0.02, 0.42, 10], [129.5, 146, 1, 0, 0.38, 9],
  [130, 121, 1, 0, 0.42, 9], [130, 108, 2, 0.1, 0.24, 9], [124, 100, 2, 0.25, 0.4, 10], [140, 98.5, 1, -0.2, 0.55, 11], [150, 98, 1, -0.1, 0.2, 11]];
