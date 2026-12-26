// 实时走一条 60 秒路线：画面走 screencast，声音从总线录；转场用游戏自己的黑场
const O=process.env.OUT||require('os').tmpdir()+'/no-such-person';require('fs').mkdirSync(O,{recursive:true});
const fs=require('fs'),{chromium}=require(require('child_process').execSync('npm root -g').toString().trim()+'/playwright');
const D=O+'/rec';fs.rmSync(D+'/f',{recursive:true,force:true});fs.mkdirSync(D+'/f',{recursive:true});
(async()=>{const b=await chromium.launch({channel:'chrome',headless:true,args:['--use-angle=metal','--enable-gpu','--mute-audio','--hide-scrollbars','--force-device-scale-factor=1.5']});const p=await b.newPage({viewport:{width:1280,height:720},deviceScaleFactor:1.5});p.on('pageerror',e=>console.log('ERR',e.message));
await p.goto('http://localhost:8765/demo/no-such-person/no-such-person.html');await p.waitForTimeout(2500);await p.keyboard.press('KeyZ');await p.waitForTimeout(600);
const ev=s=>p.evaluate(s+';0'),w=t=>p.waitForTimeout(t*1000),K=k=>p.keyboard.press(k);
await ev(`window.dst=AC.createMediaStreamDestination();master.connect(dst);window.mr=new MediaRecorder(dst.stream,{mimeType:'audio/webm;codecs=opus',audioBitsPerSecond:256000});window.chk=[];mr.ondataavailable=e=>chk.push(e.data);mr.onstart=()=>window.at0=Date.now()/1000;mr.start();
window.cutTo=async f=>{S.busy++;await fade(1,.28);f();cam.snap=1;await wait(.12);await fade(0,.35);S.busy--}`);
const until0=()=>p.waitForFunction('window.at0');
const c=await p.context().newCDPSession(p);{const{windowId}=await c.send('Browser.getWindowForTarget');await c.send('Browser.setWindowBounds',{windowId,bounds:{width:1280,height:812}})}await p.waitForTimeout(300);const F=[];let n=0;c.on('Page.screencastFrame',e=>{const i=n++;fs.writeFile(`${D}/f/${String(i).padStart(5,'0')}.jpg`,Buffer.from(e.data,'base64'),()=>{});F.push(e.metadata.timestamp);c.send('Page.screencastFrameAck',{sessionId:e.sessionId}).catch(()=>{})});
await c.send('Page.startScreencast',{format:'jpeg',quality:93,maxWidth:1920,maxHeight:1200,everyNthFrame:1});
await until0();await w(.3);const T0=Date.now()/1000,L=t=>console.log((Date.now()/1000-T0).toFixed(1),t);
const until=async(js,max=6)=>{for(let i=0;i<max*40;i++){if(await p.evaluate('!!('+js+')'))return true;await w(.025)}console.log('没等到',js);return false};
// 等一句话打完，留 d 秒，再推进
const line=async(d=.5,q=9,max=9)=>{if(!await until('cur',max))return;const t=Date.now();while(!await p.evaluate('!cur||cur.shown')&&Date.now()-t<q*1000)await w(.02);if(await p.evaluate('cur&&!cur.shown'))await K('KeyE');await w(d);const o=await p.evaluate('cur&&cur.text');L(o);await K('KeyE');await until('!cur||cur.text!=='+JSON.stringify(o),.3)};
const read=async(d,q)=>{await until('cur');await w(q);if(await p.evaluate('cur&&!cur.shown'))await K('KeyE');await w(d);L(await p.evaluate('cur&&cur.text'))};
const pick=async(i,d=.7)=>{await until('cur&&cur.shown&&cur.opts');for(let k=0;k<i;k++){await w(.3);await K('KeyS')}await w(d);L('选 '+await p.evaluate('cur.opts[cur.sel]'));await K('KeyE')};
const go=async(ks,js,max=5)=>{for(const k of ks)await p.keyboard.down(k);const ok=await p.evaluate(`new Promise(r=>{const t=performance.now();(function f(){const o=!!(${js});if(o||performance.now()-t>${max*1000}){for(const k in keys)keys[k]=0;r(o)}else requestAnimationFrame(f)})()})`);if(!ok)console.log('没走到',js,await p.evaluate('[me.x,me.z,focus&&(focus.id||focus.label)]'));for(const k of ks)await p.keyboard.up(k)};
const cut=js=>p.evaluate(`cutTo(()=>{${js}}).then(()=>0)`);
const R=eval('('+fs.readFileSync(__dirname+'/route.js','utf8')+')');await R({read,ev,w,K,line,pick,go,cut,until,L,p});L('完');
await c.send('Page.stopScreencast');const a=await p.evaluate(`new Promise(r=>{mr.onstop=async()=>{const u=new Uint8Array(await new Blob(chk).arrayBuffer());let s='';for(let i=0;i<u.length;i+=32768)s+=String.fromCharCode(...u.subarray(i,i+32768));r([btoa(s),at0])};mr.stop()})`);
fs.writeFileSync(D+'/a.webm',Buffer.from(a[0],'base64'));fs.writeFileSync(D+'/t.json',JSON.stringify({T0,at0:a[1],F}));const G=F.slice(1).map((v,i)=>v-F[i]).sort((x,y)=>x-y);console.log('帧',n,'帧率',(n/(F[n-1]-F[0])).toFixed(1),'间隔p99',G[G.length*.99|0].toFixed(3),'最大',G.at(-1).toFixed(3),'声偏',(a[1]-T0).toFixed(3));
await ev('AC.close()').catch(()=>0);await Promise.race([b.close(),new Promise(r=>setTimeout(r,4000))]);process.exit(0)})();
