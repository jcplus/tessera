import assert from 'node:assert/strict';
import T from '../modeling/three.mjs';
import '../modeling/build.js';
import '../models.js';

const CM = globalThis.CaligoModels;
const M  = globalThis.createModeling(T);
const valley = CM.valley(T,M);
const {roadZ,terrainHeight} = valley;
const slope = x=>(roadZ(x+1)-roadZ(x-1))/2;
const offsets = [[-5.5,5.4],[-.5,6.2],[5.8,5.2],[-6,-5.6],[.8,-6],[6.4,-4.8]];
for(const [iGuard,escort] of offsets.entries()){
  const truck = {x:-186,travel:0,curSpeed:5.5,speed:5.5,zOff:0,type:'ammotruck',alive:true};
  const guard = {mesh:CM.makeInfantry(T,M,false),escort,idleId:16+iGuard};
  const rig   = guard.mesh.userData.rig;
  let min=1, max=-1, slip=0, contacts=0, miss=0;
  const previous={};
  for(let i=0;i<72;i++){
    CM.advanceColumn([truck],1/60,false);
    CM.escortPose(guard,truck,roadZ,slope,valley.rockBed,i/60);
    assert(Math.abs(guard.x-truck.x-escort[0])<.33);
    assert(Math.abs(guard.z-roadZ(guard.x)-escort[1])<.20);
    const stride = rig.legL.hip.rotation.x-rig.legR.hip.rotation.x;
    min=Math.min(min,stride);
    max=Math.max(max,stride);
    for(const side of ['L','R']){
      const p=rig.rifle.worldToLocal(rig.bones['hand'+side].getWorldPosition(new T.Vector3()));
      const expected = side==='L'?new T.Vector3(0,-.018,.148):new T.Vector3(0,-.044,-.121);
      miss = Math.max(miss,p.distanceTo(expected));
      const foot = rig.bones['foot'+side];
      const toe = foot.localToWorld(new T.Vector3(0,-.073,.145));
      if(guard.plants[side].planted && previous[side]){
        slip = Math.max(slip,toe.distanceTo(previous[side]));
        contacts++;
      }
      previous[side] = guard.plants[side].planted ? toe : null;
    }
  }
  console.log(iGuard,contacts,slip,miss);
  assert(contacts>20 && slip<.001 && miss<.005);
  assert(max>.85 && min<-.85 && guard.x>-186+escort[0]+6);
  truck.curSpeed = 0;
  CM.escortPose(guard,truck,roadZ,slope,terrainHeight,4);
  assert(Math.abs(rig.legL.hip.rotation.x+.18)<.001);
}
console.log('Escort displacement, stride, grip order and halt passed.');
