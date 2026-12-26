// 从左右两头、走和跑，记下灯灭前露面多久，并截图
const O=process.env.OUT||require('os').tmpdir()+'/no-such-person';require('fs').mkdirSync(O,{recursive:true});
const {chromium}=require(require('child_process').execSync('npm root -g').toString().trim()+'/playwright');
(async()=>{const b=await chromium.launch({channel:'chrome',headless:true,args:['--use-angle=metal','--enable-gpu','--mute-audio']});const p=await b.newPage({viewport:{width:1280,height:720}});p.on('pageerror',e=>console.log('ERR',e.message));
let i=0;for(const[x,k,run]of[[-17,'KeyD',0],[14,'KeyA',0],[-9,'KeyD',1],[14,'KeyA',1]]){i++;await p.goto('http://localhost:8765/demo/no-such-person/no-such-person.html');await p.evaluate('localStorage.clear()');await p.waitForTimeout(900);
await p.evaluate(`$('title').classList.add('hid');S.mode='play';S.gate=1;S.year=2022;S.home=4;S.env='night';S.envNow=1;S.stage=1;S.items={oil:1,inc:1,torch:1};Object.assign(me,{x:${x},z:.6,lx:${k=='KeyD'?1:-1}});cam.snap=1;S.dbl=1;window.t2=0;0`);
if(run)await p.keyboard.down('ShiftLeft');await p.keyboard.down(k);
const r=await p.evaluate("new Promise(r=>{const t=performance.now();(function f(){if(S.dbl===3||performance.now()-t>9000)r([S.dbl,+S.seen.toFixed(2),+(me.x-dbl.x).toFixed(1),dbl.x,npcs.filter(n=>n.away).map(n=>n.id).join()]);else{if(S.seen>.9&&!window.sh){window.sh=1}requestAnimationFrame(f)}})()})");
await p.screenshot({path:O+`/la${i}.png`});await p.keyboard.up(k);await p.keyboard.up('ShiftLeft');await p.waitForTimeout(2000);await p.screenshot({path:O+`/lb${i}.png`});console.log(x,k,run,JSON.stringify(r),await p.evaluate("JSON.stringify([dbl.hide,!!S.notes.dbl,npcs.filter(n=>n.away).length])"));
if(i==1){await p.evaluate("me.x=30;0");await p.waitForTimeout(200);console.log('走远后回来的人',await p.evaluate("npcs.filter(n=>n.town&&n.hide).length"))}}process.exit(0)})()
