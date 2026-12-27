// Automated 3D Model Validation Suite for Caligo Tempestas (Hard minTriangles + 56-Bone Gate)
// Run via: node modeling/check.mjs check.mjs
import './models.js';

function countTriangles(root) {
  let tris = 0;
  root.traverse(o => {
    if (!o.isMesh || !o.geometry) return;
    const g = o.geometry;
    tris += (g.index ? g.index.count : g.attributes.position.count) / 3 * (o.isInstancedMesh ? o.count : 1);
  });
  return Math.round(tris);
}

function assertMinTriangles(name, root, minTris) {
  const actual = countTriangles(root);
  if (actual < minTris) {
    throw new Error(`${name}: triangle count ${actual} is below hard floor minTriangles=${minTris}`);
  }
}

function assertBones(name, root, minBones) {
  let maxBones = 0;
  root.traverse(o => {
    if (o.isSkinnedMesh && o.skeleton) maxBones = Math.max(maxBones, o.skeleton.bones.length);
  });
  if (maxBones < minBones) {
    throw new Error(`${name}: SkinnedMesh bone count ${maxBones} is below hard floor ${minBones}`);
  }
}

export default (T, M) => {
  const CM = globalThis.CaligoModels;
  const cases = [
    {
      name: 'warhorse-mech',
      root: CM.makeWarhorseMech(T, M),
      minTriangles: 113000,
      limits: { triangles: 115000, calls: 170 },
      dynamic: true,
      poses: {
        stand:    r => CM.poseWarhorse(r, { stance: 'stand', mastHeight: 2.1, turretYaw: 0.45, gunPitch: -0.18, recoil: 0, walkPhase: 0 }),
        allFours: r => CM.poseWarhorse(r, { stance: 'allFours', mastHeight: 1.5, turretYaw: -0.55, gunPitch: 0.12, recoil: 0.35, walkPhase: 0 }),
        prone:    r => CM.poseWarhorse(r, { stance: 'prone', mastHeight: 2.2, turretYaw: 0.25, gunPitch: -0.05, recoil: 0, walkPhase: 0 }),
        crawl:    r => CM.poseWarhorse(r,{scanTime:13,climb:.5,brace:0,snowSink:.107}),
        rise:     r => CM.poseWarhorse(r,{scanTime:15,climb:2.6,brace:.63,snowSink:.107}),
        brace:    r => CM.poseWarhorse(r, {scanTime:0}),
        settle:   r => CM.poseWarhorse(r, {scanTime:1}),
        walkStep: r => CM.poseWarhorse(r, { stance: 'stand', mastHeight: 1.0, turretYaw: 0.1, gunPitch: 0, recoil: 0, walkPhase: 1.57 })
      }
    },
    {
      name: 'ifv-8x8',
      root: CM.makeIFV(T, M, 'V214'),
      minTriangles: 183000,
      limits: { triangles: 195000, calls: 165 },
      dynamic: true,
      poses: {
        battery:   r => CM.poseIFV(r, { gunPitch:.19, recoil:1 }),
        leadRear:  r => CM.poseIFV(r, { turretYaw: 2.331, gunPitch: .232, wheelSpin: .8 }),
        leadPan:   r => CM.poseIFV(r, { turretYaw: 1.718, gunPitch: .271, wheelSpin: 2.4 }),
        secondPan: r => CM.poseIFV(r, { turretYaw:.45, gunPitch:.368, wheelSpin:3 }),
        turretAim: r => CM.poseIFV(r, { turretYaw: 0.85, gunPitch: 0.28, wheelSpin: 1.4, steer: 0.22, bounce: 0.06 }),
        reverse:   r => CM.poseIFV(r, { turretYaw: -1.1, gunPitch: -0.08, wheelSpin: -2.1, steer: -0.18, bounce: -0.04 })
      }
    },
    {
      name: 'command-apc',
      root: CM.makeCommandAPC(T, M),
      minTriangles: 70000,
      limits: { triangles: 80000, calls: 105 },
      dynamic: true,
      poses: {
        radarSweep: r => CM.poseCommandAPC(r, { radarYaw: 1.6 })
      }
    },
    {
      name: 'supertank-mbt',
      root: CM.makeSupertank(T, M),
      minTriangles: 173000,
      limits: { triangles: 180000, calls: 116 },
      dynamic: true,
      poses: {
        battery: r => CM.poseSupertank(r,{gunPitch:.21,recoil:1}),
        searchlightHigh: r => CM.poseSupertank(r, { turretYaw: 0.72, gunPitch: 0.32, searchlightPitch: 0.42 }),
        flankAim:        r => CM.poseSupertank(r, { turretYaw: -1.25, gunPitch: 0.14, searchlightPitch: 0.18 })
      }
    },
    {
      name: 'ammo-truck-8x8',
      root: CM.makeAmmoTruck(T, M),
      minTriangles: 172000,
      limits: { triangles: 180000, calls: 142 },
      dynamic: true,
      poses: {
        rolling: r => CM.poseAmmoTruck(r, { wheelSpin: 1.8, steer: 0.16 })
      }
    },
    {
      name: 'scout-tractor',
      root: CM.makeScoutTractor(T, M),
      minTriangles: 47000,
      limits: { triangles: 48000, calls: 65 },
      dynamic: true,
      poses: {
        gunSweep: r => CM.poseScoutTractor(r, { turretYaw: 0.9 })
      }
    },
    {
      name: 'winter-infantry',
      root: CM.makeInfantry(T, M),
      minTriangles: 60000,
      minBones: 55,
      limits: { triangles: 72000, calls: 78 },
      dynamic: true,
      poses: {
        seated:       r => CM.poseInfantry(r, { mode: 'seated', phase: 0 }),
        leanLeft:     r => CM.poseInfantry(r, { mode: 'seated', lean: -.128, bend: .14 }),
        leanRight:    r => CM.poseInfantry(r, { mode: 'seated', lean: .185, bend: -.022 }),
        driving:      r => CM.poseInfantry(r, { mode: 'driving', phase: 0 }),
        turretCrouch: r => CM.poseInfantry(r, { mode: 'turretCrouch', phase: 0 }),
        running:      r => CM.poseInfantry(r, { mode: 'running', phase: 1.4 }),
        aiming:       r => CM.poseInfantry(r, { mode: 'aiming', phase: 0 })
      }
    },
    {
      name: 'basalt-rock',
      root: CM.makeBasaltRock(T, M, 101),
      minTriangles: 8000,
      limits: { triangles: 12000, calls: 8 },
      dynamic: false
    },
    {
      name: 'road-marker-pole',
      root: CM.makeRoadMarkerPole(T, M),
      minTriangles: 1050,
      limits: { triangles: 1100, calls: 5 },
      dynamic: false
    },
    {
      name: 'valley-bridge',
      root: CM.makeValleyBridge(T, M),
      minTriangles: 35000,
      limits: { triangles: 40000, calls: 75 },
      dynamic: false
    },
    {
      name: 'scatter-mine',
      root: CM.makeScatterMine(T, M),
      minTriangles: 1500,
      limits: { triangles: 2200, calls: 10 },
      dynamic: false
    }
  ];

  const infantry = cases.find(c=>c.name==='winter-infantry');
  infantry.poses.rideUp   = r=>CM.poseInfantry(r,{mode:'seated',sway:1,lean:-.128,bend:.089});
  infantry.poses.rideDown = r=>CM.poseInfantry(r,{mode:'seated',sway:-1,lean:-.128,bend:.003});
  cases.push({...infantry,name:'greatcoat',root:CM.makeInfantry(T,M,true),poses:{
    ...infantry.poses,
    coatUp:   r=>CM.poseInfantry(r,{mode:'seated',sway:1,lean:.185,bend:.178}),
    coatDown: r=>CM.poseInfantry(r,{mode:'seated',sway:-1,lean:.185,bend:.092})
  }});
  cases.push({name:'alpine-ranges',root:CM.ranges(T,M),minTriangles:55296,limits:{triangles:55296,calls:1},dynamic:false});
  cases.push({name:'snow-aggregate',root:CM.snowPieces(T,M,1),minTriangles:100,limits:{triangles:100,calls:1},dynamic:false});
  for(const i of [0,1,2]){
    cases.push({name:'fracture-shard-'+i,root:CM.fractureShard(T,M,i),minTriangles:168,
      limits:{triangles:168,calls:1},dynamic:false});
  }
  // Exercise the live idle solver, with both planted and freely moving chains.
  const world = part=>part.getWorldPosition(new T.Vector3());
  for(const c of cases.filter(c=>c.name==='winter-infantry'||c.name==='greatcoat')){
    for(const mode of ['aiming','driving','seated','turretCrouch']){
      for(const t of [0,1,3]){
        c.poses[mode+'Idle'+t] = root=>CM.poseInfantry(root,{mode,idleTime:t,idleId:0});
      }
      const unit = CM.makeInfantry(T,M,c.name==='greatcoat');
      const rig  = unit.userData.rig;
      const pose = t=>{
        c.poses[mode+'Idle'+t](unit);
        const b = rig.bones;
        return [b.head.getWorldQuaternion(new T.Quaternion()),...[b.handL,b.handR,b.footL,b.footR].map(world)];
      };
      const a = pose(0), b = pose(1), repeat = pose(0);
      if(a[0].angleTo(b[0])<.1 || a[0].angleTo(repeat[0])>1e-6) throw Error(mode+' idle missing or drifting');
      if(mode==='seated' || mode==='driving'){
        const parts = [rig.bones.lumbar,rig.bones.chest,rig.bones.footL,rig.bones.footR];
        const fixed = parts.map(p=>p.getWorldQuaternion(new T.Quaternion()));
        for(const t of [1,3,6,9,12]){
          CM.poseInfantry(unit,{mode,idleTime:t,idleId:0});
          if(parts.some((p,i)=>p.getWorldQuaternion(new T.Quaternion()).angleTo(fixed[i])>1e-6))
            throw Error(mode+' idle moved a seated body or leg');
        }
      }
      if(mode==='driving' && a.slice(1).some((p,i)=>p.distanceTo(b[i+1])>.002)) throw Error('rider contact drift');
      if(mode==='aiming' && a[3].distanceTo(b[3])>.001) throw Error('standing foot drift');
    }
  }
  const watch = CM.makeWarhorseMech(T,M);
  const padsAt = t=>{
    const pose = r=>CM.poseWarhorse(r,{idleTime:t,idleId:32,watch:true});
    cases[0].poses['watch'+t] = pose;
    pose(watch);
    return Object.values(watch.userData.rig.limbs).map(l=>world(l.foot));
  };
  const planted = padsAt(0), settled = padsAt(3);
  if(planted.some((v,i)=>v.distanceTo(settled[i])>.001)) throw Error('watch stance foot slip');
  const terrain = CM.valley(T,M);
  cases.push({
    name:'snow-valley', root:terrain.ground(), minTriangles:211000,
    limits:{triangles:214000,calls:1}, dynamic:true,
    poses:{
      bridgeApproach: ()=>terrain.recenter(-252),
      crossing:       ()=>terrain.recenter(0),
      endColumn:      ()=>terrain.recenter(132)
    }
  });
  for (const code of ['BDEV','V218']) {
    cases.push({...cases[1],name:'ifv-'+code,root:CM.makeIFV(T,M,code)});
  }
  for (const c of cases) {
    const tracks = c.root.children.filter(part=>part.userData.advance);
    if (tracks.length) {
      if (tracks.length!==2) throw Error(c.name+': expected two tracks');
      c.poses.rough = root=>{
        for(const track of tracks){
          const {wheels,pivots,pitch} = track.userData.runningGear;
          track.userData.advance(2.41,z=>.064*Math.sin(3*z+track.position.x));
          const y = wheels.map(w=>w.wheel.position.y);
          if(Math.max(...y)-Math.min(...y)<.034) throw Error('locked road wheels');
          if(pivots[0].distanceTo(pivots.at(-1))>1e-6) throw Error('open belt');
          const shoe = track.getObjectByName('track_shoes');
          const m = new T.Matrix4();
          for(let i=0;i<shoe.count;i++){
            const ratio = pivots[i].distanceTo(pivots[i+1])/pitch;
            if(ratio<.89 || ratio>1.09) throw Error(c.name+' stretched track link '+i+' '+ratio);
            shoe.getMatrixAt(i,m);
            for(const s of [-1,1]){
              const pin = new T.Vector3(0,0,s*pitch/2).applyMatrix4(m);
              if(pin.distanceTo(pivots[i+(s>0?1:0)])>.0001) throw Error('shoe pitch discontinuity');
            }
          }
          for(const {wheel,hub} of wheels){
            if(wheel.position.distanceTo(hub.position)>.0001) throw Error('unseated wheel hub');
          }
        }
      };
      c.poses.roll = root=>{
        for (const t of tracks) t.userData.advance(1.73);
      };
    }
  }
  for (const c of cases.filter(c=>c.name==='winter-infantry'||c.name==='greatcoat')) {
    const rig = c.root.userData.rig;
    for (const name of rig.lap ? ['coatUp','coatDown'] : ['rideUp','rideDown']) {
      c.poses[name](c.root);
      c.root.updateMatrixWorld(true);
      for (const hand of [rig.bones.handL,rig.bones.handR]) {
        const p = rig.rifle.worldToLocal(hand.getWorldPosition(new T.Vector3()));
        if(p.z*(hand===rig.bones.handR?-1:1)<.09 || new T.Vector3(0,1,0).applyQuaternion(rig.rifle.quaternion).y<.9) throw Error(name+' reversed carry');
        if (p.distanceTo(hand===rig.bones.handR ? new T.Vector3(0,-.044,-.121) : new T.Vector3(0,-.018,.148))>.005) throw Error(name+' grip outside receiver');
      }
    }
    CM.poseInfantry(c.root,{mode:'aiming'});
    c.root.updateMatrixWorld(true);
    for(const [hand,x,y,z] of [[rig.bones.handL,-.012,-.013,.105],[rig.bones.handR,.019,-.035,-.119]]) {
      const p = rig.rifle.worldToLocal(hand.getWorldPosition(new T.Vector3()));
      if(p.distanceTo(new T.Vector3(x,y,z))>.003) throw Error('wrist missed grip in aiming pose');
    }
    const butt = c.root.worldToLocal(rig.rifle.localToWorld(new T.Vector3(0,-.022,-.303)));
    if(butt.z<.08 || butt.x<.135) throw Error('stock behind shoulder');
    if (rig.lap?.visible) throw Error('Seated panel persisted after dismount');
    // Return a fresh bind pose for the shared deformation checks.
    c.root = CM.makeInfantry(T,M,!!rig.lap);
  }
  // Exercise the live two-link solver and check the moving end of every piston.
  const mech = cases.find(c=>c.name==='warhorse-mech').root;
  for(const t of [0,1.17,2.34,3.51]){
    CM.poseWarhorse(mech,{scanTime:t,ground:(x,z)=>.033*x+.019*z});
    mech.updateMatrixWorld(true);
    let planted = 0;
    for(const leg of Object.values(mech.userData.rig.limbs)){
      const pad = leg.foot.getWorldPosition(new T.Vector3());
      const gap = pad.y-.022-.033*pad.x-.019*pad.z;
      if(gap<-.001 || gap>.211) throw Error('pad penetration or excessive lift');
      if(gap<.001) planted++;
      const tip = leg.ankleRod.localToWorld(new T.Vector3(0,.56,0));
      if(tip.distanceTo(leg.foot.localToWorld(leg.anklePin.clone()))>.0001 || leg.ankleRod.position.y<0 || leg.ankleRod.position.y>.58) throw Error('ankle stroke');
      const end = leg.rod.localToWorld(new T.Vector3(0,.56,0));
      if(end.distanceTo(leg.knee.localToWorld(leg.lug.clone()))>.0001) throw Error('unseated piston');
    }
    if(planted!==3) throw Error('expected three load-bearing feet');
  }
  for(const [x,z] of [[-96,-12],[-24,-14],[34,-14]]){
    const ground = (dx,dz)=>terrain.terrainHeight(x-dx,z-dz)-terrain.terrainHeight(x,z);
    for(const climb of [0,.5,1.5,2.5,3.5,4]){
      CM.poseWarhorse(mech,{climb,scanTime:13+climb,brace:Math.min(1,climb/4),ground,snowSink:.107});
      let contacts=0;
      for(const limb of Object.values(mech.userData.rig.limbs)){
        const p = limb.foot.getWorldPosition(new T.Vector3());
        if(Math.abs(p.y+.085-ground(p.x,p.z))<.001) contacts++;
      }
      if(contacts<3) throw Error('ridge support lost');
    }
  }
  CM.poseWarhorse(mech,{});
  for(const c of cases.filter(c=>c.root.userData.rig?.wheels)){
    const root = c.root, wheels = root.userData.rig.wheels;
    const e = {mesh:root,type:c.name.startsWith('ifv-')?'ifv':'truck',x:0,z:0,travel:0,curSpeed:6};
    const road = (x,z)=>.072*Math.sin(z*1.63+x*1.11);
    CM.ride(e,road,.3);
    const ys = wheels.map(w=>w.pivot.position.y);
    if(Math.max(...ys)-Math.min(...ys)<.04 || Math.abs(root.rotation.x)+Math.abs(root.rotation.z)<.001) throw Error('inactive suspension');
    for(const {pivot} of wheels){
      const p = pivot.getWorldPosition(new T.Vector3());
      if(Math.abs(p.y-road(p.x,p.z)-(e.type==='ifv'?.62:.68))>.012) throw Error('wheel lost contact');
    }
    const response = ()=>Math.hypot(e.seatImpulse.lift,e.seatImpulse.pitch,e.seatImpulse.roll);
    if(!(response()>.0001)) throw Error('no passenger response to bumps');
    CM.ride(e,()=>0,1);
    if(response()>1e-8) throw Error('seat oscillating on flat road');
    e.curSpeed = 0;
    CM.ride(e,road,2);
    if(response()>1e-8) throw Error('seat oscillating at rest');
    CM.ride(e,()=>0,0);
  }
  const driver = CM.makeInfantry(T,M);
  CM.poseInfantry(driver,{mode:'driving'});
  driver.position.set(0,.54,-.14);
  driver.updateMatrixWorld(true);
  for (const [tag,sign] of [['L',-1],['R',1]]) {
    const bones = driver.userData.rig.bones;
    for (const [key,target] of [['hand',[sign*.236,1.48,.26]],['foot',[sign*.648,.751,.37]]]) {
      const actual = bones[key+tag].getWorldPosition(new T.Vector3());
      if (actual.distanceTo(new T.Vector3(...target))>.005) throw Error('Driver contact '+key+tag);
    }
  }
  // Check the moving anchor in the stationary fork at both elevation limits.
  for(const c of cases.filter(c=>c.root.userData.rig?.elevate)) {
    const rig = c.root.userData.rig;
    if (rig.slide) {
      c.poses.battery(c.root);
      const stroke = rig.slide.position.z;
      c.poses.battery(c.root);
      if (stroke>=-.1 || rig.slide.position.z!==stroke) throw Error(c.name+' recoil stroke');
      if (rig.wheels) CM.poseIFV(c.root,{}); else CM.poseSupertank(c.root,{});
      if (rig.slide.position.z!==0) throw Error(c.name+' did not return to battery');
    }
    const axis = rig.gunPivot || rig.gunPitch;
    const initial = axis.rotation.x;
    const rod = c.root.getObjectByName('ram_rod');
    const tip = c.root.getObjectByName('ram_pin');
    for(const angle of [-.37,0,.16]){
      axis.rotation.x = angle;
      rig.elevate();
      c.root.updateMatrixWorld(true);
      const pin = new T.Matrix4();
      tip.getMatrixAt(0,pin);
      const anchor = new T.Vector3().setFromMatrixPosition(pin).applyMatrix4(tip.matrixWorld);
      const error = rod.localToWorld(new T.Vector3(0,.30,0)).distanceTo(anchor);
      if(error>.0001 || rod.position.y>.24 || rod.position.y<0) throw Error(c.name+' disconnected elevation actuator');
    }
    axis.rotation.x = initial;
    rig.elevate();
  }
  // Hard anti-shortcut gate assertions (throws immediately if below minTriangles or minBones!)
  for (const c of cases) {
    c.root.traverse(part=>{
      const radius=part.geometry?.userData.bore;
      if(!radius) return;
      const v=part.geometry.attributes.position;
      for(let i=0;i<v.count;i++){
        if(Math.hypot(v.getX(i),v.getZ(i))<radius*.99) throw Error(part.name+' blocked bore');
      }
    });
    if (c.minTriangles) assertMinTriangles(c.name, c.root, c.minTriangles);
    if (c.minBones) assertBones(c.name, c.root, c.minBones);
  }
  return cases;
};
