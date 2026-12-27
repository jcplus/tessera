// High-Detail 8x8 Heavy Ammo Truck & Arctic Scout Mini-Tractor
// Forward = +Z, Up = +Y, Units = meters.

REGISTRY.makeAmmoTruck = function makeAmmoTruck(T, M) {
  const { loftBox, loftCyl, makeWheelMesh, getMaterials } = REGISTRY.helpers;
  const mat = getMaterials(T, M);
  const root = new T.Group();
  root.name = 'ammo_truck_8x8';

  // 1. Twin Heavy Chassis Frame Rails + Crossmembers + Side Fuel Tanks
  for (const sx of [-0.52, 0.52]) {
    const rail = new T.Mesh(loftBox(M, 0.22, 0.36, 8.35, { chamfer: 0.08 }), mat.darkMetal);
    rail.position.set(sx, 1.06, 0);
    rail.name = sx < 0 ? 'chassis_rail_L' : 'chassis_rail_R';
    root.add(rail);

    const tank = new T.Mesh(loftBox(M, 0.44, 0.52, 1.32, { chamfer: 0.14 }), mat.oliveArmor);
    tank.position.set(sx * 2.05, 1.02, -0.18);
    tank.name = sx < 0 ? 'fuel_tank_L' : 'fuel_tank_R';
    root.add(tank);
  }

  // 2. Armored Cab-Over-Engine Forward Cabin (Split Windshield, Grille Slats, Mirrors, Steps, Bumper)
  const cab = new T.Mesh(M.ProfileLoft([[-.96,1.15,1.08,0],[-.88,1.28,1.22,0],[-.56,1.28,1.22,0],
    [-.47,1.24,1.18,0],[-.38,1.28,1.22,0],[.62,1.24,1.19,-.05],[.83,1.2,1.16,-.09],
    [.92,1.19,1.14,-.1],[.96,1.12,1.06,-.1]].map(([y,w,d,z])=>({center:[0,y,z],radii:[w,d]})),{segments:32,profile:rectProfile(.145)}), mat.winterCamo);
  cab.position.set(0, 2.18, 2.76);
  cab.name = 'truck_cab';
  root.add(cab);
  snowLoad(T,M,root,2.18,2.02,.088,-.02,3.14,2.67,8);

  // Split armored windshield + sun visor
  const visor = new T.Mesh(loftBox(M, 2.26, 0.10, 0.32, { chamfer: 0.08 }), mat.darkMetal);
  visor.position.set(0, 2.94, 3.96);
  visor.rotation.x = 0.22;
  visor.name = 'cab_visor';
  root.add(visor);

  for (const sx of [-0.54, 0.54]) {
    const pane = new T.Mesh(loftBox(M, 0.96, 0.62, 0.10, { chamfer: 0.08 }), mat.windshield);
    pane.position.set(sx, 2.54, 3.94);
    pane.rotation.x = -0.12;
    pane.name = sx < 0 ? 'cab_glass_L' : 'cab_glass_R';
    root.add(pane);

    // Side wing mirrors + boarding step
    const mirror = new T.Mesh(loftBox(M, 0.10, 0.36, 0.16, { chamfer: 0.08 }), mat.darkMetal);
    mirror.position.set(sx * 2.68, 2.42, 3.55);
    mirror.name = sx < 0 ? 'mirror_L' : 'mirror_R';
    root.add(mirror);

    const hl = new T.Mesh(loftCyl(M, 0.10, 0.10, 0.08, 10), mat.searchlightBulb);
    hl.rotation.x = Math.PI * 0.5;
    hl.position.set(sx * 1.75, 1.56, 4.02);
    hl.name = sx < 0 ? 'truck_hl_L' : 'truck_hl_R';
    root.add(hl);
  }

  const arms = [-1,1].flatMap(s=>[2.30,2.54].map(y=>[s*1.314,y,3.55,0,0,Math.PI/2]));
  hardware(T,root,'mirror_stays',loftCyl(M,.024,.024,.30,20),mat.mechDark,arms);
  hardware(T,root,'mirror_plates',loftBox(M,.054,.315,.14),mat.rim,
    [-1,1].map(s=>[s*1.22,2.42,3.55]));
  hardware(T,root,'step_brackets',loftBox(M,.19,.25,.125),mat.rim,
    [-1,1].flatMap(s=>[1.83,2.30].map(z=>[s*1.22,1.19,z])));
  hardware(T,root,'side_steps',loftBox(M,.39,.058,.764),mat.mechDark,
    [-1,1].map(s=>[s*1.33,1.08,2.065]));

  // Front armored radiator grille slats & heavy bumper
  for (let g = 0; g < 4; g++) {
    const slat = new T.Mesh(loftBox(M, 1.46, 0.07, 0.08, { chamfer: 0.06 }), mat.darkMetal);
    slat.position.set(0, 1.56 + g * 0.14, 4.00);
    slat.name = 'grille_slat_' + g;
    root.add(slat);
  }

  const bumper = new T.Mesh(loftBox(M, 2.72, 0.46, 0.52, { chamfer: 0.14 }), mat.darkMetal);
  bumper.position.set(0, 1.12, 4.12);
  bumper.name = 'cab_bumper';
  root.add(bumper);

  // Roof observation hatch & spare tire rack behind cab
  const roofHatch = new T.Mesh(loftCyl(M, 0.32, 0.30, 0.10, 12, { baseZero: true }), mat.oliveArmor);
  roofHatch.position.set(0.55, 3.12, 2.65);
  roofHatch.name = 'cab_roof_hatch';
  root.add(roofHatch);

  // 3. Flatbed Cargo Deck + Stake Sides + Strapped Munitions Crates, Artillery Rocket Tubes & Drums
  const bed = new T.Mesh(loftBox(M, 2.64, 0.24, 5.55, { chamfer: 0.08 }), mat.oliveArmor);
  bed.position.set(0, 1.34, -1.36);
  bed.name = 'cargo_flatbed';
  root.add(bed);

  for (const side of [-1, 1]) {
    const sTag = side < 0 ? 'L' : 'R';
    const wall = new T.Mesh(loftBox(M, 0.10, 0.72, 5.45, { chamfer: 0.08 }), mat.winterCamo);
    wall.position.set(side * 1.28, 1.78, -1.36);
    wall.name = 'bed_wall_' + sTag;
    root.add(wall);
    // Vertical stake ribs
    for (let st = 0; st < 5; st++) {
      const rib = new T.Mesh(loftBox(M, 0.14, 0.78, 0.10, { chamfer: 0.06 }), mat.darkMetal);
      rib.position.set(side * 1.30, 1.78, 1.15 - st * 1.25);
      rib.name = `bed_rib_${sTag}_${st}`;
      root.add(rib);
    }
  }

  // Munitions crates + hazard bands + artillery shell canisters
  const cratePositions = [
    [-0.56, 2.02,  0.58], [ 0.56, 2.02,  0.58],
    [-0.56, 2.02, -0.88], [ 0.56, 2.02, -0.88],
    [ 0.00, 2.74,  0.32], [ 0.00, 2.74, -0.96]
  ];
  cratePositions.forEach(([x, y, z], idx) => {
    const crate = new T.Mesh(M.ProfileLoft([[-.36,.95],[-.34,1],[-.26,1],[-.24,.954],[.21,.954],[.226,1],[.27,1],[.28,.975],[.305,1],[.35,1],[.36,.97]]
      .map(([v,k])=>({center:[0,v,0],radii:[.52*k,.64*k]})),{segments:18,profile:rectProfile(.095)}), mat.crateWood);
    crate.position.set(x, y, z);
    crate.name = 'ammo_crate_' + idx;
    root.add(crate);
    const top = idx>=4;
    snowLoad(T,M,root,top?.98:.43,1.15,top?.105:.057,x+(top?0:Math.sign(x)*.263),y+.36,z,idx,16);

    const band = new T.Mesh(loftBox(M, 1.08, 0.11, 1.31, { chamfer: 0.04 }), mat.hazardYellow);
    band.position.set(x, y + 0.08, z);
    band.name = 'ammo_hazard_band_' + idx;
    root.add(band);
  });

  // Rear propellant drums
  for (let d = 0; d < 3; d++) {
    const drum = new T.Mesh(loftCyl(M, 0.32, 0.32, 0.98, 12), mat.oliveArmor);
    drum.position.set(-0.74 + d * 0.74, 1.94, -2.92);
    drum.name = 'propellant_drum_' + d;
    root.add(drum);
    snowLoad(T,M,root,.49,.49,.069,drum.position.x,2.43,-2.92,11+d,16);
  }

  // 4. 8 Heavy Lugged Military Tires across 4 Axles + Differentials
  const wheelZ = [2.88, 1.16, -1.48, -3.14];
  const wheels = [];
  for (let a = 0; a < 4; a++) {
    const axle = new T.Mesh(loftCyl(M, 0.12, 0.12, 2.44, 8), mat.darkMetal);
    axle.rotation.z = Math.PI * 0.5;
    axle.position.set(0, 0.68, wheelZ[a]);
    axle.name = 'truck_axle_' + a;
    root.add(axle);

    for (const side of [-1, 1]) {
      const sTag = side < 0 ? 'L' : 'R';
      const pivot = new T.Group();
      pivot.position.set(side * 1.30, 0.68, wheelZ[a]);
      pivot.name = `truck_wheel_pivot_${a}_${sTag}`;
      const w = makeWheelMesh(T, M, 0.68, 0.48, mat.rubber, mat.rim, mat.darkMetal, `truck_wheel_${a}_${sTag}`);
      pivot.add(w);
      root.add(pivot);
      wheels.push({ pivot, mesh: w, steerable: a < 2 });
    }
  }

  lampSeats(T,M,root,"truck");
  root.userData.rig = { wheels };
  return root;
};

REGISTRY.poseAmmoTruck = function poseAmmoTruck(root, opts) {
  const o = opts || {};
  const rig = root.userData.rig;
  if (!rig) return;
  const spin = o.wheelSpin || 0;
  const steer = o.steer || 0;
  for (const w of rig.wheels) {
    w.mesh.rotation.x = spin;
    w.pivot.rotation.y = w.steerable ? steer : 0;
  }
};

// High-Detail Open-Top Tracked Arctic Mini-Tractor
// Compact tracked snow-tractor with sloped front hood, handlebars, saddle seat for rider,
// rear gear rack, radio pack & tall whip antenna.
REGISTRY.makeScoutTractor = function makeScoutTractor(T, M) {
  const { loftBox, loftCyl, makeCurvedShield, makeTrackPod, rectProfile, getMaterials } = REGISTRY.helpers;
  const mat = getMaterials(T, M);
  const root = new T.Group();
  root.name = 'scout_tractor';

  // Dual low-slung tracked pods with roadwheels & sprockets
  for (const side of [-1, 1]) {
    const sTag = side < 0 ? 'L' : 'R';
    const pod = makeTrackPod(T, M, 2.85, 0.56, 0.36, mat.rubber, mat.rim, mat.darkMetal, 'scout_track_' + sTag);
    pod.position.set(side * 0.68, 0.28, 0);
    root.add(pod);
    if(side===1) hardware(T,root,'suspension_rails',railSection(M,0.36*.31,0.56*.24,2.85*.805),mat.mechJoint,
      [-1,1].map(s=>[s*(0.68-0.36*.526),0.56*.65,pod.position.z,Math.PI/2]));

    const fender = new T.Mesh(loftBox(M,.4,.08,2.95,{chamfer:.08,segments:24}), mat.winterCamo);
    fender.position.set(side * 0.68, 0.62, 0);
    fender.name = 'scout_fender_' + sTag;
    root.add(fender);
  }

  // Lower chassis tub
  const tub = new T.Mesh(armorLoft(M,[
    { center: [0, 0.34,  0.00], radii: [0.54, 1.32] },
    { center: [0, 0.66,  0.04], radii: [0.64, 1.44] },
    { center: [0, 0.80, -0.02], radii: [0.58, 1.36] }
  ], { segments: 12, caps: [true, true], profile: rectProfile(0.18) }), mat.winterCamo);
  // Undercut the cowling on both sides to clear the shins and heel pockets.
  const lip = tub.geometry.attributes.position;
  for(let i=0;i<lip.count;i++){
    const d = (lip.getZ(i)-.335)/.43;
    const k = Math.max(0,Math.min(1,(lip.getY(i)-.61)/.132));
    lip.setX(i,lip.getX(i)*(1-.31*k*Math.exp(-d*d*d*d)));
  }
  tub.geometry.computeVertexNormals();
  tub.name = 'scout_chassis_tub';
  root.add(tub);

  // Sloped front engine nose hood + stamped double-sided snow cowling
  const hood = new T.Mesh(panel(M,.883,.52,1.04,32,-.107), mat.winterCamo);
  hood.position.set(0, 1.02, 0.76);
  hood.name = 'scout_engine_hood';
  root.add(hood);
  snowLoad(T,M,root,.51,.62,.043,0,1.28,.68,6,16);

  const cowl = new T.Mesh(makeCurvedShield(M, 0.96, 0.52, 0.12, 0.045, 8, 6), mat.winterCamo);
  cowl.position.set(0, 1.18, 1.14);
  cowl.rotation.x = -0.58;
  cowl.name = 'scout_stamped_cowl';
  root.add(cowl);

  // Front brush bumper & dual headlights
  const bumper = new T.Mesh(loftBox(M, 1.48, 0.18, 0.20, { chamfer: 0.10 }), mat.darkMetal);
  bumper.position.set(0, 0.54, 1.50);
  bumper.name = 'scout_front_bumper';
  root.add(bumper);

  for (const sx of [-0.42, 0.42]) {
    const hl = new T.Mesh(loftCyl(M, 0.068, 0.068, 0.07, 12), mat.searchlightBulb);
    hl.rotation.x = Math.PI * 0.5;
    hl.position.set(sx, 0.86, 1.32);
    hl.name = sx < 0 ? 'scout_hl_L' : 'scout_hl_R';
    root.add(hl);

    const tl = new T.Mesh(loftBox(M, 0.14, 0.10, 0.08, { chamfer: 0.12 }), mat.tailRed);
    tl.position.set(sx * 1.34, .748, -1.485);
    tl.name = sx < 0 ? 'scout_tl_L' : 'scout_tl_R';
    root.add(tl);
  }

  // Steerable Handlebar / Steering Column
  const turret = new T.Group();
  turret.name = 'scout_steering_column';
  turret.position.set(0, 1.18, 0.38);
  root.add(turret);

  const stem = new T.Mesh(loftCyl(M, 0.036, 0.032, 0.34, 8, { baseZero: true }), mat.darkMetal);
  stem.rotation.x = -0.35;
  stem.name = 'scout_stem';
  turret.add(stem);

  const bar = new T.Mesh(loftCyl(M, 0.024, 0.024, 0.76, 8), mat.gunmetal);
  bar.rotation.z = Math.PI * 0.5;
  bar.position.set(0, 0.30, -0.12);
  bar.name = 'scout_handlebar';
  turret.add(bar);

  hardware(T,root,'scout_light_saddles',loftBox(M,.203,.114,.235,{segments:18}),mat.winterCamo,
    [-1,1].map(s=>[s*.42,.765,1.262]));
  hardware(T,turret,'steering_grips',loftCyl(M,.036,.036,.187,20),mat.rubber,
    [-1,1].map(s=>[s*.285,.30,-.12,0,0,Math.PI/2]));
  // Driver saddle seat
  const seat = new T.Mesh(panel(M,.438,.16,.56,20), mat.gearDark);
  seat.position.set(0, 0.88, -0.12);
  seat.name = 'scout_saddle';
  root.add(seat);

  // Rear cargo rack with radio crate, fuel jerrycan & tall whip antenna
  const rack = new T.Mesh(M.ProfileLoft([[-.13,.86],[-.102,.94],[-.074,.944],[.023,.87],[.038,.99],[.098,1],[.119,.97],[.13,.93]]
    .map(([y,k])=>({center:[0,y,0],radii:[.53*k,.39*k]})),{segments:24,profile:rectProfile(.18)}), mat.mechDark);
  rack.position.set(0, 0.925, -0.96);
  rack.name = 'scout_rear_rack';
  root.add(rack);

  const crate = new T.Mesh(panel(M,.56,.42,.52,22), mat.oliveArmor);
  crate.position.set(-0.22, 1.24, -0.98);
  crate.name = 'scout_radio_pack';
  root.add(crate);
  snowLoad(T,M,root,.34,.36,.057,-.22,1.45,-.98,2,16);

  const jerry = new T.Mesh(panel(M,.24,.44,.36,22), mat.crateWood);
  jerry.position.set(0.32, 1.24, -0.98);
  jerry.name = 'scout_jerrycan';
  root.add(jerry);

  const ant = new T.Mesh(loftCyl(M, 0.016, 0.007, 2.25, 6, { baseZero: true }), mat.gunmetal);
  ant.position.set(-.414,1.286,-1.134);
  ant.name = 'scout_antenna';
  root.add(ant);

  const mounts = [-1,1].map(s=>[s*.563,.744,-1.372]);
  hardware(T,root,'rear_lamp_castings',loftBox(M,.205,.167,.196,{segments:20,topScale:.91}),mat.darkMetal,mounts);
  hardware(T,root,'rear_lamp_feet',loftBox(M,.214,.065,.266,{segments:16}),mat.winterCamo,
    mounts.map(([x])=>[x,.665,-1.313]));
  // The recessed floor lies on the fender. Curved sidewalls open at the heel.
  const well = pressing(M,Array.from({length:13},(_,i)=>{
    const v = i/12;
    return Array.from({length:11},(_,j)=>{
      const u = (j-5)/5;
      return [u*(.163-.028*v),.076*u**4*(1-v**4)+.054*v**5+.002*Math.cos(i*Math.PI),v*.588-.294];
    });
  }),[0,-.023,0]);
  hardware(T,root,'boot_wells',well,mat.rubber,[-1,1].map(s=>[s*.651,.677,.366]));
  hardware(T,root,'well_sill',loftCyl(M,.021,.019,.545,20),mat.rim,
    [-1,1].map(s=>[s*.795,.741,.343,Math.PI/2]));
  lampSeats(T,M,root,"scout");
  root.userData.rig = { turret };
  return root;
};

REGISTRY.poseScoutTractor = function poseScoutTractor(root, opts) {
  const o = opts || {};
  const rig = root.userData.rig;
  if (!rig) return;
  rig.turret.rotation.y = o.turretYaw || 0;
};
