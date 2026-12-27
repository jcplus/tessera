import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import '../models.js';

// Use the live formation rather than a second set of spawn coordinates.
const source = readFileSync(new URL('../template.html',import.meta.url),'utf8');
const specs = [...source.matchAll(/id: '([a-z0-9]+)',\s+type: '(\w+)',\s+label: '[^']+',\s+x:\s*(-?[\d.]+),\s+zOff:\s*(-?[\d.]+), speed: ([\d.]+)/g)];
assert.equal(specs.length,9);
for(const wreck of [false,true]) {
  const cars = specs.map(([,id,type,x,z,v])=>({
    id,type,x:+x,zOff:+z,speed:+v,curSpeed:+v,origin:+x,travel:0,alive:true
  }));
  for(let i=0;i<1820;i++){
    if(wreck && i===110) cars[2].alive=false;
    CaligoModels.advanceColumn(cars,.05,false);
    for(const [idx,e] of cars.entries()){
      assert(Math.abs(e.x-e.origin-e.travel)<1e-8);
      for(const lead of cars.slice(0,idx)){
        if(Math.abs(e.zOff-lead.zOff)>5) continue;
        assert(lead.x-e.x>9,'lost clearance: '+e.id);
      }
    }
  }
  assert(cars.every(e=>!e.alive||e.curSpeed===0));
  console.log(wreck?'blocked':'end',cars.map(e=>e.x.toFixed(1)));
}

// The film: any second gives the same picture, whatever was looked at before it.
const actors = specs.map(([,id,type,x,z,v])=>({id,type,x:+x,zOff:+z,speed:+v}));
const film   = CaligoModels.reel(actors);
const ambush = CaligoModels.ambush();
const known  = ['ridge','actual','fallen','yield',...actors.map(e=>e.id)];
// The quiet end may be watched longer than the fight.
const holds  = ['hand','long','rig','air','heat'];
function readCut(shots,end,shotAt){
  let heat=0, air=0;
  shots.forEach((shot,i)=>{
    const long=(shots[i+1]?.t??end)-shot.t;
    assert(long>1 && (long<(shot.t>=ambush.lull && shots===ambush.shots ? 9 : 8) || i===shots.length-1),'length of shot '+i);
    assert((known.includes(shot.on) || /^(r\d|s1?\d|s2[01])$/.test(shot.on)) && holds.includes(shot.how));
    if(shot.how==='heat') heat+=long;
    if(shot.how==='air') air+=long;
    for(const t of [shot.t,shot.t+long*.5,shot.t+long-1e-6]){
      const now=shotAt(t);
      assert(now.index===i && now.values.length===7 && now.values.every(Number.isFinite));
      assert(now.values[6]>5 && now.values[6]<60);
    }
  });
  assert(heat/end<.12 && air/end>.1,'thermal is the exception, the drone a regular');
}
readCut(film.shots,film.duration,film.shotAt);
readCut(ambush.shots,ambush.end,ambush.shotAt);
const places=()=>actors.map(e=>[e.x,e.travel,e.curSpeed]);
const first=[];
for(let t=0;t<film.duration;t+=1.5){film.sample(film.clock(t));first.push(places());}
for(let i=first.length-1;i>=0;i--){film.sample(film.clock(i*1.5));assert.deepEqual(places(),first[i]);}
assert(first.flat(2).every(Number.isFinite));
// Every round is fired at something that is there, after the mines, in order.
assert(ambush.rounds.every(([t,id],i)=>t>(ambush.rounds[i-1]?.[0]??ambush.mines) && known.includes(id)));
assert(ambush.fates.every(([id,t])=>t<ambush.lull && !ambush.needed.map(i=>'r'+i).includes(id)) && ambush.sweep>ambush.lull && ambush.rise<ambush.end);
console.log('Film',film.duration,'s in',film.shots.length,'shots, ambush in',ambush.shots.length,'; repeatable seek');
