import {createTessera} from "../../build/wasm/host.mjs";
import {createGame,DECK,DT} from "./game.mjs";
const T=await createTessera();
const fresh=o=>{const w=T.open("world");return [w,createGame(w,o)]};
const enemy=u=>["bug","big","burst"].includes(u.kind);
const RAD={bug:.26,burst:.35,big:1.0,heavy:.5,rifle:.28,arc:.35,aid:.35};
const bodies=w=>{const r=w.call("record",{name:"physics.bodies"});return r.value??r};
// inside a resting solid, by the engine's own shapes
const inv=(q,v)=>{const[x,y,z,s]=[-q[0],-q[1],-q[2],q[3]];const tx=2*(y*v[2]-z*v[1]),ty=2*(z*v[0]-x*v[2]),tz=2*(x*v[1]-y*v[0]);
 return[v[0]+s*tx+y*tz-z*ty,v[1]+s*ty+z*tx-x*tz,v[2]+s*tz+x*ty-y*tx]};
function solids(w,g){const fixed=new Set(g.scene.fixed.map(f=>f.id));
 return bodies(w).filter(b=>fixed.has(b.id)||g.units.get(b.id)?.kind==="ice"&&b.shape==="box").map(b=>{
  const half=b.size?b.size.map(v=>v/2):[0,1,2].map(i=>Math.max(...b.points.map(p=>Math.abs(p[i]))));
  return{id:b.id,p:b.position,q:b.rotation,half,round:!b.size}})}
const inside=(s,p,m=0)=>{const l=inv(s.q,[p[0]-s.p[0],p[1]-s.p[1],p[2]-s.p[2]]);
 return s.round?Math.abs(l[1])<s.half[1]-m&&Math.hypot(l[0],l[2])<s.half[0]*.96-m:l.every((v,i)=>Math.abs(v)<s.half[i]-m)};
const q=(a,f)=>{const s=[...a].sort((x,y)=>x-y);return s[Math.min(s.length-1,Math.floor(f*s.length))]??0};
const want=process.argv[2]??"all";
const run=n=>want==="all"||want===n;

if(run("demo")){ // scale, overlap, penetration, timing, over the 80 s demo, twice for repeatability
 const digests=[];
 for(let pass=0;pass<2;pass++){
  const [w,g]=fresh({});const times=[],w3=[],dig=[];let peak=0,pairs=0,close=0,under=0,inSolid=0,vmax=0;
  for(let i=0;i<1600;i++){
   const t0=performance.now();g.step();const ms=performance.now()-t0;times.push(ms);
   const es=[...g.units.values()].filter(enemy);peak=Math.max(peak,es.length);
   if(i*DT>=48&&es.length>=300)w3.push(ms);
   if(i%100===99){let h=0;for(const [id,s] of g.poses())for(const v of [id,...s.p,...s.q])h=Math.imul(h^Math.fround(v)*1e5,16777619)|0;dig.push(h)}
   if(pass)continue;
   const live=[...g.units.values()].filter(u=>enemy(u)||["heavy","rifle","arc","aid"].includes(u.kind)).map(u=>[g.poses().get(u.id).p,g.poses().get(u.id).v,u]);
   for(const [p,v] of live)vmax=Math.max(vmax,Math.hypot(v[0],v[2]));
   const grid=new Map();for(const e of live){const k=(e[0][0]|0)+","+(e[0][2]|0);(grid.get(k)??grid.set(k,[]).get(k)).push(e)}
   for(const a of live){const x=a[0][0]|0,z=a[0][2]|0;for(let dx=-2;dx<=2;dx++)for(let dz=-2;dz<=2;dz++)for(const b of grid.get((x+dx)+","+(z+dz))??[]){
     if(b[2].id<=a[2].id)continue;const d=Math.hypot(a[0][0]-b[0][0],a[0][1]-b[0][1],a[0][2]-b[0][2]),r=RAD[a[2].kind]+RAD[b[2].kind];
     if(d<r*1.5){pairs++;if(d<r*.7)close++}}}
   if(i%4===0){const ground=w.call("world.sample",{points:live.map(e=>[e[0][0],e[0][2]])}).points;const so=solids(w,g);
    live.forEach(([p],k)=>{if(ground[k][0]>DECK-.5&&p[1]>DECK-2&&p[1]<ground[k][0]-.1)under++;if(so.some(s=>inside(s,p)))inSolid++})}
  }
  digests.push(dig.join());
  if(!pass)console.log("demo",JSON.stringify({peak,overlapShare:(close/pairs*100).toFixed(2)+"% of near pairs",pairs,under,inSolid,vmax:vmax.toFixed(1),
    step_med:q(times,.5).toFixed(1),step_p95:q(times,.95).toFixed(1),step_max:q(times,1).toFixed(0),w3_300:w3.length&&[q(w3,.5).toFixed(1),q(w3,.95).toFixed(1),w3.length],
    killed:g.stats.killed,fell:g.stats.fell,frozen:g.stats.frozen,shattered:g.stats.shattered,spawned:g.stats.spawned,
    squad:[...g.units.values()].filter(u=>RAD[u.kind]&&!enemy(u)).map(u=>u.kind+":"+Math.round(u.hp))}));
  w.close();
 }
 console.log("repeat identical",digests[0]===digests[1]);
}
const bare=o=>{const [w,g]=fresh({scripted:false,unarmed:true,...o});for(const u of [...g.units.values()])g.api.remove(u);g.api.flush();return[w,g]};
if(run("arrive")){
 const [w,g]=bare({goal:[50,66]});const all=new Set(),reach=new Set();let n=0,first=0;
 for(let i=0;i<1200;i++){ // 300 bugs from the nest, a row at a time
  if(n<300&&i%4===0)for(let k=0;k<6&&n<300;k++){const u=g.api.spawn("bug",106-k*.9,27+(i/4%5)*1.05);all.add(u.id);n++}
  g.step();for(const id of all){const s=g.poses().get(id);if(s&&s.p[0]<80&&s.p[1]>29.5){reach.add(id);first||=i*DT}}}
 console.log("arrive",JSON.stringify({spawned:n,reached:reach.size,share:(reach.size/n*100).toFixed(1),fell:g.stats.fell,left:[...g.units.values()].filter(enemy).length,first}));w.close();
}
if(run("lone")){
 const [w,g]=bare({goal:[50,66]});const all=new Set(),reach=new Set();let n=0;
 for(let i=0;i<3200;i++){if(n<40&&i%50===0){all.add(g.api.spawn("bug",106,29).id);n++}
  g.step();for(const id of all){const s=g.poses().get(id);if(s&&s.p[0]<80&&s.p[1]>29.5)reach.add(id)}}
 console.log("lone",JSON.stringify({spawned:n,reached:reach.size,fell:g.stats.fell}));w.close();
}
if(run("sight")){
 const [w,g]=bare({});let shots=0,onTarget=0,through=0,blocked=0,seed=1;const rnd=()=>(seed=seed*16807%2147483647)/2147483647;
 const marks=[];for(const [x,z] of [[36,53],[39,66],[66,74],[50,57],[30,74],[60,45],[68,55],[44,55],[56,64],[27,70],[22,60],[46,41.8]]){marks.push(g.api.spawn("bug",x,z))}
 for(let i=0;i<20;i++)g.step();const so=solids(w,g);const sites=w.call("record",{name:"settlement.sites"});const tower=(sites.value??sites)[0];
 while(shots<2000){const from=[24+rnd()*52,DECK+.3+rnd()*1.4,44+rnd()*32];if(so.some(s=>inside(s,from)))continue;
  const t=marks[shots%marks.length],p=g.poses().get(t.id).p,d=[0,1,2].map(i=>p[i]-from[i]),len=Math.hypot(...d);shots++;
  let solid=false;for(let s=0;s<len-.5;s+=.05){const pt=from.map((v,i)=>v+d[i]*s/len);if(so.some(o=>inside(o,pt,.01))||Math.abs(pt[0]-tower.x)<tower.w/2-.05&&Math.abs(pt[2]-tower.z)<tower.d/2-.05){solid=true;break}}
  const h=w.call("world.raycast",{origin:from,direction:d,max_distance:len+1});const hit=h.hit&&h.kind==="body"&&h.id===t.id;
  if(solid){blocked++;if(hit)through++}else if(hit)onTarget++}
 console.log("sight",JSON.stringify({shots,with_solid_between:blocked,hit_through:through,clear_hits:onTarget}));w.close();
}
if(run("wall")){
 const [w,g]=bare({goal:[50,60]});const bugs=[];
 for(let i=0;i<60;i++)bugs.push(g.api.spawn("bug",94+(i%6)*.9,58+Math.floor(i/6)*.42));
 for(let i=0;i<20;i++)g.step();
 // A wall across the southern two thirds of the bridge.
 const wall=[];for(let z=59;z<=62.6;z+=.72){const u=g.api.spawn("ice",88,z);wall.push(u)}
 const behind=()=>bugs.filter(b=>{const p=g.poses().get(b.id)?.p;return p&&p[0]>88.4&&p[0]<93&&p[2]>58.8});
 let turned=null;const t0=g.tick;
 for(let i=0;i<100;i++){g.step();const list=behind();const ok=list.filter(b=>{const u=g.units.get(b.id),v=g.poses().get(b.id).v;return Math.hypot(v[0],v[2])<.5||u.heading&&u.heading[1]<-.25});
  if(turned===null&&list.length&&ok.length>=.8*list.length)turned=(g.tick-t0)*DT}
 const before=bugs.filter(b=>(g.poses().get(b.id)?.p[0]??0)<87.5).length;
 for(const u of wall)g.api.remove(u);const t1=g.tick;const had=new Set(bugs.filter(b=>(g.poses().get(b.id)?.p[0]??0)<88).map(b=>b.id));let again=null;
 for(let i=0;i<200&&again===null;i++){g.step();if(bugs.some(b=>{const p=g.poses().get(b.id)?.p;return p&&!had.has(b.id)&&p[0]<88&&p[2]>58.8}))again=(g.tick-t1)*DT}
 console.log("wall",JSON.stringify({turned_s:turned,passed_round_in_5s:before,reopen_s:again,fell:g.stats.fell}));w.close();
}
if(run("blast")){
 const [w,g]=bare({});const a=g.api.spawn("bug",53,70),b=g.api.spawn("bug",47,70);
 w.call("physics.add",{material:"metal",size:[.4,2,4],position:[48.5,DECK+1.01,70]});for(let i=0;i<10;i++)g.step();
 g.api.readPoses();const was=new Map([a,b].map(u=>[u.id,g.poses().get(u.id).v]));
 w.call("physics.blast",{center:[50,DECK,70],radius:6,strength:400});g.api.readPoses();
 const sp=u=>Math.hypot(...g.poses().get(u.id).v.map((x,i)=>x-was.get(u.id)[i]));
 console.log("blast",JSON.stringify({open:sp(a).toFixed(2),behind:sp(b).toFixed(2),share:(sp(b)/sp(a)*100).toFixed(0)}));w.close();
}
if(run("stress")){
 for(const n of [100,300,600,1000]){const [w,g]=bare({goal:[50,60]});let k=0;
  for(let z=42.5;k<n&&z<78;z+=.75)for(let x=54;k<n&&x<78;x+=.95){g.api.spawn("bug",x,z);k++}
  const t=[];for(let i=0;i<100;i++){const a=performance.now();g.step();t.push(performance.now()-a)}
  console.log("stress",n,k,"median",q(t,.5).toFixed(1),"p95",q(t,.95).toFixed(1));w.close()}
}
