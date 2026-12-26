const O=process.env.OUT||require('os').tmpdir()+'/no-such-person';require('fs').mkdirSync(O,{recursive:true});
const {chromium}=require(require('child_process').execSync('npm root -g').toString().trim()+'/playwright');
(async()=>{const b=await chromium.launch({channel:'chrome',headless:true,args:['--use-angle=metal','--enable-gpu','--mute-audio']});const p=await b.newPage({viewport:{width:1280,height:720}});p.on('pageerror',e=>console.log('ERR',e.message));p.on('console',m=>{if(m.type()=='error')console.log(m.text().slice(0,300))});
await p.goto('http://localhost:8765/demo/no-such-person/no-such-person.html');await p.waitForTimeout(1500);await p.evaluate("S.fast=1;0");await p.click('#bNew');
const PICK=['我是一个人来的','五口','八十七','这个是给谁的？','进去看看','四根','你是谁？','五根','应一声'];
let clicks=0;const pts=[[640,360],[200,500],[1000,250],[60,60]];
// 只用鼠标点画面任意处推进，选项点按钮
const settle=async()=>{for(let i=0;i<400;i++){const s=await p.evaluate("[S.busy,!!cur,cur&&cur.opts?cur.opts.map(o=>o):null,S.mode,!!cardSkip,S.ended]");if(!s[0]&&!s[1]&&s[3]==='play'&&!s[4])return;if(s[2]&&s[2].length&&await p.evaluate("$('opts').children.length>0")){let k=s[2].findIndex(o=>PICK.includes(o));if(k<0)k=0;await p.locator('#opts button').nth(k).click({timeout:1500}).catch(()=>{})}else{const q=pts[clicks++%4];await p.mouse.click(...q)}await p.waitForTimeout(12)}console.log('卡住',await p.evaluate("[S.stage,S.busy,cur&&cur.text]"))};
const st=async t=>console.log(t,JSON.stringify(await p.evaluate("[S.stage,S.home,S.inc,S.cnt,Object.keys(S.items).join(),count(S.doors),S.torch]")));
const talk=async id=>{await p.evaluate(`{const n=NP['${id}'];Object.assign(me,{x:n.x,z:n.z+1});cam.snap=1;talkTo(n);0}`);await settle()};
const act=async l=>{const ok=await p.evaluate(`{const u=uses.find(u=>(typeof u.label==='function'?u.label():u.label)==='${l}'&&(!u.when||u.when()));if(u){if(u.x<58||me.x>58)Object.assign(me,{x:u.x,z:u.z+.6});cam.snap=1;S.busy++;Promise.resolve(u.fn()).catch(e=>console.error(e.message)).finally(()=>S.busy--)}!!u}`);if(!ok)console.log('没有调查点',l);await settle()};
await settle();await talk('guard');await st('过卡口');await talk('father');await st('拿到手电');await p.keyboard.press('KeyL');await p.waitForTimeout(250);await st('开手电');
await p.evaluate("S.cir.shop=1;0");await talk('shop');await talk('uncle');for(const k of await p.evaluate('FIN')){await talk(k);if(await p.evaluate('S.room'))await act('掀开门帘');if(await p.evaluate('S.room'))console.log('没出来',k)}await st('报丧');console.log('孩子',await p.evaluate('S.child'));
await act('光荣榜');await act('寻人启事');await act('讣告');await p.evaluate("save();0");const sv=await p.evaluate("localStorage.getItem('no-such-person-1')");
await talk('father');await st('进屋前');await act('进屋');await st('灵堂');await p.screenshot({path:O+'/n1.png'});await p.keyboard.press('KeyL');await p.waitForTimeout(200);console.log('室内提示',await p.evaluate("[$('tip').textContent,S.torch]"));
await act('香炉');await act('油壶');await act('香炉');await st('五根');await talk('h2');await talk('h4');await st('多出来的人');await act('盖好黄纸');await st('黄纸');await act('去院子里');await act('贴在门后听');await st('天亮');await act('地上的脚印');await st('结束');console.log('点击',clicks);
// 旧存档续玩：没有手电字段
const o=JSON.parse(sv);delete o.s.items.torch;delete o.s.met;await p.evaluate(v=>localStorage.setItem('no-such-person-1',v),JSON.stringify(o));await p.reload();await p.waitForTimeout(1500);await p.screenshot({path:O+'/n2.png'});await p.click('#bCont');await p.waitForTimeout(1800);console.log('续玩',JSON.stringify(await p.evaluate("[S.mode,S.stage,S.items,Object.keys(S.met).length]")));
await p.evaluate('typeof AC!=="undefined"&&AC?AC.close().then(()=>1):0').catch(()=>0);await Promise.race([b.close(),new Promise(r=>setTimeout(r,4000))]);process.exit(0)})();
