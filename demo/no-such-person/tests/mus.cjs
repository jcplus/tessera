// 每个场景该放哪首、切换时叠几首、9 秒的测试曲循环会不会接上
const {chromium}=require(require('child_process').execSync('npm root -g').toString().trim()+'/playwright');
(async()=>{const b=await chromium.launch({channel:'chrome',headless:true,args:['--use-angle=metal','--enable-gpu','--mute-audio']});const p=await b.newPage({viewport:{width:900,height:560}});p.on('pageerror',e=>console.log('ERR',e.message));p.on('console',m=>m.type()=='error'&&console.log(m.text().slice(0,200)));
await p.goto('http://localhost:8765/demo/no-such-person/no-such-person.html');await p.waitForTimeout(1200);await p.mouse.click(20,20);
const L=async(t,js,w=2600)=>{if(js)await p.evaluate(js+';0');await p.waitForTimeout(w);console.log(t,JSON.stringify(await p.evaluate("[MUS.cur&&[MUS.cur.k,+MUS.cur.a.currentTime.toFixed(1),+MUS.cur.a.duration.toFixed(0),MUS.cur.a.paused,+MUS.cur.g.gain.value.toFixed(2)],MUS.L.map(o=>o.k+(o.end?'-':'')).join()]")))};
await L('标题');await L('标题循环','',7000);await L('标题跳到末尾','MUS.cur.a.currentTime=119',5500);await L('接上后','',4000);await L('傍晚',"$('title').classList.add('hid');S.mode='play';S.gate=1;S.stage=1;S.env='dusk';me.x=0;me.z=1;S.items={}");await L('夜里',"S.env='night'");await L('路灯下的人',"MUS.fear=S.t+4");await L('过后回夜里','',4000);
await L('灵堂',"S.stage=3;suonaOn=.6;me.x=77;me.z=6");await L('有人不对','suonaOn=0');await L('敲门',"S.stage=8;suonaOn=.5");await L('天亮',"S.stage=9;me.x=-1;me.z=-22;suonaOn=0");await L('旧曲清理','',4500);
await p.evaluate('AC.close()').catch(()=>0);await Promise.race([b.close(),new Promise(r=>setTimeout(r,4000))]);process.exit(0)})();
