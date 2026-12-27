import assert from 'node:assert/strict';
import T from '../modeling/three.mjs';
import '../modeling/build.js';
import '../models.js';

const CM = globalThis.CaligoModels;
const M  = globalThis.createModeling(T);
const valley = CM.valley(T,M);
const ground = valley.ground();
const scene  = new T.Group();
const rock   = CM.makeBasaltRock(T,M,101);
rock.position.set(8,0,4);
scene.add(rock);
const update = CM.contactLight(T,valley,ground,scene,CM.makeValleyBridge(T,M));
const shader = {uniforms:{},fragmentShader:T.ShaderLib.standard.fragmentShader,vertexShader:T.ShaderLib.standard.vertexShader};
ground.material.onBeforeCompile(shader);
const camera = new T.PerspectiveCamera();
camera.position.set(0,6,0);
camera.lookAt(0,0,0);
const centre = shader.uniforms.contactXZ.value;
const {data,width} = shader.uniforms.contactMap.value.image;
function contact(x,z){
  const i = Math.floor(width*(.5+(x-centre.x)/64));
  const j = Math.floor(width*(.5+(z-centre.y)/64));
  return data[j*width+i]/255;
}
const guard = {alive:true,mesh:CM.makeInfantry(T,M,false)};
CM.poseInfantry(guard.mesh,{mode:'aiming'});
const car = {mesh:CM.makeIFV(T,M,'V214'),x:-8,z:0,type:'ifv',alive:true};
car.mesh.rotation.y = Math.PI/2;
function sample(){
  car.mesh.position.x = car.x;
  valley.imprint([car],false,camera);
  update(camera,[car],[],[guard]);
}
sample();
assert(contact(8,4)>.65,'rock base');
assert(contact(-8,0)>.86 && contact(-5.72,0)>.78,'hull and front axle');
assert(contact(-8,4)===0,'clear snow');
const boots = guard.mesh.userData.rig.bones;
const soles = [boots.footL,boots.footR].map(b=>b.localToWorld(new T.Vector3(0,-.073,.055)));
assert(Math.max(...soles.map(v=>contact(v.x,v.z)))>.66,'boot contact');
car.x = 11;
guard.mesh.position.x = 5;
sample();
assert(contact(-8,0)===0 && contact(0,0)===0,'stale shadow');
assert(contact(11,0)>.86,'moving hull');
console.log('Ground contact: boots, rock, hull, axle, clear snow and relocation passed.');
