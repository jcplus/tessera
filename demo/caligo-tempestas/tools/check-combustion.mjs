import assert from 'node:assert/strict';
import T from '../modeling/three.mjs';
import '../models.js';

const scene = new T.Scene();
const cam   = new T.PerspectiveCamera();
const fire  = globalThis.CaligoModels.combustion(T,scene);
const gust  = new T.Vector4(.4,-.3,.1,.5);
const place = new T.Vector3(-186,0,-91);
await fire.ready;
for(const kind of ['burst','cmdapc','truck']) fire.add(place,kind==='burst'?7.8:1.2,kind);
const [blast,vent,truck] = fire.active;
assert.equal(vent.run,'wreck');
assert.equal(vent.u.noiseField.value,blast.u.noiseField.value);
assert.notEqual(vent.u.seed.value,truck.u.seed.value);
cam.position.copy(place);
const top=item=>item.mesh.position.y+item.mesh.scale.y;
fire.update(.05,gust,false,cam);
const flash=blast.halo.material.uniforms.power.value;
assert.ok(blast.mesh.visible && vent.mesh.visible);
assert.ok(Math.abs(blast.mesh.position.y-blast.mesh.scale.y-place.y)<.01);
fire.update(.7,gust,false,cam);
// The lee is towards -x: the box reaches further that way.
assert.ok(blast.mesh.position.x<place.x && vent.mesh.position.x<place.x && top(vent)>place.y+5);
assert.ok(blast.halo.material.uniforms.power.value<flash);
const frozen=blast.mesh.position.clone(), held=blast.u.blendTime.value;
fire.update(0,gust,true,cam);
assert.deepEqual(frozen,blast.mesh.position);
assert.equal(held,blast.u.blendTime.value);
assert.ok(fire.active.every(f=>!f.halo.visible && f.u.thermal.value===1));
let disposed=0;
for(const m of [blast.mesh,blast.halo]) m.material.addEventListener('dispose',()=>disposed++);
fire.update(blast.life,gust,false,cam);
// Kept, so that the next fire needs nothing made anew.
assert.equal(disposed,0);
assert.equal(fire.active.length,2);
assert.equal(scene.children.length,4);
console.log('Burst, shared field, flash decay, pause, thermal, leaning wreck plumes and transient disposal passed.');

await import('../modeling/build.js');
const bed=(x,z)=>.02*x+.015*z;
const snow=globalThis.CaligoModels.blastSnow(T,globalThis.createModeling(T),new T.Scene(),bed,fire.field);
cam.position.set(0,6,35);
const advance=(dt,thermal=false)=>snow.update(dt,gust,thermal,cam);
snow.release(new T.Vector3(0,50,0),2);
advance(.05);
assert.equal(snow.chunks.count,0);
snow.release(new T.Vector3(),3.2);
advance(.24);
assert.ok(snow.mist.count && snow.back.count && snow.chunks.count>100);
assert.ok(snow.back.renderOrder<blast.mesh.renderOrder && snow.mist.renderOrder>blast.mesh.renderOrder);
const points=()=>Array.from({length:snow.chunks.count},(_,i)=>new T.Vector3().fromArray(snow.chunks.instanceMatrix.array,i*16+12));
const lifted=points();
for(const axis of ['x','z']) for(const sign of [-1,1]) assert.ok(lifted.some(p=>sign*p[axis]>5));
assert.ok(lifted.some(p=>p.y-bed(p.x,p.z)>1));
advance(0,true);
assert.deepEqual(points(),lifted);
assert.equal(snow.mist.material.uniforms.thermal.value,1);
for(let i=0;i<90;i++){
  advance(.05);
  assert.ok(points().every(p=>p.y>=bed(p.x,p.z)-.001));
}
assert.equal(snow.mist.count+snow.back.count+snow.chunks.count,0);
console.log('Airburst exclusion, radial lift, depth ordering, pause, thermal, slope contact and cleanup passed.');

const run=globalThis.CaligoModels.combustion(T,new T.Scene());
await run.ready;
for(const [size,kind] of [[7.8,'burst'],[3.04,'ventBurst'],[1.18,'cmdapc'],[2.1,'burst']]) run.add(place,size,kind);
const [large,jet,column,minor]=run.active;
const step=dt=>run.update(dt,gust,false,cam);
step(1/60);
assert.notEqual(large.u.current.value,jet.u.current.value);
assert.ok(large.mesh.scale.y>3*minor.mesh.scale.y && large.life>minor.life);
const boxes=new Set();
for(let i=0;i<60;i++){
  step(1/60);
  boxes.add(large.u.current.value);
  assert.ok(large.u.blendTime.value>=0 && large.u.blendTime.value<=1);
}
assert.ok(boxes.size>8);
// Every box holds smoke, and the fire goes out of it before the smoke does.
const count=(map,c)=>{const d=map.image.data;let n=0;for(let i=c;i<d.length;i+=4) if(d[i]>40) n++;return n;};
const early=count([...boxes][0],1);
step(3);
const late=large.u.current.value;
assert.ok(early>200 && count(late,1)<count(late,0)*.25 && count(late,0)>5000);
// A wreck goes round without an end, and starts again where it stopped.
for(let i=0;i<40;i++) step(.5);
assert.deepEqual(run.active.map(f=>f.mesh.name),['burning_cmdapc']);
assert.equal(column.u.fade.value,1);
console.log('Boxes in order, size and pace, fire out before smoke, lasting wreck and disposal passed.');

// Thrown pieces: they fly, come down on the snow and leave nothing running.
const field=new T.Scene(), left=globalThis.CaligoModels.debris(T,field,()=>0,fire.field);
const turret=new T.Mesh(new T.BoxGeometry(1,1,1)); turret.position.set(0,2,0); field.add(turret);
let landed=0, top2=0;
left.blast(new T.Vector3(0,0,0),3); left.toss(turret,15,at=>{landed++;assert.ok(at.y>=0 && at.y<.5);});
assert.ok(left.chunks.length>15 && left.fronts.length===1);
for(let i=0;i<300;i++){left.update(1/30,false,cam); top2=Math.max(top2,turret.position.y); assert.ok(left.puffs.length<=2200);}
assert.ok(landed===1 && top2>10 && !left.chunks.length && !left.puffs.length && !left.fronts.length && !left.thrown.length);
console.log('Burning pieces, pressure front and thrown turret passed.');
