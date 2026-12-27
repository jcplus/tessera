// Turning about on the belly, and getting off a hull: whatever bears stays put.
import assert from 'node:assert/strict';
import T from '../modeling/three.mjs';
import '../modeling/build.js';
import '../models.js';

const CM = globalThis.CaligoModels, M = globalThis.createModeling(T), none = ()=>{}, wrap = a=>Math.atan2(Math.sin(a),Math.cos(a));
const traces = {furrow:none,tread:()=>false};
const squads = CM.skirmish(T,{ground:()=>0,guns:{shoot:none,eject:none,flash:none,kick:none},pick:()=>null,say:none,seen:new T.Vector3(),traces});
const scene = new T.Scene(), at = (man,b)=>man.mesh.userData.rig.bones[b].getWorldPosition(new T.Vector3());

for(const [id,turn] of [[3,1.6],[4,-2.2],[9,3.0]]){
  const man = {mesh:CM.makeInfantry(T,M,false),x:0,z:0,idleId:id,alive:true};
  scene.add(man.mesh); squads.enlist(man,0,{rest:'prone',stance:'prone',look:0,face:turn});
  const ends = {aL:'handL',fL:'footL',fR:'footR'}, held = {};
  let slip = 0, idle = 0, fastest = 0, steps = 0, reach = 0, long = 0, about = 0;
  for(let i=0;i<60*14 && Math.abs(wrap(turn-man.f.look))>.34 || i<60;i++){
    const look = man.f.look; squads.update(man,1/60,i/60,true); man.mesh.updateMatrixWorld(true); long = i/60;
    const spin = Math.abs(wrap(man.f.look-look))*60; fastest = Math.max(fastest,spin);
    about = man.f.stance==='pivot' ? about+1/60 : 0;
    if(!about) idle = Math.max(idle,spin);
    for(const [n,b] of Object.entries(ends)){
      const pin = man.f.piv?.pins[n], p = at(man,b);
      // Once the body has settled into it, what bears neither slides nor misses its place.
      if(pin && pin.up===0 && about>.7){
        reach = Math.max(reach,Math.hypot(p.x-pin.x,p.z-pin.z));
        if(held[n]) slip = Math.max(slip,p.distanceTo(held[n])); held[n] = p;
      } else { if(held[n]) steps++; held[n] = null; }
    }
  }
  console.log('about',turn,{slip:+slip.toFixed(4),reach:+reach.toFixed(3),idle,fastest:+fastest.toFixed(2),steps,seconds:+long.toFixed(1)});
  assert(idle<1e-6 && slip<.02 && reach<.09 && steps>=5 && fastest<2.2);
}

const {begin,step} = CM.dismount(T,{ground:()=>0,squads,landed:none});
for(const [id,pose,seat] of [[2,'seated',[-1.28,1.636,-1.52,-1.81]],[4,'seated',[1.28,1.636,-1.38,1.28]],[6,'turretCrouch',[-.36,.93,-2.44,.04]],[7,'turretCrouch',[.36,.93,-2.44,-.04]],[1,'driving',[0,.54,-.14,0]]]){
  const vehicle = {mesh:new T.Group()}, man = {mesh:CM.makeInfantry(T,M,false),idleId:id,seatOffset:seat,initialPose:pose,alive:true};
  scene.add(vehicle.mesh); vehicle.mesh.add(man.mesh); man.mesh.position.set(...seat); man.mesh.rotation.y = seat[3]; CM.poseInfantry(man.mesh,{mode:pose});
  begin(man,vehicle,.1,scene); squads.enlist(man,1);
  let low = 1, slip = 0, jump = 0, was = null, struck = null, straight = 0, deep = 1, time = 0;
  while(man.dismount && time<6){
    const stage = man.dismount.stage; step(man,1/60,time); time += 1/60; man.mesh.updateMatrixWorld(true);
    const L = at(man,'footL'), R = at(man,'footR'), hip = man.mesh.userData.rig.pelvisBone.getWorldPosition(new T.Vector3());
    low = Math.min(low,L.y,R.y); if(was) jump = Math.max(jump,hip.distanceTo(was)); was = hip;
    if(stage==='air') straight = Math.max(straight,hip.y-Math.min(L.y,R.y));
    if(stage==='down' && man.dismount){ deep = Math.min(deep,hip.y); if(struck && man.dismount.start>.14) slip = Math.max(slip,L.distanceTo(struck)); struck = L; }
  }
  console.log(pose,seat[0],{seconds:+time.toFixed(2),low:+low.toFixed(3),slip:+slip.toFixed(4),jump:+jump.toFixed(3),straight:+straight.toFixed(2),deep:+deep.toFixed(2)});
  assert(!man.dismount && low>-CM.sink-.02 && slip<.02 && jump<.125 && straight>.68 && deep<.52 && man.f.stance==='kneeling');
}
console.log('Turning on the belly and getting off a hull passed.');
