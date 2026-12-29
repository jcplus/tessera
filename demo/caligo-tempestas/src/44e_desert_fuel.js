// The fuel that stands about the camp in drums, and how it goes: one is holed and burns, the
// next bursts in its heat, then most of the heap at once. Some drums tear open where they
// stand, some leave on the jet out of their own seam and come down, burning, a long way off.
// When and where is in REGISTRY.desertDumps; the story counts the dead by it as well.
REGISTRY.desertDumps = [
  // `burn`: who is caught by what is flung out: how long after, where he runs with it, how long he rolls.
  // `t`: the first drum. `whole`: when the heap goes, in seconds after it, and how big that is.
  {id: 'road',  t: 140.45, whole: 1.0, size: 6.2, at: [99, -14.5],   drums: [[0, 0], [.72, .1], [1.4, -.1], [.3, .68], [1.05, .62], [-.7, .25], [-.35, -.66], [.4, -.7], [1.2, -.8], [2.3, .9]], burn: [{id: 'gun1', after: 1.15, run: [91, -17], roll: 4.6}]},
  {id: 'flak',  t: 152.35, whole: .55, size: 4.4, at: [157, -95.5],  drums: [[0, 0], [.7, .12], [.25, .66], [-.62, .3], [1.5, -.7]]},
  {id: 'tent',  t: 167.15, whole: .85, size: 6.0, at: [46.2, -18.2], drums: [[-.6, -.2], [.1, 0], [-.3, -.8], [.6, .8], [.8, .1], [.45, -.65], [-.2, .55], [1.5, -.4], [1.4, .9]], burn: [{id: 'porter2', after: 1.0, run: [77.8, -30.6], roll: 4.4}, {id: 'shell1', after: 1.15, run: [19.5, -31], roll: 5.4}, {id: 'sentry', after: 1.35, roll: 5.6}]},
  {id: 'first', t: 172.75, whole: .6,  size: 4.6, at: [22.8, -12.4], drums: [[-.4, -.2], [.3, .2], [-.1, .5], [.6, -.5], [-1, .5]]},
  {id: 'last',  t: 177.35, whole: .6,  size: 5.0, at: [81, -19.5],   drums: [[0, 0], [.7, .1], [.3, .7], [-.6, .4], [1.4, .8], [.2, -.7]], burn: [{id: 'gun4', after: .45, roll: 2.3}]}
];

REGISTRY.desertFuel = function (T, {kit, scene, ground, tent, clock, men, fx}) {
  const V = (x, y, z) => new T.Vector3(x, y, z), rng = REGISTRY.helpers.makeRng(1717), hold = (u, a = 0, b = 1) => Math.min(b, Math.max(a, u)), ease = u => (u = hold(u), u * u * (3 - 2 * u));
  const W = Math.PI / 2, TALL = .92, HALF = .29, G = 9.8, none = new T.Matrix4().makeScale(0, 0, 0).setPosition(0, -9, 0);
  const drums = REGISTRY.desertDumps.flatMap(d => { let when = 0; return d.drums.map(([x, z], i) => {
    // Up to the great one they go singly, faster and faster; those left over follow it in the fire.
    const u = i / (d.drums.length - 1); when = i === 0 ? 0 : u < .45 ? d.whole * (.35 + 1.1 * u) : d.whole + (u - .45) * 2.4 * d.whole + .12 * rng();
    const X = d.at[0] + x, Z = d.at[1] + z; return {d, x: X, z: Z, y: ground(X, Z), turn: i * 1.3, t: d.t + when, flies: i % 5 !== 1 && (i + 1) % 2 === 0 || i === d.drums.length - 1};
  }); });
  const heap = kit.strew('drum', 'body', drums.map(q => [q.x, q.y, q.z, q.turn])), still = []; scene.add(heap);
  heap.traverse(o => { if (o.isInstancedMesh) still.push([o, o.instanceMatrix.array.slice()]); });
  // One of them burnt black, to be thrown: made now, so that nothing has to be made ready in the middle of it.
  const cans = drums.filter(q => q.flies).map(() => { const m = kit.make('drum'), g = new T.Group(); m.position.y = -TALL / 2; m.userData.rig.char.value = .72; g.add(m); g.visible = false; g.name = 'drum thrown'; scene.add(g); return g; });
  // The rifles of those who burn, where they let go of them.
  const guns = men.map(({m}) => { const g = kit.make('rifle'); g.rotation.set(0, m.k * 2, W, 'YXZ'); g.position.set(m.alight.x + 1.5, ground(m.alight.x + 1.5, m.alight.z + 1.1) + .04, m.alight.z + 1.1); g.visible = false; scene.add(g); return g; });
  const gobs = [], air = [], drops = [], pools = [], sheets = [], up = V(0, 1, 0), axis = V(0, 0, 0), turn = new T.Quaternion(), flat = new T.Quaternion(); let next = 0, fallen = 0;
  const home = tent && {p: tent.position.clone(), r: tent.rotation.clone()};

  function burst(i) {
    const q = drums[i], at = V(q.x, q.y + .5, q.z), foot = V(q.x, q.y + .08, q.z); for (const [o] of still) { o.setMatrixAt(i, none); o.instanceMatrix.needsUpdate = true; }
    fx.flare(at.clone().add(V(0, .7, .3)), 2.1 + 1.2 * rng(), .75 + .4 * rng(), 1); fx.flare(at, 1.5, .16);
    fx.fireball(foot, 2 + .9 * rng()); if (i % 2 === 0) fx.shock(foot, 2.6); fx.splinter(at, 4, 11); fx.blast(at, 3);
    fx.light(at.clone().add(V(0, 1.5, 0)), 210); fx.sound('blast', at, {gain: 1.2, pitch: .78 + .3 * rng()}); fx.sound('metal', at, {gain: 1.1, pitch: .7 + .4 * rng(), delay: .05});
    for (let k = 0; k < 4; k++) { const a = rng() * 6.283, v = 4 + 6 * rng(); drops.push({p: at.clone(), v: V(Math.cos(a) * v, 5 + 7 * rng(), Math.sin(a) * v), age: 0}); }
    if (!q.flies || next >= cans.length) return;
    // It leaves on the jet out of its seam: up, a little to one side, end over end.
    const m = cans[next++], a = rng() * 6.283, v = 3 + 5.5 * rng(); m.position.copy(at); m.quaternion.setFromAxisAngle(up, q.turn); m.visible = true;
    air.push({m, v: V(Math.cos(a) * v, 13 + 11 * rng(), Math.sin(a) * v), w: V(rng() - .5, .2 * (rng() - .5), rng() - .5).normalize(), spin: 5 + 9 * rng(), age: 0, hops: 0, burns: .9 + .9 * rng()});
  }
  // The heap goes up as one: a ball of fire that rolls over itself as it climbs.
  function whole(d) {
    const x = d.at[0] + .3, z = d.at[1], foot = V(x, ground(x, z) + .1, z), s = d.size;
    fx.great(foot, s); for (let k = 0; k < 70; k++) { const a = rng() * 6.283, v = rng(), ring = k % 3 > 0, r = s * (ring ? .34 + .22 * rng() : .16 * rng());
      fx.puff(foot.x + Math.cos(a) * r, foot.y + s * (.15 + .3 * v), foot.z + Math.sin(a) * r, Math.cos(a) * (ring ? 2.6 : .4), (ring ? 5.2 : 7.4) + 2.4 * v, Math.sin(a) * (ring ? 2.6 : .4), s * (.13 + .1 * rng()), s * (.15 + .12 * rng()), 3.4 + 3.6 * rng(), rng() < .62 ? 1 : .35, .9, {tone: 1, blown: -1.7, drag: .42}); }
    fx.flare(foot.clone().add(V(0, s * .45, .5)), s * .85, 1.5, 1); fx.flare(foot.clone().add(V(-s * .3, s * .3, .8)), s * .55, 1.1, 1); fx.flare(foot.clone().add(V(s * .32, s * .25, .6)), s * .5, .9, 1);
    for (let k = 0; k < 12; k++) { const a = rng() * 6.283, v = 6 + 9 * rng(); drops.push({p: foot.clone().add(V(0, 1, 0)), v: V(Math.cos(a) * v, 7 + 9 * rng(), Math.sin(a) * v), age: 0}); }
    // Whole lumps of burning fuel, thrown out in high arcs; some of them come down on somebody.
    const lob = (x1, y1, z1, long, size, who = null) => { const p = foot.clone().add(V(0, 1.4, 0)); gobs.push({p, v: V((x1 - p.x) / long, (y1 - p.y) / long + G / 2 * long, (z1 - p.z) / long), size, age: 0, long, who}); };
    for (let k = 0, n = Math.round(s * 1.5); k < n; k++) { const a = (k + .6 * rng()) / n * 6.283, r = s * (1.1 + 1.5 * rng()), X = foot.x + Math.cos(a) * r, Z = foot.z + Math.sin(a) * r; lob(X, ground(X, Z), Z, 1.1 + .9 * rng(), .45 + .45 * rng()); }
    for (const q of men) { const b = d.burn?.find(o => o.id === q.m.id); if (b) lob(q.m.alight.x, ground(q.m.alight.x, q.m.alight.z) + 1.1, q.m.alight.z, b.after, .6, q); }
    if (d.id === 'tent') fallen = 1e-4;
  }
  function splash(x, z, size, v) {
    const l = Math.hypot(v.x, v.z) || 1, y = ground(x, z); fx.scorch(V(x, y, z), size * 1.5); fx.flare(V(x, y + .5 * size, z), size * 1.5, .5, .8); fx.sound('pop', V(x, y, z), {gain: .5, pitch: .5 + .2 * rng()});
    for (let k = 0; k < 10; k++) { const a = rng() * 6.283, w = 2 + 4 * rng(); fx.puff(x, y + .15, z, Math.cos(a) * w + v.x * .25, .8 + rng(), Math.sin(a) * w + v.z * .25, size * .2, size * .5, .6 + .6 * rng(), 1, .7, {tone: 1, drag: 1.6}); }
    if (sheets.length < 34) sheets.push({x, y, z, size, along: Math.atan2(v.z / l, v.x / l), age: 0, long: 11 + 9 * rng(), next: 0});
  }
  function update(dt) {
    // The sheets run out over the sand, longer the way they were going, and burn low over all of it.
    for (let i = sheets.length - 1; i >= 0; i--) {
      const f = sheets[i]; f.age += dt; if (f.age > f.long) { sheets.splice(i, 1); continue; } if (f.age < f.next || dt > .2) continue; f.next = f.age + .075 + .1 * f.age / f.long;
      const out = f.size * 2.3 * ease(f.age / 1.3) * (1 - .55 * ease((f.age - f.long * .5) / (f.long * .5))), a = rng() * 6.283, r = Math.sqrt(rng()) * out, ox = Math.cos(a) * r * 1.35, oz = Math.sin(a) * r * .75, c = Math.cos(f.along), n = Math.sin(f.along), X = f.x + ox * c - oz * n + .3 * out * c, Z = f.z + ox * n + oz * c + .3 * out * n, tall = f.size * (.42 + .4 * rng()) * (1 - .5 * r / (out + .01)) * (1 - .45 * f.age / f.long);
      fx.flare(V(X, ground(X, Z) + .5 * tall, Z), tall, .5 + .3 * rng(), .5); if (rng() < .4) fx.puff(X, f.y + tall, Z, rng() - .5, 1.8 + 1.2 * rng(), rng() - .5, f.size * .3, f.size * .7, 2.6 + 2 * rng(), rng() < .3 ? .5 : 0, .5, {tone: 1, blown: -1.8});
    }
    for (let i = air.length - 1; i >= 0; i--) {
      const f = air[i], p = f.m.position; f.age += dt; f.v.y -= (f.age < .35 ? 2 : G) * dt; p.addScaledVector(f.v, dt); f.m.quaternion.premultiply(turn.setFromAxisAngle(f.w, f.spin * dt));
      if (f.age < f.burns) { const back = f.v.length(), n = Math.min(4, Math.ceil(back * dt / .4)); for (let k = 0; k < n; k++) fx.puff(p.x - f.v.x * dt * k / n, p.y - f.v.y * dt * k / n, p.z - f.v.z * dt * k / n, rng() - .5, .5 + rng(), rng() - .5, .2, .55, 1.3 + 1.3 * rng(), rng() < .6 ? 1 : .3, .72, {tone: 1, blown: -.9}); }
      axis.set(0, 1, 0).applyQuaternion(f.m.quaternion); const low = ground(p.x, p.z) + HALF * Math.sqrt(1 - axis.y * axis.y) * 1 + TALL / 2 * Math.abs(axis.y) - .03;
      if (p.y > low || f.v.y > 0 && f.hops === 0) continue;
      p.y = Math.max(p.y, low); if (f.v.y < -2.2 && f.hops < 3) {
        fx.sound('metal', p, {gain: 1.2, pitch: .55 + .3 * rng()}); for (let k = 0; k < 9; k++) fx.dust(p.x, p.y - .2, p.z, 5 * (rng() - .5), 1.2 * rng(), 5 * (rng() - .5), .22, .8, 1.6 + rng(), 0, .36);
        f.v.y *= -.32; f.v.x *= .55; f.v.z *= .55; f.spin *= .6; f.hops++; continue;
      }
      // Down on its side, it rolls out what is left and lies there.
      f.hops = 3; f.v.y = Math.min(0, f.v.y); f.v.x *= Math.exp(-dt * 2.6); f.v.z *= Math.exp(-dt * 2.6); f.spin *= Math.exp(-dt * 7);
      const side = Math.hypot(axis.x, axis.z) || 1; turn.setFromUnitVectors(axis, V(axis.x / side || 1, 0, axis.z / side).normalize()); flat.copy(turn).multiply(f.m.quaternion); f.m.quaternion.slerp(flat, 1 - Math.exp(-dt * 9));
      if (Math.abs(axis.y) < .02 && Math.hypot(f.v.x, f.v.z) < .06) { p.y = ground(p.x, p.z) + HALF - .04; air.splice(i, 1); }
    }
    // A lump of it, tearing as it flies; where it lands it bursts flat, runs out and burns as a sheet.
    for (let i = gobs.length - 1; i >= 0; i--) {
      const f = gobs[i], n = dt < .2 ? Math.min(6, Math.ceil(f.v.length() * dt / .22)) : 0; f.age += dt; f.v.y -= G * dt; f.p.addScaledVector(f.v, dt);
      for (let k = 0; k < n; k++) { const b = dt * (k + rng()) / n, r = () => (rng() - .5) * f.size; fx.puff(f.p.x - f.v.x * b + r(), f.p.y - f.v.y * b + r(), f.p.z - f.v.z * b + r(), f.v.x * .35, f.v.y * .35, f.v.z * .35, f.size * .42, f.size * .8, .5 + .7 * rng(), 1.1, .8, {tone: 1}); }
      if ((f.lit = (f.lit || 0) - dt) < 0) { f.lit = .07; fx.flare(f.p.clone(), f.size * 1.15, .3, .3); if (rng() < .3) drops.push({p: f.p.clone(), v: f.v.clone().multiplyScalar(.7).add(V(3 * (rng() - .5), 1, 3 * (rng() - .5))), age: 0}); }
      const g = ground(f.p.x, f.p.z); if (f.who ? f.age < f.long : f.p.y > g + .1) continue; gobs.splice(i, 1);
      splash(f.p.x, f.p.z, f.size * (f.who ? .7 : 1), f.v);
    }
    // Those it came down on: flames all over them or down their backs, less when nothing is left to burn.
    const now = clock();
    men.forEach((q, i) => {
      const {m, body, root} = q, a = m.alight, u = now - a.t; guns[i].visible = u > .1; if (u < 0 || u > m.dead - a.t + 22 || !root.visible) return; if ((q.lit = (q.lit || 0) - dt) > 0) return;
      const left = 1 - .85 * ease((now - m.dead) / 6), running = a.back && now < a.down; q.lit = u > m.dead - a.t + 1 ? .24 : .055; root.updateMatrixWorld(true);
      const {B, at} = body, names = running ? ['chest', 'chest', 'spine', 'neck', 'hips', 'armL', 'armR'] : ['chest', 'spine', 'hips', 'thighL', 'thighR', 'shinL', 'shinR', 'armL', 'armR', 'neck'], spot = V(0, 0, 0);
      for (let k = 0; k < 2; k++) { spot.copy(at[B[names[Math.floor(rng() * names.length)]]]); if (running) spot.z -= .12; root.localToWorld(spot); spot.y += .06; const b = fx.flare(spot, (running ? .34 : .40) * (.7 + .6 * rng()) * left, .30 + .2 * rng(), .7); if (running) b.go = V(Math.sin(root.rotation.y) * 3.4, .3, Math.cos(root.rotation.y) * 3.4); }
      if (rng() < .7) fx.puff(spot.x, spot.y + .3, spot.z, .5 * (rng() - .5), 1.5 + rng(), .5 * (rng() - .5), .12, .4, 1.8 + 1.6 * rng(), rng() < .4 * left ? .8 : 0, .55 * left + .1, {tone: 1, blown: -1.2});
    });
    // Burning fuel flung about: it trails fire while it falls, and goes on burning where it drops.
    for (let i = drops.length - 1; i >= 0; i--) {
      const f = drops[i]; f.age += dt; f.v.y -= G * dt; f.p.addScaledVector(f.v, dt); if (dt < .2) { const n = Math.min(5, Math.ceil(f.v.length() * dt / .16)); for (let k = 0; k < n; k++) { const b = dt * (k + rng()) / n; fx.puff(f.p.x - f.v.x * b, f.p.y - f.v.y * b, f.p.z - f.v.z * b, f.v.x * .12, f.v.y * .12, f.v.z * .12, .12, .34, .35 + .45 * rng(), 1, .5, {tone: 1}); } }
      const g = ground(f.p.x, f.p.z); if (f.p.y > g + .05) continue; drops.splice(i, 1); if (pools.length < 26) pools.push({x: f.p.x, y: g, z: f.p.z, age: 0, long: 5 + 9 * rng(), next: 0, size: .35 + .5 * rng()});
    }
    for (let i = pools.length - 1; i >= 0; i--) {
      const f = pools[i]; f.age += dt; if (f.age > f.long) { pools.splice(i, 1); continue; } if (f.age < f.next) continue; f.next = f.age + .3 + .2 * rng(); const k = f.size * (1 - .6 * f.age / f.long);
      fx.flare(V(f.x + .3 * (rng() - .5), f.y + .45 * k, f.z), k, .55 + .25 * rng(), .6); fx.puff(f.x, f.y + k, f.z, rng() - .5, 1.6 + rng(), rng() - .5, .22, .5, 2.4 + 1.6 * rng(), 0, .5, {tone: 1, blown: -1.8});
    }
    // The tent beside them: the poles go, the canvas comes down over them and chars.
    if (fallen && home) { fallen += dt; const k = ease(fallen / .9), sway = Math.exp(-fallen * 2.2) * Math.sin(fallen * 13) * .05; tent.scale.set(1 + .10 * k, 1 - .74 * k + sway, 1 + .06 * k); tent.position.x = home.p.x - 1.5 * k; tent.position.z = home.p.z - .7 * k; tent.rotation.z = home.r.z + .05 * k; tent.userData.rig.char.value = .85 * ease(fallen / 2.6); }
  }
  function clear() {
    for (const [o, was] of still) { o.instanceMatrix.array.set(was); o.instanceMatrix.needsUpdate = true; } for (const m of cans) m.visible = false; for (const g of guns) g.visible = false; for (const q of men) q.lit = 0; gobs.length = sheets.length = air.length = drops.length = pools.length = next = fallen = 0;
    if (home) { tent.position.copy(home.p); tent.rotation.copy(home.r); tent.scale.set(1, 1, 1); tent.userData.rig.char.value = 0; }
  }
  // What happens when, on the clock of the story.
  const cues = [...drums.map((q, i) => [q.t, () => burst(i)]), ...REGISTRY.desertDumps.map(d => [d.t + d.whole, () => whole(d)])];
  return {cues, update, clear, drums, cans};
};
