import assert from 'node:assert/strict';
import T from '../modeling/three.mjs';
import '../modeling/build.js';
import '../models.js';

const CM = globalThis.CaligoModels;
const {terrainHeight,roadZ} = CM.valley(T,globalThis.createModeling(T));
const v = (x,y,z)=>new T.Vector3(x,y,z);
const car = x=>({alive:true,type:'ifv',mesh:{position:v(x,0,0)}});
const a=car(6), b=car(11), column=[b,a];
const trace=()=>CM.firstContact(v(0,1.7,0),v(13,1.7,0),column,()=>0);
assert.equal(trace().unit,a);
assert.equal(CM.nextContact(column,a),b);
assert.equal(CM.firstContact(v(0,1.7,0),v(13,1.7,0),column,x=>x>=2?3:0).unit,null);
a.alive=false;
assert.equal(trace().unit,b);
b.alive=false;
assert.equal(trace(),null);
assert.equal(CM.nextContact(column,b),null);
for(const x of [-145,-100,-60,-20,20,60,100,140,165]){
  const eye=v(-24,terrainHeight(-24,CM.ridgeStop)+2.8,CM.ridgeStop);
  const aim=v(x,terrainHeight(x,roadZ(x))+1.5,roadZ(x));
  assert.equal(CM.firstContact(eye,aim,[],terrainHeight),null,'ridge blocks '+x);
}
console.log('Sweep order, terrain occlusion, wreck skip, target cycling and nine ridge sightlines passed.');
