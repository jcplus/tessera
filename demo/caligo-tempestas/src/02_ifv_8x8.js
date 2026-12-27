// High-Detail 8x8 Winter-Camo IFV ("V214" / "BDEV") with Tank Desant Deck
// Forward = +Z, Up = +Y, Units = meters.

REGISTRY.makeIFV = function makeIFV(T, M, code) {
  const { loftBox, loftCyl, annularTube, makeCurvedShield, makeWheelMesh, makeStencilPlate, rectProfile, getMaterials } = REGISTRY.helpers;
  const mat = getMaterials(T, M);
  const stencilMat = mat['stencil'+code] || mat.stencilV214;
  const root = new T.Group();
  root.name = 'ifv_8x8';

  const chassis = new T.Group();
  chassis.name = 'ifv_chassis';
  root.add(chassis);

  // 1. Multi-ring sloped amphibious boat-shaped armored hull
  // The upper glacis is tangent to the deck; the chine breaks just below the headlights.
  const hullGeo = armorLoft(M,[
    { center:[0,.65,-.18], radii:[1.04,2.96] },
    { center:[0,.90,-.07], radii:[1.23,3.21] },
    { center:[0,1.25,.08], radii:[1.42,3.53] },
    { center:[0,1.38,.10], radii:[1.46,3.64] },
    { center:[0,1.50,.08], radii:[1.46,3.62] },
    { center:[0,1.74,-.36],radii:[1.42,3.16] },
    { center:[0,1.95,-.75],radii:[1.26,2.74] },
    { center:[0,1.98,-.81],radii:[1.17,2.64] },
    // Return the deck skin down into the lead vehicle's open troop well.
    ...(code==='V214' ? [
      {center:[0,1.977,-2.19],radii:[.785,.78]},
      {center:[0,1.94,-2.19],radii:[.745,.74]},
      {center:[0,.88,-2.19],radii:[.73,.72]},
      {center:[0,.84,-2.19],radii:[.68,.67]}
    ] : [])
  ], { profile:rectProfile(.097) });
  const hull = new T.Mesh(hullGeo,mat.enamel);
  hull.name = 'ifv_hull';
  chassis.add(hull);
  if(code==='V214') hardware(T,chassis,'well_seat',loftBox(M,1.43,.13,.42),mat.mechDark,[[0,1.22,-2.48]]);
  hardware(T,chassis,'troop_sills',loftBox(M,.33,.097,1.65),mat.enamel,[[-1.26,1.93,-2.02],[1.26,1.93,-2.02]]);

  const rake = Math.atan(.264);
  function bow(label,x,z,w,d,h,material,offset) {
    const plate = new T.Mesh(loftBox(M,w,h,d,{chamfer:.062,segments:20}),material);
    plate.rotation.x = rake;
    plate.position.set(x,1.98-(z-1.83)*.264+offset,z);
    plate.name = label;
    chassis.add(plate);
  }
  bow('nose_apron',0,2.70,2.47,1.77,.076,mat.windward,.022);
  bow('vent_recess',-.555,2.39,1.08,1.17,.046,mat.darkMetal,.076);
  bow('access_frame',.54,2.39,1.06,1.17,.046,mat.darkMetal,.076);
  snowLoad(T,M,chassis,.865,.97,.064,.54,1.98-(2.39-1.83)*.264+.128,2.39,4,32).rotation.x=rake;
  bow('access_hatch',.54,2.39,1.022,1.132,.048,mat.windward,.103);
  for(let i=0;i<7;i++) bow('louver_'+i,-.555,1.932+.155*i,1.035,.133,.038,mat.windward,.113);
  bow('periscope_hood',.54,1.99,.62,.35,.112,mat.enamel,.168);
  bow('periscope_window',.54,2.171,.51,.035,.069,mat.windshield,.165);

  // Front tow hooks & armored headlight cages
  for (const side of [-1, 1]) {
    const sTag = side < 0 ? 'L' : 'R';
    const hook = new T.Mesh(loftBox(M, 0.12, 0.12, 0.19, { chamfer: 0.16 }), mat.darkMetal);
    hook.position.set(side * 0.82, 1.25, 3.63);
    hook.name = 'tow_hook_' + sTag;
    chassis.add(hook);

    const hlCage = new T.Mesh(loftBox(M, 0.24, 0.106, 0.20, { chamfer: 0.12 }), mat.darkMetal);
    hlCage.position.set(side * 1.24, 1.615, 3.37);
    hlCage.name = 'headlight_cage_' + sTag;
    chassis.add(hlCage);
    const hlBulb = new T.Mesh(loftCyl(M, 0.039, 0.039, 0.06, 20), mat.searchlightBulb);
    hlBulb.rotation.x = Math.PI * 0.5;
    hlBulb.position.set(side * 1.24, 1.615, 3.475);
    hlBulb.name = 'headlight_bulb_' + sTag;
    chassis.add(hlBulb);
  }

  // Modular Bolted Side Applique Armor Panels + Wheel Arch Fenders + Stencil Plates
  for (const side of [-1, 1]) {
    const sTag = side < 0 ? 'L' : 'R';
    const heavy = code==='V214';
    const count = heavy ? 7 : 5;
    const step  = heavy ? .826 : .967;
    const start = heavy ? 2.46 : 1.92;
    const pins  = [];
    for (let p=0;p<count;p++) {
      const z     = start-(p+.5)*step;
      const panel = new T.Mesh(loftBox(M,.125,heavy ? .78 : .658,step-.039,{chamfer:.07,segments:24}),mat.skirt);
      panel.geometry.translate(0,0,z);
      panel.position.set(side*1.54,heavy ? 1.335 : 1.392,0);
      panel.name = 'side_applique_'+sTag+'_'+p;
      chassis.add(panel);
      for (const d of [-1,1]) pins.push([side*1.612,1.63,z+d*(step*.5-.093),0,0,Math.PI/2]);
    }
    hardware(T,chassis,'skirt_rivets_'+sTag,loftCyl(M,.035,.027,.034),mat.rim,pins);
    const stencil = makeStencilPlate(T,M,step-.055,.49,.024,stencilMat,'stencil_'+sTag);
    stencil.position.set(side*1.612,heavy ? 1.27 : 1.37,start-step*(heavy?1.84:2.5));
    chassis.add(stencil);
    if (heavy) {
      const bins = [-.826,0,.826];
      hardware(T,chassis,'deck_bins_'+sTag,loftBox(M,.197,.284,.795,{segments:20}),mat.skirt,
        bins.map(z=>[side*1.397,1.874,z]));
      hardware(T,chassis,'bin_latches_'+sTag,loftBox(M,.032,.139,.051,{segments:16}),mat.rim,
        bins.flatMap(z=>[-.273,.273].map(offset=>[side*1.498,1.903,z+offset])));
    } else {
      hardware(T,chassis,'intake_slots_'+sTag,loftBox(M,.037,.025,.78,{segments:16}),mat.mechDark,
        Array.from({length:5},(_,j)=>[side*1.604,1.312+.059*j,1.43]));
      hardware(T,chassis,'rear_luggage_rails_'+sTag,loftCyl(M,.015,.015,1.04),mat.rim,
        [1.35,1.56].map(y=>[side*1.61,y,-2.78,Math.PI/2]));
      hardware(T,chassis,'basket_posts_'+sTag,loftCyl(M,.016,.016,.38),mat.rim,
        [-3.26,-2.95,-2.64,-2.35].map(z=>[side*1.61,1.48,z]));
    }
    const shackle = new T.Mesh(annularTube(M,{rOuter:.111,rInner:.081,y0:-.023,y1:.023,segs:20,bevel:.008}),mat.rim);
    shackle.rotation.x = Math.PI/2;
    shackle.position.set(.82*side,1.166,3.689);
    shackle.name = 'bow_eye_'+sTag;
    chassis.add(shackle);

    // Side hull stowage rails & spare jerrycan
    const rail = new T.Mesh(loftCyl(M, 0.025, 0.025, 2.25, 6), mat.darkMetal);
    rail.rotation.x = Math.PI * 0.5;
    rail.position.set(side * 1.31, 1.954, -1.98);
    rail.name = 'deck_grabrail_' + sTag;
    chassis.add(rail);
  }

  // Rear Troop Ramp Door + Taillights + Rear Mesh Stowage Basket & Bedrolls
  const rearDoor = new T.Mesh(loftBox(M, 2.28, 0.98, 0.18, { chamfer: 0.08 }), mat.winterCamo);
  rearDoor.position.set(0, 1.46, -3.22);
  rearDoor.name = 'rear_ramp_door';
  chassis.add(rearDoor);

  for (const side of [-1, 1]) {
    const sTag = side < 0 ? 'L' : 'R';
    const tail = new T.Mesh(loftBox(M, 0.24, 0.15, 0.08, { chamfer: 0.1 }), mat.tailRed);
    tail.position.set(side * 1.08, 1.66, -3.37);
    const seat = new T.Mesh(loftBox(M,.31,.219,.38,{segments:20}),mat.darkMetal);
    seat.position.set(side*1.08,1.66,-3.165);
    seat.name = 'tail_socket_'+sTag;
    chassis.add(seat);
    tail.name = 'taillight_' + sTag;
    chassis.add(tail);

    const roll = new T.Mesh(loftCyl(M, 0.117, 0.117, 0.76, 12), mat.oliveArmor);
    roll.rotation.z = Math.PI * 0.5;
    roll.position.set(side * 0.49, 2.079, -3.03);
    roll.name = 'stowage_roll_' + sTag;
    chassis.add(roll);
  }

  // 2. 8 Lugged Military Wheels across 4 Axles + Suspension Differential Housings
  const wheelZ = [2.28, 0.78, -0.78, -2.28];
  const wheels = [];
  for (let a = 0; a < 4; a++) {
    const axle = new T.Mesh(loftCyl(M, 0.11, 0.11, 2.48, 8), mat.darkMetal);
    axle.rotation.z = Math.PI * 0.5;
    axle.position.set(0, 0.62, wheelZ[a]);
    axle.name = 'axle_shaft_' + a;
    chassis.add(axle);

    for (const side of [-1, 1]) {
      const sTag = side < 0 ? 'L' : 'R';
      const pivot = new T.Group();
      pivot.position.set(side * 1.36, 0.62, wheelZ[a]);
      pivot.name = `wheel_pivot_${a}_${sTag}`;
      const w = makeWheelMesh(T, M, 0.62, 0.45, mat.rubber, mat.rim, mat.darkMetal, `wheel_${a}_${sTag}`);
      pivot.add(w);
      chassis.add(pivot);
      wheels.push({ pivot, mesh: w, steerable: a < 2 });
    }
  }

  // 3. 360° Faceted Turret (30mm Autocannon + Twin ATGM Tubes w/ Clamps + Commander Sight + Bustle)
  const turret = new T.Group();
  turret.name = 'ifv_turret';
  turret.position.set(0, 1.98, code==='V214' ? -.143 : .055);
  // Narrow the bustle and shorten the overhang without shortening the cannon.
  turret.scale.set(.925,.975,.91);
  chassis.add(turret);

  const turretHull = new T.Mesh(armorLoft(M,[
    {center:[0,.0,0],radii:[.947,1.13]},
    {center:[0,.09,0],radii:[.986,1.17]},
    {center:[0,.53,-.034],radii:[.889,1.072]},
    {center:[0,.714,-.052],radii:[.789,.979]},
    {center:[0,.771,-.052],radii:[.74,.95]}
  ],{profile:rectProfile(.284)}),mat.enamel);
  turretHull.name = 'turret_hull';
  turret.add(turretHull);
  snowLoad(T,M,turret,1.32,1.57,.078,0,.771,-.073,3,40);
  const housing = new T.Mesh(loftBox(M,1.049,.429,.267,{chamfer:.072}),mat.enamel);
  housing.position.set(0,.438,-1.107);
  housing.name = 'rear_optic_housing';
  turret.add(housing);
  for(const side of [-1,1]) {
    const port = new T.Mesh(loftBox(M,.349,.21,.059),mat.smokedGlass);
    port.position.set(.279*side,.441,-1.261);
    port.name = 'rear_port_'+side;
    turret.add(port);
  }
  hardware(T,turret,'port_sills',loftBox(M,.389,.024,.076),mat.rim,
    [-.279,.279].flatMap(x=>[.32,.562].map(y=>[x,y,-1.262])));
  hardware(T,turret,'port_frames',loftBox(M,.023,.218,.075),mat.rim,
    [-.461,-.097,.097,.461].map(x=>[x,.441,-1.262]));
  hardware(T,turret,'optic_visors',loftBox(M,1.165,.045,.29),mat.enamel,[[0,.655,-1.131]]);
  hardware(T,chassis,'apron_hinges',loftBox(M,.089,.044,.131),mat.rim,
    [[-.94,1.604,3.36],[-.73,1.604,3.36],[.73,1.604,3.36],[.94,1.604,3.36]]);

  // Twin Side-Mounted ATGM Launch Tubes with Clamping Straps & Yellow Warhead Bands
  const atgmBracket = new T.Mesh(loftBox(M, 0.22, 0.46, 0.42, { chamfer: 0.1 }), mat.darkMetal);
  atgmBracket.position.set(0.92, 0.42, 0.04);
  atgmBracket.name = 'atgm_mount_bracket';
  turret.add(atgmBracket);

  for (let t = 0; t < 2; t++) {
    const ty = 0.28 + t * 0.26;
    const tube = new T.Mesh(annularTube(M, { rOuter: 0.102, rInner: 0.068, y0: -0.66, y1: 0.66, segs: 18, bevel: 0.012 }), mat.enamel);
    tube.rotation.x = Math.PI * 0.5;
    tube.position.set(1.026, ty, 0.06);
    tube.name = 'atgm_tube_' + t;
    turret.add(tube);

    const cap = new T.Mesh(loftCyl(M,.103,.099,.059,16),mat.rim);
    cap.rotation.x = Math.PI/2;
    cap.position.set(1.026,ty,-.615);
    cap.name = 'atgm_cover_'+t;
    turret.add(cap);
    for (const bz of [-0.32, 0.38]) {
      const band = new T.Mesh(loftCyl(M, 0.108, 0.108, 0.09, 12), mat.darkMetal);
      band.rotation.x = Math.PI * 0.5;
      band.position.set(1.026, ty, bz);
      band.name = `atgm_band_${t}_${bz > 0 ? 'f' : 'r'}`;
      turret.add(band);
    }
  }

  hardware(T,turret,'tube_braces',loftBox(M,.043,.515,.086),mat.darkMetal,
    [-1,1].flatMap(s=>[-.32,.38].map(z=>[s*1.134,.41,z])));
  hardware(T,turret,'tube_end_rings',annularTube(M,{rOuter:.113,rInner:.092,y0:-.021,y1:.021,segs:24,bevel:.004}),mat.rim,
    [-1,1].flatMap(s=>[.28,.54].flatMap(y=>[-.578,.698].map(z=>[s*1.026,y,z,Math.PI/2]))));
  hardware(T,turret,'brace_heads',loftCyl(M,.023,.019,.028,16),mat.rim,
    [-1,1].flatMap(s=>[.28,.54].flatMap(y=>[-.32,.38].map(z=>[s*1.16,y,z,0,0,Math.PI/2]))));
  for (const part of [...turret.children]) {
    if (!part.name.startsWith('atgm_')) continue;
    const other = part.clone();
    other.name += '_port';
    other.position.x *= -1;
    turret.add(other);
  }
  // Left-side smoke discharger pod (3 tubes)
  for (let k = 0; k < 3; k++) {
    const sm = new T.Mesh(loftCyl(M, 0.042, 0.042, 0.32, 8, { baseZero: true }), mat.darkMetal);
    sm.position.set(-0.96, 0.48 + k * 0.04, 0.42 - k * 0.10);
    sm.rotation.x = 0.65; sm.rotation.z = 0.32;
    sm.name = 'ifv_smoke_' + k;
    turret.add(sm);
  }

  // Commander Panoramic Sight + Roof Hatch + Dual Antennas
  const cmdOptic = new T.Mesh(loftBox(M, 0.36, 0.32, 0.38, { chamfer: 0.16 }), mat.enamel);
  cmdOptic.position.set(0.101, 0.94, 0.37);
  cmdOptic.name = 'commander_optic';
  turret.add(cmdOptic);
  hardware(T,turret,'sight_pedestal',loftCyl(M,.215,.157,.18,24),mat.mechDark,[[.101,.782,.37]]);
  hardware(T,turret,'whip_bases',loftCyl(M,.067,.032,.17,20),mat.gunmetal,[[-.3,.798,-.78],[.3,.798,-.78]]);
  const cmdLens = new T.Mesh(loftCyl(M, 0.075, 0.075, 0.05, 10), mat.opticLens);
  cmdLens.rotation.x = Math.PI * 0.5;
  cmdLens.position.set(0.101, 0.94, 0.57);
  cmdLens.name = 'commander_optic_lens';
  turret.add(cmdLens);

  const hatch = new T.Mesh(loftCyl(M, 0.32, 0.30, 0.10, 12, { baseZero: true }), mat.winterCamo);
  hatch.position.set(0.28, 0.78, -0.24);
  hatch.name = 'commander_hatch';
  turret.add(hatch);

  for (const ax of [-.30,.30]) {
    const whip = new T.Mesh(loftCyl(M, 0.007, 0.004, 1.34, 12, { baseZero: true }), mat.gunmetal);
    whip.position.set(ax, 0.76, -0.78);
    whip.name = ax < 0 ? 'turret_ant_L' : 'turret_ant_R';
    turret.add(whip);
  }

  // Gun Pitch Assembly (30mm Autocannon + Recuperator + Perforated Muzzle Brake + Coax MG)
  const gunPivot = new T.Group();
  gunPivot.scale.setScalar(1/.91);
  gunPivot.name = 'ifv_gun_pivot';
  gunPivot.position.set(0, 0.44, 0.94);
  turret.add(gunPivot);

  const mantlet = new T.Mesh(panel(M,.56,.38,.42,36), mat.darkMetal);
  mantlet.name = 'ifv_mantlet';
  gunPivot.add(mantlet);

  const jacket = new T.Mesh(loftCyl(M, 0.088, 0.078, 0.76, 12, { baseZero: true }), mat.darkMetal);
  jacket.rotation.x = Math.PI * 0.5;
  jacket.position.set(0, 0.02, 0.12);
  jacket.name = 'ifv_30mm_jacket';
  gunPivot.add(jacket);

  const slide = new T.Group();
  slide.name = 'barrel_slide';
  gunPivot.add(slide);
  const barrel = new T.Mesh(openTube(T,M,.047,.031,.015,2.47,32),mat.bore);
  barrel.rotation.x = Math.PI * 0.5;
  barrel.position.set(0, 0.02, 0.24);
  barrel.name = 'ifv_30mm_barrel';
  slide.add(barrel);

  const brake = new T.Mesh(openTube(T,M,.052,.047,.023,.25,32),mat.bore);
  brake.rotation.x = Math.PI/2;
  brake.position.set(0,.02,2.695);
  brake.name = 'ifv_muzzle_brake';
  slide.add(brake);

  const coax = new T.Mesh(openTube(T,M,.024,.02,.009,.95),mat.bore);
  coax.rotation.x = Math.PI * 0.5;
  coax.position.set(-0.18, 0.02, 0.15);
  coax.name = 'ifv_coax_mg';
  gunPivot.add(coax);

  lampSeats(T,M,chassis,'ifv');
  root.userData.rig = { slide, elevate:mountGun(T,M,gunPivot,.28,.088), chassis, turret, gunPivot, wheels };
  return root;
};

REGISTRY.poseIFV = function poseIFV(root, opts) {
  const o = opts || {};
  const rig = root.userData.rig;
  if (!rig) return;
  rig.turret.rotation.y = o.turretYaw || 0;
  rig.gunPivot.rotation.x = -(o.gunPitch || 0);
  rig.elevate();
  rig.slide.position.z = -Math.max(0,Math.min(1,o.recoil || 0))*.20;
  const spin = o.wheelSpin || 0;
  const steer = o.steer || 0;
  for (const w of rig.wheels) {
    w.mesh.rotation.x = spin;
    w.pivot.rotation.y = w.steerable ? steer : 0;
  }
  rig.chassis.position.y = o.bounce || 0;
};
