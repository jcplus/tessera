import {createTessera} from "../../build/wasm/host.mjs";
import {createGame,DECK} from "./game.mjs";
const T=await createTessera(),w=T.open("world"),g=createGame(w);
const depth=()=>w.call("record",{name:"physics.bodies"});
let puffs=0,fires=0,lit=0,shield=0,snow0=null,snow1;
const snow=()=>{const c=w.channel("weather.snow");if(!c)return null;const v=c.values??c;let s=0;const n=129;for(let z=42;z<78;z++)for(let x=22;x<78;x++)s+=v[(z*n+x)*(c.comps??1)];return s/(36*56)};
for(let i=0;i<1600;i++){g.step();const p=w.view("fire.puffs");if(p&&p.count){puffs=Math.max(puffs,p.count);fires++;const a=p.values;for(let k=0;k<p.count;k++)if(a[k*7+5]>0){lit++;break}}if(i===20)snow0=snow();}
snow1=snow();
console.log(JSON.stringify({maxPuffs:puffs,stepsWithSmoke:fires,stepsWithFlame:lit,snow0,snow1,win:g.stats.win,killed:g.stats.killed,fell:g.stats.fell}));
