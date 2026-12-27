// What carries a vehicle runs as it drives: links of a track lie still on the
// ground while the hull passes over them, and every wheel rolls without slipping.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import T from '../modeling/three.mjs';
import '../modeling/build.js';
import '../models.js';

const CM = globalThis.CaligoModels, M = globalThis.createModeling(T), page = readFileSync(new URL('../template.html',import.meta.url),'utf8');
const [,ifv,other] = page.match(/wheelSpin = e\.travel\/\(e\.type==='ifv' \? ([\d.]+) : ([\d.]+)\)/);
const FINE = /^(.*_sole[012]|.*_bolt_[0-9]|tread_|track_pins_|skirt_rivets_|guard_studs|hub_retainer|lid_fastener_)/;
const at = new T.Matrix4(), p = new T.Vector3();
for(const [type,make,pose] of [['scout',CM.makeScoutTractor,CM.poseScoutTractor],['ifv',(a,b)=>CM.makeIFV(a,b,'V214'),CM.poseIFV],['cmdapc',CM.makeCommandAPC,CM.poseCommandAPC],['truck',CM.makeAmmoTruck,CM.poseAmmoTruck],['supertank',CM.makeSupertank,CM.poseSupertank]]){
  const mesh = make(T,M), still = {turretYaw:0,gunPitch:0,wheelSpin:0,steer:0}, wild = {turretYaw:1.1,gunPitch:.2,recoil:.5,kick:.5,wheelSpin:2,steer:.2,radarYaw:1,searchlightPitch:.3,mastHeight:2.2};
  const moves = CM.movers(mesh,[()=>pose(mesh,still),()=>pose(mesh,wild)]); pose(mesh,still);
  CM.weld(T,mesh,{moving:o=>moves(o)||/^(axle_shaft_|truck_axle_)/.test(o.name),fine:FINE});
  const tracks = []; mesh.traverse(o=>{ if(o.userData.advance) tracks.push(o); });
  if(['scout','cmdapc','supertank'].includes(type)){
    assert.equal(tracks.length,2,type);
    for(const t of tracks){
      const shoes = t.getObjectByName('track_shoes'), gear = t.userData.runningGear;
      assert(shoes?.isInstancedMesh,type+': the links are no longer apart');
      const read = ()=>Array.from({length:shoes.count},(_,i)=>{ shoes.getMatrixAt(i,at); return p.setFromMatrixPosition(at).clone(); });
      t.userData.advance(0); const was = read(), low = Math.min(...was.map(q=>q.y)), long = Math.max(...was.filter(q=>q.y<low+.02).map(q=>Math.abs(q.z)))-2*gear.pitch, spun = t.getObjectByName(t.name+'_sprocket')?.rotation.x, step = gear.pitch*.3;
      t.userData.advance(step); const now = read(); let grip = 0, back = 0;
      was.forEach((q,i)=>{ if(q.y<low+.02){ if(Math.abs(q.z)>long) return; assert(Math.abs(now[i].z-q.z+step)<step*.06,type+': a link slides on the ground'); grip++; } else if(now[i].z-q.z>step*.8) back++; });
      assert(grip>5 && back>5,type+': the track does not run round');
      assert(t.getObjectByName(t.name+'_sprocket') && t.getObjectByName(t.name+'_sprocket').rotation.x!==spun,type+': the sprocket stands still');
      for(const {wheel} of gear.wheels) assert(Math.abs(wheel.rotation.x-step/gear.wheelRadius)<1e-6 && wheel.parent,type);
    }
    console.log(type,{links:tracks[0].getObjectByName('track_shoes').count});
  } else {
    const roll = +(type==='ifv'?ifv:other), wheels = []; pose(mesh,{...still,wheelSpin:0}); mesh.updateMatrixWorld(true);
    const all = []; mesh.traverse(o=>{ if(o.isMesh) all.push([o,o.matrixWorld.clone()]); });
    pose(mesh,{...still,wheelSpin:.5}); mesh.updateMatrixWorld(true);
    for(const [o,was] of all){ const e = was.elements, n = o.matrixWorld.elements; if(Math.abs(e[5]-n[5])<.02 && Math.abs(e[6]-n[6])<.02) continue;
      o.geometry.computeBoundingBox(); const b = o.geometry.boundingBox; wheels.push([o.name,Math.max(b.max.y,b.max.z,-b.min.y,-b.min.z)]); }
    const big = Math.max(...wheels.map(w=>w[1]));
    console.log(type,{turning:wheels.length,radius:+big.toFixed(3),rolls:roll});
    assert(wheels.length>=4 && Math.abs(big-roll)<.09,type+': the wheels slip');
  }
}
