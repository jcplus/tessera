// Shells that miss: the hole each leaves, what it throws up, and what becomes of
// one who stands where it lands.
import assert from 'node:assert/strict';
import T from '../modeling/three.mjs';
import '../modeling/build.js';
import '../models.js';

const CM = globalThis.CaligoModels, M = globalThis.createModeling(T), {shells,end,lull} = CM.ambush();
assert(shells.length>=16 && shells.every((s,i)=>s[0]>2 && s[0]<lull && s[0]<end && (!i || s[0]>shells[i-1][0])));
const valley = CM.valley(T,M); valley.ground(); const bowls = valley.bowls();
for(const [x,z,r] of [[-30,-60,2.4],[12,-24,1.9],[-55,-90,2.8]]){
  const was = (a,b)=>valley.rockBed(a,b), rim = Array.from({length:24},(_,i)=>[x+r*2.52*Math.cos(i*.2618),z+r*2.52*Math.sin(i*.2618)]), flat = was(x,z), edge = rim.map(q=>was(...q));
  valley.crater(x,z,r);
  assert(flat-valley.rockBed(x,z)>r*.4,'the bowl is shallow');
  rim.forEach((q,i)=>assert(Math.abs(valley.rockBed(...q)-edge[i])<1e-9,'the ground beyond is not as it was'));
  const lip = Array.from({length:24},(_,i)=>{ const a = i*.2618, px = x+r*1.15*Math.cos(a), pz = z+r*1.15*Math.sin(a); return valley.terrainHeight(px,pz); }); assert(lip.every(Number.isFinite));
}
const {position,normal} = bowls.geometry.attributes, used = valley.pits.length*31*72;
for(let i=0;i<used;i++){ assert(Math.abs(position.getY(i)-valley.rockBed(position.getX(i),position.getZ(i)))<.04,'the drawn bowl is not the one men stand in'); assert(normal.getY(i)>.2); }
for(let i=0;i<40;i++) valley.crater(200+i*20,0,2); assert(valley.pits.length<=26);

const scene = new T.Scene(), camera = new T.PerspectiveCamera(); camera.position.set(0,2,30);
const plume = CM.shellfall(T,scene,()=>0,null); plume.burst(new T.Vector3(),1.8);
let top = 0, wide = 0, most = plume.puffs.length, left = 0;
for(let t=0;t<12;t+=1/30){ plume.update(1/30,false,camera); for(const p of plume.puffs){ top = Math.max(top,p.y); if(p.low) wide = Math.max(wide,Math.hypot(p.x+1.5*p.age,p.z)); } if(t>4 && !left) left = plume.puffs.length; }
console.log('plume',{height:+top.toFixed(1),bank:+wide.toFixed(1),puffs:most,after4s:left,clods:plume.clods.length});
assert(top>11 && top<32 && wide>7 && left>20 && plume.puffs.length===0 && plume.clods.every(c=>c.down));

// Torn through: every piece comes down, and the halves lie apart.
let far = 0;
for(let i=0;i<8;i++){
  const man = {mesh:CM.makeInfantry(T,M,false),alive:false}, limp = CM.limp(T,()=>0); scene.add(man.mesh);
  const cuts = [['lumbar','thighR','upperArmL'],['lumbar','shinL','forearmR','thighR'],['thighL','thighR','upperArmR'],['lumbar','upperArmR','upperArmL','thighL']][i%4];
  limp.drop(man,{push:new T.Vector3(3,0,2),lift:4,cuts,hold:.001,tear:1.7}); CM.sever(T,man.mesh,cuts);
  let t = 0; while(!limp.update(man,1/60) && t<8) t += 1/60;
  const {p,halves} = man.limp; assert(p.every(q=>Number.isFinite(q.x) && q.y<.6),'a piece hangs in the air: '+cuts);
  if(halves) far += p[0].distanceTo(p[1])/6;
}
console.log('halves apart',+far.toFixed(2)); assert(far>.8);
