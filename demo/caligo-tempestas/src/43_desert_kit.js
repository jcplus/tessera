// What stands beside the highway and who hunts it: the packed models of
// data/desert-kit.json (tools/bake-kit.py), unpacked once and handed out as copies.
// Forward = +Z, Up = +Y, metres.
REGISTRY.desertKit = async function(T, pack = REGISTRY.desertKitData) {
  const hold = u => Math.min(1, Math.max(0, u));
  const raw = Uint8Array.from(atob(pack.data), c => c.charCodeAt(0));
  const bytes = await new Response(new Blob([raw]).stream().pipeThrough(new DecompressionStream('gzip'))).arrayBuffer();
  const pictures = await Promise.all(pack.images.map(async uri => {
    const map = await new T.TextureLoader().loadAsync(uri);
    map.flipY = false; map.wrapS = map.wrapT = T.RepeatWrapping; map.anisotropy = 4;
    return map;
  }));

  // `char.value` 0 as it left the works, 1 burnt out: each copy has its own. While
  // `thermal.value` is 1 a picture shows how warm things are, `warm.value` of each.
  const thermal = {value: 0}, white = {value: new T.Color(1, 1, 1)};
  // One sun, two pictures of its shadow: a fine one about what the camera looks at, and a wide
  // one that takes over at its edge, so that nothing in sight stands there without a shadow.
  const block = T.ShaderChunk.lights_fragment_begin, from = block.indexOf('#pragma unroll_loop_start', block.indexOf('DirectionalLight directionalLight')), end = '#pragma unroll_loop_end', upto = block.indexOf(end, from) + end.length;
  const LIT = block.slice(0, from) + `
    directionalLight=directionalLights[0];getDirectionalLightInfo(directionalLight,directLight);
    //graze
    #if defined(USE_SHADOWMAP) && NUM_DIR_LIGHT_SHADOWS > 1
    if(receiveShadow){vec3 near_=vDirectionalShadowCoord[0].xyz/vDirectionalShadowCoord[0].w;float edge=smoothstep(.43,.49,max(abs(near_.x-.5),abs(near_.y-.5))),a=1.,b=1.;
      if(edge<1.){DirectionalLightShadow s=directionalLightShadows[0];a=getShadow(directionalShadowMap[0],s.shadowMapSize,s.shadowIntensity,s.shadowBias,s.shadowRadius,vDirectionalShadowCoord[0]);}
      if(edge>0.){DirectionalLightShadow s=directionalLightShadows[1];b=getShadow(directionalShadowMap[1],s.shadowMapSize,s.shadowIntensity,s.shadowBias,s.shadowRadius,vDirectionalShadowCoord[1]);}
      directLight.color*=mix(a,b,edge);}
    #endif
    RE_Direct(directLight,geometryPosition,geometryNormal,geometryViewDir,geometryClearcoatNormal,material,reflectedLight);` + block.slice(upto);
  // At the edge of a triangle a colour or a cover may be carried past its ends, below nought or over one; no picture can hold that.
  if (!T.ShaderChunk.colorspace_fragment.startsWith('gl_FragColor=clamp')) T.ShaderChunk.colorspace_fragment = 'gl_FragColor=clamp(gl_FragColor,vec4(0.),vec4(vec3(48.),1.));\n' + T.ShaderChunk.colorspace_fragment;
  const sunned = shader => { shader.fragmentShader = shader.fragmentShader.replace('#include <lights_fragment_begin>', LIT); };
  // What is written on the flanks of the helicopters, black on their green: both sides on one
  // sheet, two hundred dots to the metre, the nose at z 7 and the tail at -8.2.
  const marks = {value: null};
  function letters() {
    const c = document.createElement('canvas'), g = c.getContext('2d'), M = 200; c.width = 15.2 * M; c.height = 10 * M / 2;
    g.textBaseline = 'middle';
    for (const side of [0, 1]) {
      // On his left the nose lies to the left, on his right to the right.
      const x = z => (side ? z + 8.2 : 7 - z) * M, y = h => (side + 1) * 500 - (h - 1.2) * 125, dir = side ? 1 : -1;
      const type = (text, z, h, tall, colour = '#0b0c0a', wide = 1, weight = 700) => { g.save(); g.translate(x(z), y(h)); g.scale(wide, .625); g.font = `${weight} ${tall * M}px "Arial Narrow",Arial,sans-serif`; g.textAlign = 'center'; g.fillStyle = colour; g.fillText(text, 0, 0); g.restore(); };
      const box = (z0, z1, h0, h1, colour) => { g.fillStyle = colour; g.fillRect(Math.min(x(z0), x(z1)), y(h1), Math.abs(x(z1) - x(z0)), y(h0) - y(h1)); };
      type('UNITED STATES ARMY', -3.1, 2.12, .24, '#0b0c0a', 1.12);
      type('86-08978', -7.15, 3.35, .15); type('978', -7.2, 3.62, .2);
      type('DANGER', -4.95, 2.32, .09, '#7a2016'); type('KEEP CLEAR OF TAIL ROTOR', -4.95, 2.22, .055, '#7a2016');
      box(-5.32, -5.38, 1.6, 2.6, 'rgba(120,32,22,.7)');
      type('RESCUE', 4.05, 2.02, .075, '#b39a2c'); g.fillStyle = '#b39a2c'; { const a = x(3.72), b = y(2.02); g.beginPath(); g.moveTo(a - dir * 26, b); g.lineTo(a + dir * 4, b - 9); g.lineTo(a + dir * 4, b + 9); g.fill(); }
      for (const [t, z, h] of [['NO STEP', .9, 1.98], ['NO PUSH', 2.7, 1.5], ['GROUND HERE', -.6, 1.52], ['EXTERNAL POWER 115 V AC', -1.2, 1.78], ['FUEL JP-4', .1, 1.75], ['HOIST', -.2, 3.1], ['OIL', .8, 2.88]]) type(t, z, h, .05);
      type('^', 1.4, 2.5, .01);
      box(-1.62, -1.92, 2.52, 2.6, 'rgba(138,150,92,.55)'); box(5.02, 5.3, 1.9, 1.95, 'rgba(138,150,92,.55)');
      box(-7.02, -7.32, 4.0, 4.07, 'rgba(138,150,92,.55)');
      // The device of the flight on the fin.
      g.fillStyle = '#a8431c'; { const a = x(-6.95), b = y(3.02); g.beginPath(); g.ellipse(a, b, 15, 13, 0, 0, 7); g.fill(); g.fillStyle = '#c9b25a'; g.beginPath(); g.moveTo(a, b - 9); g.lineTo(a + 6, b + 6); g.lineTo(a - 6, b + 6); g.fill(); }
      // Soot behind the exhaust, thinning out along the boom.
      const s = g.createLinearGradient(x(.3), 0, x(-3.4), 0); s.addColorStop(0, 'rgba(8,8,7,0)'); s.addColorStop(.12, 'rgba(8,8,7,.55)'); s.addColorStop(1, 'rgba(8,8,7,0)'); g.fillStyle = s; g.fillRect(Math.min(x(.3), x(-3.4)), y(3.25), 3.7 * M, 80);
    }
    const t = new T.CanvasTexture(c); t.colorSpace = T.SRGBColorSpace; t.anisotropy = 8; return t;
  }
  const burn = (material, char, warm = {value: .1}, {tint = white, paint = false} = {}) => {
    material.onBeforeCompile = shader => {
      sunned(shader);
      // Where light only grazes a coarse mesh its own shadow falls in triangles: it fades before that.
      shader.fragmentShader = shader.fragmentShader.replace('//graze', 'directLight.color*=smoothstep(-.02,.26,dot(geometryNormal,directLight.direction));');
      if (paint) marks.value ??= letters(); Object.assign(shader.uniforms, {char, warm, thermal, tint, marks});
      shader.vertexShader = shader.vertexShader.replace('#include <common>', '#include <common>\nvarying vec3 vOwn,vFace;').replace('#include <begin_vertex>', '#include <begin_vertex>\nvOwn=position;vFace=normal;');
      shader.fragmentShader = shader.fragmentShader.replace('#include <common>', `#include <common>
varying vec3 vOwn,vFace; uniform sampler2D marks; uniform float char,warm,thermal; uniform vec3 tint;
float sootHash(vec3 p){p=fract(p*.3183099+.1);p*=17.;return fract(p.x*p.y*p.z*(p.x+p.y+p.z));}
float soot(vec3 p){vec3 i=floor(p),f=fract(p);f=f*f*(3.-2.*f);
 return mix(mix(mix(sootHash(i),sootHash(i+vec3(1,0,0)),f.x),mix(sootHash(i+vec3(0,1,0)),sootHash(i+vec3(1,1,0)),f.x),f.y),mix(mix(sootHash(i+vec3(0,0,1)),sootHash(i+vec3(1,0,1)),f.x),mix(sootHash(i+vec3(0,1,1)),sootHash(i+vec3(1,1,1)),f.x),f.y),f.z);}`)
        .replace('#include <opaque_fragment>', `outgoingLight=mix(outgoingLight,vec3(warm*(.75+.25*max(0.,dot(normalize(normal),normalize(vViewPosition))))+.25*dot(outgoingLight,vec3(.3333))),thermal);
#include <opaque_fragment>`)
        .replace('#include <map_fragment>', `#include <map_fragment>
${paint ? `if(abs(vFace.x)>.45&&vOwn.y>1.22&&vOwn.y<5.1){float wear=soot(vOwn*3.1)*.6+soot(vOwn*11.)*.4,left=step(0.,vFace.x);vec2 m=vec2(mix(vOwn.z+8.2,7.-vOwn.z,left)/15.2,((vOwn.y-1.2)/4.+left)*.5);
  vec4 ink=texture2D(marks,m);diffuseColor.rgb=mix(diffuseColor.rgb,ink.rgb,ink.a*(.55+.4*smoothstep(.2,.5,wear)));}` : ''}
${tint !== white ? `{float l=dot(diffuseColor.rgb,vec3(.3,.59,.11)),most=max(diffuseColor.r,max(diffuseColor.g,diffuseColor.b)),low=min(diffuseColor.r,min(diffuseColor.g,diffuseColor.b));
  diffuseColor.rgb*=mix(vec3(1.),tint,smoothstep(.10,.24,l)*(1.-smoothstep(.34,.5,(most-low)/max(most,.001))));}` : ''}
{float s=soot(vOwn*2.3)*.65+soot(vOwn*7.)*.35;diffuseColor.rgb=mix(diffuseColor.rgb,vec3(.022,.021,.02)*(.6+s),smoothstep(s*.8,s*.8+.25,char*1.08));}`);
    };
    material.customProgramCacheKey = () => 'soot' + (paint ? 'p' : '') + (tint !== white ? 't' : '');
    return material;
  };

  const colour = t => { if (t.colorSpace !== T.SRGBColorSpace) { t.colorSpace = T.SRGBColorSpace; t.needsUpdate = true; } return t; };
  // Small things turned from metal, and what came without a picture: stains, scratches, dents and dust.
  const patina = (() => {
    const N = 256, field = Float32Array.from({length: N * N}, () => 0), rng = makeRng(77), c = new Uint8Array(N * N * 4), r = c.slice(), n = c.slice(), at = (x, y) => field[(y & 255) * N + (x & 255)];
    for (const [cell, gain] of [[64, .4], [16, .3], [4, .2], [1, .1]]) { const k = N / cell, v = Float32Array.from({length: k * k}, rng); for (let y = 0; y < N; y++) for (let x = 0; x < N; x++) { const X = x / cell, Y = y / cell, i = Math.floor(X), j = Math.floor(Y), f = X - i, g = Y - j, q = (a, b) => v[(b % k) * k + a % k]; field[y * N + x] += gain * ((q(i, j) * (1 - f) + q(i + 1, j) * f) * (1 - g) + (q(i, j + 1) * (1 - f) + q(i + 1, j + 1) * f) * g); } }
    for (let i = 0; i < 90; i++) { let x = rng() * N, y = rng() * N; const a = rng() * 6.28, long = 6 + 40 * rng() ** 2, d = rng() > .6 ? .22 : -.16; for (let k = 0; k < long; k++) field[(Math.floor(y += Math.sin(a)) & 255) * N + (Math.floor(x += Math.cos(a)) & 255)] += d; }
    for (let y = 0; y < N; y++) for (let x = 0; x < N; x++) { const i = (y * N + x) * 4, f = at(x, y), dust_ = hold((at(x + 90, y + 40) - .52) * 5), l = .55 + .75 * f; [1, .97, .9].forEach((k, j) => { c[i + j] = 255 * hold((l * k) * (1 - .45 * dust_) + [.78, .68, .50][j] * .45 * dust_); });
      r[i] = 255; r[i + 1] = 255 * hold(.5 + .5 * f + .4 * dust_); r[i + 2] = 255 * (1 - .8 * dust_); n[i] = 128 - 210 * (at(x + 1, y) - at(x - 1, y)); n[i + 1] = 128 - 210 * (at(x, y + 1) - at(x, y - 1)); n[i + 2] = 235; c[i + 3] = r[i + 3] = n[i + 3] = 255; }
    const t = (d, srgb) => { const q = new T.DataTexture(d, N, N); q.wrapS = q.wrapT = T.RepeatWrapping; q.magFilter = T.LinearFilter; q.minFilter = T.LinearMipmapLinearFilter; q.generateMipmaps = true; q.anisotropy = 4; if (srgb) q.colorSpace = T.SRGBColorSpace; q.needsUpdate = true; return q; }, worn = t(r);
    return {map: t(c, true), normalMap: t(n), roughnessMap: worn, metalnessMap: worn};
  })();
  const store = {};
  for (const [name, model] of Object.entries(pack.models)) {
    const man = !!model.joints, craft = name === 'apache';
    const leaf = name === 'bush' || name === 'shrub';
    const parts = Object.entries(model.parts).map(([part, {at, axis, rows}]) => ({part, at, axis, rows: rows.map(r => {
      const p = new Uint16Array(bytes, r.p, r.n * 3), u = new Uint16Array(bytes, r.u, r.n * 2), g = new T.BufferGeometry();
      g.setAttribute('position', new T.BufferAttribute(Float32Array.from(p, (v, i) => r.lo[i % 3] + v / 65535 * r.span[i % 3]), 3));
      g.setAttribute('normal', new T.BufferAttribute(new Int8Array(bytes, r.nr, r.n * 3), 3, true));
      g.setAttribute('uv', new T.BufferAttribute(Float32Array.from(u, (v, i) => r.ulo[i % 2] + v / 65535 * r.uspan[i % 2]), 2));
      g.setIndex(new T.BufferAttribute(new (r.n > 65535 ? Uint32Array : Uint16Array)(bytes, r.f, r.i), 1));
      if (r.j != null) {
        g.setAttribute('skinIndex', new T.BufferAttribute(new Uint8Array(bytes, r.j, r.n * 4), 4));
        // The shares of a point must come to one exactly: what is missing draws it towards the
        // middle of the world, the farther out the man stands the more.
        const share = new Uint8Array(bytes, r.w, r.n * 4).slice(); for (let i = 0; i < share.length; i += 4) { let most = i; for (let k = i + 1; k < i + 4; k++) if (share[k] > share[most]) most = k; share[most] += 255 - share[i] - share[i + 1] - share[i + 2] - share[i + 3]; }
        g.setAttribute('skinWeight', new T.BufferAttribute(share, 4, true));
      }
      return {geometry: g, mat: r.mat};
    })}));
    const paint = (char, warm, tint, whole = true) => model.mats.map((m, i) => {
      const glass = m.color[3] < .99, material = new T.MeshStandardMaterial({
        color: new T.Color(m.color[0], m.color[1], m.color[2]), ...(m.map == null ? patina : {map: colour(pictures[m.map])}),
        ...(m.worn == null ? {roughness: leaf || man || m.map == null ? 1 : .82, metalness: 0} : {roughness: 1, metalness: 1, roughnessMap: pictures[m.worn], metalnessMap: pictures[m.worn], aoMap: pictures[m.worn]}),
        ...(m.relief != null && {normalMap: pictures[m.relief]}), side: leaf || man || craft || name === 'tent' ? T.DoubleSide : T.FrontSide,
        transparent: glass, opacity: 1, depthWrite: !glass, ...((leaf || man) && {alphaTest: .35})
      });
      if (leaf) material.onBeforeCompile = sunned;
      return leaf ? material : burn(material, char, warm, {tint, paint: craft && !glass && whole});
    });
    store[name] = {parts, paint, joints: model.joints};
  }

  // A copy: a group whose rig names its moving parts, each turning about its own pin.
  function make(name) {
    const {parts, paint} = store[name], char = {value: 0}, warm = {value: .1}, mats = paint(char, warm), apart = name === 'apache' ? paint(char, warm, undefined, false) : mats, root = new T.Group(), rig = {char, warm};
    root.name = name;
    for (const {part, at, axis, rows} of parts) {
      let hinge = new T.Group(), hold = hinge; hinge.position.set(...at);
      for (const {geometry, mat} of rows) { const mesh = new T.Mesh(geometry, (part === 'body' ? mats : apart)[mat]); mesh.castShadow = mesh.receiveShadow = true; hinge.add(mesh); }
      if (axis) {
        // Its pin leans: stood upright within a frame that leans as much, so that y turns it true.
        const lean = new T.Quaternion().setFromUnitVectors(new T.Vector3(0, 1, 0), new T.Vector3(...axis).normalize());
        hinge.position.set(0, 0, 0); hinge.quaternion.copy(lean).invert();
        const spin = new T.Group(), frame = new T.Group(); spin.add(hinge); frame.add(spin); frame.position.set(...at); frame.quaternion.copy(lean);
        hinge = spin; hold = frame;
      }
      hinge.name = part; hinge.userData.pin = at; root.add(hold); rig[part] = hinge;
    }
    // What runs back and forth in a gun goes about with it.
    for (const n of ['barrel', 'tube', 'clip', 'wedge']) if (rig[n]) { rig[n].position.set(0, 0, 0); rig.gun.add(rig[n]); }
    if (name === 'howitzer') { rig.tube.add(rig.wedge); rig.top.add(rig.low, rig.high, rig.road); }
    if (name === 'flak') rig.top.add(rig.left, rig.right);
    // The body of a lorry rides on springs over its axles.
    // The cover hangs in few and wide facets, along which the low sun runs: what throws its shadow
    // lies a hand's breadth further in, so that no facet darkens the next.
    if (name === 'lorry') rig.tilt.traverse(o => { if (o.isMesh) { const m = o.customDepthMaterial = new T.MeshDepthMaterial({depthPacking: T.RGBADepthPacking, side: T.DoubleSide}); m.onBeforeCompile = sh => { sh.vertexShader = sh.vertexShader.replace('#include <begin_vertex>', '#include <begin_vertex>\ntransformed-=normalize(normal+vec3(0.,1e-4,0.))*.3;'); }; } });
    if (name === 'lorry') { const s = rig.sprung = new T.Group(); root.add(s); s.add(rig.body, rig.tilt, rig.gate); }
    root.userData.rig = rig;
    return root;
  }

  // A man: one skin, its bones laid side by side so that each is set by itself.
  function man(name, tint) {
    const {parts, paint, joints} = store[name], char = {value: 0}, warm = {value: .95}, {geometry, mat} = parts[0].rows[0];
    const mesh = new T.SkinnedMesh(geometry, paint(char, warm, {value: new T.Color(...tint)})[mat]), bones = joints.map(at => { const b = new T.Bone(); b.position.set(...at); mesh.add(b); return b; });
    mesh.updateMatrixWorld(true); mesh.bind(new T.Skeleton(bones)); mesh.castShadow = mesh.receiveShadow = true; mesh.frustumCulled = false; mesh.name = name;
    return {mesh, bones, joints, char, warm};
  }

  // The same thing in many places, one draw for each surface: [x, y, z, turn, size, lean].
  function strew(name, part, places) {
    const {parts, paint} = store[name], mats = paint({value: 0}), {rows} = parts.find(p => p.part === part), root = new T.Group();
    const m = new T.Matrix4(), q = new T.Quaternion(), e = new T.Euler(), at = new T.Vector3(), s = new T.Vector3();
    for (const {geometry, mat} of rows) {
      const mesh = new T.InstancedMesh(geometry, mats[mat], places.length);
      places.forEach(([x, y, z, turn = 0, size = 1, lean = 0], i) => mesh.setMatrixAt(i, m.compose(at.set(x, y, z), q.setFromEuler(e.set(lean, turn, 0, 'YXZ')), s.setScalar(size))));
      mesh.castShadow = mesh.receiveShadow = true; root.add(mesh);
    }
    root.name = name + ' ' + part;
    return root;
  }

  // A run of rail knocked out of line: its corners follow `way`, a curve one unit long.
  function bent(way, length = 4) {
    const root = make('rail'); root.remove(root.userData.rig.end);
    const p = new T.Vector3(), t = new T.Vector3(), up = new T.Vector3(0, 1, 0), side = new T.Vector3();
    root.userData.rig.run.traverse(o => {
      if (!o.isMesh) return;
      const g = o.geometry = o.geometry.clone(), a = g.attributes.position, n = g.attributes.normal, turned = new Float32Array(a.count * 3), d = new T.Vector3(), over = new T.Vector3();
      for (let i = 0; i < a.count; i++) {
        const u = Math.min(1, Math.max(0, a.getX(i) / length));
        way.getPoint(u, p); way.getTangent(u, t); side.crossVectors(t, up).normalize();
        over.crossVectors(side, t);
        p.addScaledVector(side, a.getZ(i)); a.setXYZ(i, p.x, p.y + a.getY(i), p.z);
        d.set(0, 0, 0).addScaledVector(t, n.getX(i)).addScaledVector(over, n.getY(i)).addScaledVector(side, n.getZ(i)).normalize().toArray(turned, i * 3);
      }
      g.setAttribute('normal', new T.BufferAttribute(turned, 3));
    });
    return root;
  }
  return {make, man, strew, bent, thermal, burn, sunned, patina, names: Object.keys(store)};
};
