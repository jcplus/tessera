// High-Detail Tracked Command APC ("V412") — Battalion Comms Carrier
// Forward = +Z, Up = +Y, Units = meters.

REGISTRY.makeCommandAPC = function makeCommandAPC(T, M) {
  const { loftBox, loftCyl, makeCurvedShield, makeTrackPod, makeStencilPlate, rectProfile, getMaterials } = REGISTRY.helpers;
  const mat = getMaterials(T, M);
  const root = new T.Group();
  root.name = 'command_apc';

  // 1. Dual Detailed Tracked Suspension Pods + Armored Mud Fenders
  for (const side of [-1, 1]) {
    const sTag = side < 0 ? 'L' : 'R';
    const pod = makeTrackPod(T, M, 6.4, 0.98, 0.64, mat.rubber, mat.rim, mat.darkMetal, 'track_' + sTag);
    pod.position.set(side * 1.30, 0.49, -0.05);
    root.add(pod);
    if(side===1) hardware(T,root,'suspension_rails',railSection(M,0.64*.31,0.98*.24,6.4*.805),mat.mechJoint,
      [-1,1].map(s=>[s*(1.3-0.64*.526),0.98*.65,pod.position.z,Math.PI/2]));

    const fender = new T.Mesh(loftBox(M, 0.68, 0.12, 6.65, { chamfer: 0.10 }), mat.winterCamo);
    fender.position.set(side * 1.32, 1.04, -0.04);
    fender.name = 'fender_' + sTag;
    root.add(fender);
  }

  // 2. High-Volume Sloped Command Hull
  const hullGeo = armorLoft(M,[
    { center: [0, 0.68, -0.10], radii: [1.34, 3.25] },
    { center: [0, 1.38,  0.14], radii: [1.58, 3.62] },
    { center: [0, 2.26, -0.34], radii: [1.44, 2.88] },
    { center: [0, 2.50, -0.44], radii: [1.34, 2.70] }
  ], { segments: 12, caps: [true, true], profile: rectProfile(0.14) });
  const hull = new T.Mesh(hullGeo, mat.winterCamo);
  hull.name = 'apc_hull';
  root.add(hull);
  snowLoad(T,M,root,2.47,4.83,.119,0,2.5,-.42,9,48);
  for (const side of [-1,1]) {
    hardware(T,root,'radio_vents_'+side,loftBox(M,.1,.04,.84),mat.darkMetal,
      Array.from({length:10},(_,i)=>[side*(1.57-i*.013),1.44+i*.069,-2.28,0,0,.32*side]));
  }

  // Stamped double-sided curved armored windshield visor & front glacis deflector (pressing)
  const visor = new T.Mesh(makeCurvedShield(M, 2.42, 0.42, 0.14, 0.055, 10, 6), mat.darkMetal);
  visor.position.set(0, 2.36, 2.54);
  visor.rotation.x = -Math.PI * 0.42;
  visor.name = 'windshield_visor';
  root.add(visor);

  const glacisShield = new T.Mesh(makeCurvedShield(M, 2.58, 0.92, 0.12, 0.06, 10, 6), mat.winterCamo);
  glacisShield.position.set(0, 1.32, 3.44);
  glacisShield.rotation.x = -0.35;
  glacisShield.name = 'front_glacis_stamped';
  root.add(glacisShield);

  for (let i = 0; i < 4; i++) {
    const wx = -0.84 + i * 0.56;
    const frame = new T.Mesh(loftBox(M, 0.52, 0.62, 0.10, { chamfer: 0.08 }), mat.darkMetal);
    frame.position.set(wx, 1.94, 2.66);
    frame.rotation.x = -0.44;
    frame.name = 'windshield_frame_' + i;
    root.add(frame);

    const pane = new T.Mesh(loftBox(M, 0.44, 0.52, 0.12, { chamfer: 0.06 }), mat.windshield);
    pane.position.set(wx, 1.94, 2.68);
    pane.rotation.x = -0.44;
    pane.name = 'windshield_pane_' + i;
    root.add(pane);
  }

  // Front Headlights & Tow Bumper
  const bumper = new T.Mesh(loftBox(M, 2.62, 0.28, 0.32, { chamfer: 0.12 }), mat.darkMetal);
  bumper.position.set(0, 1.12, 3.68);
  bumper.name = 'apc_bumper';
  root.add(bumper);

  // Side V412 Stencils, Armored Vision Slits & External Equipment Lockers
  for (const side of [-1, 1]) {
    const sTag = side < 0 ? 'L' : 'R';
    const plate = makeStencilPlate(T, M, 1.30, 0.64, 0.06, mat.stencilV412, 'stencil_' + sTag);
    plate.position.set(side * 1.56, 1.72, 0.38);
    root.add(plate);

    for (let k = 0; k < 3; k++) {
      const port = new T.Mesh(loftBox(M, 0.10, 0.24, 0.40, { chamfer: 0.1 }), mat.darkMetal);
      port.position.set(side * 1.50, 2.02, -0.82 - k * 0.72);
      port.name = `side_port_${sTag}_${k}`;
      root.add(port);
    }

    const locker = new T.Mesh(loftBox(M, 0.24, 0.52, 1.15, { chamfer: 0.12 }), mat.oliveArmor);
    locker.position.set(side * 1.56, 1.38, -1.68);
    locker.name = 'side_locker_' + sTag;
    root.add(locker);
  }

  // 3. Full-Length Tubular Roof Rack Cage + Crossbars + Strapped Field Generator & Crates
  const railH = 2.82;
  for (const side of [-1, 1]) {
    const sTag = side < 0 ? 'L' : 'R';
    const topRail = new T.Mesh(loftCyl(M, 0.036, 0.036, 5.05, 8), mat.darkMetal);
    topRail.rotation.x = Math.PI * 0.5;
    topRail.position.set(side * 1.24, railH, -0.45);
    topRail.name = 'roof_rail_' + sTag;
    root.add(topRail);

    for (let p = 0; p < 6; p++) {
      const post = new T.Mesh(loftCyl(M, 0.028, 0.028, 0.38, 6, { baseZero: true }), mat.darkMetal);
      post.position.set(side * 1.24, 2.46, 1.95 - p * 0.96);
      post.name = `rail_post_${sTag}_${p}`;
      root.add(post);
    }
  }
  for (const rz of [1.95, -2.85]) {
    const cross = new T.Mesh(loftCyl(M, 0.034, 0.034, 2.48, 8), mat.darkMetal);
    cross.rotation.z = Math.PI * 0.5;
    cross.position.set(0, railH, rz);
    cross.name = rz > 0 ? 'roof_cross_front' : 'roof_cross_rear';
    root.add(cross);
  }

  // Roof-mounted generator unit + radio equipment cases
  const gen = new T.Mesh(loftBox(M, 0.92, 0.52, 1.04, { chamfer: 0.12 }), mat.oliveArmor);
  gen.position.set(-0.56, 2.74, 0.35);
  gen.name = 'roof_generator';
  root.add(gen);
  const radioCase = new T.Mesh(loftBox(M, 0.78, 0.44, 0.88, { chamfer: 0.12 }), mat.crateWood);
  radioCase.position.set(0.58, 2.70, 0.25);
  radioCase.name = 'roof_radio_case';
  root.add(radioCase);

  // 4. Rotating Battalion Comms Mast & Parabolic Satellite Dish
  const radarPivot = new T.Group();
  radarPivot.name = 'comms_radar_pivot';
  radarPivot.position.set(0, 2.50, -1.72);
  root.add(radarPivot);

  const mastBase = new T.Mesh(loftCyl(M, 0.22, 0.16, 0.38, 12, { baseZero: true }), mat.darkMetal);
  mastBase.name = 'comms_mast_base';
  radarPivot.add(mastBase);

  const mast = new T.Mesh(loftCyl(M, 0.095, 0.062, 2.15, 10, { baseZero: true }), mat.darkMetal);
  mast.name = 'comms_mast';
  radarPivot.add(mast);

  const dish = new T.Mesh(armorLoft(M,[
    { center: [0, 0.00, 0], radii: [0.16, 0.16] },
    { center: [0, 0.16, 0], radii: [0.64, 0.56] },
    { center: [0, 0.26, 0], radii: [0.60, 0.52] }
  ], { segments: 16, caps: [true, true] }), mat.mechArmor);
  dish.rotation.x = Math.PI * 0.36;
  dish.position.set(0, 1.88, 0.20);
  dish.name = 'sat_dish';
  radarPivot.add(dish);

  const feedHorn = new T.Mesh(loftCyl(M, 0.036, 0.026, 0.44, 8, { baseZero: true }), mat.gunmetal);
  feedHorn.rotation.x = Math.PI * 0.36;
  feedHorn.position.set(0, 1.98, 0.38);
  feedHorn.name = 'sat_feedhorn';
  radarPivot.add(feedHorn);

  // Dual tall battalion whip antennas
  for (const sx of [-1.05, 1.05]) {
    const ant = new T.Mesh(loftCyl(M, 0.020, 0.007, 2.95, 6, { baseZero: true }), mat.gunmetal);
    ant.position.set(sx, 2.50, -2.55);
    ant.name = sx < 0 ? 'apc_ant_L' : 'apc_ant_R';
    root.add(ant);
  }

  lampSeats(T,M,root,"cmdapc");
  root.userData.rig = { radarPivot };
  return root;
};

REGISTRY.poseCommandAPC = function poseCommandAPC(root, opts) {
  const o = opts || {};
  const rig = root.userData.rig;
  if (!rig) return;
  rig.radarPivot.rotation.y = o.radarYaw || 0;
};
