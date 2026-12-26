const O=process.env.OUT||require('os').tmpdir()+'/no-such-person';require('fs').mkdirSync(O,{recursive:true});
const {chromium}=require(require('child_process').execSync('npm root -g').toString().trim()+'/playwright');
(async()=>{const b=await chromium.launch({channel:'chrome',headless:true,args:['--use-angle=metal','--enable-gpu','--mute-audio']});const p=await b.newPage({viewport:{width:1280,height:720}});p.on('pageerror',e=>console.log('ERR',e.message));
await p.goto('http://localhost:8765/demo/no-such-person/no-such-person.html');await p.waitForTimeout(2000);
await p.evaluate("S.fast=1;$('title').classList.add('hid');S.mode='play';S.gate=1;S.year=2022;S.home=4;S.env='night';S.envNow=1;S.stage=1;S.items={oil:1,inc:1};Object.assign(me,{x:-10,z:1.5});cam.snap=1;later();0");
await p.keyboard.down('KeyD');for(let i=0;i<40;i++){await p.waitForTimeout(150);if(await p.evaluate("S.dbl===2&&Math.abs(me.x-dbl.x)<10"))break}await p.screenshot({path:O+'/dbl.png'});for(let i=0;i<30&&await p.evaluate("S.dbl<3");i++)await p.waitForTimeout(100);await p.keyboard.up('KeyD');await p.waitForTimeout(2200);
console.log(await p.evaluate("[S.dbl,dbl.hide,!!S.notes.dbl,prints.length]"));
await p.keyboard.press('Tab');await p.waitForTimeout(200);console.log('面板',await p.evaluate("!$('panel').classList.contains('hid')"));await p.click('#tabs button:nth-child(2)');console.log(await p.evaluate("$('log').textContent.slice(0,20)"));await p.click('#tabs button:nth-child(3)');console.log('合上',await p.evaluate("$('panel').classList.contains('hid')"));
await p.evaluate('typeof AC!=="undefined"&&AC?AC.close().then(()=>1):0').catch(()=>0);await Promise.race([b.close(),new Promise(r=>setTimeout(r,4000))]);process.exit(0)})();
