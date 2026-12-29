// What happens beside the highway, second by second, whoever is looking: every
// lorry, gun, man, shell and aircraft has its own line of time here, and all are
// read off one clock. The cameras (45_desert.js) only choose where to stand.
//
//    0  battery one stands and is being laid; the flak crew greases its gun
//   24  the first lorry of the column pulls in; three men jump down: one reports, two unload
//   34  the second brings the other howitzer; they unhitch it, spread its legs, swing it round
//   43  the third, with sandbags; 50 the last, with shells for the flak
//   62  a fire mission: laid, shell rammed, case after it, cord out, 79.7 it fires; the case is
//       thrown out, it is loaded again and fires at 100.5
//   84  two helicopters come over the skyline, low; 106 they climb
//  103  someone hears them; loads are dropped, men run, the flak is manned, rifles come up
//  118  the lead opens on the guns and lorries from where it hangs (45_desert.js has each round)
//  133  the flak answers the second one, four rounds and a new clip; the lead launches at the column
//  143  the second one takes the flak
//  156  the second one comes in low over the men on the bank, 181 it is over them
//  190  nothing moves but smoke; they turn for home
// Low banks of sand pushed up north of the road, to lie behind: [from x, to x, where the men are + .95].
REGISTRY.desertBanks = [[4.6, 12.2, -23], [20, 27.5, -22], [29, 37.2, -27], [58.6, 67, -24], [77, 85.2, -24]];
REGISTRY.desertStory = function(men) {
  const hold = (u, a = 0, b = 1) => Math.min(b, Math.max(a, u)), ease = u => (u = hold(u), u * u * (3 - 2 * u)), mix = (a, b, u) => a + (b - a) * u;
  const ALARM = 103, FIRST = 118, ROAD = -5, BED = 1.49, TAIL = 3.26, W = Math.PI / 2, FIRES = [79.7, 100.5], RUN = 156, OVER = 181;
  // Off a lorry: the foot goes out, he leaves the edge, he meets the ground.
  // By `way` as men.acts.jump has them; `hip` is how high his hips are over the boards then.
  const JUMPS = [{edge: .5, off: 1, hip: .31}, {edge: .45, off: .85, hip: .52}, {edge: .75, off: 1.55, land: 1.79}, {edge: .4, off: .72, hip: .68, more: 1.2}].map((j, way) => ({way, more: .5, ...j, land: j.land ?? j.off + Math.sqrt((BED + j.hip - .66) / 4.9)}));

  // ---- lorries ------------------------------------------------------------
  // They roll at V and brake at BRAKE; each stops at x at its own second.
  const V = 11.5, BRAKE = 1.55, SLOW = V / BRAKE;
  const lorries = [{x: 0, stop: -60}, {x: 27, stop: 24}, {x: 56, stop: 34, tows: true}, {x: 83, stop: 43}, {x: 113, stop: 50}];
  function lorry(i, t) {
    const {x, stop} = lorries[i], left = stop - t, gate = i ? ease((t - stop - .5) / .5) : 1;
    if (left <= 0) return {x, speed: 0, gate, nod: left > -1.6 ? .012 * Math.exp(left * 2.6) * Math.cos(left * 7) : 0};
    return left < SLOW ? {x: x + .5 * BRAKE * left * left, speed: BRAKE * left, gate, nod: .012 * hold(left)} : {x: x + V * (left - SLOW / 2), speed: V, gate, nod: 0};
  }

  // ---- guns ---------------------------------------------------------------
  // `back` is how far the tube has run back, `open` how long the breech has stood open.
  // Brought into action: the plate is let down till it bears the whole of it, then the wheels are
  // swung up on their arms, higher than the legs, then the legs are spread; only now can it go round.
  function howitzer(i, t) {
    if (!i) {
      const shot = FIRES.findLast(f => t >= f), u = t - shot, back = shot == null ? 0 : u < .09 ? .78 * Math.sin(u / .09 * W) : .78 * (1 - ease((u - .12) / 1.25));
      const jump = shot == null ? 0 : Math.exp(-u * 5) * Math.sin(u * 30);
      return {x: 7.9, tow: 0, jack: 1, lift: 1, spread: 1, swing: 0, back, jump, lay: -.02 - .24 * ease((t - 4) / 17) - .1 * ease((t - 64) / 7) + .008 * Math.sin(t * 1.3) * +(t > 87 && t < 95), aim: .05 * Math.sin(hold(t, 0, 24) * .24) + .24 * ease((t - 63.4) / 6.4)};
    }
    const spread = ease((t - 47.3) / 3.9), swing = ease((t - 53.6) / 6.9);
    return {x: 63.9 + (t < 34 ? lorry(2, t).x - 56 : 0), tow: 1 - ease((t - 43) / 2), jack: ease((t - 44.6) / 1.5), lift: ease((t - 45.8) / 1.7), spread, swing: Math.PI * (1 - swing), back: 0, jump: 0, lay: .02 - .28 * ease((t - 65) / 14), aim: .04 * Math.sin(hold(t - 80, 0, 22) * .3)};
  }
  // The breech: let down for the shell, up behind the case, down again when the case is thrown out.
  const open = (i, t) => i ? 0 : FIRES.reduce((a, f, n) => a + ease((t - (n ? FIRES[n - 1] + 2.4 : 66)) / (n ? .14 : .8)) * (1 - ease((t - f + 3.95) / .2)), 0) + ease((t - FIRES.at(-1) - 2.4) / .14);
  // It answers the second helicopter: a clip of four, a new clip, four more.
  const answers = [133.4, 134.02, 134.64, 135.26, 138.3, 138.92, 139.54, 140.16, 143.1, 143.72];
  const FLAK = {x: 150, z: -90, yaw: -W + .16};
  function flak(t) {
    const at = ease((t - 104) / 6) * (1 - ease((t - 143.9) / 2.6)), last = answers.findLast(a => t >= a), u = t - last, back = last == null ? 0 : u < .045 ? .5 * Math.sin(u / .045 * W) : .5 * (1 - ease((u - .08) / .44)), rock = last == null ? 0 : u < .06 ? u / .06 : Math.exp(-(u - .06) * 5.5) * Math.cos((u - .06) * 21);
    return {turn: mix(1.1 * Math.sin(hold(t, 0, 104) * .11) * +(t < 112), 1.39, at) + .012 * Math.sin(t * 2.2) * at, lay: mix(-.12 - .48 * ease((t - 105) / 7), -.15 + .01 * Math.sin(t * 1.7), at), back, rock, left: answers.some(a => a > t && a < t + .7) || t < 133 ? 4 - (answers.filter(a => a <= t).length % 4) : 4};
  }

  // ---- aircraft -----------------------------------------------------------
  // The lead hangs back and takes the guns and the lorries; the second keeps the flak
  // and the men with rifles off it, first from beside it, then from right above them.
  const POST = [{x: 18, y: 191, z: 1233}, {x: 118, y: 178, z: 1420}];
  // From these seconds on each is flown: speed, height and turn are asked for, and it leans into them.
  const flown = [0, 1].map(i => {
    const p = POST[i], from = i ? RUN : 190 , rows = [], dt = .05; let x = p.x, y = p.y, z = p.z, yaw = Math.PI + (i ? .055 : -.012), v = 0, climb = 0, turn = 0, was = 0;
    for (let t = from; t < 232; t += dt) {
      const u = t - from; let wantV, wantY, wantTurn;
      if (i) {
        const aimed = Math.atan2(48 - x, -35 - z), left = OVER - t;
        wantV = 67; wantY = left > 0 ? mix(23, 178, ease((left - 3.5) / 19)) : t < 184.5 ? 24 : 70;
        wantTurn = left > 1.5 ? hold((near(yaw, aimed)) * .9, -.25, .25) : t < 184 ? 0 : t < 195 ? .42 : hold(near(yaw, .1) * .5, -.4, .4);
      } else { wantV = 46; wantY = 120; wantTurn = u < 1.5 ? 0 : hold(near(yaw, .28) * .6, -.36, .36); }
      const a = hold((wantV - v) * .5, -7, i ? 11.5 : 6); v += a * dt; climb += hold((hold((wantY - y) * .55, -15, 13) - climb) * 1.6, -9, 9) * dt; turn += (wantTurn - turn) * 1.7 * dt; yaw += turn * dt;
      x += Math.sin(yaw) * v * dt; z += Math.cos(yaw) * v * dt; y += climb * dt; was += (a - was) * 2.4 * dt;
      rows.push([x, y, z, yaw, .024 * was + .0011 * v - .006 * climb, -Math.atan(v * turn / 9.8) * .92]);
    }
    return {from, dt, rows};
  });
  function near(a, b) { const d = (b - a) % (2 * Math.PI); return d > Math.PI ? d - 2 * Math.PI : d < -Math.PI ? d + 2 * Math.PI : d; }
  function helicopter(i, t) {
    const p = POST[i], f = flown[i];
    if (t >= f.from) { const k = hold((t - f.from) / f.dt, 0, f.rows.length - 1.01), n = Math.floor(k), a = f.rows[n], b = f.rows[n + 1], [x, y, z, yaw, pitch, roll] = a.map((q, j) => mix(q, b[j], k - n)), u = ease((t - f.from) / 1.2); return {x, y, z, yaw, pitch: pitch + .012 * Math.sin(t * 2.3), roll: roll * u + .02 * Math.sin(t * 1.7), seen: true}; }
    const T = FIRST - 3.5 + i * 1.5, left = T - t, way = left > 9 ? 62 * (left - 4.5) : left > 0 ? 62 / 18 * left * left : 0, climb = 1 - ease((left + 1) / 13);
    // While it is shot at the second one does not hang still.
    const dodge = i ? ease((t - 132.6) / 2) * (1 - ease((t - 146) / 6)) : 0, weave = 14 * Math.sin(t * .31 + i * 2) * hold(left / 14) + dodge * 26 * Math.sin((t - 132.6) * .62), sway = (left < 0 ? .7 : 0) * Math.sin(t * .43 + i);
    return {x: p.x + way * (i ? .055 : -.012) + weave + sway, y: mix(44 + 9 * i + 5 * Math.sin(t * .5 + i * 2), p.y, climb) - dodge * 9 * Math.sin((t - 132.6) * .9) + .4 * sway, z: p.z + way, yaw: Math.PI + (i ? .055 : -.012) + .05 * Math.cos(t * .31 + i * 2) * hold(left / 14) + .02 * sway,
      pitch: left > 9 ? .13 : mix(-.1, .13, hold((left - 1) / 8)) * hold(left / 2 + .45) + .01 * Math.sin(t * .8), roll: -.1 * Math.cos(t * .31 + i * 2) * hold(left / 14) + .015 * Math.sin(t * 1.4 + i) + dodge * .2 * Math.cos((t - 132.6) * .62), seen: t > 78};
  }
  // [leaves the rail, reaches, which helicopter, off which rail, x it goes to]
  const missiles = [{t: 135.2, to: 139.9, from: 0, rail: 'left0', x: 113}, {t: 137.6, to: 142.2, from: 0, rail: 'right0', x: 84}];
  // Rockets off the second one's pods, in pairs: [leaves, side, x and z it goes to].
  const rockets = Array.from({length: 10}, (_, i) => ({t: 164.6 + Math.floor(i / 2) * .3 + (i % 2) * .06, side: i % 2 ? -1 : 1, x: 21 + 4.6 * ((i * 3) % 10), z: -24.5 - 9 * men.chance(i, 4) - 4 * +((i * 3) % 10 > 2 && (i * 3) % 10 < 7)}));
  // Its gun, along the bank: when the first round lands, for how long, and from where to where.
  const strafes = [{t: 172.2, long: 2.3, a: [5, -28], b: [37, -32]}, {t: 175.6, long: 2.7, a: [58, -29], b: [94, -32]}, {t: 179.1, long: .8, a: [46, -30], b: [47, -42]}];
  const drone = t => { const a = .02 * t; return {x: 60 + 1500 * Math.sin(a - .6), y: 1450, z: -30 + 1500 * Math.cos(a - .6), yaw: a - .6 + W}; };

  // ---- men and what they carry --------------------------------------------
  // Each is told what to do, one thing after another; the seconds follow from the way.
  const cast = [], crates = [], bags = [], shells = [];
  const PACE = {walk: 1.3, bear: 1.05, run: 3.5, sprint: 4.7, duck: 4.1, crawl: .55, flail: 4.2};
  // A place on a gun: what part it goes round with, where on it, which way he looks.
  function spot(on, t) {
    if (on.flak) { const a = FLAK.yaw + flak(t).turn; return {x: FLAK.x + on.x * Math.cos(a) + on.z * Math.sin(a), z: FLAK.z - on.x * Math.sin(a) + on.z * Math.cos(a), yaw: a + on.yaw}; }
    const g = howitzer(on.gun, t), a = W + (on.part === 'top' ? g.swing + g.aim : on.part === 'left' ? -1.04 * (1 - g.spread) * on.gun : on.part === 'right' ? 1.04 * (1 - g.spread) * on.gun : 0);
    return {x: g.x + on.x * Math.cos(a) + on.z * Math.sin(a), z: ROAD - on.x * Math.sin(a) + on.z * Math.cos(a), yaw: a + on.yaw};
  }
  function person(id, kind, tint, x, z, yaw, more = {}) {
    const steps = [], me = {id, kind, tint, k: cast.length * 1.37 + 1, steps, x, z, yaw, t: -5, load: null, rifle: 'slung', ...more};
    const step = (act, long, to = {}) => { const s = {act, t: me.t, end: me.t + long, x: me.x, z: me.z, yaw: me.yaw, y: 0, load: me.load, ...to}; steps.push(s); me.t = s.end; return me; };
    // One thing after another, over and over, until `t`: at each place [x, z, act, how long, which way, more].
    me.chores = (t, list, gait = 'walk') => {
      for (let n = 0; me.t < t - .4; n++) { const [x, z, act, long, yaw_ = me.yaw, more_] = list[n % list.length]; me.go(x, z, gait); if (me.t < t - .4) me.do(act, long * (.85 + .3 * men.chance(n, me.k)), yaw_, more_); }
      return me.t > t ? me.cut(t) : me;
    };
    // The same where he stands at a gun: [act, how long, more].
    me.work = (t, on, list) => { for (let n = 0; me.t < t - .05; n++) { const [act, long, more_] = list[n % list.length], to = me.t + long * (.85 + .3 * men.chance(n, me.k + 2)); me.on(act, to > t - 1 ? t : to, on, more_); } return me; };
    // Takes something from where it lies to another place.
    me.shift = (c, x, z, up = 0) => { const a = c.moves.at(-1), side = me.z > a.z ? 1 : -1; me.go(a.x, a.z + .5 * side).turn(side > 0 ? Math.PI : 0).take(c, a.y / 1.07).go(x, z + .5 * side).turn(side > 0 ? Math.PI : 0).put(up); return me; };
    me.turn = yaw => { me.yaw = yaw; return me; };
    me.do = (act, long, yaw = me.yaw, to) => { me.yaw = yaw; return step(act, long, {yaw, ...to}); };
    me.till = (act, t, yaw, to) => me.do(act, Math.max(.05, t - me.t), yaw, to);
    // Once there is fire about nobody runs upright.
    const low_ = act => me.t >= ALARM && (act === 'run' || act === 'sprint') ? 'duck' : act;
    me.go = (x, z, act = me.load ? 'bear' : 'walk') => {
      act = low_(act);
      const far = Math.hypot(x - me.x, z - me.z); if (far < .05) return me;
      const yaw = Math.atan2(x - me.x, z - me.z), s = {x1: x, z1: z, far, yaw}; step(act, far / PACE[act], s); me.x = x; me.z = z; me.yaw = yaw; return me;
    };
    // At a gun: goes there, and works on it until `t`; `grab` is what each hand is on.
    // The gun may be turning: he makes for where the place will be when he gets there.
    me.to = (on, act) => {
      const pace = PACE[low_(act) || (me.load ? 'bear' : 'walk')]; let p, t = me.t; for (let i = 0; i < 24; i++) { p = spot(on, t); t = mix(t, me.t + Math.hypot(p.x - me.x, p.z - me.z) / pace, .6); }
      return me.go(p.x, p.z, act);
    };
    me.on = (act, t, on, more_) => { step(act, Math.max(.05, t - me.t), {on, ...more_}); const p = spot(on, me.t); me.x = p.x; me.z = p.z; me.yaw = p.yaw; return me; };
    me.take = (thing, high = 0) => { me.load = thing; thing.moves.push({t: me.t + .1, by: me}); return step('lift', 1.15, {high}); };
    // Puts it down before him, `up` metres above the ground.
    me.put = (up = 0) => {
		const thing = me.load, high = up / 1.07, from = me.t;
		const reach = mix(.42, .56, high);
		const seat = {
			lowerFrom: from, t: from + .79, x: me.x + Math.sin(me.yaw) * reach,
			z: me.z + Math.cos(me.yaw) * reach, y: up, yaw: me.yaw, of: me,
		};
		step('lower', 1.05, {high, seat});
		me.load = null;
		thing.moves.push(seat);
		return me;
    };
    // Off the bed over the tailgate that hangs down.
    me.jump = (from, way = 0) => { const J = JUMPS[way]; me.x = from + (way === 3 ? 1.5 : way === 2 ? .52 : .8); return step('jump', J.land + J.more, {x0: from, k: me.k, J}); };
    // Shoots at a helicopter from where he is, in short bursts.
    me.shoot = (act, long, at = 1) => {
      const s = {track: at, shots: []}; let t = me.t + .75 + .5 * men.chance(steps.length, me.k);
      for (let n = 0; t < me.t + long - .35; n++) { const many = 2 + Math.floor(4 * men.chance(n, me.k + steps.length)); for (let j = 0; j < many; j++) s.shots.push(t + j * .1); t += many * .1 + .5 + 1.1 * men.chance(n, me.k + 9 + steps.length); }
      s.shots = s.shots.filter(q => q < me.t + long - .15); return step(act, long, s);
    };
    // To where his rifle leans, and up with it.
    me.fetch = () => { const q = me.rack; me.go(q.sx, q.sz, 'sprint').turn(q.yaw); me.taken = me.t + .42; return step('lift', .8, {high: q.high, fetch: true}); };
    // Whatever he was at, he stops it at `t`; what he held falls.
    me.cut = t => {
      while (steps.length && steps.at(-1).t >= t) steps.pop();
      const s = steps.at(-1), at = line(s, Math.min(t, s.end)); s.end = t; if (s.x1 != null) Object.assign(s, {x1: at.x, z1: at.z, far: Math.hypot(at.x - s.x, at.z - s.z)}); if (s.shots) s.shots = s.shots.filter(q => q < t); Object.assign(me, {t, x: at.x, z: at.z, yaw: at.yaw, load: null});
      for (const c of [...crates, ...bags, ...shells]) {
        c.moves = c.moves.filter(m => m.t < t || m.by !== me && m.of !== me); // his own only: what others put down stays down
        const last = c.moves.at(-1); if (last?.by === me) c.moves.push({t, x: at.x + Math.sin(at.yaw) * .45, z: at.z + Math.cos(at.yaw) * .45, y: 0, yaw: at.yaw + .5, falls: true, of: me});
      }
      return me;
    };
    cast.push(me); return me;
  }
  // Where a step has him at t, carried on in the same way a little before it begins and after it ends.
  const G = 9.8, drift = (s, u) => { const T = s.flight, k = hold(u, 0, T); return s.v * k + (u > T ? s.v * .16 * (1 - Math.exp(-(u - T) * 5)) : 0); };
  // To the edge and over it without ever standing still: 1.3 metres a second at first, 1.5 as he goes.
  const glide = (u, off) => { const a = u * u, b = a * u; return (2 * b - 3 * a + 1) * -1.15 + (b - 2 * a + u) * 1.3 * off + (3 * a - 2 * b) * -.2 + (b - a) * 1.5 * off; };
  // Where he is while he gets down, from the edge outwards and over the ground.
  const descent = (s, u) => {
    const {way, edge, off, land, hip} = s.J;
    if (way === 2) { const f = hold((u - edge) / (off - edge)), d = hold(u - off, 0, land - off); return {out: u < edge ? mix(-1.15, -.3, 1 - (1 - hold(u / edge)) ** 1.6) : mix(-.3, .42, ease(f)) + .1 * ease((u - off) / .4), up: u < off ? mix(BED, .3, ease((f - .12) / .88)) : Math.max(0, .3 * (1 - (d / (land - off)) ** 2)), turn: Math.PI * .98 * ease((u - .15) / .55)}; }
    const f = hold(u - off, 0, land - off);
    return {out: u < off ? glide(hold(u / off), off) : u < land ? mix(-.2, .56, f / (land - off)) : way === 3 ? 1.5 - .94 * Math.exp(-2.4 * (u - land)) : .8 - .24 * Math.exp(-6 * (u - land)), up: u < off ? BED : u < land ? Math.max(0, BED + hip - 4.9 * f * f - men.acts.jump(u, s.J, s.k)[1]) : 0, turn: 0};
  };
  const line = (s, t) => {
    const u = t - s.t;
    if (s.on) return {...spot(s.on, t), y: s.on.y || 0};
    if (s.x1 != null) { const k = u / Math.max(.001, s.end - s.t); return {x: mix(s.x, s.x1, k), z: mix(s.z, s.z1, k), y: 0, yaw: s.yaw}; }
    if (s.track != null) { const h = helicopter(s.track, t); return {x: s.x, z: s.z, y: 0, yaw: Math.atan2(h.x - s.x, h.z - s.z)}; }
    // Thrown by a blast: off the ground, through the air, and a little way along it.
    if (s.flight) { const far = u > 0 ? drift(s, u) : 0, k = hold(u, 0, s.flight); return {x: s.x + s.dx * far, z: s.z + s.dz * far, y: G / 2 * k * (s.flight - k), yaw: s.yaw + (s.spin || 0) * ease(u / s.flight)}; }
    if (s.act === 'fall') { const k = .9 * ease(u / .7) * (s.way > 0 ? 1 : -.4); return {x: s.x + Math.sin(s.yaw) * k, z: s.z + Math.cos(s.yaw) * k, y: 0, yaw: s.yaw}; }
    // He falls as anything falls, from where his hips were when he let go: the legs unfold beneath them.
    if (s.act === 'jump') { const d = descent(s, u); return {x: s.x0 + d.out, z: s.z, y: d.up, yaw: s.yaw + d.turn}; }
    return {x: s.x, z: s.z, y: 0, yaw: s.yaw};
  };
  const thing = (list, x, z, y = 0, yaw = 0, t = -99) => { const c = {moves: [{t, x, z, y, yaw}]}; list.push(c); return c; };
  // On the bed of a lorry: slid to its edge by whoever is inside just before it is wanted.
  const inside = (list, i, z, t) => { const c = thing(list, lorries[i].x, ROAD, -40); c.moves.push({t: t - 1.5, x: lorries[i].x + TAIL - 1.5, z, y: BED, yaw: -W, by: null, slide: {x: lorries[i].x + TAIL - .2, long: 1.1}}); return c; };
  const TO = (a, b) => Math.atan2(b[0] - a[0], b[1] - a[1]);
  const WHITE = [1, .97, .9], GREY = [.52, .56, .6], BROWN = [.62, .48, .34], OLIVE = [.46, .5, .36], BLUE = [.45, .52, .62], SAND = [.82, .7, .52];

  // What already lies there.
  for (const [x, z, y, a] of [[17, -7.7, 0, .05], [17.05, -7.7, .32, .1], [17, -7.05, 0, 0], [18.1, -7.6, 0, .2], [11.9, -8.6, 0, W]]) thing(crates, x, z, y, a);

  // The first gun. Beside its breech lie shells on one hand and their cases on the other.
  const AT = {
    lay: {gun: 0, part: 'top', x: .66, z: -1.0, yaw: -.78}, side: {gun: 0, part: 'legs', x: 1.7, z: -2.5, yaw: .5}, shells: {gun: 0, part: 'legs', x: -1.75, z: -2.3, yaw: -W}, cases: {gun: 0, part: 'legs', x: 1.55, z: -2.75, yaw: W},
    breech: {gun: 0, part: 'top', x: 0, z: -1.98, yaw: 0}, wait: {gun: 0, part: 'legs', x: -1.25, z: -2.9, yaw: .4}, wait2: {gun: 0, part: 'legs', x: 1.1, z: -3.0, yaw: -.4}, cord: {gun: 0, part: 'top', x: -1.5, z: -2.0, yaw: .72}
  };
  // Hands on the two wheels; on the breech.
  const WHEELS = {L: ['high', .43, 1.24, -.37, -1, 0, .3, .9, 1], R: ['low', .43, .96, -.37, -1, 0, .3, .9, .4]};
  const ammo = [0, 1, 2, 3].map(i => { const p = spot({gun: 0, part: 'legs', x: -2.32, z: -2.68 + .25 * i, yaw: 0}, 0), q = spot({gun: 0, part: 'legs', x: 2.12, z: -3.1 + .25 * i, yaw: 0}, 0), a = thing(shells, p.x, p.z, .1, W), b = thing(shells, q.x, q.z, .1, W); b.brass = true; return [a, b]; });

  // Work for the hands: `high` nought on the ground, one above his head.
  const low = {high: .05}, waist = {high: .55}, top_ = {high: 1};
  const chief = person('chief', 'elder', WHITE, 13.6, -2.7, W, {rifle: null}), second = person('second', 'fighter', GREY, 14.9, -2.9, -W);
  const GUN = TO([13.6, -2.7], [8, -5]);
  chief.till('converse', 9, W, {side: 0}).do('point', 2.6, 1.9).do('converse', 5.5, W, {side: 0}).go(12.2, -2.2).do('point', 2.4, GUN).do('hear', 2.6, GUN).go(13.6, -2.7).till('glass', 33, W + .4);
  second.till('converse', 9, -W, {side: 1}).do('look', 3, 1.9).do('converse', 5.5, -W, {side: 1}).go(16.6, -1.2).do('guard', 3, 1.2).go(19.8, -2).do('beckon', 4, 1.3).go(16.6, -1.2).chores(56, [[16.9, -6.3, 'tend', 5, Math.PI, low], [18.6, -6.4, 'drink', 4.6, 1.2], [15.6, -1.0, 'point', 2.4, .6], [16.4, -6.3, 'tend', 4, Math.PI, {high: .3}], [19.4, -1.6, 'look', 2.6, 1.5]]).go(14.9, -1.6).till('hear', 62.2, -2.4);
  // The order, and what follows from it.
  chief.till('converse', 47, W, {side: 1}).do('point', 2.6, GUN).go(12.6, -1.8).do('glass', 3.4, .6).go(13.6, -2.7).till('converse', 61.4, W, {side: 1}).do('shout', 3.6, GUN).do('glass', 4.4, W).go(11.9, -1.9).do('point', 2.2, GUN).go(13.6, -2.7).till('signal', FIRES[0] + 1.6, GUN, {drop: FIRES[0] - .35}).do('glass', 4.6, W + .1).do('point', 2, W).go(12.4, -2.1).do('shout', 2.6, GUN).go(13.6, -2.7).till('signal', FIRES[1] + 1.6, GUN, {drop: FIRES[1] - .35}).till('glass', 200, W);
  const LAYING = [['crank', 7, {grab: WHEELS}], ['eye', 3.4, {grab: WHEELS}], ['crank', 4, {grab: WHEELS}], ['eye', 2.2, {grab: WHEELS}]];
  const layer = person('layer', 'fighter', BROWN, 7, -5.74, W, {rifle: null}).work(74.6, AT.lay, LAYING).to(AT.side).on('look', FIRES[0] - 1.3, AT.side).on('ears', FIRES[0] + 1.3, AT.side).to(AT.lay).work(96, AT.lay, LAYING).to(AT.side).on('look', FIRES[1] - 1.3, AT.side).on('ears', FIRES[1] + 1.3, AT.side).to(AT.lay).work(200, AT.lay, LAYING);
  second.to(AT.cord).work(FIRES[0] - 2.4, AT.cord, [['tend', 4, waist], ['point', 1.8], ['tend', 3, {high: .4}]]).on('cord', FIRES[0] + 1.6, AT.cord, {pull: 2.36}).work(FIRES[1] - 2.4, AT.cord, [['tend', 3.4, waist], ['shout', 2.2], ['tend', 3, {high: .35}], ['look', 2.2]]).on('cord', FIRES[1] + 1.6, AT.cord, {pull: 2.36}).work(200, AT.cord, [['tend', 4, waist], ['look', 2.4]]);
  const mate = person('mate', 'fighter', OLIVE, 5.6, -3.3, -1.2);
  const shell2 = person('shell2', 'elder', BLUE, 5.1, -2.2, 2.2, {rifle: null});
  // Until then the shells are wiped, the cases set straight, a word said in between.
  { const p = spot(AT.shells, 0), q = spot(AT.cases, 0);
    mate.till('converse', 8, -1.2, {side: 0}).chores(62, [[p.x, p.z, 'tend', 8, p.yaw, low], [3.4, .7, 'smoke', 9.6, -.5], [p.x, p.z, 'tend', 6, p.yaw, {high: .2}], [9.6, -2.6, 'tend', 6, Math.PI + .3, waist], [5.4, -1.6, 'converse', 6, .6, {side: 0}]]);
    shell2.till('converse', 8, 2.2, {side: 1}).chores(61.4, [[q.x, q.z, 'tend', 7, q.yaw, low], [3.9, -1.5, 'rest', 3, 1.4], [q.x, q.z, 'tend', 5, q.yaw, {high: .2}], [6.4, -.9, 'converse', 6, -1.4, {side: 1}]]); }
  for (const [n, f] of FIRES.entries()) {
    // One takes a shell and rams it; the other sends the case after it.
    mate.to(AT.shells).on('tend', f - 12.6, AT.shells, low).take(ammo[n][0]).to(AT.breech, 'bear'); mate.on('thrust', f - 6.6, AT.breech, {push: f - 7.8}); ammo[n][0].moves.push({t: f - 6.9, gone: true}); mate.load = null; mate.to(AT.wait).on('crouch', f - 1.5, AT.wait).on('ears', f + 1.2, AT.wait).on('rest', f + 3.4, AT.wait);
    shell2.to(AT.cases).on('tend', f - 9.6, AT.cases, low).take(ammo[n][1]).to(AT.wait2, 'bear').on('bear', f - 6.1, AT.wait2).to(AT.breech, 'bear').on('thrust', f - 3.6, AT.breech, {push: f - 4.7}); ammo[n][1].moves.push({t: f - 3.9, gone: true}); shell2.load = null; shell2.to(AT.wait2).on('ears', f + 1.4, AT.wait2).on('look', f + 3, AT.wait2);
  }
  mate.till('tend', 200, undefined, low); shell2.till('tend', 200, undefined, low);
  // The fired case comes out backwards two seconds and a half later.
  const thrown = FIRES.map(f => f + 2.5);
  // Two carry crates from its lorry, there and back, until the order.
  const shell1 = person('shell1', 'fighter', SAND, TAIL + .42, -4.4, -W); shell1.do('tend', 3.6, -W, {high: .8});
  const piled = []; for (let i = 0; i < 5 && shell1.t < 60; i++) { const c = inside(crates, 0, -4.4, shell1.t); piled.push(c); shell1.turn(-W).take(c, 1.4).go(TAIL + .9, -.7).go(11 + .75 * (i % 3), -.7).turn(Math.PI).put(i > 2 ? .32 : 0).go(TAIL + .9, -.7).go(TAIL + .42, -4.4); }
  // Then the pile by the bank is brought nearer.
  shell1.go(TAIL + .9, -1.1).go(12.2, .3).do('tend', 4, Math.PI, low).go(15.8, -.9); for (const [i, x] of [[1, 14.4], [0, 15.1]]) shell1.shift(crates[i], x, -7.3, 0).do('rest', 1.8, .4); shell1.chores(200, [[20.6, -.6, 'smoke', 10, .4], [14.6, -6.6, 'tend', 5, Math.PI, low], [17.6, -6.3, 'tend', 4, Math.PI, low], [16.2, -5.9, 'lace', 4, .3]]);
  // A sentry on the bank, and the two at the flak.
  person('sentry', 'fighter', GREY, 21, -42.6, .3, {rifle: 'held'}).chores(200, [[21, -42.6, 'guard', 3.4, .3], [26, -42.2, 'guard', 2.6, .9], [31, -41.8, 'mag', 4, .5], [24, -42.4, 'guard', 3, -.4], [15, -42.8, 'guard', 3.4, -.2]]);
  const SEAT = {flak: true, x: .81, z: -2.16, yaw: 0, y: .73}, SEAT2 = {flak: true, x: -.8, z: -2.16, yaw: 0, y: .73}, FEED_ = {flak: true, x: 1.0, z: -.62, yaw: -W, y: .97};
  const STEER = {L: ['left', .79, 1.66, -1.6, 0, -.3, 1, .9], R: ['left', .63, 1.36, -1.6, 0, .3, 1, .9]}, STEER2 = {L: ['right', -.63, 1.36, -1.6, 0, .3, 1, .9], R: ['right', -.79, 1.66, -1.6, 0, -.3, 1, .9]};
  person('flak1', 'fighter', BROWN, 150.9, -88.2, 0, {rifle: null}).on('sit', 200, SEAT, {grab: STEER});
  const loader = person('flak2', 'fighter', SAND, 147.2, -87.4, 2.4, {rifle: null}), clips = [];
  loader.chores(20, [[147.2, -87.4, 'tend', 6, 1.7, waist], [148.3, -86.4, 'drink', 4.6, 2.5]]).go(144.6, -84.6);
  for (let i = 0; i < 4; i++) { const c = thing(crates, 144.2 - .6 * (i % 2), -83.6, i > 1 ? 0 : .32, .2); clips.push(c); loader.go(144.2 - .6 * (i % 2), -84.15).turn(0).take(c, i > 1 ? 0 : .3).go(147.1, -86.2 + .1 * i).turn(Math.PI).put().do(i % 2 ? 'tend' : 'rest', 2.4, undefined, low); }
  loader.chores(200, [[147.0, -86.1, 'tend', 6, Math.PI, low], [147.4, -88, 'tend', 5, 1.6, waist], [146.7, -85.4, 'converse', 6, .5, {side: 1}], [148.6, -86.2, 'tend', 4, 2.6, {high: .3}]]);

  // The column. Whoever sits inside comes to the tail and jumps.
  // Each his own way; and once he is down he calls the next one, looks about him, or eases his back.
  const LANDED = {messenger: [1, 'look', .9, .5], porter1: [2, 'beckon', 1.3, -W], porter2: [0], gun1: [3, 'beckon', 1.5, -W], gun2: [1, 'look', 1, 2.4], gun3: [2], gun4: [0, 'rest', 1.2, 1.2], bag1: [3, 'beckon', 1.4, -W], bag2: [2, 'look', .9, .8], runner: [1], rear: [3, 'look', 1.2, 2]};
  const down = (i, n, id, kind, tint, more) => {
    const x = lorries[i].x + TAIL, t = lorries[i].stop + 1.6 + n * 1.35, m = person(id, kind, tint, x, ROAD + (n % 2 ? .44 : -.42), W, {from: t - .3, ...more}), [way, act, long, yaw] = LANDED[id]; m.t = t; m.jump(x, way);
    if (act) m.go(m.x + 1.1, m.z + (n % 2 ? .8 : -.8)).do(act, long, yaw); return m;
  };
  const messenger = down(1, 0, 'messenger', 'elder', BLUE);
  messenger.go(31.9, -1.1).go(16.2, -1.5, 'run').go(14.95, -2.6).do('greet', 2, TO([14.95, -2.6], [13.6, -2.7])).till('converse', 47, undefined, {side: 0}).do('look', 3, GUN).do('rest', 3.4, -W).till('converse', 61.4, -W, {side: 0}).go(16.4, -1.9).do('hear', 3, -1.9).chores(77, [[17.2, -6.4, 'tend', 5, Math.PI, low], [16.4, -1.9, 'lace', 3.6, W]]).go(16.4, -1.9).till('ears', 81, -1.9).go(14.9, -2.6).till('converse', 98, -W, {side: 0}).go(16.4, -1.9).till('ears', 102, -1.9).till('rest', 200);
  { const t = messenger.steps.find(s => s.act === 'greet').t, i = chief.steps.findIndex(s => s.act === 'converse' && s.side === 1), late = chief.steps.splice(i); chief.steps.at(-1).end = chief.t = Math.min(chief.steps.at(-1).end, t - 2); chief.till('look', t, W).do('greet', 2, W).till('converse', late[0].end, W, {side: 1}); chief.steps.push(...late.slice(1)); chief.t = late.at(-1).end; }
  // Unloading the first, stacking by the road; then the stack is lashed and the lorry seen to.
  for (const [n, id, kind, tint, z] of [[1, 'porter1', 'fighter', WHITE, -5.75], [2, 'porter2', 'fighter', OLIVE, -4.25]]) {
    const m = down(1, n, id, kind, tint), x = lorries[1].x + TAIL + .42;
    m.go(x + 1.3, z).go(x, z).do('tend', .4 + 1.2 * (n - 1), -W, {high: .8});
    for (let i = 0; i < 6 && m.t < 90; i++) { const c = inside(crates, 1, z, m.t + .4 * (i % 2)), place_ = 37 + .62 * (i % 3) + (n > 1 ? 2.4 : 0); if (i % 2) m.do('tend', .7, -W, {high: .8}); m.turn(-W).take(c, 1.4).go(place_, -2.55).turn(0).put(i > 2 ? .32 : 0); if (i % 3 === 1) m.do('rest', 1.8, .4 - .8 * (n - 1)); m.go(x + .4, z).go(x, z); }
    m.chores(200, n > 1 ? [[38, -2.6, 'tend', 5, 0, low], [40.4, -2.6, 'tend', 4, 0, {high: .3}], [36, -1.4, 'drink', 4.6, 1.2]] : [[27.8, -6.95, 'kick', 4, 0], [31.6, -8.3, 'smoke', 10, 1.1], [29.4, -7.0, 'tend', 5, 0, top_], [25.4, -7.0, 'tend', 4, 0, top_], [30.9, -8, 'look', 2.6, 1.3]]);
  }
  // The other howitzer: off its hook, legs apart, and round. Two have it by the muzzle, two take
  // a leg each, then three lean on the barrel while one brings it round with his arms.
  const EDGE = {hookL: {gun: 1, part: 'top', x: .52, z: 3.55, yaw: -W}, hookR: {gun: 1, part: 'top', x: -.52, z: 3.55, yaw: W}, legL: {gun: 1, part: 'left', x: 2.93, z: 1.04, yaw: -.524}, legR: {gun: 1, part: 'right', x: -2.93, z: 1.04, yaw: .524},
    pushA: {gun: 1, part: 'top', x: .6, z: 3.66, yaw: -W, round: 3.66}, pushB: {gun: 1, part: 'top', x: .6, z: 2.86, yaw: -W, round: 2.86}, pull: {gun: 1, part: 'top', x: -.62, z: 3.6, yaw: W, round: -3.6}, lay: {...AT.lay, gun: 1}};
  const bar = (x, z, y = 1.02) => ({L: ['tube', x * .055, y, z - .17 * x, -x, 0, 0, .7], R: ['tube', x * .055, y, z + .17 * x, -x, 0, 0, .7]});
  const legs = (part, s) => ({L: [part, s * 2.62 - .1, .4, 1.51 + .17 * s, 0, -1, 0, .7], R: [part, s * 2.62 + .1, .4, 1.51 - .17 * s, 0, -1, 0, .7]});
  const crew = [['gun1', 'fighter', BROWN], ['gun2', 'fighter', GREY], ['gun3', 'elder', SAND], ['gun4', 'fighter', WHITE]].map(([id, kind, tint], n) => down(2, n, id, kind, tint));
  crew[0].go(60.7, -1.9).to(EDGE.hookL).on('haul', 45.2, EDGE.hookL, {grab: bar(1, 3.55)}).to(EDGE.legR, 'run').on('haul', 51.2, EDGE.legR, {grab: legs('right', -1)}).to(EDGE.pushA, 'run').on('push', 60.5, EDGE.pushA, {grab: bar(1, 3.66)});
  crew[1].go(60.7, -7.9).to(EDGE.hookR).on('haul', 45.2, EDGE.hookR, {grab: bar(-1, 3.55)}).to(EDGE.legL, 'run').on('haul', 51.2, EDGE.legL, {grab: legs('left', 1)}).to(EDGE.pushB, 'run').on('push', 60.5, EDGE.pushB, {grab: bar(1, 2.86)});
  crew[2].go(60.6, -1.5).do('beckon', 3, 2.2).chores(50.4, [[62.4, -1.2, 'point', 2.4, 2.6], [64.6, -1, 'shout', 2.6, Math.PI], [61.4, -1.4, 'talk', 3, 2.2]]).to(EDGE.pull, 'run').on('push', 60.5, EDGE.pull, {grab: bar(-1, 3.6)});
  crew[3].go(60.8, -8.6).go(66.4, -9.3).do('shout', 2.6, -.6).chores(51.6, [[67.4, -8.4, 'tend', 4, -1.2, low], [66.4, -9.3, 'shout', 2.2, -.6]]).go(66.4, -9.3).do('beckon', 4, -.5).go(68.2, -7.6).till('beckon', 60.6, -1.1);
  crew[0].go(63, -2.2).go(62, -3.4).to(EDGE.lay).work(200, EDGE.lay, LAYING);
  crew[1].go(67.5, -8.8).chores(200, [[66.6, -6.6, 'tend', 6, -.9, waist], [65.4, -7.7, 'tend', 5, -.4, low], [70.4, -8.5, 'smoke', 10, 1.4], [62.2, -7.7, 'tend', 6, .4, waist], [61.4, -8.2, 'look', 2.4, 1.4]]);
  for (const [m, z, k] of [[crew[2], -4.3, 0], [crew[3], -5.7, 1]]) for (let i = 0; i < 3; i++) {
    const x = 56 + TAIL + .42; m.go(66, k ? -8.9 : -.8).go(x + .5, k ? -8.9 : -.8).go(x, z); const c = inside(crates, 2, z, m.t); m.turn(-W).take(c, 1.4).go(x + .5, k ? -8.9 : -.8).go(68.4 + .6 * i, k ? -8.9 : -.8).turn(k ? 0 : Math.PI).put(); if (i === 1) m.do('rest', 1.6, .8);
  }
  crew[2].chores(200, [[69, -.8, 'tend', 5, Math.PI, low], [66.5, -1.0, 'drink', 4.6, .6], [62.2, -2.2, 'tend', 5, 2.4, waist]]); crew[3].chores(200, [[69, -8.9, 'tend', 5, 0, low], [70.8, -7.4, 'lace', 4, 1.2], [68.3, -9, 'tend', 4, 0, low]]);
  // Sandbags out of the third for a wall towards the plain.
  for (const [n, id, kind, tint, z] of [[0, 'bag1', 'fighter', OLIVE, -5.7], [1, 'bag2', 'elder', GREY, -4.3]]) {
    const m = down(3, n, id, kind, tint), x = lorries[3].x + TAIL + .42;
    m.go(x + 1, z).go(x, z);
    for (let i = 0; i < 6 && m.t < 112; i++) { const b = inside(bags, 3, z, m.t); m.turn(-W).take(b, 1.4).go(91.4 + .66 * (i % 3) + n * 2.1, -1.35).turn(0).put(i > 2 ? .2 : 0); if (i % 2) n ? m.do('tend', 1.6, 0, low) : m.go(95.6, -.9).do('smoke', 8.8, .5); m.go(x + .7, -3 - 1.1 * n).go(x, z); }
    m.chores(200, [[91.6 + 2 * n, -1.4, 'tend', 5, 0, low], [92.4 + 2 * n, -1.7, n ? 'drink' : 'lace', 4.4, .3]]);
  }
  // Two off the last: one takes the way to the flak, one walks up and down behind the column.
  const runner = down(4, 0, 'runner', 'fighter', BLUE); runner.go(119.5, -8.6).do('talk', 2, 2).go(120, -12).go(134, -52).go(146.2, -84.4).do('converse', 7, Math.PI, {side: 0}).chores(200, [[148, -92.6, 'tend', 5, .8, waist], [145.4, -86.2, 'tend', 5, .4, low], [146.2, -84.4, 'converse', 6, Math.PI - .4, {side: 0}]]);
  const rear = down(4, 1, 'rear', 'fighter', BROWN, {rifle: 'held'}); rear.go(121, -2.2).chores(200, [[121, -2.2, 'guard', 3, W], [124.4, -5, 'look', 2.6, W], [121.4, -8.4, 'mag', 4, 2.2], [117.6, -8, 'tend', 4, -.3, low]]);

  // ---- the alarm ----------------------------------------------------------
  const by = id => cast.find(m => m.id === id), SOUTH = 0;
  // Until then nobody is a post: whoever is long at one place takes a step or two and comes back,
  // backwards as one does who goes on listening, or turns round and paces if he only keeps watch.
  const LONG = new Set(['converse', 'guard', 'rest', 'hear', 'look', 'talk', 'glass']);
  for (const m of cast) m.steps.splice(0, m.steps.length, ...m.steps.flatMap((s, n) => {
    const long = s.end - s.t; if (s.on || s.x1 != null || s.track != null || s.t > ALARM || long < 3 || !LONG.has(s.act)) return [s];
    const out = [], c = i => men.chance(i + 31 * n, m.k + 12); let t = s.t, away = 0;
    for (let i = 0; ; i++) {
      const stay = (s.act === 'guard' ? 1.7 : 2.2) + 2.6 * c(i), left = s.end - t; if (left < stay + 2.4) { if (away) { const e = Math.min(.95, left * .4); out.push({...s, act: 'walk', t, end: t + e, x: s.x + away * Math.sin(s.yaw), z: s.z + away * Math.cos(s.yaw), x1: s.x, z1: s.z, far: -away, yaw: s.yaw}); t += e; } out.push({...s, t}); return out; }
      const x = s.x + away * Math.sin(s.yaw), z = s.z + away * Math.cos(s.yaw), to = away ? 0 : (/converse|talk|hear/.test(s.act) ? -1 : c(i + 9) < .5 ? -1 : 1) * (.32 + .3 * c(i + 5)), e = .55 + Math.abs(to - away) * .9;
      out.push({...s, t, end: t + stay, x, z, yaw: s.yaw}); t += stay;
      out.push({...s, act: 'walk', t, end: t + e, x, z, x1: s.x + to * Math.sin(s.yaw), z1: s.z + to * Math.cos(s.yaw), far: to - away, yaw: s.yaw}); t += e; away = to;
    }
  }));
  // Rifles: the battery's lean on the rail by the gap, the others' in the tail of the lorry they came on.
  for (const [i, id] of ['second', 'chief', 'shell1', 'mate'].entries()) { const x = 19.8 + .58 * i; by(id).rack = {x, z: -9.5, y: 0, lean: -.24, sx: x, sz: -8.95, yaw: Math.PI, high: .45}; }
  for (const [i, ids] of [[1, ['messenger', 'porter1', 'porter2']], [2, ['gun2', 'gun4', 'gun3', 'gun1']], [3, ['bag1', 'bag2']]]) for (const [n, id] of ids.entries()) { const side = n % 2 ? 1 : -1, z = side * (.98 - .3 * (n >> 1)); by(id).rack = {lorry: i, x: TAIL - .3, z: ROAD + z, y: BED, lean: side * .1, sx: lorries[i].x + TAIL + .5, sz: ROAD + z * .9, yaw: -W, high: 1.5}; }
  for (const m of cast) if (m.rack) m.rifle = 'racked';
  const flee = (id, after, first, long, path = [], gait = 'sprint') => { const who = by(id), full = who.steps.find(s => s.end > ALARM)?.load, m = who.cut(ALARM + (full ? Math.min(after, .3 + .12 * after) : after)); if (first) m.do(first, long, SOUTH + .1 * Math.sin(after * 9)); if (m.rack && id !== 'gun1') m.fetch(); for (const [x, z] of path) m.go(x, z, gait); return m; };
  // From one place to the next: a few bursts on one knee, on his feet or on his belly, then up and
  // away before he is found. At the lead while it is the lead that shoots, then at the one coming.
  const fight = (m, places, until = 200) => {
    for (let n = 0; m.t < until; n++) { const [x, z, act, long] = places[n % places.length]; m.go(x, z, n && Math.hypot(x - m.x, z - m.z) < 8 ? 'duck' : 'sprint').shoot(act, long, m.t > 131 ? 1 : 0); if (n % 2 === 1) m.do('reload', 2.2, m.yaw); }
    m.places = places; return m;
  };
  const die = (m, t, act, way = 1) => { m.cut(t); m.do(act, 99, m.yaw, {way}); m.dead = t; };
  // Gaps in the far rail at x 13 to 19 and 69 to 75 let them through to the breastworks. Everybody
  // who has no gun to serve runs for his rifle first, all at once and in each other's way.
  flee('sentry', .1, 'shout', 4); fight(by('sentry'), [[22, -42.4, 'aim', 4], [27, -41.8, 'kneel', 5], [18, -42.8, 'kneel', 6]]);
  const W1 = -23.95, W2 = -22.95, W3 = -27.95, W4 = -24.95, W5 = -24.95;
  flee('second', .4, 'shout', 1.1, [[16.4, -9.6], [14.6, W1]]); fight(second, [[10.8, W1, 'kneel', 5], [9.2, W1, 'aim', 3.4], [11, W1, 'kneel', 4]]);
  flee('chief', .9, 'look', 1.3).do('shout', 1.6, .6).go(17, -9.6, 'sprint').go(17.6, W2, 'sprint'); fight(chief, [[21.2, W2, 'aim', 3], [22.6, W2, 'kneel', 4.4], [21, W2, 'kneel', 4]]);
  flee('messenger', 1.2, 'look', .9, [[24, -7.8], [15.4, -9.2], [13.8, W1 - .2]]); fight(messenger, [[5.8, W1, 'kneel', 6], [7.4, W1, 'aim', 3], [6, W1, 'kneel', 5]]);
  flee('layer', 2.6, 'look', 1.2).to(AT.lay, 'run').on('crank', 114.6, AT.lay, {grab: WHEELS}); layer.go(5.4, -7.4, 'sprint').go(12, -8.6, 'sprint').go(19, -9, 'sprint').go(33, -8.8, 'sprint').go(70, -8.8, 'sprint');
  flee('mate', 1.7, 'shout', 1, [[17.8, -9.4], [18.2, W3]]); fight(mate, [[34.2, W3, 'kneel', 5], [36, W3, 'aim', 3], [34, W3, 'kneel', 4]]);
  flee('shell1', 1.4, 'look', 1.2, [[18, -9.6], [18.4, W2 - .3]]); fight(shell1, [[24.8, W2, 'kneel', 5], [26.3, W2, 'aim', 3], [25, W2, 'kneel', 5]]);
  flee('shell2', 3.1, 'look', 1.8).chores(112.4, [[4.2, -2.2, 'crouch', 2, .3], [5.2, -1.4, 'shout', 1.8, 1.4]], 'duck').go(4.8, -8.8, 'sprint').go(14, -8.8, 'sprint').go(13.2, -24, 'sprint');
  flee('porter1', 1, 'look', 1, [[29, -8.4], [18.4, -9], [18.6, W3 + .6]]); fight(by('porter1'), [[30.2, W3, 'kneel', 5], [31.9, W3, 'aim', 3], [30.4, W3, 'kneel', 5]]);
  flee('porter2', 2, 'shout', .9, [[33, -8.7], [69.6, -8.8], [69.4, W4]]); fight(by('porter2'), [[65.8, W4, 'kneel', 6], [64, W4, 'aim', 3], [65.6, W4, 'kneel', 4]]);
  flee('gun1', 1.8, 'look', 1.4, []).to(EDGE.lay, 'run').on('crank', 121, EDGE.lay, {grab: WHEELS}); by('gun1').fetch().go(62, -7.9, 'sprint').go(72, -9.2, 'sprint').go(74.4, W5, 'sprint'); fight(by('gun1'), [[82.2, W5, 'kneel', 5], [84, W5, 'aim', 3], [82, W5, 'kneel', 5]]);
  flee('gun2', 2.4, 'shout', 1.4); fight(by('gun2'), [[67.2, -8.5, 'kneel', 4], [69.2, -8.7, 'aim', 2.6]], 128.6); by('gun2').go(71, -9, 'sprint').go(70.6, -30, 'sprint');
  flee('gun3', 1.1, 'look', .8, [[61.4, -1.4], [68, -.9], [71, -8.9], [69, W4 - .3]]); fight(by('gun3'), [[61.6, W4, 'kneel', 6], [59.8, W4, 'aim', 3], [61.4, W4, 'kneel', 5]]);
  flee('gun4', 1.6, 'look', 1.1, [[61.4, -8.6], [72, -9], [74, W5 + .2]]); fight(by('gun4'), [[78.2, W5, 'kneel', 4], [80, W5, 'aim', 3], [78.4, W5, 'kneel', 5]]);
  // Two take cover behind the lorries, which is where the missiles go.
  flee('bag1', 1.2, 'look', 1.1, [[87.6, -8.3]]); fight(by('bag1'), [[86.8, -8.1, 'aim', 3], [85.2, -8.2, 'kneel', 3.4], [87.4, -8.1, 'kneel', 4]]);
  flee('bag2', 2.2, 'shout', 1, [[88, -8.4], [97, -8.6], [108, -8.6]]); fight(by('bag2'), [[116.8, -8.2, 'kneel', 4], [109.4, -8.3, 'aim', 3], [117.4, -8.4, 'kneel', 4]]);
  flee('rear', .6, 'look', 2).do('shout', 3, 2.2).go(125, -8, 'sprint'); fight(rear, [[133, -40, 'kneel', 4], [139, -58, 'aim', 3], [149.4, -85.6, 'kneel', 6], [151.4, -85.2, 'aim', 5]]);
  flee('runner', .8, 'shout', 2.4, [[149, -87.4]]).to(SEAT2, 'run').on('sit', 200, SEAT2, {grab: STEER2});
  // The clips lie ready by the gun: from now on nobody carries a crate.
  flee('flak2', .5, 'look', 1.2);
  { loader.go(148.6, -87.8, 'sprint').to(FEED_, 'run').work(131, FEED_, [['tend', 2.4, waist], ['look', 1.6]]);
    for (const t of [136, 141]) loader.on('thrust', t - 1.4 + .9, FEED_, {push: t - .6, clip: true}).on('thrust', t + 1.2, FEED_, {push: t - .6}).on('ears', t + 3, FEED_); loader.work(200, FEED_, [['tend', 2.4, waist], ['ears', 1.6]]); }
  // Breastworks of bags towards the road: [from x, to x, z].
  const walls = REGISTRY.desertBanks;
  // Those it catches: some are thrown down, some are torn apart.
  die(shell2, 119.5, 'torn'); die(layer, 119.9, 'torn'); die(mate, 126.3, 'fall', 1); die(by('gun2'), 131.0, 'torn');
  die(loader, 143.95, 'torn'); die(runner, 144.25, 'torn'); die(by('flak1'), 148.9, 'fall', -1);
  // When a rocket arrives, from how far off it was let go.
  for (const q of rockets) { const h = helicopter(1, q.t), far = Math.hypot(h.x - q.x, h.y, h.z - q.z) - 3; q.to = q.t + (-70 + Math.sqrt(4900 + 760 * far)) / 380; }

  // ---- blasts -------------------------------------------------------------
  // [t, x, z, r]: within r of it nobody lives; out to twice that they are thrown down and get up again.
  // Whoever lies there already is flung once more, or goes to pieces.
  const along = (s, u) => { const k = s.knots; if (!k) return [mix(s.a[0], s.b[0], u), mix(s.a[1], s.b[1], u)]; let i = 1; while (i < k.length - 1 && k[i][0] < u) i++; const [a, b] = [k[i - 1], k[i]], f = hold((u - a[0]) / Math.max(.001, b[0] - a[0])); return [mix(a[1], b[1], f), mix(a[2], b[2], f)]; };
  const DOWN = new Set(['fall', 'hurl', 'toss', 'torn', 'charred']), gone_ = m => m.dead != null, now = (m, t) => line(m.steps.find(s => t < s.end) || m.steps.at(-1), t);
  function hurl(m, t, dx, dz, v, up, long = 99) {
    const at = now(m, t), l = Math.hypot(dx, dz) || 1, away = Math.atan2(dx, dz), way = long < 9 || Math.cos(at.yaw - away) > 0 ? 1 : -1; m.cut(t);
    m.do('hurl', long, way > 0 ? away : away + Math.PI, {dx: dx / l, dz: dz / l, v, flight: 2 * up / G, way}); const end = line(m.steps.at(-1), m.t); m.x = end.x; m.z = end.z; return m;
  }
  const kill = (m, t, act, dx, dz, v, up) => { if (act === 'torn') { m.cut(t); m.do('torn', 99, m.yaw, {dx, dz}); } else hurl(m, t, dx, dz, v, up); m.dead = t; };
  function shake([t, x, z, r]) {
    cast.forEach((m, i) => {
      if (m.steps[0].t > t || m.steps.at(-1).act === 'torn' && m.dead <= t) return;
      const at = now(m, t), dx = at.x - x, dz = at.z - z, d = Math.hypot(dx, dz), k = d / r, c = men.chance(i + 11, t); if (k > 3.4) return;
      // Near enough to frighten: he does not stay where the next one may come down.
      if (k > 2) { const s = m.steps.find(q => t < q.end); if (!gone_(m) && m.places && r > 1.5 && SHOOTS.has(s?.act) && !(m.moved > t - 3)) { m.cut(t + .16 + .3 * c); elsewhere(m, t, x, z); } return; }
      if (gone_(m)) { // a body
        if (m.dead > t || k > 1.5) return; if (k < .45 && r > 1.5) { m.cut(t); m.do('torn', 99, m.yaw, {dx, dz}); return; }
        const was = m.steps.at(-1), l = d || 1, f = 1.5 - k; m.cut(t); m.do('toss', 99, was.yaw + (was.spin || 0), {dx: dx / l, dz: dz / l, v: (1.5 + 2.6 * c) * f * Math.min(1.6, r / 3), flight: 2 * (1.6 + 2.6 * f) * Math.min(1.5, Math.max(.5, r / 3.4)) / G, way: was.way, spin: (c - .5) * 4 * f}); return;
      }
      if (at.y > .5) return;
      if (k < .36) return kill(m, t, 'torn', dx, dz);
      if (k < 1) return kill(m, t, 'hurl', dx, dz, mix(6.5, 3, k) * Math.min(1.35, .55 + r / 8), mix(5, 2.6, k) * Math.min(1.25, .6 + r / 9));
      // Knocked off his feet; he is up again at once and away, bent low, to other cover.
      if (!m.places) return; hurl(m, t, dx, dz, 2.6 * (2 - k) + .8, 1.5 + (2 - k), .85 + .2 * c); m.do('crouch', .34, m.yaw); elsewhere(m, t, x, z);
    });
    // What stands about is knocked over with them.
    for (const c of [...crates, ...bags]) { const a = c.moves.findLast(q => q.t <= t); if (!a || a.by || a.gone || !(a.y > -.1 && a.y < .6) || c.moves.at(-1) !== a) continue; const dx = a.x - x, dz = a.z - z, d = Math.hypot(dx, dz); if (d > 1.7 * r) continue; const f = (1.9 - d / r) * Math.min(1.4, r / 4), l = d || 1; c.moves.push({t, x: a.x + dx / l * 2.4 * f, z: a.z + dz / l * 2.4 * f, y: 0, yaw: a.yaw + 2 * f, from: a, arc: 1.3 * f, long: .5 + .35 * f}); }
  }
  // The nearest place behind something that is not where he was, nor where it went off, nor taken.
  function elsewhere(m, t, x, z) {
    const spots = walls.flatMap(([a, b, w]) => [a + 1.2, (a + b) / 2, b - 1.2].map(q => [q, w - .95])).filter(([a, b]) => Math.hypot(a - m.x, b - m.z) > 2.6 && Math.hypot(a - x, b - z) > 4.5 && !cast.some(o => o !== m && !gone_(o) && (o.post && Math.hypot(o.post[0] - a, o.post[1] - b) < 1.3 || o.steps.some(q => { if (q.end < t) return false; const at = line(q, Math.min(q.end, 999)); return Math.abs(at.x - a) < 1.5 && Math.abs(at.z - b) < .9; }))));
    const [a, b] = spots.sort((p, q) => Math.hypot(p[0] - m.x, p[1] - m.z) - Math.hypot(q[0] - m.x, q[1] - m.z))[0] || [m.x + 4, m.z]; m.moved = t; m.post = [a, b];
    fight(m, [[a, b, 'kneel', 3.4], [a + .8, b, 'aim', 2.4], [a - .7, b, 'kneel', 4]]);
  }
  // Burning fuel comes down on him. With it on his back he runs, turning this way and that, until he
  // falls; covered in it he goes down where he is. Either way he rolls about, and burns.
  function alight(m, t, {run, roll}) {
    if (gone_(m) || m.steps.at(-1).act === 'torn') return; m.cut(t); const x = m.x, z = m.z, c = men.chance(m.k, 4); m.alight = {t, back: !!run, x, z};
    if (run) { const dx = run[0] - x, dz = run[1] - z, l = Math.hypot(dx, dz) || 1; for (const [u, off] of [[.34, 1.3], [.68, -1.1], [1, 0]]) m.go(x + dx * u - dz / l * off * (c > .5 ? 1 : -1), z + dz * u + dx / l * off * (c > .5 ? 1 : -1), 'flail'); }
    m.alight.down = m.t; m.do('writhe', roll, m.yaw + (run ? 0 : .8 - 1.6 * c)); m.dead = m.t; m.do('charred', 99, m.yaw);
  }
  const volleys = [], torn = [], cries = [];
  // Once it is known where every round lands: who is hit by what, in the order in which it comes.
  function settle(hits) {
    const all_ = [...hits, ...missiles.map(q => [q.to, q.x, ROAD + 1.5, 7.5]), ...rockets.map(q => [q.to, q.x, q.z, 4.2])].sort((a, b) => a[0] - b[0]), last = strafes[0].t;
    const caught = REGISTRY.desertDumps.flatMap(d => (d.burn || []).map(q => ({...q, t: d.t + d.whole + q.after, m: cast.find(m => m.id === q.id)}))).sort((a, b) => a.t - b.t), spared = new Set(caught.filter(q => q.t >= last).map(q => q.m));
    for (const b of all_) { while (caught[0]?.t < Math.min(last, b[0])) { const q = caught.shift(); alight(q.m, q.t, q); } if (b[0] < last) shake(b); }
    for (const q of caught) alight(q.m, q.t, q);
    // Its gun goes from one man to the next as they lie along the bank.
    for (const s of strafes) {
      // The last burst is for whoever is left by then, wherever he has got to.
      if (s === strafes.at(-1)) { const left = cast.find(m => !gone_(m)); if (left) { const at = now(left, s.t + s.long / 2); s.a = [at.x - 2, at.z + 1]; s.b = [at.x + 2, at.z - 1]; } }
      const met = []; for (const m of cast) { if (gone_(m) || spared.has(m)) continue; let u = 0, at; for (let i = 0; i < 12; i++) { at = now(m, s.t + u * s.long); u = hold((at.x - s.a[0]) / (s.b[0] - s.a[0] || 1), -1, 2); } if (u >= 0 && u <= 1 && at.z < -18 && at.z > -46) met.push([u, at.x, at.z, m]); }
      met.sort((a, b) => a[0] - b[0]); s.knots = [[0, ...s.a], ...met, [1, ...s.b]];
      for (const [u, , , m] of met) { const t = s.t + u * s.long + .03, h = helicopter(1, t), at = now(m, t); kill(m, t, men.chance(m.k, 5) < .55 ? 'torn' : 'hurl', at.x - h.x + 3 * (men.chance(m.k, 8) - .5), at.z - h.z, 2.4, 1.9); }
    }
    for (const m of cast) if (gone_(m)) for (const s of m.steps) if (s.t >= m.dead) s.dead = true;
    arrange(); asides.clear(); partings = null; when = NaN;
    volleys.push(...cast.flatMap(m => m.steps.flatMap(s => (s.shots || []).filter(t => t < s.end - .05).map(t => ({t, m})))).sort((a, b) => a.t - b.t));
    torn.push(...cast.flatMap(m => m.steps.filter(s => s.act === 'torn').map(s => ({t: s.t, m, yaw: s.yaw, dx: s.dx, dz: s.dz}))));
    // Who raises his voice, and when: for the ear.
    for (const m of cast) if (m.alight) for (let t = m.alight.t + .12, i = 0; t < m.dead - 1.4; t += 1.25 + .5 * men.chance(m.k, i++)) cries.push({t, m, loud: true, pain: 1 - .6 * Math.max(0, (t - m.alight.down) / (m.dead - m.alight.down))});
    cries.push(...cast.flatMap(m => m.steps.flatMap(s => s.act === 'shout' || s.act === 'signal' ? Array.from({length: Math.max(1, Math.ceil((s.end - s.t) / 3.4))}, (_, i) => ({t: s.t + .1 + i * 3.4, m, loud: true})) : /converse|talk/.test(s.act) && s.side !== 1 ? Array.from({length: Math.ceil((s.end - s.t) / 4.6)}, (_, i) => ({t: s.t + i * 4.6, m, loud: false})) : [])).filter(c => c.t < 200).sort((a, b) => a.t - b.t));
  }

  // ---- one movement out of many steps -------------------------------------
  // Nothing he does begins where the last thing has ended: half of `h` seconds before he is done
  // with the one he is already on his way into the next, both going on meanwhile.
  const AFOOT = new Set(['walk', 'run', 'sprint', 'bear', 'duck', 'crawl', 'flail']), SHOOTS = new Set(['aim', 'kneel', 'belly']), READY = new Set(['reload', 'mag', 'run', 'sprint', 'duck', 'crawl', 'crouch', 'prone', 'look']), BUSY = new Set(['bear', 'lift', 'lower', 'push', 'crank', 'fall', 'hurl', 'toss', 'shout', 'jump', 'tend', 'rest', 'point', 'beckon', 'greet', 'smoke', 'drink', 'lace', 'kick', 'flail', 'writhe', 'charred']);
  const FLAT = new Set(['prone', 'belly', 'crawl', 'hurl']);
  const SWIFT = {writhe: .2, flail: .14, charred: .3, fall: .07, hurl: .05, toss: .03, torn: .01, jump: .05, thrust: .22, belly: .4, prone: .4, kneel: .34, aim: .3, crawl: .4};
  function arrange() {
    for (const m of cast) {
      let gone = 0, yaw = m.steps[0].yaw; m.steps.forEach((s, i) => {
        const b = m.steps[i - 1], long = s.end - s.t; s.gone = gone; if (s.x1 != null) gone += s.far;
        const now_ = line(s, s.t).yaw; yaw = s.yawed = yaw + near(yaw, now_); if (s.spin) yaw += s.spin;
        s.h = !b ? 0 : Math.min(SWIFT[s.act] ?? (s.act === 'sprint' || b.act === 'sprint' ? .34 : SWIFT[b.act] === .4 || b.act === 'hurl' || b.J?.way === 2 ? .45 : .29), .62 * long + .02, .62 * (b.end - b.t) + .02);
		if (b?.act === 'lower')
			s.h = Math.min(s.h, .11);
        s.flat = +!!(b && FLAT.has(b.act)); s.armed = m.rifle && (!m.rack || s.t >= m.taken - .5) && +(s.fetch || SHOOTS.has(s.act) || (m.rifle === 'held' ? !BUSY.has(s.act) : s.t > ALARM && READY.has(s.act)));
      });
    }
  }
  // Which steps are in it at t, and how far each has taken over from those before it.
  function among(m, t) {
    let i = m.steps.findIndex(s => t < s.end); if (i < 0) i = m.steps.length - 1; let j = i; while (j > 0 && i - j < 3 && t < m.steps[j].t + m.steps[j].h) j--;
    const out = [[m.steps[j], 1]]; for (j++; j < m.steps.length; j++) { const s = m.steps[j], f = s.h ? ease((t - s.t + s.h) / (2 * s.h)) : +(t >= s.t); if (f <= 0) break; if (f >= 1) out.length = 0; out.push([s, f]); }
    return out;
  }
  function root(m, t, parts = among(m, t)) {
    let r = null; for (const [s, f] of parts) {
      const a = line(s, t), yaw = s.yawed + (s.spin ? a.yaw - s.yaw : near(s.yawed, a.yaw)), gone = s.gone + (s.x1 != null ? s.far * (t - s.t) / Math.max(.001, s.end - s.t) : 0), armed = s.armed || 0, mounted = +!!s.on?.flak;
      r = r ? {x: mix(r.x, a.x, f), y: mix(r.y, a.y, f), z: mix(r.z, a.z, f), yaw: mix(r.yaw, yaw, f), gone: mix(r.gone, gone, f), armed: mix(r.armed, armed, f), mounted: mix(r.mounted, mounted, f)} : {...a, yaw, gone, armed, mounted};
    }
    const s = parts.reduce((a, b) => b[1] > .5 ? b : a)[0]; r.act = s.act; r.on = s.on; r.step = s;
    r.seen = t >= (m.from ?? -99) && !(s.act === 'torn' && t > s.t);
    // Over a leg of the gun he lifts his feet.
    if (s.on?.round && Math.abs(s.on.round) < 3.3) { const a = howitzer(1, t).swing; r.y = .26 * Math.max(...[0, 1, 2].map(n => Math.exp(-((near(a + Math.atan2(s.on.x, s.on.z), Math.PI / 3 * (2 * n - 1)) * s.on.round / .42) ** 2)))); }
    return r;
  }
  // How he holds himself in a step at t, having come `gone` metres.
  const {acts, walk, run, sprint, blend} = men;
  function posture(m, s, t, gone) {
    const u = t - s.t, v = u + s.h + s.flat;
    if (s.track != null) {
      const h = helicopter(s.track, t), up = hold(Math.atan2(h.y - 1.4, Math.hypot(h.x - s.x, h.z - s.z)) + (s.act === 'belly' ? .02 : 0), 0, .95), last = s.shots.findLast(q => q <= t), kick = last == null ? 0 : Math.exp(-(t - last) * 24);
      return acts[s.act](s.act === 'belly' ? v : t, m.k, s.act === 'belly' ? Math.min(.5, up) : up, kick);
    }
    switch (s.act) {
      case 'walk': return walk(gone); case 'run': return run(gone); case 'sprint': return sprint(gone); case 'duck': case 'crawl': case 'flail': return acts[s.act](gone, m.k); case 'writhe': return acts.writhe(u, m.k, s.end - s.t); case 'charred': return acts.charred(m.k); case 'bear': return acts.bear(s.on ? 0 : gone + .01);
      case 'push': return acts.push(s.on.round * (Math.PI - howitzer(1, t).swing) + 9, m.k);
      case 'haul': return acts.haul(s.on.part === 'top' ? .01 : 9 - 3 * howitzer(1, t).spread, m.k);
      case 'thrust': return acts.thrust((t - s.push) / .55);
      case 'lift': return acts.lift((u - .06) / (s.end - s.t - .06), s.high || 0); case 'lower': return acts.lift(1 - u / (s.seat.t - s.t), s.high || 0);
      case 'jump': return acts.jump(u, s.J, m.k, descent(s, u)); case 'smoke': case 'drink': case 'kick': return acts[s.act](u, m.k); case 'lace': return acts.lace(u, m.k, s.end - s.t); case 'mag': return acts.mag(u, m.k); case 'reload': return acts.reload(t, u, m.k); case 'greet': return acts.greet(u, m.k, s.end - s.t); case 'fall': return acts.fall(u, s.way); case 'torn': return acts.fall(0, 1);
      case 'hurl': return acts.hurl(u, m.k, s.way, s.flight); case 'toss': return acts.toss(u, m.k, s.way, s.flight);
      case 'cord': return acts.cord(u, m.k, s.pull); case 'signal': return acts.signal(v, m.k, s.drop - s.t + s.h);
      case 'converse': return acts.converse(t, m.k, s.side); case 'tend': return acts.tend(t, m.k, s.high);
      case 'stand': case 'talk': case 'hear': case 'guard': case 'crank': case 'sit': case 'eye': return acts[s.act](t, m.k);
      default: return acts[s.act](v, m.k);
    }
  }
  // Nobody walks through another: who meets one coming keeps to his right, who passes one at
  // work goes round him on the side he is on already.
  const TICK = .1, asides = new Map(), LIES = new Set(['fall', 'hurl', 'toss', 'torn', 'crawl', 'writhe', 'charred']);
  // How far each steps aside for the others, ten times a second; not where he has come to a gun or a load.
  function aside(n) {
    if (asides.has(n)) return asides.get(n);
    const t = n * TICK, raw = cast.map(o => root(o, t)), out = raw.map((a, i) => {
      if (!a.seen || !AFOOT.has(a.act) || a.on) return 0;
      const next = cast[i].steps.find(s => t + .45 < s.end); if (next && (next.on || !AFOOT.has(next.act))) return 0;
      const sx = Math.sin(a.yaw), sz = Math.cos(a.yaw); let off = 0;
      raw.forEach((b, j) => {
        if (i === j || !b.seen || b.y > 1 || LIES.has(b.act)) return;
        const dx = b.x - a.x, dz = b.z - a.z, lat = dx * -sz + dz * sx, far = Math.hypot(dx, dz); if (far > 2.4) return;
        if (AFOOT.has(b.act)) { if (sx * Math.sin(b.yaw) + sz * Math.cos(b.yaw) < .5) off += (lat > 0 ? -1 : 1) * Math.max(0, .9 - Math.abs(lat)) / 2 * ease((2.4 - far) / .9); else if (far < 1.3) off += (lat > 0 || lat === 0 && i > j ? -1 : 1) * .42 * ease(hold((1.3 - far) / .7)); }
        else off += (lat > 0 ? -1 : 1) * Math.max(0, .62 - Math.abs(lat)) * ease((1.7 - Math.abs(dx * sx + dz * sz)) / .9);
      });
      off = hold(off, -.8, .8); return [-sz * off, sx * off];
    });
    if (asides.size > 400) asides.clear(); asides.set(n, out); return out;
  }
  // Where two would still come into one another, one or both go round by just so much, the
  // whole while that they are close: known beforehand, so that it begins and ends without a jerk.
  let partings = null; const ROOM = .85, DRIFT = .9;
  const parted = (list, t) => { let x = 0, z = 0; for (const p of list) if (t > p.a - DRIFT && t < p.b + DRIFT) { const w = ease(hold((t - p.a) / DRIFT + 1)) * ease(hold((p.b - t) / DRIFT + 1)); x += p.x * w; z += p.z * w; } return [x, z]; };
  function part(a, i, t) { if (partings?.[i].length) { const [x, z] = parted(partings[i], t); a.x += x; a.z += z; } return a; }
  function separate() {
    partings = cast.map(() => []); const T = Math.max(...cast.map(m => m.dead ?? 0)) + 1, N = Math.ceil(T / TICK), track = cast.map(() => []);
    for (let n = 0; n < N; n++) cast.forEach((m, i) => {
      const a = root(m, n * TICK), able = a.seen && a.y < .8 && !LIES.has(a.act); let x = 0, z = 0, sum = 0;
      if (able && !a.on && a.y <= .5) for (let k = -4; k <= 4; k++) { const w = Math.cos(k / 5 * W) ** 2, by_ = aside(n + k)[i]; sum += w; if (by_) { x += w * by_[0]; z += w * by_[1]; } }
      track[i].push(able ? {x: a.x + x / (sum || 1), z: a.z + z / (sum || 1), yaw: a.yaw, give: a.on ? 0 : AFOOT.has(a.act) ? 1 : .25} : null);
    });
    for (let pass = 0; pass < 20; pass++) {
      const met = [];
      for (let i = 1; i < cast.length; i++) for (let j = 0; j < i; j++) { let e = null; for (let n = 0; n < N; n++) {
        const a = track[i][n], b = track[j][n]; if (!a || !b || Math.abs(a.x - b.x) > 2 || Math.abs(a.z - b.z) > 2) { e = null; continue; }
        const [ax, az] = parted(partings[i], n * TICK), [bx, bz] = parted(partings[j], n * TICK), dx = a.x + ax - b.x - bx, dz = a.z + az - b.z - bz, d = Math.hypot(dx, dz);
        if (d > ROOM - .04) { e = null; continue; } if (!e) met.push(e = {i, j, a: n * TICK, d: 9}); e.b = n * TICK; if (d < e.d) Object.assign(e, {d, dx, dz, n});
      } }
      if (!met.length) break;
      for (const {i, j, a, b, d, dx, dz, n} of met) {
        const p = track[i][n], q = track[j][n], all_ = p.give + q.give; if (!all_) continue;
        // Right through each other there is no side to tell: to the right of the way he faces.
        let [ux, uz] = d > .06 ? [dx / d, dz / d] : [-Math.cos(p.yaw), Math.sin(p.yaw)]; const need = ROOM - d;
        // Pushing along the line they walk on is no help when it has not been enough twice: out of it.
        if (pass > 2 && Math.abs(ux) > .7) { ux *= .4; uz = (uz || i - j) > 0 ? .92 : -.92; }
        partings[i].push({a, b, x: ux * need * p.give / all_, z: uz * need * p.give / all_}); partings[j].push({a, b, x: -ux * need * q.give / all_, z: -uz * need * q.give / all_});
      }
    }
  }
  let when = NaN, all = [];
  function man(m, t) {
    if (!partings) separate();
    if (t !== when) {
      // Spread over most of a second, so that nobody is ever shoved.
      const n = Math.floor(t / TICK), f = t / TICK - n, near_ = []; for (let k = -4; k <= 5; k++) { const w = Math.cos((k - f) / 5 * W) ** 2; if (Math.abs(k - f) < 5) near_.push([w, aside(n + k)]); }
      const sum = near_.reduce((a, [w]) => a + w, 0); when = t;
      all = cast.map((o, i) => {
        const a = alone(o, t); if (!a.seen) return a; if (a.on || a.y > .5) return part(a, i, t);
        let x = 0, z = 0; for (const [w, by_] of near_) if (by_[i]) { x += w * by_[i][0]; z += w * by_[i][1]; } if (x || z) { a.x += x / sum; a.z += z / sum; } return part(a, i, t);
      });
    }
    return all[cast.indexOf(m)];
  }
  const EASY = {stand: 1, converse: 1, hear: 1, guard: 1, rest: 1, tend: .9, crank: .9, eye: .5, sit: .9, bear: 0, crouch: .5};
  function alone(m, t) {
    const parts = among(m, t), r = root(m, t, parts), s = r.step, u = t - s.t; if (!r.seen) return r;
    let pose = null, grab = null, on = null, firm = 0, loose = 0;
    for (const [q, f] of parts) { const p = posture(m, q, t, r.gone), easy = q.armed || q.t > ALARM + 16 ? 0 : EASY[q.act] ?? 0, away = easy ? men.fidget(p, t, m.k, q.act === 'converse' && Math.floor(t / 5.4) % 2 === (q.side || 0) ? 0 : easy * ease((t - q.t) / .5) * ease((q.end - t) / .5), q.act !== 'glass' && q.act !== 'cord') : 0; if (away) loose = Math.max(loose, away); pose = pose ? blend(pose, p, f) : p;
      // From one hold to another the hands let go first; the same hold they keep.
      if (!q.grab) firm *= 1 - f; else if (pose === p || !grab) { grab = q.grab; on = q.on; firm = pose === p ? 1 : f; } else if (grab === q.grab) firm += (1 - firm) * f; else if (f < .5) firm *= 1 - 2 * f; else { grab = q.grab; on = q.on; firm = 2 * f - 1; } }
    return Object.assign(r, {pose, grab, held: on, firm: loose ? [firm, firm * (1 - loose)] : firm, down: s.dead || s.act === 'fall' ? u : -1, clip: s.clip && t < s.push + .5, u, push: s.push});
  }
  function load(c, t) { let i = c.moves.length - 1; while (i > 0 && c.moves[i].t > t) i--; return c.moves[i]; }

  arrange();
  return {settle, root, among, ALARM, FIRST, FIRES, RUN, OVER, TAIL, lorries, lorry, howitzer, open, flak, FLAK, answers, helicopter, missiles, rockets, strafes, along, drone, cast, crates, bags, shells, walls, thrown, volleys, torn, cries, man, load, spot, AT};
};
