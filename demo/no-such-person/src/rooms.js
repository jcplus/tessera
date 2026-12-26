
// ───────────────────────── 能进去的房子。每间都搭在同一个位置，进哪间画哪间
const RX=102,RM={};
// 墙：正中是后墙的图，两头用图边上的空墙接出去
function room(k,o,fn){if(!MD.g['w_'+(o.wall||k)])return;if(!MD.g['fl_'+o.fl])MD.g['fl_'+o.fl]={f:{u:[0,0,99,99],s:[1,1]}};const{w,d,fl,wall=k}=o,g0=G.a,d0=D.a,s0=solids.splice(0),n0=lights.length;G.a=[];D.a=[];
	const q=MD.g['w_'+wall].f,u=q.u,iw=Math.min(w,RH*q.s[0]/q.s[1]),cut=(1-iw/(RH*q.s[0]/q.s[1]))/2,uw=u[2]-u[0],vh=u[3]-u[1],x0=RX+(w-iw)/2,Q={bare:1},m=o.m||[.012,.085];let sv=[u[1],vh],mu=[u[0]+uw*m[0],uw*(m[1]-m[0])],mw=(m[1]-m[0])*RH*q.s[0]/q.s[1];
	// 正中的墙按洞口切开，洞里和墙外的东西都是实物
	const FW=RH*q.s[0]/q.s[1],wk=new WallKit(wall,x0-RX,cut,FW);if(WALLS[wall]&&!o.plain)WALLS[wall](wk);{const xs=[cut,1-cut],ys=[0,1];for(const h of wk.H){xs.push(h[0],h[2]);ys.push(h[1],h[3])}const S=v=>[...new Set(v)].sort((a,b)=>a-b).filter((v,i,A)=>!i||v-A[i-1]>1e-5),A=S(xs).filter(v=>v>=cut-1e-6&&v<=1-cut+1e-6),B=S(ys);for(let i=0;i<A.length-1;i++)for(let j=0;j<B.length-1;j++){const mx=(A[i]+A[i+1])/2,my=(B[j]+B[j+1])/2;if(wk.H.some(h=>mx>h[0]&&mx<h[2]&&my>h[1]&&my<h[3]))continue;tq(G,[x0+(A[i]-cut)*FW,RH*(1-B[j]),0],[(A[i+1]-A[i])*FW,0,0],[0,-RH*(B[j+1]-B[j]),0],[0,0,1],[u[0]+uw*A[i],u[1]+vh*B[j]],[uw*(A[i+1]-A[i]),0],[0,vh*(B[j+1]-B[j])],Q)}}
	kitEmit(wk.v,G.a,{x:RX,z:0},[1,1,1],1,0,1,0,ATL+60,[1,1,1]);for(const[a,b,z,h]of wk.S)solid(RX+a,-.1,RX+b,z,h);
	const late=[];let cir='';if(MD.g['ws_'+wall]){const s=MD.g['ws_'+wall].f;mu=[s.u[0]+2,s.u[2]-s.u[0]-4];mw=RH*s.s[0]/s.s[1];sv=[s.u[1],s.u[3]-s.u[1]]}const strip=(p,e,L,n,q,r)=>{const c=Math.max(1,Math.round(L/mw)),s=L/c;for(let i=0;i<c;i++){const f=i+(r?c:0)&1;tq(G,p.map((v,j)=>v+e[j]*s*i),e.map(v=>v*s),[0,-RH,0],n,[f?mu[0]+mu[1]:mu[0],sv[0]],[f?-mu[1]:mu[1],0],[0,sv[1]],{bare:1,e:0,...q})}};
	if(iw<w){strip([RX,RH,0],[1,0,0],(w-iw)/2,[0,0,1],{},1);strip([x0+iw,RH,0],[1,0,0],(w-iw)/2,[0,0,1])}
	strip([RX,RH,d],[0,0,-1],d,[1,0,0],{tint:[.8,.8,.82]});strip([RX+w,RH,0],[0,0,1],d,[-1,0,0],{tint:[.8,.8,.82]});
	const sk=SKIRT[wall];if(sk&&!o.plain){const b=new WallKit(wall,x0-RX,cut,FW),h=RH*(sk[3]-sk[1]),m=(n,c)=>b.f(...sk,{n:[n,1],c}),z=.028,gap=wk.H.filter(q=>q[3]>=.99).map(q=>[b.X(q[0]),b.X(q[2])]).sort((a,c)=>a[0]-c[0]);b.e=0;let X=0;for(const[a,c]of[...gap,[w,w]]){if(a-X>.02)b.box(X,0,0,a,h,z,{f:m(Math.max(1,Math.round((a-X)/1.2))),nb:1,r:.006});X=c}for(const s of[0,1])b.box(s?w-z:0,0,0,s?w:z,h,d,{m:m(5,[.8,.8,.82]),r:.006});kitEmit(b.v,G.a,{x:RX,z:0},[1,1,1],1,0,1,0,ATL+60,[1,1,1])}
	const F=MD.g['fl_'+fl].f,fu=F.u,T=2.4,Tz=T*F.s[1]/F.s[0];for(let i=0;i*T<w-.01;i++)for(let j=0;j*Tz<d-.01;j++){const a=Math.min(1,(w-i*T)/T),b=Math.min(1,(d-j*Tz)/Tz),mr=fl==='terra'||fl==='vinyl',fx=mr&&i&1,fz=mr&&j&1,U=fu[2]-fu[0],V=fu[3]-fu[1];tq(G,[RX+i*T,0,j*Tz],[T*a,0,0],[0,0,Tz*b],[0,1,0],[fx?fu[2]:fu[0],fz?fu[3]:fu[1]],[(fx?-U:U)*a,0],[0,(fz?-V:V)*b],Q)}
	G.box(RX-.2,-.7,d,RX+w+.2,0,d+.06,'concrete',{bare:1,tint:[.35,.35,.38]});for(const X of[RX-.18,RX+w+.03])G.box(X,-.7,0,X+.15,RH,d+.06,'plain',{bare:1,tint:[.02,.02,.025]});G.box(RX-.14,RH,-.12,RX+w+.14,RH+.04,.02,'plain',{bare:1,tint:[.03,.03,.04]});
	const ex=RX+(o.ex||w/2);G.quad([ex-.75,.012,d-.62],[1.5,0,0],[0,0,.56],[0,1,0],'dwood',{bare:1,tint:[.55,.5,.5]});G.quad([ex-.68,.016,d-.56],[1.36,0,0],[0,0,.44],[0,1,0],'gbrick',{bare:1,tint:[.7,.45,.4]});
	solid(RX-1,-1,RX+w+1,.06,.2);solid(RX-1,d-.02,RX+w+1,d+1,.01);solid(RX-1,-1,RX+.02,d+1,.2);solid(RX+w-.02,-1,RX+w+1,d+1,.2);
	// 家具：n 是第几件，x z 是占地中心（从左墙、后墙量起），a 是朝向；c 为 0 时不挡路
	const put=(n,x,z,a=0,q={})=>{const h=HL[n]||PD_[n]?n:'f_'+k+n,[W,H_,D_]=q.d||(PD_[h]||HL[h].d),c=Math.abs(Math.cos(a)),s=Math.abs(Math.sin(a)),X=(W*c+D_*s)/2-.04,Z=(W*s+D_*c)/2-.04;hull(h,{x:RX+x,z,a,bare:1,...q});if(q.c!==0)solid(RX+x-X,z-Z,RX+x+X,z+Z,Math.min(q.h||H_,3))},
		tube=(x,z,c=COLD,q={})=>{const Z=.75;G.box(RX+x-.62,RH-.42,Z-.05,RX+x+.62,RH-.36,Z+.05,'plain',{glow:q.dim?.7:3.2,tint:c});G.box(RX+x-.66,RH-.36,Z-.09,RX+x+.66,RH-.3,Z+.09,'metal',{bare:1});lamp(RX+x,RH-.7,z+.3,q.r||8.5,c.map(v=>v*(q.k||1.25)),{room:k,...q.o})},
		bulb=(x,z,c=WARM,q={})=>{G.rod([RX+x,RH,z],[RX+x,RH-.75,z],.012,'plain',{n:3,tint:[.05,.05,.05],bare:1});late.push(()=>G.cyl(RX+x,RH-.9,z,'y',.055,.14,'plain',{n:7,glow:4,tint:[1,.8,.5]}));if(q.o&&q.o.cir)cir=q.o.cir;lamp(RX+x,RH-.95,z+.15,q.r||8,c.map(v=>v*(q.k||1.6)),{room:k,...q.o})};
	fn({put,tube,bulb});const n1=G.a.length/VS;for(const f of late)f();RM[k]={w,d,ex,cir,n1,g:new Float32Array(G.a),dd:new Float32Array(D.a),solids:solids.splice(0),wall:0,cold:o.cold};G.a=g0;D.a=d0;solids.push(...s0)}
const W2=Math.PI/2;
__ROOMS__
