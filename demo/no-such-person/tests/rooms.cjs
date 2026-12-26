// 逐间：从门口按 E 进去，每个调查点都要走得到并能触发，再走到门口出来
const {chromium}=require(require('child_process').execSync('npm root -g').toString().trim()+'/playwright');
(async()=>{const b=await chromium.launch({channel:'chrome',headless:true,args:['--use-angle=metal','--enable-gpu','--mute-audio']});const p=await b.newPage({viewport:{width:900,height:560}});p.on('pageerror',e=>console.log('ERR',e.message));
await p.goto('http://localhost:8765/demo/no-such-person/no-such-person.html');await p.waitForTimeout(1500);
await p.evaluate("S.fast=1;$('title').classList.add('hid');S.mode='play';S.gate=1;S.year=2022;S.home=4;S.env='dusk';S.envNow=1;S.stage=1;S.items={torch:1,oil:1};AN.cut=1;0");
const lab="(u=>typeof u.label==='function'?u.label():u.label)";
const done=async()=>{for(let i=0;i<200;i++){const s=await p.evaluate("[S.busy,!!cur,!!cardSkip,!$('fade')||1]");if(!s[0]&&!s[1]&&!s[2])return 1;await p.mouse.click(450,300);await p.waitForTimeout(12)}console.log('卡住')};
for(const k of process.argv.slice(2)){
 const r=await p.evaluate(`(()=>{if('${k}'==='d05')S.child=1;const u=uses.find(u=>u.when&&${lab}(u).startsWith('进')&&Math.abs(u.x-HO['${k}'].gx)<.01&&Math.abs(u.z-HO['${k}'].z-.75)<.01);Object.assign(me,{x:u.x,z:u.z+.45,lz:-1,lx:0,dir:1});cam.snap=1;return [hit(me.x,me.z),u.when()]})()`);
 await p.waitForTimeout(120);await p.keyboard.press('KeyE');await p.waitForTimeout(300);await done();await p.waitForTimeout(150);
 const s=await p.evaluate(`(()=>{const o=RM['${k}'];if(S.room!=='${k}')return '没进去 '+S.room;
  // 从出生点漫水填，算出走得到的格子
  const g=.1,K=(i,j)=>i+','+j,q=[[Math.round((me.x-RX)/g),Math.round(me.z/g)]],V=new Set([K(...q[0])]);while(q.length){const[i,j]=q.pop();for(const[a,b]of[[1,0],[-1,0],[0,1],[0,-1]]){const x=i+a,y=j+b;if(V.has(K(x,y))||x<0||y<0||x*g>o.w||y*g>o.d||hit(RX+x*g,y*g))continue;V.add(K(x,y));q.push([x,y])}}
  const pts=[...V].map(s=>s.split(',').map(v=>v*g)),bad=[],ok=[];for(const u of uses){if(u.x<100||!u.when||!u.when())continue;let m=9,at;for(const[x,z]of pts){const d=Math.hypot(RX+x-u.x,z-u.z);if(d<m){m=d;at=[x,z]}}(m<u.r*.8?ok:bad).push(${lab}(u)+':'+m.toFixed(2));u._at=at}
  return {stuck:hit(me.x,me.z),free:(V.size*g*g).toFixed(1),ok:ok.length,bad}})()`);
 const labs=await p.evaluate(`uses.filter(u=>u.x>100&&u.when&&u.when()&&${lab}(u)!=='出去').map(${lab})`);let miss=[];
 for(const l of labs){await p.evaluate(`{const u=uses.find(u=>u.x>100&&u.when&&u.when()&&${lab}(u)==='${l}');Object.assign(me,{x:RX+u._at[0],z:u._at[1]});0}`);await p.waitForTimeout(60);await p.keyboard.press('KeyE');await p.waitForTimeout(60);if(!await p.evaluate("S.busy||!!cur"))miss.push(l);await done()}
 await p.evaluate("{const o=RM[S.room];Object.assign(me,{x:o.ex,z:o.d-.8});save();0}");const sv=await p.evaluate("(()=>{const o=JSON.parse(localStorage.getItem('no-such-person-1'));return [o.x,o.z]})()");
 await p.waitForTimeout(60);await p.keyboard.press('KeyE');await p.waitForTimeout(250);await done();await p.waitForTimeout(100);
 console.log(k,JSON.stringify(r),JSON.stringify(s),'漏',miss.join(),'存',sv.map(v=>v.toFixed(1)).join(),'出来',JSON.stringify(await p.evaluate("[S.room,+me.x.toFixed(1),+me.z.toFixed(1),hit(me.x,me.z)]")))}
console.log('见闻',await p.evaluate("Object.keys(S.notes).length"));await p.evaluate('typeof AC!=="undefined"&&AC?AC.close().then(()=>1):0').catch(()=>0);await Promise.race([b.close(),new Promise(r=>setTimeout(r,4000))]);process.exit(0)})();
