async({read,ev,w,K,line,pick,go,cut,until,L,p})=>{
await w(2);await K('Enter');L('新开一夜');
for(const d of[1.6,.6,1]){await until('cardSkip&&$("fade").textContent');await w(d);await K('KeyE');await until('!cardSkip')}
await line(.4,.7);await until('!cur&&!S.busy');
await go(['KeyA'],'focus&&focus.id==="guard"');await K('KeyE');
await line(.3,.7);await line(.45,.8);await line(.35,.7);await line(.5,.8);await line(.1);await line(.5,.9);await read(.6,.8);await ev("cur=null;$('box').classList.add('hid');S.talk=0;S.busy=0;me.act=0");
await cut("S.gate=1;S.stage=1;S.home=4;S.items.torch=1;Object.assign(me,{x:2.8,z:-22.2,dir:2,lx:-1,lz:0})");L('登记牌');
await go(['KeyA'],'me.x<2.2');await go(['KeyW'],'focus&&focus.label==="门边的登记牌"',2);await K('KeyE');await line(.4,.4);await line(1,.8);
await cut("Object.assign(me,{x:30.6,z:-2.3,dir:2,lx:-1,lz:0})");L('配电箱');await go(['KeyA'],'focus&&focus.label==="配电箱"',2);await K('KeyE');await line(.4,.4);await pick(0,.4);await line(.3,.4);
await cut("{const n=NP.shop;Object.assign(me,{x:n.x-2.2,z:n.z+.9,lx:1,lz:0})}");L('老孙');await go(['KeyD'],'focus&&focus.id==="shop"',2);await K('KeyE');await line(.3,.5);await pick(1,.4);await read(.6,.6);await ev("cur=null;$('box').classList.add('hid');S.talk=0;S.busy=0;me.act=0");
await cut("S.items.oil=1;for(const k of FIN.slice(0,6))S.doors[k]=1;S.env='night';S.envNow=1;S.min=1340;const n=NP.uncle;n.act=0;Object.assign(me,{x:n.x-2,z:n.z+.9,lx:1,lz:0})");L('六叔');await go(['KeyD'],'focus&&focus.id==="uncle"',2);await K('KeyE');await line(.4,.4);await line(1.1,.6);await pick(2,.5);await read(.7,.7);await ev("cur=null;$('box').classList.add('hid');S.talk=0;S.busy=0;me.act=0");await ev('S.items.inc=S.items.obit=1;S.dbl=1');L('路灯');await go(['KeyA','KeyS','ShiftLeft'],'me.z>.3',1);await go(['KeyA','ShiftLeft'],'S.dbl===2&&Math.abs(me.x-dbl.x)<8.2',4);await go(['KeyA'],'S.dbl===3',4);L('灯灭');await w(2);
await ev("S.stage=2;S.min=1380;enterHall();0");L('灵堂');await until('cardSkip');await ev('Object.assign(me,{x:78,z:5.2})');await w(.4);await K('KeyE');await line(.3,.6);
await go(['KeyW'],'me.z<4.9',3);await go(['KeyA'],'focus&&focus.label==="香炉"',3);await K('KeyE');await pick(1,.4);await line(.3,.5);await line(.3,.5);
await cut("Object.assign(me,{x:87.2,z:7.8,lx:1,lz:0})");L('油壶');await go(['KeyD'],'focus&&focus.label==="油壶"',2);await K('KeyE');await line(.5,.9);
await cut("Object.assign(me,{x:77.6,z:4.6,dir:1,lx:0,lz:-1})");L('添油');await until('focus');await K('KeyE');await until('cur');await line(.2,.5);await until('cur');await line(1.1);await w(1)}
