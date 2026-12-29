// What flies about in the fight for the highway, and what it leaves: rounds that go
// where a muzzle looks, the cases thrown out behind them, holes in sand and tar, and
// what a thirty-millimetre round makes of a man.
REGISTRY.desertRounds = function(T, scene, ground, {sunned, patina, onRoad, debris, dust}) {
  const rng = REGISTRY.helpers.makeRng(3022), V = (x = 0, y = 0, z = 0) => new T.Vector3(x, y, z), hold = (u, a = 0, b = 1) => Math.min(b, Math.max(a, u));
  const m4 = new T.Matrix4(), q = new T.Quaternion(), e = new T.Euler(), at = V(), s = V(), n = V(), UP = V(0, 1, 0), tone = new T.Color(), WIND = {x: -3.4, z: .9};
  REGISTRY.weather(T);

  // ---- marks on the ground: a ring of them, the oldest gives way ----------
  function ring(most, geometry, material, name, shade = true) {
    const mesh = new T.InstancedMesh(geometry, material, most); mesh.count = 0; mesh.frustumCulled = false; mesh.receiveShadow = shade; mesh.name = name; mesh.setColorAt(0, tone.set(1, 1, 1)); scene.add(mesh); let next = 0;
    return {mesh, lay(x, z, w, l, yaw, colour, lift = .02) {
      const i = next++ % most; mesh.count = Math.min(most, next); n.set(ground(x - .4, z) - ground(x + .4, z), .8, ground(x, z - .4) - ground(x, z + .4)).normalize();
      mesh.setMatrixAt(i, m4.compose(at.set(x, ground(x, z) + lift + .0004 * (i % 40), z), q.setFromUnitVectors(UP, n).multiply(new T.Quaternion().setFromAxisAngle(UP, yaw)), s.set(w, Math.min(w, l), l)));
      mesh.setColorAt(i, colour); mesh.instanceMatrix.needsUpdate = mesh.instanceColor.needsUpdate = true;
    }, clear() { next = mesh.count = 0; }};
  }
  // A round plate cut into rings: height, slope and how much it covers, from the middle out.
  function plate(rows, rays, ragged) {
    const p = [], normal = [], colour = [], f = [];
    rows.forEach(([r, y, slope, shade, a], i) => { for (let j = 0; j < rays; j++) {
      const t = j / rays * 6.28319, k = r * (1 + ragged * (i > 1 ? Math.sin(j * 2.4 + i) * .5 + Math.sin(j * 5.1 + 2 * i) * .5 : 0)); p.push(Math.sin(t) * k, y, Math.cos(t) * k);
      const l = Math.hypot(slope, 1); normal.push(-Math.sin(t) * slope / l, 1 / l, -Math.cos(t) * slope / l); colour.push(shade, shade * .96, shade * .9, a * (.75 + .25 * Math.sin(j * 3.3 + i)));
      if (i) { const c = (i - 1) * rays, k_ = i * rays, o = (j + 1) % rays; f.push(c + j, k_ + j, c + o, c + o, k_ + j, k_ + o); }
    } });
    const g = new T.BufferGeometry(); g.setAttribute('position', new T.Float32BufferAttribute(p, 3)); g.setAttribute('normal', new T.Float32BufferAttribute(normal, 3)); g.setAttribute('color', new T.Float32BufferAttribute(colour, 4)); g.setIndex(f); return g;
  }
  const decal = extra => { const m = new T.MeshStandardMaterial({vertexColors: true, transparent: true, depthWrite: false, roughness: 1, metalness: 0, polygonOffset: true, polygonOffsetFactor: -2, polygonOffsetUnits: -4, ...extra}); m.onBeforeCompile = sunned; return m; };
  const holes = ring(420, plate([[0, .0, 0, .22, 1], [.3, .0, .9, .26, 1], [.55, .02, 1.5, .5, 1], [.72, .11, .4, 1.05, 1], [.86, .10, -.7, 1.08, .92], [1.25, .03, -.3, .95, .5], [2.1, .0, 0, .85, 0]], 18, .16), decal(), 'shell_holes');
  const blood = ring(520, plate([[0, 0, 0, 1, .95], [.5, 0, 0, 1, .92], [.8, 0, 0, .9, .6], [1.05, 0, 0, .8, 0]], 14, .3), decal({roughness: .55}), 'blood_on_sand');
  const EARTH = new T.Color(.40, .33, .235), TAR = new T.Color(.25, .23, .2), RED = new T.Color(.13, .012, .009);
  // Struck by a round `r` metres across: a pit, a rim, what was under it strewn about.
  // Longer the way the round went, which is seldom straight down.
  const hole = (x, z, r, way = null) => holes.lay(x, z, r * .74, r * (1.1 + .5 * rng()), way ? Math.atan2(way.x, way.z) + .3 * (rng() - .5) : rng() * 6.3, onRoad(z) ? TAR : EARTH);
  const traces = {mark(kind, x, z, yaw, w, l, a = 1) { if (kind === 'blood') blood.lay(x, z, w * 1.5, l * 1.5, yaw, tone.copy(RED).multiplyScalar(.7 + .6 * rng()), .012); }};
  const gore = REGISTRY.gore(T, scene, ground, traces); gore.air.thin = .45;

  // ---- what flies as a streak ---------------------------------------------
  const quads = (most, sizes, material, name, order) => {
    const g = new T.InstancedBufferGeometry(), a = {}; g.setAttribute('position', new T.Float32BufferAttribute([-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0], 3)); g.setIndex([0, 1, 2, 0, 2, 3]);
    for (const [k, w] of Object.entries(sizes)) { a[k] = new T.InstancedBufferAttribute(new Float32Array(most * w), w).setUsage(T.DynamicDrawUsage); g.setAttribute(k, a[k]); }
    g.instanceCount = 0; const mesh = new T.Mesh(g, material); mesh.frustumCulled = false; mesh.renderOrder = order; mesh.name = name; scene.add(mesh); return {g, a, most};
  };
  const pixel = {value: .001};
  const line = quads(260, {head: 4, tail: 4}, new T.ShaderMaterial({uniforms: {pixel}, transparent: true, depthWrite: false, blending: T.AdditiveBlending, side: T.DoubleSide,
    vertexShader: `attribute vec4 head,tail;uniform float pixel;varying vec2 p;varying float k;void main(){vec4 a=viewMatrix*vec4(tail.xyz,1.),b=viewMatrix*vec4(head.xyz,1.);
      a.z=min(a.z,-.2);b.z=min(b.z,-.2);vec4 v=mix(a,b,position.x*.5+.5);vec2 w=b.xy/-b.z-a.xy/-a.z;float l=length(w);w=l>1e-5?w/l:vec2(0.,1.);float least=-v.z*pixel*1.1,r=max(tail.w,least);k=head.w*min(1.,tail.w/least+.25);
      v.xy+=vec2(-w.y,w.x)*position.y*r;p=position.xy;gl_Position=projectionMatrix*v;}`,
    fragmentShader: 'varying vec2 p;varying float k;void main(){float a=(1.-p.y*p.y)*smoothstep(-1.,.7,p.x)*k;gl_FragColor=vec4(vec3(1.,.87,.66)*a,1.);}'}), 'tracers', 6);
  const spark = quads(90, {where: 4, way: 4}, new T.ShaderMaterial({transparent: true, depthWrite: false, blending: T.AdditiveBlending, side: T.DoubleSide,
    vertexShader: `attribute vec4 where,way;varying vec2 p;varying float k,seed,side_;void main(){vec4 a=viewMatrix*vec4(where.xyz,1.);vec3 d=(viewMatrix*vec4(way.xyz,0.)).xyz;vec2 w=d.xy;float l=length(w);w=l>1e-4?w/l:vec2(0.,1.);
      p=position.xy;k=way.w;seed=fract(where.x*7.1+where.z*3.7+k*5.);float long_=mix(.55,1.5,l);side_=l;a.xyz+=vec3(w*(position.x+l)*where.w*mix(.5,1.05,l)+vec2(-w.y,w.x)*position.y*where.w*.55,0.);gl_Position=projectionMatrix*a;}`,
    // From the side a torn tongue that begins at the muzzle; from the front a ragged round.
    fragmentShader: `varying vec2 p;varying float k,seed,side_;
      float h(vec2 q){q=fract(q*vec2(.1031,.1030)+.07);q+=dot(q,q.yx+33.33);return fract((q.x+q.y)*q.x);}
      float n(vec2 q){vec2 i=floor(q),f=fract(q);f=f*f*(3.-2.*f);return mix(mix(h(i),h(i+vec2(1,0)),f.x),mix(h(i+vec2(0,1)),h(i+vec2(1,1)),f.x),f.y);}
      void main(){float s=seed*37.,u=p.x*.5+.5,w=n(vec2(u*4.-s,p.y*2.6+s))*.6+n(vec2(u*9.-s,p.y*6.))*.4,r=length(p);
        float wide=(.17*(1.-u)+.92*pow(u,.42)*pow(max(0.,1.-u),.9))*(.30+1.25*w),jet=max(0.,1.-abs(p.y)/wide)*smoothstep(1.,.75,u+.35*w),round_=max(0.,1.-r/(.35+.75*w));
        float b=mix(round_,jet,smoothstep(.12,.55,side_)),core=smoothstep(.25,.8,b),halo=pow(max(0.,1.-length(p*vec2(.9,1.))),2.4);
        gl_FragColor=vec4((vec3(1.9,1.05,.42)*b*b+vec3(2.0,1.7,1.2)*core+vec3(.8,.46,.2)*halo*.45)*k,1.);}`}), 'muzzle_flashes', 7);
  const rounds = [], sparks = [];
  // From a muzzle, along it. `glow` nought is a round nobody sees.
  function fire(from, way, {speed = 860, glow = 1, wide = .012, flash = .3, life = 2.2, tail = .02, drag = .35, carry = null} = {}) {
    if (glow > 0 && rounds.length < line.most) rounds.push({p: from.clone(), v: way.clone().normalize().multiplyScalar(speed), born: from.clone(), glow, wide, life, tail, drag, age: 0});
    if (flash && sparks.length < spark.most) sparks.push({p: from.clone(), d: way.clone(), carry, size: flash, age: 0, life: .042 + .02 * rng()});
  }

  // ---- cases ---------------------------------------------------------------
  const brass = new T.MeshStandardMaterial({color: 0xd0a850, roughness: .6, metalness: .55, ...patina}); brass.onBeforeCompile = sunned;
  const shell = new T.LatheGeometry([[0, 0], [.019, 0], [.019, .006], [.0165, .010], [.0185, .014], [.018, .088], [.0155, .096], [.0155, .112], [.0142, .112], [.0142, .02], [0, .02]].map(([x, y]) => new T.Vector2(x, y - .056)), 14);
  const cases = new T.InstancedMesh(shell, brass, 640); cases.count = 0; cases.frustumCulled = false; cases.castShadow = cases.receiveShadow = true; cases.name = 'spent_cases'; scene.add(cases);
  const thrown = []; let oldest = 0;
  function eject(p, v, size = 1) {
    const c = {p: p.clone(), v: v.clone(), a: V(rng() * 6, rng() * 6, rng() * 6), w: V((rng() - .5) * 38, (rng() - .5) * 16, (rng() - .5) * 38), size, still: false, knocks: 0};
    if (thrown.length < 640) thrown.push(c); else thrown[oldest++ % 640] = c;
  }

  // ---- shreds of cloth ------------------------------------------------------
  const rag = (() => { const g = new T.PlaneGeometry(1, 1, 4, 4), p = g.attributes.position; for (let i = 0; i < p.count; i++) { const x = p.getX(i), y = p.getY(i), t = Math.sin(x * 9 + y * 13) * .16; p.setXYZ(i, x * (1 + .4 * Math.sin(y * 11)) + t * .6, y * (1 + .5 * Math.sin(x * 7 + 2)), .22 * Math.sin(x * 5 + y * 3) + t * .5); } g.computeVertexNormals(); return g; })();
  const linen = new T.MeshStandardMaterial({color: 0xffffff, roughness: 1, side: T.DoubleSide}); linen.onBeforeCompile = sunned;
  const rags = new T.InstancedMesh(rag, linen, 420); rags.count = 0; rags.frustumCulled = false; rags.castShadow = true; rags.name = 'shreds'; rags.setColorAt(0, tone.set(1, 1, 1)); scene.add(rags);
  const shreds = [];
  function shred(p, v, size, colour) {
    if (shreds.length >= 420) return; const i = shreds.length;
    shreds.push({p: p.clone(), v: v.clone(), a: V(rng() * 6, rng() * 6, rng() * 6), k: rng() * 6.3, pace: 2.2 + 3 * rng(), size, still: false}); rags.setColorAt(i, colour); rags.instanceColor.needsUpdate = true;
  }

  // ---- limbs ---------------------------------------------------------------
  const PARTS = {head: ['neck', 'head', 'jaw'], armL: ['armL', 'foreL', 'handL', 'fingL', 'tipL', 'thumbL'], armR: ['armR', 'foreR', 'handR', 'fingR', 'tipR', 'thumbR'], shinL: ['shinL', 'footL', 'toeL'], shinR: ['shinR', 'footR', 'toeR'], legs: ['hips', 'thighL', 'thighR'], trunk: []};
  const MID = {head: 'head', armL: 'foreL', armR: 'foreR', shinL: 'shinL', shinR: 'shinR', legs: 'hips', trunk: 'chest'}, sets = new Map(), limbs = [];
  function pieces(body) {
    const g = body.mesh.geometry; if (sets.has(g)) return sets.get(g);
    const names = Object.keys(PARTS), of = Object.values(body.B).map(() => 6); for (const [k, v] of Object.entries(body.B)) { const i = names.findIndex(p => PARTS[p].includes(k)); if (i >= 0) of[v] = i; }
    const bone = g.attributes.skinIndex, share = g.attributes.skinWeight, own = new Uint8Array(bone.count), index = g.index.array, lists = names.map(() => []);
    for (let i = 0; i < bone.count; i++) { const w = names.map(() => 0); for (let c = 0; c < 4; c++) w[of[bone.getComponent(i, c)] ?? 6] += share.getComponent(i, c); own[i] = w.indexOf(Math.max(...w)); }
    for (let i = 0; i < index.length; i += 3) lists[own[index[i]]].push(index[i], index[i + 1], index[i + 2]);
    const out = {}; names.forEach((n_, i) => { if (!lists[i].length) return; const part = new T.BufferGeometry(); for (const k in g.attributes) part.setAttribute(k, g.attributes[k]); part.setIndex(lists[i]);
      if (g.groups.length) { part.clearGroups(); } out[n_] = part; });
    sets.set(g, out); return out;
  }
  // How a part comes to rest: on its broadest side. `flat` is the way in which it is thinnest,
  // `points` some of its skin, to know how high its middle lies when it touches the ground.
  function shape(mesh, holder) {
    holder.updateMatrixWorld(true); mesh.skeleton.update(); const ix = mesh.geometry.index.array, every = Math.max(1, Math.floor(ix.length / 170)), inv = holder.matrixWorld.clone().invert().multiply(mesh.matrixWorld), points = [];
    for (let i = 0; i < ix.length; i += every) { const p = V().fromBufferAttribute(mesh.geometry.attributes.position, ix[i]); mesh.applyBoneTransform(ix[i], p); points.push(p.applyMatrix4(inv)); }
    const mid = V(); for (const p of points) mid.addScaledVector(p, 1 / points.length);
    // The thinnest of many ways, looked for and then closed in upon.
    const thick = d => { let a = 9, b = -9; for (const p of points) { const k = p.dot(d); a = Math.min(a, k); b = Math.max(b, k); } return b - a; };
    let flat = V(0, 1, 0), least = thick(flat); for (let i = 0; i < 90; i++) { const y = 1 - (i + .5) / 90, r = Math.sqrt(1 - y * y), d = V(Math.cos(i * 2.39996) * r, y, Math.sin(i * 2.39996) * r), k = thick(d); if (k < least) { least = k; flat = d; } }
    for (let r = .12; r > .01; r *= .5) for (let i = 0; i < 8; i++) { const d = flat.clone().add(V(rng() - .5, rng() - .5, rng() - .5).multiplyScalar(2 * r)).normalize(), k = thick(d); if (k < least) { least = k; flat = d; } }
    return {flat, points};
  }
  // How far the middle of a part stands above the lowest of it.
  const under = l => { let y = 9; const {x, y: b, z, w} = l.o.quaternion; for (const p of l.points) y = Math.min(y, 2 * (x * b + w * z) * p.x + (1 - 2 * (x * x + z * z)) * p.y + 2 * (b * z - w * x) * p.z); return -y - .012; };
  // Tears a man where he stands: each part flies by itself, holding the pose it was in.
  function tear(body, root, way, power = 1) {
    root.updateMatrixWorld(true); const cloth = body.tint, mid = body.bones[body.B.chest].getWorldPosition(V()), push = way.clone().setY(0).normalize().multiplyScalar(3.2 * power);
    for (const [name, geometry] of Object.entries(pieces(body))) {
      const bones = body.bones.map(b => { const c = new T.Bone(); c.position.copy(b.position); c.quaternion.copy(b.quaternion); c.scale.copy(b.scale); return c; }), mesh = new T.SkinnedMesh(geometry, body.mesh.material); mesh.add(...bones);
      mesh.bind(new T.Skeleton(bones, body.mesh.skeleton.boneInverses), body.mesh.bindMatrix); mesh.castShadow = mesh.receiveShadow = true; mesh.frustumCulled = false;
      const centre = body.bones[body.B[MID[name]]].getWorldPosition(V()), hold_ = new T.Group(), local = root.worldToLocal(centre.clone()); mesh.position.copy(local).negate().applyQuaternion(root.quaternion); mesh.quaternion.copy(root.quaternion); hold_.position.copy(centre); hold_.add(mesh); hold_.name = 'torn_' + name; scene.add(hold_);
      const a = rng() * 6.283, heavy = name === 'trunk' || name === 'legs', out = (heavy ? 1.6 : 4.4) * (.6 + .8 * rng());
      limbs.push({o: hold_, v: V(push.x * (heavy ? .7 : 1.2) + Math.cos(a) * out, (heavy ? 2.2 : 4.6) + 3.4 * rng(), push.z * (heavy ? .7 : 1.2) + Math.sin(a) * out), axis: V(rng() - .5, rng() - .5, rng() - .5).normalize(), w: (heavy ? 3 : 9) * (.5 + rng()), bleed: 0, ...shape(mesh, hold_)});
      const cut = {head: 'neck', armL: 'armL', armR: 'armR', shinL: 'shinL', shinR: 'shinR'}[name]; if (cut) gore.stump(bones[body.B[cut]], cut === 'neck' ? .062 : .052);
      if (name === 'trunk') for (const [b, size] of [['armL', .06], ['armR', .06], ['neck', .06]]) gore.stump(bones[body.B[b]], size); if (name === 'legs') { gore.stump(bones[body.B.hips], .13, [0, .1, 0]); for (const b of ['shinL', 'shinR']) gore.stump(bones[body.B[b]], .06); }
    }
    gore.burst(mid, push, 1.5 * power); gore.burst(mid.clone().add(V(0, -.45, 0)), push, .7);
    // The mist hangs, and drifts off with the wind.
    for (let i = 0; i < 26; i++) { const a = rng() * 6.283, r = rng() ** .5 * 3.6; gore.mist(mid.clone().add(V((rng() - .5) * .6, (rng() - .4) * .9, (rng() - .5) * .6)), V(push.x * .8 + Math.cos(a) * r, 1.2 + 2.6 * rng(), push.z * .8 + Math.sin(a) * r), .22 + .3 * rng(), 1.3 + 1.7 * rng(), .5); }
    for (let i = 0; i < 34; i++) { const a = rng() * 6.283, r = 2 + 6 * rng(); shred(mid.clone().add(V((rng() - .5) * .5, (rng() - .5) * 1.1, (rng() - .5) * .5)), V(push.x + Math.cos(a) * r, 3 + 6.5 * rng(), push.z + Math.sin(a) * r), .05 + .19 * rng() ** 2, tone.setRGB(...cloth).multiplyScalar(rng() < .25 ? .22 : .5 + .35 * rng())); }
    gore.pool(mid.x, mid.z, 1.5); for (let i = 0; i < 9; i++) dust.puff(mid.x + rng() - .5, ground(mid.x, mid.z) + .2, mid.z + rng() - .5, 3 * (rng() - .5), 1.5 * rng(), 3 * (rng() - .5), .3, .8, 1.6 + rng(), 0, .3);
  }

  // A thirty-millimetre round goes into the ground: a small white burst, and earth straight up.
  function strike(p, big = 1) {
    const road = onRoad(p.z), y = ground(p.x, p.z); hole(p.x, p.z, (road ? .24 : .36) * big * (.8 + .5 * rng()));
    if (sparks.length < spark.most) sparks.push({p: V(p.x, y + .15, p.z), d: V(0, 1, 0), size: .55 * big, age: 0, life: .05});
    for (let i = 0; i < 9; i++) { const k = i / 9; (i % 3 ? dust : debris).puff(p.x + .12 * (rng() - .5), y + .1 + .2 * k, p.z + .12 * (rng() - .5), (rng() - .5) * 1.5, (2.2 + 8.5 * k) * big * (.8 + .4 * rng()), (rng() - .5) * 1.5, .1 + .09 * rng(), (.45 + .5 * rng()) * big, 1 + 1.5 * rng(), 0, .5 * (1 - .4 * k)); }
    for (let i = 0; i < 5; i++) { const a = rng() * 6.283; dust.puff(p.x, y + .1, p.z, Math.cos(a) * 2.8, .4 + .5 * rng(), Math.sin(a) * 2.8, .16, .7, 1.4 + 1.2 * rng(), 0, .32); }
    debris.launch(at.set(p.x, y + .1, p.z), .16 * big, 4);
  }

  // Something goes off at p: all that lies within its reach takes to the air again.
  function blast(p, r) {
    for (const l of limbs) {
      const x = l.o.position.x - p.x, z = l.o.position.z - p.z, d = Math.hypot(x, z) || .1, f = 1.5 - d / r; if (f <= 0) continue;
      const v = (2.2 + 4.5 * rng()) * f * Math.min(1.5, .5 + r / 6); l.v.set(x / d * v + rng() - .5, (2 + 3.4 * rng()) * f * Math.min(1.4, .5 + r / 6), z / d * v + rng() - .5); l.axis.set(rng() - .5, rng() - .5, rng() - .5).normalize(); l.w = 9 * f * (.4 + rng()); l.down = false; l.to = null; l.o.position.y += .06;
    }
    for (const c of [...thrown, ...shreds]) { const x = c.p.x - p.x, z = c.p.z - p.z, d = Math.hypot(x, z) || .1, f = 1.4 - d / r; if (f <= 0) continue; const v = (3 + 5 * rng()) * f; c.v.set(x / d * v, (2.5 + 4 * rng()) * f, z / d * v); c.p.y += .05; c.still = false; c.knocks = 0; }
  }

  function update(dt, camera, thermal = false) {
    pixel.value = Math.tan(camera.fov * Math.PI / 360) / 270; gore.update(dt, camera, thermal); let k = 0;
    for (let i = rounds.length - 1; i >= 0; i--) {
      const r = rounds[i]; r.age += dt; if (r.age > r.life || r.p.y < ground(r.p.x, r.p.z) - .5) { rounds[i] = rounds.at(-1); rounds.pop(); continue; }
      r.v.multiplyScalar(Math.exp(-r.drag * dt)); r.v.y -= 9.8 * dt; r.p.addScaledVector(r.v, dt);
      const l = Math.min(r.v.length() * r.tail, r.p.distanceTo(r.born)); at.copy(r.v).normalize(); const g = r.glow * hold((r.life - r.age) / .4);
      line.a.head.setXYZW(k, r.p.x, r.p.y, r.p.z, g); line.a.tail.setXYZW(k++, r.p.x - at.x * l, r.p.y - at.y * l, r.p.z - at.z * l, r.wide);
    }
    line.g.instanceCount = k; if (k) line.a.head.needsUpdate = line.a.tail.needsUpdate = true; k = 0;
    for (let i = sparks.length - 1; i >= 0; i--) { const f = sparks[i]; if (f.age > f.life) { sparks[i] = sparks.at(-1); sparks.pop(); continue; } if (f.carry) f.p.addScaledVector(f.carry, dt); spark.a.where.setXYZW(k, f.p.x, f.p.y, f.p.z, f.size); spark.a.way.setXYZW(k++, f.d.x, f.d.y, f.d.z, 1 - .5 * f.age / f.life); f.age += dt; }
    spark.g.instanceCount = k; if (k) spark.a.where.needsUpdate = spark.a.way.needsUpdate = true;
    thrown.forEach((c, i) => {
      if (!c.still) { c.v.y -= 9.8 * dt; c.v.multiplyScalar(Math.exp(-.12 * dt)); c.p.addScaledVector(c.v, dt); c.a.addScaledVector(c.w, dt);
        const low = ground(c.p.x, c.p.z) + .018 * c.size; if (c.p.y < low) { c.p.y = low; if (c.knocks++ > 2 || c.v.y > -1) { c.still = true; c.a.x = Math.PI / 2; c.a.y = 0; } else { c.v.y *= -.32; c.v.x *= .55; c.v.z *= .55; c.w.multiplyScalar(.5); } } }
      cases.setMatrixAt(i, m4.compose(c.p, q.setFromEuler(e.set(c.a.x, c.a.y, c.a.z)), s.setScalar(c.size)));
    }); cases.count = thrown.length; if (thrown.length) cases.instanceMatrix.needsUpdate = true;
    shreds.forEach((c, i) => {
      if (!c.still) { const fast = Math.exp(-2.6 * dt); c.k += dt * c.pace; c.v.x = WIND.x * .55 + (c.v.x - WIND.x * .55) * fast; c.v.z = WIND.z * .55 + (c.v.z - WIND.z * .55) * fast; c.v.y = -.85 + (c.v.y + .85) * fast;
        c.p.addScaledVector(c.v, dt); c.p.x += .55 * Math.sin(c.k) * dt; c.p.y += .35 * Math.sin(c.k * 2.1) * dt; c.p.z += .55 * Math.cos(c.k * .8) * dt; c.a.x += (1.6 + 2 * Math.sin(c.k)) * dt; c.a.y += 1.3 * dt; c.a.z += 1.9 * Math.cos(c.k) * dt;
        const low = ground(c.p.x, c.p.z) + .015; if (c.p.y < low) { c.p.y = low; c.still = true; c.a.set(-Math.PI / 2 + .2 * (rng() - .5), 0, rng() * 6); } }
      rags.setMatrixAt(i, m4.compose(c.p, q.setFromEuler(e.set(c.a.x, c.a.y, c.a.z)), s.set(c.size, c.size, c.size)));
    }); rags.count = shreds.length; if (shreds.length) rags.instanceMatrix.needsUpdate = true;
    for (const l of limbs) {
      if (l.down) continue; const {o, v} = l; v.y -= 9.8 * dt; o.position.addScaledVector(v, dt);
      // Once it has struck the ground it topples onto its broad side, slides a little and lies.
      if (l.to) { l.age += dt; o.quaternion.slerpQuaternions(l.from, l.to, hold(l.age / .42) ** 1.6); const drag = Math.exp(-5 * dt); v.x *= drag; v.z *= drag; }
      else { o.quaternion.premultiply(q.setFromAxisAngle(l.axis, l.w * dt)); if ((l.bleed += dt) > .04) { l.bleed = 0; if (rng() < .4) gore.mist(o.position, at.copy(v).multiplyScalar(.2 + .3 * rng()), .03 + .06 * rng(), .15 + .25 * rng(), .10 + .10 * rng()); if (gore.drops.length < 1300) gore.hit(o.position, at.copy(v).multiplyScalar(-.05), .12); } }
      const {x, z} = o.position, low = ground(x, z) + under(l); if (o.position.y >= low) continue; o.position.y = low;
      if (!l.to) {
        n.set(ground(x - .3, z) - ground(x + .3, z), .6, ground(x, z - .3) - ground(x, z + .3)).normalize(); s.copy(l.flat).applyQuaternion(o.quaternion); if (s.dot(n) < 0) n.negate();
        l.from = o.quaternion.clone(); l.to = new T.Quaternion().setFromUnitVectors(s, n).multiply(l.from); l.age = 0;
        v.y *= v.y < -2.5 ? -.18 : 0; v.x *= .4; v.z *= .4; traces.mark('blood', x, z, rng() * 6, .3, .4); dust.puff(x, low, z, 0, .5, 0, .2, .5, 1.2, 0, .3);
      } else { v.y = 0; if (l.age > .46) { l.down = true; gore.pool(x, z, .7); } }
    }
  }
  function clear() {
    rounds.length = sparks.length = thrown.length = shreds.length = oldest = 0; holes.clear(); blood.clear(); for (const l of limbs) scene.remove(l.o); limbs.length = 0; gore.drops.length = gore.mists.length = gore.lumps.length = 0; gore.still?.();
  }
  return {hole, blast, fire, eject, shred, tear, strike, update, clear, gore, pieces, limbs, rounds, thrown};
};
