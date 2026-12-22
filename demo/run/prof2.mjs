import {createTessera} from "../../build/wasm/host.mjs";
import {createGame} from "./game.mjs";
const T=await createTessera(),w=T.open("world"),g=createGame(w);
let cur={};const call=w.call.bind(w),tick=w.tick.bind(w);
const add=(n,t)=>cur[n]=(cur[n]??0)+t;
w.call=(n,a)=>{const t=performance.now(),r=call(n,a);add(n,performance.now()-t);return r};
w.tick=d=>{const t=performance.now(),r=tick(d);add("tick",performance.now()-t);return r};
const tot={};const worst=[];
for(let i=0;i<1600;i++){cur={};const t=performance.now();g.step();const ms=performance.now()-t;for(const n in cur)tot[n]=(tot[n]??0)+cur[n];if(ms>150)worst.push([i,Math.round(ms),Object.entries(cur).sort((a,b)=>b[1]-a[1]).slice(0,3).map(([n,v])=>n+":"+v.toFixed(0)).join(" ")])}
for(const [n,v] of Object.entries(tot).sort((a,b)=>b[1]-a[1]).slice(0,10))console.log(n,(v/1600).toFixed(2));
console.log(worst.length,JSON.stringify(worst.slice(0,8)));
