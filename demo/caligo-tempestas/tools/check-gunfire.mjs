import assert from 'node:assert/strict';
import T from '../modeling/three.mjs';
import '../modeling/build.js';
import '../models.js';

// The same falls every time.
let seed = 5; Math.random = ()=>{ seed = (seed*16807)%2147483647; return seed/2147483647; };
const CM = globalThis.CaligoModels, M = globalThis.createModeling(T);
const V = (x,y,z)=>new T.Vector3(x,y,z);

// Rounds: how far they get, what they strike, that nothing is left over.
const cam = new T.PerspectiveCamera(40,2.39,.3,900); cam.position.set(0,3,20);
const scene = new T.Scene(), field = new T.Data3DTexture(new Uint8Array(4),1,1,1);
const guns = CM.gunfire(T,M,scene,()=>0,field,()=>{});
const wall = {alive:true,type:'ifv',mesh:{position:V(60,0,0)}};
let hits = 0, bounces = 0, ground = 0;
const meet = (r,a,b)=>CM.firstContact(a,b,[wall],()=>0);
const struck = (r,at,hit,on)=>{ hit.unit?hits++:ground++; bounces+=on; assert(at.y>=-1e-6 && at.x<61); };
for(const kind of Object.keys(CM.calibres)) for(let i=0;i<60;i++) guns.shoot(kind,V(0,1.7,0),V(1,i%2?0:-.05,0).normalize(),i%2,{lit:true});
let most = 0;
for(let i=0;i<60*8;i++){ guns.update(1/60,cam,false,meet,struck); most=Math.max(most,guns.puffs.length); }
// The rockets drop short of it; all else aimed level arrives.
assert(hits>=150 && ground>=150 && bounces>10,'hits '+[hits,ground,bounces]);
assert(!guns.rounds.length && !guns.puffs.length && !guns.flashes.length && guns.lamp.intensity===0 && most<=2600);

// Bodies: the rifle points where it is told, both hands are on it, knees and boots are on the snow.
const man = CM.makeInfantry(T,M,false), rig = man.userData.rig, at = o=>o.getWorldPosition(V(0,0,0));
const pose = o=>{ CM.poseFighter(man,{habit:CM.habits(o.id??4),id:o.id??4,time:3,aim:[0,0,1],hold:'aim',was:'aim',held:1,gait:CM.strideAt(o.speed||1),phase:0,speed:0,look:[0,0],...o}); man.updateMatrixWorld(true); };
for(const stance of ['stand','kneeling','prone']) for(let id=0;id<6;id++) for(const up of [-.25,0,.25]) for(const duck of [0,1]){
  const aim = V(.1,up,1).normalize(), name = [stance,id,up,duck].join(' ');
  pose({stance,id,aim:aim.toArray(),duck});
  if(!duck) assert(V(0,0,1).transformDirection(rig.rifle.matrixWorld).angleTo(aim)<.03,name+' bore');
  const grip = rig.rifle.localToWorld(V(.019,-.04,-.119)), held = rig.rifle.worldToLocal(at(rig.bones.handL));
  assert(at(rig.bones.handR).distanceTo(grip)<.06,name+' right hand off by '+at(rig.bones.handR).distanceTo(grip).toFixed(2));
  assert(Math.hypot(held.x+.012,held.y+.02)<.05 && held.z>(stance==='prone'?.01:.05) && held.z<.19,name+' left hand at '+held.toArray().map(x=>x.toFixed(2)));
  const low = stance==='prone' ? [rig.bones.shinL,rig.bones.shinR,rig.bones.pelvis] : stance==='stand' ? [rig.bones.footL,rig.bones.footR] : [rig.bones.footL,rig.bones.shinR];
  for(const b of low) assert(at(b).y>.0 && at(b).y<.30,name+' '+b.name+' at '+at(b).y.toFixed(2));
}
// Below the seat no face of the trousers spans both legs, nor hangs on a bone of the other one.
{
  const cloth = man.getObjectByName('soldier_trousers'), names = cloth.skeleton.bones.map(b=>b.name), g = cloth.geometry, at = g.attributes;
  const strays = i=>{ let sum = 0; for(let k=0;k<4;k++){ const n = names[at.skinIndex.getComponent(i,k)]; if(/^(thigh|shin|foot)[LR]$/.test(n) && (n.at(-1)==='R')!==(at.position.getX(i)>0)) sum += at.skinWeight.getComponent(i,k); } return sum; };
  let across = 0, stray = 0;
  for(let i=0;i<at.position.count;i++) if(at.position.getY(i)<.64 && strays(i)>.01) stray++;
  for(let f=0;f<g.index.count;f+=3){ const t=[0,1,2].map(k=>g.index.getX(f+k)); if(t.every(i=>at.position.getY(i)<.64) && new Set(t.map(i=>at.position.getX(i)>0)).size>1) across++; }
  assert(!across && !stray,across+' faces across the legs, '+stray+' points on the wrong one');
}
// Every other posture is sound for every man at any moment: no broken turn, nothing far under the snow.
for(const [stance,hold] of [['go','port'],['go','ready'],['crawl','drag'],['search','hand'],['sit','lap'],['yield','ready'],['stand','rest'],['roll','port']])
  for(let id=0;id<4;id++) for(let k=0;k<8;k++){
    pose({stance,hold,was:hold,id,phase:k/8,speed:[.5,1.3,3,4.6][id],low:id/4,u:k/8,clip:id%2?'roll_left':'roll_right',time:k*1.7});
    for(const [name,b] of Object.entries(rig.bones)){ const p = at(b); assert(Number.isFinite(p.x+p.y+p.z) && p.y>-.09 && p.y<2.1 && b.quaternion.length()>.99,[stance,id,k,name,p.y.toFixed(2)].join(' ')); }
  }
// Shot, blown up or hit on the run: he comes to rest on the ground, whole.
const parts = [['thighL','shinL'],['shinL','footL'],['upperArmR','forearmR'],['forearmR','handR'],['pelvis','chest']];
const limp = CM.limp(T,(x,z)=>.2*x);
const CUTS = [[],[],['shinL','forearmR'],['thighR','forearmL'],['upperArmL','shinR','shinL'],['upperArmR','thighL','shinR']];
let worst = 0, slow = 0;
for(let n=0;n<36;n++){
  const one = {mesh:CM.makeInfantry(T,M,!!(n%2))}, b = one.mesh.userData.rig.bones, cuts = CUTS[n%6];
  one.mesh.position.set(3,.6,0);
  CM.poseFighter(one.mesh,{stance:['stand','kneeling','go','prone'][n%4],habit:CM.habits(n),id:n,time:n,aim:[0,0,1],hold:'aim',was:'aim',held:1,gait:CM.strideAt(4),phase:.3,speed:4,look:[0,0]});
  one.mesh.updateMatrixWorld(true);
  const long = parts.map(([p,q])=>at(b[p]).distanceTo(at(b[q])));
  limp.drop(one,{push:V(n%3?2:-7,0,-2),lift:n%3?.2:5,going:V(0,0,n%4===2?4:0),cuts});
  let t = 0, last = null, turned = {}; const joints = ['shinL','shinR','forearmL','forearmR'];
  while(!limp.update(one,1/60) && t<8){
    t += 1/60; one.mesh.updateMatrixWorld(true);
    // Late in the fall nothing may leap from one frame to the next; what was torn
    // off flies longer and is only then down.
    if(t>(cuts.length?3.1:2.6)) for(const j of joints){ const q = b[j].getWorldQuaternion(new T.Quaternion()); if(last?.[j]) { const g = q.angleTo(last[j]); if(g>.12) (turned[j] ??= []).push(t.toFixed(2)+':'+g.toFixed(2)); worst = Math.max(worst,g); } (last ??= {})[j] = q; }
  }
  if(process.env.SHOW && Object.keys(turned).length) console.log(n,t.toFixed(1),cuts.join(),Object.entries(turned).map(([k,v])=>k+' '+v.length+' '+v.slice(0,3)).join(' | '));
  slow = Math.max(slow,t);
  one.mesh.updateMatrixWorld(true);
  assert(t<7,'still moving '+n);
  // He stops because he lies still, not because his time is up.
  one.limp.p.forEach((q,i)=>assert(q.distanceTo(one.limp.was[i])*120<.12,n+' was stopped in motion'));
  if(!cuts.length){
    parts.forEach(([p,q],i)=>assert(Math.abs(at(b[p]).distanceTo(at(b[q]))-long[i])<.06,`${n} ${p}-${q}`));
    // Knees and elbows are bent the way they go, and not sideways.
    for(const j of joints){ const way = V(0,-1,0).applyQuaternion(b[j].quaternion); assert(Math.abs(way.x)<.8 && (j.startsWith('shin') ? way.z<.35 : way.z>-.5),[n,j,way.x.toFixed(2),way.z.toFixed(2)].join(' ')); }
  }
  for(const p of ['pelvis','chest','head']){ const v = at(b[p]), high = v.y-.2*v.x; assert(high>-.05 && high<.68,[n,p,high.toFixed(2)].join(' ')); }
}
console.log('Bodies at rest within',slow.toFixed(1),'s; most a joint turns in one late frame',worst.toFixed(3));
assert(worst<.30,'a body that twitches');

// Sounds: finite, loud enough, no louder than full, and not all in the bass.
const bank = await CM.soundBank(24000);
for(const [name,list] of Object.entries(bank.shots)) for(const a of list){
  let top=0,sum=0; for(const x of a){top=Math.max(top,Math.abs(x));sum+=x;}
  assert(top>.8 && top<=1 && Math.abs(sum/a.length)<.02,name+' '+top);
}
for(const name of Object.keys(CM.loudness)) assert(bank.shots[name],name);
assert(CM.score(8000).every(a=>a.every(Number.isFinite)));
console.log(`Rounds (${hits} hulls, ${ground} ground, ${bounces} glanced), firing positions and ${Object.keys(bank.shots).length} sounds passed.`);
