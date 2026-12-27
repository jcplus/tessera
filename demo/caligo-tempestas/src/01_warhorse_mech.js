// High-Detail Warhorse Combat Mech — Arctic Quadruped/All-Fours Tactical Walker
// Forward = +Z, Up = +Y, Units = meters.
// Studio-grade multi-part mechanical assembly: faceted armor plates, chrome hydraulic pistons,
// articulated 3-toe snow-grip feet, dorsal cooling louvers, twin-weapon cradle & telescoping mast.

REGISTRY.makeWarhorseMech = function makeWarhorseMech(T, M) {
  const { loftBox, loftCyl, rectProfile, annularTube, makeCurvedShield, makeHydraulicPiston, getMaterials } = REGISTRY.helpers;
  const mat = getMaterials(T, M);
  const root = new T.Group();
  root.name = 'warhorse_mech';

  const body = new T.Group();
  body.name = 'chassis_body';
  body.position.set(0, 2.35, 0);
  root.add(body);

  // 1. Multi-Ring Faceted Armored Core Hull
  const hullGeo = armorLoft(M,[
    { center: [0, -0.64, -0.08], radii: [0.64, 1.08] },
    { center: [0, -0.44,  0.00], radii: [0.88, 1.44] },
    { center: [0, -0.10,  0.08], radii: [1.02, 1.56] },
    { center: [0,  0.24,  0.06], radii: [0.98, 1.48] },
    { center: [0,  0.52, -0.04], radii: [0.78, 1.24] },
    { center: [0,  0.66, -0.10], radii: [0.60, 0.96] }
  ], { segments: 12, caps: [true, true], profile: rectProfile(0.28) });
  const hull = new T.Mesh(hullGeo, mat.mechArmor);
  hull.name = 'torso_hull';
  body.add(hull);

  // Forward armored glacis nose, pilot-pod hatch & chin sensor cage
  const nose = new T.Mesh(panel(M,1.18,.56,.86,38,-.18), mat.mechArmor);
  nose.position.set(0, -0.02, 1.54);
  nose.name = 'nose_glacis';
  body.add(nose);

  // Stamped curved dorsal glacis & pilot-pod hood (pressing algorithm)
  const dorsalShield = new T.Mesh(makeCurvedShield(M, 1.38, 1.48, 0.14, 0.06, 10, 8), mat.mechArmor);
  dorsalShield.rotation.x = -Math.PI * 0.5;
  dorsalShield.position.set(0, 0.65, 0.08);
  dorsalShield.name = 'dorsal_stamped_glacis';
  body.add(dorsalShield);

  const nosePlate = new T.Mesh(loftBox(M, 0.88, 0.14, 0.56, { chamfer: 0.18 }), mat.mechDark);
  nosePlate.position.set(0, 0.24, 1.48);
  nosePlate.rotation.x = 0.24;
  nosePlate.name = 'pilot_hatch';
  body.add(nosePlate);

  // Belly FLIR sensor turret with dual lenses & protective guard bar
  const bellyBox = new T.Mesh(loftBox(M, 0.48, 0.26, 0.34, { chamfer: 0.18 }), mat.mechDark);
  bellyBox.position.set(0, -0.28, 1.88);
  bellyBox.name = 'belly_optic_box';
  body.add(bellyBox);
  for (const sx of [-0.11, 0.11]) {
    const lens = new T.Mesh(loftCyl(M, 0.062, 0.062, 0.07, 12), mat.opticLens);
    lens.rotation.x = Math.PI * 0.5;
    lens.position.set(sx, -0.28, 2.04);
    lens.name = sx < 0 ? 'belly_lens_L' : 'belly_lens_R';
    body.add(lens);
  }
  const chinGuard = new T.Mesh(loftBox(M, 0.62, 0.06, 0.12, { chamfer: 0.12 }), mat.mechJoint);
  chinGuard.position.set(0, -0.44, 1.98);
  chinGuard.name = 'chin_guard';
  body.add(chinGuard);

  // Side armored ammo/equipment panniers with modular ERA blocks & lift rings
  for (const side of [-1, 1]) {
    const tag = side < 0 ? 'L' : 'R';
    const pannier = new T.Mesh(loftBox(M, 0.34, 0.56, 1.28, { chamfer: 0.18 }), mat.mechArmor);
    pannier.position.set(side * 1.08, 0.08, 0.02);
    pannier.name = 'pannier_' + tag;
    body.add(pannier);

    for (let k = 0; k < 3; k++) {
      const era = new T.Mesh(loftBox(M, 0.10, 0.34, 0.34, { chamfer: 0.10 }), mat.mechDark);
      era.position.set(side * 1.26, 0.10, -0.38 + k * 0.39);
      era.name = `hull_era_${tag}_${k}`;
      body.add(era);
    }

    // Rear turbine exhaust manifold & armored vent louvers
    const vent = new T.Mesh(loftBox(M, 0.38, 0.52, 0.72, { chamfer: 0.16 }), mat.mechDark);
    vent.position.set(side * 0.86, 0.12, -1.32);
    vent.name = 'exhaust_housing_' + tag;
    body.add(vent);

    const nozzle = new T.Mesh(annularTube(M, { rOuter: 0.16, rInner: 0.10, y0: -0.16, y1: 0.16, segs: 18, bevel: 0.015 }), mat.gunmetal);
    nozzle.rotation.x = Math.PI * 0.5;
    nozzle.position.set(side * 0.86, 0.06, -1.74);
    nozzle.name = 'turbine_nozzle_' + tag;
    body.add(nozzle);
  }

  // Rear Turbine Powerpack + 6 Cooling Radiator Louvers
  const pack = new T.Mesh(panel(M,1.42,.92,1.12,40,-.063), mat.mechDark);
  pack.position.set(0, 0.08, -1.48);
  pack.name = 'rear_powerpack';
  body.add(pack);

  hardware(T,body,'cooling_fins',loftBox(M,1.04,.064,.089,{segments:16}),mat.mechJoint,
    Array.from({length:7},(_,i)=>[0,.535,-1.16-i*.115,-.32]));
  hardware(T,body,'rear_heat_exchanger',loftBox(M,1.09,.051,.083,{segments:16}),mat.mechJoint,
    Array.from({length:7},(_,i)=>[0,-.19+i*.096,-1.917,-.37]));
  snowLoad(T,M,body,1.1,1.51,.128,0,.65,-.075,14);

  // Dual Flexible Whip Antennas with Spring Bases
  for (const [ax, az, h, nm] of [[-0.58, -1.62, 2.55, 'ant_main'], [0.58, -1.66, 1.75, 'ant_aux']]) {
    const base = new T.Mesh(loftCyl(M, 0.06, 0.042, 0.24, 10, { baseZero: true }), mat.mechJoint);
    base.position.set(ax, 0.50, az);
    base.name = nm + '_base';
    body.add(base);
    const whip = new T.Mesh(loftCyl(M, 0.020, 0.008, h, 8, { baseZero: true }), mat.gunmetal);
    whip.position.set(ax, 0.72, az);
    whip.rotation.x = -0.08;
    whip.name = nm + '_whip';
    body.add(whip);
  }

  // 2. Telescoping Dorsal Periscope Mast
  const mastBase = new T.Group();
  mastBase.name = 'periscope_mast_base';
  mastBase.position.set(0.44, 0.54, -0.82);
  body.add(mastBase);

  const mastHousing = new T.Mesh(loftBox(M, 0.36, 0.44, 0.36, { chamfer: 0.22, baseZero: true }), mat.mechDark);
  mastHousing.name = 'mast_housing';
  mastBase.add(mastHousing);

  // Fixed outer telescoping sleeve anchored inside mastHousing (never detaches!)
  const mastLower = new T.Mesh(loftCyl(M, 0.092, 0.084, 1.35, 12, { baseZero: true }), mat.mechDark);
  mastLower.position.y = 0.12;
  mastLower.name = 'mast_stage1';
  mastBase.add(mastLower);

  const mastExtend = new T.Group();
  mastExtend.name = 'periscope_mast_extend';
  mastExtend.position.set(0, 0.25, 0);
  mastBase.add(mastExtend);

  // Inner chrome telescoping rod always seated inside mast_stage1
  const mastUpper = new T.Mesh(loftCyl(M, 0.062, 0.056, 1.65, 12, { baseZero: true }), mat.chromeRod);
  mastUpper.name = 'mast_stage2';
  mastExtend.add(mastUpper);

  const mastHead = new T.Group();
  mastHead.name = 'periscope_mast_head';
  mastHead.position.set(0, 1.68, 0);
  mastExtend.add(mastHead);

  const sensorPod = new T.Mesh(loftBox(M, 0.42, 0.28, 0.46, { chamfer: 0.20 }), mat.mechArmor);
  sensorPod.name = 'mast_sensor_pod';
  mastHead.add(sensorPod);
  const sensorHood = new T.Mesh(loftBox(M, 0.44, 0.07, 0.22, { chamfer: 0.14 }), mat.mechDark);
  sensorHood.position.set(0, 0.14, 0.18);
  sensorHood.name = 'mast_sun_hood';
  mastHead.add(sensorHood);
  for (const sx of [-0.09, 0.09]) {
    const flir = new T.Mesh(loftCyl(M, 0.065, 0.065, 0.06, 12), mat.opticLens);
    flir.rotation.x = Math.PI * 0.5;
    flir.position.set(sx, 0, 0.24);
    flir.name = sx < 0 ? 'mast_flir_L' : 'mast_flir_R';
    mastHead.add(flir);
  }

  // 3. Dorsal Weapon Turret / Shoulder Weapon Cradle (120mm + 30mm + .50 M2 + Optics + Smoke)
  const turretYaw = new T.Group();
  turretYaw.name = 'weapon_turret_yaw';
  turretYaw.position.set(0, 0.68, 0.16);
  body.add(turretYaw);

  const turretRing = new T.Mesh(loftCyl(M, 0.60, 0.54, 0.24, 16, { baseZero: true }), mat.mechJoint);
  turretRing.name = 'turret_ring';
  turretYaw.add(turretRing);

  const turretBody = new T.Mesh(armorLoft(M,[
    { center: [0, 0.18, -0.08], radii: [0.56, 0.68] },
    { center: [0, 0.42, -0.06], radii: [0.62, 0.74] },
    { center: [0, 0.66, -0.14], radii: [0.48, 0.58] }
  ], { segments: 12, caps: [true, true], profile: rectProfile(0.24) }), mat.mechArmor);
  turretBody.name = 'turret_housing';
  turretYaw.add(turretBody);

  // Rear turret autoloader bustle box
  const bustle = new T.Mesh(panel(M,.86,.40,.66,36), mat.mechDark);
  bustle.position.set(0, 0.46, -0.82);
  bustle.name = 'turret_bustle';
  turretYaw.add(bustle);

  const gunPitch = new T.Group();
  gunPitch.name = 'weapon_gun_pitch';
  gunPitch.position.set(0, 0.48, 0.46);
  turretYaw.add(gunPitch);

  const mantlet = new T.Mesh(panel(M,.82,.42,.55,38), mat.mechDark);
  mantlet.name = 'gun_mantlet';
  gunPitch.add(mantlet);

  // Recoil assembly for 120mm main cannon + twin recoil recuperator cylinders
  const cannonRecoil = new T.Group();
  cannonRecoil.name = 'cannon_120mm_recoil';
  cannonRecoil.position.set(-0.20, -0.02, 0.16);
  cannonRecoil.scale.set(1.08,1.08,.74);
  gunPitch.add(cannonRecoil);

  // Heavy thermal-shrouded 120mm dorsal cannon
  const shroud120 = new T.Mesh(loftCyl(M, 0.195, 0.175, 1.65, 14, { baseZero: true }), mat.mechArmor);
  shroud120.rotation.x = Math.PI * 0.5;
  shroud120.name = 'cannon_120_shroud';
  cannonRecoil.add(shroud120);

  for (const ry of [-0.14, 0.14]) {
    const recup = new T.Mesh(loftCyl(M, 0.048, 0.048, 1.05, 10, { baseZero: true }), mat.chromeRod);
    recup.rotation.x = Math.PI * 0.5;
    recup.position.set(0, ry, 0.08);
    recup.name = ry < 0 ? 'recuperator_bot' : 'recuperator_top';
    cannonRecoil.add(recup);
  }

  const barrel120 = new T.Mesh(openTube(T,M,.092,.074,.06,2.685,22),mat.bore);
  barrel120.rotation.x = Math.PI * 0.5;
  barrel120.position.z = 1.10;
  barrel120.name = 'cannon_120_barrel';
  cannonRecoil.add(barrel120);

  // Thermal sleeve clamping collars
  for (const cz of [1.43, 2.75, 3.48]) {
    const band = new T.Mesh(openTube(T,M,.182,.179,.145,.081,18),mat.bore);
    band.rotation.x = Math.PI * 0.5;
    band.position.z = cz;
    band.name = 'barrel_collar_' + Math.round(cz * 10);
    cannonRecoil.add(band);
  }

  const boreEvac = new T.Mesh(openTube(T,M,.174,.149,.089,2.41,24),mat.bore);
  boreEvac.rotation.x = Math.PI * 0.5;
  boreEvac.position.z = 1.295;
  boreEvac.name = 'cannon_120_evacuator';
  cannonRecoil.add(boreEvac);

  const muzzle120 = new T.Mesh(openTube(T,M,.108,.108,.064,.32,24),mat.bore);
  muzzle120.rotation.x = Math.PI * 0.5;
  muzzle120.position.z = 3.76;
  muzzle120.name = 'cannon_120_muzzle';
  cannonRecoil.add(muzzle120);

  // Upper 30mm Autocannon with cooling shroud & muzzle brake
  const autoJacket = new T.Mesh(loftCyl(M, 0.072, 0.064, 0.85, 10, { baseZero: true }), mat.mechDark);
  autoJacket.rotation.x = Math.PI * 0.5;
  autoJacket.position.set(0.24, 0.16, 0.08);
  autoJacket.name = 'autocannon_jacket';
  gunPitch.add(autoJacket);

  const auto30 = new T.Mesh(openTube(T,M,.044,.032,.015,2.40,20),mat.bore);
  auto30.rotation.x = Math.PI * 0.5;
  auto30.position.set(0.24, 0.16, 0.30);
  auto30.name = 'autocannon_30mm';
  gunPitch.add(auto30);

  const autoBrake = new T.Mesh(openTube(T,M,.047,.047,.023,.22,22),mat.bore);
  autoBrake.rotation.x = Math.PI/2;
  autoBrake.position.set(.24,.16,2.67);
  autoBrake.name = 'autocannon_brake';
  gunPitch.add(autoBrake);

  // .50 M2 Coaxial Heavy MG
  const mg50 = new T.Mesh(openTube(T,M,.028,.022,.009,1.45,20),mat.bore);
  mg50.rotation.x = Math.PI * 0.5;
  mg50.position.set(0.36, -0.06, 0.18);
  mg50.name = 'coax_50_mg';
  gunPitch.add(mg50);

  // Elevated Tall Gunner Primary Sight Stalk & Doghouse
  const sightStalk = new T.Mesh(loftBox(M, 0.22, 0.62, 0.26, { chamfer: 0.16 }), mat.mechJoint);
  sightStalk.position.set(0.24, 0.52, -0.14);
  sightStalk.name = 'gun_sight_stalk';
  gunPitch.add(sightStalk);
  const sightBox = new T.Mesh(panel(M,.40,.32,.5,32), mat.mechArmor);
  sightBox.position.set(0.24, 0.88, -0.08);
  sightBox.name = 'gun_sight_housing';
  gunPitch.add(sightBox);
  const sightLens = new T.Mesh(loftCyl(M, 0.085, 0.085, 0.06, 12), mat.opticLens);
  sightLens.rotation.x = Math.PI * 0.5;
  sightLens.position.set(0.24, 0.88, 0.18);
  sightLens.name = 'gun_sight_lens';
  gunPitch.add(sightLens);

  // 3+3 Angled Smoke Grenade Dischargers on Brackets
  for (const side of [-1, 1]) {
    const sTag = side < 0 ? 'L' : 'R';
    const bracket = new T.Mesh(loftBox(M, 0.10, 0.18, 0.42, { chamfer: 0.1 }), mat.mechJoint);
    bracket.position.set(side * 0.62, 0.44, 0.06);
    bracket.name = 'smoke_bracket_' + sTag;
    turretYaw.add(bracket);
    for (let k = 0; k < 3; k++) {
      const tube = new T.Mesh(loftCyl(M, 0.044, 0.044, 0.36, 10, { baseZero: true }), mat.mechDark);
      tube.position.set(side * 0.68, 0.44 + k * 0.055, 0.18 - k * 0.09);
      tube.rotation.x = 0.68;
      tube.rotation.z = -side * 0.34;
      tube.name = `smoke_tube_${sTag}_${k}`;
      turretYaw.add(tube);
    }
  }

  // 4. Four Heavily Articulated Mechanical Limbs (Pauldrons + Hydraulics + Knee Shields + 3-Toe Claws)
  function buildLimb(side, isFront) {
    const tag = (isFront ? 'front_' : 'rear_') + (side < 0 ? 'L' : 'R');
    const hip = new T.Group();
    hip.name = 'hip_' + tag;
    hip.position.set(side * 1.06, -0.18, isFront ? 0.98 : -0.92);
    body.add(hip);

    // Dual-flange hip servo actuator drum
    const drum = new T.Mesh(loftCyl(M, 0.34, 0.32, 0.48, 14), mat.mechJoint);
    drum.rotation.z = Math.PI * 0.5;
    drum.name = 'hip_drum_' + tag;
    hip.add(drum);
    const cap = new T.Mesh(loftCyl(M, 0.18, 0.15, 0.56, 12), mat.mechDark);
    cap.rotation.z = Math.PI * 0.5;
    cap.name = 'hip_cap_' + tag;
    hip.add(cap);

    // Sculpted layered shoulder / hip pauldron
    const pauldronGeo = armorLoft(M,[
      { center: [0, -0.26, 0], radii: [0.30, 0.38] },
      { center: [0,  0.00, 0], radii: [0.36, 0.44] },
      { center: [0,  0.22, 0], radii: [0.31, 0.38] },
      { center: [0,  0.34, 0], radii: [0.18, 0.24] }
    ], { segments: 12, caps: [true, true], profile: (a,i)=>[spow(Math.cos(a),.81),spow(Math.sin(a),.81)] });
    const pauldron = new T.Mesh(pauldronGeo, mat.mechArmor);
    pauldron.position.set(side * 0.28, 0.16, 0);
    pauldron.name = 'pauldron_' + tag;
    hip.add(pauldron);

    // Double-sided stamped curved pauldron outer armor shield (pressing algorithm)
    const pRim = new T.Mesh(makeCurvedShield(M, 0.62, 0.54, 0.14, 0.06, 8, 6), mat.mechDark);
    pRim.rotation.y = side * Math.PI * 0.5;
    pRim.position.set(side * 0.58, 0.10, 0);
    pRim.name = 'pauldron_stamped_shield_' + tag;
    hip.add(pRim);

    // Upper limb segment (structural strut + outer armor + chrome hydraulic piston)
    const upper = new T.Group();
    upper.name = 'upper_' + tag;
    upper.position.set(side * 0.28, -0.06, 0);
    hip.add(upper);

    const upperCore = new T.Mesh(armorLoft(M,[
      { center: [0, -1.20, 0], radii: [0.18, 0.22] },
      { center: [0, -.84, isFront?.035:-.035], radii: [.196,.219] },
      { center: [0, -.49, 0], radii: [.245,.304] },
      { center: [0,  0.04, 0], radii: [0.22, 0.26] }
    ], { segments: 10, caps: [true, true], profile: rectProfile(0.24) }), mat.mechArmor);
    upperCore.name = 'upper_armor_' + tag;
    upper.add(upperCore);

    const upperPlate = new T.Mesh(loftBox(M, 0.38, 0.76, 0.16, { chamfer: 0.18 }), mat.mechDark);
    upperPlate.position.set(0, -0.58, isFront ? 0.24 : -0.24);
    upperPlate.name = 'upper_plate_' + tag;
    upper.add(upperPlate);

    // Articulated Knee / Elbow Hinge Drum + Shield
    const knee = new T.Group();
    knee.name = 'knee_' + tag;
    knee.position.set(0, -1.16, 0);
    upper.add(knee);

    const kneeDrum = new T.Mesh(loftCyl(M, 0.23, 0.23, 0.48, 32), mat.mechJoint);
    kneeDrum.rotation.z = Math.PI * 0.5;
    kneeDrum.name = 'knee_drum_' + tag;
    knee.add(kneeDrum);

    const kneeShield = new T.Mesh(makeCurvedShield(M, 0.48, 0.46, 0.12, 0.055, 12, 9), mat.mechArmor);
    kneeShield.rotation.y = isFront ? 0 : Math.PI;
    kneeShield.position.set(0, 0.02, isFront ? .155 : -.155);
    kneeShield.name = 'knee_shield_' + tag;
    knee.add(kneeShield);

    // Lower limb segment (shin / bracing forearm + piston)
    const lowerMesh = new T.Mesh(armorLoft(M,[
      { center: [0, -1.24, 0], radii: [0.15, 0.20] },
      { center: [0, -.94, 0], radii: [.163,.214] },
      { center: [0, -.42, 0], radii: [.224,.275] },
      { center: [0,  0.02, 0], radii: [0.20, 0.24] }
    ], { segments: 10, caps: [true, true], profile: rectProfile(0.22) }), mat.mechArmor);
    lowerMesh.name = 'lower_armor_' + tag;
    knee.add(lowerMesh);

    const shinGuard = new T.Mesh(loftBox(M, 0.34, 0.82, 0.16, { chamfer: 0.18 }), mat.mechDark);
    shinGuard.position.set(0, -0.64, isFront ? 0.22 : -0.22);
    shinGuard.name = 'shin_guard_' + tag;
    knee.add(shinGuard);
    const face = isFront ? 1 : -1;
    const bolts = [];
    for (const x of [-.13,.13]) {
      for (let j=0;j<6;j++) bolts.push([x,-.3-j*.136,face*.307,Math.PI/2]);
    }
    hardware(T,upper,'ram_clevis',loftCyl(M,.083,.079,.134,22),mat.mechJoint,
      [[side*.232,-.63,0,0,0,Math.PI/2]]);
    bolts.push(...Array.from({length:12},(_,i)=>[side*.242,.172*Math.sin(i*Math.PI/6),.172*Math.cos(i*Math.PI/6),0,0,Math.PI/2]));
    hardware(T,knee,'guard_studs',loftCyl(M,.021,.018,.04,20),mat.chromeRod,bolts);
    hardware(T,knee,'greave_ribs',loftBox(M,.206,.059,.052,{segments:31}),mat.mechArmor,
      Array.from({length:9},(_,i)=>[0,-.33-.077*i,.31*face,.27*face]));
    const jack = makeHydraulicPiston(T,M,[0,0,0],[0,1,0],.053,mat.mechJoint,mat.chromeRod,'ankle_ram_'+tag);
    jack.position.set(side*.165,-.36,-face*.19);
    knee.add(jack);
    const anklePin = new T.Vector3(side*.126,.088,-face*.186);
    const ankleRod = jack.children[2];

    // Articulated 3-Toe Heavy Snow-Grip Foot / Bracing Claw
    const foot = new T.Group();
    foot.name = 'foot_' + tag;
    foot.position.set(0, -1.24, 0);
    knee.add(foot);

    const shaft = [[-.252,.084],[-.238,.103],[-.216,.103],[-.21,.138],[-.173,.138],
      [-.162,.114],[.162,.114],[.173,.138],[.21,.138],[.216,.103],[.238,.103],[.252,.084]];
    const ankle = new T.Mesh(M.ProfileLoft(shaft.map(([y,r])=>({center:[0,y,0],radii:[r,r]})),{segments:24}),mat.mechJoint);
    ankle.rotation.z = Math.PI/2;
    ankle.position.set(0, 0.118, 0);
    ankle.name = 'ankle_' + tag;
    foot.add(ankle);

    // Two splayed front toes + rear stabilizer heel spur
    for (const tx of [-0.18, 0.18]) {
      const toe = new T.Mesh(loftBox(M, 0.20, 0.14, 0.46, { chamfer: 0.22, topScale: 0.72 }), mat.mechDark);
      toe.position.set(tx, 0.05, 0.30);
      toe.rotation.y = tx * 0.6;
      toe.name = `toe_${tx < 0 ? 'L' : 'R'}_${tag}`;
      foot.add(toe);
    }
    const heel = new T.Mesh(loftBox(M, 0.28, 0.14, 0.38, { chamfer: 0.2, topScale: 0.75 }), mat.mechDark);
    heel.position.set(0, 0.05, -0.26);
    heel.name = 'heel_' + tag;
    foot.add(heel);

    // Outside the armour, the clevis joins the femur to the moving shin.
    const anchor = new T.Vector3(side*.258,-.63,0);
    const lug    = new T.Vector3(side*.258,-.44,0);
    const ram    = makeHydraulicPiston(T,M,[0,0,0],[0,1,0],.072,mat.mechJoint,mat.chromeRod,'knee_ram_'+tag);
    const [tube,collar,rod] = ram.children;
    upper.add(ram);
    ram.position.copy(anchor);
    tube.position.y = 0;
    const axis = new T.Vector3(0,1,0), delta = axis.clone();
    function articulate(){
      delta.copy(lug).applyQuaternion(knee.quaternion).add(knee.position).sub(anchor);
      const length = delta.length();
      ram.quaternion.setFromUnitVectors(axis,delta.normalize());
      const barrel = Math.min(.535,length*.84);
      tube.scale.y = barrel/.58;
      collar.position.y = barrel-.045;
      rod.scale.y = Math.min(1,length/.56);
      rod.position.y = length-.56*rod.scale.y;
      delta.copy(anklePin).applyQuaternion(foot.quaternion).add(foot.position).sub(jack.position);
      const stroke = delta.length();
      jack.quaternion.setFromUnitVectors(axis,delta.normalize());
      jack.children[0].position.y = 0;
      jack.children[1].position.y = .544;
      ankleRod.position.y = stroke-.56;
    }
    return { hip, upper, knee, foot, articulate, anchor, lug, rod, anklePin, ankleRod };
  }

  const limbs = {
    fl: buildLimb(-1, true),
    fr: buildLimb(1, true),
    rl: buildLimb(-1, false),
    rr: buildLimb(1, false)
  };

  root.userData.rig = { elevate:mountGun(T,M,gunPitch,.41,.195,-.2), body, mastExtend, mastHead, turretYaw, gunPitch, cannonRecoil, limbs };
  REGISTRY.poseWarhorse(root, { stance: 'allFours', mastHeight: 1.0, turretYaw: 0, gunPitch: 0, recoil: 0, walkPhase: 0 });
  return root;
};

REGISTRY.poseWarhorse = function poseWarhorse(root, opts) {
  const o = opts || {};
  const rig = root.userData.rig;
  if (!rig) return;
  const stance = o.stance || 'allFours';
  const walk = o.walkPhase || 0;
  const mastH = Math.max(0.2, Math.min(2.2, o.mastHeight != null ? o.mastHeight : 1.0));

  const time   = o.scanTime ?? 0;
  const patrol = o.scanTime!=null;
  const idle   = o.idleTime==null ? null : idleMotion(o.idleTime,o.idleId||0);
  const weight = patrol ? Math.sin(time*1.81) : idle ? .67*idle.shift+.31*idle.breath : 0;
  const brace  = o.brace ?? 1;
  const phase0 = 1.34*time;
  const climb = o.climb;
  const crawl = climb!=null && climb<4.1;
  const curve = v=>Math.min(1,Math.max(0,v))**2*(3-2*Math.min(1,Math.max(0,v)));
  const transfer = crawl ? .79*(curve(climb/4)-1) : 0;
  // `push`: what the last shot did to the whole of it. `low`: down behind the crest.
  const push = o.push || {x:0,z:0,pitch:0,roll:0,drop:0};
  rig.body.position.z = transfer+push.z; rig.body.position.x = push.x;
  const impact = crawl ? Math.exp(-1*((climb-Math.round(climb))/.118)**2)*curve(climb) : patrol && !walk && !o.set ? Math.max(0,Math.cos(4*(phase0-.81)))**6 : 0;
  const height = stance==='stand'?2.43:stance==='prone'?1.53:2.05;
  // The gun does not move in its mount: the legs tilt the hull and the waist
  // takes up the rest.
  const yaw = o.turretYaw||0, rise = o.gunPitch||0, limit = (v,m)=>Math.max(-m,Math.min(m,v));
  const base = (stance==='stand'?-.04:stance==='prone'?.10:.06)+weight*.017+.082*(1-brace)-.215*brace;
  const tilt = crawl ? base : base*.25*(1-Math.min(1,Math.abs(rise)*4))-limit(rise,.24)*Math.cos(yaw), lean = crawl ? 0 : limit(rise,.20)*Math.sin(yaw)*.8;
  const want = rig.gunPitch.position.clone().set(Math.sin(yaw)*Math.cos(rise),Math.sin(rise),Math.cos(yaw)*Math.cos(rise));
  rig.body.rotation.set(tilt,0,lean); want.applyQuaternion(rig.body.quaternion.clone().invert());
  const waistYaw = Math.atan2(want.x,want.z), waistTilt = limit(-Math.asin(limit(want.y,1)),.42);
  const pitch = tilt+push.pitch, roll = lean+push.roll;
  rig.body.position.y = height-.355*(1-brace)-.126*brace-(o.low||0)*.62-push.drop+.049*weight+.055*Math.sin(2*walk)-.064*impact;
  rig.body.rotation.set(pitch,0,roll);
  const sequence = {fl:0,rr:1,fr:2,rl:3};
  for(const [tag,leg] of Object.entries(rig.limbs)){
    const front = tag[0]==='f' ? 1 : -1;
    const side  = tag[1]==='l' ? -1 : 1;
    // Staggered replant: only one pad lifts during a bracing cycle.
    const phase = time*1.34+sequence[tag]*Math.PI/2;
    const shift = climb-sequence[tag];
    const step  = crawl ? Math.sin(Math.PI*curve(shift))**2 : patrol && !walk && !o.set ? Math.max(0,(Math.cos(phase)-.73)/.27)**2 : 0;
    const lift  = (crawl?.305:.21)*step+.24*Math.max(0,Math.sin(walk)*front*side);
    leg.load = Math.max(0,1-lift/.027);
    const reach = front*.39+.34*front*side*(walk?Math.cos(walk):0);
    const z     = transfer+push.z+leg.hip.position.z*Math.cos(pitch)-.24*Math.sin(pitch);
    const hipY  = -.24*Math.cos(pitch)-leg.hip.position.z*Math.sin(pitch)+(leg.hip.position.x+leg.upper.position.x)*Math.sin(roll);
    leg.hip.rotation.z = -roll-Math.asin(limit(push.x/2.1,.4));
    const endZ  = leg.hip.position.z+reach+(crawl?.79*(curve(shift)-1):0);
    // Choose the next foothold only during swing. Once loaded the anchor is
    // invariant in world space; the cycle index makes seeking deterministic.
    const cycle = Math.floor((phase+.75)/(2*Math.PI));
    const swing = phase+.75-cycle*2*Math.PI;
    const anchor = n=>.162*Math.sin(n*2.71+side*.71+front)+.073*Math.sin(4.17*n+side);
    const last = anchor(cycle-1), next = anchor(cycle);
    const offset = patrol && !walk && !crawl ? last+(next-last)*curve((swing-.11)/1.28) : 0;
    const stride = walk+(front*side<0?Math.PI:0);
    const swingAngle = stride%(2*Math.PI);
    leg.cycle = walk ? Math.floor(stride/(2*Math.PI)) : cycle;
    leg.releaseAge = crawl ? shift*.82 : walk ? swingAngle/4.5 : patrol ? swing/1.34 : null;
    leg.previousZ = crawl ? (shift>0?leg.hip.position.z+front*.39-.79:null)
      : walk ? leg.hip.position.z+front*.39+.34 : patrol ? leg.hip.position.z+front*.39+last : null;
    const targetZ = endZ+offset;
    const ground = o.ground ? o.ground(leg.hip.position.x+leg.upper.position.x,targetZ) : 0;
    leg.dz = targetZ-z;
    leg.base = hipY-ground-.022-lift+(o.snowSink||0)*leg.load;
    // Lower the whole suspension cradle before solving any leg. Never shorten
    // the reach of an individual foot and leave it hovering on a downslope.
    const maxY = Math.sqrt(Math.max(0,2.391**2-leg.dz**2))-leg.base;
    rig.body.position.y = Math.min(rig.body.position.y,maxY);
  }
  for(const [tag,leg] of Object.entries(rig.limbs)){
    const front = tag[0]==='f' ? 1 : -1;
    const dy = rig.body.position.y+leg.base, dz = leg.dz;
    const d    = Math.max(.45,Math.min(2.395,Math.hypot(dy,dz)));
    const a    = Math.acos((d*d+1.16**2-1.24**2)/(2*d*1.16));
    const b    = Math.acos((d*d+1.24**2-1.16**2)/(2*d*1.24));
    leg.upper.rotation.x = -Math.atan2(dz,dy)-front*a-pitch;
    leg.knee.rotation.x  = front*(a+b);
    leg.foot.rotation.x  = -pitch-leg.upper.rotation.x-leg.knee.rotation.x;
    leg.articulate();
  }

  rig.mastExtend.position.y = 0.10 + Math.min(1.05, mastH * 0.46);
  // Head and barrel look the same way.
  rig.turretYaw.rotation.set(waistTilt,waistYaw,0,'YXZ');
  rig.gunPitch.rotation.x = 0;
  rig.mastHead.rotation.set(waistTilt,waistYaw,0,'YXZ');
  if(idle) rig.mastExtend.position.y += .059*idle.dip;
  rig.elevate();
  rig.cannonRecoil.position.z = 0.16 - Math.max(0, Math.min(0.62, o.recoil || 0));
};
