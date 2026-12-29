// Clothes laid over a body of the people engine (tools/bake-soldier.py): points,
// faces and how each point hangs on the bones. Every soldier shares them.
const SOLDIER_LAYERS = Object.freeze([
	['body', 'Base body'],
	['trousers', 'Trousers'],
	['parka', 'Parka & collar'],
	['boots', 'Boots'],
	['gloves', 'Gloves'],
	['face', 'Face covering & goggles'],
	['helmet', 'Helmet & optics'],
	['carrier', 'Carrier & pouches'],
	['belt', 'Belt & canteen'],
	['pads', 'Knee pads'],
	['pack', 'Pack & radio'],
	['rifle', 'Rifle prop'],
]);
REGISTRY.soldierLayers = SOLDIER_LAYERS;

const soldierGeometries = new Map();
const COVERED_BY = ['trousers', 'parka', 'boots', 'gloves', 'face', 'helmet'];
let coverage;

function maskSoldierBody(mesh, equipped) {
	const mask = COVERED_BY.reduce((bits, id, i) => bits | (equipped.has(id) ? 1 << i : 0), 0);
	const {geometry, userData} = mesh;
	if (mask === userData.coverageMask)
		return;

	const source = userData.bodyIndex;
	const visible = [];
	for (let i = 0; i < coverage.length; i++) {
		if (!(coverage[i] & mask))
			visible.push(source.getX(i*3), source.getX(i*3 + 1), source.getX(i*3 + 2));
	}
	geometry.setIndex(mask ? visible : source);
	userData.coverageMask = mask;
}
function soldierGeometry(T, part, bones, joints) {
	if (soldierGeometries.has(part))
		return soldierGeometries.get(part);

	const open = (data, Kind) => new Kind(Uint8Array.from(atob(data), c => c.charCodeAt(0)).buffer);
	const map  = bones.map(name => joints.findIndex(j => j.name === name));
	const geo  = new T.BufferGeometry();
	geo.setAttribute('position', new T.Float32BufferAttribute(Float32Array.from(open(part.at, Int16Array), v => v / 16000), 3));
	geo.setAttribute('skinIndex', new T.Uint16BufferAttribute(Uint16Array.from(open(part.bone, Uint8Array), i => map[i]), 4));
	geo.setAttribute('skinWeight', new T.Float32BufferAttribute(Float32Array.from(open(part.share, Uint8Array), v => v / 255), 4));
	geo.setIndex(new T.BufferAttribute(open(part.faces, Uint16Array), 1));
	if (part.normal)
		geo.setAttribute('normal', new T.BufferAttribute(open(part.normal, Int8Array), 3, true));
	else
		geo.computeVertexNormals();
	if (part.color)
		geo.setAttribute('color', new T.BufferAttribute(open(part.color, Uint8Array), 3, true));
	geo.computeBoundingSphere();
	soldierGeometries.set(part, geo);
	return geo;
}

function snowCloth(T, geo, phase) {
	if (geo.hasAttribute('color'))
		return;

	// Object-space mottling stays on the cloth when the skeleton bends.
	const p      = geo.attributes.position;
	const colors = new Uint8Array(p.count * 3);
	for (let i = 0; i < p.count; i++) {
		const x = p.getX(i), y = p.getY(i), z = p.getZ(i);
		const a = Math.sin(31*x + 17*y + phase + 1.5*Math.sin(24*z - 9*y));
		const b = Math.sin(23*z - 29*y - 17*x + phase + Math.sin(36*x + 14*z));
		const k = a + .86*b + .33*Math.sin(73*x + 61*y + 22*z);
		const v = 221 + 28*Math.tanh((k + .29)*2.1);
		colors.set([v - 5, v - 1, v], 3*i);
	}
	geo.setAttribute('color', new T.BufferAttribute(colors, 3, true));
}

REGISTRY.configureInfantry = function configureInfantry(root, equipped) {
	const parts = root.userData.soldierLayers;
	const active = new Set(equipped);
	if (!parts || [...active].some(id => !Object.hasOwn(parts, id) || !parts[id].length))
		throw new RangeError('Expected an infantry model and valid equipment layers');

	for (const [id, meshes] of Object.entries(parts)) {
		for (const mesh of meshes)
			mesh.visible = active.has(id);
	}
	const rig = root.userData.rig;
	rig.rifle.userData.equipped = active.has('rifle');
	rig.faceBacking.visible = active.has('face') && !active.has('body');
	if (active.has('body'))
		maskSoldierBody(parts.body[0], active);
};

// A pad laid on the front of the knee. It takes the shape of the cloth under it
// and hangs on the bones as that cloth does, so it stays on when the leg bends.
const PADS = new Map();
function kneePad(T, M, cloth, side) {
  if (PADS.has(side)) return PADS.get(side);
  const geo = panel(M,.127,.144,.052,24), at = geo.attributes.position, {position, skinIndex, skinWeight} = cloth.attributes;
  const front = [];
  for (let i = 0; i < position.count; i++) if (position.getX(i)*side > 0 && position.getZ(i) > .02 && Math.abs(position.getY(i)-.445) < .16) front.push(i);
  const bone = [], share = [];
  for (let i = 0; i < at.count; i++) {
    const x = side*.11+at.getX(i), y = .445+at.getY(i), hang = new Map(); let z = 0, all = 0;
    const near = front.map(k => [(position.getX(k)-x)**2+(position.getY(k)-y)**2, k]).sort((a, b) => a[0]-b[0]).slice(0, 10);
    for (const [d, k] of near) {
      const w = 1/(d+2e-4); all += w; z += w*position.getZ(k);
      for (let j = 0; j < 4; j++) { const b = skinIndex.getComponent(k, j); hang.set(b, (hang.get(b) || 0)+w*skinWeight.getComponent(k, j)); }
    }
    at.setXYZ(i, x, y, z/all+.008+.55*at.getZ(i));
    const most = [...hang].sort((a, b) => b[1]-a[1]).slice(0, 4), sum = most.reduce((t, m) => t+m[1], 0);
    for (let j = 0; j < 4; j++) { bone.push(most[j]?.[0] ?? 0); share.push((most[j]?.[1] ?? 0)/sum); }
  }
  geo.setAttribute('skinIndex', new T.Uint16BufferAttribute(bone, 4));
  geo.setAttribute('skinWeight', new T.Float32BufferAttribute(share, 4));
  geo.computeVertexNormals(); geo.computeBoundingSphere();
  PADS.set(side, geo);
  return geo;
}

// Winter infantry
// + Multi-Tiered Stratified Arctic Basalt Crag Formations w/ Snow Caps + Striped Arctic Road Marker Pole

REGISTRY.makeInfantry = function makeInfantry(T, M, greatcoat=false) {
  const { loftBox, loftCyl, superLoft, makeCurvedShield, getMaterials } = REGISTRY.helpers;
  const all = getMaterials(T, M);
  const mat = {...all, coatGrey:all.parka, quilt:all.canvas, gearDark:all.webbing};
  const root = new T.Group();
  root.name = 'winter_infantry';
  const layers = Object.fromEntries(SOLDIER_LAYERS.map(([name]) => [name, []]));
  root.userData.soldierLayers = layers;
  const layer = (name, part) => {
    layers[name].push(part);
    return part;
  };

  const joints = [
    { name: 'pelvis',    parent: -1, offset: [0, 0.88, 0] },      // 0
    { name: 'lumbar',    parent: 0,  offset: [0, 0.18, 0] },      // 1
    { name: 'chest',     parent: 1,  offset: [0, 0.18, 0] },      // 2
    { name: 'neck',      parent: 2,  offset: [0, 0.20, 0] },      // 3
    { name: 'head',      parent: 3,  offset: [0, 0.06, 0] },      // 4
    { name: 'clavicleL', parent: 2,  offset: [-0.08, 0.14, 0] },  // 5
    { name: 'upperArmL', parent: 5,  offset: [-0.14, -0.02, 0] }, // 6
    { name: 'forearmL',  parent: 6,  offset: [0, -0.28, 0] },     // 7
    { name: 'handL',     parent: 7,  offset: [0, -0.26, 0] },     // 8
    { name: 'clavicleR', parent: 2,  offset: [0.08, 0.14, 0] },   // 9
    { name: 'upperArmR', parent: 9,  offset: [0.14, -0.02, 0] },  // 10
    { name: 'forearmR',  parent: 10, offset: [0, -0.28, 0] },     // 11
    { name: 'handR',     parent: 11, offset: [0, -0.26, 0] },     // 12
    { name: 'thighL',    parent: 0,  offset: [-0.11, -0.02, 0] }, // 13
    { name: 'shinL',     parent: 13, offset: [0, -0.42, 0] },     // 14
    { name: 'footL',     parent: 14, offset: [0, -0.41, 0] },     // 15
    { name: 'thighR',    parent: 0,  offset: [0.11, -0.02, 0] },  // 16
    { name: 'shinR',     parent: 16, offset: [0, -0.42, 0] },     // 17
    { name: 'footR',     parent: 17, offset: [0, -0.41, 0] }      // 18
  ];

  const digits = [];
  for (const side of [-1,1]) {
    const tag = side<0?'L':'R';
    for (let d=0;d<5;d++) {
      let parent = side<0?8:12;
      for (let j=0;j<3;j++) {
        const name   = tag+'digit'+d+'_'+j;
        const offset = j ? [0,-.021,0] : [d ? 0 : -.039*side,d ? -.057 : -.016,(d-2.5)*.018];
        joints.push({name,parent,offset});
        digits.push({name,d,j,side});
        parent = joints.length-1;
      }
    }
    for (let j=0;j<3;j++) joints.push({name:tag+'sole'+j,parent:side<0?15:18,offset:[0,-.05,-.036+.09*j]});
  }

  const bones = joints.map(({name, parent, offset}) => {
    const bone = new T.Bone();
    bone.name = name;
    bone.position.fromArray(offset);
    return bone;
  });
  joints.forEach(({parent}, i) => (parent < 0 ? root : bones[parent]).add(bones[i]));
  root.updateMatrixWorld(true);
  const skeleton = new T.Skeleton(bones);
  function addSkin(name, part, bones, material, group) {
    const geo = soldierGeometry(T, part, bones, joints);
    const mesh = new T.SkinnedMesh(geo, material);
    mesh.name = 'soldier_' + name;
    root.add(layer(group, mesh));
    mesh.bind(skeleton);
    return mesh;
  }

  const clothes = REGISTRY.soldierData;
  for (const [name, material, group] of [
    ['parka', mat.coatGrey, 'parka'], ['belt', mat.gearDark, 'belt'],
    ['trousers', mat.quilt, 'trousers'], ['boots', mat.rubber, 'boots']
  ]) {
    const mesh = addSkin(name, clothes.parts[name], clothes.bones, material, group);
    if (name === 'parka' || name === 'trousers')
      snowCloth(T, mesh.geometry, name === 'parka' ? 0 : 2.3);
  }

  const B = {};
  for (const bone of bones) B[bone.name] = bone;
  const finger = M.ProfileLoft([[-.012,.005],[-.009,.009],[0,.010],[.009,.009],[.012,.006]]
    .map(([y,r])=>({center:[0,y,0],radii:[r,r*.94]})),{segments:12});
  for (const {name,d} of digits) {
    const pad = new T.Mesh(finger,mat.gearDark);
    pad.position.y = -.011;
    pad.scale.x = d===0?1.32:1;
    pad.name = 'mitten_'+name;
    B[name].add(layer('gloves', pad));
  }
  const pelvisBone = B.pelvis;
  const chestBone = B.chest;

  // Stamped tactical armor chest vest + back plate (pressing) + 3 Mag Pouches + Parka Collar
  const vest = new T.Mesh(makeCurvedShield(M, 0.42, 0.36, 0.08, 0.06, 8, 6), mat.gearDark);
  vest.position.set(0, -0.02, 0.14);
  vest.name = 'tactical_chest_rig';
  chestBone.add(layer('carrier', vest));

  const backPlate = new T.Mesh(makeCurvedShield(M, 0.38, 0.34, 0.06, 0.05, 8, 6), mat.gearDark);
  backPlate.rotation.y = Math.PI;
  backPlate.position.set(0, -0.02, -0.14);
  backPlate.name = 'tactical_back_plate';
  chestBone.add(layer('carrier', backPlate));

  const canteen = new T.Mesh(loftBox(M, 0.10, 0.16, 0.08, { chamfer: 0.22 }), mat.oliveArmor);
  canteen.position.set(-0.24, -0.02, -0.04);
  canteen.name = 'belt_canteen';
  pelvisBone.add(layer('belt', canteen));

  const pockets = [], tabs = [];
  for(const i of [-1,0,1]){
    const z = .226-.028*Math.abs(i);
    pockets.push([panel(M,.098,.155,.077,20),.104*i,-.061,z,0,.24*i]);
    tabs.push([panel(M,.091,.061,.03,14),.11*i,-.027,z+.032,0,.24*i],
      [panel(M,.029,.066,.021,12),.113*i,-.075,z+.041,0,.24*i]);
  }
  layer('carrier', fittings(T,M,chestBone,'bellows_pouches',mat.quilt,pockets));
  layer('carrier', fittings(T,M,chestBone,'retention_tabs',mat.gearDark,tabs));
  layer('carrier', fittings(T,M,chestBone,'harness',mat.rim,[-1,1].flatMap(side=>[
    [panel(M,.053,.374,.039,16),side*.156,.009,.154,0,0,side*.14],
    [panel(M,.069,.052,.032,16),side*.143,.082,.186,0,0,side*.14],
    [panel(M,.04,.393,.028,14),side*.105,.024,-.32]
  ])));

  const collar = new T.Mesh(superLoft(M,[
    [-.11,.142,.142,-.042],[-.054,.188,.174,-.029],[.013,.178,.169,-.028],
    [.07,.156,.145,-.058],[.099,.133,.117,-.079]
  ],{shape:(x,z,i,a,t)=>[x*(1+.039*Math.sin(6*a+t*4)),z*(1+.03*Math.cos(8*a-t*3))]}),mat.quilt);
  collar.scale.set(1.14,1.14,1.14);
  collar.rotation.x = .27;
  collar.name = 'parka_collar';
  B.neck.add(layer('parka', collar));

  // Head + Winter Helmet + Goggles (mounted on head bone)
  const head = new T.Mesh(superLoft(M, [
    [-0.02, 0.082, 0.082, 0], [0.06, 0.108, 0.118, 0.01], [0.16, 0.102, 0.112, 0], [0.22, 0.062, 0.068, 0]
  ], { segs: 16 }), mat.skinCold);
  head.name = 'head';
  B.head.add(layer('face', head));

  const helmet = new T.Mesh(M.ProfileLoft([
    [.087,.139,.156,.006],[.091,.149,.172,.008],[.105,.15,.173,.007],[.112,.143,.162,.003],
    [.144,.141,.15,-.008],[.16,.145,.152,-.01],[.174,.144,.152,-.01],[.184,.14,.146,-.012],
    [.221,.13,.136,-.017],[.249,.111,.121,-.021],[.267,.093,.104,-.023],
    [.282,.06,.074,-.024],[.29,.027,.033,-.021]
  ].map(([y,x,z,c])=>({center:[0,y,c],radii:[x,z]})),{
    segments:36,profile:(a,i)=>[spow(Math.cos(a),.93),spow(Math.sin(a),.91)*(1+.014*Math.sin(6*a+i*.4))]
  }),mat.quilt);
  helmet.name = 'winter_helmet';
  B.head.add(layer('helmet', helmet));
  snowCloth(T, helmet.geometry, 3.4);
  const kit = [[panel(M,.077,.059,.028,20),0,.198,.135,-.29],
    [panel(M,.046,.044,.038,16),0,.205,.15,-.29]];
  for(const sign of [-1,1]){
    kit.push([loftCyl(M,.06,.05,.055,22),sign*.137,.098,-.004,0,0,sign*Math.PI/2],
      [panel(M,.031,.041,.139,16),sign*.133,.173,-.012],
      [panel(M,.024,.133,.027,14),sign*.101,.042,.065,-.54,0,-sign*.37]);
  }
  // Two raised optical housings on the helmet mount, above the closed snow visor.
  for (const side of [-1, 1]) {
    kit.push([loftCyl(M,.022,.025,.067,12),side*.029,.239,.147,1.02],
      [loftCyl(M,.019,.028,.022,12),side*.029,.256,.178,1.02]);
  }
  layer('helmet', fittings(T,M,B.head,'headset_and_mount',mat.gearDark,kit));
  const goggles = new T.Mesh(M.ProfileLoft([
    [-.028,.068,.015],[-.023,.083,.017],[0,.092,.021],[.018,.088,.019],[.026,.077,.016]
  ].map(([y,x,z])=>({center:[0,y,0],radii:[x,z]})),{
    segments:32,profile:a=>[Math.cos(a),Math.sin(a)-1.34*Math.cos(a)**2]
  }), all.windshield);
  goggles.position.set(0,.122,.153);
  goggles.name = 'snow_goggles';
  B.head.add(layer('face', goggles));

  const mask = new T.Mesh(superLoft(M,[[-.033,.095,.095],[.008,.112,.123,.02],[.065,.11,.13,.018],[.107,.107,.119,.018]]),mat.gearDark);
  mask.name = 'balaclava';
  B.head.add(layer('face', mask));
  layer('face', fittings(T,M,B.head,'visor_rim',mat.rubber,[
    [makeCurvedShield(M,.195,.076,.046,.023,14,5),0,.122,.098]
  ]));
  // Rucksack + Bedroll on Back
  const pack = new T.Mesh(panel(M,.32,.44,.20,32), mat.gearDark);
  pack.position.set(0, 0.02, -0.22);
  pack.name = 'rucksack';
  chestBone.add(layer('pack', pack));
  for (const side of [-1,1]) {
    const pocket = new T.Mesh(loftBox(M,.105,.215,.16,{chamfer:.28}),mat.quilt);
    pocket.position.set(side*.183,.025,-.22);
    pocket.name = 'pack_pocket_'+side;
    chestBone.add(layer('pack', pocket));
  }
  const bedroll = new T.Mesh(loftCyl(M, 0.094, 0.094, 0.425, 18), mat.quilt);
  bedroll.rotation.z = Math.PI * 0.5;
  bedroll.position.set(0, 0.288, -0.265);
  bedroll.name = 'pack_bedroll';
  chestBone.add(layer('pack', bedroll));
  const radio = [[panel(M,.082,.195,.069,12),.143,.147,-.321],
    [loftCyl(M,.006,.005,.081,12),.145,.244,-.333],
    [loftCyl(M,.004,.002,.335,10),.162,.439,-.348,-.075,0,-.09]];
  for (const side of [-1, 1]) {
    radio.push([panel(M,.026,.32,.019,12),side*.093,.008,-.321],
      [panel(M,.035,.046,.025,12),side*.093,-.046,-.333]);
  }
  layer('pack', fittings(T,M,chestBone,'pack_radio_and_straps',mat.gearDark,radio));

  // Riders in the well of the hull carry the rifle a little lower.
  const lap = greatcoat ? new T.Group() : null;
  if (lap) { lap.name = 'seated_carry'; pelvisBone.add(lap); }

  // The clothes hang on the arms by their bones; only the gloves are hung here.
  function buildArm(side) {
    const tag = side < 0 ? 'L' : 'R';
    const shoulder = B['upperArm' + tag], elbow = B['forearm' + tag], hand = B['hand' + tag];
    const glove = new T.Mesh(panel(M,.085,.106,.095,24), mat.gearDark);
    glove.position.set(0, -0.02, 0.01);
    glove.name = 'glove_' + tag;
    hand.add(layer('gloves', glove));
    return { shoulder, elbow, hand };
  }

  const armL = buildArm(-1);
  const armR = buildArm(1);

  // Detailed 3D Assault Rifle attached to right forearm
  const rifle = new T.Group();
  rifle.name = 'assault_rifle';
  rifle.position.set(-0.04, -0.26, 0.18);
  root.add(layer('rifle', rifle));

  // Sculpt the butt, handguard, contoured receiver and sight on the same grip line.
  const along = rows=>M.ProfileLoft(rows.map(([z,w,h,y=0])=>({
    center:[0,z,-y],radii:[w,h]
  })),{segments:16,profile:rectProfile(.24)});
  const stock = along([[-.303,.024,.065,-.022],[-.29,.025,.069,-.019],[-.272,.021,.057,-.014],
    [-.246,.019,.046,-.005],[-.223,.02,.031,.008],[-.206,.019,.024,.012],[-.176,.018,.024,.012]]);
  const grip = along([[.087,.027,.036,.014],[.11,.032,.039,.014],[.129,.032,.039,.014],
    [.14,.028,.034,.014],[.274,.026,.032,.014],[.295,.029,.034,.014],[.307,.024,.029,.014]]);
  const shell = [[stock,0,0,0,Math.PI/2],[grip,0,0,0,Math.PI/2],
    [panel(M,.041,.119,.066,18),0,-.063,-.117,.29]];
  for(let i=0;i<4;i++) shell.push([panel(M,.061,.008,.017,10),0,.046,.167+i*.031]);
  shell.push([along([[.29,.022,.022,.016],[.31,.025,.025,.016],[.321,.023,.023,.016],
    [.33,.017,.017,.016],[.35,.016,.016,.016]]),0,0,0,Math.PI/2],
    [panel(M,.018,.01,.093,10),0,-.087,-.066],
    [panel(M,.014,.052,.013,10),0,-.063,-.029],
    [panel(M,.016,.02,.082,10),.029,.019,-.042],
    [panel(M,.014,.044,.032,12),-.026,.016,.087],
    [panel(M,.011,.044,.032,12),.026,.016,.087],
    [panel(M,.019,.035,.019,10),0,.054,.29]);
  fittings(T,M,rifle,'rifle_stock',mat.darkMetal,shell);
  const receiver = along([[-.218,.022,.024,.012],[-.19,.027,.04,.008],[-.159,.029,.044,.006],
    [-.091,.029,.043,.004],[-.068,.03,.054,-.005],[.06,.029,.052,-.006],[.105,.027,.042,.003],[.144,.023,.028,.015]]);
  fittings(T,M,rifle,'rifle_receiver',mat.gunmetal,[
    [receiver,0,0,0,Math.PI/2],[panel(M,.05,.02,.256,16),0,.052,-.04],
    [panel(M,.061,.023,.094,16),0,.067,-.035],[panel(M,.064,.026,.081,16),0,.013,-.012]
  ]);
  const optic = M.ProfileLoft([[-.085,.026],[-.078,.031],[-.048,.03],[-.044,.021],
    [.015,.021],[.052,.032],[.084,.032],[.09,.026]].map(([y,r])=>({center:[0,y,0],radii:[r,r]})),{segments:20});
  fittings(T,M,rifle,'rifle_optic',mat.darkMetal,[[optic,0,.092,-.035,Math.PI/2],
    [loftCyl(M,.016,.015,.026,16),0,.114,-.041]]);
  const barrel = new T.Mesh(openTube(T,M,.013,.011,.005,.198,18),mat.bore);
  barrel.rotation.x = Math.PI/2;
  barrel.position.set(0,.016,.293);
  barrel.name = 'rifle_barrel';
  rifle.add(barrel);
  const mag = new T.Mesh(M.ProfileLoft([[-.168,.022,.037,.062],[-.152,.023,.038,.057],
    [-.143,.019,.034,.053],[-.092,.019,.034,.035],[-.048,.019,.035,.023],[0,.022,.038,.017]]
    .map(([y,w,d,z])=>({center:[0,y,z],radii:[w,d]})),{segments:20,profile:rectProfile(.17)}),mat.mechDark);
  mag.position.y = -.019;
  mag.name = 'rifle_mag';
  rifle.add(mag);

  function buildLeg(side) {
    const tag = side < 0 ? 'L' : 'R';
    const hip = B['thigh' + tag], knee = B['shin' + tag], foot = B['foot' + tag];
    if (!greatcoat) {
      const cloth = root.getObjectByName('soldier_trousers');
      const kPad = new T.SkinnedMesh(kneePad(T, M, cloth.geometry, side), mat.gearDark);
      kPad.name = 'kneepad_' + tag;
      root.add(layer('pads', kPad));
      kPad.bind(skeleton);
    }
    return { hip, knee, foot };
  }

  const legL = buildLeg(-1);
  const legR = buildLeg(1);

  root.userData.rig = { rifle, faceBacking: head, lap, digits, pelvisBone, chestBone, bones: B, armL, armR, legL, legR };
  return root;
};

// Puts a moment of an engine clip on the skeleton: every turn is given as seen
// from the ground, so it is handed down the chain bone by bone.
function takeFrame(rig, a, b, f) {
  const seen = new Map(), Q = rig.pelvisBone.quaternion.constructor;
  for (const [name, from] of Object.entries(a.turn)) {
    const bone = rig.bones[name], q = new Q().fromArray(from).slerp(new Q().fromArray(b.turn[name]), f);
    let up = bone.parent;
    while (up && !seen.has(up) && up.isBone) up = up.parent;
    seen.set(bone, q);
    bone.quaternion.copy(q);
    if (seen.has(up)) bone.quaternion.premultiply(seen.get(up).clone().invert());
  }
  rig.pelvisBone.position.y = .92+.94*(a.y+(b.y-a.y)*f-1);
}

// Where a joint is, and a two-link reach, in the space of the man himself.
function limbs(root) {
  // Resolve both glove anchors in the skeleton's local space, even after mounting.
  const point = hand=>{
    const p = hand.position.clone();
    for (let b=hand.parent;b && b!==root;b=b.parent) {
      b.updateMatrix();
      p.applyMatrix4(b.matrix);
    }
    return p;
  };
  // Two-link IK, solved in root space. The pole defines the elbow/knee plane.
  const vec = (x,y,z)=>root.position.clone().set(x,y,z);
  function reach(first,second,end,target,pole) {
    const delta = target.sub(point(first));
    const a = second.position.length(), b = end.position.length();
    const d = Math.min(a+b-1e-5,Math.max(Math.abs(a-b)+1e-5,delta.length()));
    const u = delta.normalize();
    const x = (a*a-b*b+d*d)/(2*d);
    const v = pole.addScaledVector(u,-pole.dot(u)).normalize();
    const mid = v.multiplyScalar(Math.sqrt(Math.max(0,a*a-x*x))).addScaledVector(u,x);
    const inv = root.quaternion.clone().identity();
    for (let bone=first.parent;bone && bone!==root;bone=bone.parent) inv.premultiply(bone.quaternion);
    inv.invert();
    first.quaternion.setFromUnitVectors(vec(0,-1,0),mid.clone().normalize()).premultiply(inv);
    inv.premultiply(first.quaternion.clone().invert());
    second.quaternion.setFromUnitVectors(vec(0,-1,0),u.multiplyScalar(d).sub(mid).normalize()).premultiply(inv);
    end.quaternion.copy(inv).premultiply(second.quaternion.clone().invert());
  }
  return {point,vec,reach};
}

REGISTRY.poseInfantry = function poseInfantry(root, opts) {
  const o = opts || {};
  const rig = root.userData.rig;
  if (!rig) return;
  const mode = o.mode || 'aiming';
  const phase = o.phase || 0;
  const lean  = o.lean || 0;

  for (const b of Object.values(rig.bones)) b.rotation.set(0,0,0);
  for (const {name,d,j,side} of rig.digits) {
    rig.bones[name].rotation.z = -side*(d===0 ? .32 : j===0 ? .16 : .63);
  }
  if (mode === 'seated') {
    // Tank Desant rider sitting on IFV hull deck edge with legs dangling outside & rifle resting across lap
    rig.pelvisBone.position.y = 0.46;
    rig.chestBone.rotation.x = 0.08;
    rig.legL.hip.rotation.x = -1.48; rig.legL.knee.rotation.x = 1.50;
    rig.legR.hip.rotation.x = -1.44; rig.legR.knee.rotation.x = 1.46;
    rig.armR.shoulder.rotation.set(-0.35, -0.22, -0.15);
    rig.armR.elbow.rotation.set(-0.28, -0.35, 0.25);
    rig.armL.shoulder.rotation.set(-0.42, 0.32, 0.12);
    rig.armL.elbow.rotation.set(-0.55, 0.25, 0);
  } else if (mode === 'driving') {
    // Scout mini-tractor rider straddling saddle, leaning forward gripping handlebars
    rig.pelvisBone.position.y = 0.54;
    rig.chestBone.rotation.x = 0.26;
    rig.armR.shoulder.rotation.set(-.84,0,.04);
    rig.armR.elbow.rotation.set(-1.52,0,0);
    rig.armL.shoulder.rotation.set(-.84,0,-.04);
    rig.armL.elbow.rotation.set(-1.52,0,0);
  } else if (mode === 'turretCrouch') {
    // Infantry crouched low behind IFV turret bustle
    rig.pelvisBone.position.y = .475;
    rig.chestBone.rotation.x = .75;
    rig.legL.hip.rotation.x = -1.40; rig.legL.knee.rotation.x = 2.09;
    rig.legR.hip.rotation.x = -1.40; rig.legR.knee.rotation.x = 2.09;
    rig.armR.shoulder.rotation.set(-0.52, -0.18, -0.10);
    rig.armR.elbow.rotation.set(-0.45, -0.25, 0.15);
    rig.armL.shoulder.rotation.set(-0.60, 0.30, 0.10);
    rig.armL.elbow.rotation.set(-0.55, 0.20, 0);
  } else if (mode === 'running') {
    const clip = REGISTRY.motionData.run, n = clip.frames.length;
    const at = (((phase/(2*Math.PI))%1+1)%1)*n+clip.lands, k = Math.floor(at);
    takeFrame(rig,clip.frames[k%n],clip.frames[(k+1)%n],at-k);
  } else {
    rig.pelvisBone.position.y = 0.88;
    rig.chestBone.rotation.x = 0.08;
    rig.legL.hip.rotation.x = -0.18; rig.legL.knee.rotation.x = 0.22;
    rig.legR.hip.rotation.x = 0.15;  rig.legR.knee.rotation.x = 0.12;
    rig.armR.shoulder.rotation.set(-1.12, 0, -0.06);
    rig.armR.elbow.rotation.x = -0.65;
    rig.armL.shoulder.rotation.set(-1.18, 0.42, 0.10);
    rig.armL.elbow.rotation.x = -0.75;
  }
  const idle = o.idleTime==null ? null : idleMotion(o.idleTime,o.idleId||0,mode==='driving');
  const seated = mode==='seated';
  const drive  = mode==='driving';
  const bones  = rig.bones;
  if (rig.lap) rig.lap.visible = seated;
  if (mode!=='running') bones.lumbar.rotation.x = o.bend || 0;
  else if (o.bend) bones.lumbar.rotateX(o.bend);
  if(idle){
    const {breath,shift,glance,follow,dip} = idle;
    const watch = mode==='aiming';
    if(!seated && !drive){
      bones.lumbar.rotation.x+=.014*breath+.021*dip;
      bones.lumbar.rotation.z = (drive?.049:.032)*shift;
      bones.chest.rotation.y+= (watch?.043:.105)*follow;
      bones.chest.rotation.x+=.008*breath;
    }
    bones.neck.rotation.set(.041*dip,.103*glance,-.023*shift);
    bones.head.rotation.set(-.069+.102*dip-.024*breath,
      (o.look||0)+(drive?.82:.56)*glance+.056*shift,.04*shift-.044*glance);
    if(mode==='turretCrouch'){
      rig.armL.elbow.rotation.x+=.094*shift;
      rig.armR.elbow.rotation.x-=.071*breath;
    }
  }
  if (seated) {
    rig.legL.knee.rotation.x += lean;
    rig.legR.knee.rotation.x -= lean;
    rig.chestBone.rotation.x += .58*lean;
    rig.chestBone.rotation.y -= 1.08*lean;
    rig.legL.hip.rotation.z = -.105;
    rig.legR.hip.rotation.z = .095;
    rig.legL.knee.rotation.x -= .26;
    rig.legR.knee.rotation.x -= .28;
    const sway = o.sway || 0;
    rig.chestBone.rotation.z = .32*lean+.04*sway;
    rig.legL.hip.rotation.x += .041*sway;
    rig.legR.hip.rotation.x += .033*sway;
    rig.legL.knee.rotation.x += .064*sway+(rig.lap ? -.12 : .046);
    rig.legR.knee.rotation.x += .07*sway-(rig.lap ? .15 : .09);
    if (rig.lap) rig.lap.rotation.x = .031*sway;
  }
  for (const tag of ['L','R']) {
    const sign = tag==='L'?-1:1;
    bones['clavicle'+tag].rotation.z = sign*(drive ? .12 : seated ? -.07 : .06);
    if(!drive && mode!=='running') bones['foot'+tag].rotation.set(seated ? .48 : -.25*bones['shin'+tag].rotation.x,0,0);
    if(mode!=='running') bones[tag+'sole2'].rotation.x = 0;
  }
  const {point,vec,reach} = limbs(root);
  if(o.feet){
    rig.pelvisBone.position.y = o.height;
    for(const tag of ['L','R']){
      const {lx,ly,lz,yaw,roll} = o.feet[tag];
      const foot = bones['foot'+tag];
      reach(bones['thigh'+tag],bones['shin'+tag],foot,vec(lx,ly,lz),vec(0,0,1));
      foot.quaternion.multiply(root.quaternion.clone().setFromAxisAngle(vec(0,1,0),yaw));
      foot.rotateX(roll);
      bones[tag+'sole2'].rotation.x = -.18*roll;
    }
  }
  if(seated || mode==='running' || mode==='turretCrouch'){
    // Author the carry frame first. Local +Z is muzzle, +Y is the sight rail.
    // The butt stays by the right elbow, with the left palm under the fore-end.
    const gun  = rig.rifle;
    const jog  = mode==='running';
    const sway = jog ? Math.sin(phase)*(o.pace??1) : o.sway||0;
    const arm  = idle?.arm || 0;
    const y = jog ? rig.pelvisBone.position.y+.342 : rig.lap ? .735 : seated ? .743 : .872;
    gun.position.set(.014+.017*sway,y+.018*sway+.026*Math.abs(arm),jog?.312:.367);
    gun.rotation.set((jog?.31:.145)+.105*arm+.049*sway,
      (jog?-1.12:-1.045)+.049*sway+.053*arm,.026*sway,'YXZ');
    const socket = z=>vec(0,z<0?-.044:-.018,z).applyQuaternion(gun.quaternion).add(gun.position);
    reach(bones.upperArmR,bones.forearmR,bones.handR,socket(-.121),vec(.79+.28*Math.max(0,arm),-1,-.19));
    reach(bones.upperArmL,bones.forearmL,bones.handL,socket(.148),vec(-.73+.28*Math.min(0,arm),-1,-.32));
    bones.handR.quaternion.multiply(gun.quaternion);
    bones.handL.quaternion.multiply(gun.quaternion);
    bones.handL.rotateZ(-.82);
    gun.visible = gun.userData.equipped !== false;
    return;
  }
  if (drive) {
    for (const side of [-1,1]) {
      const tag = side<0?'L':'R';
      reach(bones['thigh'+tag],bones['shin'+tag],bones['foot'+tag],vec(.648*side,.211,.51),vec(side*.55,.8,.81));
      reach(bones['upperArm'+tag],bones['forearm'+tag],bones['hand'+tag],vec(.236*side,.94,.40),vec(side*.54,-1,0));
    }
  }
  // Seat the pad against the shoulder first. Both wrists follow the weapon.
  if (mode==='aiming') {
    const gun = rig.rifle;
    gun.rotation.set(.016,-.41,.045);
    gun.position.set(.052,1.401,.372);
    if(idle){
      gun.rotation.x+=.022*idle.breath+.062*Math.abs(idle.glance);
      gun.rotation.y+=.079*idle.follow;
      gun.position.x+=.018*idle.follow-.012*idle.shift;
      gun.position.y+=.009*idle.breath-.019*Math.abs(idle.glance);
      gun.position.z+=.014*idle.breath;
    }
    const socket = (x,y,z)=>vec(x,y,z).applyQuaternion(gun.quaternion).add(gun.position);
    reach(bones.upperArmR,bones.forearmR,bones.handR,socket(.019,-.035,-.119),vec(.64,-1,-.25));
    reach(bones.upperArmL,bones.forearmL,bones.handL,socket(-.012,-.013,.105),vec(-.09,-1,-.14));
    bones.handL.quaternion.multiply(root.quaternion.clone().setFromAxisAngle(vec(0,0,1),-.81));
    if(idle){
      bones.head.rotation.x+=.172-.098*Math.abs(idle.glance);
      bones.head.rotation.y-=.235;
      bones.head.rotation.z-=.088;
    } else bones.head.rotation.set(.103,-.235,-.088);
    gun.visible = gun.userData.equipped !== false;
    return;
  }
  const a = point(bones.handR), b = point(bones.handL);
  rig.rifle.visible = !drive && rig.rifle.userData.equipped !== false;
  rig.rifle.position.lerpVectors(a,b,.45);
  rig.rifle.quaternion.setFromUnitVectors(a.clone().set(0,0,1),b.sub(a).normalize());
};

// Environment Prop 1: Multi-Tiered Stratified Arctic Basalt Crag Formation with Snowdrift Cap
REGISTRY.makeBasaltRock = function makeBasaltRock(T, M, seed) {
  const { makeRng, getMaterials } = REGISTRY.helpers;
  const mat = getMaterials(T, M);
  const rng = makeRng(seed || 777);
  const g = new T.Group();
  g.name = 'basalt_crag_formation';

  function makeCragPiece(rx, rz, h, sOffset, segs) {
    const prof = function (a, ringIdx) {
      const n = 1 + 0.24 * Math.sin(a * 3 + sOffset) + 0.18 * Math.cos(a * 5 - ringIdx * .32) + 0.10 * Math.sin(a * 7 + sOffset * 0.5) + .042*Math.cos(a*13+ringIdx*.58+sOffset)+.022*Math.sin(a*23+sOffset);
      return [Math.cos(a) * n, Math.sin(a) * n];
    };
    const geo = armorLoft(M,[
      { center: [0, 0.00, 0],             radii: [rx, rz] },
      { center: [0.06, h * 0.18, -0.04],  radii: [rx * 0.98, rz * 0.96] },
      { center: [0.08, h * 0.36, -0.05],  radii: [rx * 0.88, rz * 0.86] },
      { center: [-0.06, h * 0.56, 0.06],  radii: [rx * 0.72, rz * 0.68] },
      { center: [0.04, h * 0.74, -0.04],  radii: [rx * 0.52, rz * 0.48] },
      { center: [-0.02, h * 0.88, 0.02],  radii: [rx * 0.32, rz * 0.28] },
      { center: [0.02, h, 0.00],          radii: [rx * 0.14, rz * 0.12] }
    ], { segments: segs || 14, caps: [true, true], profile: prof });
    // Warp the strata together; a single vertical offset per column keeps
    // the contour rings ordered and breaks the horizontal stacking.
    const vertices = geo.attributes.position;
    for(let i=0;i<vertices.count;i++) {
      const x = vertices.getX(i), y = vertices.getY(i), z = vertices.getZ(i);
      const cleft = .094*Math.sin(4.7*x+2.3*z+sOffset)+.061*Math.sin(8.9*z-3.2*x);
      vertices.setY(i,y+(cleft+.16*x-.085*z)*Math.sin(Math.PI*y/h));
    }
    geo.computeVertexNormals();
    return new T.Mesh(geo, mat.basalt);
  }

  const sc = 0.85 + rng() * 0.45;
  const hMain = 1.6 + rng() * 1.2;
  const main = makeCragPiece(1.65 * sc, 1.32 * sc, hMain, seed || 101, 24);
  main.name = 'crag_main';
  g.add(main);

  // Interlocking secondary basalt shelf boulders (high-density Tessera stone strata)
  const sub1 = makeCragPiece(1.05 * sc, 0.88 * sc, hMain * 0.62, (seed || 101) + 31, 20);
  sub1.position.set(1.05 * sc, 0, 0.45 * sc);
  sub1.rotation.y = 1.2;
  sub1.name = 'crag_sub_1';
  g.add(sub1);

  const sub2 = makeCragPiece(0.86 * sc, 0.72 * sc, hMain * 0.48, (seed || 101) + 73, 20);
  sub2.position.set(-0.98 * sc, 0, -0.42 * sc);
  sub2.rotation.y = -0.8;
  sub2.name = 'crag_sub_2';
  g.add(sub2);

  const sub3 = makeCragPiece(0.74 * sc, 0.64 * sc, hMain * 0.36, (seed || 101) + 113, 18);
  sub3.position.set(0.32 * sc, 0, -0.96 * sc);
  sub3.rotation.y = 0.5;
  sub3.name = 'crag_sub_3';
  g.add(sub3);

  // Sculpted snow cap resting on upper crag ridge
  const capGeo = armorLoft(M,[
    { center: [0, hMain * 0.64, 0], radii: [0.42 * sc, 0.36 * sc] },
    { center: [0, hMain * 0.77, 0], radii: [0.72 * sc, 0.57 * sc] },
    { center: [0, hMain * 0.84, 0], radii: [0.68 * sc, 0.54 * sc] },
    { center: [0, hMain * 0.96, 0], radii: [0.46 * sc, 0.38 * sc] },
    { center: [0, hMain * 1.06, 0], radii: [0.16 * sc, 0.14 * sc] }
  ], { segments: 20, caps: [true, true] });
  const cap = new T.Mesh(capGeo, mat.mechSnow);
  cap.name = 'crag_snow_cap';
  g.add(cap);
  // Wind-packed collar: shallow buried skirt and an asymmetric uphill crown.
  const skirt = M.ProfileLoft([[-.38,1],[-.19,1.08],[-.031,.97],[.022,.83],[.107,.63],[.171,.46],[.21,.24]]
    .map(([y,r])=>({center:[-.42*r,y,.09*r],radii:[2.89*r*sc,2.42*r*sc]})),
    {segments:40,profile:a=>{
      const k = 1+.063*Math.cos(3*a+seed)+.052*Math.sin(7*a);
      return [k*Math.cos(a),k*Math.sin(a)];
    }});
  const apron = new T.Mesh(skirt,mat.screeSnow);
  apron.name = 'lee_drift';
  g.add(apron);

  return g;
};

// Environment Prop 2: Arctic Roadside Snow-Depth Marker Pole w/ Mounting Collar & Reflector
REGISTRY.makeRoadMarkerPole = function makeRoadMarkerPole(T, M) {
  const { loftCyl, getMaterials } = REGISTRY.helpers;
  const mat = getMaterials(T, M);
  const g = new T.Group();
  g.name = 'road_marker_pole';
  function turn(name,material,rows,segments=16) {
    const rings = rows.map(([y,r])=>({center:[0,y,0],radii:[r,r]}));
    const part  = new T.Mesh(M.ProfileLoft(rings,{segments}),material);
    part.name = name;
    g.add(part);
  }
  turn('anchor_socket',mat.enamel,[[0,.123],[.12,.125],[.136,.113],[.146,.084],[.227,.081],[.24,.072],[.25,.061]]);
  turn('pole_white_lower',mat.poleWhite,[[.25,.06],[.267,.062],[.284,.055],[1.408,.05],[1.45,.054],[1.46,.056]]);
  turn('upper_ferrule',mat.poleBlack,[[1.46,.06],[1.472,.066],[1.51,.066],[1.524,.055],[1.898,.059],[1.91,.058]]);
  turn('pole_reflector',mat.tailRed,[[1.91,.058],[1.92,.062],[1.958,.062],[1.967,.058],[1.976,.062],[2.012,.062],[2.02,.057]]);
  turn('weather_cap',mat.poleBlack,[[2.02,.057],[2.03,.059],[2.044,.052],[2.152,.052],[2.163,.066],[2.185,.065],[2.202,.039],[2.208,.018]]);
  return g;
};

// Environment Structure 3: Concrete/Steel Arctic Valley Bridge & Culvert Crossing
REGISTRY.makeValleyBridge = function makeValleyBridge(T, M) {
  const { loftBox, loftCyl, getMaterials } = REGISTRY.helpers;
  const mat = getMaterials(T, M);
  const g = new T.Group();
  g.name = 'valley_bridge';

  // Concrete road deck spanning creek channel (X = along road 22m, Z = across road 17m)
  const deck = new T.Mesh(loftBox(M, 22.0, 0.65, 16.5, { chamfer: 0.06 }), mat.basalt);
  deck.position.set(0, 0.12, 0);
  deck.name = 'bridge_deck';
  g.add(deck);
  hardware(T,g,'expansion_joints',loftBox(M,.08,.047,15.52),mat.darkMetal,
    [-10.6,-5.3,0,5.3,10.6].map(x=>[x,.43,0]));

  // Side concrete jersey parapets + steel guardrails + bridge piers
  for (const side of [-1, 1]) {
    const sTag = side < 0 ? 'N' : 'S';
    const parapet = new T.Mesh(loftBox(M, 22.0, 1.05, 0.65, { chamfer: 0.10 }), mat.mechArmor);
    parapet.position.set(0, 0.88, side * 8.1);
    parapet.name = 'bridge_parapet_' + sTag;
    g.add(parapet);

    const rail = new T.Mesh(loftCyl(M, 0.055, 0.055, 22.0, 8), mat.darkMetal);
    rail.rotation.z = Math.PI * 0.5;
    rail.position.set(0, 1.56, side * 8.1);
    rail.name = 'bridge_rail_' + sTag;
    g.add(rail);

    for (let p = -3; p <= 3; p++) {
      const post = new T.Mesh(loftBox(M, 0.14, 0.52, 0.14, { chamfer: 0.1 }), mat.darkMetal);
      post.position.set(p * 3.3, 1.42, side * 8.1);
      post.name = `bridge_post_${sTag}_${p + 3}`;
      g.add(post);
    }
  }
  for (let i=-10;i<=10;i++) {
    for (const side of [-1,1]) {
      const block = new T.Mesh(loftBox(M,.975,.19,.82,{chamfer:.055}),mat.mechSnow);
      block.name = 'coping_'+side+'_'+i;
      block.position.set(i,1.39,side*8.1);
      g.add(block);
    }
  }
  // 2 Concrete abutment piers + 3 steel cross-girders under bridge deck
  for (const px of [-7.5, 7.5]) {
    const pier = new T.Mesh(loftBox(M, 2.2, 3.6, 15.8, { chamfer: 0.08 }), mat.basalt);
    pier.position.set(px, -1.8, 0);
    pier.name = px < 0 ? 'bridge_pier_W' : 'bridge_pier_E';
    g.add(pier);
  }
  for (const gz of [-5.2, 0, 5.2]) {
    const girder = new T.Mesh(loftBox(M, 21.6, 0.48, 0.42, { chamfer: 0.08 }), mat.darkMetal);
    girder.position.set(0, -0.44, gz);
    girder.name = 'bridge_girder_' + Math.round(gz + 6);
    g.add(girder);
  }
  return g;
};

// Environment Prop 4: Scatter Anti-Tank Mine Disc
REGISTRY.makeScatterMine = function makeScatterMine(T, M) {
  const { loftCyl, getMaterials } = REGISTRY.helpers;
  const mat = getMaterials(T, M);
  const g = new T.Group();
  g.name = 'scatter_mine';
  const body = new T.Mesh(loftCyl(M, 0.34, 0.30, 0.12, 12, { baseZero: true }), mat.oliveArmor);
  body.name = 'mine_body';
  g.add(body);
  const cap = new T.Mesh(loftCyl(M, 0.14, 0.12, 0.06, 10, { baseZero: true }), mat.darkMetal);
  cap.position.y = 0.12;
  cap.name = 'mine_pressure_plate';
  g.add(cap);
  for (let i=0;i<6;i++) {
    const a = Math.PI*i/3;
    const pin = new T.Mesh(loftCyl(M,.026,.023,.03,12),mat.rim);
    pin.position.set(.23*Math.sin(a),.12,.23*Math.cos(a));
    pin.name = 'lid_fastener_'+i;
    g.add(pin);
  }
  return g;
};
