// Where men on foot may go: never into a rock or a hull, backwards only when
// told to draw back, never round and round after a place they cannot reach.
import assert from 'node:assert/strict';
import T from '../modeling/three.mjs';
import '../modeling/build.js';
import '../models.js';

const CM = globalThis.CaligoModels, M = globalThis.createModeling(T), none = ()=>{};
const wall = at => { const x = at.reduce((s,p)=>s+p[0],0)/at.length, z = at.reduce((s,p)=>s+p[1],0)/at.length; return {at,x,z,r:Math.max(...at.map(p=>Math.hypot(p[0]-x,p[1]-z)))}; };
const rock = wall([[-2,3],[0,2],[2,3],[2.4,5],[0,6.5],[-2.2,5.4]]), blocks = [{x:0,z:4.4,r:2.3}];
const squads = CM.skirmish(T,{ground:()=>0,guns:{shoot:none,eject:none,flash:none,kick:none},pick:()=>null,say:none,seen:new T.Vector3(),traces:{furrow:none,tread:()=>false},walls:()=>[rock],blocks:()=>blocks});
const depth = (x,z)=>{ let most = -1e9; for(let i=0,j=rock.at.length-1;i<rock.at.length;j=i++){ const [ax,az] = rock.at[j], [bx,bz] = rock.at[i], l = Math.hypot(bx-ax,bz-az); most = Math.max(most,((x-ax)*(bz-az)-(z-az)*(bx-ax))/l); } return most; };
const scene = new T.Scene();
for(const [name,from,look,goal,crawl,back] of [
  ['crawls round',[0,0],0,[0,9],true,false], ['runs round',[0,0],0,[0,9],false,false], ['told to lie in it',[0,-1],0,[0,4.5],true,false],
  ['draws back into it',[0,0],Math.PI,[0,4],true,true], ['draws back past it',[4,1],Math.PI,[4,3],true,true], ['place behind, not told',[6,0],Math.PI,[6,2.2],true,false]]){
  const man = {mesh:CM.makeInfantry(T,M,false),x:from[0],z:from[1],idleId:5,alive:true}; scene.add(man.mesh);
  squads.enlist(man,0,{rest:'prone',stance:crawl?'prone':'kneeling',look});
  Object.assign(man.f,{goal,crawling:crawl,back,pace:4});
  let deep = 1e9, backwards = 0, time = 0, x = man.x, z = man.z;
  for(;time<60 && man.f.goal;time+=1/60){
    squads.update(man,1/60,time,false);
    const flat = ['prone','crawl','pivot'].includes(man.f.stance);
    if(time>.5) for(const d of flat?[.4,-.25,-.9]:[0]) deep = Math.min(deep,depth(man.x+Math.sin(man.f.look)*d,man.z+Math.cos(man.f.look)*d));
    const v = ((man.x-x)*Math.sin(man.f.look)+(man.z-z)*Math.cos(man.f.look))*60; if(v<-.2 && man.f.stance==='crawl') backwards += 1/60; x = man.x; z = man.z;
  }
  console.log(name,{seconds:+time.toFixed(1),clear:+deep.toFixed(2),backwards:+backwards.toFixed(1),at:[+man.x.toFixed(1),+man.z.toFixed(1)]});
  assert(time<58 && deep>-.06);
  assert(back ? backwards<9 && (name!=='draws back past it' || backwards>1) : backwards<.3);
}
console.log('Ways round, into and back from a rock passed.');
