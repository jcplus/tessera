// High-Detail Heavy Supertank MBT with ERA Brick Arrays & Blinding Searchlight Gimbal
// Forward = +Z, Up = +Y, Units = meters.

REGISTRY.makeSupertank = function makeSupertank(T, M) {
  const { loftBox, loftCyl, annularTube, makeCurvedShield, makeTrackPod, rectProfile, getMaterials } = REGISTRY.helpers;
  const mat = getMaterials(T, M);
  const root = new T.Group();
  root.name = 'supertank_mbt';

  // 1. Wide Heavy Tracked Suspension Pods + Ballistic Side Skirts + Modular ERA Bricks
  for (const side of [-1, 1]) {
    const sTag = side < 0 ? 'L' : 'R';
    const pod = makeTrackPod(T, M, 7.8, 1.12, 0.82, mat.rubber, mat.rim, mat.darkMetal, 'mbt_track_' + sTag);
    pod.position.set(side * 1.58, 0.56, 0);
    root.add(pod);
    if(side===1) hardware(T,root,'suspension_rails',railSection(M,0.82*.31,1.12*.24,7.8*.805),mat.mechJoint,
      [-1,1].map(s=>[s*(1.58-0.82*.526),1.12*.65,pod.position.z,Math.PI/2]));

    const skirt = new T.Mesh(loftBox(M, 0.18, 0.72, 7.55, { chamfer: 0.10 }), mat.winterCamo);
    skirt.position.set(side * 2.02, 0.98, 0.04);
    skirt.name = 'mbt_skirt_' + sTag;
    root.add(skirt);

    // 5 Heavy Side ERA Applique Bricks along forward hull skirt
    for (let e = 0; e < 5; e++) {
      const era = new T.Mesh(loftBox(M, 0.12, 0.44, 0.82, { chamfer: 0.08 }), mat.oliveArmor);
      era.position.set(side * 2.14, 1.04, 2.85 - e * 0.92);
      era.name = `mbt_side_era_${sTag}_${e}`;
      root.add(era);
    }

    // Front armored mudguard & tow shackle
    const mudguard = new T.Mesh(loftBox(M, 0.84, 0.12, 0.92, { chamfer: 0.12 }), mat.darkMetal);
    mudguard.position.set(side * 1.58, 1.18, 3.68);
    mudguard.rotation.x = 0.28;
    mudguard.name = 'mbt_mudguard_' + sTag;
    root.add(mudguard);
  }

  // 2. Low-Slung Composite MBT Hull + Front Glacis ERA Array + Engine Deck Louvers
  const hullGeo = armorLoft(M,[
    { center: [0, 0.56,  0.00], radii: [1.38, 3.68] },
    { center: [0, 1.12,  0.16], radii: [1.86, 3.92] },
    { center: [0, 1.50, -0.34], radii: [1.72, 3.32] }
  ], { segments: 12, caps: [true, true], profile: rectProfile(0.18) });
  const hull = new T.Mesh(hullGeo, mat.winterCamo);
  hull.name = 'mbt_hull';
  root.add(hull);

  // Front glacis reactive armor bricks (6 bricks in 2 rows)
  for (let r = 0; r < 2; r++) {
    for (let c = -1; c <= 1; c++) {
      const brick = new T.Mesh(loftBox(M, 0.78, 0.18, 0.54, { chamfer: 0.08 }), mat.oliveArmor);
      brick.position.set(c * 0.84, 1.24 + r * 0.16, 3.12 - r * 0.58);
      brick.rotation.x = 0.28;
      brick.name = `mbt_glacis_era_${r}_${c + 1}`;
      root.add(brick);
    }
  }

  // Rear engine deck + 6 armored radiator louvers + twin rear fuel drums
  const engineDeck = new T.Mesh(loftBox(M, 2.52, 0.18, 1.72, { chamfer: 0.12 }), mat.darkMetal);
  engineDeck.position.set(0, 1.56, -2.28);
  engineDeck.name = 'mbt_engine_deck';
  root.add(engineDeck);
  const fins = [], bolts = [];
  for (const side of [-1,1]) {
    for (let i=0;i<22;i++) fins.push([side*.63,1.665,-3.03+i*.071,.42]);
    for (let i=0;i<5;i++) for (const offset of [-.32,.32]) for (const y of [.87,1.21])
      bolts.push([side*2.204,y,2.85-i*.92+offset,0,0,Math.PI/2]);
  }
  hardware(T,root,'radiator_fins',loftBox(M,1.12,.05,.069),mat.rim,fins);
  hardware(T,root,'era_retainers',loftCyl(M,.041,.034,.058),mat.rim,bolts);

  for (const side of [-1, 1]) {
    const drum = new T.Mesh(loftCyl(M, 0.28, 0.28, 0.96, 12), mat.oliveArmor);
    drum.rotation.z = Math.PI * 0.5;
    drum.position.set(side * 0.72, 1.32, -3.72);
    drum.name = side < 0 ? 'mbt_fuel_drum_L' : 'mbt_fuel_drum_R';
    root.add(drum);
  }

  // 3. Heavy Wedge-Cheek Composite Turret + Bustle Rack + Cupola + Smoke Banks
  const turret = new T.Group();
  turret.name = 'mbt_turret';
  turret.position.set(0, 1.54, 0.10);
  root.add(turret);

  const tHull = new T.Mesh(armorLoft(M,[
    { center: [0, 0.00, -0.15], radii: [1.48, 1.98] },
    { center: [0, 0.48, -0.04], radii: [1.56, 2.10] },
    { center: [0, 0.88, -0.22], radii: [1.26, 1.72] }
  ], { segments: 12, caps: [true, true], profile: rectProfile(0.28) }), mat.winterCamo);
  tHull.name = 'mbt_turret_hull';
  turret.add(tHull);
  snowLoad(T,M,turret,2.32,3.06,.115,0,.88,-.22,5,48);

  // Rear turret bustle storage cage
  const bustle = new T.Mesh(panel(M,2.15,.56,.82,38), mat.darkMetal);
  bustle.position.set(0, 0.52, -2.26);
  bustle.name = 'mbt_turret_bustle';
  turret.add(bustle);
  snowLoad(T,M,turret,1.43,.56,.086,0,.80,-2.26,4);

  // Composite cheek ERA blocks + 3+3 Smoke Discharger Banks
  for (const side of [-1, 1]) {
    const sTag = side < 0 ? 'L' : 'R';
    // Stamped curved composite cheek armor shield (pressing algorithm)
    const cheek = new T.Mesh(makeCurvedShield(M, 1.54, 0.62, 0.16, 0.08, 8, 6), mat.oliveArmor);
    cheek.position.set(side * 1.62, 0.44, 0.42);
    cheek.rotation.y = side * (Math.PI * 0.5 - 0.26);
    cheek.name = 'cheek_' + sTag;
    turret.add(cheek);

    for (let k = 0; k < 3; k++) {
      const smoke = new T.Mesh(openTube(T,M,.069,.062,.045,.52,18), mat.bore);
      smoke.position.set(side * 1.58, 0.60 + k * 0.045, 0.86 - k * 0.16);
      smoke.rotation.x = 0.72;
      smoke.rotation.z = -side * 0.28;
      smoke.name = `mbt_smoke_${sTag}_${k}`;
      turret.add(smoke);
    }
  }

  // Commander Cupola + Roof Hatch + Gunner Doghouse Sight + Tall Whip Antenna
  const cupola = new T.Mesh(loftCyl(M, 0.42, 0.38, 0.22, 14, { baseZero: true }), mat.winterCamo);
  cupola.position.set(-0.56, 0.86, -0.45);
  cupola.name = 'mbt_cupola';
  turret.add(cupola);

  const gLens = new T.Mesh(loftCyl(M, 0.09, 0.09, 0.06, 10), mat.opticLens);
  gLens.rotation.x = Math.PI * 0.5;
  gLens.position.set(-0.58, 0.98, 0.99);
  gLens.name = 'mbt_gunner_lens';
  turret.add(gLens);
  fittings(T,M,turret,'mbt_gunner_sight',mat.enamel,[
    [panel(M,.47,.36,.54,24,-.04),-.58,.98,.72],
    [annularTube(M,{rOuter:.127,rInner:.084,y0:0,y1:.138,segs:32,bevel:.006}),-.58,.98,.914,Math.PI/2],
    [panel(M,.43,.096,.56,24),-.58,1.143,.71],
    ...[-1,1].map(side=>[panel(M,.23,.18,.63,24),side*1.58,.667,.70,.19])
  ]);

  const ant = new T.Mesh(loftCyl(M, 0.022, 0.008, 3.10, 6, { baseZero: true }), mat.gunmetal);
  ant.position.set(-0.96, 0.86, -1.52);
  ant.name = 'mbt_antenna';
  turret.add(ant);

  // 4. Main 135mm Smoothbore Cannon (Thermal Clamps + Eccentric Bore Evacuator + Muzzle Sensor)
  const gunPivot = new T.Group();
  gunPivot.name = 'mbt_gun_pivot';
  gunPivot.position.set(0, 0.46, 1.82);
  turret.add(gunPivot);

  const mantlet = new T.Mesh(panel(M,.94,.55,.61,32,-.046), mat.windward);
  mantlet.name = 'mbt_mantlet';
  gunPivot.add(mantlet);

  const slide = new T.Group();
  slide.name = 'barrel_slide';
  gunPivot.add(slide);
  const barrel = new T.Mesh(openTube(T,M,.112,.092,.0675,5.05,48),mat.bore);
  barrel.rotation.x = Math.PI * 0.5;
  barrel.position.set(0, 0, 0.16);
  barrel.name = 'mbt_main_barrel';
  slide.add(barrel);

  for (const cz of [1.15, 3.25, 4.35]) {
    const collar = new T.Mesh(openTube(T,M,.118,.118,.087,.1),mat.bore);
    collar.rotation.x = Math.PI * 0.5;
    collar.position.set(0,0,cz-.05);
    collar.name = 'mbt_collar_' + Math.round(cz * 10);
    slide.add(collar);
  }

  const evac = new T.Mesh(openTube(T,M,.165,.165,.093,.84,32),mat.bore);
  evac.rotation.x = Math.PI * 0.5;
  evac.position.set(0,0,1.88);
  evac.name = 'mbt_bore_evac';
  slide.add(evac);

  const mrs = new T.Mesh(loftBox(M, 0.07, 0.14, 0.10, { chamfer: 0.1 }), mat.darkMetal);
  mrs.position.set(0, 0.13, 5.05);
  mrs.name = 'mbt_muzzle_sensor';
  slide.add(mrs);

  // 5. High-Intensity Blinding Searchlight Gimbal (Trunnion Yoke + Ribbed Housing + Reflector)
  const searchlight = new T.Group();
  searchlight.name = 'mbt_searchlight';
  searchlight.position.set(0.68, 0.92, 0.82);
  turret.add(searchlight);

  const slPedestal = new T.Mesh(loftCyl(M, 0.16, 0.14, 0.22, 12, { baseZero: true }), mat.darkMetal);
  slPedestal.name = 'searchlight_pedestal';
  searchlight.add(slPedestal);

  for (const sx of [-0.34, 0.34]) {
    const arm = new T.Mesh(loftBox(M, 0.08, 0.32, 0.16, { chamfer: 0.12 }), mat.darkMetal);
    arm.position.set(sx, 0.26, 0.04);
    arm.name = sx < 0 ? 'sl_yoke_L' : 'sl_yoke_R';
    searchlight.add(arm);
  }

  const slDrum = new T.Mesh(annularTube(M, { rOuter: 0.36, rInner: 0.26, y0: -0.24, y1: 0.24, segs: 20, bevel: 0.02 }), mat.darkMetal);
  slDrum.rotation.x = Math.PI * 0.5;
  slDrum.position.set(0, 0.28, 0.08);
  slDrum.name = 'searchlight_drum';
  searchlight.add(slDrum);

  const slLens = new T.Mesh(loftCyl(M, 0.29, 0.29, 0.06, 16), mat.searchlightBulb);
  slLens.rotation.x = Math.PI * 0.5;
  slLens.position.set(0, 0.28, 0.33);
  slLens.name = 'searchlight_lens';
  searchlight.add(slLens);
  fittings(T,M,searchlight,'lamp_bezel_and_trunnions',mat.enamel,[
    [panel(M,.32,.082,.49,24),0,.618,.076],
    [annularTube(M,{rOuter:.377,rInner:.277,y0:0,y1:.095,segs:36,bevel:.009}),0,.28,.296,Math.PI/2],
    [annularTube(M,{rOuter:.374,rInner:.344,y0:0,y1:.06,segs:32,bevel:.006}),0,.28,-.12,Math.PI/2],
    ...[-1,1].map(s=>[loftCyl(M,.094,.084,.115,20),s*.365,.28,.04,0,0,Math.PI/2])
  ]);

  lampSeats(T,M,root,'supertank');
  root.userData.rig = { slide, elevate:mountGun(T,M,gunPivot,.46,.112), turret, gunPivot, searchlight };
  return root;
};

REGISTRY.poseSupertank = function poseSupertank(root, opts) {
  const o = opts || {};
  const rig = root.userData.rig;
  if (!rig) return;
  rig.turret.rotation.y = o.turretYaw || 0;
  rig.gunPivot.rotation.x = -(o.gunPitch || 0);
  rig.elevate();
  rig.slide.position.z = -Math.max(0,Math.min(1,o.recoil || 0))*.46;
  rig.searchlight.rotation.x = -(o.searchlightPitch != null ? o.searchlightPitch : (o.gunPitch || 0));
};
