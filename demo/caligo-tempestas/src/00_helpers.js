// High-Detail Procedural Modeling Primitives & PBR Textures for Caligo Tempestas.
// 100% original geometry built exclusively via M.ProfileLoft / M.MeshBuilder / M.SkinningBuilder.
// Zero DOM dependency in geometry builders (Canvas textures only created in browser).

function makeRng(seed) {
  let s = (seed >>> 0) || 1337;
  return function () {
    s = (Math.imul(1664525, s) + 1013904223) >>> 0;
    return s / 4294967296;
  };
}

// Custom 2D profiles for ProfileLoft (normalized [-1, 1] in XZ).
function rectProfile(chamfer) {
  const c = chamfer == null ? 0.14 : chamfer;
  return function (a) {
    const cx = Math.cos(a);
    const sz = Math.sin(a);
    const m = Math.max(Math.abs(cx), Math.abs(sz), 1e-4);
    let x = cx / m;
    let z = sz / m;
    if (c > 0) {
      const s = Math.abs(x) + Math.abs(z);
      const lim = 2 - c;
      if (s > lim) {
        const k = lim / s;
        x *= k;
        z *= k;
      }
    }
    return [x, z];
  };
}

// Lugged tire profile (gear-like tread ribs around circumference)
function luggedTireProfile(lugCount, depth) {
  const n = lugCount || 16;
  const d = depth || 0.045;
  return function (a) {
    const wave = Math.sin(a * n) > 0 ? 1.0 : (1.0 - d);
    return [Math.cos(a) * wave, Math.sin(a) * wave];
  };
}

// Chamfered box along Y with crisp multi-ring bevels
function loftBox(M, w, h, d, opts) {
  const o = opts || {};
  const ch = o.chamfer != null ? o.chamfer : 0.12;
  const bevel = o.bevel != null ? o.bevel : Math.min(h * 0.12, 0.035);
  const hw = w * 0.5;
  const hd = d * 0.5;
  const y0 = o.baseZero ? 0 : -h * 0.5;
  const y1 = y0 + h;
  const topScale = o.topScale != null ? o.topScale : 1.0;
  const botScale = o.botScale != null ? o.botScale : 1.0;
  const topShiftZ = o.topShiftZ || 0;
  const topShiftX = o.topShiftX || 0;
  const segs = Math.max(16, o.segments || 32);
  const prof = rectProfile(ch);
  const b    = Math.min(bevel, h * 0.28, w * .12, d * .12);
  const rings = [];
  for (const end of [0,1]) {
    for (let j=0; j<=3; j++) {
      const a = (end ? j : 3-j)*Math.PI/6;
      const r = b*(1-Math.cos(a));
      const y = end ? y1-b+b*Math.sin(a) : y0+b-b*Math.sin(a);
      const k = end ? topScale : botScale;
      rings.push({center:[end*topShiftX,y,end*topShiftZ], radii:[hw*k-r,hd*k-r]});
    }
  }
  return M.ProfileLoft(rings, { segments: segs, caps: [true, true], profile: prof });
}

// Cylinder / tapered tube along Y
function loftCyl(M, rBot, rTop, h, segs, opts) {
  const o = opts || {};
  const y0 = o.baseZero ? 0 : -h * 0.5;
  const y1 = y0 + h;
  const rb = Math.max(0.006, rBot);
  const rt = Math.max(0.006, rTop);
  const lip = Math.min(rb*.11,rt*.11,h*.17);
  const rings = [[y0,rb-lip],[y0+lip*.3,rb-lip*.3],[y0+lip,rb],
    [y1-lip,rt],[y1-lip*.3,rt-lip*.3],[y1,rt-lip]];
  return M.ProfileLoft(rings.map(([y,r])=>({center:[0,y,0],radii:[r,r]})),
    {segments:Math.max(20,segs || 0)});
}

// Hydraulic actuator piston spanning between two local points (pA -> pB)
function makeHydraulicPiston(T, M, pA, pB, rCyl, cylMat, rodMat, name) {
  const g = new T.Group();
  g.name = name || 'piston';
  const a = new T.Vector3(...pA);
  const b = new T.Vector3(...pB);
  const diff = b.clone().sub(a);
  const len = Math.max(0.06, diff.length());
  const mid = a.clone().add(b).multiplyScalar(0.5);

  const outerLen = len * 0.58;
  const rodLen = len * 0.56;
  const cyl = new T.Mesh(loftCyl(M, rCyl, rCyl * 0.96, outerLen, 10, { baseZero: true }), cylMat);
  cyl.position.y = -len * 0.5;
  cyl.name = (name || 'piston') + '_cyl';
  g.add(cyl);

  const collar = new T.Mesh(loftCyl(M, rCyl * 1.24, rCyl * 1.24, outerLen * 0.16, 10), cylMat);
  collar.position.y = -len * 0.5 + outerLen;
  collar.name = (name || 'piston') + '_collar';
  g.add(collar);

  const rod = new T.Mesh(loftCyl(M, rCyl * 0.54, rCyl * 0.54, rodLen, 10, { baseZero: true }), rodMat);
  rod.position.y = len * 0.5 - rodLen;
  rod.name = (name || 'piston') + '_rod';
  g.add(rod);

  g.position.copy(mid);
  g.quaternion.setFromUnitVectors(new T.Vector3(0, 1, 0), diff.normalize());
  return g;
}

// High-Detail Military Off-Road Wheel: lugged tread, recessed armored dish rim, central hubcap & 6 lug bolts
function makeWheelMesh(T, M, radius, width, tireMat, rimMat, boltMat, name) {
  const g = new T.Group();
  g.name = name || 'wheel';
  const hw = width * 0.5;
  const tireGeo = M.ProfileLoft([
    { center: [0, -hw, 0],        radii: [radius * 0.68, radius * 0.68] },
    { center: [0, -hw * 0.88, 0], radii: [radius * 0.93, radius * 0.93] },
    { center: [0, -hw * 0.72, 0], radii: [radius * 1.00, radius * 1.00] },
    { center: [0,  hw * 0.72, 0], radii: [radius * 1.00, radius * 1.00] },
    { center: [0,  hw * 0.88, 0], radii: [radius * 0.93, radius * 0.93] },
    { center: [0,  hw, 0],        radii: [radius * 0.68, radius * 0.68] }
  ], { segments: 120, caps: [true, true], profile: luggedTireProfile(30, 0.055) });
  const tire = new T.Mesh(tireGeo, tireMat);
  tire.rotation.z = Math.PI * 0.5;
  tire.name = (name || 'wheel') + '_tire';
  g.add(tire);

  const lugCount = name.startsWith('wheel_') ? 24 : 30;
  // Chevron shoulder blocks on both tread edges, rotating with the axle.
  for (const side of [-1,1]) {
    const blocks = new T.InstancedMesh(loftBox(M,width*.47,radius*.069,radius*.108,{chamfer:.32,segments:16}),tireMat,lugCount);
    blocks.name = 'tread_'+side;
    for (let j=0;j<lugCount;j++) {
      const a = (j+side*.14)*2*Math.PI/lugCount;
      const m = new T.Matrix4().makeRotationX(a);
      m.multiply(new T.Matrix4().makeTranslation(side*width*.233,radius*.969,0));
      m.multiply(new T.Matrix4().makeRotationY(side*.37));
      blocks.setMatrixAt(j,m);
    }
    g.add(blocks);
  }
  // Recessed armored rim + central hubcap
  const rimGeo = M.ProfileLoft([
    { center: [0, -hw * 1.02, 0], radii: [radius * 0.22, radius * 0.22] },
    { center: [0, -hw * 0.86, 0], radii: [radius * 0.54, radius * 0.54] },
    { center: [0,  hw * 0.86, 0], radii: [radius * 0.54, radius * 0.54] },
    { center: [0,  hw * 1.02, 0], radii: [radius * 0.22, radius * 0.22] }
  ], { segments: 48, caps: [true, true] });
  const rim = new T.Mesh(rimGeo, rimMat);
  rim.rotation.z = Math.PI * 0.5;
  rim.name = (name || 'wheel') + '_rim';
  g.add(rim);

  // 6 lug bolts on outer rim face
  const bMat = boltMat || rimMat;
  const studs = new T.InstancedMesh(loftCyl(M,radius*.055,radius*.055,width*1.04,12),bMat,6);
  studs.name = name+'_bolt_array';
  for (let b = 0; b < 6; b++) {
    const ang = b * Math.PI / 3;
    studs.setMatrixAt(b,new T.Matrix4().makeRotationZ(Math.PI/2)
      .setPosition(0,Math.cos(ang)*radius*.36,Math.sin(ang)*radius*.36));
  }
  g.add(studs);
  return g;
}

// High-Detail Tracked Suspension Pod: contoured armored track belt, dual-rimmed roadwheels,
// elevated front drive sprocket, rear tension idler, and upper return rollers.
function makeTrackPod(T, M, length, height, width, trackMat, wheelMat, hubMat, name) {
  const g = new T.Group();
  g.name = name || 'track_pod';
  const hl = length * 0.5;
  const hh = height * 0.5;
  const hw = width * 0.5;

  // The two runs share a closed pitch line. Adjacent shoes use the same
  // interpolated pin, including across the idler and the return run.
  const span   = hl-hh;
  const radius = height*.47;
  const path   = 4*span+2*Math.PI*radius;
  const links  = Math.round((4*span+Math.PI*height)/(height*.21));
  const pitch  = path/links;
  const shoe   = M.ProfileLoft([[-.031,.93],[-.026,.985],[-.016,1],[.008,1],
    [.014,.96],[.018,.64],[.03,.61]].map(([y,k])=>({
      center:[0,y*height,0],radii:[width*(k>.9?.52:.494),pitch*k*.505]
    })),{segments:16,profile:rectProfile(.09)});
  const shoes = new T.InstancedMesh(shoe,trackMat,links);
  shoes.name = 'track_shoes';
  g.add(shoes);
  const pins = [];
  if(length>7) for(const side of [-1,1]){
    const mesh = new T.InstancedMesh(loftCyl(M,.057,.046,.064,16),hubMat,links);
    mesh.name = 'track_pins_'+side;
    pins.push({mesh,offset:new T.Matrix4().makeRotationZ(Math.PI/2).setPosition(side*width*.52,-.018,0)});
    g.add(mesh);
  }
  const count  = Math.max(5,Math.round(length/(height*.92)));
  const r      = Math.min(height*.346,.965*(span-height*.46)/count);
  const limitZ = span-height*.454-r;
  const wheels = [], ends = [], rollers = [];
  const armGeo = M.ProfileLoft([[-.5,.068],[-.465,.089],[-.34,.081],[.23,.057],[.42,.076],[.5,.064]]
    .map(([y,k])=>({center:[0,y,0],radii:[width*.11,k*height]})),{segments:12});
  const arms = new T.InstancedMesh(armGeo,hubMat,count);
  arms.name = 'torsion_links';
  g.add(arms);
  for(let i=0;i<count;i++){
    const z = (i/(count-1)-.5)*2*limitZ;
    const wheel = new T.Mesh(loftCyl(M,r,r,width*.88,20),wheelMat);
    const hub   = new T.Mesh(loftCyl(M,r*.57,r*.47,width*1.09,20),hubMat);
    wheel.name = name+'_rw_'+i;
    hub.name   = name+'_hub_'+i;
    wheel.rotation.z = hub.rotation.z = Math.PI/2;
    wheels.push({wheel,hub,z});
    g.add(wheel,hub);
  }
  for(const sign of [-1,1]){
    const rim = new T.Mesh(M.ProfileLoft([[-.54,.31],[-.48,.36],[-.43,.36],[-.4,.431],
      [.4,.431],[.43,.36],[.48,.36],[.54,.31]].map(([x,k])=>({
        center:[0,x*width,0],radii:[height*k,height*k]
      })),{segments:32,profile:a=>{
        const tooth=sign>0 ? 1+.024*Math.cos(16*a) : 1;
        return [tooth*Math.cos(a),tooth*Math.sin(a)];
      }}),hubMat);
    rim.rotation.z = Math.PI/2;
    rim.position.z = sign*span;
    rim.name = name+(sign>0?'_sprocket':'_idler');
    ends.push(rim);
    g.add(rim);
  }
  for(let i=-1;i<=1;i++){
    const roller = new T.Mesh(loftCyl(M,height*.126,height*.126,width*.87,20),hubMat);
    roller.rotation.z = Math.PI/2;
    roller.position.set(0,height*.313,i*span*.58);
    roller.name = name+'_ret_'+(i+1);
    rollers.push(roller);
    g.add(roller);
  }
  const m = new T.Matrix4(), pin = new T.Matrix4();
  const nodes = Array.from({length:links*3+1},()=>new T.Vector3());
  const arc   = new Float64Array(nodes.length);
  const pivots = Array.from({length:links+1},()=>new T.Vector3());
  g.userData.runningGear = {wheels,pivots,pitch,wheelRadius:r};
  g.userData.advance = (distance,ground=()=>0)=>{
    const limit = h=>Math.min(.147*height,Math.max(-.147*height,h));
    const offset = z=>limit(ground(z))*Math.min(1,Math.max(0,(span-Math.abs(z))/(span-limitZ)));
    for(const [i,{wheel,hub,z}] of wheels.entries()){
      const dy = offset(z);
      const y  = -.439*height+r+dy;
      wheel.position.set(0,y,z);
      hub.position.copy(wheel.position);
      wheel.rotation.x = hub.rotation.x = distance/r;
      const rise = .132*height-y, run = height*.29;
      m.makeRotationX(Math.atan2(run,rise)).scale(new T.Vector3(1,Math.hypot(rise,run),1));
      m.setPosition(-Math.sign(g.position.x||1)*width*.42,y+rise/2,z+run/2);
      arms.setMatrixAt(i,m);
    }
    arms.instanceMatrix.needsUpdate = true;
    for(const rim of ends) rim.rotation.x = distance/radius;
    for(const roller of rollers) roller.rotation.x = distance/(height*.126);
    for(let j=0;j<nodes.length;j++){
      // Wrap the final vertex to pin zero, not the beginning of the lower run.
      const u = j===nodes.length-1 ? 0 : path*j/(nodes.length-1);
      const l = u%(path/2);
      const a = Math.max(0,l-2*span)/radius, k = u<path/2?1:-1;
      const z = k*(Math.min(span,l-span)+radius*Math.sin(a));
      const y = k*radius*Math.cos(a)+(k<0 && a===0?offset(z):0);
      nodes[j].set(0,y,z);
      if(j) arc[j]=arc[j-1]+nodes[j].distanceTo(nodes[j-1]);
    }
    const total = arc[arc.length-1];
    for(let i=0;i<links;i++){
      const d = (((i+distance/pitch)%links+links)%links)*total/links;
      let lo=0,hi=arc.length-1;
      while(hi-lo>1){
        const mid=(hi+lo)>>1;
        if(arc[mid]<d) lo=mid; else hi=mid;
      }
      pivots[i].lerpVectors(nodes[lo],nodes[hi],(d-arc[lo])/(arc[hi]-arc[lo]));
    }
    pivots[links].copy(pivots[0]);
    for(let j=0;j<links;j++){
      const a=pivots[j], b=pivots[j+1];
      m.makeRotationX(Math.atan2(a.y-b.y,b.z-a.z));
      m.elements[9]*=a.distanceTo(b)/pitch;
      m.elements[10]*=a.distanceTo(b)/pitch;
      m.setPosition(0,(a.y+b.y)/2,(a.z+b.z)/2);
      shoes.setMatrixAt(j,m);
      m.setPosition(a);
      for(const p of pins) p.mesh.setMatrixAt(j,pin.multiplyMatrices(m,p.offset));
    }
    shoes.instanceMatrix.needsUpdate = true;
    for(const p of pins) p.mesh.instanceMatrix.needsUpdate = true;
  };
  g.userData.advance(0);
  return g;
}

// Procedural Canvas Texture Cache (Browser only; returns null in Node)
const TEX_CACHE = {};
function makeProceduralTexture(T, key, drawFn, size) {
  if (typeof document === 'undefined') return null;
  if (TEX_CACHE[key]) return TEX_CACHE[key];
  const s = size || 512;
  const c = document.createElement('canvas');
  c.width = s;
  c.height = s;
  const ctx = c.getContext('2d');
  drawFn(ctx, s);
  const tex = new T.CanvasTexture(c);
  tex.colorSpace = T.SRGBColorSpace;
  tex.wrapS = T.RepeatWrapping;
  tex.wrapT = T.RepeatWrapping;
  TEX_CACHE[key] = tex;
  return tex;
}

function getMaterials(T, M) {
  if (TEX_CACHE.materials) return TEX_CACHE.materials;
  function makeStencilMat(code, baseHex) {
    const tex = makeProceduralTexture(T, 'stencil_' + code, (ctx, s) => {
      ctx.fillStyle = baseHex || '#3b4e35';
      ctx.fillRect(0, 0, s, s);
      const rng = makeRng(code.charCodeAt(0) * 97 + code.length * 13);
      for (let i = 0; i < 70; i++) {
        ctx.fillStyle = `rgba(216,228,238,${0.08 + rng() * 0.15})`;
        ctx.beginPath();
        ctx.ellipse(rng() * s, rng() * s, 8 + rng() * 24, 5 + rng() * 14, rng() * 3, 0, Math.PI * 2);
        ctx.fill();
      }
      ctx.fillStyle = 'rgba(240,245,248,0.92)';
      ctx.scale(1,2.16);
      ctx.font = 'bold 87px monospace';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText(code, s * 0.5, s * 0.23);
      for (let i=0;i<480;i++) {
        ctx.fillStyle = rng()<.65 ? "#405044" : "#a8afa8";
        ctx.fillRect(rng()*s,rng()*120,1+rng()*3,rng()*2);
      }
    }, 256);
    const opts = { color: 0xffffff, roughness: 0.76, metalness: 0.18 };
    if (tex) opts.map = tex;
    return M.MaterialBuilder(opts);
  }

  const surfaces = {
    mechArmor: M.MaterialBuilder({color:0x636964, roughness:.74, metalness:.2}),
    mechDark: M.MaterialBuilder({ color: 0x48525c, roughness: 0.52, metalness: 0.54 }),
    mechJoint: M.MaterialBuilder({ color: 0x2e353d, roughness: 0.42, metalness: 0.74 }),
    chromeRod: M.MaterialBuilder({ color: 0xcbd5df, roughness: 0.18, metalness: 0.92 }),
    mechSnow: M.MaterialBuilder({ color: 0xe6eff8, roughness: 0.88, metalness: 0.04 }),
    smokedGlass: M.MaterialBuilder({color:0x193349,emissive:0x102944,emissiveIntensity:.31,metalness:.52,roughness:.22}),
    opticLens: M.MaterialBuilder({ color: 0x162838, emissive: 0x1c6084, emissiveIntensity: 0.55, roughness: 0.10, metalness: 0.88 }),
    enamel: M.MaterialBuilder({color:0x314737,roughness:.77,metalness:.12}),
    skirt: M.MaterialBuilder({color:0x3b493c,roughness:.86}),
    windward: M.MaterialBuilder({color:0x455144,roughness:.84}),
    quilt: M.MaterialBuilder({color:0x62615b,roughness:.97}),
    winterCamo: M.MaterialBuilder({color:0x374635, roughness:.84}),
    oliveArmor: M.MaterialBuilder({ color: 0x4b5c44, roughness: 0.72, metalness: 0.26 }),
    darkMetal: M.MaterialBuilder({ color: 0x2d3339, roughness: 0.46, metalness: 0.68 }),
    gunmetal: M.MaterialBuilder({ color: 0x22272c, roughness: 0.38, metalness: 0.82 }),
    rubber: M.MaterialBuilder({ color: 0x24272b, roughness: 0.92, metalness: 0.06 }),
    rim: M.MaterialBuilder({ color: 0x566258, roughness: 0.62, metalness: 0.44 }),
    windshield: M.MaterialBuilder({ color: 0x17242e, roughness: 0.12, metalness: 0.86 }),
    crateWood: M.MaterialBuilder({ color: 0x625a44, roughness: 0.88, metalness: 0.08 }),
    hazardYellow: M.MaterialBuilder({ color: 0xc29c38, roughness: 0.62, metalness: 0.22 }),
    tailRed: M.MaterialBuilder({ color: 0xa4241a, emissive: 0x701208, emissiveIntensity: 0.55, roughness: 0.28 }),
    searchlightBulb: M.MaterialBuilder({ color: 0xfff8e2, emissive: 0xffeed0, emissiveIntensity: 2.5, roughness: 0.08 }),
    coatGrey: M.MaterialBuilder({ color: 0x7e8884, roughness: 0.90, metalness: 0.04 }),
    gearDark: M.MaterialBuilder({ color: 0x383e3b, roughness: 0.84, metalness: 0.14 }),
    parka: M.MaterialBuilder({ color: 0x5c5545, roughness: .95 }),
    canvas: M.MaterialBuilder({ color: 0x4a473b, roughness: .95 }),
    webbing: M.MaterialBuilder({ color: 0x2e2d27, roughness: .9 }),
    skinCold: M.MaterialBuilder({ color: 0x9c867a, roughness: 0.82, metalness: 0.02 }),
    basalt: M.MaterialBuilder({color:0x343945, roughness:.84}),
    poleWhite: M.MaterialBuilder({ color: 0xe2eaf2, roughness: 0.72, metalness: 0.05 }),
    poleBlack: M.MaterialBuilder({ color: 0x1e242b, roughness: 0.72, metalness: 0.10 }),
    stencilV218: makeStencilMat('V218', '#394737'),
    stencilV214: makeStencilMat('V214', '#3b4e35'),
    stencilBDEV: makeStencilMat('BDEV', '#3c4f36'),
    stencilV412: makeStencilMat('V412', '#3a4a36')
  };
  surfaces.bore = M.MaterialBuilder({color:0x464e50,roughness:.84,metalness:.22});
  surfaces.bore.vertexColors = true;
  surfaces.screeSnow = M.MaterialBuilder({color:0xb1bac9,roughness:.99});
  REGISTRY.frost(T,surfaces);
  TEX_CACHE.materials = surfaces;
  return surfaces;
}

// High-precision algorithms ported from dune-last-stand/src/00-core.js:
// 1. spow + superLoft (high-density superellipse multi-ring loft)
// 2. annularTube (watertight hollow annular muzzle / exhaust / ATGM tube)
// 3. pressing (double-sided stamped curved armor sheet with real thickness)
// 4. makeDataTex (zero-DOM procedural PBR ORM DataTexture)
function spow(v, p) {
  return Math.sign(v) * Math.pow(Math.abs(v), p);
}

function superLoft(M, rows, opts) {
  const o = opts || {};
  const segs = Math.max(28, o.segs || 0);
  const p = o.p != null ? o.p : 0.90;
  const shape = o.shape || null;
  const caps = o.caps || [true, true];
  // Tailored quilting: rounded padding and compressed seams between panels.
  const controls = rows;
  rows = [];
  for (let j=1;j<controls.length;j++) {
    const a = controls[j-1], b = controls[j];
    for (let k=0;k<6;k++) {
      const t = k/6;
      const r = Array.from({length:Math.max(a.length,b.length)},(_,i)=>(a[i]||0)*(1-t)+(b[i]||0)*t);
      const puff = 1+.06*Math.sin(t*Math.PI);
      r[1]*=puff; r[2]*=puff;
      rows.push(r);
    }
  }
  rows.push(controls.at(-1));
  const nRows = rows.length;
  const rings = rows.map(([y, rx, rz, zOff = 0, xOff = 0, rotX = 0, rotY = 0, rotZ = 0]) => ({
    center: [xOff, y, zOff],
    radii: [Math.max(0.004, rx), Math.max(0.004, rz)],
    rotation: [rotX, rotY, rotZ]
  }));
  return M.ProfileLoft(rings, {
    segments: segs,
    caps,
    profile: (a, i) => {
      const x = spow(Math.cos(a), p);
      const z = spow(Math.sin(a), p);
      const t = nRows > 1 ? i / (nRows - 1) : 0;
      const fold = 1+.023*Math.sin(7*a+4*t)+.018*Math.cos(3*a-27*t);
      return shape ? shape(x,z,i,a,t) : [x*fold,z*fold];
    }
  });
}

function annularTube(M, opts) {
  const o = opts || {};
  const segs = Math.max(32, o.segs || 0);
  const ro = Math.max(0.006, o.rOuter || 0.12);
  const ri = Math.max(0.003, Math.min(ro - 0.003, o.rInner || ro * 0.65));
  const y0 = o.y0 != null ? o.y0 : 0;
  const y1 = o.y1 != null ? o.y1 : 0.3;
  const b = Math.min(o.bevel || 0, (y1 - y0) * 0.25, (ro - ri) * 0.35);
  const loop = b > 0 ? [
    [ri + b, y0], [ro - b, y0], [ro, y0 + b], [ro, y1 - b],
    [ro - b, y1], [ri + b, y1], [ri, y1 - b], [ri, y0 + b]
  ] : [[ri, y0], [ro, y0], [ro, y1], [ri, y1]];
  const Mpts = loop.length;
  const mb = new M.MeshBuilder();
  const ringCoords = loop.map(([r, y]) => {
    const pts = [];
    for (let j = 0; j < segs; j++) {
      const a = (j * 2 * Math.PI) / segs;
      pts.push([r * Math.cos(a), y, r * Math.sin(a)]);
    }
    return pts;
  });
  for (let i = 0; i <= Mpts; i++) {
    const pts = ringCoords[i % Mpts];
    for (let j = 0; j <= segs; j++) {
      const p = pts[j % segs];
      const k = mb.vertex(p[0], p[1], p[2], j / segs, i / Mpts);
      const prevRow = k - segs - 1;
      if (i > 0 && j > 0) mb.face(prevRow - 1, k - 1, prevRow).face(prevRow, k - 1, k);
    }
  }
  return mb.build();
}

function pressing(M, rows, offset) {
  const p00 = rows[0][0], p01 = rows[0][rows[0].length - 1], p10 = rows[rows.length - 1][0];
  const ux = p01[0] - p00[0], uy = p01[1] - p00[1], uz = p01[2] - p00[2];
  const vx = p10[0] - p00[0], vy = p10[1] - p00[1], vz = p10[2] - p00[2];
  const nx = vy * uz - vz * uy, ny = vz * ux - vx * uz, nz = vx * uy - vy * ux;
  const reverse = (nx * offset[0] + ny * offset[1] + nz * offset[2]) > 0;
  const b = new M.MeshBuilder();
  const inner = rows.map(row => row.map(pt => [pt[0] + offset[0], pt[1] + offset[1], pt[2] + offset[2]]));
  function patch(grid, flip) {
    const n = grid[0].length;
    grid.forEach((row, i) => row.forEach(([x, y, z], j) => {
      const k = b.vertex(x, y, z, j / (n - 1), i / (grid.length - 1));
      if (i && j) {
        if (flip !== reverse) b.face(k - n - 1, k, k - 1).face(k - n - 1, k - n, k);
        else b.face(k - n - 1, k - 1, k).face(k - n - 1, k, k - n);
      }
    }));
  }
  patch(rows, false);
  patch(inner, true);
  patch([rows[0], inner[0]], true);
  patch([rows[rows.length - 1], inner[inner.length - 1]], false);
  patch([rows.map(r => r[0]), inner.map(r => r[0])], false);
  patch([rows.map(r => r[r.length - 1]), inner.map(r => r[r.length - 1])], true);
  return b.build();
}

function makeCurvedShield(M, width, height, curveDepth, thickness, segU, segV) {
  const nu = segU || 8, nv = segV || 6;
  const rows = [];
  for (let i = 0; i <= nv; i++) {
    const v = i / nv;
    const y = (v - 0.5) * height;
    const row = [];
    for (let j = 0; j <= nu; j++) {
      const u = j / nu;
      const x = (u - 0.5) * width;
      const z = Math.cos((u - 0.5) * Math.PI) * curveDepth * (1 - 0.35 * Math.pow(v - 0.5, 2));
      row.push([x, y, z]);
    }
    rows.push(row);
  }
  return pressing(M, rows, [0, 0, -thickness]);
}

// Right-side-up stenciled armor plate with exact outward UVs (never mirrored on either hull side!)
function makeStencilPlate(T, M, lenZ, heightY, thickX, matStencil, name) {
  const m = new M.MeshBuilder();
  const hw = lenZ * 0.5, hh = heightY * 0.5, ht = thickX * 0.5;
  const addQuad = (p0, p1, p2, p3) => {
    const a = m.vertex(p0[0], p0[1], p0[2], 0, 0);
    const b = m.vertex(p1[0], p1[1], p1[2], 1, 0);
    const c = m.vertex(p2[0], p2[1], p2[2], 1, 1);
    const d = m.vertex(p3[0], p3[1], p3[2], 0, 1);
    m.face(a, b, c).face(a, c, d);
  };
  addQuad([ht,-hh,hw], [ht,-hh,-hw], [ht,hh,-hw], [ht,hh,hw]);
  addQuad([-ht,-hh,-hw], [-ht,-hh,hw], [-ht,hh,hw], [-ht,hh,-hw]);
  addQuad([-ht,-hh,hw], [ht,-hh,hw], [ht,hh,hw], [-ht,hh,hw]);
  addQuad([ht,-hh,-hw], [-ht,-hh,-hw], [-ht,hh,-hw], [ht,hh,-hw]);
  addQuad([-ht,hh,hw], [ht,hh,hw], [ht,hh,-hw], [-ht,hh,-hw]);
  addQuad([-ht,-hh,-hw], [ht,-hh,-hw], [ht,-hh,hw], [-ht,-hh,hw]);
  const mesh = new T.Mesh(m.build(), matStencil);
  mesh.name = name || 'stencil_plate';
  return mesh;
}

REGISTRY.helpers = {
  makeRng, rectProfile, luggedTireProfile, loftBox, loftCyl,
  superLoft, annularTube, pressing, makeCurvedShield,
  makeHydraulicPiston, makeWheelMesh, makeTrackPod, makeStencilPlate, getMaterials
};
