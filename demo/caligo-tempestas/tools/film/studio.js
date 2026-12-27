// The film before the film: every machine, man and fire of the demo taken to a
// white room and taken apart, along the lines spoken in script.json.
FILM.run = async () => {
  const T = THREE, M = createModeling(T), CM = CaligoModels, {fps, stills, only} = FILM.opt, pen = FILM.pen;
  const plan = await (await fetch('/clips/plan.json')).json(), total = plan.at(-1).at + plan.at(-1).long;
  const INK = '#17191b', SOFT = '#8b9094', HOT = '#e2571e', PAPER = '#f6f6f4', HAN = '"PingFang SC"', NUM = '"DIN Alternate","PingFang SC"';
  const clamp = (v, a = 0, b = 1) => Math.min(b, Math.max(a, v)), mix = (a, b, u) => a + (b - a) * u;
  const ease = (a, b, x) => { const u = clamp((x - a) / (b - a)); return u * u * u * (u * (u * 6 - 15) + 10); };
  const out = (a, b, x) => 1 - (1 - clamp((x - a) / (b - a))) ** 3;
  const V = (x = 0, y = 0, z = 0) => new T.Vector3(x, y, z);

  // ---- the room
  const gl = new T.WebGLRenderer({canvas: document.getElementById('c'), antialias: true, preserveDrawingBuffer: true});
  gl.setPixelRatio(1.5); gl.setSize(1920, 1080);
  gl.shadowMap.enabled = true; gl.shadowMap.type = T.PCFShadowMap;
  gl.toneMapping = T.ACESFilmicToneMapping; gl.toneMappingExposure = 1.12;
  const scene = new T.Scene(), cam = new T.PerspectiveCamera(24, 16 / 9, .1, 2000);
  scene.background = new T.Color(PAPER);
  scene.environment = CM.overcast(T, gl); scene.environmentIntensity = 1.25;
  scene.add(new T.HemisphereLight(0xffffff, 0xd8dadd, 1.0));
  const key = new T.DirectionalLight(0xfffaf2, 2.3); key.castShadow = true; key.shadow.mapSize.set(4096, 4096); key.shadow.radius = 5; key.shadow.normalBias = .02; key.shadow.bias = -.0002;
  scene.add(key, key.target);
  const light = (x, z, reach, low = 1.9) => { key.target.position.set(x, 0, z); key.position.set(x + reach * .7, reach * low, z + reach * .75); const c = key.shadow.camera; c.left = c.bottom = -reach; c.right = c.top = reach; c.near = .5; c.far = reach * 5; c.updateProjectionMatrix(); };
  const floor = new T.Mesh(new T.PlaneGeometry(900, 900).rotateX(-Math.PI / 2), new T.ShadowMaterial({opacity: .17, color: 0x20242a})); floor.receiveShadow = true; scene.add(floor);
  const eye = (px, py, pz, tx, ty, tz, fov) => { cam.position.set(px, py, pz); cam.fov = fov; cam.updateProjectionMatrix(); cam.lookAt(tx, ty, tz); cam.updateMatrixWorld(); };
  const at = p => { const q = V().copy(p).project(cam); return [(q.x + 1) * 960, (1 - q.y) * 540, q.z < 1]; };

  // Unpainted, and painted; a plane between them passes over the thing.
  const REAL = new T.Plane(V(-1, 0, 0), 1e6), CLAY = new T.Plane(V(1, 0, 0), -1e6);
  gl.localClippingEnabled = true;
  const clay = new T.MeshStandardMaterial({color: 0xa4a8ac, roughness: .62, metalness: .04, side: T.DoubleSide, clippingPlanes: [CLAY]});
  const grey = new T.MeshStandardMaterial({color: 0xc9cbcd, roughness: .7, side: T.DoubleSide});
  const painted = new Set();
  const paint = m => { for (const x of [m].flat()) if (!painted.has(x)) { painted.add(x); x.clippingPlanes = [REAL]; x.clipShadows = false; } };
  // `amount` 0: all clay, 1: all paint, along an axis from a to b.
  const wipe = (axis, a, b, amount) => { const n = V(...axis), d = mix(a, b, amount); if (amount <= 0) { REAL.set(V(0, 1, 0), -1e6); CLAY.set(V(0, 1, 0), 1e6); } else if (amount >= 1) { REAL.set(V(0, 1, 0), 1e6); CLAY.set(V(0, 1, 0), -1e6); } else { REAL.set(n.clone().negate(), d); CLAY.set(n, -d); } };
  // Gives every part a clay twin that follows it.
  function twin(root) {
    const all = []; root.traverse(o => { if (o.isMesh) all.push(o); });
    for (const o of all) {
      paint(o.material); o.castShadow = o.receiveShadow = true;
      let c;
      if (o.isInstancedMesh) { c = new T.InstancedMesh(o.geometry, clay, o.count); c.instanceMatrix = o.instanceMatrix; }
      else if (o.isSkinnedMesh) { c = new T.SkinnedMesh(o.geometry, clay); c.bind(o.skeleton, o.bindMatrix); }
      else c = new T.Mesh(o.geometry, clay);
      c.castShadow = c.receiveShadow = true; c.frustumCulled = o.frustumCulled = false; o.add(c);
    }
    return root;
  }
  const count = root => { let n = 0, t = 0; root.traverse(o => { if (o.isMesh) { n++; const g = o.geometry; t += (g.index ? g.index.count : g.attributes.position.count) / 3 * (o.isInstancedMesh ? o.count : 1); } }); return [n, Math.round(t)]; };
  const group = name => { const g = new T.Group(); g.name = name; g.visible = false; scene.add(g); return g; };

  // ---- drawing on the glass
  const font = (px, w = 500, f = HAN) => { pen.font = `${w} ${px}px ${f}`; };
  const text = (s, x, y, {px = 30, w = 500, f = HAN, c = INK, a = 1, align = 'left', gap = 0} = {}) => { pen.save(); pen.globalAlpha *= a; font(px, w, f); pen.letterSpacing = gap + 'px'; pen.textAlign = align; pen.textBaseline = 'alphabetic'; pen.fillStyle = c; pen.fillText(s, x, y); const l = pen.measureText(s).width; pen.restore(); return l; };
  const line = (pts, {c = INK, w = 2, a = 1, dash = [], upto = 1} = {}) => {
    pen.save(); pen.globalAlpha *= a; pen.strokeStyle = c; pen.lineWidth = w; pen.setLineDash(dash); pen.lineJoin = 'round'; pen.beginPath();
    let whole = 0; for (let i = 1; i < pts.length; i++) whole += Math.hypot(pts[i][0] - pts[i - 1][0], pts[i][1] - pts[i - 1][1]);
    let left = whole * upto; pen.moveTo(...pts[0]);
    for (let i = 1; i < pts.length && left > 0; i++) { const d = Math.hypot(pts[i][0] - pts[i - 1][0], pts[i][1] - pts[i - 1][1]), u = Math.min(1, left / (d || 1)); pen.lineTo(mix(pts[i - 1][0], pts[i][0], u), mix(pts[i - 1][1], pts[i][1], u)); left -= d; }
    pen.stroke(); pen.restore();
  };
  const dot = (x, y, r = 5, c = INK, a = 1) => { pen.save(); pen.globalAlpha *= a; pen.fillStyle = c; pen.beginPath(); pen.arc(x, y, r, 0, 7); pen.fill(); pen.restore(); };
  // A name led off from a point: up and across, then the words on the line.
  function tag(p, name, note, u, dx = 120, dy = -90, long = 150) {
    if (u <= 0) return; const [x, y] = Array.isArray(p) ? p : at(p), s = Math.sign(dx);
    dot(x, y, 5, INK, Math.min(1, u * 3)); line([[x, y], [x + dx, y + dy], [x + dx + s * long, y + dy]], {upto: out(0, .7, u)});
    const a = ease(.35, 1, u), tx = s > 0 ? x + dx + 6 : x + dx - 6, al = s > 0 ? 'left' : 'right';
    text(name, tx, y + dy - 14, {px: 30, w: 600, a, align: al}); if (note) text(note, tx, y + dy + 34, {px: 24, w: 500, f: NUM, c: SOFT, a, align: al});
  }
  // A figure with its name above and a rule below.
  function figure(x, y, name, value, unit, u) {
    if (u <= 0) return; const a = ease(0, .6, u); text(name, x, y, {px: 28, w: 600, a});
    const l = text(value, x, y + 66, {px: 66, w: 700, f: NUM, a}); text(unit, x + l + 14, y + 64, {px: 28, w: 500, a});
    line([[x, y + 88], [x + Math.max(220, l + 90), y + 88]], {upto: out(.1, 1, u), w: 2});
  }
  const thousands = n => Math.round(n).toLocaleString('en-US');
  function corners(x, y, w, h, u, c = INK) { const l = 26; for (const [cx, cy, sx, sy] of [[x, y, 1, 1], [x + w, y, -1, 1], [x, y + h, 1, -1], [x + w, y + h, -1, -1]]) line([[cx + sx * l, cy], [cx, cy], [cx, cy + sy * l]], {a: u, c, w: 2}); }

  // ---- pictures of the film itself
  const clips = await (await fetch('/clips/clips.json')).json().catch(() => ({})), kept = new Map();
  async function frame(name, i) {
    const n = clips[name]; if (!n) return null;
    const k = `${name}/${String(clamp(Math.floor(i), 0, n - 1) + 1).padStart(5, '0')}.jpg`;
    if (!kept.has(k)) { if (kept.size > 24) kept.delete(kept.keys().next().value); kept.set(k, await createImageBitmap(await (await fetch('/clips/' + k)).blob())); }
    return kept.get(k);
  }
  const BAND = [0, 139, 1920, 803];
  async function show(name, t, {x = 0, y = 139, w = 1920, h = 803, from = 0, a = 1, zoom = 1, left = 0, part = 1} = {}) {
    const f = await frame(name, (t + from) * 60); if (!f) return;
    pen.save(); pen.globalAlpha *= a; pen.beginPath(); pen.rect(x + left * w, y, w * part, h); pen.clip();
    const sw = Math.min(f.width, f.height * w / h) / zoom, sh = sw * h / w;
    pen.drawImage(f, (f.width - sw) / 2, (f.height - sh) / 2, sw, sh, x, y, w, h); pen.restore();
  }

  // ==== what is shown, part by part: make once, then draw at any second
  const S = {}, made = {};

  S.cold = {flat: true, dark: true, async draw(t, p) {
    pen.fillStyle = '#000'; pen.fillRect(0, 0, 1920, 1080);
    const cut = [['ammo', 0, 3.7], ['tank', 3.7, 6.5], ['charge', 6.5, 99]].find(c => t < c[2]);
    await show(cut[0], t - cut[1]);
    const d = Math.max(1 - t / .5, ease(p.long - .16, p.long, t)); if (d > 0) { pen.fillStyle = `rgba(0,0,0,${d})`; pen.fillRect(0, 0, 1920, 1080); }
  }};

  // Grains that settle into the machine, then run together into the title.
  const mechRoot = () => { const m = CM.makeWarhorseMech(T, M); CM.poseWarhorse(m, {stance: 'allFours', mastHeight: 1.8, turretYaw: 0, gunPitch: .02}); m.updateMatrixWorld(true); return m; };
  function grains(root, n) {
    const tri = [], sum = []; let all = 0; const a = V(), b = V(), c = V(), im = new T.Matrix4();
    root.updateMatrixWorld(true);
    root.traverse(o => { if (!o.isMesh || o.isInstancedMesh) return; const g = o.geometry, p = g.attributes.position, ix = g.index, m = (ix ? ix.count : p.count) / 3;
      for (let i = 0; i < m; i++) { const [q, r, s] = [0, 1, 2].map(k => ix ? ix.getX(i * 3 + k) : i * 3 + k); a.fromBufferAttribute(p, q).applyMatrix4(o.matrixWorld); b.fromBufferAttribute(p, r).applyMatrix4(o.matrixWorld); c.fromBufferAttribute(p, s).applyMatrix4(o.matrixWorld);
        const area = b.clone().sub(a).cross(c.clone().sub(a)).length(); if (!(area > 0)) continue; all += Math.sqrt(area) * .02 + area; sum.push(all); tri.push([a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z]); } });
    const pts = new Float32Array(n * 3);
    for (let i = 0; i < n; i++) { const w = Math.random() * all; let lo = 0, hi = sum.length - 1; while (lo < hi) { const k = lo + hi >> 1; if (sum[k] < w) lo = k + 1; else hi = k; } let u = Math.random(), v = Math.random(); if (u + v > 1) { u = 1 - u; v = 1 - v; } const q = tri[lo]; for (let k = 0; k < 3; k++) pts[i * 3 + k] = q[k] + u * (q[k + 3] - q[k]) + v * (q[k + 6] - q[k]); }
    return pts;
  }
  const dust = (n, size) => { const g = new T.BufferGeometry(); g.setAttribute('position', new T.BufferAttribute(new Float32Array(n * 3), 3)); const p = new T.Points(g, new T.PointsMaterial({color: 0x15171a, size, sizeAttenuation: false, transparent: true, opacity: .62, depthWrite: false})); p.frustumCulled = false; return p; };
  const N = 90000, rnd = new Float32Array(N * 4); for (let i = 0; i < rnd.length; i++) rnd[i] = Math.random();
  made.mechPts = grains(mechRoot(), N);
  S.title = {make(g) {
    const c = new OffscreenCanvas(1600, 420), k = c.getContext('2d'); k.font = `800 330px ${HAN}`; k.textAlign = 'center'; k.textBaseline = 'middle'; k.setTransform(1, 0, -.1, 1, 20, 0); k.fillText('伏击之前', 800, 215);
    const px = k.getImageData(0, 0, 1600, 420).data, on = []; for (let y = 0; y < 420; y++) for (let x = 0; x < 1600; x++) if (px[(y * 1600 + x) * 4 + 3] > 128) on.push(x, y);
    this.word = new Float32Array(N * 3); for (let i = 0; i < N; i++) { const j = Math.floor(Math.random() * on.length / 2) * 2; this.word[i * 3] = (on[j] + Math.random() - 800) / 1600; this.word[i * 3 + 1] = (210 - on[j + 1] - Math.random()) / 1600; }
    this.p = dust(N, 2.1); g.add(this.p); this.ink = c;
  }, draw(t, p) {
    floor.visible = false; eye(0, 0, 20, 0, 0, 0, 24);
    const pos = this.p.geometry.attributes.position, turn = -.95 + .22 * t, cs = Math.cos(turn), sn = Math.sin(turn), W = 8.6, go = t - 1.75, src = made.mechPts;
    for (let i = 0; i < N; i++) {
      const r = rnd[i * 4], q = rnd[i * 4 + 1], s = rnd[i * 4 + 2], w = rnd[i * 4 + 3], x0 = src[i * 3], y0 = src[i * 3 + 1] - 2.2, z0 = src[i * 3 + 2];
      let x = (x0 * cs + z0 * sn) * 1.02, y = y0 * 1.02, z = (-x0 * sn + z0 * cs);
      const inn = 1 - out(0, .95, t - .35 * r); x += inn * (-9 - 9 * q); y += inn * (s - .5) * 3.4; z += inn * (w - .5) * 5;
      const u = ease(0, 1, (go - .55 * (this.word[i * 3] + .5) - .25 * r) / .9), arc = Math.sin(Math.PI * u);
      x = mix(x, this.word[i * 3] * W, u) + arc * (q - .3) * 1.4; y = mix(y, this.word[i * 3 + 1] * W + .25, u) + arc * (s - .5) * 1.9; z = mix(z, 0, u);
      if (r > .985) { x += (q - .5) * 3 * u; y += (s - .5) * 1.4 * u; }
      pos.setXYZ(i, x, y, z);
    }
    pos.needsUpdate = true;
  }, over(t, p) {
    const a = ease(3.3, 3.9, t), k = 1080 / (2 * 20 * Math.tan(12 * Math.PI / 180)), w = 8.6 * k; if (a > 0) { pen.save(); pen.globalAlpha = a; pen.drawImage(this.ink, 960 - w / 2, 540 - .25 * k - w * 210 / 1600, w, w * 420 / 1600); pen.restore(); }
    const b = ease(3.5, 4.2, t); corners(330, 318, 1260, 400, b); text('TESSERA', 960, 300, {px: 30, w: 700, f: NUM, a: b, align: 'center', gap: 10}); text('雪谷伏击　制作拆解', 960, 790, {px: 34, w: 500, a: b, align: 'center', gap: 6});
    line([[640, 779], [760, 779]], {a: b}); line([[1160, 779], [1280, 779]], {a: b});
  }};

  S.mech = {make(g) {
    const root = mechRoot(); [this.parts, this.tris] = count(root); this.list = []; this.name = {};
    const mid = V(0, 1.9, 0);
    root.traverse(o => { if (!o.isMesh) return; const h = new T.Group(), geo = o.geometry; geo.computeBoundingBox(); const c = geo.boundingBox.getCenter(V()).applyMatrix4(o.matrixWorld);
      const m = o.isInstancedMesh ? new T.InstancedMesh(geo, o.material, o.count) : new T.Mesh(geo, o.material); if (o.isInstancedMesh) m.instanceMatrix = o.instanceMatrix;
      o.matrixWorld.decompose(m.position, m.quaternion, m.scale); h.add(m); g.add(h);
      const d = c.clone().sub(mid), side = d.length(); const size = geo.boundingBox.getSize(V()).length();
      const go = V(d.x * .95 + Math.sign(d.x) * .15, d.y > 0 ? d.y * .6 + .2 : d.y * .12, d.z * .7).multiplyScalar(1 + .35 / (.4 + size));
      this.list.push({h, go, c, late: rnd[this.list.length * 4 % 4000] * .35 + side * .05}); this.name[o.name] = this.list.length - 1; });
    twin(g); this.dust = dust(N, 1.7); this.dust.geometry.attributes.position.array.set(made.mechPts); g.add(this.dust);
  }, draw(t, p) {
    floor.visible = true; light(0, 0, 9);
    const [a, b, c] = p.lines.map(l => l.at), apart = u => ease(b - .1, b + 1.7, t - u) * (1 - ease(p.long - 2.5, p.long - 1.35, t - u * .5));
    for (const e of this.list) e.h.position.copy(e.go).multiplyScalar(apart(e.late));
    const turn = -.85 + .085 * t, r = 25 - 1.5 * ease(0, 2, t) + 11 * apart(.2) - 4 * ease(p.long - 1.6, p.long, t);
    eye(Math.sin(turn) * r, 5.2 + 1.5 * apart(.2), Math.cos(turn) * r, 0, 2.0 + .35 * apart(.2), 0, 19);
    const solid = ease(.5, 1.7, t); this.dust.material.opacity = .62 * (1 - solid); this.dust.visible = solid < 1;
    for (const e of this.list) e.h.visible = t > .45 && (solid >= 1 || e.late < solid * .85 + .02);
    wipe([0, 0, 1], -4.2, 4.6, ease(p.long - 1.75, p.long - .55, t));
    this.apart = apart(.2);
  }, over(t, p) {
    const [a, b, c] = p.lines.map(l => l.at), off = 1 - ease(p.long - 2.6, p.long - 2.1, t);
    pen.save(); pen.globalAlpha = off;
    const u = clamp((t - b - .1) / 1.4); figure(150, 180, '零件', thousands(this.parts * out(0, 1, u)), '个', clamp((t - b) / .8)); figure(150, 350, '三角面', thousands(this.tris * out(0, 1, u)), '个', clamp((t - b - .8) / .8));
    const spot = n => { const e = this.list[this.name[n]]; return e.c.clone().add(e.h.position); };
    tag(spot('pauldron_front_L'), '装甲', '', clamp((t - c - .15) / .7), -150, 60, 110); tag(spot('knee_drum_front_R'), '膝关节', '', clamp((t - c - .75) / .7), 190, 70, 130); tag(spot('turret_housing'), '炮塔', '', clamp((t - c - 1.3) / .7), 170, -120, 110);
    pen.restore();
  }};

  S.gun = {make(g) { this.m = twin(CM.makeWarhorseMech(T, M)); g.add(this.m); this.puffs = []; }, draw(t, p) {
    floor.visible = true; light(0, 0, 9); wipe([0, 1, 0], 0, 1, 1);
    const [a, b, c] = p.lines.map(l => l.at), up = ease(b + .2, b + 2.4, t), fire = this.fire = c + .95, s = Math.max(0, t - fire), hit = t >= fire;
    this.rise = mix(-.12, .22, up);
    const k = hit ? Math.exp(-3.2 * s) : 0, swing = hit ? Math.exp(-2.6 * s) * Math.sin(7.5 * s) : 0;
    CM.poseWarhorse(this.m, {stance: 'allFours', mastHeight: 1.6, turretYaw: 0, gunPitch: this.rise, set: true, recoil: hit ? .62 * k : 0, push: {x: 0, z: -.42 * swing, pitch: -.11 * swing, roll: 0, drop: .16 * Math.max(0, swing)}});
    this.m.updateMatrixWorld(true);
    const close = ease(c - .4, c + .6, t); eye(mix(24, 21, close), mix(3.1, 2.7, close), mix(3 + .2 * t, 6.5, close), 0, 2.15, mix(.6, 1.1, close), mix(17, 18, close));
  }, over(t, p) {
    const rig = this.m.userData.rig, tip = rig.cannonRecoil.localToWorld(V(0, 0, 4.1)), root = rig.gunPitch.getWorldPosition(V()), [a, b, c] = p.lines.map(l => l.at);
    const u = clamp((t - .5) / .8) * (1 - ease(c - .3, c + .1, t));
    if (u > 0) {
      const o = at(root), e = at(V(root.x, root.y, root.z + 5.2)), ang = Math.asin(clamp((tip.y - root.y) / tip.distanceTo(root), -1, 1)), far = at(root.clone().add(tip.clone().sub(root).setLength(5.2))), R = Math.hypot(e[0] - o[0], e[1] - o[1]) * .93;
      line([o, e], {a: u, dash: [10, 9], c: SOFT}); line([o, far], {a: u});
      const s = Math.atan2(e[1] - o[1], e[0] - o[0]), f = Math.atan2(far[1] - o[1], far[0] - o[0]); pen.save(); pen.globalAlpha = u; pen.strokeStyle = HOT; pen.lineWidth = 4; pen.beginPath(); pen.arc(o[0], o[1], R, s, f, f < s); pen.stroke(); pen.restore();
      const d = ang * 180 / Math.PI; figure(1560, 180, '炮口仰角', (d >= 0 ? '+' : '−') + Math.abs(d).toFixed(1), '度', u);
    }
    const legs = ease(b + 1.2, b + 1.8, t) * (1 - ease(c - .3, c + .1, t)); if (legs > 0) for (const l of ['fl', 'rl']) { const L = rig.limbs[l], q = [L.upper, L.knee, L.foot].map(o => at(o.getWorldPosition(V()))); line(q, {c: HOT, w: 5, a: legs}); q.forEach(([x, y]) => { dot(x, y, 9, HOT, legs); dot(x, y, 4, PAPER, legs); }); }
    const s = t - this.fire; if (s >= 0 && s < .13) { const [x, y] = at(tip), r = 210 * (1 - s / .16), h = pen.createRadialGradient(x, y, 0, x, y, r); h.addColorStop(0, 'rgba(255,246,214,1)'); h.addColorStop(.25, 'rgba(255,190,84,.95)'); h.addColorStop(1, 'rgba(255,120,30,0)'); pen.fillStyle = h; pen.fillRect(x - r, y - r, 2 * r, 2 * r); }
    if (s > 0) { const [x, y] = at(tip); for (let i = 0; i < 42; i++) { const r = rnd[i * 4], q = rnd[i * 4 + 1], w = rnd[i * 4 + 2], d = (1 - Math.exp(-3.4 * s)) * (30 + 230 * r); const X = x + (r > .5 ? 1 : .5) * d * (.6 + .6 * w), Y = y + (q - .5) * d * .95 - 26 * s * w, R = 16 + 62 * (1 - Math.exp(-1.8 * s)) * (.4 + w), a = .16 * Math.exp(-1.15 * s) * Math.min(1, s * 14); const h = pen.createRadialGradient(X, Y, 0, X, Y, R); h.addColorStop(0, `rgba(90,94,99,${a})`); h.addColorStop(1, 'rgba(90,94,99,0)'); pen.fillStyle = h; pen.fillRect(X - R, Y - R, 2 * R, 2 * R); }
      const f = clamp(s / .8) * (1 - ease(1.9, 2.4, s)); const from = at(root.clone().add(V(0, 0, 1.4))), mid = at(V(0, 1.75, 0)), foot = at(rig.limbs.rl.foot.getWorldPosition(V())); line([from, mid, foot], {c: HOT, w: 5, upto: out(0, .8, s), a: 1 - ease(1.9, 2.4, s)}); dot(...foot.slice(0, 2), 9, HOT, ease(.55, .8, s) * (1 - ease(1.9, 2.4, s))); }
  }};

  const CARS = [['侦察车', CM.makeScoutTractor, 3.1, 'scout'], ['侦察车', CM.makeScoutTractor, 3.1, 'scout'], ['步战车', (a, b) => CM.makeIFV(a, b, 'V214'), 7.3, 'ifv'], ['步战车', (a, b) => CM.makeIFV(a, b, 'BDEV'), 7.3, 'ifv'], ['步战车', (a, b) => CM.makeIFV(a, b, 'V218'), 7.3, 'ifv'], ['指挥车', CM.makeCommandAPC, 7.4, 'apc'], ['弹药车', CM.makeAmmoTruck, 8.6, 'truck'], ['补给车', CM.makeAmmoTruck, 8.6, 'truck'], ['主战坦克', CM.makeSupertank, 8.4, 'tank']];
  S.column = {make(g) { let z = 0; this.cars = CARS.map(([name, make, long, kind]) => { const m = twin(make(T, M)); z -= long / 2; m.position.z = z; const e = {name, kind, m, z, long, tracks: m.children.filter(o => o.userData.advance)}; z -= long / 2 + 2.3; g.add(m); return e; }); this.end = z; }, draw(t, p) {
    floor.visible = true; const b = p.lines[1].at, run = .55 * t;
    this.group.position.z = 0;
    for (const [i, e] of this.cars.entries()) { const o = {wheelSpin: run / .65, steer: 0, turretYaw: .5 * Math.sin(.8 * t + i * 1.7), gunPitch: .08, radarYaw: 1.4 * t, searchlightPitch: .05}; ({scout: CM.poseScoutTractor, ifv: CM.poseIFV, apc: CM.poseCommandAPC, truck: CM.poseAmmoTruck, tank: CM.poseSupertank})[e.kind](e.m, o); for (const k of e.tracks) k.userData.advance(run); }
    const mid = this.end / 2, u = ease(b - .5, p.long + .3, t), w = ease(b - .7, b + .5, t), z = mix(mid, mix(2, this.cars.at(-1).z + 1, u), w);
    light(0, z, mix(48, 20, w)); eye(mix(150, 25, w), mix(34, 3.6, w), mix(mid + 24, z + 9.5, w), 0, mix(1.4, 1.7, w), z, mix(15.5, 24, w));
    const front = mix(2, this.end - 2, ease(.5, b + .1, t)); wipe([0, 0, -1], -4, -this.end + 4, ease(.5, b - .3, t)); this.w = w;
  }, over(t, p) {
    const b = p.lines[1].at; figure(150, 180, '车队', String(Math.min(9, Math.max(1, Math.round(9 * out(.4, 1.9, t))))), '辆', clamp((t - .4) / .8) * (1 - ease(b - .5, b, t)));
    for (const e of this.cars) { const top = {scout: 1.5, ifv: 2.9, apc: 3.0, truck: 3.2, tank: 3.1}[e.kind], q = at(V(0, top, e.z)), d = Math.abs(q[0] - 960); const a = this.w * clamp((820 - d) / 200); if (a <= 0) continue; line([[q[0], q[1] - 6], [q[0], q[1] - 90]], {a}); dot(q[0], q[1] - 6, 5, INK, a); text(e.name, q[0], q[1] - 108, {px: 34, w: 600, a, align: 'center'}); }
  }};

  S.track = {make(g) { this.m = twin(CM.makeSupertank(T, M)); g.add(this.m); this.m.traverse(o => { if (/skirt|side_era|mudguard/.test(o.name)) o.visible = false; }); this.k = this.m.children.filter(o => o.userData.advance); this.k.sort((a, b) => b.position.x - a.position.x); this.shoes = this.k[0].getObjectByName('track_shoes'); }, draw(t, p) {
    floor.visible = true; const go = this.go = 1.05 * Math.max(0, t - .3); this.m.position.z = go - 3; for (const k of this.k) k.userData.advance(go); this.m.updateMatrixWorld(true);
    light(0, 0, 9); wipe([0, 1, 0], 0, 1, 1); const u = t / p.long; eye(mix(10.5, 8.6, u), mix(1.15, .95, u), mix(2.0, 1.2, u), 1.5, .62, mix(-.7, .5, u), 27);
    if (this.pick == null || t < .31) { const q = new T.Matrix4(), v = V(); let best = 9; for (let i = 0; i < this.shoes.count; i++) { this.shoes.getMatrixAt(i, q); v.setFromMatrixPosition(q); const low = v.y; this.shoes.localToWorld(v); const d = Math.abs(v.z - .3) + 9 * (low > -.25); if (d < best) { best = d; this.pick = i; } } }
  }, over(t, p) {
    const q = new T.Matrix4(), v = V(), u = clamp((t - .5) / .7); this.shoes.getMatrixAt(this.pick, q); v.setFromMatrixPosition(q); this.shoes.localToWorld(v); this.z0 ??= v.z; v.x += .55; const [x, y] = at(v), moved = Math.abs(v.z - this.z0);
    dot(x, y, 11, HOT, u); dot(x, y, 4, PAPER, u); line([[x, y + 14], [x, y + 120], [x + 250, y + 120]], {c: HOT, upto: out(0, 1, u)}); text('这一节', x + 14, y + 106, {px: 30, w: 600, c: HOT, a: u}); text(`移动 ${moved.toFixed(2)} m`, x + 14, y + 156, {px: 28, w: 600, f: NUM, c: HOT, a: u});
    figure(1420, 790, '车身前进', this.go.toFixed(2), 'm', u);
  }};

  const KIT = [['裤子和靴子', /soldier_trousers|soldier_boots|kneepad/], ['大衣', /soldier_parka|soldier_belt|parka_collar|^head$|balaclava/], ['头盔、背包和弹袋', /helmet|headset|goggles|visor|tactical|bellows|retention|harness|rucksack|pack_|canteen|mitten|glove/], ['步枪', /rifle_/]];
  S.man = {make(g) { this.men = KIT.map(([name, own]) => { const m = CM.makeInfantry(T, M); CM.poseInfantry(m, {mode: 'aiming', phase: 0}); m.traverse(o => { if (o.isMesh && !own.test(o.name)) o.visible = false; }); const all = []; m.traverse(o => { if (o.isMesh && o.visible) all.push(o); }); m.traverse(o => { o.visible = true; if (o.isMesh && !all.includes(o)) o.layers.set(5); }); for (const o of all) { paint(o.material); o.castShadow = o.receiveShadow = true; o.frustumCulled = false; } g.add(m); return {name, m}; }); }, draw(t, p) {
    floor.visible = true; light(0, 0, 3); wipe([0, 1, 0], 0, 1, 1); const b = p.lines[1].at, times = [b + .15, b + 1.45, b + 2.6, b + 3.9]; this.in = times.map(s => out(s, s + .75, t));
    const from = [[-1.5, 0], [1.6, .1], [-1.7, .2], [1.5, .1]]; this.men.forEach(({m}, i) => { const u = this.in[i]; m.visible = u > 0; m.position.set((1 - u) * from[i][0], (1 - u) * from[i][1], 0); m.updateMatrixWorld(true); });
    const turn = .75 - .11 * t, r = 8.6; eye(Math.sin(turn) * r, 1.55, Math.cos(turn) * r, 0, .98, 0, 17.5);
  }, over(t, p) {
    const rig = this.men[0].m.userData.rig, B = rig.bones, inn = out(.3, 2.4, t), a = 1 - .85 * this.in[1], names = Object.keys(B), spot = {}; const root = this.men[0].m, keep = root.position.clone(); root.position.set(0, 0, 0); root.updateMatrixWorld(true); names.forEach(n => { spot[n] = at(B[n].getWorldPosition(V())); }); root.position.copy(keep); root.updateMatrixWorld(true);
    const fade = 1 - ease(p.lines[1].at + 2.2, p.lines[1].at + 3, t);
    names.forEach((n, i) => { const u = clamp(inn * names.length - i, 0, 1); if (!u) return; const q = spot[n], up = B[n].parent; if (up?.isBone && spot[up.name]) line([spot[up.name], q], {w: 4, a: a * fade * u, upto: u}); const big = /digit|sole/.test(n) ? 3.5 : 8; dot(q[0], q[1], big, HOT, fade * u * a); });
    figure(150, 180, '关节', String(Math.round(names.length * inn)), '个', clamp((t - .3) / .8));
    this.men.forEach(({name}, i) => { const u = this.in[i] * (1 - ease(p.long - .5, p.long - .2, t)); text(name, 1330, 360 + i * 92, {px: 34, w: 600, a: u}); line([[1330, 380 + i * 92], [1650, 380 + i * 92]], {upto: u, a: u > 0 ? 1 : 0}); });
  }};

  // Men who move by the rules of the demo; stepped along as time goes by.
  const none = () => {}, squadsOf = () => CM.skirmish(T, {ground: () => 0, guns: {shoot: none, eject: none, flash: none, kick: none}, pick: () => null, say: none, seen: V(), traces: {furrow: none, tread: () => false}});
  S.moves = {make(g) { this.sq = squadsOf(); this.done = 0; this.men = [['站立', 'stand', -2.6, 0], ['跪姿', 'kneeling', -.6, .5], ['卧倒', 'prone', 1.6, -.2]].map(([name, rest, x, z], i) => { const m = {mesh: twin(CM.makeInfantry(T, M)), x: x - 6 - i * .2, z, idleId: 5 + i * 3, alive: true, name, rest, to: x}; m.mesh.position.set(m.x, 0, z); m.mesh.rotation.y = Math.PI / 2; g.add(m.mesh); this.sq.enlist(m, 0, {rest: 'stand', stance: 'stand', look: Math.PI / 2, face: Math.PI / 2, goal: [x, z], pace: 5}); return m; }); }, step(dt) {
    this.done += dt; for (const [i, m] of this.men.entries()) { m.z = [0, .5, -.2][i]; m.f.path = null; m.f.look = Math.PI / 2; m.f.tv = 0; m.f.bank = 0; if (m.f.goal && m.f.goal !== m.f.checked) m.f.goal = m.f.checked = [m.to, m.z]; if (!m.f.goal) { m.f.rest = m.rest; m.f.face = Math.PI / 2; } m.f.wait = 9; m.f.errandIn = 99; m.f.errand = null; this.sq.update(m, dt, this.done, true); m.shown = Math.min(1, (m.shown || 0) + (m.f.stance === m.rest && !m.f.goal && Math.abs(m.x - m.to) < .7 ? dt * 3.5 : 0)); } this.x = mix(this.x ?? this.men[1].x + .3, this.men[1].x + .3, .12);
  }, draw(t, p) { floor.visible = true; wipe([0, 1, 0], 0, 1, 1); this.group.updateMatrixWorld(true); const x = this.x ?? this.men[1].x; light(x, 0, 6.5); eye(x + 1.2, 1.7, 14.5, x, .95, 0, 18); }, over(t, p) {
    for (const m of this.men) { const [x, y] = at(V(m.x + (m.rest === 'prone' ? .1 : 0), {stand: 1.95, kneeling: 1.45, prone: .75}[m.rest], m.z)); if (m.shown) { line([[x, y - 8], [x, y - 70]], {a: m.shown}); text(m.name, x, y - 88, {px: 34, w: 600, align: 'center', a: m.shown}); } }
    const a = 1 - ease(1.7, 2.2, t); if (a > 0) { const m = this.men[1], [x, y] = at(V(m.x, 2.0, m.z)); text('奔跑', x, y - 50, {px: 34, w: 600, align: 'center', a: a * ease(.3, .6, t)}); }
  }};

  S.fall = {make(g) { this.limp = CM.limp(T, () => 0); this.sq = squadsOf(); this.done = 0; this.men = [[-2.3, [-1.2, .2, -3.2], 'chest', .4], [0, [2.6, .1, -1.4], 'upperArmL', 2.4], [2.3, [.4, .1, 2.6], 'thighR', -1.4]].map(([x, push, part, spin], i) => { const m = {mesh: twin(CM.makeInfantry(T, M)), x, z: 0, idleId: 20 + i, alive: true, push: V(...push), part, spin}; m.mesh.position.x = x; g.add(m.mesh); this.sq.enlist(m, 0, {rest: 'stand', stance: 'stand', look: 0, face: 0}); return m; }); }, step(dt, p) {
    this.done += dt; const t = this.done;
    this.men.forEach((m, i) => { if (!m.limp && t > 1.15 + i * .5) this.limp.drop(m, {push: m.push, part: m.part, spin: m.spin, hold: .25}); if (m.limp) this.limp.update(m, dt); else { m.f.wait = 9; m.f.errandIn = 99; this.sq.update(m, dt, t, true); } });
  }, draw(t, p) { floor.visible = true; light(0, 0, 6); wipe([0, 1, 0], 0, 1, 1); this.group.updateMatrixWorld(true); const u = ease(1.5, p.long, t); eye(mix(-2.5, 3.2, t / p.long), mix(1.8, 4.3, u), mix(13.2, 10.6, u), 0, mix(.95, .35, u), 0, 21); }, over(t, p) {
    const b = p.lines[1].at, a = ease(b - .3, b + .4, t) * (1 - ease(p.long - 1.2, p.long - .7, t)); if (a > 0) for (const m of this.men) if (m.limp) { const q = m.limp.p.map(at); for (const [i, j, k] of m.limp.rods) if (k === 1) line([q[i], q[j]], {c: HOT, w: 2.5, a: a * .75}); for (const [x, y] of q.slice(0, 16)) { dot(x, y, 9, HOT, a); dot(x, y, 4, PAPER, a); } }
    figure(150, 180, '每个人', '16', '个重点', clamp((t - b) / .8));
  }};

  S.valley = {make(g) {
    const v = CM.valley(T, M), {field, size} = CM.basin, nx = 240, nz = 150, x0 = -190, x1 = 130, z0 = -190, z1 = 30; Object.assign(this, {v, nx, nz});
    const smooth = u => u * u * (3 - 2 * u), relief = (x, z) => { const u = clamp(.5 + x / 720) * (size - 1), w = clamp(.5 + z / 520) * (size - 1), i = Math.min(size - 2, u | 0), j = Math.min(size - 2, w | 0), a = smooth(u - i), b = smooth(w - j), row = k => field[k * size + i] * (1 - a) + field[k * size + i + 1] * a; return .01 * ((1 - b) * row(j) + b * row(j + 1)); };
    const pos = new Float32Array(nx * nz * 3); this.h1 = new Float32Array(nx * nz); this.h2 = new Float32Array(nx * nz); const ix = [], ln = [];
    for (let j = 0; j < nz; j++) for (let i = 0; i < nx; i++) { const k = j * nx + i, x = mix(x0, x1, i / (nx - 1)), z = mix(z0, z1, j / (nz - 1)); pos[k * 3] = x; pos[k * 3 + 2] = z; this.h1[k] = relief(x, z) * 1.6; this.h2[k] = v.terrainHeight(x, z); if (i < nx - 1 && j < nz - 1) ix.push(k, k + nx, k + 1, k + 1, k + nx, k + nx + 1); if (i < nx - 1 && j % 3 === 0) ln.push(k, k + 1); if (j < nz - 1 && i % 4 === 0) ln.push(k, k + nx); }
    this.pos = new T.BufferAttribute(pos, 3); const a = new T.BufferGeometry(); a.setAttribute('position', this.pos); a.setIndex(ix); const b = new T.BufferGeometry(); b.setAttribute('position', this.pos); b.setIndex(ln);
    this.top = new T.Mesh(a, new T.MeshStandardMaterial({color: 0xb4b9be, roughness: .95, side: T.DoubleSide, polygonOffset: true, polygonOffsetFactor: 1, polygonOffsetUnits: 1})); this.top.castShadow = this.top.receiveShadow = true; this.net = new T.LineSegments(b, new T.LineBasicMaterial({color: 0x202428, transparent: true, opacity: .5})); this.top.frustumCulled = this.net.frustumCulled = false; g.add(this.top, this.net);
    this.mech = [-96, -24, 34].map(x => { const m = CM.makeWarhorseMech(T, M); CM.poseWarhorse(m, {stance: 'allFours'}); m.rotation.y = Math.PI; m.position.set(x, 0, -13); m.traverse(o => { if (o.isMesh) { paint(o.material); o.castShadow = true; } }); g.add(m); return m; });
  }, draw(t, p) {
    floor.visible = false; const b = p.lines[1].at, up = ease(b - 1.2, b + 1.3, t), cut = ease(b + 2.7, b + 4.9, t), y = this.pos.array;
    for (let k = 0; k < this.h1.length; k++) { const lag = clamp(cut * 1.6 - .6 * ((k % this.nx) / this.nx)); y[k * 3 + 1] = mix(this.h1[k] * up, this.h2[k], lag); } this.pos.needsUpdate = true; this.top.geometry.computeVertexNormals(); this.cut = cut; this.net.material.opacity = .55 - .33 * cut;
    this.mech.forEach(m => { const s = ease(b + 5, b + 5.7, t); m.visible = s > 0; m.scale.setScalar(Math.max(.01, s)); m.position.y = this.v.terrainHeight(m.position.x, -13); }); wipe([0, 1, 0], 0, 1, 1);
    light(-30, -70, 170, .55); const s = t / p.long, turn = mix(.62, .12, s), r = mix(330, 235, ease(0, p.long, t)); eye(-30 + Math.sin(turn) * r, mix(135, 104, s), -75 + Math.cos(turn) * r, -30, 2, -72, 26);
  }, over(t, p) {
    const b = p.lines[1].at; figure(150, 180, '高度图', '129 × 129', '点', clamp((t - .8) / .8) * (1 - ease(b + 2.4, b + 2.9, t)));
    if (this.cut > 0) { const pts = []; for (let x = -190; x <= 130; x += 4) pts.push(at(V(x, this.v.terrainHeight(x, this.v.roadZ(x)) + .3, this.v.roadZ(x)))); line(pts, {c: HOT, w: 5, upto: this.cut}); }
    const h = (x, z, up = 0) => V(x, this.v.terrainHeight(x, z) + up, z); tag(h(40, this.v.roadZ(40)), '公路', '', clamp((t - b - 4.6) / .6), 130, -210, 90); tag(h(-24, -13, 4), '山脊　三台机甲', '', clamp((t - b - 5.3) / .6), -110, -190, 240);
  }};

  // Real pictures of the film on white, with a line about each.
  const film = (list, notes) => ({flat: true, async draw(t, p) { const i = list.findLastIndex(c => t >= c[1]), [name, at0, more = {}] = list[i], z = 1.02 + .03 * (t - at0) / 5; await show(name, t - at0, {zoom: z, ...more}); }, over(t, p) { corners(24, 163, 1872, 755, ease(.1, .5, t), '#fff'); for (const [a, b, name] of notes) { const u = clamp((t - a) / .5) * (1 - ease(b - .2, b, t)); line([[70, 96], [110, 96]], {a: u, c: HOT, w: 4}); text(name, 126, 107, {px: 34, w: 600, a: u}); } }});
  S.snow = film([['ruts', 0], ['steps', 3.0], ['lying', 5.6]], [[.3, 2.95, '车辙'], [3.0, 5.55, '脚印'], [5.6, 20, '趴过的坑']]);
  S.crater = film([['shell', 0], ['pit', 3.9]], [[.2, 3.85, '近失弹'], [3.9, 20, '弹坑']]);

  S.fire = {async make(g) {
    this.fire = CM.combustion(T, new T.Scene()); await this.fire.ready; const all = this.fire.maps(), pack = CM.fireData.burst, first = Object.keys(CM.fireData).slice(0, Object.keys(CM.fireData).indexOf('burst')).reduce((n, k) => n + CM.fireData[k].times.length, 0); this.pack = pack; this.maps = all.slice(first, first + pack.times.length);
    const [nx, ny, nz] = pack.cells, most = 160000; this.geo = new T.BufferGeometry(); this.geo.setAttribute('position', new T.BufferAttribute(new Float32Array(most * 3), 3)); this.geo.setAttribute('color', new T.BufferAttribute(new Float32Array(most * 3), 3)); this.most = most;
    const pts = new T.Points(this.geo, new T.PointsMaterial({size: 1.05, vertexColors: true, toneMapped: false})); pts.frustumCulled = false; g.add(pts);
    const [w, h, d] = pack.size, [ax, ay, az] = pack.at; this.box = new T.Box3(V(ax, ay, az), V(ax + w, ay + h, az + d)); const L = []; const seg = (a, b) => L.push(...a, ...b);
    for (let i = 0; i <= 8; i++) { const x = ax + w * i / 8, z = az + d * i / 8; seg([x, ay, az], [x, ay, az + d]); seg([ax, ay, z], [ax + w, ay, z]); } const lg = new T.BufferGeometry(); lg.setAttribute('position', new T.Float32BufferAttribute(L, 3)); g.add(new T.LineSegments(lg, new T.LineBasicMaterial({color: 0x9aa0a5, transparent: true, opacity: .7})));
    const eg = new T.LineSegments(new T.EdgesGeometry(new T.BoxGeometry(w, h, d)), new T.LineBasicMaterial({color: 0x17191b})); eg.position.set(ax + w / 2, ay + h / 2, az + d / 2); g.add(eg);
  }, draw(t, p) {
    this.film = t > p.long - 2.3; if (this.film) return; floor.visible = false;
    const {pack} = this, {times} = pack, e = this.e = times.at(-1) * clamp((t - .35) / (p.long - 2.9)) ** 1.25; let k = 0; while (k < times.length - 2 && times[k + 1] < e) k++; if (e - times[k] > times[k + 1] - e) k++;
    if (this.k !== k) { this.k = k; const d = this.maps[k].image.data, [nx, ny, nz] = pack.cells, [w, h, l] = pack.size, P = this.geo.attributes.position, C = this.geo.attributes.color; let n = 0; const full = (x, y, z) => x < 0 || y < 0 || z < 0 || x >= nx || y >= ny || z >= nz ? 0 : d[((z * ny + y) * nx + x) * 4];
      for (let z = 0, i = 0; z < nz; z++) for (let y = 0; y < ny; y++) for (let x = 0; x < nx; x++, i++) { const r = d[i * 4]; if (r < 26 || n >= this.most) continue; if (full(x - 1, y, z) >= 26 && full(x + 1, y, z) >= 26 && full(x, y - 1, z) >= 26 && full(x, y + 1, z) >= 26 && full(x, y, z - 1) >= 26 && full(x, y, z + 1) >= 26) continue; P.setXYZ(n, pack.at[0] + (x + .5) * w / nx, pack.at[1] + (y + .5) * h / ny, pack.at[2] + (z + .5) * l / nz); const b = clamp(d[i * 4 + 1] / 150), s = d[i * 4 + 3] / 255 * .34 + .07, q = rnd[i % 9000] * .06; C.setXYZ(n, mix(s + q, 1, clamp(b * 1.6)), mix(s + q, .42 + .4 * b * b, clamp(b * 1.5)), mix(s + q + .01, .06 + .2 * b * b, clamp(b * 1.5))); n++; }
      this.geo.setDrawRange(0, n); P.needsUpdate = C.needsUpdate = true; }
    const turn = .7 - .09 * t, r = mix(142, 130, t / p.long); eye(Math.sin(turn) * r, 27, Math.cos(turn) * r, 0, 17.2, 0, 25);
  }, async over(t, p) {
    const s = t - (p.long - 2.3); if (s >= 0) { await show('ammo', s, {from: .15, zoom: 1.03}); return; }
    const u = out(0, 1.6, t - p.lines[1].at + .2); figure(150, 180, '小格', thousands(250880 * Math.max(.0001, u)), '个', clamp((t - p.lines[1].at + .2) / .6)); figure(150, 350, '爆炸后', this.e.toFixed(2), '秒', clamp((t - .5) / .6));
    const b = this.box, m = [at(V(b.min.x, 0, b.max.z)), at(V(b.max.x, 0, b.max.z))], a = clamp((t - p.lines[1].at) / .8); text('56', (m[0][0] + m[1][0]) / 2, (m[0][1] + m[1][1]) / 2 + 34, {px: 28, w: 700, f: NUM, a, align: 'center'}); const q = [at(V(b.max.x, 0, b.max.z)), at(V(b.max.x, 0, b.min.z))]; text('56', (q[0][0] + q[1][0]) / 2 + 26, (q[0][1] + q[1][1]) / 2 + 34, {px: 28, w: 700, f: NUM, a}); const h = at(V(b.min.x, (b.min.y + b.max.y) / 2, b.max.z)); text('80', h[0] - 20, h[1], {px: 28, w: 700, f: NUM, a, align: 'right'});
  }};

  // The same flight as in the demo: drag along the way, and the fall of things.
  const fly = (kind, long) => { const k = CM.calibres[kind], pts = []; let x = 0, y = 0, vx = k.speed, vy = 0, t = 0; while (x < long) { pts.push([t, x, y, Math.hypot(vx, vy)]); const s = Math.exp(-k.drag / 480); vx *= s; vy = vy * s - 9.8 / 480; x += vx / 480; y += vy / 480; t += 1 / 480; } return pts; };
  S.rounds = {flat: true, make() { this.rows = [['步枪', 'rifle'], ['机枪', 'machine'], ['重机枪', 'heavy'], ['30 毫米炮', 'cannon'], ['主炮', 'main']].map(([name, k]) => ({name, k, v: CM.calibres[k].speed, path: fly(k, 420)})); this.arc = fly('rifle', 402); }, draw() {}, over(t, p) {
    const b = p.lines[1].at, one = 1 - ease(b + .75, b + 1.15, t), two = ease(b + .85, b + 1.3, t);
    if (one > 0) { pen.save(); pen.globalAlpha = one; this.rows.forEach((r, i) => { const y = 235 + i * 140, u = clamp((t - .15 - i * .09) / .6), s = Math.max(0, (t - .55) * .34); text(r.name, 330, y + 10, {px: 34, w: 600, align: 'right', a: u}); line([[370, y], [1500, y]], {c: '#d3d6d8', upto: u}); for (let m = 0; m <= 4; m++) line([[370 + m * 282.5, y - 7], [370 + m * 282.5, y + 7]], {c: SOFT, a: u});
        const q = r.path[Math.min(r.path.length - 1, Math.floor(s * 480))], x = 370 + Math.min(400, q[1]) / 400 * 1130, w = Math.min(x - 370, r.v * .2), h = pen.createLinearGradient(x - w, 0, x, 0); h.addColorStop(0, 'rgba(226,87,30,0)'); h.addColorStop(1, HOT); const thick = {rifle: 4, machine: 5, heavy: 7, cannon: 11, main: 20}[r.k]; if (s > 0) { pen.fillStyle = h; pen.fillRect(x - w, y - thick / 2, w, thick); dot(x, y, thick * .62, INK); }
        const l = text(String(r.v), 1560, y + 16, {px: 48, w: 700, f: NUM, a: u}); text('m/s', 1560 + l + 10, y + 15, {px: 26, w: 500, f: NUM, c: SOFT, a: u}); }); text('0', 370, 880, {px: 24, f: NUM, c: SOFT, align: 'center'}); text('400 m', 1500, 880, {px: 24, f: NUM, c: SOFT, align: 'center'}); text('片中弹速，约为真实的三分之二', 1790, 930, {px: 22, c: SOFT, align: 'right'}); pen.restore(); }
    if (two > 0) { pen.save(); pen.globalAlpha = two; const X = m => 330 + m * 2.9, Y = h => 330 - h * 34, s = clamp((t - b - 1.2) / 1.0), n = Math.floor(s * (this.arc.length - 1)), last = this.arc.at(-1); const drop = -last[2];
      line([[330, 330], [X(400), 330]], {c: SOFT, dash: [10, 9]}); text('枪口方向', X(200), 310, {px: 26, c: SOFT, align: 'center'}); line(this.arc.slice(0, n + 1).filter((q, i) => i % 6 === 0 || i === n).map(q => [X(q[1]), Y(q[2])]).concat([[X(this.arc[n][1]), Y(this.arc[n][2])]]), {w: 4}); dot(330, 330, 8);
      const hit = [X(last[1]), Y(last[2])], g = s >= 1 ? clamp((t - b - 2.2) / .5) : 0; line([[hit[0] - 260, hit[1] + 78], [hit[0] + 170, hit[1] - 52]], {w: 12, c: INK, a: two}); text('装甲', hit[0] - 250, hit[1] + 130, {px: 30, w: 600});
      line([[X(400), 330], [X(400), hit[1] - 8]], {c: HOT, w: 3, a: s >= 1 ? 1 : 0, upto: g}); text(`下坠 ${drop.toFixed(1)} m`, X(400) - 18, 384, {px: 34, w: 600, a: g, c: HOT, align: 'right'});
      if (s < 1) dot(X(this.arc[n][1]), Y(this.arc[n][2]), 8, HOT); else { const u = clamp((t - b - 2.2) / .42), e = [hit[0] + u * 330, hit[1] - u * 330 * .95 + 60 * u * u]; const path = Array.from({length: 12}, (_, i) => { const q = u * i / 11; return [hit[0] + q * 330, hit[1] - 6 - q * 330 * .95 + 60 * q * q]; }); line(path, {w: 4, c: HOT}); dot(...path.at(-1), 8, HOT); for (let i = 0; i < 26; i++) { const a = -2.9 + 2.5 * rnd[i * 3], d = (60 + 190 * rnd[i * 3 + 1]) * out(0, 1, u * 1.2), l = 26 * (1 - u); line([[hit[0] + Math.cos(a) * d, hit[1] + Math.sin(a) * d + 60 * u * u], [hit[0] + Math.cos(a) * (d + l), hit[1] + Math.sin(a) * (d + l) + 60 * u * u]], {c: HOT, w: 3, a: 1 - u}); } text('跳弹', path.at(-1)[0] - 24, path.at(-1)[1] + 8, {px: 34, w: 600, a: ease(.5, 1, u), align: 'right'}); }
      pen.restore(); }
  }};

  S.sound = {flat: true, async make() { this.wave = await (await fetch('wave.json')).json(); }, draw() {}, over(t, p) {
    const X = m => 300 + m * 3.75, y = 330, shots = [.75, 3.0, 5.2], ear = [34, 172, 343], a = ease(0, .5, t);
    line([[300, y], [X(343) + 60, y]], {c: '#cfd3d5', a}); dot(300, y, 10, INK, a); text('枪', 300, y - 34, {px: 34, w: 600, align: 'center', a});
    pen.save(); pen.beginPath(); pen.rect(0, 0, 1920, 610); pen.clip(); for (const s of shots) { const r = (t - s) * 343; if (r > 0 && r < 460) for (let k = 0; k < 3; k++) { const q = (r - k * 11) * 3.75; if (q > 0) { pen.save(); pen.globalAlpha = a * (1 - r / 460) * (1 - k * .3); pen.strokeStyle = HOT; pen.lineWidth = 5 - k * 1.5; pen.beginPath(); pen.arc(300, y, q, -.5, .5); pen.stroke(); pen.restore(); } } if (r > 0 && r < 25) dot(300, y, 34 * (1 - r / 25) + 10, HOT); } pen.restore();
    ear.forEach((m, i) => { const x = X(m), u = clamp((t - .2 - i * .15) / .6), last = shots.findLast(s => t >= s + m / 343), since = last == null ? -1 : t - last - m / 343, on = since >= 0 ? Math.exp(-5 * since) : 0; dot(x, y, 12 + 12 * on, on > .05 ? HOT : INK, u); text(`${m} m`, x, y - 46, {px: 34, w: 700, f: NUM, align: 'center', a: u});
      const w = 420, bx = [150, 750, 1350][i], by = 760; line([[x, y + 20], [x, 560], [bx + w / 2, 610], [bx + w / 2, 640]], {a: u * .6, c: SOFT, upto: u}); text(`晚 ${(m / 343).toFixed(1)} 秒`, bx, 670, {px: 34, w: 600, a: u}); line([[bx, by], [bx + w, by]], {c: '#cfd3d5', a: u}); const wv = this.wave[i], n = wv.length, upto = since < 0 ? 0 : clamp(since / 1.1); pen.save(); pen.globalAlpha = u; for (let k = 0; k < n; k++) { const h = 1.5 + wv[k] * 95; pen.fillStyle = k / n < upto ? INK : '#dcdfe0'; pen.fillRect(bx + k * w / n, by - h, Math.max(1, w / n - 1.4), 2 * h); } pen.restore(); text(['清脆', '变闷', '只剩低沉的回响'][i], bx, 900, {px: 28, w: 500, c: SOFT, a: ease(3.9 + i * .5, 4.4 + i * .5, t)}); });
  }};

  const LAYERS = [['clay', '灰模'], ['lit', '光影和材质'], ['air', '雾和雪'], ['final', '镜头成片']];
  S.build = {flat: true, async draw(t, p) { const b = p.lines[1].at, when = this.when = [0, b + 1.15, b + 3.05, b + 4.75]; for (const [i, [name]] of LAYERS.entries()) { const u = i ? ease(when[i], when[i] + .75, t) : 1; if (u <= 0) continue; if (i < 3 && t > when[i + 1] + .8) continue; await show(name, t, {part: u}); if (u < 1) line([[u * 1920, 139], [u * 1920, 942]], {c: HOT, w: 4}); } }, over(t) { LAYERS.forEach(([, name], i) => { const on = ease(this.when[i], this.when[i] + .5, t) * (i ? 1 : ease(.3, .8, t)); const next = i < 3 ? ease(this.when[i + 1], this.when[i + 1] + .5, t) : 0, x = 126 + i * 330; line([[x - 44, 96], [x - 12, 96]], {a: on, c: next > .5 ? SOFT : HOT, w: 4}); text(name, x, 107, {px: 34, w: 600, a: on, c: next > .5 ? SOFT : INK}); }); }};

  S.lens = {flat: true, async draw(t, p) { const s = p.lines[0].at, k = [s + .95, s + 1.6, s + 2.2, s + 2.9, s + 3.9], P = [['hand', '手持', 70, 130], ['long', '长焦', 670, 130], ['rig', '车载', 1270, 130], ['air2', '无人机', 370, 540], ['heat', '热成像', 970, 540]]; for (const [i, [n, name, x, y]] of P.entries()) { const u = out(k[i], k[i] + .5, t), w = 580, h = 326; if (u <= 0) { corners(x, y, w, h, ease(.05, .5, t), SOFT); continue; } const left = p.long - k[i]; await show(n, (t - k[i]) * Math.min(1, (clips[n] / 60 || 1) / left), {x, y: y + (1 - u) * 30, w, h, a: u}); corners(x - 10, y - 10, w + 20, h + 20, u); text(name, x, y + h + 50, {px: 32, w: 600, a: u}); } }, over() {}};

  S.end = {flat: true, draw() {}, over(t, p) { const a = ease(1.3, 1.9, t), d = ease(p.long - .9, p.long - .1, t); text('雪谷伏击', 960 + 14, 560, {px: 168, w: 800, a, align: 'center', gap: 28}); text('完整版', 960 + 9, 680, {px: 46, w: 500, a: ease(1.7, 2.3, t), align: 'center', gap: 18}); corners(430, 360, 1060, 380, a); if (d) { pen.fillStyle = `rgba(0,0,0,${d})`; pen.fillRect(0, 0, 1920, 1080); } }};

  // ==== the run
  const wanted = only ? only.split(',') : null, last = {};
  for (const p of plan) { const s = S[p.id]; if (wanted && !wanted.includes(p.id)) continue; s.group = group(p.id); await s.make?.(s.group); }
  let done = 0, began = Date.now();
  async function draw(g) {
    const p = plan.findLast(q => g >= q.at - 1e-6), s = S[p.id], t = g - p.at; if (wanted && !wanted.includes(p.id)) return false;
    for (const q of plan) if (S[q.id].group) S[q.id].group.visible = q === p;
    if (s.step) { s.clock ??= 0; while (s.clock < t - 1e-6) { s.step(1 / 60, p); s.clock += 1 / 60; } }
    pen.globalAlpha = 1; pen.fillStyle = PAPER; pen.fillRect(0, 0, 1920, 1080);
    if (!s.flat) { s.draw(t, p); if (!s.film) { gl.render(scene, cam); pen.drawImage(gl.domElement, 0, 0, 1920, 1080); } } else await s.draw(t, p);
    await s.over?.(t, p);
    // From one thing to the next through white.
    const thru = p.id === 'cold' ? 0 : Math.max(1 - ease(0, .28, t), p.id === 'end' ? 0 : ease(p.long - .22, p.long, t)); if (thru > 0) { pen.fillStyle = `rgba(246,246,244,${thru})`; pen.fillRect(0, 0, 1920, 1080); }
    const l = p.lines.find(l => t >= l.at - .05 && t < l.at + l.long + .15); if (l) { pen.save(); font(34, 500); pen.textAlign = 'center'; const dark = s.dark; pen.fillStyle = dark ? '#e9ebec' : '#2b2f33'; pen.fillText(l.text.replace(/[。]$/, ''), 960, 1022); pen.restore(); }
    return true;
  }
  if (stills) { for (const g of stills) if (await draw(g)) await FILM.send(); }
  else for (let k = 0, n = Math.round(total * fps); k < n; k++) { if (await draw(k / fps)) { await FILM.send(); done++; } if (k % 600 === 599) console.log(`film: ${(k / fps).toFixed(0)} s, ${((Date.now() - began) / Math.max(1, done)).toFixed(0)} ms a frame`); }
  await FILM.done();
};
