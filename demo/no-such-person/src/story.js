
const knock=(v=1)=>{if(S.stage>=7)AN.knock=1;sfx('knock',v)};
// ───────────────────────── 状态
const FIN=['d01','d02','d03','d04','d05','d06','d07','d08','d09','d10','d11','d12'];
const S={mode:'boot',t:0,env:'dusk',envNow:1,stage:0,gate:0,busy:0,dim:1,glitch:0,torch:0,altar:.8,inc:0,home:0,items:{},doors:{},open:{},asked:{},skip:{},exits:{},notes:{},met:{},cir:{flat:1,cold:1,shop:0},cut:'',ans:0,cnt:4,child:0,dbl:0,yard:1,year:2026,min:1072,paper:0,ended:0,room:''};
const me={x:42.6,z:1.4,dir:2,flip:0,f:0,ph:0,lx:-1,lz:0,pose:0};
const dbl=addNpc('dbl','门外的人',0,0,0,0,{look:'me',hide:1});
[['h1','父亲',74.6],['h3','六叔',75.8],['h2','母亲',77],['h4','跪着的人',78.2]].forEach(([k,n,x])=>addNpc(k,n,x,6.15,1,3,{hide:1,noShadow:k==='h4',in:1}));
const KEEP=['open','torch','met','stage','gate','items','doors','asked','skip','exits','notes','cir','cut','ans','cnt','child','dbl','ended','home','year','env','min'];
const save=()=>{try{localStorage.setItem('no-such-person-1',JSON.stringify({s:Object.fromEntries(KEEP.map(k=>[k,S[k]])),x:S.room?HO[S.room].gx:me.x,z:S.room?HO[S.room].z+1.05:me.z}))}catch(e){}};
const loadSave=()=>{try{return JSON.parse(localStorage.getItem('no-such-person-1'))}catch(e){return null}};
const count=o=>Object.keys(o).length;

// ───────────────────────── 对话
let cur=null;const wait=s=>new Promise(r=>setTimeout(r,s*1000));
function openBox(who,text,opts){return new Promise(res=>{const nar=text[0]==='*';if(S.talk)S.talk.act=S.talk.keep||(!nar&&who?mood(S.talk,text):0);if(nar)text=text.slice(1);const b=$('box');b.classList.remove('hid','end');$('who').textContent=who;$('who').classList.toggle('hid',nar||!who);b.classList.toggle('nar',nar);b.classList.toggle('named',!nar&&!!who);b.classList.toggle('ask',!!opts);$('opts').innerHTML='';S.busy++;cur={text,voice:nar?null:voiceOf(who),hold:0,n:0,opts,sel:0,res,shown:false,nar,t0:performance.now()};putText(0);const x=$('txt'),q=x.offsetWidth/x.offsetHeight;b.classList.toggle('s1',q>7);b.classList.toggle('s2',q>4.2&&q<=7)})}
// 没打出来的字先占着位置，框从一开始就是这句话的大小
const putText=n=>{const a=document.createElement('span'),b=document.createElement('span'),i=document.createElement('i');a.textContent=cur.text.slice(0,n);b.textContent=cur.text.slice(n);b.style.visibility='hidden';i.className='nx';$('txt').replaceChildren(a,b,i)};
// 手画红圈：按被圈住的东西的实际大小选一张圈，再套上去
const RING=k=>'r'+k;function ring(el,px=16,py=9){let r=el.querySelector(':scope>.ring');if(!r){r=document.createElement('i');r.className='ring';el.append(r)}const w=el.offsetWidth*1.2+px*1.4,h=el.offsetHeight*1.36+py,q=w/h,k=q>3.6?1:q>1.7?2:3;r.className='ring '+RING(k)+(1+(el.textContent.length+(el.dataset.i|0))%3);const X=px*1.4;r.style.cssText=`left:calc(-10% - ${X/2}px);top:calc(-18% - ${py/2}px);width:calc(120% + ${X}px);height:calc(136% + ${py}px)`;return r}
const unring=el=>{const r=el.querySelector(':scope>.ring');if(r)r.remove()};
const say=(who,text)=>openBox(who,text),ask=(who,text,opts)=>openBox(who,text,opts);
const lines=async(who,...l)=>{for(const t of l)await say(who,t)};
function showOpts(){cur.shown=true;$('box').classList.toggle('end',!cur.opts);putText(cur.text.length);if(cur.opts){cur.opts.forEach((t,i)=>{const b=document.createElement('button'),q=document.createElement('span');q.textContent=t;q.dataset.i=i;b.append(q);b.onpointerenter=()=>{if(cur&&cur.shown&&cur.sel!==i){cur.sel=i;mark()}};b.onclick=e=>{e.stopPropagation();if(cur&&cur.shown){cur.sel=i;closeBox()}};$('opts').append(b)});mark()}}
const mark=()=>[...$('opts').children].forEach((b,i)=>{const on=i===cur.sel;b.classList.toggle('on',on);on?ring(b.firstChild):unring(b.firstChild)});
function closeBox(){const c=cur;cur=null;$('box').classList.add('hid');S.busy--;sfx(c.opts?'pick':'next');c.res(c.sel)}
function advance(){if(!cur)return;if(!cur.shown)showOpts();else closeBox()}
// 点画面任何地方都能往下走；有选项时要点选项
addEventListener('click',e=>{if(menuOn||panelOn||e.target.closest('#touch,#opts button,#title,#panel,#menu'))return;audio();if(cur&&performance.now()-cur.t0>120&&(!cur.shown||!cur.opts))advance()});
function tickBox(dt){if(!cur||cur.shown)return;const o=cur.n|0;if(cur.hold>0&&!S.fast){cur.hold-=dt;return}cur.n+=dt*(S.fast?400:cur.voice?cur.voice.sp*(S.talk&&S.talk.act==='sigh'?.85:1):26);const n=Math.min(cur.n|0,cur.text.length);if(n!==o){putText(n);if(cur.voice){speak(cur.text[n-1],n-1,cur.text);cur.hold=HOLD[cur.text[n-1]]||0}}if(n>=cur.text.length)showOpts()}
let fadeV=1,fadeT=1;const fade=async(v,s=1)=>{$('fade').style.transition=`opacity ${s}s`;$('fade').style.opacity=v;await wait(S.fast?.02:s)};
const card=async(t,s=3)=>{const d=document.createElement('div'),q=document.createElement('p');d.className='card';q.textContent=t;d.append(q);$('fade').replaceChildren(d);await wait(.05);d.style.opacity=1;let k;const p=new Promise(r=>k=r);cardSkip=k;await Promise.race([wait(S.fast?.05:s),p]);cardSkip=null;d.style.opacity=0;await wait(S.fast?.02:.8);$('fade').replaceChildren()};let cardSkip=null;

// ───────────────────────── 见闻
const note=(k,title,text)=>{if(S.notes[k])return;S.notes[k]=[title,text];sfx('write')};
const clean=a=>a.map(t=>t.replace(/^\*/,'')).join('');
function goal(){let t='';const d=count(S.doors);
	if(S.ended)t='天亮了。镇上还能走走。';else if(!S.gate)t='路口有人在登记。';else if(S.stage===0)t='回家。沈家在北街中段，门口挂着白布。';
	else if(S.stage===1){const L=[[`报丧，挨家磕头 ${Math.min(d,6)}/6`,d>=6],['找小卖部老孙拿灯油',S.items.oil],['去纸扎铺找六叔拿香和讣告',S.items.inc]];t=L.map(([a,b])=>b?`<i>${a}</i>`:a).join('<br>')+(L.every(v=>v[1])?'<br>回家':'')}
	else t={2:'进屋守灵',3:'先点人。几个人，点几根香',4:'去里屋添灯油',5:'回灵前添油',6:S.sawMom?'灯照着，人人都有影子':'人数不对。问问他们',7:'黄纸滑下来了，去棺材边盖好',8:'有人在敲院门',9:'出门看看'}[S.stage]||'';
	$('bL').classList.toggle('has',!!S.items.torch&&(me.x<58||!!S.room));const g=$('goal');if(g._t!==t){g._t=t;g.innerHTML=t}
	const m=S.min|0,dt=`<b>${String((m/60|0)%24).padStart(2,'0')}:${String(m%60).padStart(2,'0')}</b>${S.year===2026?'2026年12月25日':(S.min>=1440?'2022年12月24日':'2022年12月23日')}`,D_=$('date');if(D_._t!==dt){D_._t=dt;D_.innerHTML=dt}
	const h=S.home,H_=$('home');if(H_._t!==h){H_._t=h;H_.innerHTML=h?`<div>${Array.from({length:h},(_,i)=>`<i class="p${i>3?5:i}"></i>`).join('')}</div><span>家里 ${h} 人</span>`:''}}

// ───────────────────────── 与人说话
// 八个朝向：按方向角取最近的一个
const turn=(n,dx,dz)=>{const a=Math.abs(dx),b=Math.abs(dz);if(a+b<1e-5)return;n.dir=b<.414*a?2:a<.414*b?(dz>0?0:1):dz>0?5:6;n.flip=(n.dir===2||n.dir>4)&&dx>0};
const face=(n,o)=>{if(n.pose)return;turn(n,o.x-n.x,o.z-n.z)};
// 主角做一个动作：k 按先后给出 [姿势, 秒数]
async function mime(...k){const o=me.act;for(const[a,s]of k){me.act=a;me.mv=0;await wait(S.fast?.01:s)}me.act=o&&k.length<1?o:0}
// 说话的人边说边做：问话抬手，含糊其辞时压低声音，否认时摆手，沉默时低头
const mood=(n,t)=>{const o=CAST[n.look||n.id];if(!o||!o.a)return 0;if(o.a.say===undefined)return n.id==='h4'?0:'look';const k=/^……|唉|死|没了|走了|哭/.test(t)?'sigh':/没有|不是|不能|不行|别|不知道|不敢/.test(t)?'no':/听|夜里|昨天|他们|那个|悄/.test(t)?'low':/[？！]|你/.test(t)?'say':['say','own','low'][t.length%3];return o.a[k]===undefined?'say':k};
async function talkTo(n){
	S.busy++;S.met[n.id]=1;face(n,me);face(me,n);S.talk=n;n.hab=-1;
	const f=TALK[n.id];if(f)await f(n);else await common(n);
	S.talk=0;n.act=0;if(n.home&&!n.stay){n.dir=n.home[0];n.flip=n.home[1]}S.busy--;if(!S.ended&&S.stage<2)save()}
async function kowtow(n){if(S.stage!==1||!FIN.includes(n.id)||S.doors[n.id])return;sfx('kneel');await mime(['kneel',.45]);sfx('bow');await mime(['bow',1],['kneel',.35],['rise',.4]);S.doors[n.id]=1;S.min+=11;await say('','*我在门口磕了一个头。')}
async function common(n){
	await kowtow(n);
	if(S.asked[n.id]){const l=n.deep[n.deep.length-1];return say(n.name,l)}
	await lines(n.name,...n.open);
	if(!n.ask)return;
	const r=await ask('',n.id==='yan'?'*她等着我说话。':'*要不要问？',[n.ask,'不问']);
	if(r===0){await lines(n.name,...n.deep);S.asked[n.id]=1;delete S.skip[n.id];S.min+=4;note(n.id,n.title,clean([...n.open,...n.deep]))}else{S.skip[n.id]=n.title;await say('','*我点了点头，走开了。')}}
const TALK={
guard:async n=>{if(S.gate){await lines(n.name,S.ended?'出去？手续还没下来呢。再等等。':'天黑了别往外走。你看，外头的路都不好。');return}
	await lines(n.name,'站住。扫码，登记。');await say('','*我把手机递过去。屏幕上写着：该号码尚未启用。');S.glitch=1;sfx('glitch');await wait(S.fast?.02:.45);S.year=2022;S.min=1086;S.glitch=0;
	await lines(n.name,'这什么码？没见过。算了，手写吧。','今天几号来着……二零二二年，十二月二十三。姓名？');await say('我','沈耀。');await lines(n.name,'哦，沈家老二。你奶奶今天早上走的。快回去吧，等着你呢。','*他在“同行人数”那一栏，写了一个 2。');
	const r=await ask('','*要不要问？',['我是一个人来的','不问']);if(r===0){S.asked.guard=1;note('guard',n.title,'同行人数，两位。他说，后面那个先过去了。');await lines(n.name,'*他抬头往我身后看了看。','后面那个？他先过去了。')}else S.skip.guard=n.title;
	S.gate=1;sfx('bar');await say(n.name,'北街，挂白布的就是。哎，杆子放下来就不抬了啊，今天就到这儿。')},
father:async n=>{if(S.stage===0){await lines(n.name,'回来了。','别哭。眼泪不能滴到她身上。','先去报丧。挨家磕头，不进人家的门，不说闲话。磕够六家再回来。','灯油没了，找老孙要。香和讣告在你六叔那儿，年岁让你写。','天黑得早。门后头那把手电，拿上。');S.stage=1;S.home=4;await gain('torch');await say(n.name,'快去快回。人齐了，才能点香。');await say('','*四年前的今天夜里，我也回来过。那天的事，我跟谁都没有说全。');return}
	if(S.stage===1){if(count(S.doors)>=6&&S.items.oil&&S.items.inc){await lines(n.name,'都齐了？','进屋吧。今天夜里，不管谁叫，都别应。');if(S.child)await say(n.name,'*他看了看我身后的孩子，没说话，把灵棚底下的火盆往外挪了挪。');S.stage=2;S.min=Math.max(S.min,1380);S.env='night';save();return}return say(n.name,'还差着呢。快去。')}
	if(S.ended)return lines(n.name,'昨晚睡着了？我看你一宿没动。');return say(n.name,'进屋。')},
shop:async n=>{await wait(0);if(S.stage<1)return lines(n.name,'哟，回来了？节哀啊。先回家看看吧。');
	if(S.items.oil)return lines(n.name,'五口，五两。没错的。');
	if(!S.cir.shop)return lines(n.name,'要灯油？黑灯瞎火的，我上哪儿给你找。','变压器带不动，镇上三路电只够合两路。我这一路让人拉了。','配电箱在东头，数据中心和三号楼中间那个铁柜子。');
	await say(n.name,'亮了亮了。灯油按册子给，一户一份，几口人，给几两。');const r=await ask(n.name,'你家几口？',['四口','五口','六口']);
	if(r!==1)return lines(n.name,'册子上不是这个数。','你家大门边上贴着呢，回去看看再来。');
	await lines(n.name,'五口，五两。对得上。','*他把油称好，又往瓶子里添了一点。','你姐以前老来买麻糖，一买两块，给你带一块。……当我没说。');await gain('oil');await gain('candy');S.min+=14;note('shop','五两灯油','家里坐着四口人，册子上写着五口。老孙是按册子给的。');later()},
uncle:async n=>{if(S.stage<1)return lines(n.name,'回来了？先见你爸去。');if(S.items.inc)return lines(n.name,'拿好了，别淋着雪。纸人淋了雪，脸就花了。');
	await lines(n.name,'来得正好。讣告就差一个数，你奶奶的岁数，你来写。','民国二十七年生人，册子上写的一九三八。按老规矩，虚岁先加一。天一岁，地一岁，再加两岁。');
	const r=await ask(n.name,'今年，多大了？',['八十四','八十五','八十七','九十一']);
	if(r===3){await lines(n.name,'*他停了笔，抬头看了我很久。','九十一，那是四年以后。','你急什么。');S.asked.y91=1;note('y91','九十一岁','我按二〇二六年算的。六叔说，那是四年以后，你急什么。');return}
	if(r!==2)return lines(n.name,'写少了，底下不认。今年是哪一年，你再想想，慢慢算。');
	await lines(n.name,'八十七。好字。','香在这儿，数好了的。童男童女一对，先搁我这儿，明天送过去。','这个多给你一个。先放着，用得上。');await say('','*第三个纸人是个大人。黑羽绒服，左胳膊缠着白布，没有画眼睛。');
	const q=await ask('','*要不要问？',['这个是给谁的？','不问']);if(q===0){S.asked.uncle=1;note('uncle','第三个纸人','六叔多给了一个。他说，家里缺一个，就得补一个。');await lines(n.name,'家里缺一个，就得补一个。','数得对，日子才过得下去。')}else S.skip.uncle='第三个纸人';
	await gain('inc');await gain('obit');S.min+=16;later()},
d05:async n=>{if(S.child)return lines(n.name,'奶奶还在睡。');await kowtow(n);await lines(n.name,...n.open);if(S.skip.d05&&S.stage!==1)return;
	const r=await ask('','*报丧的人，不进人家的门。',['进去看看','磕完头就走']);if(r===1){S.skip.d05=n.title;return say('','*我把门带上了一点。门缝里，低处有一只手。')}
	await enterRoom('d05');await look_('屋里比外面还冷。孩子没有跟进来，站在门口看着我。')()},
paperA:async()=>say('','*童女。脸上两团红，眼睛只画了一道线。'),paperB:async()=>say('','*童男。规矩是能画眼，不能点睛。'),paperC:async()=>say('','*黑羽绒服，左胳膊缠着白布。它的鞋是湿的。'),
mother:async n=>S.stage>=3?lines(n.name,'饿不饿？丸子马上就好。','你姐……你姐夫家那边，明天来几个人来着？你看我这脑子。'):say(n.name,'先忙去。'),
h1:async n=>say(n.name,S.stage===3?'先点人。几个人，点几根。':S.stage<5?'灯要灭了。快去。':'跪着，别东张西望。'),h3:async n=>say(n.name,S.stage<6?'香要插直。':'点了几根，就是几个人。你自己数。'),
h2:async n=>{if(S.stage!==6)return say(n.name,'*她在叠元宝，嘴里念着数。');await lines(n.name,'那是谁？','*她头也没抬，接着叠元宝。','你堂弟吧。','……哪个？');S.sawMom=1;note('h2','哪个','灵前多了一个人。母亲说，是你堂弟吧。过了一会儿她问，哪个？')},
h4:async n=>{await lines('','*它低着头，和别人穿得一样。','*灯照过去，别人身后都拖着影子。它身后的地上，什么都没有。');const r=await ask('','*……',['你是谁？','不问']);suonaOn=0;
	if(r===0){S.asked.h4=1;n.keep='own';await say('','*它把头抬起来一点。帽子底下有人小声说话。');const q=await ask('跪着的人','点了几根？',['四根','五根']);S.cnt=q?5:4;await say('跪着的人',q?'五根。……那就好。':'……数错了。');note('h4','第五根香','我点了四根，烧着五根。它问我，点了几根。我说，'+(q?'五根。':'四根。'))}else{S.skip.h4='灵前多出来的那个人';S.cnt=4;await say('','*我转过头，看着火盆。')}
	sfx('blow');sfx('fright');S.dim=.02;me.act='fright';await wait(S.fast?.02:1.3);me.act=0;NP.h4.hide=1;S.inc=S.cnt;S.home=S.cnt;S.dim=1;await say('','*灯晃了一下。灵前又是三个人。');S.stage=7;S.paper=1;S.min=1440+180;suonaOn=.5}};
// ───────────────────────── 道具
const ITEM={phone:[6,'手机','屏幕裂了。号码尚未启用，打不出去，也没有人打进来。','时间停在我进镇的那一分钟。'],cloth:[7,'白孝布','缠在左胳膊上，三婶说缠紧点，别掉。','家里有人走了，才缠这个。'],map:[10,'镇子的草图','我凭记性画的。路都对，就是哪一条都出不去。'],
torch:[0,'手电','我爸放在门后头的，铁皮壳，沉。','按 L 打开，再按 L 关上。'],oil:[1,'灯油','五两。一户一份，几口人，给几两。','老孙按册子给的。册子上写着五口。'],candy:[4,'麻糖','我姐以前老来买，一买两块。','老孙给我带了一块。'],inc:[2,'香','六叔数好了的。几个人，点几根。'],obit:[3,'讣告','沈门王氏，享年八十七岁。','岁数是我写的。']};
const IORD=['torch','oil','inc','obit','candy','phone','cloth','map'];const own=k=>S.items[k]&&!(k==='oil'&&S.stage>=6);
const icon=k=>`<i class="ic" style="background-position:${ITEM[k][0]%4*100/3}% ${(ITEM[k][0]/4|0)*50}%"></i>`;
async function gain(k){if(S.items[k])return;S.items[k]=1;S.busy++;const o_=me.act;me.act='hand';const g=$('got');g.innerHTML=`${icon(k)}<b>${ITEM[k][1]}</b><span>${k==='torch'?'按 L 打开或关上':ITEM[k][2].split('。')[0]+'。'}</span>`;g.classList.remove('hid');sfx('item');let q;const p=new Promise(r=>q=r);cardSkip=q;await wait(S.fast?.02:.25);await Promise.race([wait(S.fast?.02:2.2),p]);cardSkip=null;g.classList.add('hid');me.act=o_||0;S.busy--}
let tipT=0;const tip=t=>{const e=$('tip');e.textContent=t;e.classList.remove('hid');clearTimeout(tipT);tipT=setTimeout(()=>e.classList.add('hid'),1800)};
function torch(){if(S.mode!=='play'||cam.follow)return;if(!S.items.torch)return;if(me.x>58&&!S.room)return tip('灵前点着灯，不能打手电。');S.torch=S.torch?0:1;sfx('torch',S.torch)}
// 凑近看墙上的纸
const seeing=(k,...l)=>async()=>{const e=$('see');e.firstElementChild.style.backgroundImage=`url(${ART_P[k]})`;e.classList.remove('hid');sfx('paper');await look_(...l)();e.classList.add('hid')};
function later(){if(S.items.oil||S.items.inc||count(S.doors)>=3){S.env='night'}if(S.items.oil&&S.items.inc&&!S.dbl)S.dbl=1}

// ───────────────────────── 能调查的东西
const use=(x,z,r,label,fn,when)=>uses.push({x,z,r,label,fn,when:when||(()=>1)});
const look_=(...l)=>async()=>{for(const t of l)await say('','*'+t)};
const exit_=(k,x,z,name,...l)=>use(x,z,1.9,name,async()=>{for(const t of l)await say('','*'+t);if(!S.exits[k]){S.exits[k]=1;note('x'+k,'出不去：'+name,l[l.length-1]);if(count(S.exits)===6){await say('','*六条路，六个理由，每一个都说得通。');await say('','*就是合在一起，说不通。');note('x','六条路','塌陷、围挡、断桥、货车、塌方、薄冰。每一个理由都说得通，合在一起说不通。')}save()}});
exit_('w',-39,.4,'塌陷的路','主街往西塌了一个大坑，路灯都掉下去了。底下是老煤矿，早就采空了。','公告上写：沉降属正常现象，请居民自行注意脚下。落款是前年的。');
exit_('e',44.9,3.6,'铁皮围挡','围挡是封控的时候焊的。上头已经通知放开，拆围挡要原单位签字。','原单位撤销了。来的时候车是从哪里开进来的，我想不起来。');
exit_('s',4.4,26.1,'断桥','一辆运围挡的卡车把桥压断了。司机说导航让他走的。','桥那头有灯，一直有人站在灯底下。我挥手，他也挥手。');
exit_('n',-23.2,-34.2,'铁道口','一列货车停在道口，不走，也没有人下来。红灯一直在响。','道口的人说，等前面放行。我问停了多久，他说，从他上班那天起。');
exit_('k',32,-29.7,'窑厂路','窑渣堆塌下来，把路埋了。砖厂的人说，过了年再清。','渣堆里伸出来半截铁门。门是从外面锁着的。');
exit_('r',-24,24.7,'河','河面结了冰，中间有一片是黑的，薄得能看见水。','冰上有一行脚印，走到黑的地方就没有了。只有去的，没有回来的。');
use(1.9,-23.3,1,'门边的登记牌',async()=>{await seeing('n_reg','户籍登记。沈王氏，一九三八年生。沈德顺。李桂芳。沈耀。','最后一行涂掉了，只剩一个“女”字。常住：5 人。')();note('reg','常住五人','我家门上的登记牌写着五个人。第五个人的名字涂掉了。')});
use(-28.6,-34.5,0,'',null,()=>0);
for(const[x,z]of[[-8.7,-3.3],[36.5,-4.3],[10.7,-23.3],[36.6,-23.3],[22,16.7]])use(x,z,1.1,'寻人启事',seeing('n_find','寻人。沈盼，女，一九九二年生，左眉有痣。','纸是新贴的。下面还有一层，再下面还有一层。'),()=>!focusNpc);
use(-33.7,-5,1,'旧启事',seeing('n_teach','寻人。周老师，高中班主任。二〇一〇年离校后未归。当日操场施工。'));use(25.35,-3.3,1,'通知',seeing('n_open','即日起不再查验。围挡由原单位负责拆除。原单位已撤销。特此通知。'));
use(-34.8,-5,1,'光荣榜',seeing('h_top','九个格子，八张照片。照片上的脸都晒没了。','空着的那一格，胶还是新的。'));use(-14.25,-3.3,1,'电影海报',seeing('h_film','露天电影，《数人》。窗户里坐着四个人，院子外面站着一个。','我记得这部片子。我记得我没有看完，是被人叫回家的。'));
use(28.3,-3.3,1,'小广告',seeing('h_loan','借款，开锁，收头发，代人扫墓，代人哭丧。','撕掉一层还有一层。最底下那层是白的，像是故意留着。'));use(36.65,16.7,1,'招工海报',seeing('h_job','月入三万，不要经验，当天就走。','没有写去哪里。来问的人，也没有回来说过。'));
use(19.55,16.7,1,'宣传海报',seeing('h_fraud','陌生来电不要接，听见熟人声音也别信。','听筒里伸出来一只手，黑的。画的人没有写那是谁的手。'));use(-12.4,-3.3,1,'宣传画',seeing('h_blood','请安静。夜间有人休息。','我往左走一步，护士的眼睛也往左走一步。'),()=>!focusNpc);
use(-37.9,-3.7,1.1,'公告',seeing('n_mine','此处地下为采空区，沉降属正常现象，请居民自行注意脚下。'));use(3.15,-23.3,1,'讣告',async()=>{await seeing('n_big',S.items.obit?'沈门王氏，寿终正寝。岁数那里，写着八十七。':'沈门王氏，寿终正寝。享年后面空着，等我去写。')()});
use(29.2,-3.5,1.3,'配电箱',async()=>{const c=S.cir;await say('','*三路开关：三号楼、冷库、小卖部。底下用红漆写着：只许合两路。');const off=['flat','cold','shop'].find(k=>!c[k]),nm={flat:'三号楼',cold:'冷库',shop:'小卖部'},o=['flat','cold','shop'].filter(k=>k!==off);const r=await ask('',`*现在断着的是${nm[off]}。要合上它，得先拉掉一路。`,[`拉掉${nm[o[0]]}`,`拉掉${nm[o[1]]}`,'不动']);if(r===2)return;c[o[r]]=0;c[off]=1;S.cut=o[r];sfx('breaker',0);S.dim=.1;setTimeout(()=>sfx('breaker',1),S.fast?0:420);await wait(.25);S.dim=1;
	await say('',{flat:'*三号楼黑了。楼里有什么东西停了一下，然后是敲铁门的声音，很轻。',cold:'*冷库黑了。里面有人说：“又来了。”声音不大，像是习惯了。',shop:'*小卖部黑了。'}[S.cut]);if(S.cut!=='shop')note('cut_'+S.cut,'只许合两路',S.cut==='flat'?'我拉掉了三号楼的电。电梯里好像有人在敲。':'我拉掉了冷库的电。里面的人说，又来了。')},()=>S.stage>=1);
use(42.6,-4.1,1.2,'听三号楼的电梯',async()=>{if(S.cir.flat)return look_('电梯停在一楼，门关着。显示屏一直是“1”。','我按了一下。没有反应。里面有人轻轻说：等等。')();for(let i=0;i<3;i++){sfx('lift',.7);await wait(S.fast?.02:.45)}await look_('有人在敲。三下，停一停，又是三下。','我敲了三下。里面安静了。过了很久，敲了四下。')();note('lift','电梯里','三号楼断电以后，轿厢里有人在敲。检修的人说，过完年再说。')});
use(-4.8,17,1.2,'冷库的卷帘门',async()=>{await look_('门从外面贴着封条，日期是去年的。','里面有人在报数。一，二，三……报到八，停了。',S.cir.cold?'过了一会儿，又从一开始报。':'黑暗里，有人替第九个答了一声：到。')();note('coldd','报数','冷库里的人在报数，报到八就停。')});
use(-31.5,-6.2,1.3,'听操场',async()=>{await look_('围墙里有人在跑步。操场上没有人。','跑到弯道的时候，脚步声变空了，像踩在一扇门上。')();note('play','弯道','操场上没有人，却有脚步声。跑到弯道那里，底下是空的。')});
use(-6.6,-25.7,1.2,'火盆',look_('纸灰往上飘，飘到院墙那么高，又落回来，没有一片出得去。'));
use(-1,-30.1,1.4,'进屋',async()=>{if(S.stage<2&&!S.ended)return say('','*还没有报完丧，不能进灵堂。');if(S.ended)return say('','*门从里面插上了。屋里有人在笑，有碗筷的声音。');if(isOpen('shen')<.5){swing('shen',1);await wait(.9)}await enterHall()});
use(77,3.4,1.5,'香炉',async()=>{if(S.stage===3){const r=await ask('父亲','先点人。几个人，点几根。',['三根','四根','五根']);if(r!==1)return say('父亲',r?'哪来的第五个？重数。':'你自己不算人？重数。');S.inc=4;sfx('incense');await mime(['give',.9]);await say('','*父亲，母亲，六叔，我。四根。');await say('父亲','灯要灭了。去里屋，把油添上。');S.stage=4;S.altar=.42;return}
	if(S.stage===5){sfx('oil');await mime(['give',.8]);S.altar=1.5;await say('','*我把油添满。火苗立起来，灵前一下子亮了。');await say('','*香炉里烧着五根香。');S.stage=6;return}
	await say('',`*${S.inc} 根香。有一根烧得比别的快。`)},()=>S.stage>=3&&S.stage<8);
use(87.6,7.6,1.4,'油壶',async()=>{sfx('jar');await mime(['pick',.7]);await say('','*我拿起油壶。隔壁静了一下，像有人挪了挪膝盖。');S.stage=5;S.inc=5;S.home=5;NP.h4.hide=0;MUS.fear=S.t+7;sfx('dread')},()=>S.stage===4);
use(79.9,2.1,1.5,'盖好黄纸',async()=>{cam.zoom=.42;cam.follow={x:78,z:2.4};suonaOn=0;await wait(S.fast?.02:1);for(let i=0;i<2;i++){S.paper=2;sfx('paper');me.act='paper';await say('','*我把纸盖好。');me.act='kneel';S.breath=1;sfx('breath');await wait(S.fast?.02:2.2);await say('',i?'*又鼓起来。又落下去。':'*纸的正中轻轻鼓起来，又落下去。');if(!i){S.paper=1;sfx('rustle');await say('','*纸又滑下来了。')}}
	await say('','*三天前，我替她拨开眼皮，对着银行那台机器。它说，请眨眼。');S.breath=0;me.act='fright';sfx('fright');await wait(S.fast?.02:1.4);await say('纸底下','请保持。');me.act=0;cam.zoom=0;cam.follow=null;await say('父亲','穿堂风。');await say('','*门窗都关着。');note('paper','请保持','盖脸的黄纸一起一伏。底下有人用那台机器的声音说，请保持。');
	S.min=1440+240;await wait(S.fast?.02:1.2);for(let i=0;i<3;i++){knock();await wait(S.fast?.02:.55)}await wait(S.fast?.02:.8);await say('父亲','别应。谁应，谁出去。');S.stage=8;Object.assign(dbl,{x:-1,z:-22.4,dir:1,hide:0,flip:false})},()=>S.stage===7);
use(77,9.4,1.5,'去院子里',async()=>{if(S.stage<8)return say('父亲','香还没断，去哪儿？');await fade(1,.6);Object.assign(me,{x:-1,z:-29.4,dir:0,lx:0,lz:1});cam.snap=1;await fade(0,.8)},()=>me.x>58&&!S.room);
use(-1,-24.9,1.4,'贴在门后听',gateScene,()=>S.stage===8);
use(-1,-22.6,1.5,'地上的脚印',async()=>{await say('','*门外只有一双脚印，脚尖朝着门，站了一整夜。没有走过来的，也没有走开的。');await mime(['touch',1.2]);await say('','*我把自己的鞋放上去。');await say('','*正好。');note('foot','一双脚印','门外站了一整夜的那双脚印，和我的鞋一样大。');await ending()},()=>S.stage===9&&!S.ended);
// ───────────────────────── 进出房子
async function enterRoom(k){const o=RM[k];if(isDoor(k)&&isOpen(k)<.5)swing(k,1);else sfx('open',k);await fade(1,.45);S.room=k;Object.assign(me,{x:o.ex,z:o.d-1.05,dir:1,lx:0,lz:-1,mv:0,act:0});roomMap(k);cam.snap=1;if(S.child)Object.assign(NP.d05,{x:o.ex+.7,z:o.d-.8,tr:[]});await wait(S.fast?.02:.1);await fade(0,.5)}
async function leaveRoom(){const k=S.room,h=HO[k];sfx('open',k);await fade(1,.4);sfx('shut',k);S.room='';Object.assign(me,{x:h.gx,z:h.z+1.05,dir:0,lx:0,lz:1,mv:0,act:0});cam.snap=1;if(S.child)Object.assign(NP.d05,{x:me.x+.7,z:me.z+.2,tr:[]});await wait(S.fast?.02:.1);await fade(0,.5)}
const isDoor=k=>!!DRS[k];
for(const k in RM){const h=HO[k],r=MD.b[k].R[k==='food'?1:0],{X}=mapXY(k,h.x,h.w,{roof:h.roof,...HOPT[k]});h.gx=(X(r[0])+X(r[2]))/2;
	uses.push({x:h.gx,z:h.z+.75,r:1.35,hy:.5,label:k==='d05'?'进去':'进'+h.name,fn:async()=>S.stage>=2&&!S.ended?say('','*门从里面锁上了。'):enterRoom(k),when:()=>!S.room&&me.x<58&&(k!=='d05'||!!S.child)});
	uses.push({x:RM[k].ex,z:RM[k].d-.3,r:1.15,hy:.4,label:'出去',fn:leaveRoom,when:()=>S.room===k})}
// 屋里能看的东西：离左墙、离后墙的距离；最后是记进见闻的一条
const ru=(k,x,z,r,label,L,nk,nt,nx,when)=>uses.push({x:RX+x,z,r,label,fn:async()=>{for(const t of typeof L==='function'?L():L)await say('','*'+t);if(nk)note(nk,nt,nx)},when:()=>S.room===k&&(!when||when())});
ru('gov',4.8,2,1.4,'窗口里的册子',['窗口里没有人。册子摊开着，翻在沈家那一页。','沈德顺，李桂芳，沈耀，沈王氏。第五行涂掉了，旁边用铅笔写着：待补。'],'r_gov','待补','办事大厅的户籍册上，我家第五个人的名字涂掉了。旁边写着：待补。');
ru('gov',8.2,3.1,1.2,'叫号机',['我按了一下，吐出来一张纸。','五号。前面等候：四人。','椅子上一个人也没有。']);
ru('school',1.4,1.5,1.2,'荣誉柜',['一排空相框。底下的标签还在，一年一张。','二〇一〇年那一格，标签写着：五百六十九分。没有名字。'],'r_school','五百六十九分','学校的荣誉柜里，二〇一〇年只写了分数，没有写人。那是我姐的分数。');
ru('school',8,3.6,1.3,'讲台上的点名册',['点名册翻到高三（二）班。每个名字后面都打了钩。','沈盼那一行，后面写的是：代签。']);
ru('school',5,.9,1.3,'楼梯',['楼上有人在读课文，读得很齐。','我上了两级台阶，声音停了。退下来，又接着读。']);
ru('hosp',1.7,3.4,1.4,'登记簿',['昨天夜里。入院四人。','出院五人。','五个签名，都是一个人的笔迹。'],'r_hosp','入院四人','卫生院的登记簿上，昨夜入院四人，出院五人。');
ru('hosp',8.4,4.4,1.3,'推床',['床单是新换的，铺得很平。','我把手放上去。中间有一块是温的。']);
ru('shop',2.2,2.7,1.4,'柜台上的账本',['老孙的账，一家一页。沈家那页，每个月都有一笔：麻糖，两块。','从二〇一〇年记到上个月。没有人来结过。'],'r_shop','每个月两块麻糖','小卖部的账本上，我姐走了以后，每个月还记着两块麻糖。');
ru('shop',1.2,4.9,1.2,'旧纸箱',['底下那只箱子封着，胶带上写了日期，是十二年前的。','寄给沈盼。寄信的地方，是一所大学。']);
ru('paper',2.1,2.4,1.4,'工作台上的单子',['一张张都是订单。谁家，扎什么，几个。','沈家：童男童女一对，大人一个。黑羽绒服，左胳膊缠白布。','下单的日子，是四年前。'],'r_paper','四年前的单子','第三个纸人是四年前就订下的。黑羽绒服，左胳膊缠白布。');
ru('paper',7.3,2.6,1.3,'纸扎的楼',['两层小楼，窗户都糊好了，里面还点着灯。','我蹲下去看。一楼摆着一张桌子，四把椅子，坐了五个人。']);
ru('data',6.3,3.9,1.3,'亮着的屏幕',['屏幕上是一段门口的监控，要人把画面里的人框出来。','是我家的院门。门口站着我一个人。','已经有人标过了。框了两个。'],'r_data','框了两个','数据中心有一张我家门口的监控图。画面里只有我，标注的人框了两个。');
ru('data',3,2.4,1.3,'前台的打卡表',['今天应到二百一十四人，实到二百一十四人。','屋里一个人也没有。椅子都是温的。']);
ru('flat',4.6,.9,1.3,'电梯',()=>S.cir.flat?['电梯停在一楼。我按了一下，门没有开。','门缝里有一线光。有人在里面，轻轻地把光挡住了。']:['没有电。我把耳朵贴在门上。','里面有人在数数。一，二，三，四。数到四，就从头数。'],'r_flat','电梯里的人','三号楼的电梯门打不开。里面有人。');
ru('flat',2.6,5,1.2,'婴儿车',['毯子叠得很整齐。车上挂着一张塑封的卡片，写着：绿码。','日期是去年的。']);
ru('flat',7.9,1.3,1.3,'信报箱',['四楼那一户的箱子塞满了，全是催缴单。','最上面那张写着：户主已故，请户主本人到场办理。']);
ru('care',2.2,2.4,1.4,'护理登记',['一行一个名字。无名一，无名二，无名三……一直到无名十四。','最后一行是空的，字还没写，手印已经按上了。'],'r_care','无名十四','托养中心的登记簿上，人都没有名字，只有编号。最后一行先按好了手印。');
ru('care',4.9,1,1.3,'铁栅栏门',['里面是走廊，没有灯。每扇门底下都伸出来一点影子。','我站了一会儿。影子都往后退了一点。']);
ru('care',8.1,3.3,1.2,'床头',['床头刻着字，刻得很浅，一层压着一层。','我叫雷雷。我叫雷雷。我叫雷雷。']);
ru('food',3,4.2,1.4,'桌上的碗',['四条凳子，四碗面。碗还烫手，一口也没有动过。','我数了两遍，蹲下去看了一眼。桌底下还放着一碗，是凉的。'],'r_food','桌底下那碗','面馆的桌上摆着四碗热面。桌底下还有一碗，凉的。');
ru('food',1.2,2.1,1.2,'收银台',['抽屉里有一沓旧票子，都是六十块一卷。','每一卷外面都写着：两位。']);
ru('bank',2.4,1,1.4,'取款机',['屏幕亮着：请眨眼。','底下有一行小字。上一位，沈王氏，识别通过。','时间是三天前。'],'r_bank','识别通过','取款机上的上一位是我奶奶，三天前，识别通过。奶奶是今天早上走的。');
ru('bank',7.5,2.7,1.3,'填单台',['一张填好的借款单。姓名，沈耀。身份证是我的，手印也是我的。','借款日期那一栏，是四年前的今天。']);
ru('site',1.9,2.4,1.4,'床铺',['四张铺，睡八个人，两班倒。枕头底下压着工资表。','八个名字，领走了九份工钱。第九份签的字，跟我的笔迹一样。'],'r_site','九份工钱','工棚住八个人，工钱领走了九份。最后一份的签字，是我的笔迹。');
ru('site',4.4,.9,1.3,'安全帽',['七个钩子，六顶帽子。','空着的那个钩子底下贴着纸条：安全生产三百天。']);
ru('d05',3.6,2.4,1.3,'矮桌',['半袋饼干，一瓢水，一只没打开的罐头。','罐头盖上全是牙印，很小。']);
ru('d05',5.7,3.9,1.2,'小板凳',['一只布娃娃，坐得很端正，脸朝着里屋。','脖子上围着半条毛巾，像是有人怕它冷。'],0,0,0,()=>!S.child);
uses.push({x:RX+5.25,z:.8,r:1.4,label:'掀开门帘',fn:async()=>{if(S.child)return say('','*我没有再进去。');await say('','*里屋的床上躺着一个人，被子盖得很好。');await say('','*枕头边放着一块掰开的饼干。');await card('奶奶在里屋。\n她已经睡了五天。',3.4);S.child=1;S.asked.d05=1;delete S.skip.d05;note('d05','奶奶在睡觉','两三岁的孩子一个人守了五天，开门跟每个人说，奶奶在睡觉。我破了规矩，把孩子抱了出来。');await leaveRoom();await say('','*孩子抓着我的衣角。门没有关，里面还是黑的。')},when:()=>S.room==='d05'});
// 没顶的院子
use(-31,13.1,1.4,'石桌',async()=>{await look_('桌面上也刻着一盘棋，下到一半，雪没有盖住。','红的这边少了一个帅。黑的那边，也少了一个将。','两边都没有输，也没有人能赢。')();note('yard7','少了帅的棋','没顶的院子里有一盘没下完的棋。红的少了帅，黑的少了将。')});
use(-32.9,10.7,1.3,'墙根的字',async()=>{await look_('墙上用粉笔画着正字，一个挨一个，数到十一年。','最后一个只写了三笔。')();note('yard11','十一年','院墙上有人用正字记日子，记了十一年，差两笔。')});
use(-29,10.8,1.3,'碎砖堆',look_('砖缝里塞着一张纸，泡烂了，只剩一个红章。','章上的字反着念：无罪。'));
async function enterHall(){await fade(1,.8);S.torch=0;if(S.stage===2)S.stage=3;Object.assign(me,{x:79.4,z:8.2,dir:1,lx:0,lz:-1});cam.snap=1;S.min=1440+60;S.home=4;for(const k of['h1','h2','h3'])NP[k].hide=0;NP.uncle.hide=NP.father.hide=1;S.altar=.8;suonaOn=.6;sfx('shut','shen');await card('腊月初一，凌晨一点\n守灵',2.6);await fade(0,1.2);await say('父亲','跪之前，先点人。几个人，点几根香。')}
async function gateScene(){
	cam.zoom=.72;cam.follow={x:-1,z:-23.6};me.x=-1;me.z=-25.5;me.dir=0;me.lx=0;me.lz=1;me.flip=false;const N='门外的人';me.act='cover';await wait(S.fast?.02:.8);
	await lines(N,'爸，是我。耀耀。','开门，冷。');await say('','*是我的声音。');await lines(N,'灶台后面那只碗是我打的，我赖给姐了。爸，你开门。','我手机没电了。我看得见灯，里面有人。');
	const k=Object.values(S.skip);if(k.length)await lines(N,`我今天一路走回来的。${k.slice(0,3).join('、')}，我都看见了。`,'我没问。','我跟你一样，都没问。');else await lines(N,'我今天一路走回来，见谁都问。没有一个人高兴。');
	await say('','*他开始哭，哭得很丢人。');await say('','*四年前的今天，我就是这个点到的家。敲了很久，没有人开门。第二天他们说，昨天夜里，家里人都齐了。');
	const r=await ask('','*门缝里有半只眼睛，睫毛上结着霜。',['应一声','不应']);S.ans=r===0?1:0;
	if(r===0){await say('我','……在呢。');await wait(S.fast?.02:1.6);await say(N,'那你出来。');S.home=5}else{await say('','*我没有出声。');await wait(S.fast?.02:1.2);for(let i=0;i<3;i++){knock(.6);await wait(S.fast?.02:.6)}await say('','*四年前站在门里面的那个人，也没有出声。')}
	note('gate','谁应，谁出去',r===0?'我应了。外面安静了很久，说，那你出来。':'我没有应。原来四年前，门里面的人是我。');
	await fade(1,1.6);me.act=0;await wait(S.fast?.02:1);dbl.hide=1;S.stage=9;S.env='dawn';S.envNow=1;S.torch=0;S.min=1440+405;suonaOn=0;NP.father.hide=NP.uncle.hide=0;cam.zoom=0;cam.follow=null;cam.snap=1;prints.splice(0,1e9,...ICEP);for(const s of[-1,1])prints.push({x:-1+s*.1,z:-22.5,fx:0,fz:-1,s,l:'fsnow',t:S.t,life:1e9});S.lock=1;await card('天亮了',2);await fade(0,1.6)}
async function ending(){S.ended=1;save();await fade(1,2);const n=NPCN.filter(k=>S.asked[k]).length;
	await card(`第一夜　数人　完`,3);await card(`报丧 ${count(S.doors)} 家　问过 ${n} 个人　没问 ${count(S.skip)} 个人\n找过 ${count(S.exits)}/6 条出去的路`,4.5);
	await card(S.cut==='flat'?'三号楼的电，天亮也没有恢复。':S.cut==='cold'?'冷库的登记表上，今天有八个签名。':'三路电，还是只合着两路。',3.6);if(S.child)await card('母亲给孩子盛了一碗饭。\n桌上摆了五副碗筷。',3.6);await card(S.ans?'家里 5 人':'家里 4 人\n没有数我',4);await fade(0,1.4)}
const NPCN=P.map(p=>p[0]);
let focusNpc=null,focus=null;

// ───────────────────────── 动态物体
// 会动的部件：0 是收起或关着，1 是放完；速度按秒算
const AN={door:Object.fromEntries(Object.keys(DRS).map(k=>[k,DRS[k].def])),rat:{},bar:0,yard:0,paper:0,knock:0,inc:[]},ease=v=>v*v*(3-2*v),toward=(v,g,s)=>v<g?Math.min(g,v+s):Math.max(g,v-s);
function anim(dt){for(const k in DRS){const g=isOpen(k),v=AN.door[k];AN.door[k]=AN.cut?g:toward(v,g,dt/.85);if(v>0&&AN.door[k]===0){if(S.mode==='play')sfx('shut',k);AN.rat[k]=1}else AN.rat[k]=Math.max(0,(AN.rat[k]||0)-dt*3.5)}const g=S.gate?1:0,y=S.stage>=2&&S.stage<9?1:0,b0=AN.bar,y0=AN.yard;if(AN.cut){AN.bar=g;AN.yard=y;AN.paper=S.paper===1?1:0;AN.cut=0}
	AN.bar=toward(AN.bar,g,dt/2.4);AN.yard=toward(AN.yard,y,dt/1.5);AN.paper=toward(AN.paper,S.paper===1?1:0,dt/.8);AN.knock=Math.max(0,AN.knock-dt*2.6);
	if(b0<1&&AN.bar===1)sfx('barEnd');if(y0<1&&AN.yard===1)sfx('gateShut');if(y0===0&&AN.yard>0||y0===1&&AN.yard<1)sfx('gate');
	for(let i=0;i<5;i++)AN.inc[i]=i<S.inc?toward(AN.inc[i]||0,1,dt/.7):0}
// 各家的门：绕合页往里开，门上贴的东西跟着门走
function doorLeaves(){const L=new Mesh();for(const k in DRS){const d=DRS[k],q=OBJ.find(o=>o.house===k);q.lv=[0,0];if(me.x>58||Math.abs(d.cx-cam.x)>19||Math.abs(d.z-cam.z)>26)continue;const s0=L.a.length/VS,H_=d.y2-d.y1-.015,a=ease(AN.door[k])*1.33+(AN.rat[k]||0)*Math.sin(S.t*52)*.02;
	for(let i=0;i<d.n;i++){const s=d.n===2?(i?-1:1):d.side,hx=s>0?d.x1:d.x2,c=Math.cos(a),n=[Math.sin(a)*s,0,Math.cos(a)],F=MD.g['l_'+k+(d.n===2?'lr'[i]:'')].f.u,w=d.w-.006,P=(u,y,o=0)=>[hx+s*u*c+n[0]*o,y,d.z-.02-u*Math.sin(a)+n[2]*o],e=[s*w*c,0,-w*Math.sin(a)],u0=s>0?F[0]:F[2],du=(F[2]-F[0])*s,y=d.y2-.005;
		tq(L,P(0,y),e,[0,-H_,0],n,[u0,F[1]],[du,0],[0,F[3]-F[1]],{bare:1});
		const b=P(w,y),t=.045;tq(L,b,[-n[0]*t,0,-n[2]*t],[0,-H_,0],[s*c,0,-Math.sin(a)],[u0+du*.97,F[1]],[du*.03,0],[0,F[3]-F[1]],{bare:1,tint:[.6,.6,.6]});tq(L,P(0,y,-t),e,[0,-H_,0],n.map(v=>-v),[u0,F[1]],[du,0],[0,F[3]-F[1]],{bare:1,tint:[.55,.55,.55],e:.3});
		for(const[g,f,yt,W,h]of d.dec){const full=d.x2-d.x1,x0=d.x1+f*full-W/2,x1=x0+W,lx=d.x1+i*d.w,p=Math.max(x0,lx),r=Math.min(x1,lx+d.w);if(r-p<.02)continue;const U=SG[g].u,g0=(p-x0)/W,g1=(r-x0)/W,q0=s>0?p-hx:hx-p,q1=s>0?r-hx:hx-r,A=P(q0,yt,.012),B=P(q1,yt,.012);tq(L,A,[B[0]-A[0],0,B[2]-A[2]],[0,-h,0],n,[mix(U[0],U[2],g0),U[1]],[(U[2]-U[0])*(g1-g0),0],[0,U[3]-U[1]],{bare:1,e:0})}}
	q.lv=[s0,L.a.length/VS-s0]}return L}
const isOpen=k=>k==='shen'&&S.ended?0:S.open[k]===undefined?DRS[k].def:S.open[k],swing=(k,v)=>{S.open[k]=v;sfx(v?'open':'closing',k)};
for(const k in DRS){const d=DRS[k],o={x:k==='shen'?d.x2+.75:d.cx,z:d.wz+(k==='shen'?1.1:.95),r:1.8,hy:.35,get label(){return isOpen(k)>.5?'关门':'开门'},fn:async()=>{swing(k,isOpen(k)>.5?0:1);await wait(.5)},when:()=>me.x<58&&!(k==='shen'&&S.ended)&&!(RM[k]&&(k!=='d05'||S.child))};uses.push(o)}
function dynamic(X,Y){const t=S.t;
	// 路灯压暗或灭掉时，灯罩也跟着暗
	if(me.x<58)for(const l of lights)if(l.street&&l.k<.5&&Math.abs(l.x-cam.x)<20)X.box(l.x-.17,l.y+.285,l.z-.31,l.x+.17,l.y+.455,l.z+.31,'plain',l.k>0?{glow:.35,tint:[1,.8,.5]}:{bare:1,tint:[.16,.15,.15]});
	{ // 卡口的杆：绕立柱转，末尾带一点回弹；短头有配重
		const v=AN.bar,a=ease(Math.min(1,v/.86))*1.43+(v>.86?Math.sin((v-.86)/.14*Math.PI*2)*.035*(1-v)/.14:0)+(S.gate&&v<1?Math.sin(t*31)*.004:0),c=Math.cos(a),s=Math.sin(a),o=[38,1.12,-4.2],h=.075,at=(u,w,x)=>[o[0]+x,o[1]+u*s+w*c,o[2]+u*c-w*s],L0=-.45,L=8.2,len=L-L0,ex=[0,len*s,len*c],q=[[720,1584],[94,0],[0,11]];
		tq(X,at(L0,h,-h),ex,[2*h,0,0],[0,c,-s],...q,{bare:1});tq(X,at(L0,h,h),ex,[0,-2*h*c,2*h*s],[1,0,0],...q,{bare:1});tq(X,at(L0,h,-h),ex,[0,-2*h*c,2*h*s],[-1,0,0],...q,{bare:1});tq(X,at(L0,-h,-h),ex,[2*h,0,0],[0,-c,s],...q,{bare:1});
		tq(X,at(L,h,-h),[2*h,0,0],[0,-2*h*c,2*h*s],[0,s,c],[720,1584],[8,0],[0,11],{bare:1});const w=at(L0-.1,0,0);X.slab(w,[.13,.17,.2],-a,0,0,'metal',{bare:1,tint:[.5,.5,.55]})}
	const F=MD.g.gate.f,k=(F.u[2]-F.u[0])/F.s[0],yk=ease(AN.yard),kn=AN.knock*Math.sin(t*46)*.035;for(const[x,a,s]of[[-2.35,176,1],[.6,383,-1]]){const th=(1-yk)*1.326+kn*yk,e=[1.47*s*Math.cos(th),0,-1.47*Math.sin(th)],v=[F.u[1]+108*k,550*k],q=s>0?[a*k,205*k]:[(a+205)*k,-205*k],n=yk>.5?[Math.sin(th)*s,0,Math.cos(th)]:[Math.sin(th)*s,0,Math.cos(th)];tq(X,[x,2.55,-24.15],e,[0,-2.5,0],n,[F.u[0]+q[0],v[0]],[q[1],0],[0,v[1]],{bare:1});
		if(S.stage>=2&&S.stage<9){const u=SG.p_dian.u,w=.72,f=(s>0?.6:.65)/1.47-.0,p=(x0,y)=>[x+e[0]*x0+n[0]*.05,y,-24.15+e[2]*x0+n[2]*.05],m=w/1.47,l=s>0?f-m/2:f+m/2;tq(Y,p(l,1.55),e.map(v=>v*m*s),[0,-w/SG.p_dian.a,0],n,[u[0],u[1]],[u[2]-u[0],0],[0,u[3]-u[1]],{bare:1,e:0})}}
	if(me.x>58){for(let i=0;i<S.inc;i++){const x=77+(i-(S.inc-1)/2)*.1,h=(S.inc===5&&i===4?.26:.42)*(.25+.75*ease(AN.inc[i]||0));X.box(x-.012,1.2,2.84,x+.012,1.2+h,2.865,'red',{bare:1});X.box(x-.02,1.2+h,2.83,x+.02,1.25+h,2.875,'plain',{glow:7,tint:[1,.35,.1]})}
		if(S.paper){const b=S.breath?Math.max(0,Math.sin(t*2.1))*.12:0,s=AN.paper>=.98;X.quad([76.3,1.556,.74],[2.55,0,0],[0,0,1.1],[0,1,0],'plain',{tint:[.03,.02,.02],bare:1});X.box(76.45,1.5,.95,78.05,1.6,1.62,'cloth',{bare:1});X.box(78,1.5,.9,78.75,1.575,1.68,'cloth',{bare:1,tint:[.8,.78,.74]});const x0=s?78.9:78.12+AN.paper*.8,z0=.95,w=.5,d=.72,y=s?1.36:1.575;if(s)Y.quad([79.25,1.3,1],[.12,-.6,0],[0,0,.7],[.98,.2,0],'paperq',{});else for(let i=0;i<4;i++){const y0=y+b*Math.sin(i/4*Math.PI),y1=y+b*Math.sin((i+1)/4*Math.PI);X.quad([x0,y0,z0+i*d/4],[w,0,0],[0,y1-y0,d/4],[0,.95,.3],'plain',{tint:[.95,.68,.2],bare:1})}}}
}

// ───────────────────────── 移动与更新
const inSolid=(x,z)=>{for(const s of S.room?RM[S.room].solids:solids)if(x>s[0]&&x<s[2]&&z>s[1]&&z<s[3])return true;if(AN.bar<.55&&x<38.3&&x>37.6&&z>-7&&z<9)return true;if(S.stage>=2&&S.stage<9&&x>-2.7&&x<.7&&z>-24.5&&z<-24)return true;return false};
const hit=(x,z)=>{const r=.27;if(inSolid(x+r,z+r)||inSolid(x-r,z+r)||inSolid(x+r,z-r)||inSolid(x-r,z-r))return true;for(const n of npcs)if(!n.hide&&n!==NP.d05&&Math.abs(n.x-x)<.55&&Math.abs(n.z-z)<.42&&Math.hypot(n.x-x,n.z-z)<Math.hypot(n.x-me.x,n.z-me.z))return true;return false};
const keys={},stick={x:0,y:0,id:null};
const KM={ArrowUp:'u',KeyW:'u',ArrowDown:'d',KeyS:'d',ArrowLeft:'l',KeyA:'l',ArrowRight:'r',KeyD:'r',ShiftLeft:'run',ShiftRight:'run'};
// 走一段：m 是实际走出的距离。脚印落在第 0、3 帧，也就是画里脚跟着地的那两帧
function walk(o,dx,dz,m,run){o.lx=dx;o.lz=dz;turn(o,dx,dz);o.mv=run?2:1;o.act=0;const a=(o.ph||0)/3|0;o.ph=(o.ph||0)+m*(run?2.6:3.9);const b=o.ph/3|0;if(a!==b)foot(o,dx,dz,(b%2?1:-1)*(o.flip?-1:1),run);o.f=(o.ph|0)%6}
function foot(o,dx,dz,s,run){const L=run?.26:.15,k=S.lock?underfoot(o.x,o.z):stamp(o,o.x+dx*L,o.z+dz*L,dx,dz,s,o!==me&&s<0),g=o===me?1:.55*near(o.x,o.z,11);if(g>.02)step_(k,g*(run?1.3:1),o===me?0:side(o.x),s)}
// 站着时：镇上的人隔一阵做一遍自己的习惯动作，偶尔转头看一眼；有人走近就看过去
function idle(n,dt){n.mv=0;n.br=((S.t*.8+n.seed)%2)|0;if(n.act&&n!==S.talk&&!(n.actT>0))n.act=0;if(n.actT>0)n.actT-=dt;const o=CAST[n.look||n.id];if(!o.h){n.hab=-1;return}if(S.talk===n){n.hab=-1;return}
	if(o.hb){n.hT=(n.hT===undefined?n.seed*5%7:n.hT)+dt;const c=n.hT%(n.id==='h4'?13:7);n.hab=c<(n.id==='h4'?4.8:3)?c/(n.id==='h4'?.8:.5)|0:-1;if(n.hab>=0)n.br=0;return}
	const near=n.town&&!n.in&&Math.hypot(n.x-me.x,n.z-me.z);if(near&&near<2.4){n.hab=-1;if(!n.pose&&!S.busy)face(n,me);if(near<1.5&&me.mv>1&&!n.act&&!(n.sc>S.t)&&o.a){n.act='fright';n.actT=.7;n.sc=S.t+20}return}
	if(n.home&&!S.busy&&!n.pose){n.dir=n.home[0];n.flip=n.home[1]}n.hT=(n.hT===undefined?n.seed*7%9:n.hT)+dt;const c=n.hT%9;if(n.home&&n.home[0]===1){n.hab=-1}else if(c<4.4){n.hab=c<3.6?(c/.3|0)%6:-1;if(n.hab>=0){n.br=0;if(!n.pose&&n.dir!==5)n.flip=n.home&&n.home[0]===2?n.home[1]:n.seed%1>.5}}else{n.hab=-1;if(c>6.6&&c<7.6&&o.a){n.act='look';n.actT=dt*2}}}
function act(){audio();if(S.mode==='title')return;if(cardSkip)return cardSkip();if(cur)return advance();if(S.busy||S.mode!=='play'||!focus)return;if(focus.id)talkTo(focus);else{S.busy++;Promise.resolve(focus.fn()).catch(fail).finally(()=>{S.busy--;if(S.stage<2||S.ended)save()})}}
const meId=()=>S.torch&&!me.pose&&CAST.meT?'meT':'me';
const fail=e=>{console.error(e);throw e};
function update(dt){
	S.t+=dt;anim(dt);tickBox(dt);if(AC){ambience(dt);music()}goal();
	const empty=S.stage>=2&&S.stage<9;for(const n of npcs){if(n.town)n.hide=empty&&!(n.id==='d05'&&S.child)||!!n.away&&(n.away=S.dbl===2||S.dbl===3&&Math.abs(n.x-me.x)<11?1:0)>0;if(n.paper)n.hab=-1;else if(!(S.child&&n.id==='d05'))idle(n,dt)}
	let dx=0,dz=0;if(S.mode==='play'&&!S.busy&&!panelOn&&!menuOn){dx=(keys.r?1:0)-(keys.l?1:0)+stick.x;dz=(keys.d?1:0)-(keys.u?1:0)+stick.y}
	const l=Math.hypot(dx,dz);let m=0;if(l>.15){dx/=l;dz/=l;const run=keys.run||Math.hypot(stick.x,stick.y)>.93,v=run?5.4:3.2,s=v*dt,ox=me.x,oz=me.z;if(!hit(me.x+dx*s,me.z))me.x+=dx*s;if(!hit(me.x,me.z+dz*s))me.z+=dz*s;const ex=me.x-ox,ez=me.z-oz;m=Math.hypot(ex,ez);if(m>s*.15){walk(me,ex/m,ez/m,m,run);me.tire=clamp((me.tire||0)+(run?dt:-dt*.5),0,6)}else{me.lx=dx;me.lz=dz;turn(me,dx,dz);me.mv=0;m=0}me.idle=0
		if(S.child){NP.d05.tr=NP.d05.tr||[];if(m>0)NP.d05.tr.push([me.x,me.z])}}else me.mv=0;
	// 站住：跑久了先喘，站久了哈气、发抖、看手机
	me.br=me.mv||me.act?0:((S.t*.8)|0)%2;if(!me.mv){me.idle=(me.idle||0)+dt;if(S.busy){if(me.auto){me.act=0;me.auto=0}me.idle=0}else{let a=0;if(me.tire>2.5){a='pant';me.tire-=dt*1.6}else if(me.idle>7&&(me.x<58||S.room)){const c=(me.idle-7)%12;a=c<2.4?(c%.8<.4?'warm':'hand'):c>5&&c<7?(c%.3<.15?'shiver':0):c>9&&c<11?'phone':0}if(a&&(me.dir===1||me.dir===6))a=a==='pant'?'droop':a==='warm'?'wipe':0;if(a||me.auto){me.act=a;me.auto=a?1:0}}}
	if(S.child){const c=NP.d05;if((me.x>58&&!S.room)||S.stage>=2){c.x=-3.9;c.z=-28.3;c.dir=0;c.flip=false;c.mv=0;c.tr=[]}else if(c.tr&&c.tr.length>16*Math.min(1,.02/dt+.3)){const q=c.tr.shift(),ex=q[0]-c.x,ez=q[1]-c.z,m=Math.hypot(ex,ez);if(m>.001){walk(c,ex/m,ez/m,m,0);c.x=q[0];c.z=q[1];c.mt=S.t}}else if(!(S.t-(c.mt||0)<.12)){c.mv=0;c.hab=-1;c.br=((S.t*.9)|0)%2}}
	if(count(S.doors)>=3&&S.env==='dusk')S.env='night';
	// 路灯底下的自己
	if(S.dbl===1&&me.x<58&&me.z>-5&&me.z<5&&!S.busy&&me.x>-24&&me.x<30){const s=me.lx<0||me.x>12?-1:1;const cand=lights.filter(q=>q.street&&Math.abs(q.z)<5&&(q.x-me.x)*s>12&&(q.x-me.x)*s<22);if(cand.length){const q=cand[0];Object.assign(dbl,{x:q.x+.1,z:-1.9,dir:0,flip:false,hide:0});S.dbl=2;S.lampQ=q;S.seen=0;for(const n of npcs)if(n.town&&n.id!=='d05'&&Math.abs(n.x-q.x)<3.1&&Math.abs(n.z-q.z)<3)n.away=1;for(const o of lights)if(o.street&&o!==q)o.k=.16;q.k=2;MUS.fear=S.t+9;sfx('dread')}}
	// 灯下的人要整个露在画面里站够一会儿，灯才灭；一路跑过来就等到跟前
	if(S.dbl===2&&VP){const c=[0,1,3].map(i=>VP[i]*dbl.x+VP[4+i]+VP[8+i]*dbl.z+VP[12+i]);if(Math.abs(c[0]/c[2])<.86&&Math.abs(c[1]/c[2])<.8)S.seen=(S.seen||0)+dt}
	if(S.dbl===2&&Math.abs(me.z-dbl.z)<7&&(S.seen>1.5||S.seen>0&&Math.abs(me.x-dbl.x)<2.6)){S.dbl=3;S.lampQ.k=0;sfx('lamp');sfx('fright');if(!S.busy){me.act='fright';me.auto=1;me.idle=0}setTimeout(()=>{dbl.hide=1;for(const s of[-1,1])prints.push({x:dbl.x-s*.1,z:dbl.z,fx:0,fz:1,s,l:'fsnow',t:S.t,life:1e9})},180);setTimeout(()=>{for(const o of lights)if(o.street)o.k=1;note('dbl','路灯底下','路灯底下站着一个人，黑羽绒服，左胳膊缠着白布。我走近，灯灭了。再亮的时候，只剩一双脚印。')},1700)}
	// 焦点
	focus=null;focusNpc=null;let bd=9;if(S.mode==='play'&&!S.busy){for(const n of npcs){if(n.hide||n===dbl)continue;const d=Math.hypot(n.x-me.x,(n.z-me.z)*1.05)-(((n.x-me.x)*me.lx+(n.z-me.z)*me.lz)>0?.25:0);if(d<1.65&&d<bd&&(n.x>58)===(me.x>58)){bd=d;focus=n}}focusNpc=focus;for(const u of uses){const d=Math.hypot(u.x-me.x,u.z-me.z);if(d<u.r&&d-.45<bd&&u.when()){bd=d-.45;focus=u}}}
	const hn=$('hint');if(focus&&!panelOn){const s=focus.id?(FIN.includes(focus.id)&&S.stage===1&&!S.doors[focus.id]?'报丧　':'交谈　')+focus.name:focus.label;if(hn._t!==s){hn._t=s;hn.innerHTML=`<kbd>${document.body.classList.contains('t')?'看':'E'}</kbd><span>${s}</span>`}hn.classList.remove('hid');if(VP){const y=focus.id?(focus.pose?1.75:2.3):focus.hy||1.9,p=[focus.x,y,focus.z,1],c=[0,1,3].map(i=>VP[i]*p[0]+VP[4+i]*p[1]+VP[8+i]*p[2]+VP[12+i]);hn.style.left=clamp((c[0]/c[2]*.5+.5)*innerWidth,130,innerWidth-130)+'px';hn.style.top=clamp((.5-c[1]/c[2]*.5)*innerHeight,120,innerHeight*.72)+'px'}}else hn.classList.add('hid');
	// 雪、烟、灰
	const ind=me.x>58;if(!ind&&parts.length<430)for(let i=0;i<3;i++)parts.push({x:cam.x+(Math.random()-.5)*32,y:7+Math.random()*3,z:cam.z+(Math.random()-.4)*24,vx:-.5-Math.random()*.5,vy:-1.1-Math.random()*.7,vz:.15,s:.022+Math.random()*.026,t:0,life:8,a:.32,c:S.env==='night'?[.45,.52,.68]:[.8,.85,.95],l:'flake'});
	if(!S.room&&Math.random()<dt*7){const f=ind?pan:lights.find(q=>q.fire);if(Math.hypot(f.x-me.x,f.z-me.z)<18)parts.push({x:f.x+(Math.random()-.5)*.4,y:.5,z:f.z,vx:(Math.random()-.5)*.3,vy:.7+Math.random()*.7,vz:0,s:.02,t:0,life:2.6,a:1.4,c:[1,.42,.12],l:'flake'})}
	if(!ind&&Math.random()<dt*9&&Math.hypot(-13.4-me.x,17.5-me.z)<18)parts.push({x:-13.4+(Math.random()-.5)*.4,y:1.4,z:17.5,vx:.12,vy:.55+Math.random()*.4,vz:0,s:.35+Math.random()*.4,t:0,life:4.5,a:.055,c:[.85,.75,.62],l:'glow'});
	for(let i=parts.length;i--;){const p=parts[i];p.t+=dt;p.x+=(p.vx+Math.sin(S.t*1.3+p.y*2+i)*.22)*dt;p.y+=p.vy*dt;p.z+=p.vz*dt;if(p.t>p.life||p.y<0||(ind&&p.x<58)||(!ind&&p.x>58))parts.splice(i,1)}
}

// ───────────────────────── 地图与见闻
let panelOn=false;
// 版面位置，按底图量出来的百分比
const PL={big:[8.8,21.6,14.1,29],ln:[25.9,19.2,20.4,0,6.75],note:[8.3,61.5,38.4,29],g:[53.6,19.4,19.95,18.32,7.25,15.9],pn:[72,91.3,20,4],tab:[[95,12.4,3.4,17],[95,32.7,3.4,17],[95,53.2,3.4,17],[95,73,3.4,17]]},IL={x:5.8,y:22.6,dx:13.17,dy:23.4,w:11.8,h:20.9,tab:[[93.8,12,4,17],[93.8,32,4,17],[93.8,51.9,4,17],[93.8,71.8,4,17]]};
let page=2,selI='torch',selP='me',pgP=0;
function togglePanel(p){p=typeof p==='number'?p:2;if(S.mode!=='play'||menuOn||(S.busy&&!panelOn))return;if(panelOn&&p!==page)page=p;else{panelOn=!panelOn;page=p}$('panel').classList.toggle('hid',!panelOn);sfx('page');if(panelOn)showPage()}
function showPage(){['pplw','itmw','bookw'].forEach((k,i)=>$(k).classList.toggle('hid',i!==page));[...$('ptabs').children].forEach((b,i)=>{const on=i===page;b.classList.toggle('on',on);on?ring(b.firstChild,12,5):unring(b.firstChild)});const T=$('ptabs');if(page<2){$(page?'itmw':'pplw').getBoundingClientRect();const w=$(page?'itmw':'pplw');Object.assign(T.style,{left:w.offsetLeft+'px',top:w.offsetTop+'px',width:w.offsetWidth+'px',height:w.offsetHeight+'px'});T.className='sd';[...T.children].forEach((b,i)=>{const[x,y,W,H]=(page?IL:PL).tab[i];Object.assign(b.style,{left:x+'%',top:y+'%',width:W+'%',height:H+'%'})})}else{T.className='tp';T.style.cssText='';for(const b of T.children)b.style.cssText=''}[drawPeople,drawItems,drawPanel][page]()}
[...$('ptabs').children].forEach((b,i)=>b.onclick=e=>{e.stopPropagation();i===3?togglePanel(page):(page=i,sfx('page'),showPage())});
const face_=(id,w,h,sy=0,sh=48)=>{const c=document.createElement('canvas');c.width=w;c.height=h;const g=c.getContext('2d'),q=CAST[id].d[0],k=h/sh;g.imageSmoothingEnabled=false;const X=q%COLS*CW,Y=(q/COLS|0)*CH;let top=0;const t=face_.c||(face_.c=document.createElement('canvas'));t.width=CW;t.height=CH;const u=t.getContext('2d',{willReadFrequently:true});u.drawImage(IMG.people,X,Y,CW,CH,0,0,CW,CH);const d=u.getImageData(0,0,CW,CH).data;while(top<CH&&!d.subarray(top*CW*4,(top+1)*CW*4).some((v,i)=>i%4===3&&v>127))top++;g.drawImage(t,0,Math.max(0,top-2+sy),CW,sh,(w-CW*k)/2,h-sh*k,CW*k,sh*k);return c};
const KIN={father:'父亲。先点人，再点香。',mother:'母亲。嘴里总念着一个数。',uncle:'六叔。扎纸人的。'};
function drawPeople(){const L=npcs.filter(n=>n.town&&S.met[n.id]&&CAST[n.id]),N=Math.max(1,Math.ceil(L.length/8));pgP=clamp(pgP,0,N-1);const e=$('pplw');e.replaceChildren();const add=(c,p,t)=>{const d=document.createElement(c.startsWith('b:')?'button':'div');d.className=c.replace('b:','');Object.assign(d.style,p);if(t!==undefined)d.textContent=t;e.append(d);return d},pc=(x,y,w,h)=>({left:x+'%',top:y+'%',width:w+'%',height:h+'%'});
	const n=L.find(q=>q.id===selP);if(!n)selP='me';const st=q=>S.asked[q.id]?'问过了':S.skip[q.id]?'没有问':S.doors[q.id]?'报过丧':'说过话';
	add('pt',pc(...PL.big)).append(face_(n?n.id:'me',300,300,0,56));const d=count(S.doors),rows=n?[n.name,n.title||'',FIN.includes(n.id)?(S.doors[n.id]?'门口磕过头':'还没报丧'):'',st(n)]:['沈耀','沈家老二','报丧 '+d+' 家','问过 '+NPCN.filter(k=>S.asked[k]).length+' 个人','没问 '+count(S.skip)+' 个人'];
	rows.filter(Boolean).forEach((t,i)=>add('ln'+(i?'':' nm'),pc(PL.ln[0],PL.ln[1]+i*PL.ln[4],PL.ln[2],PL.ln[4]),t));
	add('nt',pc(...PL.note),n?(S.notes[n.id]?S.notes[n.id][1]:KIN[n.id]||'还不知道什么。'):'四年前的今天夜里，我也回来过。'+(S.home?`\n家里 ${S.home} 人。`:''));
	
	L.slice(pgP*8,pgP*8+8).forEach((q,i)=>{const X=PL.g[0]+(i%2)*PL.g[2],Y=PL.g[1]+(i>>1)*PL.g[3],b=add('b:cell',pc(X,Y,PL.g[2]*.96,PL.g[5]));const p=document.createElement('u');p.style.width=PL.g[4]/(PL.g[2]*.96)*100+'%';p.append(face_(q.id,150,150,0,40));const t=document.createElement('span'),m=document.createElement('em'),r=document.createElement('small');m.textContent=q.name;if(q.name.length>5)m.className='lg';r.textContent=st(q);t.append(m,r);b.append(p,t);b.onclick=v=>{v.stopPropagation();selP=selP===q.id?'me':q.id;drawPeople()};if(selP===q.id)ring(m,9,4)});
	if(!L.length)add('nt',pc(PL.g[0],PL.g[1],36,20),'还没有跟人说过话。');if(N>1){const b=add('b:pn',pc(...PL.pn),`第 ${pgP+1} / ${N} 页　翻`);b.onclick=v=>{v.stopPropagation();pgP=(pgP+1)%N;drawPeople()}}}
function drawItems(){const e=$('itmw'),L=IORD.filter(own);if(!L.includes(selI))selI=L[0];e.innerHTML='';for(let i=0;i<12;i++){const k=L[i];if(!k)continue;const b=document.createElement('button');b.className='sl';Object.assign(b.style,{left:IL.x+(i%4)*IL.dx+'%',top:IL.y+(i>>2)*IL.dy+'%',width:IL.w+'%',height:IL.h+'%'});b.innerHTML=icon(k);b.setAttribute('aria-label',ITEM[k][1]);b.onclick=v=>{v.stopPropagation();selI=k;drawItems()};e.append(b);if(k===selI)ring(b.firstChild,4,4)}
	const k=selI,d=document.createElement('div');d.className='dt';d.innerHTML=k?`${icon(k)}<b>${ITEM[k][1]}</b>${ITEM[k].slice(2).map(t=>`<p>${t}</p>`).join('')}`:'<b>什么也没有</b>';e.append(d);if(k==='torch'){const b=document.createElement('button');b.className='us';b.innerHTML=`<span>${S.torch?'关上':'打开'}</span>`;b.onclick=v=>{v.stopPropagation();torch();drawItems()};d.append(b);ring(b.firstChild,14,6)}}
// 暂停
let menuOn=false,mi=0;const MENU=[()=>'继续',()=>'声音：'+(mute?'关':'开'),()=>'按键',()=>mi===3&&sure?'真的重来？':'重来这一夜',()=>'回到标题'];let sure=0;
const setMute=v=>{mute=v;if(master)master.gain.value=mute?0:.8};
function toggleMenu(){if(S.mode!=='play'||panelOn)return;menuOn=!menuOn;mi=0;sure=0;sfx('next');$('menu').classList.toggle('hid',!menuOn);if(menuOn)drawMenu()}
function drawMenu(){const e=$('mls');e.replaceChildren(...MENU.map((f,i)=>{const b=document.createElement('button'),q=document.createElement('span');q.textContent=f();b.append(q);b.onpointerenter=()=>{if(mi!==i){mi=i;sure=0;drawMenu()}};b.onclick=v=>{v.stopPropagation();mi=i;pickMenu()};return b}));ring(e.children[mi].firstChild,16,6)}
function pickMenu(){sfx('pick');if(mi===0)return toggleMenu();if(mi===1)setMute(!mute);if(mi===2){toggleMenu();$('keys2').classList.remove('hid');setTimeout(()=>$('keys2').classList.add('hid'),6000);return}if(mi===3){if(!sure)sure=1;else{sessionStorage.setItem('nsp-again','1');location.reload();return}}if(mi===4){location.reload();return}drawMenu()}
let tab=0,openNote=null;
function drawPanel(){const c=$('map'),g=c.getContext('2d'),X=x=>580.2+x*11.57,Z=z=>502.1+z*11.57,ink='#3a3632',red='#a8322b';g.clearRect(0,0,1190,829);g.drawImage(IMG.map,0,0);
	g.textAlign='center';g.textBaseline='middle';g.lineJoin='round';const T=(t,x,y,s,f,w)=>{s*=1.12;g.font=`${s}px ${KID}`;g.lineWidth=5;g.strokeStyle='#eee2c8d0';g.strokeText(t,x,y,w);g.fillStyle=g.strokeStyle=f;g.fillText(t,x,y,w);g.lineWidth=s*.042;g.strokeText(t,x,y,w)};
	for(const h of TOWN.houses)T(h.name,X(h.x+h.w/2),Z(h.z)+ (h.id==='shen'?14:13),21,h.id==='shen'?red:ink,h.w*11.57+16);
	for(const r of TOWN.roads){const ns=r[2]-r[0]<8,x=ns?X((r[0]+r[2])/2):X(-3),y=ns?Z(-16.5):Z((r[1]+r[3])/2);if(ns)[...r[4]].forEach((q,i)=>T(q,x,y+i*29,23,'#8a7f6d'));else T(r[4],x,y+6,25,'#8a7f6d')}
	const EX={w:[-42,0,'塌陷'],e:[44,1.5,'围挡'],s:[6,24.6,'断桥'],n:[-24,-35.5,'道口'],k:[32,-34,'塌方'],r:[-24,24.6,'薄冰']};for(const q in EX){const[x,z,t]=EX[q];if(!S.exits[q])continue;for(let i=0;i<5;i++){const o=(H(i,q.charCodeAt(0),1)-.5)*7,e=(H(i,q.charCodeAt(0),2)-.5)*7;g.strokeStyle='#b1302acc';g.lineWidth=3.2;g.beginPath();g.moveTo(X(x)-17+o,Z(z)-17+e);g.lineTo(X(x)+17+e,Z(z)+17+o);g.moveTo(X(x)+17+o,Z(z)-17-e);g.lineTo(X(x)-17-e,Z(z)+17+o);g.stroke()}T(t,X(x),Z(z)+31,21,red)}
	for(const n of npcs)if(n.x<58&&!n.hide&&(S.asked[n.id]||S.skip[n.id]||S.doors[n.id])){const x=X(n.x),y=Z(n.z);g.strokeStyle=S.asked[n.id]?'#2f4d7c':'#8a7f6d';g.lineWidth=2.6;g.beginPath();if(S.asked[n.id]){g.moveTo(x-6,y);g.lineTo(x-1,y+6);g.lineTo(x+8,y-8)}else g.arc(x,y,5,0,TAU);g.stroke()}
	const mx=S.room?HO[S.room].gx:me.x>58?-1:me.x,mz=S.room?HO[S.room].z-3:me.x>58?-33:me.z,x=X(mx),y=Z(mz);g.strokeStyle='#dccfae';g.lineWidth=8;for(let k=0;k<2;k++){g.beginPath();g.arc(x,y-20,7,0,TAU);g.moveTo(x,y-13);g.lineTo(x,y+4);g.lineTo(x-7,y+16);g.moveTo(x,y+4);g.lineTo(x+7,y+16);g.moveTo(x-9,y-6);g.lineTo(x+9,y-6);g.stroke();g.strokeStyle=red;g.lineWidth=3.4}
	const A=Object.entries(S.notes),L=A.filter(([k])=>/^x[wesnkr]$/.test(k)===(tab===1)).reverse(),e=$('log'),h=document.createElement('h3');[...document.querySelectorAll('#tabs button')].forEach((b,i)=>b.classList.toggle('on',i===tab));h.textContent=tab?`出去的路　${count(S.exits)}/6`:`见闻　${L.length}`;e.replaceChildren(h);const u=document.createElement('div');u.className='ls';e.append(u);
	if(!L.length)u.append('还没有记下什么。');if(L.length&&!L.some(([k])=>k===openNote))openNote=L[0][0];
	for(const[k,[a,b]]of L){const p=document.createElement('button');p.textContent=a;p.classList.toggle('on',k===openNote);p.onclick=()=>{openNote=openNote===k?null:k;const t=u.scrollTop;drawPanel();$('log').lastChild.scrollTop=t};u.append(p);if(k===openNote){const q=document.createElement('p');q.textContent=b;u.append(q)}}}
$('map').onclick=e=>{e.stopPropagation();$('map').classList.toggle('big')};
[...document.querySelectorAll('#tabs button')].forEach((b,i)=>b.onclick=e=>{e.stopPropagation();if(i===2)return togglePanel(2);tab=i;openNote=null;drawPanel()});

// ───────────────────────── 输入与启动
addEventListener('keydown',e=>{if(S.mode==='title')return;const k=KM[e.code];if(menuOn){if(e.repeat)return;if(k==='u'||k==='d'){mi=(mi+(k==='u'?4:1))%5;sure=0;sfx('move');drawMenu()}else if(['KeyE','Space','Enter'].includes(e.code)){e.preventDefault();pickMenu()}else if(e.code==='Escape')toggleMenu();return}if(['ArrowUp','ArrowDown','Space','Tab'].includes(e.code))e.preventDefault();
	if(cur&&cur.shown&&cur.opts&&(k==='u'||k==='d')){if(!e.repeat){cur.sel=(cur.sel+(k==='u'?-1:1)+cur.opts.length)%cur.opts.length;mark();sfx('move')}return}
	if(k)keys[k]=1;if(e.repeat)return;if(['KeyE','Space','Enter'].includes(e.code)){if(panelOn)togglePanel(page);else act()}if(e.code==='Tab'||e.code==='KeyM')togglePanel(2);if(e.code==='KeyC')togglePanel(0);if(e.code==='KeyI')togglePanel(1);if(e.code==='KeyL')torch();if(e.code==='Escape')panelOn?togglePanel(page):toggleMenu();if(e.code==='KeyN')setMute(!mute)});
addEventListener('keyup',e=>{const k=KM[e.code];if(k)keys[k]=0});addEventListener('blur',()=>{for(const k in keys)keys[k]=0});
$('fade').parentNode.addEventListener('pointerdown',()=>{if(cardSkip)cardSkip()});$('panel').onclick=e=>{if(e.target===$('panel'))togglePanel(page)};
if(matchMedia('(pointer:coarse)').matches)document.body.classList.add('t');
{const s=$('stick'),kn=s.firstElementChild,mv=e=>{if(e.pointerId!==stick.id)return;const r=s.getBoundingClientRect();let x=(e.clientX-r.left-r.width/2)/55,y=(e.clientY-r.top-r.height/2)/55;const l=Math.hypot(x,y);if(l>1){x/=l;y/=l}stick.x=x;stick.y=y;kn.style.transform=`translate(${x*38}px,${y*38}px)`},end=e=>{if(e.pointerId!==stick.id)return;stick.id=null;stick.x=stick.y=0;kn.style.transform=''};s.onpointerdown=e=>{audio();stick.id=e.pointerId;s.setPointerCapture(e.pointerId);mv(e)};s.onpointermove=mv;s.onpointerup=s.onpointercancel=end;$('bE').onpointerdown=act;$('bM').onpointerdown=()=>togglePanel(panelOn?page:2);$('bL').onpointerdown=torch}$('date').onclick=e=>{e.stopPropagation();if(!cur&&!S.busy)toggleMenu()};
async function newGame(){$('title').classList.add('hid');audio();sfx('start');S.mode='intro';await fade(1,.8);
	await card('二〇二六年十二月\n镇上来了通知，统一迁坟。\n有一座坟没有碑，报的是我家的名字。',5.5);await card('我四年没有回去过。',2.6);await card('“两位，六十。”\n我说，就我一个。\n司机看了看后视镜，收了三十。',5);
	S.items={phone:1,cloth:1,map:1};Object.assign(me,{x:42.6,z:1.4,dir:2,flip:0,lx:-1,lz:0});cam.snap=1;S.busy++;S.mode='play';await fade(0,1.6);S.busy--;await say('','*车灯扫过去，雪地上有两行脚印。')}
async function contGame(d){$('title').classList.add('hid');audio();sfx('start');await fade(1,.5);Object.assign(S,d.s);S.items={phone:1,cloth:1,map:1,...S.items};if(S.stage>0)S.items.torch=1;if(S.items.oil)S.items.candy=1;if(S.items.inc)S.items.obit=1;S.met={...S.met};for(const o of[S.asked,S.skip,S.doors])for(const k in o)S.met[k]=1;S.envNow=1;Object.assign(me,{x:d.x,z:d.z});if(S.stage===2||S.ended)Object.assign(me,{x:-1,z:-28});if(S.dbl===2)S.dbl=1;if(S.ended){S.stage=9;S.lock=0}if(S.child)Object.assign(NP.d05,{x:me.x,z:me.z});cam.snap=1;AN.cut=1;S.mode='play';await fade(0,.8)}
let last=0;function frame(n){const dt=Math.min(.05,Math.max(.001,(n-last)/1000));last=n;update(dt);draw(dt);requestAnimationFrame(frame)}
$('bNew').onclick=()=>newGame().catch(fail);{const d=loadSave();$('bCont').classList.toggle('hid',!d);$('bCont').onclick=()=>contGame(d)}
let TP;{const B=[$('bNew'),$('bCont')],pick=b=>B.forEach(q=>{q.classList.toggle('on',q===b);q===b?ring(q.firstChild,26,12):unring(q.firstChild)});TP=()=>pick(loadSave()?B[1]:B[0]);for(const b of B){b.onpointerenter=()=>pick(b);b.onfocus=()=>pick(b)}addEventListener('keydown',e=>{if(S.mode!=='title'||$('title').classList.contains('hid'))return;const on=B.find(b=>b.classList.contains('on'));if(/^(Arrow(Up|Down)|Key[WS])$/.test(e.code)&&!B[1].classList.contains('hid'))pick(B[on===B[0]?1:0]);else if(['Enter','Space','KeyE'].includes(e.code)){e.preventDefault();on.click()}})}
for(const e of['pointerdown','keydown'])addEventListener(e,()=>audio(),{capture:true});
S.mode='title';Object.assign(cam,{x:-3,z:-20,snap:0});me.x=-3;me.z=-21;me.lx=0;me.lz=1;me.dir=1;S.env='night';S.envNow=1;$('title').classList.remove('hid');TP();if(sessionStorage.getItem('nsp-again')){sessionStorage.removeItem('nsp-again');$('title').classList.add('hid');newGame().catch(fail)}requestAnimationFrame(n=>{last=n;requestAnimationFrame(frame);$('fade').style.transition='opacity 1.6s';$('fade').style.opacity=0});
