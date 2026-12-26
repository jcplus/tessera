// ───────────────────────── 声音：音效、环境声、说话声都现场合成，配乐是录好的
let KV=1,AC=null,master,mute=false,suonaOn=0,BUS={};
const MUSIC=__MUSIC__;
function audio(){if(AC){if(AC.state==='suspended')AC.resume();return}AC=new(window.AudioContext||window.webkitAudioContext)();soundBoard(AC);ambStart()}
// 总线：配乐、环境、音效、说话各一路，后两路分一点去混响
function soundBoard(A){const G=(v,to)=>{const g=A.createGain();g.gain.value=v;if(to)g.connect(to);return g},c=A.createDynamicsCompressor();c.threshold.value=-10;c.ratio.value=5;c.attack.value=.004;c.release.value=.2;c.connect(A.destination);master=G(mute?0:.8,c);
	const L=A.sampleRate*4|0,n=A.createBuffer(1,L,A.sampleRate),d=n.getChannelData(0),w=A.createBuffer(1,L,A.sampleRate),e=w.getChannelData(0);let b=0;for(let i=0;i<L;i++){const r=Math.random()*2-1;b=b*.98+r*.02;d[i]=b*6;e[i]=r*.5}
	A.brown=n;A.white=w;const ir=A.createBuffer(2,A.sampleRate*1.5|0,A.sampleRate);for(let k=0;k<2;k++){const q=ir.getChannelData(k);let l=0;for(let i=0;i<q.length;i++){const t=i/A.sampleRate;l+=((Math.random()*2-1)-l)*mix(.7,.12,Math.min(1,t));q[i]=l*Math.exp(-t*4.6)*(i<200?i/200:1)}}
	const rv=A.createConvolver();rv.buffer=ir;BUS={mus:G(.55,master),amb:G(.42,master),fx:G(.9,master),vox:G(.85,master),rev:G(.12)};BUS.rev.connect(rv).connect(master);BUS.fx.connect(BUS.rev);BUS.vox.connect(BUS.rev)}
// 三种基本材料：噪声、音、敲出来的共振
const out=(o,g)=>{const to=BUS[o.bus||'fx'];if(o.pan&&AC.createStereoPanner){const p=AC.createStereoPanner();p.pan.value=clamp(o.pan,-1,1);g.connect(p).connect(to)}else g.connect(to)};
const envl=(g,n,v,a,t)=>{g.setValueAtTime(.0001,n);g.linearRampToValueAtTime(v,n+a);g.exponentialRampToValueAtTime(.0001,n+Math.max(a+.005,t))};
function hiss(o){if(!AC)return;const n=AC.currentTime+(o.d||0),s=AC.createBufferSource(),q=AC.createBiquadFilter(),g=AC.createGain(),t=o.t||.1;s.buffer=o.low?AC.brown:AC.white;q.type=o.k||'bandpass';q.Q.value=o.q||.8;q.frequency.setValueAtTime(o.f,n);if(o.to)q.frequency.exponentialRampToValueAtTime(o.to,n+t);envl(g.gain,n,(o.v||.2)*KV,o.a||.002,t);s.connect(q).connect(g);out(o,g);s.start(n,Math.random()*3);s.stop(n+t+.02)}
function hum(o){if(!AC)return;const n=AC.currentTime+(o.d||0),s=AC.createOscillator(),g=AC.createGain(),t=o.t||.1;let l=s;s.type=o.k||'sine';s.frequency.setValueAtTime(o.f,n);if(o.to)s.frequency.exponentialRampToValueAtTime(o.to,n+(o.tt||t));envl(g.gain,n,(o.v||.1)*KV,o.a||.003,t);if(o.lp){l=AC.createBiquadFilter();l.frequency.value=o.lp;s.connect(l)}l.connect(g);out(o,g);s.start(n);s.stop(n+t+.02)}
const MAT={wood:[[182,1,.11],[331,.6,.08],[587,.34,.05],[921,.2,.03]],door:[[74,1,.24],[121,.7,.18],[203,.4,.1],[412,.18,.05]],iron:[[213,.8,.34],[467,.7,.5],[781,.5,.42],[1277,.35,.3],[2090,.22,.2]],tin:[[318,.5,.12],[702,.6,.16],[1190,.5,.12],[1933,.35,.09],[3120,.2,.06]],glass:[[1420,.5,.2],[2630,.4,.14],[4110,.25,.1]],bell:[[1175,.7,.6],[2350,.2,.35],[3170,.18,.3]],box:[[784,.6,.7],[1568,.16,.3],[3136,.05,.12]]};
const hitM=(m,v=.3,p=1,o={})=>{for(const[f,a,t]of MAT[m])hum({f:f*p*(1+(Math.random()-.5)*.02),v:v*a,t:t*(o.ring||1),...o})};
// 合页：木头和铁一卡一卡地松开，每一下是一个短脉冲
const creak=(f,t,v,o={})=>{let x=0,i=0;while(x<t&&i<60){const k=x/t,q=(.016+.03*Math.abs(Math.sin(k*5+f))+Math.random()*.012);hiss({f:f*(1+k*.5+Math.random()*.08),q:9,t:.03,v:v*Math.sin(Math.PI*Math.min(1,k+.08))*(.6+Math.random()*.6),d:(o.d||0)+x});x+=q;i++}};
const IRON={d03:1,d11:1},GLASS={gov:1,hosp:1,data:1,flat:1,care:1,bank:1};
const SFX={
	// 选项、对话框
	move:()=>hitM('wood',.05,2.6),next:()=>{hitM('wood',.045,1.9);hiss({f:3200,t:.03,v:.03})},pick:()=>{hitM('wood',.08,1.5);hitM('wood',.05,2.2,{d:.05})},start:()=>{hitM('door',.3,.8);hiss({f:500,to:120,t:1.4,v:.3,low:1,k:'lowpass',a:.02})},
	page:()=>{hiss({f:1900,to:4600,q:.7,t:.16,v:.12,a:.03});hiss({f:3800,t:.05,v:.09,d:.13})},paper:()=>{for(let i=0;i<5;i++)hiss({f:2300+Math.random()*2800,q:1.4,t:.05+Math.random()*.07,v:.07+Math.random()*.06,a:.012,d:i*.055+Math.random()*.03})},
	write:()=>{for(let i=0;i<6;i++)hiss({f:3300+(i%2)*900,q:2.5,t:.06+Math.random()*.03,v:.045,a:.02,d:.15+i*.095+Math.random()*.02})},
	item:()=>{hiss({f:1300,t:.12,v:.08,a:.03});hitM('box',.11,1,{d:.06});hitM('box',.09,1.189,{d:.2})},
	torch:on=>{hitM('tin',.1,on?1.5:1.2);hiss({f:4200,t:.014,v:.3});if(on)hiss({f:5200,t:.01,v:.16,d:.035})},
	// 门
	open:k=>{if(IRON[k]){hitM('iron',.12,.9,{ring:.5});creak(1150,.75,.2,{d:.08})}else if(GLASS[k]){hitM('tin',.07,.8);hiss({f:700,to:380,t:.4,v:.12,a:.08});hitM('glass',.02,.8,{d:.03})}else{hitM('wood',.18,.8);hiss({f:2400,t:.02,v:.12});creak(k==='shen'?410:560,.8,.24,{d:.07})}},
	shut:k=>{if(IRON[k]){hitM('iron',.3,.72);hitM('door',.3,1);hiss({f:1700,t:.05,v:.2});hitM('tin',.1,1,{d:.09})}else if(GLASS[k]){hitM('door',.2,1.1);hitM('glass',.04,.7);hitM('tin',.05,.7,{d:.05})}else{hitM('door',.46,1);hitM('wood',.2,.7);hiss({f:420,t:.12,v:.4,low:1,k:'lowpass'});hitM('wood',.08,1.4,{d:.08})}},
	closing:k=>creak(IRON[k]?1000:480,.7,.17),gate:()=>{creak(290,1.35,.3);creak(205,1.3,.22,{d:.05})},gateShut:()=>{hitM('door',.6,.75);hitM('iron',.12,.8,{d:.02});hitM('iron',.06,.86,{d:.14})},
	bar:()=>{hum({f:78,to:96,t:2.3,v:.07,k:'sawtooth',lp:420,a:.12});hum({f:156,to:190,t:2.3,v:.025,k:'square',lp:700,a:.12});hitM('iron',.13,.8,{ring:.5})},barEnd:()=>{hitM('iron',.2,.66,{ring:.6});hiss({f:900,t:.08,v:.15})},
	// 敲：手指节敲木门、敲电梯轿厢
	knock:(v=1)=>{hitM('door',.55*v,1.12);hitM('wood',.4*v,.86);hiss({f:1500,t:.018,v:.28*v})},lift:(v=1)=>{hitM('iron',.2*v,.42);hitM('door',.34*v,.8);hiss({f:300,t:.09,v:.3*v,low:1,k:'lowpass'})},
	breaker:on=>{hitM('iron',.22,1.1,{ring:.3});hiss({f:2600,t:.03,v:.4});for(let i=0;i<4;i++)hiss({f:5200,t:.012,v:.16*Math.random(),d:.03+Math.random()*.08});if(on)hum({f:50,to:100,tt:.4,t:1.1,v:.12,k:'sawtooth',lp:500,a:.1,d:.05});else hum({f:100,to:32,t:.9,v:.14,k:'sawtooth',lp:460,a:.01})},
	glitch:()=>{for(let i=0;i<9;i++)hum({f:180+Math.random()*2400,t:.03+Math.random()*.03,v:.045,k:'square',lp:3400,d:i*.045});hiss({f:4200,t:.45,v:.12,a:.05})},
	// 灯灭、受惊、多出来的东西
	lamp:()=>{hitM('glass',.09,1.2);for(let i=0;i<5;i++)hiss({f:4800,t:.015,v:.2*Math.random(),d:Math.random()*.16});hum({f:100,to:40,t:.35,v:.12,k:'sawtooth',lp:600})},
	dread:()=>{hum({f:55,to:49,t:3.4,v:.3,a:.7});hum({f:58.4,to:51,t:3.4,v:.22,a:.9});hum({f:831,to:784,t:3,v:.012,a:1.2});hum({f:881,to:822,t:3,v:.012,a:1.4})},
	fright:()=>{hiss({f:260,to:70,t:.7,v:.7,low:1,k:'lowpass'});for(const f of[311,329,466,494])hum({f,to:f*.93,t:1.3,v:.032,k:'sawtooth',lp:1900,a:.012});for(let i=0;i<4;i++){hum({f:62,to:42,t:.13,v:.4,d:.35+i*.62});hum({f:54,to:38,t:.15,v:.28,d:.53+i*.62})}},
	blow:()=>{hiss({f:900,to:260,t:.8,v:.3,a:.06});hiss({f:180,t:.9,v:.4,low:1,k:'lowpass',a:.1})},
	// 磕头、添油、上香、黄纸
	kneel:()=>{hiss({f:240,t:.18,v:.5,low:1,k:'lowpass'});STEPS.snow(.7,0,0);hiss({f:1500,t:.2,v:.06,a:.05})},bow:()=>{hitM('door',.3,.7);hiss({f:200,t:.14,v:.5,low:1,k:'lowpass'});hiss({f:3200,t:.07,v:.08})},
	incense:()=>{hiss({f:5200,to:2400,t:.35,v:.13,a:.015});for(let i=0;i<4;i++)hitM('wood',.03,3.4,{d:.45+i*.11})},oil:()=>{for(let i=0;i<9;i++)hum({f:330+Math.random()*260,to:620+Math.random()*300,t:.07,v:.035,d:i*.075+Math.random()*.03});hiss({f:420,to:950,t:.7,v:.18,a:.3,d:.75})},
	jar:()=>{hitM('glass',.05,.62);hitM('tin',.06,.7,{d:.02})},breath:()=>{hiss({f:620,to:900,q:1.2,t:1.1,v:.075,a:.6});hiss({f:760,to:380,q:1.2,t:1.4,v:.09,a:.4,d:1.35})},rustle:()=>{hiss({f:1500,to:2700,t:.24,v:.09,a:.08})}};
// 各声音之间的响度，按实测峰值配平
const LV={move:2.6,next:2.6,pick:2,start:1.6,page:3.6,paper:4,write:4,item:1.9,torch:2.6,open:3,shut:1.8,closing:15,gate:22,gateShut:1.4,bar:1.8,barEnd:1.3,knock:1.9,lift:1.2,breaker:1.7,glitch:2.2,lamp:4,kneel:1.7,bow:2.2,incense:2.4,oil:4,jar:3,breath:9,rustle:4};
const sfx=(k,...a)=>{if(!AC||S.fast)return;KV=LV[k]||1;SFX[k](...a);KV=1};
// 脚步：脚跟先着地，脚掌再跟上；雪是一把细碎的颗粒
const grains=(n,f,w,t,v,p)=>{for(let i=0;i<n;i++)hiss({f:f+Math.random()*w,q:2,t:.008+Math.random()*.016,v:v*(.35+Math.random()*.65),d:Math.random()*t,pan:p})};
const STEPS={snow:(v,p,s)=>{hiss({f:190,t:.09,v:.34*v,low:1,k:'lowpass',pan:p});grains(8,1500,2600,.11,.13*v,p);hiss({f:1050+s*90,to:620,q:2.4,t:.13,v:.1*v,a:.025,pan:p})},
	asphalt:(v,p,s)=>{hiss({f:250,t:.055,v:.42*v,low:1,k:'lowpass',pan:p});hiss({f:1250+s*80,t:.03,v:.1*v,pan:p});grains(3,2600,1800,.06,.05*v,p)},stone:(v,p,s)=>{hum({f:168+s*8,to:120,t:.05,v:.13*v,pan:p});hiss({f:2100+s*120,t:.018,v:.17*v,pan:p});hiss({f:900,t:.04,v:.08*v,d:.05,pan:p})},
	dirt:(v,p,s)=>{hiss({f:170+s*8,t:.1,v:.55*v,low:1,k:'lowpass',pan:p});grains(3,700,900,.07,.08*v,p)},field:(v,p)=>{hiss({f:170,t:.08,v:.36*v,low:1,k:'lowpass',pan:p});grains(7,2700,3000,.13,.1*v,p)},
	tile:(v,p,s)=>{hum({f:142+s*7,to:96,t:.06,v:.16*v,pan:p});hiss({f:1500+s*90,t:.016,v:.15*v,pan:p});hiss({f:640,t:.035,v:.07*v,d:.055,pan:p})}};
const step_=(k,v,pan,s)=>{if(!AC||S.fast)return;KV={snow:4,asphalt:4.4,stone:3.4,field:4,tile:2.8}[k]||2.6;(STEPS[k]||STEPS.asphalt)(v,pan,s);KV=1};

// ───────────────────────── 环境声
let AMB={};
function ambStart(){const loop=(buf,f,q,k='bandpass',to=BUS.amb)=>{const s=AC.createBufferSource(),b=AC.createBiquadFilter(),g=AC.createGain();s.buffer=buf;s.loop=true;b.type=k;b.frequency.value=f;b.Q.value=q;g.gain.value=0;s.connect(b).connect(g).connect(to);s.start(0,Math.random()*3);return{g:g.gain,f:b.frequency}},tonal=(L,lp)=>{const g=AC.createGain(),b=AC.createBiquadFilter();b.frequency.value=lp;g.gain.value=0;for(const[f,v,k]of L){const o=AC.createOscillator(),q=AC.createGain();o.type=k||'sine';o.frequency.value=f;q.gain.value=v;o.connect(q).connect(b);o.start()}b.connect(g).connect(BUS.amb);return{g:g.gain}};
	AMB={wind:loop(AC.brown,420,.7),howl:loop(AC.white,640,14),fire:loop(AC.brown,260,.6,'lowpass'),mains:tonal([[50,.5],[100,.5,'sawtooth'],[200,.16]],420),fridge:tonal([[49,.6],[98.6,.5],[147,.2,'triangle']],300),tube:tonal([[100,.35,'sawtooth'],[200,.2],[3150,.018]],4200),room:loop(AC.brown,150,.6,'lowpass')};AMB.on=1}
const near=(x,z,r)=>{const d=Math.hypot(me.x-x,me.z-z);return d>=r?0:(1-d/r)**2},side=x=>clamp((x-me.x)/9,-.8,.8);
let amT=0,crT=0,rwT=0,ckT=0,nzT=8;
function ambience(dt){if(!AMB.on)return;const t=S.t,on=S.mode!=='boot'&&!S.fast,hall=me.x>58&&!S.room,ind=hall||!!S.room;
	// 细碎的事件：火星、道口的铃、钟、远处的动静
	if(on){const fl=ind?(hall?near(pan.x,pan.z,9):0):Math.max(near(-6.6,-26.6,8),near(-13.4,18.4,6));if((crT-=dt)<0){crT=.05+Math.random()*.32;if(fl>.02&&Math.random()<.75)hiss({f:1300+Math.random()*3600,q:3,t:.007+Math.random()*.02,v:.16*fl*Math.random(),bus:'amb',pan:hall?side(pan.x):0})}
		const rl=ind?0:near(-26.6,-35,17);if((rwT-=dt)<0){rwT=.62;if(rl>.01)hitM('bell',.16*rl,.78,{bus:'amb',pan:side(-26.6)})}
		if((ckT-=dt)<0){ckT=1;if(ind&&(hall||['care','gov','bank','school'].includes(S.room)))hitM('wood',.022,ambience.tk?3.6:3.2,{bus:'amb'});ambience.tk=!ambience.tk}
		if((nzT-=dt)<0){nzT=11+Math.random()*16;if(!ind&&S.mode==='play'){const p=Math.random()*1.4-.7,k=Math.random();if(k<.4)hitM('tin',.022,.7+Math.random()*.4,{bus:'amb',pan:p});else if(k<.7)creak(330+Math.random()*200,.6,.03);else hiss({f:380,to:700,q:1.5,t:2.2,v:.09,a:1,bus:'amb',pan:p})}}}
	if((amT-=dt)>0)return;amT=.12;const n=AC.currentTime,set=(p,v,k=.5)=>p.setTargetAtTime(on?v:0,n,k),gu=.5+.3*Math.sin(t*.43)+.2*Math.sin(t*.171+1.3),nt=S.env==='night'?1.15:1;
	set(AMB.wind.g,(ind?.055:.2+.24*gu)*nt);AMB.wind.f.setTargetAtTime((ind?170:300)+gu*(ind?40:330),n,.7);set(AMB.howl.g,(ind?.012:.05)*Math.max(0,gu-.45)*nt);AMB.howl.f.setTargetAtTime(480+gu*340,n,.9);
	set(AMB.fire.g,ind?(hall?.3*near(pan.x,pan.z,9):0):.35*Math.max(near(-6.6,-26.6,8),near(-13.4,18.4,6)));set(AMB.room.g,ind?.24:0);
	set(AMB.mains.g,ind?0:Math.max(.11*near(29.2,-3.8,5),.07*(S.cir.cold?near(4,17,7):0)));set(AMB.fridge.g,S.room==='shop'?(S.cir.shop?.09:0):hall?.05*near(67.8,1,8):S.room==='food'?.05:0,.15);set(AMB.tube.g,['gov','hosp','data','bank','care'].includes(S.room)?.045:0,.15);
	BUS.rev.gain.setTargetAtTime(hall?.3:S.room?.22:.07,n,.3)}
// ───────────────────────── 配乐
const MUS={cur:null,L:[]};
const musWant=()=>{if(S.mode==='boot')return null;if(S.mode==='title')return'title';if(S.mode==='intro')return null;if(suonaOn<0)return null;if(S.ended||S.stage===9)return'dawn';if(MUS.fear>S.t)return'fear';if(S.stage===7||S.stage===8)return'fear';if(me.x>58&&!S.room||S.stage>=2)return suonaOn?'hall':null;return S.env==='night'?'night':'dusk'};
const MV={title:.8,dusk:.5,night:.55,hall:.6,fear:.75,dawn:.7},XF=3;
function musPlay(k,at=0){const a=new Audio();a.src=MUSIC[k];a.preload='auto';const s=AC.createMediaElementSource(a),g=AC.createGain();g.gain.value=0;s.connect(g).connect(BUS.mus);a.currentTime=at;a.play().catch(()=>{});g.gain.setTargetAtTime(MV[k]||.6,AC.currentTime,at?.4:XF/3);const o={k,a,g};MUS.L.push(o);return o}
const musStop=(o,s=XF/3)=>{if(o.end)return;o.end=S.t+s*5;o.g.gain.cancelScheduledValues(AC.currentTime);o.g.gain.setTargetAtTime(0,AC.currentTime,s)};
function music(){if(!AC||S.fast)return;let k=musWant();if(k==='dawn'&&!MUSIC.dawn)k='title';if(k&&!MUSIC[k])k=null;if((MUS.cur?MUS.cur.k:null)!==k){if(MUS.cur){MUS.at=MUS.at||{};MUS.at[MUS.cur.k]=MUS.cur.a.currentTime;musStop(MUS.cur)}MUS.cur=k?musPlay(k,k==='title'||k==='fear'||k==='dawn'?0:(MUS.at&&MUS.at[k])||0):null}
	// 快到头时接上下一遍，首尾叠着
	const c=MUS.cur;if(c&&c.a.duration&&c.a.currentTime>c.a.duration-XF){musStop(c);MUS.cur=musPlay(k)}
	for(let i=MUS.L.length;i--;){const o=MUS.L[i];if(o.end&&S.t>o.end){o.a.pause();o.a.removeAttribute('src');o.g.disconnect();MUS.L.splice(i,1)}}
	BUS.mus.gain.setTargetAtTime(cur?.38:.55,AC.currentTime,.4)}

// ───────────────────────── 说话声：每个字按读音发一个很短的音节，听得出口气，听不出内容
const PY={};for(const g of __PINYIN__.split(' ')){const i=g.indexOf(':'),m=/^([a-z]*)-([a-z]+)(\d)$/.exec(g.slice(0,i));for(const c of g.slice(i+1))PY[c]=[m[1],m[2],+m[3]]}
const VW={a:[800,1250,2600],A:[700,1650,2550],o:[520,900,2500],e:[480,1250,2500],E:[530,1850,2550],i:[290,2250,3000],u:[330,750,2400],v:[290,2000,2500],r:[480,1380,1750],z:[370,1350,2600],Z:[370,1650,2200],n:[280,1600,2600],N:[300,1000,2500]};
const FN={a:'a',o:'uo',e:'e',i:'i',u:'u',v:'v',ai:'aE',ei:'Ei',ao:'ao',ou:'ou',an:'An',en:'en',ang:'aN',eng:'eN',ong:'uN',er:'er',ia:'ia',ie:'iE',iao:'iao',iou:'iou',ian:'iEn',in:'in',iang:'iaN',ing:'iN',iong:'vuN',ua:'ua',uo:'uo',uai:'uaE',uei:'uEi',uan:'uAn',uen:'uen',uang:'uaN',ueng:'ueN',ve:'vE',van:'vEn',vn:'vn',ii:'z',iii:'Z',m:'n',n:'n',ng:'N'};
// 声母：[类型, 噪声频率, 时长, 送气]
const INI={b:['p',700,.012,0],p:['p',900,.012,.035],d:['p',2600,.012,0],t:['p',3000,.012,.035],g:['p',1500,.014,0],k:['p',1700,.014,.04],z:['p',5200,.03,0],c:['p',5400,.035,.03],zh:['p',2900,.03,0],ch:['p',3000,.035,.03],j:['p',3700,.03,0],q:['p',3900,.035,.03],s:['f',5400,.06],sh:['f',2900,.06],x:['f',3900,.06],f:['f',2300,.045],h:['f',1300,.05],m:['n',1000,.04],n:['n',1600,.04],l:['n',1300,.032],r:['n',1500,.04]};
const TN={1:[1.16,1.16,1.14],2:[.92,1,1.24],3:[.92,.78,.94],4:[1.3,1.06,.8],5:[.98,.94,.88]};
const SRV=22050;
// v：f 音高，s 共鸣腔大小，br 气声，rs 沙哑，len 字长
function syllable(p,v,bend=1){const I=INI[p[0]],V=(FN[p[1]]||'e').split('').map(c=>VW[c]),T=TN[p[2]]||TN[5],c0=I?I[2]+(I[3]||0):0,L=v.len*(p[2]===3?1.08:p[2]===4?.94:1),n=(c0+L)*SRV|0,o=new Float32Array(n),R=[0,1,2,3].map(()=>[0,0]),bw=[90,120,170,260],K=[0,1,2,3].map(()=>[0,0,0]),nz=[0,0];let ph=0,jt=1,ca=0,cb=0,cc=0;
	const res=(k,f,b)=>{f=Math.min(f,SRV*.46);const r=Math.exp(-Math.PI*b/SRV),q=K[k];q[2]=-r*r;q[1]=2*r*Math.cos(TAU*f/SRV);q[0]=1-q[1]-q[2]};
	if(I){const f=Math.min(I[1]*Math.sqrt(v.s),SRV*.45),r=Math.exp(-Math.PI*f*.35/SRV);cc=-r*r;cb=2*r*Math.cos(TAU*f/SRV);ca=1-r}
	const voicedC=I&&I[0]==='n',fol=(x,i)=>{const t=clamp(x,0,1)*(V.length-1),j=Math.min(V.length-2,t|0);if(V.length<2)return V[0][i];const w=step(.15,.85,t-j);return mix(V[j][i],V[j+1][i],w)};
	for(let i=0;i<n;i++){const t=i/SRV,u=(t-c0)/L,x=clamp(u,0,1);
		if(i%32===0){const m=voicedC?step(0,1,clamp((t-I[2]*.6)/.03,0,1)):1,loc=I&&!voicedC?clamp(1-(t-c0)/.03,0,1)*.4:0;for(let k=0;k<3;k++){let f=fol(x*1.05,k);if(voicedC)f=mix([270,I[1],2500][k],f,m);if(loc&&k===1)f=mix(f,clamp(I[1],800,2200),loc);res(k,f*v.s,bw[k]*(v.br?1.5:1))}res(3,3500*v.s,bw[3])}
		const f0=v.f*bend*(v.flat?1:x<.5?mix(T[0],T[1],x*2):mix(T[1],T[2],x*2-1))*jt;ph+=f0/SRV;if(ph>=1){ph-=1;jt=1+(Math.random()-.5)*(v.rs||.02)}
		const oq=.62,q=ph/oq,gl=ph<oq?2*q-3*q*q:0,w=Math.random()*2-1;let ev=voicedC?Math.min(1,t/.012)*mix(.4,1,clamp((t-I[2])/.02,0,1)):clamp((t-c0+(I&&I[3]?0:.004))/.012,0,1);ev*=u>.68?Math.max(0,1-(u-.68)/.32):1;const asp=I&&I[3]&&t>I[2]&&t<c0+.01?.35:0;
		let y=(gl*(1-(v.br||0))+w*(.04+(v.br||0)*.5))*ev+w*asp;for(let k=0;k<4;k++){const q=R[k],c=K[k],z=c[0]*y+c[1]*q[0]+c[2]*q[1];q[1]=q[0];q[0]=z;y=z}
		if(I&&!voicedC&&t<I[2]+.012){const e=I[0]==='f'?Math.sin(Math.PI*clamp(t/(I[2]+.012),0,1)):Math.exp(-t/(I[2]*.6)),z=w*ca+cb*nz[0]+cc*nz[1];nz[1]=nz[0];nz[0]=z;y+=z*e*(I[0]==='f'?.32:.4)}
		o[i]=y}
	let m=1e-4;for(let i=0;i<n;i++)m=Math.max(m,Math.abs(o[i]));const g=.5/m;for(let i=0;i<n;i++){o[i]*=g*Math.min(1,(n-i)/90);if(v.crush)o[i]=Math.round(o[i]*v.crush)/v.crush}return o}
const WOMEN='d01 d03 d11 d12 q01 q06 q14 q15 q16 q19 q22 q24 yan teach mother h2'.split(' '),VO={me:{f:158,s:1.12,len:.105,sp:10.5},h4:{f:150,s:1.1,len:.13,sp:6.5,br:1,v:.8},paper:{f:210,s:1.3,len:.13,sp:5.5,flat:1,crush:9},father:{f:112,s:1,len:.12,sp:8,rs:.05},mother:{f:232,s:1.2,len:.115,sp:9.5,rs:.03},uncle:{f:128,s:1.06,len:.13,sp:7.5,rs:.07},d05:{f:390,s:1.52,len:.1,sp:9},q07:{f:205,s:1.24,len:.095,sp:11.5},q08:{f:250,s:1.3,len:.13,sp:7},q15:{f:335,s:1.36,len:.09,sp:12.5},d02:{f:104,s:.98,len:.125,sp:6.5,br:.35,rs:.09},q23:{f:150,s:1.08,len:.115,sp:8,br:.3}};
function voiceOf(who){const n=S.talk;let id=n&&n.name===who?n.id:who==='我'?'me':who==='纸底下'?'paper':who==='跪着的人'?'h4':who==='父亲'?'father':who==='母亲'?'mother':who==='六叔'?'uncle':'';if(id==='h1')id='father';if(id==='h2')id='mother';if(id==='h3')id='uncle';if(who==='门外的人')return{...VO.me,v:.75,s:1.02};if(VO[id])return VO[id];if(!id)return who?VO.h4:null;
	const a=H(id.charCodeAt(1),id.charCodeAt(2)|0,5),b=H(id.charCodeAt(2)|0,id.charCodeAt(1),9),w=WOMEN.includes(id),old=P.some(q=>q[0]===id&&q[6].old)||id==='shop';return VO[id]=w?{f:(old?205:262)+a*46,s:(old?1.16:1.26)+b*.08,len:.108,sp:(old?8:10)+b*1.4,rs:old?.06:.02}:{f:(old?108:128)+a*36,s:(old?.98:1.06)+b*.1,len:.112,sp:(old?7.4:9.2)+b*1.6,rs:old?.08:.025}}
const MOOD={sigh:[.92,.72,.12],low:[.94,.62,.3],no:[1.07,1.05,0],say:[1,1,0],own:[1,.9,0]};
function speak(c,i,text){const p=PY[c],v=cur.voice;if(!p||!AC||S.fast||!v)return;const m=MOOD[S.talk&&S.talk.act]||MOOD.say,r=text.slice(i),e=r.search(/[。？！…”]/),q=e>=0&&e<4&&r[e]==='？'?1+(4-e)*.07:1,x=r[e]==='！'?1.08:1,dc=1.05-.12*((text.slice(0,i).split(/[。？！…]/).pop().length)/14>1?1:text.slice(0,i).split(/[。？！…]/).pop().length/14);
	const d=syllable(p,{...v,br:Math.min(1,(v.br||0)+m[2])},m[0]*q*x*(v.flat?1:dc*(.97+Math.random()*.06))),b=AC.createBuffer(1,d.length,SRV),s=AC.createBufferSource(),g=AC.createGain();b.getChannelData(0).set(d);s.buffer=b;g.gain.value=.42*m[1]*(v.v||1);s.connect(g);out({bus:'vox',pan:S.talk?clamp((S.talk.x-me.x)/6,-.35,.35):0},g);s.start();speak.n=(speak.n|0)+1}
// 标点处停一停
const HOLD={'，':.13,'、':.1,'。':.26,'？':.28,'！':.24,'…':.16,'：':.14,'；':.16};
