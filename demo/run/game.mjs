// Rules of the game. Every spatial fact comes from the engine.
export const DT = 0.05;
export const N = 129;
export const DECK = 30;
const G = 9.81;

const KIND = {
  bug:   { size: [0.6, 0.32, 0.45], material: "wood", density: 600, hp: 30, speed: 2.2, walks: true },
  burst: { size: [0.7, 0.34, 0.7], material: "wood", density: 600, hp: 25, speed: 2.0, walks: true },
  big:   { size: [2.5, 1.2, 1.6], material: "wood", density: 600, hp: 900, speed: 1.6, walks: true },
  ice:   { size: [0.7, 0.6, 0.7], material: "stone", density: 2600 },
  corpse:{ size: [0.6, 0.2, 0.45], material: "rubber", density: 1100 },
  heavy: { size: [1.2, 1.9, 1.0], material: "wood", density: 600, hp: 600, speed: 3.0, walks: true },
  rifle: { size: [0.6, 1.7, 0.5], material: "wood", density: 600, hp: 300, speed: 3.0, walks: true },
  arc:   { size: [0.7, 1.6, 0.7], material: "wood", density: 600, hp: 300, speed: 3.0, walks: true },
  aid:   { size: [0.8, 1.5, 0.6], material: "wood", density: 600, hp: 300, speed: 3.0, walks: true },
};
export const SQUAD = ["heavy", "rifle", "arc", "aid"];
const mass = k => KIND[k].size.reduce((a, b) => a * b, 1) * KIND[k].density;

// Deck rectangles [x0, z0, x1, z1]: platform and a bridge with two turns.
export const DECKS = [[20, 40, 80, 80], [80, 56, 101, 64], [93, 24, 101, 64], [93, 24, 118, 34]];
export const NESTS = [[113, 29], [25, 45]];
const onDeck = (x, z) => DECKS.some(([a, b, c, d]) => x >= a && x <= c && z >= b && z <= d);

export function buildWorld(w, { seed = 7 } = {}) {
  w.call("world.reset", { size: N, seed });
  w.call("terrain.reset", { size: N, min: 0, max: 45 });
  const h = new Array(N * N).fill(0);
  const pillars = [[10, 14, 3, 24], [44, 12, 4, 34], [70, 106, 5, 28], [114, 98, 3, 38], [30, 112, 4, 20], [120, 62, 3, 26]];
  for (let z = 0; z < N; z++) for (let x = 0; x < N; x++) {
    if (onDeck(x, z)) h[z * N + x] = DECK;
    for (const [px, pz, r, top] of pillars) if (Math.hypot(x - px, z - pz) <= r) h[z * N + x] = top;
  }
  w.call("terrain.set", { heights: h });
  w.call("weather.reset", { hour: 17.2, day_of_year: 15, seed });
  w.call("weather.set", { temperature: -9, rain: 0.35, cloud: 0.85, wind_speed: 2 });
  w.call("weather.advance", { hours: 6 });
  w.call("clock", { hour: 17.2 });
  const tower = w.call("settlement.place", { type: "tower", style: "concrete", x: 27, z: 74, floors: 4, level: false, clear: true });

  const fixed = [];
  const add = (role, size, x, z, extra = {}) => {
    const r = w.call("physics.add", { material: "metal", size, position: [x, DECK + size[1] / 2 + 0.01, z], ...extra });
    fixed.push({ id: r.id, role });
    return r.id;
  };
  // Guard rails along every open edge, with gaps.
  const rail = (x0, z0, x1, z1, gaps = []) => {
    const len = Math.hypot(x1 - x0, z1 - z0), n = Math.floor(len / 2);
    for (let i = 0; i < n; i++) {
      if (gaps.includes(i)) continue;
      const t = (i + 0.5) / n, x = x0 + (x1 - x0) * t, z = z0 + (z1 - z0) * t;
      add("rail", Math.abs(x1 - x0) > Math.abs(z1 - z0) ? [len / n - 0.1, 1, 0.25] : [0.25, 1, len / n - 0.1], x, z);
    }
  };
  // A metre in from the edge: nearer, the ground contact tips a body over the drop.
  rail(21, 41, 79, 41, [6, 7, 20]);
  rail(21, 79, 79, 79, [12, 13, 24]);
  rail(21, 41.4, 21, 78.6, [9]);
  rail(79, 41.4, 79, 56.8);
  rail(79, 63.2, 79, 78.6, [3]);
  rail(79.6, 57, 93.6, 57);
  rail(79.6, 63, 99.6, 63, [5, 6]);
  rail(100, 33.4, 100, 62.6, [8]);
  rail(94, 25.4, 94, 56.6);
  rail(94.4, 25, 117, 25, [4]);
  rail(100.4, 33, 117, 33);

  const gen = add("generator", [4, 1.8, 3], 50, 60, { lamps: [
    { name: "a", at: [0, 1.6, 0], color: [1, 0.55, 0.2], cast: 30, reach: 24, size: [0.6, 0.6] }] });
  const cyl = (r, ht) => Array.from({ length: 24 }, (_, i) => {
    const a = (i % 12) / 12 * Math.PI * 2;
    return [r * Math.cos(a), i < 12 ? -ht / 2 : ht / 2, r * Math.sin(a)];
  });
  for (const [x, z, r] of [[36, 50, 1.8], [39, 69, 1.4], [66, 71, 1.6]]) {
    const b = w.call("physics.add", { shape: "convex", material: "metal", points: cyl(r, 3), position: [x, DECK + 1.51, z] });
    fixed.push({ id: b.id, role: "tank" });
  }
  add("pipe", [9, 0.6, 0.6], 60, 48);
  add("pipe", [0.6, 0.6, 7], 66, 55);
  for (const [x, z] of [[30, 43], [55, 43], [75, 43], [45, 77], [75, 77], [88, 57], [97, 45], [106, 25]])
    add("lamp", [0.3, 2.6, 0.3], x, z, { lamps: [{ name: "a", at: [0, 1.5, 0], color: [1, 0.7, 0.4], cast: 14, reach: 14 }] });
  const nest = add("nest", [2, 1.4, 2], 116, 29, { material: "rubber", lamps: [{ name: "a", color: [0.9, 0.1, 0.1], cast: 6, reach: 9 }] });
  return { fixed, gen, nest, tower };
}

export function createGame(w, opts = {}) {
  const scene = buildWorld(w, opts);
  const orders = new Map(), burning = [];
  let tick = 0, rnd = (opts.seed ?? 7) >>> 0;
  const random = () => ((rnd = (Math.imul(rnd, 1664525) + 1013904223) >>> 0) / 4294967296);
  const units = new Map();   // body id -> unit
  const fx = [];             // lines the host draws: {kind, a, b, t}
  const stats = { spawned: 0, killed: 0, fell: 0, shattered: 0, frozen: 0, reached: new Set(), shots: 0, win: null };
  const log = [];
  let poses = new Map(), queue = [], auto = opts.auto ?? true, demo = opts.scripted ?? true;
  let aim = [96, DECK + 0.2, 60], cooldown = { bomb: 0, shield: 0, ball: 0, rifle: 0, pierce: 4, arc: 0, over: 0, aid: 0 };
  let flow = new Map(), paths = new Map(), shield = null, overload = 0;

  function readPoses() {
    const v = w.view("physics.poses");
    poses = new Map();
    for (let i = 0; i < v.count; i++) {
      const a = v.values, k = i * 15;
      poses.set(a[k], { p: [a[k + 1], a[k + 2], a[k + 3]], q: [a[k + 4], a[k + 5], a[k + 6], a[k + 7]], v: [a[k + 8], a[k + 9], a[k + 10]] });
    }
  }
  const specOf = (kind, x, z, extra = {}, y = DECK + KIND[kind].size[1] / 2 + 0.02) => {
    const K = KIND[kind];
    return { size: K.size, material: K.material, position: [x, y, z], upright: !!K.walks, ...extra };
  };
  function enlist(kind, id, p) {
    const K = KIND[kind];
    const u = { id, kind, hp: K.hp ?? 0, max: K.hp ?? 0, born: tick, frost: 0, heading: null, sent: -99 };
    units.set(id, u);
    poses.set(id, { p, q: [0, 0, 0, 1], v: [0, 0, 0] });
    return u;
  }
  function spawn(kind, x, z, extra = {}, y) {
    const spec = specOf(kind, x, z, extra, y);
    return enlist(kind, w.call("physics.add", spec).id, spec.position);
  }
  // What goes or is born in numbers is handed to the engine in one call each.
  const born = [], gone = [];
  function later(kind, x, z, extra, y, then) { born.push({ kind, spec: specOf(kind, x, z, extra, y), then }); }
  function flush() {
    if (gone.length) w.call("physics.remove", { ids: gone.splice(0) });
    if (!born.length) return;
    const list = born.splice(0), made = w.call("physics.add", { bodies: list.map(b => b.spec) }).bodies;
    list.forEach((b, i) => { const u = enlist(b.kind, made[i].id, b.spec.position); b.then?.(u); });
  }
  function remove(u) {
    if (!units.delete(u.id)) return;
    orders.delete(u.id);
    gone.push(u.id);
    poses.delete(u.id);
  }
  const enemy = u => u.kind === "bug" || u.kind === "big" || u.kind === "burst";
  const dist = (a, b) => Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
  const squad = () => [...units.values()].filter(u => SQUAD.includes(u.kind));
  const hero = k => squad().find(u => u.kind === k);
  const raycast = (origin, direction, extra = {}) => w.call("world.raycast", { origin, direction, max_distance: 60, ...extra });
  const toward = (a, b) => [b[0] - a[0], b[1] - a[1], b[2] - a[2]];
  const lamp = (u, name, o) => w.call("physics.lamp", { id: u.id, name, ...o });
  const flashes = [];
  function flash(u, color, seconds = 0.1, at = [0, 0.6, 0.6]) {
    lamp(u, "flash", { at, color, cast: 10, reach: 10 });
    flashes.push({ u, until: tick + Math.ceil(seconds / DT) });
  }

  function die(u, why) {
    const s = poses.get(u.id);
    if (!s) return;
    if (enemy(u)) stats.killed++;
    if (why === "fall") stats.fell++;
    const p = s.p, v = s.v;
    remove(u);
    if (why === "fall") return;
    if (u.kind === "burst") detonate(p, 3.5, 700, 0.6);
    if (u.kind === "bug" || u.kind === "burst") {
      later("corpse", p[0], p[2], { velocity: [v[0], 1.5, v[2]], spin: [6, 0, 3] }, Math.max(p[1], DECK + 0.15), c => c.until = tick + 120);
    } else {
      // Falls over: the engine turns it from a small lean.
      const was = u.kind;
      later("corpse", p[0], p[2], { size: KIND[was].size, velocity: [v[0], 0, v[2]], spin: [2.5, 0, 0] }, Math.max(p[1], DECK + KIND[was].size[1] / 2),
        c => { c.until = tick + (SQUAD.includes(was) ? 1e9 : 160); c.was = was; });
    }
    if (u.kind === "heavy") stats.win = false;
  }
  function hurt(u, damage) {
    if (!units.has(u.id)) return;
    if (u.kind === "ice") { stats.shattered++; remove(u); return; }
    u.hp -= damage;
    if (u.hp <= 0) die(u);
  }
  function detonate(p, radius, strength, burn) {
    const before = new Map([...poses].map(([id, s]) => [id, s.v]));
    w.call("physics.blast", { center: [p[0], p[1] - 0.2, p[2]], radius, strength });
    readPoses();
    log.push({ tick, kind: "blast", at: p });
    fx.push({ kind: "blast", a: p, r: radius, t: 6 });
    // Harm follows what the engine did to each body: the change of its speed.
    for (const u of [...units.values()]) {
      const s = poses.get(u.id), was = before.get(u.id);
      if (!s || !was || !KIND[u.kind]) continue;
      const kick = Math.hypot(s.v[0] - was[0], s.v[1] - was[1], s.v[2] - was[2]);
      if (kick <= 0.01) continue;
      const momentum = kick * mass(u.kind);
      if (u.kind === "ice") hurt(u, 1);
      else if (enemy(u)) hurt(u, momentum * (u.kind === "big" ? 1 : 0.4));
      else if (SQUAD.includes(u.kind)) hurt(u, momentum * 0.2);
    }
    while (burning.length && burning[0] <= tick) burning.shift();
    if (burn && burning.length < 3 && p[1] > DECK - 1 && p[1] < DECK + 2 && burning.push(tick + 200)) w.call("fire.light", { kind: "campfire", x: p[0], z: p[2], kw: 120, radius: burn, seconds: 5, detail: 0.25 });
  }

  // ---- movement: a level velocity to make for, at most five changes a second for each.
  function drive(u, dx, dz, speed) {
    const stop = !dx && !dz;
    if (stop && !u.heading) return;
    orders.set(u.id, [dx * speed, dz * speed]);
    u.heading = stop ? null : [dx, dz];
    u.sent = tick;
  }
  function march() {
    const ids = [...orders.keys()].filter(id => units.has(id));
    if (ids.length) w.call("physics.walk", { bodies: ids, velocity: ids.map(id => orders.get(id)), accel: 8 });
    orders.clear();
  }

  function steerEnemies() {
    const lead = hero("heavy");
    const list = [...units.values()].filter(enemy);
    if (!list.length) return;
    if (tick % 4 === 0) {
      let goal = [50, 63];
      if (lead) { const p = poses.get(lead.id).p; goal = [p[0], p[2]]; }
      if (opts.goal) goal = opts.goal;
      const at = list.map(u => { const p = poses.get(u.id).p; return [p[0], p[2]]; });
      const r = w.call("navigation.flow", { to: goal, at });
      flow = new Map(list.map((u, i) => [u.id, r.samples[i]]));
    }
    // What needs a new heading most goes first; a few calls a tick.
    const due = [];
    for (const u of list) {
      const s = flow.get(u.id);
      if (!s || tick - u.sent < 4) continue;
      let [dx, dz] = s.dir;
      const n = Math.hypot(dx, dz);
      if (n < 1e-6) continue;
      dx /= n, dz /= n;
      const turn = u.heading ? 1 - (dx * u.heading[0] + dz * u.heading[1]) : 3;
      const v = poses.get(u.id).v, stuck = Math.hypot(v[0], v[2]) < 0.4 ? 0.3 : 0;
      const urge = turn + stuck + (tick - u.sent) * 0.004;
      if (urge > 0.12) due.push([urge, u, dx, dz]);
    }
    due.sort((a, b) => b[0] - a[0]);
    for (const [, u, dx, dz] of due.slice(0, 24)) drive(u, dx, dz, KIND[u.kind].speed);
  }

  function moveSquad(u, to, stopAt = 1.2) {
    if (tick % 5 !== SQUAD.indexOf(u.kind)) return;
    const p = poses.get(u.id).p;
    if (!to || Math.hypot(to[0] - p[0], to[1] - p[2]) < stopAt) return drive(u, 0, 0, 0);
    let path = paths.get(u.id);
    if (!path || tick - path.tick > 15 || path.to !== to.join()) {
      const r = w.call("navigation.path", { from: [p[0], p[2]], to });
      path = { tick, to: to.join(), points: r.found ? r.points : [] };
      paths.set(u.id, path);
    }
    const next = path.points.find(q => Math.hypot(q[0] - p[0], q[2] - p[2]) > 2) ?? path.points.at(-1);
    if (!next) return drive(u, 0, 0, 0);
    const dx = next[0] - p[0], dz = next[2] - p[2], n = Math.hypot(dx, dz) || 1;
    drive(u, dx / n, dz / n, KIND[u.kind].speed);
  }

  // ---- weapons
  const muzzle = (u, up = 0.5) => { const p = poses.get(u.id).p; return [p[0], p[1] + up, p[2]]; };
  // Starts outside the shooter's own body.
  function shoot(u, to, extraIgnore = []) {
    const from = muzzle(u);
    stats.shots++;
    const hit = raycast(from, toward(from, to), { ignore: [u.id, ...extraIgnore] });
    return { from, hit, end: hit.hit ? hit.point : to };
  }
  const visible = (from, v, ignore) => {
    const hit = raycast(from, toward(from, poses.get(v.id).p), { ignore });
    return hit.hit && hit.kind === "body" && hit.id === v.id;
  };
  function nearest(from, range, pred = enemy) {
    return [...units.values()].filter(pred).map(u => [dist(from, poses.get(u.id).p), u]).filter(e => e[0] < range).sort((a, b) => a[0] - b[0]);
  }
  function firstSeen(u, range) {
    const from = muzzle(u);
    for (const [, v] of nearest(from, range).slice(0, 6)) if (visible(from, v, [u.id])) return v;
    return null;
  }

  function beam(u) {
    const from = muzzle(u, 0.4), d = toward(from, aim), base = Math.atan2(d[2], d[0]), flat = Math.hypot(d[0], d[2]);
    const sweep = 0, seen = new Set();
    let end = aim;
    for (const spread of [-0.075, -0.05, -0.025, 0, 0.025, 0.05, 0.075]) {
      const a = base + sweep + spread;
      const hit = raycast(from, [Math.cos(a) * flat, d[1], Math.sin(a) * flat], { ignore: [u.id], max_distance: 14 });
      stats.shots++;
      if (spread === 0) end = hit.hit ? hit.point : [from[0] + Math.cos(a) * 14, from[1] + d[1], from[2] + Math.sin(a) * 14];
      if (hit.hit && hit.kind === "body") {
        const v = units.get(hit.id);
        if (v && enemy(v)) seen.add(v);
      }
    }
    for (const v of seen) {
      v.frost += DT;  // a second in the beam
      if (v.frost >= 1) freeze(v);
    }
    fx.push({ kind: "beam", a: from, b: end, t: 1 });
  }
  function freeze(v) {
    if (v.kind === "big") { v.frost = 0; hurt(v, 60); return; }
    const p = poses.get(v.id).p;
    stats.frozen++;
    remove(v);
    const ice = spawn("ice", p[0], p[2], {}, Math.max(p[1] + 0.14, DECK + 0.31));
    ice.until = tick + 100, ice.was = v.kind, ice.keep = v.hp;
  }
  function lob(u, to) {
    const from = muzzle(u, 1.4), dx = to[0] - from[0], dz = to[2] - from[2], T = 1.1;
    const s = spawn("ice", from[0], from[2], { shape: "sphere", radius: 0.2, material: "metal", velocity: [dx / T, (to[1] - from[1]) / T + G * T / 2, dz / T] }, from[1]);
    s.kind = "shell", s.until = tick + 50;
  }
  function ball(u, to) {
    const from = muzzle(u, 0.2), d = toward(from, to), n = Math.hypot(d[0], d[2]) || 1;
    const start = [from[0] + d[0] / n * 1.2, DECK + 1.1, from[2] + d[2] / n * 1.2];
    const s = spawn("ice", start[0], start[2], { shape: "sphere", radius: 0.5, material: "rubber", velocity: [d[0] / n * 6, 0, d[2] / n * 6] }, start[1]);
    s.kind = "orb", s.until = tick + 120;
    const m = 1100 * 4 / 3 * Math.PI * 0.125;
    w.call("physics.force", { id: s.id, force: [0, m * G, 0], name: "hover" });
    lamp(s, "glow", { at: [0, 0.6, 0], color: [0.3, 0.8, 1], cast: 14, reach: 14, size: [0.8, 0.8] });
  }
  function raiseShield(u) {
    const p = poses.get(u.id).p, ids = [];
    for (let i = 0; i < 8; i++) {
      const a = i / 8 * Math.PI * 2, x = p[0] + Math.cos(a) * 2.2, z = p[2] + Math.sin(a) * 2.2;
      const s = spawn("ice", x, z, { size: [0.2, 0.8, 1.5], material: "metal", rotation: [0, Math.sin(-a / 2), 0, Math.cos(-a / 2)] }, DECK + 0.41);
      s.kind = "shield";
      ids.push(s);
    }
    shield = { ids, until: tick + 120 };
  }

  function weapons(input) {
    for (const k in cooldown) cooldown[k] -= DT;
    overload -= DT;
    const lead = hero("heavy");
    if (lead) {
      if (input.beam) beam(lead);
      if (input.bomb && cooldown.bomb <= 0) cooldown.bomb = 4, lob(lead, aim), flash(lead, [1, 0.6, 0.2], 0.15);
      if (input.shield && cooldown.shield <= 0) cooldown.shield = 14, raiseShield(lead);
    }
    const r = hero("rifle");
    if (r) {
      const t = firstSeen(r, 30);
      if (t) {
        const to = poses.get(t.id).p;
        const { from, hit, end } = shoot(r, to);
        fx.push({ kind: "sight", a: from, b: end, t: 1 });
        if (cooldown.pierce <= 0) {
          cooldown.pierce = 6;
          const seen = [r.id];
          let last = end;
          for (let i = 0; i < 4; i++) {
            const h = raycast(from, toward(from, to), { ignore: seen });
            if (!h.hit || h.kind !== "body" || !units.has(h.id)) break;
            const v = units.get(h.id);
            seen.push(h.id), last = h.point;
            if (!enemy(v) && v.kind !== "ice") break;
            hurt(v, 80);
          }
          fx.push({ kind: "pierce", a: from, b: last, t: 4 }), flash(r, [0.6, 0.8, 1], 0.2);
        } else if (cooldown.rifle <= 0) {
          cooldown.rifle = 0.8;
          const v = hit.hit && hit.kind === "body" ? units.get(hit.id) : null;
          if (v && enemy(v)) hurt(v, 45);
          fx.push({ kind: "shot", a: from, b: end, t: 2 }), flash(r, [1, 0.8, 0.5]);
        }
      }
    }
    const s = hero("aid");
    if (s && cooldown.aid <= 0) {
      const t = firstSeen(s, 18);
      if (t) {
        cooldown.aid = 0.15;
        const to = poses.get(t.id).p.map(c => c + (random() - 0.5) * 0.15);
        const { from, hit, end } = shoot(s, to);
        const v = hit.hit && hit.kind === "body" ? units.get(hit.id) : null;
        if (v && enemy(v)) hurt(v, 14);
        fx.push({ kind: "shot", a: from, b: end, t: 2 }), flash(s, [1, 0.8, 0.5]);
      }
      if (cooldown.ball <= 0 && t && poses.has(t.id) && (demo ? tick * DT > 65 : true)) cooldown.ball = 4, ball(s, poses.get(t.id).p);
    }
    const c = hero("arc");
    if (c) {
      if (cooldown.over <= 0) cooldown.over = 15, overload = 4;
      if (cooldown.arc <= 0) {
        cooldown.arc = 0.5;
        const done = [c.id];
        let from = muzzle(c, 0.9), range = 10;
        for (let i = 0; i < (overload > 0 ? 7 : 4); i++) {
          const v = nearest(from, range).slice(0, 4).map(e => e[1]).find(v => !done.includes(v.id) && visible(from, v, done));
          if (!v) break;
          const to = poses.get(v.id).p;
          fx.push({ kind: "arc", a: from, b: to, t: 3 });
          done.push(v.id), from = [to[0], to[1] + 0.1, to[2]], range = 4;
          hurt(v, 22);
        }
        if (done.length > 1) flash(c, [0.5, 0.6, 1], 0.2);
      }
    }
  }

  // ---- enemies bite, things time out, fall or break.
  function rules() {
    let contacts = null;
    try { contacts = w.call("record", { name: "physics.contacts" }); } catch { /* absent while nothing begins to touch */ }
    const bitten = [];
    const rows = Array.isArray(contacts) ? contacts : contacts?.value ?? [];
    for (const c of rows) {
      const a = units.get(c.body), b = c.with === "body" ? units.get(c.id) : null;
      for (const [u, o] of [[a, b], [b, a]]) {
        if (!u) continue;
        if (u.kind === "shell" || u.kind === "orb") u.hit = c.point;
        else if (u.kind === "ice" && c.with === "body" && c.impulse > 450) u.broken = true;
      }
    }
    // Who is at one of the squad bites it, for as long as it stays there.
    if (tick % 10 === 0) for (const c of w.call("physics.touching").pairs) {
      if (c.with !== "body") continue;
      const a = units.get(c.body), b = units.get(c.id);
      for (const [u, o] of [[a, b], [b, a]]) if (u && o && enemy(u) && SQUAD.includes(o.kind)) bitten.push([o, u.kind === "big" ? 60 : 3]);
    }
    for (const u of [...units.values()]) {
      const s = poses.get(u.id);
      if (!s) continue;
      if (s.p[1] < DECK - 4) { die(u, "fall"); if (u.kind === "heavy") stats.win = false; continue; }
      if (u.broken) { stats.shattered++; remove(u); continue; }
      if ((u.kind === "shell" || u.kind === "orb") && (u.hit || tick >= u.until)) {
        const p = u.hit ?? s.p;
        const big = u.kind === "orb";
        remove(u);
        detonate(p, big ? 8 : 5, big ? 2000 : 1100, big ? 0 : 0.9);
        continue;
      }
      if (u.kind === "corpse" && tick >= u.until) remove(u);
      if (u.kind === "ice" && tick >= u.until) {
        const p = s.p, was = u.was, hp = u.keep;
        remove(u);
        spawn(was, p[0], p[2], {}, Math.max(p[1], DECK + 0.2)).hp = hp;
      }
      if (enemy(u)) {
        if (s.p[0] < 80) stats.reached.add(u.id);
      }
    }
    for (const [t, n] of bitten) hurt(t, n);
    if (shield && tick >= shield.until) { shield.ids.forEach(remove); shield = null; }
    for (let i = flashes.length - 1; i >= 0; i--) if (tick >= flashes[i].until) {
      const { u } = flashes[i];
      if (units.has(u.id)) lamp(u, "flash", { remove: true });
      flashes.splice(i, 1);
    }
    flush();
  }

  function wave(nest, kind, count) {
    for (let i = 0; i < count; i++) queue.push({ nest, kind });
  }
  function hatch() {
    // Slots about each nest, used in turn so that nothing is born inside another.
    for (let n = 0; n < 2; n++) {
      for (let k = 0; k < 6; k++) {
        const i = queue.findIndex(q => q.nest === n);
        if (i < 0) break;
        const { kind } = queue[i];
        const slot = (hatch.turn = (hatch.turn ?? 0) + 1) % 36;
        const [cx, cz] = NESTS[n], wide = kind === "big";
        const x = cx - 5 + (slot % 6) * (n ? 0.9 : -0.9) + (n ? 5 : 0), z = cz - 2.7 + Math.floor(slot / 6) * 1.05;
        const near = p => Math.hypot(p[0] - x, p[2] - z) < (wide ? 2 : 0.7);
        if ([...units.values()].some(u => near(poses.get(u.id).p)) || born.some(b => near(b.spec.position))) continue;
        queue.splice(i, 1);
        later(kind, x, z);
        stats.spawned++;
      }
    }
  }

  // ---- script of the demo
  const START = [[44, 57], [42, 63], [46, 66], [40, 58]];
  SQUAD.forEach((k, i) => {
    const u = spawn(k, ...START[i], { lamps: [{ name: "torch", at: [0, KIND[k].size[1] / 2 + 0.3, 0], color: k === "arc" ? [0.4, 0.6, 1] : [1, 0.75, 0.45], cast: 6, reach: 12, size: [0.25, 0.25] }] });
    u.order = i;
  });

  function script(input) {
    const t = tick * DT, at = (s, f) => { if (tick === Math.round(s / DT)) f(); };
    at(2, () => wave(0, "bug", 360));
    at(33, () => { wave(0, "big", 3); wave(0, "bug", 220); wave(0, "burst", 12); });
    at(48, () => { wave(1, "bug", 200); wave(0, "bug", 180); wave(1, "big", 1); wave(1, "burst", 6); });
    at(68, () => w.call("weather.set", { rain: 0, cloud: 0.4 }));
    if (!auto) return;
    const lead = hero("heavy");
    if (!lead) return;
    const p = poses.get(lead.id).p;
    // Where each stands in each act.
    const act = t < 10 ? [[90, 60], [85, 58], [85, 62], [82, 60]]
      : t < 35 ? [[91, 60], [86, 58.2], [86, 61.8], [83, 60]]
      : [[58, 60], [46, 54], [46, 66], [54, 66]];
    for (const u of squad()) moveSquad(u, act[SQUAD.indexOf(u.kind)]);
    const near = nearest(muzzle(lead), t < 35 ? 30 : 16).slice(0, 1)[0]?.[1];
    if (near) { const q = poses.get(near.id).p; aim = [q[0], DECK + 0.2, q[2]]; }
    else aim = [p[0] + (t < 35 ? 8 : 6), DECK + 0.2, p[2]];
    input.beam = !!near && dist(p, aim) < 14;
    const crowd = near && nearest(poses.get(near.id).p, 3).length;
    input.bomb = near && crowd > 6 && dist(p, aim) > 6 && (t < 10 || (t > 22 && t < 80));
    input.shield = t > 40 && nearest(p, 4).length > 8;
  }

  return {
    scene, units, fx, stats, log,
    get tick() { return tick; },
    get time() { return tick * DT; },
    get aim() { return aim; },
    get auto() { return auto; },
    get queued() { return queue.length; },
    poses: () => poses,
    api: { spawn, remove, march, flush, hurt, detonate, freeze, lob, ball, beam, shoot, raiseShield, drive, die, setAim: a => aim = a, readPoses },
    // input: {move:[x,z], aim:[x,y,z], beam, bomb, shield, auto}
    step(input = {}, timing) {
      const act = { ...input };
      if (input.auto !== undefined) auto = input.auto;
      if (!auto && input.aim) aim = input.aim;
      for (let i = fx.length - 1; i >= 0; i--) if (--fx[i].t <= 0) fx.splice(i, 1);
      if (demo) script(act);
      const lead = hero("heavy");
      if (!auto && lead && tick % 4 === 0) {
        const [x, z] = input.move ?? [0, 0], n = Math.hypot(x, z);
        drive(lead, n ? x / n : 0, n ? z / n : 0, KIND.heavy.speed);
      }
      if (!auto) for (const u of squad()) if (u.kind !== "heavy" && lead) { const p = poses.get(lead.id).p; moveSquad(u, [p[0] - 3, p[2] + (SQUAD.indexOf(u.kind) - 2) * 2], 2); }
      hatch();
      steerEnemies();
      if (opts.unarmed !== true) weapons(act);
      flush();
      march();
      const t0 = performance.now();
      w.tick(DT);
      if (timing) timing.tick = performance.now() - t0;
      tick++;
      readPoses();
      rules();
      if (demo && tick === 1600 && stats.win === null) stats.win = !!hero("heavy");
    },
  };
}
