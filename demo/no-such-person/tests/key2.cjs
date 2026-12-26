const {chromium}=require(require('child_process').execSync('npm root -g').toString().trim()+'/playwright');
(async()=>{const b=await chromium.launch({channel:'chrome',headless:true,args:['--use-angle=metal','--enable-gpu','--mute-audio']});const p=await b.newPage({viewport:{width:1280,height:720}});p.on('pageerror',e=>console.log('ERR',e.message));p.on('console',m=>{if(m.type()=='error'||m.type()=='warning')console.log(m.text().slice(0,300))});
await p.goto('http://localhost:8765/demo/no-such-person/no-such-person.html');await p.waitForTimeout(1500);await p.click('#bNew');
for(let i=0;i<14&&await p.evaluate("S.mode!=='play'||S.busy>0");i++){await p.keyboard.press('KeyE');await p.waitForTimeout(700)}
await p.waitForTimeout(1500);for(let i=0;i<4&&await p.evaluate("S.busy>0");i++){await p.keyboard.press('KeyE');await p.waitForTimeout(150)}
await p.keyboard.down('KeyA');await p.waitForTimeout(700);await p.keyboard.up('KeyA');console.log(await p.evaluate("[me.x,me.z,focus&&(focus.id||focus.label)]"));
await p.keyboard.press('KeyE');for(let i=0;i<40&&!await p.evaluate("S.gate&&!S.busy");i++){await p.keyboard.press('KeyE');await p.waitForTimeout(110)}
console.log('过卡口',await p.evaluate("[S.gate,S.year,S.asked.guard]"));
await p.evaluate('typeof AC!=="undefined"&&AC?AC.close().then(()=>1):0').catch(()=>0);await Promise.race([b.close(),new Promise(r=>setTimeout(r,4000))]);process.exit(0)})();