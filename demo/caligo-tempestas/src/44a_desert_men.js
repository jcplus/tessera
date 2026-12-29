// How a man of the desert scene holds himself. A pose is a row of numbers: where
// the hips, feet and wrists are and how the trunk leans; two rows mix into one,
// and `set` finds the bones that reach them. Forward = +Z, his left = +X, metres.
REGISTRY.desertMen = function(T, kit, motion = REGISTRY.motionData) {
  const V = (x = 0, y = 0, z = 0) => new T.Vector3(x, y, z), Q = () => new T.Quaternion(), R = Math.PI / 180;
  const hold = (u, a = 0, b = 1) => Math.min(b, Math.max(a, u)), ease = u => (u = hold(u), u * u * (3 - 2 * u)), mix = (a, b, u) => a + (b - a) * u;
  // hips x y z, their pitch yaw roll; trunk pitch yaw roll; head pitch yaw; then for
  // left and right the ankle x y z and the toes' pitch; the wrists x y z; the whole man tipped
  // over; which way each palm looks and each hand points (nought: as the forearm has it); how far each is closed;
  // the mouth, how high the rifle looks and how far it is thrown back, the head on one side, the rifle brought up (1) or across him (0).
  const HX = 0, HY = 1, HZ = 2, HP = 3, HW = 4, HR = 5, TP = 6, TW = 7, TR = 8, NP = 9, NW = 10, FL = 11, FR = 15, WL = 19, WR = 22, TIP = 25, PL = 26, PR = 29, AL = 32, AR = 35, GL = 38, GR = 39, JW = 40, UP = 41, KICK = 42, NR = 43, RZ = 44, SIZE = 45;
  const make = o => {
    const p = new Float32Array(SIZE);
    const {hips = [0, .935, 0], lean = [0, 0, 0], trunk = [0, 0, 0], head = [0, 0], footL = [.12, .085, .02, 0], footR = [-.12, .085, -.02, 0], handL = [.27, .86, .06], handR = [-.27, .86, .06], tip = 0, palmL = [0, 0, 0], palmR = [0, 0, 0], aimL = [0, 0, 0], aimR = [0, 0, 0], grip = [.3, .3]} = o;
    p.set(hips, HX); p.set(lean, HP); p.set(trunk, TP); p.set(head, NP); p.set(footL, FL); p.set(footR, FR); p.set(handL, WL); p.set(handR, WR); p[TIP] = tip;
    p.set(palmL, PL); p.set(palmR, PR); p.set(aimL, AL); p.set(aimR, AR); p.set(grip, GL);
    return p;
  };
  const blend = (a, b, u) => { const p = new Float32Array(SIZE); for (let i = 0; i < SIZE; i++) p[i] = mix(a[i], b[i], u); return p; };

  // The same with his other hand.
  const mirror = p => {
    const o = p.slice(); for (const i of [HX, HW, HR, TW, TR, NW]) o[i] = -p[i];
    for (const [a, b, n] of [[FL, FR, 4], [WL, WR, 3], [PL, PR, 3], [AL, AR, 3], [GL, GR, 1]]) for (let i = 0; i < n; i++) { const f = i || n === 1 ? 1 : -1; o[a + i] = f * p[b + i]; o[b + i] = f * p[a + i]; }
    return o;
  };

  // ---- the gaits, as the engine works them out ----------------------------
  const q = Q(), v = V(), w = V(), THIGH = .465, SHIN = .392;
  const euler = new T.Euler(0, 0, 0, 'YXZ');
  function gait(name) {
    const {frames, seconds, pace} = motion[name];
    const rows = frames.map(f => {
      const p = make({}), turn = k => q.set(...f.turn[k]);
      p[HY] = f.y * .95;
      euler.setFromQuaternion(turn('pelvis'), 'YXZ'); p[HP] = euler.x; p[HW] = euler.y; p[HR] = euler.z;
      euler.setFromQuaternion(turn('chest'), 'YXZ'); p[TP] = euler.x - p[HP]; p[TW] = euler.y - p[HW]; p[TR] = euler.z - p[HR];
      euler.setFromQuaternion(turn('head'), 'YXZ'); p[NP] = euler.x - p[TP] - p[HP]; p[NW] = euler.y - p[TW] - p[HW];
      // The engine names the sides as the onlooker sees them.
      for (const [side, at, x] of [['R', FL, .125], ['L', FR, -.125]]) {
        v.set(x, -.01, 0).applyQuaternion(turn('pelvis')).add(w.set(0, p[HY], 0));
        v.add(w.set(0, -THIGH, 0).applyQuaternion(turn('thigh' + side))).add(w.set(0, -SHIN, 0).applyQuaternion(turn('shin' + side)));
        p[at] = v.x; p[at + 1] = v.y; p[at + 2] = v.z; p[at + 3] = 2 * Math.atan2(f.turn['foot' + side][0], f.turn['foot' + side][3]);
      }
      for (const [side, at, x] of [['R', WL, .19], ['L', WR, -.19]]) {
        const [a, b] = f.arm[side]; v.set(x, p[HY] + .49, 0).add(w.set(...a).multiplyScalar(.27)).add(w.set(...b).multiplyScalar(.255));
        p[at] = Math.sign(x) * Math.max(.23, Math.abs(v.x)); p[at + 1] = v.y; p[at + 2] = v.z; p[at === WL ? GL : GR] = name === 'walk' ? .55 : .75;
      }
      return p;
    });
    const low = Math.min(...rows.map(p => Math.min(p[FL + 1], p[FR + 1])));
    for (const p of rows) { p[HY] -= low - .085; p[FL + 1] -= low - .085; p[FR + 1] -= low - .085; p[WL + 1] -= low - .085; p[WR + 1] -= low - .085; }
    const stride = seconds * pace;
    return gone => { const u = ((gone / stride) % 1 + 1) % 1 * rows.length, i = Math.floor(u); return blend(rows[i % rows.length], rows[(i + 1) % rows.length], u - i); };
  }
  const walk = gait('walk'), run = gait('run'), sprint = gait('run3');

  // ---- what they do -------------------------------------------------------
  const wave = (t, k, a = 1) => a * (Math.sin(t * .83 + k * 2.1) * .6 + Math.sin(t * 1.61 + k * 5.3) * .4);
  const chance = (i, k = 0) => { const a = Math.sin(i * 127.1 + k * 311.7 + 3.1) * 43758.5453; return a - Math.floor(a); };
  // The living do not swing like pendulums: they hold still, then are somewhere else. -1 to 1.
  const glance = (t, k, every = 1.9, swift = .3) => { const s = t / every + chance(k, 5), i = Math.floor(s); return mix(chance(i - 1, k), chance(i, k), ease((s - i) * every / swift)) * 2 - 1; };
  const beat = (t, k) => Math.max(0, Math.sin(t * 9.2 + k)) ** 3;
  // Where the hands go in speech: right and left wrist, palms, how closed; from rest to rest.
  const REST = {R: [-.26, .87, .08, 0, 0, 0, .3], L: [.26, .87, .06, 0, 0, 0, .3]};
  const GESTURES = [
    {R: [-.29, 1.13, .38, .25, .9, 0, .12], L: [.29, 1.1, .36, -.25, .9, 0, .12]},      // both open
    {R: [-.13, 1.19, .42, .9, 0, 0, .1]},                                              // the edge of the hand
    {R: [-.2, 1.27, .33, 0, .55, -.8, .78]},                                           // the finger tips together: wait
    {R: [-.5, 1.17, .22, 0, .95, .1, .08], L: [.5, 1.15, .2, 0, .95, .1, .08]},        // what is one to do
    {R: [-.06, 1.23, .27, 0, 0, -1, .15]},                                             // on his heart
    {R: [-.33, 1.42, .42, .5, -.8, 0, .3]},                                            // over there
    {L: [.2, 1.18, .37, -.2, .8, 0, .2], R: [-.05, 1.2, .4, .2, -.9, 0, .2]},          // one into the other
    {}
  ];
  const hand = (p, s, a, u) => { const [w, q, g] = s === 'L' ? [WL, PL, GL] : [WR, PR, GR]; for (let i = 0; i < 3; i++) { p[w + i] = mix(p[w + i], a[i], u); p[q + i] = mix(p[q + i], a[3 + i], u); } p[g] = mix(p[g], a[6], u); };
  // What nobody thinks about while he stands or works: he scratches his head, wipes his brow, rubs
  // his neck, pulls at his clothes, looks behind him, eases his back. `share` is how free he is for
  // it, `free` whether his right hand is. Returns how far that hand has left what it was at.
  function fidget(p, t, k, share = 1, free = true) {
    const every = 6.4 + 2.6 * chance(k, 21), s = t / every + chance(k, 22), n = Math.floor(s), f = (s - n) * every, kind = Math.floor(chance(n, k + 23) * 7.99), long = 1.7 + 1.3 * chance(n, k + 24), w = ease(f / .5) * ease((long - f) / .55) * share;
    p[NW] += .16 * glance(t, k + 25, 2.7, .4) * share; p[TW] += .07 * glance(t, k + 26, 4.3, 1.1) * share;
    if (w < .001) return 0;
    const lean = p[HP] + p[TP], y = p[HY] + .66 * Math.cos(lean), z = p[HZ] + .66 * Math.sin(lean), rub = Math.sin(f * 17), to = (a, aim) => { hand(p, 'R', a, w); for (let i = 0; i < 3; i++) p[AR + i] = mix(p[AR + i], aim[i], w); };
    if (free && kind < 5) {
      if (kind < 2) { to([-.19, y + .09 + .012 * rub, z - .03 + .012 * rub, .8, -.5, .1, .5], [.6, .75, 0]); p[NR] += .12 * w; p[NP] += .1 * w; }                    // his head
      else if (kind === 2) { to([-.15 + .1 * Math.sin(f * 2.6), y + .03, z + .17, 0, .1, -1, .15], [.7, .5, .1]); p[NP] += .06 * w; }                              // his brow
      else if (kind === 3) { to([-.17, y - .08 + .02 * rub, z - .1, .5, .1, .7, .35], [.5, .7, -.4]); p[NP] += .2 * w; p[NR] -= .1 * w; }                             // his neck
      else { to([-.14, y - .42 + .025 * Math.sin(f * 7), z * .7 + .2, .2, 0, -1, .75], [.5, 0, 0]); p[NP] += .28 * w; }                                           // his clothes
      return w;
    }
    const side = chance(n, k + 27) < .5 ? 1 : -1;
    if (kind < 7) { p[TW] += .42 * side * w; p[HW] += .12 * side * w; p[NW] = mix(p[NW], .75 * side, w); }                                                         // behind him
    else { p[TP] -= .2 * w; p[HZ] += .04 * w; p[NP] -= .12 * w; p[TR] += .09 * Math.sin(f * 2.4) * w; }                                                             // his back
    return 0;
  }
  const BED = 1.49, PUFF = 3.4;
  const acts = {
    // He stands on one leg, then on the other; breathes; looks here and there.
    stand(t, k) {
      const s = glance(t, k, 3.7, .9), l = glance(t, k + 3, 2.3, .28), b = Math.sin(t * 1.55 + k);
      return make({hips: [.045 * s, .932 - .012 * Math.abs(s), 0], lean: [0, .07 * s, -.045 * s], trunk: [.03 + .014 * b, .05 * l, .05 * s], head: [.05 + .07 * glance(t, k + 1, 3.1), .55 * l],
        footL: [.13, .085, .05 + .05 * Math.max(0, -s), 0], footR: [-.12, .085, -.03 + .05 * Math.max(0, s), 0], handL: [.26 + .03 * s, .87 + .006 * b, .07 + .02 * l], handR: [-.25 + .03 * s, .88 + .006 * b, .09]});
    },
    // One speaks with mouth, head and hands, a phrase at a time.
    talk(t, k) {
      const p = acts.stand(t * .8, k), L = 2.3, i = Math.floor(t / L), f = t - i * L, pick = n => GESTURES[Math.floor(chance(n, k) * 7.6)], u = ease(f / .42), b = beat(t, k), old = pick(i - 1), now = pick(i);
      const says = ease(f / .12) * ease((L - .3 - f) / .16) * +(chance(i, k + 4) > .12), mood = chance(i, k + 9), over = ease(f / .3) * ease((L - f) / .4);
      for (const s of ['R', 'L']) { const a = old[s] || REST[s], c = now[s] || REST[s]; hand(p, s, a, 1); hand(p, s, c, u); if (c !== REST[s]) { p[(s === 'L' ? WL : WR) + 1] += .035 - .075 * b * says; p[(s === 'L' ? WL : WR) + 2] += .035 * b; } }
      p[JW] = says * (.12 + .88 * Math.abs(Math.sin(t * 14.3 + 2.2 * Math.sin(t * 5.1 + k)))) * (.5 + .5 * chance(Math.floor(t * 4.6), k));
      p[NP] = .02 + .11 * b * says; p[NW] = .13 * glance(t, k, 1.4) + (mood > .74 ? .2 * Math.sin(f * 11) * over : 0); if (mood < .3) p[NP] += .1 * Math.sin(f * 12) * over;
      p[NR] = .09 * glance(t, k + 2, 1.7); p[TP] = .05 + .06 * chance(i, k + 6) + .03 * b; p[TW] = .13 * glance(t, k + 8, 2.3, .5); p[HZ] = .02 * glance(t, k + 5, 2.3, .5);
      return p;
    },
    // The other listens: nods, doubts, scratches himself, looks where he is shown.
    hear(t, k) {
      const p = acts.stand(t * .8, k), i = Math.floor(t / 2.7), f = t - i * 2.7, m = chance(i, k), over = ease(f / .25) * ease((1.5 - f) / .5), s = k % 2 > 1 ? 'L' : 'R', x = s === 'L' ? 1 : -1;
      const hip = [x * .28, 1.0, -.04, -x, 0, 0, .45], chin = [x * .07, 1.4, .24, 0, .1, -.9, .6], u = ease(f / .6), want = n => { const c = chance(n, k + 7); return c > .55 ? hip : c > .3 ? chin : REST[s]; };
      hand(p, s, want(i - 1), 1); hand(p, s, want(i), u);
      p[NP] = .05 + (m < .5 ? .13 * Math.sin(f * 10.5) * over : 0); p[NW] = .12 * glance(t, k, 2.1) + (m > .8 ? .22 * Math.sin(f * 9.5) * over : 0); p[NR] = .1 * glance(t, k + 1, 2.9, .5); p[JW] = m < .16 ? .4 * over * Math.abs(Math.sin(f * 9)) : 0;
      return p;
    },
    // Two take turns: `side` 0 begins.
    converse(t, k, side = 0, every = 5.4) {
      const n = Math.floor(t / every), f = t - n * every, mine = n % 2 === side, w = mine ? ease(f / .4) : 1 - ease(f / .4);
      return w < .01 ? acts.hear(t, k) : w > .99 ? acts.talk(t, k) : blend(acts.hear(t, k), acts.talk(t, k), w);
    },
    greet(t, k, d = 2) { // the right hand on the heart, a bow of the head
      const u = ease(t / .45) * (1 - ease((t - d + .6) / .6)), p = acts.stand(t, k);
      hand(p, 'R', [-.09, 1.2, .26, 0, 0, -1, .12], u); p[AR] = .8 * u; p[AR + 1] = .45 * u; p[TP] += .2 * u; p[NP] += .26 * u; p[NW] *= 1 - u; p[JW] = .7 * Math.abs(Math.sin(t * 13)) * +(t > .4 && t < d - .3);
      return p;
    },
    point(t, k) {
      const u = ease(t / .32), p = acts.stand(t, k), b = beat(t, k);
      hand(p, 'R', [-.24, 1.4 - .05 * b, .45 + .03 * b, .6, -.8, 0, .1], u); p[TW] += .2 * u; p[TP] += .08 * u; p[HZ] += .05 * u; p[NP] = -.04 * u + .06 * b; p[NW] = .25 * glance(t, k, 1.1); p[JW] = .75 * Math.abs(Math.sin(t * 12 + k)) * u * +(chance(Math.floor(t * 1.4), k) > .25);
      return p;
    },
    beckon(t, k) { // brings a driver in: both hands to himself, again and again
      const p = acts.stand(t, k), a = Math.sin(t * 5.2), u = ease(t / .4);
      hand(p, 'R', [-.3, 1.5 + .1 * a, .34 - .13 * a, 0, .1, -1, .1], u); hand(p, 'L', [.3, 1.45 + .1 * a, .34 - .13 * a, 0, .1, -1, .1], u); p[NW] = .2 * glance(t, k, 1.3); p[JW] = .5 * Math.max(0, a); p[TP] = .02 - .05 * a;
      return p;
    },
    guard(t, k) { // the rifle across him, eyes going along the skyline
      const p = acts.stand(t, k); p[NW] = .8 * glance(t, k, 2.6, .5); p[NP] = -.02; p[TW] = .2 * glance(t, k, 2.6, .8); return p;
    },
    glass(t, k) { // field glasses before his eyes
      const u = ease(t / .5), p = acts.stand(t * .4, k), w = .16 * glance(t, k, 3.4, 1.4);
      hand(p, 'R', [-.105, 1.545, .2, .55, .2, -.7, .55], u); hand(p, 'L', [.105, 1.545, .2, -.55, .2, -.7, .55], u); p[AR + 1] = p[AL + 1] = .8 * u; p[NP] = -.02; p[NW] = w; p[TW] = w; p[TP] = -.03;
      return p;
    },
    // Bent to a wheel; where the wheel is, `set` is told.
    crank(t, k) {
      const a = t * 4.4 + k;
      return make({hips: [.01 * Math.cos(a), .87, -.08], lean: [.16, 0, 0], trunk: [.26 + .035 * Math.sin(a), .06 * Math.cos(a), 0], head: [.02 + .1 * glance(t, k, 2.6), .3 * glance(t, k + 2, 2.9)], footL: [.17, .085, .2, 0], footR: [-.17, .085, -.2, 0],
        handL: [.17, 1.03, .42], handR: [-.17, 1.02 + .1 * Math.cos(a), .4 + .1 * Math.sin(a)], palmL: [-.5, -.8, 0], palmR: [.5, -.8, 0], grip: [.8, .85]});
    },
    sit(t, k) { // in the seat of a gun, feet on the rests
      return make({hips: [0, .56, -.05], lean: [-.08, 0, 0], trunk: [.12 + .02 * Math.sin(t * 1.7 + k), .05 * glance(t, k, 1.7), 0], head: [-.05, .12 * glance(t, k + 1, 1.4)], footL: [.16, .17, .42, 0], footR: [-.16, .17, .42, 0], handL: [.16, .98, .42], handR: [-.16, .98, .42], grip: [.8, .8]});
    },
    eye(t, k) { // his eye at the sight
      return make({hips: [0, .84, -.12], lean: [.26, 0, 0], trunk: [.34 + .012 * Math.sin(t * 1.6), 0, .03 * glance(t, k, 2.4)], head: [-.28, .02], footL: [.16, .085, .22, 0], footR: [-.18, .085, -.24, .1], handL: [.17, 1.0, .42], handR: [-.17, 1.0, .4], grip: [.8, .8]});
    },
    // His weight against something heavy, one step after another.
    push(gone, k) {
      const p = walk(gone * 1.25), s = Math.sin(gone * 4.4 + k); p[HY] -= .15; p[HZ] -= .3; p[HP] = .42 + .04 * s; p[TP] = .34; p[NP] = -.36 + .22 * glance(gone, k, 1.1); p[NW] = .2 * glance(gone, k + 1, .9); p[TW] = .1 * s;
      for (const f of [FL, FR]) p[f + 2] -= .3; p[JW] = .25 + .25 * s;
      for (const [i, x] of [[WL, 1], [WR, -1]]) { p[i] = x * .2; p[i + 1] = 1.04; p[i + 2] = .42; }
      p[GL] = p[GR] = .25; return p;
    },
    // Bent low, a heavy thing in both hands, going with it.
    haul(gone, k) {
      const p = walk(gone * 1.5); p[HY] -= .2; p[HZ] -= .2; p[HP] = .5; p[TP] = .5; p[NP] = -.5; p[NW] = .3 * glance(gone, k, .8); p[JW] = .3; for (const f of [FL, FR]) p[f + 2] -= .1;
      for (const [i, x] of [[WL, 1], [WR, -1]]) { p[i] = x * .2; p[i + 1] = .58; p[i + 2] = .4; } p[GL] = p[GR] = .8; return p;
    },
    // u 0 with the load on the ground, 1 with it before his chest.
    lift(u, top = 0) {
      const high = Math.min(1, top);
      const down = make({hips: [0, mix(.56, .9, high), mix(-.2, -.04, high)], lean: [mix(.35, .06, high), 0, 0], trunk: [mix(.55, .14, high), 0, 0], head: [-.25, 0], footL: [.19, .085, .1, 0], footR: [-.19, .085, -.06, .12],
        handL: [.26, mix(.23, 1.3, top), mix(.42, .56, high)], handR: [-.26, mix(.23, 1.3, top), mix(.42, .56, high)], palmL: [-.5, .8, 0], palmR: [.5, .8, 0], grip: [.45, .45]});
      const p = blend(down, acts.bear(0), ease(u)); p[TP] -= .12 * Math.sin(Math.PI * hold(u)); return p;
    },
    bear(gone) {
      const p = walk(gone); p[TP] = -.12; p[HP] += .03; p[TW] *= .3; p[HY] -= .03; p[NP] = .06; p[NW] = .25 * glance(gone, 2, 1.6); p[WL] = .27; p[WR] = -.27; p[WL + 1] = p[WR + 1] = p[HY] + .1; p[WL + 2] = p[WR + 2] = .31;
      p[PL] = -.4; p[PR] = .4; p[PL + 1] = p[PR + 1] = .9; p[GL] = p[GR] = .4;
      if (!gone) { p.set(make({}).subarray(FL, WL), FL); p[HY] = .92; p[WL + 1] = p[WR + 1] = 1.02; }
      return p;
    },
    // A shell pushed home: u 0 drawn back, 1 with the arms out and the front knee bent.
    thrust(u, k = 0) {
      return blend(make({hips: [0, .9, -.12], lean: [.08, -.2, 0], trunk: [.1, -.25, 0], head: [-.05, .3], footL: [.14, .085, .26, 0], footR: [-.18, .085, -.3, 0], handL: [.12, 1.05, .34], handR: [-.12, 1.02, .16], grip: [.8, .8]}),
        make({hips: [0, .8, .16], lean: [.24, .1, 0], trunk: [.3, .2, 0], head: [-.3, 0], footL: [.14, .085, .36, 0], footR: [-.18, .12, -.34, .5], handL: [.1, 1.08, .64], handR: [-.08, 1.05, .58], grip: [.8, .8]}), ease(u));
    },
    // An arm goes up; at `drop` it comes down.
    signal(t, k, drop = 2) {
      const p = acts.stand(t * .4, k), up = ease(t / .45), d_ = ease((t - drop) / .16); hand(p, 'R', [-.27, 1.93, .1, 0, 0, 1, .06], up); hand(p, 'R', [-.33, 1.08, .55, .9, 0, 0, .1], d_);
      p[AR] = .7 * up * (1 - d_); p[AR + 1] = .5 * up * (1 - d_); p[JW] = t > drop - .2 && t < drop + .6 ? 1 : 0; p[HY] -= .05 * d_; p[TP] += .12 * d_; return p;
    },
    // The cord in his hand, at arm's length; at `pull` he swings away with it.
    cord(t, k, pull = 1.6) {
      const u = ease((t - pull) / .16) * (1 - ease((t - pull - .5) / .6)), p = acts.stand(t * .3, k), r = ease(t / .4);
      hand(p, 'R', [mix(-.2, -.52, u), mix(1.12, 1.02, u), mix(.44, -.1, u), .4, -.5, 0, .9], r); hand(p, 'L', [.2, 1.5, .06, -.9, 0, 0, .3], r); p[TW] = -.1 - .55 * u; p[HW] = -.2 * u; p[TR] = .1 * u; p[NW] = mix(.1, .75, u); p[NP] = .12; p[HY] -= .05 + .05 * u; p[JW] = t > pull - .5 && t < pull ? .9 : 0;
      return p;
    },
    ears(t, k) { // turned away, hands over his ears, mouth open
      const u = ease(t / .35); const p = blend(acts.stand(t, k), make({hips: [0, .78, -.05], lean: [.2, 0, 0], trunk: [.42, .1, 0], head: [.22, .1], footL: [.16, .085, .16, 0], footR: [-.17, .085, -.16, .1], handL: [.15, 1.2, .3], handR: [-.15, 1.2, .3], palmL: [-1, 0, -.2], palmR: [1, 0, -.2], aimL: [-.1, .9, -.2], aimR: [.1, .9, -.2], grip: [.1, .1]}), u); p[JW] = .8 * u; return p;
    },
    // Off the bed of a lorry, and no two the same way. Under the tilt he goes bent, knees and back,
    // lower still beneath its last bow. Then `way`: 0 sits down on the edge and slides off, 1 vaults
    // on one hand with both legs out to the side, 2 turns about and lets himself down by both hands,
    // 3 steps straight off and cannot stop at once. `J`: when he is at the edge, off it, on the ground;
    // `at_`: how far out of the edge he is and how high, for the hands that hold on to it.
    jump(u, J, k = 0, at_ = null) {
      const {way, edge, off, land} = J, v = u - land, side = p => k % 2 >= 1 ? mirror(p) : p, into = x => (x = hold(x), x * x * (2 - x));
      const wait = gone => {
        const p = walk(gone), d = ease((gone + .6) / .38), to = (i, a, b) => { p[i] += mix(a, b, d); };
        to(HY, -.15, -.31); to(HZ, -.07, -.2); to(HP, .25, .45); to(TP, .36, .6); p[NP] = mix(-.3, -.45, d);
        for (const w of [WL, WR]) { p[w] *= .8; to(w + 1, -.22, -.44); p[w + 2] = p[w + 2] * .4 + mix(.15, .2, d); } return p;
      };
      const reach = make({hips: [0, .85, 0], lean: [.16, .02, 0], trunk: [.24, 0, .02], head: [.2, 0], footL: [.12, .09, .13, .3], footR: [-.12, .13, -.08, .42], handL: [.28, .92, .02], handR: [-.26, .95, .24], grip: [.35, .45]});
      const deep = make({hips: [.02, .53, -.13], lean: [.44, .04, 0], trunk: [.42, -.08, .03], head: [-.36, .06], footL: [.14, .085, .13, 0], footR: [-.13, .1, -.09, .3], handL: [.23, .6, .24], handR: [-.21, .56, .29], grip: [.35, .4]});
      const rise = make({hips: [0, .8, .06], lean: [.24, 0, 0], trunk: [.24, .1, 0], head: [-.2, 0], footL: [.13, .085, .3, 0], footR: [-.12, .13, -.24, .7], handL: [.27, .84, -.08], handR: [-.25, .9, .2], grip: [.5, .5]});
      const up = (from, to) => v < .16 ? side(blend(from, deep, 1 - (1 - v / .16) ** 2)) : v < .5 ? side(blend(deep, to, ease((v - .16) / .34))) : blend(side(to), acts.stand(u, k), ease((v - .5) / .35));
      if (way === 2) {
        const z = at_ ? at_.out : 0, y = at_ ? BED - at_.up : 0, bars = p => { for (const [w, q, g, x] of [[WL, PL, GL, .24], [WR, PR, GR, -.24]]) { p[w] = x; p[w + 1] = y + .07; p[w + 2] = Math.max(.12, z + .1); p[q] = 0; p[q + 1] = -1; p[q + 2] = 0; p[g] = .3; } return p; };
        const squat = bars(make({hips: [0, .5, -.16], lean: [.55, 0, 0], trunk: [.5, .1, 0], head: [-.3, .35], footL: [.15, .1, -.1, .5], footR: [-.15, .1, -.02, .4]}));
        const over = bars(make({hips: [.03, .74, -.1], lean: [.5, .08, .06], trunk: [.34, 0, 0], head: [-.1, .5], footL: [.14, .02, -.22, .6], footR: [-.13, .3, .02, .5]}));
        const hang = bars(make({hips: [0, .93, -.06], lean: [.1, .06, 0], trunk: [.1, 0, 0], head: [.25, .55], footL: [.12, .06, -.08, .55], footR: [-.12, .16, .02, .4]}));
        if (u < edge) return blend(wait((u - edge) * 1.29), squat, into((u - edge + .4) / .4));
        if (u < off) { const f = (u - edge) / (off - edge); return f < .5 ? blend(squat, over, ease(f * 2)) : blend(over, hang, ease(f * 2 - 1)); }
        return u < land ? blend(hang, reach, ease((u - off) / (land - off))) : up(reach, rise);
      }
      const low = way === 1 ? make({hips: [-.08, .52, -.06], lean: [.3, -.1, -.24], trunk: [.42, .1, -.14], head: [-.3, .1, .1], footL: [.04, .1, .27, .2], footR: [-.24, .16, .24, .3], handL: [.36, .07, .08], handR: [-.5, .84, .12], palmL: [0, -1, 0], aimL: [.5, 0, .8], grip: [.05, .3]})
        : way === 3 ? make({hips: [0, .68, .02], lean: [.3, 0, 0], trunk: [.3, .1, 0], head: [-.2, 0], footL: [.12, .06, .4, .1], footR: [-.12, .1, -.16, .5], handL: [.4, .78, -.2], handR: [-.42, .84, -.12], grip: [.3, .3]})
        : make({hips: [.02, .31, -.12], lean: [.5, .05, .04], trunk: [.52, -.1, .1], head: [-.35, .05], footL: [.13, -.12, .40, .5], footR: [-.12, .11, -.02, .5], handL: [.29, .05, .19], handR: [-.2, .42, .34], palmL: [0, -1, 0], aimL: [.15, 0, .9], grip: [.06, .45]});
      const half = way === 1 ? make({hips: [-.06, .7, -.02], lean: [.2, -.08, -.2], trunk: [.3, .06, -.1], head: [.05, .05], footL: [-.02, .22, .3, .4], footR: [-.26, .3, .26, .4], handL: [.42, .74, -.02], handR: [-.52, 1.1, .12], grip: [.15, .2]})
        : way === 3 ? make({hips: [0, .76, 0], lean: [.14, 0, 0], trunk: [.2, 0, 0], head: [.15, 0], footL: [.13, .1, .22, .1], footR: [-.13, .16, -.02, .4], handL: [.5, 1.12, .05], handR: [-.52, 1.18, .1], grip: [.2, .2]})
        : make({hips: [0, .62, -.04], lean: [.38, .04, .03], trunk: [.42, -.08, .08], head: [-.15, .03], footL: [.13, .05, .26, .45], footR: [-.12, .12, -.05, .5], handL: [.3, .62, .1], handR: [-.22, .68, .28], palmL: [0, -.8, 0], grip: [.15, .45]});
      if (u < edge) return wait((u - edge) * 1.29);
      if (u < off) return blend(wait((u - edge) * .9), side(low), into((u - edge) / (off - edge)));
      if (u < land) { const f = (u - off) / (land - off); return side(f < .42 ? blend(low, half, f / .42) : blend(half, reach, Math.sin(Math.PI / 2 * hold((f - .42) / .58)))); }
      if (way !== 3) return up(reach, rise);
      // Too fast: two or three short steps after his own weight, the arms out for balance.
      const gone = .94 * (1 - Math.exp(-2.4 * v)), p = walk(gone * 1.5 + .2), q = 1 - ease((v - .5) / .6), s_ = Math.sin(v * 8.5);
      p[HP] += .32 * q; p[TP] += .42 * q; p[HY] -= .15 * q; p[HZ] -= .1 * q; p[TR] += .16 * s_ * q; p[HR] += .07 * s_ * q; p[NP] -= .4 * q;
      hand(p, 'L', [.5, 1.0 + .16 * s_, .22, 0, -1, 0, .1], q); hand(p, 'R', [-.48, .96 - .16 * s_, .28, 0, -1, 0, .1], q);
      return v < .14 ? blend(side(reach), side(deep), 1 - (1 - v / .14) ** 2) : v < .4 ? blend(side(deep), p, ease((v - .14) / .26)) : blend(p, acts.stand(u, k), ease((v - .8) / .4));
    },
    // Stands aside with a cigarette: finds it, lights it behind both hands, draws, lets the hand
    // sink, looks about and blows the smoke out. PUFF says when.
    smoke(u, k) {
      const p = acts.stand(u * .6, k), y = p[HY] + .66, lit = ease((u - .9) / .4) * (1 - ease((u - 2.1) / .4)), c = Math.max(0, u - 2.5), f = c % PUFF, up = u < 2.5 ? ease((u - .5) / .5) : 1 - ease((f - .75) / .55) * (1 - ease((f - PUFF + .5) / .5)), near_ = [-.1, y - .2, .24, .35, .2, -.9, .3];
      hand(p, 'R', [-.14, y - .42, .24, .2, 0, -1, .6], ease(u / .35)); hand(p, 'R', [-.31, 1.02, .2, .8, 0, .2, .3], ease((u - 2.5) / .4)); hand(p, 'R', near_, up); for (const [i, a] of [.62, .7, -.1].entries()) p[AR + i] = mix(p[AR + i], a, up);
      hand(p, 'L', [.1, y - .19, .25, -.6, .2, -.6, .35], lit); hand(p, 'L', [.27, 1.0, -.03, -1, 0, 0, .45], ease((u - 2.5) / .6)); p[NP] += .24 * lit + .05 * up; const out = u > 2.5 ? ease((f - 1.05) / .2) * (1 - ease((f - 1.9) / .3)) : 0; p[NP] -= .16 * out; p[NW] = .5 * glance(u, k, 2.9, .7) * (1 - .8 * up); p[JW] = .3 * out; p[HY] -= .01; p[HX] += .03; return p;
    },
    // From the flask at his hip: head back, two gulps, the mouth wiped on the sleeve.
    drink(u, k) {
      const p = acts.stand(u * .5, k), y = p[HY] + .66, up = ease((u - .7) / .55) * (1 - ease((u - 3) / .5)), w = ease((u - 3.4) / .3) * (1 - ease((u - 4) / .4)), at_ = ease(u / .4) * (1 - ease((u - 3.5) / .4));
      hand(p, 'R', [-.27, .93, .1, .9, 0, .1, .6], at_); hand(p, 'R', [-.13, y - .13, .27, .7, 0, -.6, .75], up); for (const [i, a] of [.45, .6, .1].entries()) p[AR + i] = mix(p[AR + i], a, up);
      hand(p, 'L', [.15, y - .1, .2, 0, 0, -1, .2], w); p[AL] = -.8 * w; p[NP] -= .42 * ease((u - 1.1) / .3) * (1 - ease((u - 2.8) / .3)); p[NP] += .1 * w; p[TP] -= .1 * up; p[JW] = .25 * up * (.5 + .5 * Math.sin(u * 7)); return p;
    },
    // Down on one knee to tie a boot.
    lace(u, k, long = 4) {
      const f = ease(u / .6) * (1 - ease((u - long + .6) / .6)), a = Math.sin(u * 6.5), p = make({hips: [.02, .46, -.16], lean: [.5, 0, 0], trunk: [.62, .08, 0], head: [.05 - .3 * ease((u - long * .5) / .25) * (1 - ease((u - long * .5 - .7) / .25)), .1], footL: [.13, .085, .2, 0], footR: [-.14, .12, -.36, .75], handL: [.19 + .02 * a, .27, .29], handR: [.05 - .02 * a, .27, .28], palmL: [-.8, -.4, 0], palmR: [.8, -.4, 0], grip: [.6, .6]});
      return blend(acts.stand(u, k), p, f);
    },
    // Tries a tyre with his foot, twice, hands on his hips, and bends to look at it.
    kick(u, k) {
      const p = acts.stand(u * .3, k), w = ease(u / .4) * (1 - ease((u - 3.6) / .4)); hand(p, 'L', [.27, 1.0, -.03, -1, 0, 0, .45], w); hand(p, 'R', [-.27, 1.0, -.03, 1, 0, 0, .45], w); p[HX] += .06 * w;
      const b = [.6, 1.7].reduce((s, t) => s + ease((u - t) / .3) * -.3 * (1 - ease((u - t - .3) / .13)) + ease((u - t - .3) / .13) * .42 * (1 - ease((u - t - .5) / .35)), 0); p[FR + 2] += b; p[FR + 1] += .12 * Math.min(1, Math.abs(b) * 4); p[FR + 3] += .2 * Math.max(0, -b * 3); p[TP] += .12 * w + .3 * ease((u - 2.5) / .4) * w; p[NP] += .3 * w; return p;
    },
    // His magazine out, held up to see how many there are, and home again; crouched behind cover it goes quicker.
    mag(u, k) { const p = acts.stand(u * .4, k), w = ease(u / .4) * (1 - ease((u - 3.3) / .5)); p[NP] += .34 * w; p[NW] = p[NW] * (1 - w) + .1 * w; p[TP] += .08 * w; return p; },
    reload(t, u, k) { const p = acts.crouch(t, k), w = ease(u / .3) * (1 - ease((u - 1.6) / .4)); p[NP] = mix(p[NP], .12, w); p[NW] = mix(p[NW], .1, w); return p; },
    crouch(t, k) {
      const l = glance(t, k, 1.1, .2);
      return make({hips: [.02 * l, .5 - .05 * Math.max(0, glance(t, k + 2, .9, .15)), -.12], lean: [.3, 0, 0], trunk: [.42 + .02 * Math.sin(t * 5 + k), .15 * l, 0], head: [-.3 + .15 * glance(t, k + 4, 1.3, .2), .7 * l], footL: [.15, .085, .22, 0], footR: [-.15, .1, -.24, .6], handL: [.2, .62, .36], handR: [-.16, .7, .34]});
    },
    look(t, k) { // stops, a hand over his eyes, against the sky
      const u = ease(t / .35), p = acts.stand(t * .3, k), l = glance(t, k, .9, .25);
      hand(p, 'R', [-.2, 1.6, .17, 0, -1, 0, .05], u); p[AR] = .85 * u; p[AR + 1] = .3 * u; p[AR + 2] = .3 * u; p[NP] = -.14 * u; p[NW] = .3 * l; p[TP] = -.05 * u; p[TW] = .15 * l; return p;
    },
    shout(t, k) { // one arm out, the other calling them on
      const p = acts.point(t, k), a = Math.sin(t * 6.4 + k); p[WL] = .36; p[WL + 1] = 1.42 + .13 * a; p[WL + 2] = .22 - .12 * a; p[PL + 2] = -1; p[GL] = .1; p[TW] = .4 * glance(t, k, .8, .2); p[NW] = .6 * glance(t, k + 3, .7, .18); p[HP] = .08; p[HY] -= .04; p[NP] = -.1;
      p[JW] = (.45 + .55 * Math.abs(Math.sin(t * 8.5 + k))) * +(chance(Math.floor(t * 1.7), k) > .2); return p;
    },
    // The rifle at his shoulder: on his feet, on one knee, on his belly. `up` how high it looks, `kick` 1 as a round goes off.
    aim(t, k, up = 0, kick = 0) {
      const p = make({hips: [0, .88, .02], lean: [.07, -.34, 0], trunk: [.12 - up * .5, -.2, 0], head: [.05 - up * .5, .42], footL: [.13, .085, .28, 0], footR: [-.17, .085, -.24, 0]});
      p[HX] = .012 * glance(t, k, 1.2); p[UP] = up + .008 * glance(t, k, .6, .2); p[KICK] = kick; p[RZ] = 1; p[HZ] -= .02 * kick; p[NR] = -.16; p[JW] = .15; return p;
    },
    kneel(t, k, up = 0, kick = 0) {
      const p = make({hips: [-.02, .5, -.12], lean: [.06, -.35, 0], trunk: [.12 - up * .5, -.2, 0], head: [.05 - up * .5, .42], footL: [.13, .085, .3, 0], footR: [-.16, .11, -.42, 1.1]});
      p[UP] = up + .008 * glance(t, k, .6, .2); p[KICK] = kick; p[RZ] = 1; p[HZ] -= .015 * kick; p[NR] = -.16; return p;
    },
    belly(t, k, up = 0, kick = 0) {
      const u = ease(t / .6), p = blend(acts.crouch(0, k), make({hips: [0, .93, 0], lean: [0, 0, 0], trunk: [-.3, 0, 0], head: [-.7 - up * .3, 0], footL: [.27, .11, -.03, 1.15], footR: [-.25, .1, -.02, 1.2], handL: [.2, 1.6, .1], handR: [-.2, 1.5, .1]}), u);
      p[TIP] = Math.PI / 2 * u; p[UP] = up; p[KICK] = kick * u; p[RZ] = u; return p;
    },
    prone(t, k) { // flat on the ground, arms about his head
      const u = ease(t / .6), lie = make({hips: [0, .93, 0], trunk: [-.04, .03, 0], head: [-.3 + .16 * glance(t, k, 1.2, .2), .6 * glance(t, k + 3, 1.6, .3)], footL: [.2, .11, -.03, 1.15], footR: [-.18, .1, -.02, 1.2], handL: [.27, 1.72, .1], handR: [-.25, 1.7, .1], palmL: [0, 0, 1], palmR: [0, 0, 1], grip: [.35, .35]});
      const p = blend(acts.crouch(0, k), lie, u); p[TIP] = Math.PI / 2 * u; return p;
    },
    // Hands at work on something before him: he rubs it, pats it down, hauls at it, feels along it,
    // and shifts his weight as he does. `high` nought: on the ground; .5 before his belt; 1 over his head.
    tend(t, k, high = .5) {
      const L = 1.7, i = Math.floor(t / L + chance(k)), f = (t / L + chance(k)) - i, job = n => {
        const c = chance(n, k + 2), a = t * 7.4 + k, x = .1 * (chance(n, k + 6) - .5);
        return c < .34 ? [.11 + x, .05 * Math.sin(a), .07 * Math.cos(a), -.13 + x, .04 * Math.sin(a + 2), .06 * Math.cos(a + 2)] : c < .56 ? [.17, .075 * Math.abs(Math.sin(t * 8.2)), .02, -.17, .075 * Math.abs(Math.sin(t * 8.2 + 1.6)), .04]
          : c < .8 ? [.09, .02, -.12 * Math.max(0, Math.sin(t * 4.1)), -.09, .03, -.12 * Math.max(0, Math.sin(t * 4.1))] : [.24 + .05 * Math.sin(t * 2.1), 0, .03, -.05 + .1 * Math.sin(t * 1.7), .03 * Math.sin(t * 5), .06];
      };
      const a = job(i - 1), b = job(i), u = ease(f / .3), h = a.map((q, n) => mix(q, b[n], u)), s = glance(t, k, 2.6, .7), l = glance(t, k + 3, 3.1, .3), away = chance(i, k + 8) > .8 ? ease(f / .15) * ease((1 - f) / .15) : 0;
      const squat = make({hips: [.03 * s, .47 + .02 * Math.sin(t * 1.9), -.17], lean: [.34, .06 * s, -.03 * s], trunk: [.46, .1 * s, 0], head: [-.12 - .2 * away, .1 * l + .7 * away * Math.sign(l || 1)], footL: [.17, .085, .2, 0], footR: [-.16, .12, -.2, .7]});
      const tall = make({hips: [.05 * s, .9, -.05 + .05 * high], lean: [.12 - .1 * high, .05 * s, -.04 * s], trunk: [.42 - .5 * high, .08 * s, .03 * s], head: [.2 - .5 * high - .2 * away, .12 * l + .7 * away * Math.sign(l || 1)], footL: [.15, .085, .14, 0], footR: [-.15, .085, -.12, 0]});
      const p = blend(squat, tall, ease((high - .1) / .3)), y = high < .5 ? mix(.3, .98, high / .5) : mix(.98, 1.82, (high - .5) / .5), z = mix(.5, .4, high);
      p[WL] = h[0]; p[WL + 1] = y + h[1]; p[WL + 2] = z + h[2]; p[WR] = h[3]; p[WR + 1] = y + h[4]; p[WR + 2] = z + h[5];
      for (const [i_, x] of [[PL, -1], [PR, 1]]) { p[i_] = x * .5; p[i_ + 1] = high > .7 ? 0 : -.8; p[i_ + 2] = high > .7 ? 1 : 0; } p[GL] = p[GR] = .35 + .3 * chance(i, k); return p;
    },
    // Straightens up, wipes his brow, hands on his hips, looks about him.
    rest(t, k) {
      const p = acts.stand(t, k), L = 3.6, f = t % L, w = ease(f / .45) * (1 - ease((f - 1.35) / .4)), h = ease((f - 1.5) / .5) * (1 - ease((f - L + .5) / .5));
      hand(p, 'R', [-.03 - .09 * Math.sin(hold(f - .4) * 3.1), 1.58, .16, 0, .1, -1, .4], w); p[NP] += .16 * w; hand(p, 'R', [-.27, 1.0, -.03, 1, 0, 0, .45], h); hand(p, 'L', [.27, 1.0, -.03, -1, 0, 0, .45], h); p[TP] -= .08 * h; p[NW] = .6 * glance(t, k, 1.3, .3); return p;
    },
    // Bent low at a run, with fire over his head.
    duck(gone, k) { const p = run(gone); p[HY] -= .13; p[HZ] -= .1; p[HP] += .32; p[TP] += .34; p[NP] -= .5; p[NW] += .3 * glance(gone, k, 1.9); for (const w of [WL, WR]) { p[w + 1] -= .16; p[w + 2] += .16; } return p; },
    // On his belly, elbow and knee by turns.
    crawl(gone, k) {
      const a = gone * 7.2 + k, s = Math.sin(a), p = acts.prone(9, k); p[HX] = .03 * s; p[HR] = .1 * s; p[TR] = -.12 * s; p[NP] = -.55; p[NW] = .25 * glance(gone, k, .7);
      p[WL + 1] = 1.5 + .17 * s; p[WR + 1] = 1.5 - .17 * s; p[WL] = .24; p[WR] = -.24; p[FL + 1] = .16 + .2 * Math.max(0, -s); p[FR + 1] = .16 + .2 * Math.max(0, s); p[FL] = .2 + .12 * Math.max(0, -s); p[FR] = -.2 - .12 * Math.max(0, s); return p;
    },
    // His back on fire: bent away from it, he runs without looking where, beating at it with both arms.
    flail(gone, k) {
      const p = sprint(gone), a = gone * 2.3 + k, s = Math.sin(a), c = Math.sin(a * 1.31 + 1.7); p[TP] += .34 + .12 * c; p[TW] += .34 * s; p[HR] += .10 * c; p[NP] -= .42 + .14 * s; p[NW] += .5 * c; p[HY] -= .05;
      p[WL] = .40 + .10 * c; p[WL + 1] = 1.42 + .26 * s; p[WL + 2] = .06 + .26 * c; p[WR] = -.40 + .10 * s; p[WR + 1] = 1.42 - .26 * s; p[WR + 2] = .06 - .26 * c; p[GL] = p[GR] = .15; p[JW] = 1; return p;
    },
    // Down, and over and over on the ground to put it out; `long` seconds, and less and less in it.
    writhe(u, k, long) {
      const a = (1 - ease((u - long + 2) / 1.9)), t = u * 6.4 + k, s = Math.sin(t), c = Math.sin(t * .73 + 2), p = acts.fall(9, 1);
      p[HP] += .16 * s; p[TP] += .10 + .30 * c; p[TR] += .22 * s; p[NP] += -.35 * Math.abs(c); p[NW] = .5 * s; p[JW] = .5 + .5 * a;
      p[FL + 1] = .34 + .24 * s; p[FL + 2] = -.02 - .20 * Math.max(0, s); p[FR + 1] = .34 - .24 * s; p[FR + 2] = -.02 - .20 * Math.max(0, -s);
      p[WL] = .27 + .08 * c; p[WL + 1] = 1.40 + .20 * c; p[WL + 2] = .20 + .10 * s; p[WR] = -.27 + .08 * s; p[WR + 1] = 1.40 - .20 * c; p[WR + 2] = .20 - .10 * s; p[TIP] = Math.PI / 2 * ease(u / .5);
      return a > .999 ? p : blend(acts.charred(k), p, a);
    },
    // How far he has rolled over by then.
    rolled: (u, k, long) => 2.5 * Math.sin(u * 2.35 + (k % 1)) * ease(u / .7) * (1 - ease((u - long + 2.2) / 2)),
    // What the fire leaves: drawn up, the arms bent before him.
    charred(k) {
      const p = acts.fall(9, 1), c = chance(k, 9) - .5; p[FL + 1] = .30 + .1 * c; p[FR + 1] = .22 - .1 * c; p[FL + 2] = p[FR + 2] = -.08; p[WL] = .25; p[WR] = -.24; p[WL + 1] = 1.34; p[WR + 1] = 1.26 + .1 * c; p[WL + 2] = p[WR + 2] = .16; p[TP] += .12; p[NW] = .8 * (c > 0 ? 1 : -1); p[JW] = .4; p[GL] = p[GR] = .8; return p;
    },
    // Picked up by a blast: folded round it, arms and legs after him, and down as he comes.
    hurl(t, k, way, flight) {
      const u = hold(t / flight), lie = acts.fall(9, way), c = chance(k, 3), air = make({hips: [0, .84, 0], lean: [-.25 * way, 0, .3 * (c - .5)], trunk: [.5 * way, .5 * (c - .5), .2], head: [.4 * way, .3], footL: [.3, .2 + .16 * c, -.28 * way, .8], footR: [-.24, .34, -.1 * way, .7], handL: [.55, 1.35 + .2 * Math.sin(t * 9), .3 * way], handR: [-.5, 1.5 + .2 * Math.sin(t * 9 + 2), .22 * way], grip: [.15, .2]});
      const p = blend(blend(acts.stand(0, k), air, ease(u / .25)), lie, ease((u - .55) / .5)); p[TIP] = way * (Math.PI / 2 * ease(u * .95 + .05) + .5 * (.5 + c) * Math.sin(Math.PI * u) * u); p[JW] = .6; return p;
    },
    // One who lies already, flung up once more: nothing in him holds.
    toss(t, k, way, flight) {
      const u = hold(t / flight), lie = acts.fall(9, way), p = lie.slice(), s = Math.sin(Math.PI * u), c = chance(k, 7) - .5;
      p[TP] += .5 * s * way; p[TW] += .8 * c * s; p[HR] += 1.1 * c * s; p[FL + 1] += .3 * s; p[FR + 2] += .28 * s * -way; p[WL + 1] += .3 * s; p[WR + 1] += .35 * s; p[WL + 2] -= .2 * s * way; p[TIP] = way * (Math.PI / 2 + .55 * c * s); p[NP] += .4 * s; return p;
    },
    fall(t, k) { // thrown on his face or his back; k says which
      // On his face one arm lies up beside his head, the other along him; on his back the arms lie open.
      const u = hold(t / .55), way = k > 0 ? 1 : -1, lie = way > 0
        ? make({hips: [0, .93, 0], trunk: [-.05, .06, .05], head: [-.1, .9], footL: [.17, .1, -.03, 1.1], footR: [-.13, .12, -.02, 1.2], handL: [.4, 1.62, .1], handR: [-.36, .92, .1], palmL: [0, 0, 1], palmR: [0, 0, -1], grip: [.3, .4]})
        : make({hips: [0, .93, 0], trunk: [.04, -.06, -.04], head: [-.05, .5], footL: [.24, .15, .06, .6], footR: [-.15, .1, .03, .7], handL: [.52, 1.12, -.09], handR: [-.42, .9, -.09], palmL: [0, 0, 1], palmR: [0, 0, 1], grip: [.4, .4]});
      const p = blend(make({hips: [0, .84, 0], trunk: [.12 * way, .1, 0], handL: [.4, 1.2, .2], handR: [-.36, 1.1, .2]}), lie, ease(u));
      p[TIP] = way * Math.PI / 2 * u * u; p[JW] = .5; return p;
    }
  };

  // ---- the bones that reach it --------------------------------------------
  const B = Object.fromEntries(['hips', 'spine', 'chest', 'neck', 'head', 'armL', 'foreL', 'handL', 'armR', 'foreR', 'handR', 'thighL', 'shinL', 'footL', 'thighR', 'shinR', 'footR', 'fingL', 'tipL', 'thumbL', 'fingR', 'tipR', 'thumbR', 'jaw'].map((n, i) => [n, i]));
  const m4 = new T.Matrix4(), X = V(), Y = V(), Z = V();
  const frame = (along, bulge, to) => { X.copy(along).normalize(); Z.copy(bulge).addScaledVector(X, -bulge.dot(X)).normalize(); Y.crossVectors(Z, X); return to.setFromRotationMatrix(m4.makeBasis(X, Y, Z)); };
  function man(kind, tint, k = 0) {
    const made = kit.man(kind, tint), J = made.joints.map(a => V(...a)), at = J.map(() => V()), rot = J.map(Q), own = J.map(Q), len = {};
    const limb = [['armL', 'foreL', 'handL', -1], ['armR', 'foreR', 'handR', -1], ['thighL', 'shinL', 'footL', 1], ['thighR', 'shinR', 'footR', 1]].map(([a, b, c, way]) => {
      const A = J[B[a]], M = J[B[b]], E = J[B[c]], bulge = V(0, 0, way);
      frame(M.clone().sub(A), bulge, own[B[a]]).invert(); frame(E.clone().sub(M), bulge, own[B[b]]).invert();
      return {arm: a[0] === 'a', a: B[a], b: B[b], c: B[c], one: A.distanceTo(M), two: M.distanceTo(E)};
    });
    const d = V(), pole = V(), mid = V(), e = new T.Euler(0, 0, 0, 'YXZ'), qa = Q(), qb = Q();
    const child = (i, p) => { at[i].copy(J[i]).sub(J[p]).applyQuaternion(rot[p]).add(at[p]); };
    function reach(l, x, y, z, bulge) {
      const from = at[l.a]; d.set(x, y, z).sub(from);
      // An arm comes to its full length little by little, or the elbow would snap straight.
      const whole = l.one + l.two, asked = d.length(), far = l.arm && asked > .93 * whole ? whole * (.998 - .068 * Math.exp((.93 - asked / whole) / .068)) : Math.min(asked, whole * .998), near = Math.max(far, Math.abs(l.one - l.two) + .01); d.normalize();
      const along = (l.one * l.one - l.two * l.two + near * near) / (2 * near), out = Math.sqrt(Math.max(1e-6, l.one * l.one - along * along));
      pole.copy(bulge).addScaledVector(d, -bulge.dot(d)).normalize();
      mid.copy(from).addScaledVector(d, along).addScaledVector(pole, out); at[l.b].copy(mid); at[l.c].copy(from).addScaledVector(d, near);
      const p = pole.clone();
      frame(mid.clone().sub(from), p, qa); rot[l.a].copy(qa).multiply(own[l.a]);
      frame(at[l.c].clone().sub(mid), p, qa); rot[l.b].copy(qa).multiply(own[l.b]);
    }
    // How thick he is about the trunk, clothes and all, every tenth of a metre up: how far to his left, his right, back and front.
    const girth = (() => {
      const {position: P, skinIndex: I, skinWeight: S} = made.mesh.geometry.attributes, rows = Array.from({length: 18}, () => ({l: [], r: [], z: []})), trunk = new Set([B.hips, B.spine, B.chest, B.thighL, B.thighR]);
      for (let i = 0; i < P.count; i++) { if (S.getX(i) < .5 || !trunk.has(I.getX(i))) continue; const o = rows[hold(Math.floor(P.getY(i) * 10), 0, 17)]; const x = P.getX(i); o[x > 0 ? 'l' : 'r'].push(Math.abs(x)); o.z.push(P.getZ(i)); }
      const at = (list, u) => list.sort((a, b) => a - b)[Math.floor((list.length - 1) * u)];
      return rows.map(({l, r, z}) => Math.min(l.length, r.length) > 8 ? {l: at(l, .95), r: at(r, .95), back: at(z, .02), front: at(z, .98)} : null);
    })();
    const filled = girth.map((g, i) => g || girth.map((q, j) => [q, Math.abs(i - j)]).filter(([q]) => q).sort((a, b) => a[1] - b[1])[0][0]), about = {l: 0, r: 0, back: 0, front: 0};
    // Between two rows it is in between, so that nothing leaps as a hand goes up or down along him.
    function broad(y) { const k = hold(y * 10 - .5, 0, 16.999), i = Math.floor(k), a = filled[i], b = filled[i + 1]; for (const n in about) about[n] = mix(a[n], b[n], k - i); return about; }
    const inside = V(), bulge = V(), out = V(), pushed = V(), sent = V();
    // Moves a point that lies within him out to the cloth and `room` further; how far it had to.
    // All of it goes over smoothly, from hips to chest and from sideways to forwards: a hand that
    // rests against him must not leap between two ways out.
    function clear(p, room, share = 1) {
      const up_ = ease((p.y - at[B.spine].y + .07) / .14); sent.set(0, 0, 0);
      for (const [b, part] of [[B.hips, 1 - up_], [B.chest, up_]]) {
        if (part < .001) continue;
        inside.copy(p).sub(at[b]).applyQuaternion(qb.copy(rot[b]).invert()).add(J[b]);
        const g = broad(inside.y), a = mix(g.r, g.l, ease(inside.x / .08 + .5)) + room, z = (g.front + g.back) / 2, r = (g.front - g.back) / 2 + room, x = inside.x / a, w = (inside.z - z) / r, k = Math.hypot(x, w);
        if (k >= 1) continue;
        const ahead = ease((w + .4) / .4) * (1 - ease((Math.abs(x) - .6) / .3)), far = 1 / Math.max(k, .05) - 1;
        pushed.set(inside.x * far * (1 - ahead), 0, mix((inside.z - z) * far, z + r * Math.sqrt(Math.max(0, 1 - x * x)) - inside.z, ahead)).multiplyScalar(part * share * ease((inside.y - .56) / .12));
        sent.add(pushed.applyQuaternion(rot[b]));
      }
      p.add(sent); return sent.length();
    }
    // The hands: `a` runs from the wrist to the fingers, `p` out of the palm, as they lie in the bones.
    const hands = [[limb[0], 1, B.fingL], [limb[1], -1, B.fingR]].map(([l, s, f]) => {
      const a = J[l.c].clone().sub(J[l.b]).normalize(), t = V(0, 0, 1).addScaledVector(a, -a.z).normalize();
      return {l, s, f, a, p: V().crossVectors(a, t).multiplyScalar(s), t};
    });
    const a = V(), n = V(), c = V(), palm = V(), aimed = V(), wrist = V();
    const turnTo = (from, to, most, share, q_) => { q_.setFromUnitVectors(from, to); const w = 2 * Math.acos(hold(q_.w, -1, 1)); return w > 1e-4 ? q_.slerp(qc.identity(), 1 - Math.min(1, most / w) * share) : q_; }, qc = Q();
    // Turns the hand towards what is asked of it, no further than a wrist goes; the forearm rolls with it.
    function set_(h, palm, aimed, grip) {
      const {l, s, f} = h, r = rot[l.c].copy(rot[l.b]), way = aimed.length(), look = palm.length();
      if (way > .01) r.premultiply(turnTo(a.copy(h.a).applyQuaternion(r), n.copy(aimed).normalize(), .95, Math.min(1, way), qa));
      if (look > .01) {
        a.copy(h.a).applyQuaternion(r); n.copy(h.p).applyQuaternion(r); c.copy(palm).addScaledVector(a, -palm.dot(a));
        if (c.length() > .1) {
          c.normalize(); const over = Math.atan2(inside.crossVectors(n, c).dot(a), n.dot(c)), roll = hold(over, -1.5, 1.5) * ease((Math.PI - Math.abs(over)) / .7) * Math.min(1, look) * hold(c.length());
          r.premultiply(qa.setFromAxisAngle(a, roll));
          c.copy(at[l.c]).sub(at[l.b]).normalize(); rot[l.b].premultiply(qa.setFromAxisAngle(c, roll * .55));
        }
      }
      // Fingers close towards the palm, the thumb across it.
      n.crossVectors(h.a, h.p); child(f, l.c); rot[f].copy(r).multiply(qa.setFromAxisAngle(n, grip * 1.45)); child(f + 1, f); rot[f + 1].copy(rot[f]).multiply(qa.setFromAxisAngle(n, grip * 1.65));
      child(f + 2, l.c); rot[f + 2].copy(r).multiply(qa.setFromAxisAngle(h.a, s * -.55 * grip)).multiply(qb.setFromAxisAngle(n, grip * .5));
    }
    function arm(h, p, i, tip) {
      const {l, s} = h, up = hold((p[i + 1] - .85) / .35);
      wrist.set(p[i], p[i + 1], p[i + 2]);
      // An elbow goes back and out, and down once the hand is high; on the ground it lies flat.
      const elbow = more => bulge.set(s * (mix(.25, .5, up) + more), mix(-.1, -1, up), -1 + .6 * up).lerp(out.set(s, -.25, 0), tip);
      const share = 1 - ease((tip - .3) / .3); let more = 0;
      for (let j = 0; ; j++) {
        reach(l, wrist.x, wrist.y, wrist.z, elbow(more));
        if (j === 5 || !share) break;
        // The deeper the elbow lies in him, the further out it goes.
        out.copy(at[l.b]); more = Math.min(1.6, more + 9 * clear(out, .035, share)); clear(wrist, .045, share);
        c.copy(at[l.c]).addScaledVector(a.copy(at[l.c]).sub(at[l.b]).normalize(), .1); out.copy(c); clear(out, .04, share); wrist.add(out.sub(c));
      }
    }

    // ---- his rifle: muzzle = +Z, up = +Y; where the hands close on it --------
    const GRIP = V(0, -.012, -.232), GUARD = V(0, .062, .085), BUTT = V(0, .02, -.5), gun = {position: V(), quaternion: Q()}, gx = V(), gy = V(), gz = V();
    const front = Math.max(...[11, 12, 13].map(i => girth[i]?.front ?? .15)), back = Math.min(...[11, 12, 13, 14].map(i => girth[i]?.back ?? -.15));
    // Closes a hand on a spot: `palm` is where its palm looks, `long` from wrist to palm, `thick` how far off the bone the thing lies.
    function clasp(h, spot, look, grip, long = .1, thick = .034, elbow = null) {
      const at_ = spot, palm = look.clone().normalize(); aimed.copy(at_).sub(at[h.l.a]).normalize();
      for (let j = 0; j < 5; j++) {
        aimed.addScaledVector(palm, -aimed.dot(palm)).normalize(); wrist.copy(at_).addScaledVector(aimed, -long).addScaledVector(palm, -thick);
        reach(h.l, wrist.x, wrist.y, wrist.z, elbow ? bulge.copy(elbow) : bulge.set(h.s * .75, -1, -.35)); aimed.lerp(a.copy(at[h.l.c]).sub(at[h.l.b]).normalize(), .7);
      }
      aimed.addScaledVector(palm, -aimed.dot(palm)).normalize(); set_(h, palm, aimed.clone(), grip);
    }
    function onRifle(elbowR = null, elbowL = null) {
      for (const [h, spot, px, py, thick, e_] of [[hands[1], GRIP, 1, 0, .034, elbowR], [hands[0], GUARD, 0, 1, .038, elbowL]]) clasp(h, V().copy(spot).applyQuaternion(gun.quaternion).add(gun.position), V(px, py, 0).applyQuaternion(gun.quaternion), h.s > 0 ? .95 : .85, .1, thick, e_);
    }
    function carry() {
      // Across the chest: butt before the right shoulder, muzzle low to the left.
      gz.set(.72, -.62, .24).normalize(); gx.set(0, 1, .35).cross(gz).normalize(); gy.crossVectors(gz, gx);
      gun.quaternion.setFromRotationMatrix(m4.makeBasis(gx, gy, gz)); gun.position.set(.13, J[B.chest].y - .03, front + .075).sub(J[B.chest]).applyQuaternion(rot[B.chest]).add(at[B.chest]); gun.quaternion.premultiply(rot[B.chest]);
    }
    const GP = V(), GQ = new T.Quaternion(), GP_ = V(), GQ_ = new T.Quaternion(), LOW = [V(-.8, 0, .7), V(.7, 0, .8)], FREE = [V(-.8, -.6, -.2), V(.25, -1, 0)];
    function hold_(p) {
      carry(); const u = p[RZ]; if (u < .001) return onRifle();
      GP.copy(gun.position); GQ.copy(gun.quaternion); shoulder(p); if (u < 1) { gun.position.lerp(GP, 1 - u); gun.quaternion.slerp(GQ, 1 - u); }
      if (u < .5) onRifle(); else onRifle(...(p[TIP] > .8 ? LOW : FREE));
    }
    // The butt in his shoulder, the muzzle straight before him and `up`; he may lie on his belly.
    function shoulder(p) {
      const a_ = p[UP] + p[KICK] * .035, back_ = qb.setFromAxisAngle(d.set(1, 0, 0), p[TIP]).invert().clone();
      gz.set(0, Math.sin(a_), Math.cos(a_)).applyQuaternion(back_); gx.set(0, Math.cos(a_), -Math.sin(a_)).applyQuaternion(back_).cross(gz).normalize(); gy.crossVectors(gz, gx);
      gun.quaternion.setFromRotationMatrix(m4.makeBasis(gx, gy, gz));
      out.set(-.115, J[B.armR].y + .015, Math.min(front, .16) - .01).sub(J[B.chest]).applyQuaternion(rot[B.chest]).add(at[B.chest]);
      gun.position.copy(BUTT).applyQuaternion(gun.quaternion).negate().add(out).addScaledVector(gz, -.022 * p[KICK]).addScaledVector(gy, -.02);
    }
    function sling() { // down his back, muzzle over the left shoulder
      gz.set(.36, .93, .03).normalize(); gx.set(0, 0, 1); gx.addScaledVector(gz, -gx.dot(gz)).normalize(); gy.crossVectors(gz, gx);
      gun.quaternion.setFromRotationMatrix(m4.makeBasis(gx, gy, gz)).premultiply(rot[B.chest]); gun.position.set(-.01, J[B.chest].y + .03, back - .018).sub(J[B.chest]).applyQuaternion(rot[B.chest]).add(at[B.chest]);
    }
    // The strap: one band over the left shoulder, across the chest and round the right side.
    function strap() {
      const n_ = 40, pos = new Float32Array((n_ + 1) * 6), f = [], g = new T.BufferGeometry();
      for (let i = 0; i <= n_; i++) {
        const th = i / n_ * Math.PI * 2, x = Math.sin(th), z = Math.cos(th), y = J[B.chest].y + .06 + .2 * x, o = girth[hold(Math.floor(y * 10), 0, 17)] || girth[13], b = girth[hold(Math.floor(y * 10) + 1, 0, 17)] || o, k = y * 10 % 1;
        const wide = x > 0 ? mix(o.l, b.l, k) : mix(o.r, b.r, k), zc = mix(o.front + o.back, b.front + b.back, k) / 2, deep = mix(o.front - o.back, b.front - b.back, k) / 2;
        for (const [j, e_] of [[0, -.016], [1, .016]]) pos.set([x * (wide * (x > 0 ? .62 : 1) + .012) - J[B.chest].x, y + e_ - J[B.chest].y, zc + z * (deep + .014) - J[B.chest].z], i * 6 + j * 3);
        if (i < n_) f.push(i * 2, i * 2 + 2, i * 2 + 1, i * 2 + 1, i * 2 + 2, i * 2 + 3);
      }
      g.setAttribute('position', new T.BufferAttribute(pos, 3)); g.setIndex(f); g.computeVertexNormals();
      const m = new T.Mesh(g, kit.burn(new T.MeshStandardMaterial({color: 0x2a2419, roughness: .95, side: T.DoubleSide}), made.char, made.warm)); m.castShadow = true; return m;
    }
    // `rifle` null, 'held' or 'slung'; where it is then stands in `gun`. `grab` {L, R}: a spot
    // each, which way the palm lies on it, how closed: his own metres.
    const spot_ = V(), look_ = V();
    const slungP = V(), slungQ = Q(), natural = V(), natural_ = V();
    // Where the palm of a hand is now, and which way it looks.
    const palmAt = h => { natural.copy(h.a).multiplyScalar(.095).addScaledVector(h.p, .03).applyQuaternion(rot[h.l.c]).add(at[h.l.c]); natural_.copy(h.p).applyQuaternion(rot[h.l.c]); };
    // `rifle`: null he has none, 1 it is in his hands, 0 on his back, between them on the way; `firm` how far his hands have closed on what he grabs.
    function set(p, rifle = null, grab = null, firm = 1) {
      const tall = J[B.hips].y / .95, tip = hold(Math.abs(p[TIP]) / 1.2), [firmL, firmR] = Array.isArray(firm) ? firm : [firm, firm];
      at[0].set(p[HX], p[HY] * tall, p[HZ]); rot[0].setFromEuler(e.set(p[HP], p[HW], p[HR]));
      child(B.spine, B.hips); rot[B.spine].copy(rot[0]).multiply(qa.setFromEuler(e.set(p[TP] * .42, p[TW] * .4, p[TR] * .4)));
      child(B.chest, B.spine); rot[B.chest].copy(rot[B.spine]).multiply(qa.setFromEuler(e.set(p[TP] * .58, p[TW] * .6, p[TR] * .6)));
      child(B.neck, B.chest); rot[B.neck].copy(rot[B.chest]).multiply(qa.setFromEuler(e.set(p[NP] * .35, p[NW] * .35, p[NR] * .4)));
      child(B.head, B.neck); rot[B.head].copy(rot[B.neck]).multiply(qa.setFromEuler(e.set(p[NP] * .65, p[NW] * .65, p[NR] * .6)));
      child(B.armL, B.chest); child(B.armR, B.chest); child(B.thighL, B.hips); child(B.thighR, B.hips);
      child(B.jaw, B.head); rot[B.jaw].copy(rot[B.head]).multiply(qa.setFromAxisAngle(d.set(1, 0, 0), .2 * hold(p[JW])));
      if (rifle === 1) hold_(p);
      else {
        for (const [h, i, q, g, w] of [[hands[0], WL, PL, AL, GL], [hands[1], WR, PR, AR, GR]]) { arm(h, p, i, tip); set_(h, palm.set(p[q], p[q + 1], p[q + 2]), aimed.set(p[g], p[g + 1], p[g + 2]), p[w]); }
        const reaches = (h, spot, look, grip, long, thick, elbow, u) => { if (u < 1) { palmAt(h); spot.lerp(natural, 1 - u); look.lerp(natural_, 1 - u); const {a: A, b: M, c: E} = h.l; c.copy(at[E]).sub(at[A]).normalize(); n.copy(at[M]).sub(at[A]); n.addScaledVector(c, -n.dot(c)).normalize(); elbow = elbow.clone().normalize().lerp(n, 1 - u); } clasp(h, spot, look, grip * u + .3 * (1 - u), long, thick, elbow); };
        if (grab) for (const [h, g, firm] of [[hands[0], grab.L, firmL], [hands[1], grab.R, firmR]]) if (g && firm > .001) reaches(h, spot_.set(g[0], g[1], g[2]).clone(), look_.set(g[3], g[4], g[5]).clone(), g[6] ?? .8, .095, .03, V(h.s * (1.1 + (g[7] || 0)), -.6 + .75 * (g[7] || 0), -.3), ease(firm));
        if (rifle != null) {
          sling(); if (rifle > 0) { // round his right side, muzzle first
            slungP.copy(gun.position); slungQ.copy(gun.quaternion); const was = [at.map(q => q.clone()), rot.map(q => q.clone())]; hold_(p); at.forEach((q, i) => q.copy(was[0][i])); rot.forEach((q, i) => q.copy(was[1][i]));
            const u = ease(rifle), swing = Math.sin(Math.PI * u); gun.position.lerpVectors(slungP, GP_.copy(gun.position), u).add(d.set(-.26 * swing, .04 * swing, .05 * swing)); gun.quaternion.slerpQuaternions(slungQ, GQ_.copy(gun.quaternion), u);
            for (const [h, spot, px, py, thick, from] of [[hands[1], GRIP, 1, 0, .034, .12], [hands[0], GUARD, 0, 1, .038, .5]]) { const c_ = ease((u - from) / .4); if (c_ > 0) reaches(h, V().copy(spot).applyQuaternion(gun.quaternion).add(gun.position), V(px, py, 0).applyQuaternion(gun.quaternion), .9, .1, thick, FREE[h.s > 0 ? 1 : 0], c_); }
          }
        }
      }
      for (const [l, i, s] of [[limb[2], FL, 1], [limb[3], FR, -1]]) reach(l, p[i], p[i + 1], p[i + 2], bulge.set(s * .16, 0, 1));
      rot[B.footL].setFromEuler(e.set(p[FL + 3], .1, 0)); rot[B.footR].setFromEuler(e.set(p[FR + 3], -.1, 0));
      if (p[TIP]) {
        qb.setFromAxisAngle(d.set(1, 0, 0), p[TIP]); const lie = Math.abs(Math.sin(p[TIP])) * (p[TIP] > 0 ? front : -back) * .92;
        for (let i = 0; i < J.length; i++) { at[i].applyQuaternion(qb); at[i].y += lie; rot[i].premultiply(qb); }
        gun.position.applyQuaternion(qb); gun.position.y += lie; gun.quaternion.premultiply(qb);
      }
      made.bones.forEach((b, i) => { b.position.copy(at[i]); b.quaternion.copy(rot[i]); });
      // The middle between the palms, where a load rests.
      load.set(0, 0, 0); for (const h of hands) load.add(c.copy(h.a).multiplyScalar(.1).addScaledVector(h.p, .03).applyQuaternion(rot[h.l.c]).add(at[h.l.c])); load.multiplyScalar(.5);
    }
    const load = V();
    const palm_ = (i, to) => to.copy(hands[i].p).applyQuaternion(rot[hands[i].l.c]);
    return {...made, set, palm: palm_, GRIP, GUARD, k, tint, at, rot, B, gun, load, strap, front};
  }
  return {man, acts, PUFF, fidget, blend, make, walk, run, sprint, ease, glance, chance, slots: {WL, WR, FL, FR, HX, HY, HZ, TIP, JW}};
};
