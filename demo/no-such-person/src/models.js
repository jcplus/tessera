// ───────────────────────── 单件模型：贴图取自每件物品自己的设计图，坐标是图上的像素
const MD=__MODELS__,ATL=900,CIRI={shop:1,flat:2,cold:3},REAL=new Set('gov school hosp shop paper data flat care food bank site d05'.split(' '));
// 顶点：位置3 法线3 贴图2 面内坐标2 面尺寸2 层1 颜色3 自发光1（负值表示不积雪）
const VS=17;
// 图集上的一个面：a 是起点像素，ex 方向走 du，ey 方向走 dv。层号 = 900 + 回路 +（不积雪 20）
const tq=(M,p,ex,ey,n,a,du,dv,o={})=>{const l=ATL+(CIRI[o.cir]||0)+(o.bare?20:0),t=o.tint||[1,1,1],e=o.e===undefined?1:o.e,w=Math.hypot(...ex),h=Math.hypot(...ey);for(const[A,B]of[[0,0],[0,1],[1,1],[0,0],[1,1],[1,0]]){const R=o.win?[0,0,o.win.all?-1.7:-1.6,1]:[A*w,B*h,-1,1];M.a.push(p[0]+ex[0]*A+ey[0]*B,p[1]+ex[1]*A+ey[1]*B,p[2]+ex[2]*A+ey[2]*B,n[0],n[1],n[2],a[0]+du[0]*A+dv[0]*B,a[1]+du[1]*A+dv[1]*B,...R,l,t[0],t[1],t[2],e)}};
// 单独出图的牌匾、对联、画和告示：贴在墙上，或替换建筑立面上的旧招牌
const SG=MD.s,sg=(k,x,y,z,w,o={})=>{const q=SG[k];if(!q)throw Error('缺图 '+k);const u=q.u,h=o.h||w/q.a;tq(o.M||D,[x-w/2,y,z],[w,0,0],[0,-h,0],[0,0,1],[u[0],u[1]],[u[2]-u[0],0],[0,u[3]-u[1]],{bare:1,e:0,...o});return h};
const PLATE={gov:[0,'s_gov'],school:[2,'s_school'],shop:[0,'s_shop'],hosp:[0,'s_hosp'],paper:[0,'s_paper'],data:[0,'s_data'],flat:[0,'s_flat'],care:[0,'s_care'],food:[0,'s_food'],cold:[0,'s_cold'],bank:[0,'s_bank'],booth:[0,'s_booth'],rail:[0,'s_rail'],site:[0,'s_site']};
// 招牌宽度（米）和用来盖旧字的一块干净墙面（设计图像素）；food 用砖面盖
const PW={gov:2.7,school:2.3,shop:2.3,hosp:3.5,paper:1.7,data:2.4,flat:1.9,care:2.6,food:2.5,cold:3.2,bank:2.9,booth:1,rail:1,site:.9};
const CLEAN={gov:[340,300,640,392],school:[236,515,345,602],shop:[850,330,1040,457],hosp:[100,58,360,106],paper:[323,318,577,372],data:[545,225,640,300],flat:[262,625,337,658],care:[915,282,1110,380],cold:[846,249,998,347],bank:[970,380,1200,505],booth:[150,300,300,398],rail:[120,262,370,360]};
// 能开关的门：门洞在门框图里的位置（比例），叶数，平时开多大
const DOOR={d01:[.08,.18,.97,1,2,0],d02:[.08,.25,.93,.965,2,0],d03:[.07,.12,.93,.97,1,0,-1],d05:[.09,.165,.97,1,2,.17],d06:[.12,.19,.85,.965,1,0,1],d09:[.09,.2,.93,.96,2,.12],d11:[.13,.07,.93,1,2,0],shen:[.07,.195,.93,1,2,1]},DRS={};
const WARM=[1,.62,.3],COLD=[.62,.85,1];
// 建筑：正立面按门窗开洞，招牌、空调、雨棚凸出，瓦面放到坡上，侧立面贴山墙
// 底层按人的身高放高、门按设计图的宽高比放宽：FK 是底层竖向倍数，WD 是不放宽正门的几家
const FK={d01:1.5,d02:1.7,d03:1.37,d05:1.42,d06:1.38,d11:1.4,shen:1.25,gov:1.32,school:1.36,shop:1.16,hosp:1.16,paper:1.2,data:1.22,flat:1.6,care:1.13,food:1.2,cold:1.1,d09:1.48,bank:1.12,site:1.18,booth:1.2,rail:1.15,back:1.25},WD={shop:1,food:1,cold:1,booth:1,rail:1,back:1};
// 窗里的房间：每家用哪几间；没亮灯的窗用后一组，名字后带 + 的是关了灯
const ROOMS={d01:['home bed'],d02:['bed home'],d03:['bed home flat'],d05:['','shade dark'],d06:['home bed','shade dark'],d11:['flat bed home'],shen:['home bed'],gov:['office','office+ dark'],shop:['shop'],hosp:['ward','ward+ ward+ shade'],paper:['paper'],data:['data','data+'],flat:['flat bed home','dark shade flat+'],care:['ward','shade ward+'],cold:['home'],d09:['bed home'],bank:['office','office+ dark'],site:['bed'],school:['class','class+ shade'],food:['food'],booth:['office'],rail:['home']};
const roomOf=(k,i,lit)=>{const L=(ROOMS[k]||[])[lit?0:1];if(!L)return;const q=L.split(' ');return q[Math.floor(H(i*7+3,k.length*13+k.charCodeAt(0)+k.charCodeAt(k.length-1),311)*q.length)].replace('+','')};
function mapXY(k,x,w,o={}){const b=MD.b[k],m=o.m||w,x0=x+(w-m)/2,[w0,w1]=b.w,gh=b.n[1],sy=b.sy,s0=m/(w1-w0),r=b.R[0],k1=FK[k]||1,a=r[0]-8,e=r[2]+8,kd=WD[k]?1:clamp(k1*sy*.79/s0,1,1.5),ko=(w1-w0-(e-a)*kd)/(w1-w0-e+a);
	const up=b.R.filter(q=>q[3]<r[1]+4).map(q=>q[3]),hb=gh-(o.roof||!up.length?b.e:(Math.max(...up)+r[1])/2);
	return{hb,X:v=>x0+s0*(v<=a?(v-w0)*ko:v<=e?(a-w0)*ko+(v-a)*kd:(a-w0+v-e)*ko+(e-a)*kd),Yh:h=>sy*(h<=hb?h*k1:h+hb*(k1-1)),Y:v=>sy*(gh-v<=hb?(gh-v)*k1:gh-v+hb*(k1-1))}}
function bld(k,x,z,w,o={}){
	const b=MD.b[k],d=o.d||7,[gw,gh]=b.n,m=o.m||w,x0=x+(w-m)/2,sy=b.sy,f=b.fu,{X,Y,Yh,hb}=mapXY(k,x,w,o),uk=(f[2]-f[0])/gw,vk=(f[3]-f[1])/gh,U=v=>f[0]+v*uk,V=v=>f[1]+v*vk,Q={cir:o.cir,e:o.e,tint:o.tint},M=G;
	const face=(a,c,e,g,zz,q)=>tq(M,[X(a),Y(c),zz],[X(e)-X(a),0,0],[0,Y(g)-Y(c),0],[0,0,1],[U(a),V(c)],[(e-a)*uk,0],[0,(g-c)*vk],{...Q,...q});
	const strip=(p,ex,ey,n,a,c,e,g,q)=>tq(M,p,ex,ey,n,[U(a),V(c)],[(e-a)*uk,0],[0,(g-c)*vk],{...Q,e:0,...q});
	const bump=([a,c,e,g],D)=>{const xa=X(a),xb=X(e),ya=Y(c),yb=Y(g);face(a,c,e,g,z+D);strip([xa,ya,z],[xb-xa,0,0],[0,0,D],[0,1,0],a,c+1,e,c+5);strip([xa,ya,z],[0,0,D],[0,yb-ya,0],[-1,0,0],a+1,c,a+6,g);strip([xb,ya,z+D],[0,0,-D],[0,yb-ya,0],[1,0,0],e-6,c,e-1,g)};
	const xs=[...new Set([b.w[0],b.w[1],...b.R.flatMap(r=>[r[0],r[2]])])].sort((p,q)=>p-q),ys=[...new Set([b.e,gh,Math.max(b.e,gh-hb),...b.R.flatMap(r=>[r[1],r[3]])])].sort((p,q)=>p-q);
	for(let j=0;j<ys.length-1;j++){let s=null;for(let i=0;i<xs.length;i++){const cx=(xs[i]+xs[i+1])/2,cy=(ys[j]+ys[j+1])/2,open=i<xs.length-1&&!b.R.some(r=>cx>r[0]&&cx<r[2]&&cy>r[1]&&cy<r[3]);if(open){if(s===null)s=xs[i]}else if(s!==null){face(s,ys[j],xs[i],ys[j+1],z);s=null}}}
	const CL_=[];for(const[i_,[a,c,e,g,lit,D]]of b.R.entries()){const xa=X(a),xb=X(e),ya=Y(c),yb=Y(g),H_=yb-ya,dr=DOOR[k]&&b.R[0][0]===a&&b.R[0][1]===c?DOOR[k]:0;
		const real=REAL.has(k)&&yb<2.4&&ya<4.4;const all=WIN[k]&&WIN[k].has(i_),rm_=real||dr?'':roomOf(k,i_,lit),rw_=real||rm_?{real:1}:0;CL_.push({k,id:rm_,door:dr&&!real,xa,xb,ya:yb,yb:ya,z:z-D,lit:o.nolamp?0:lit,cir:o.cir});if(!dr)face(a,c,e,g,z-D,{win:rw_&&{...rw_,all}});else{const p=mix(a,e,dr[0]),q=mix(c,g,dr[1]),r=mix(a,e,dr[2]),s=mix(c,g,dr[3]);face(a,c,e,q,z-D);face(a,q,p,s,z-D);face(r,q,e,s,z-D);if(s<g)face(a,s,e,g,z-D);
			const x1=X(p),x2=X(r),y1=Y(s),y2=Y(q),lw=(x2-x1)/dr[4],zz=z-D;DRS[k]={id:k,x1,x2,y1,y2,z:zz,n:dr[4],side:dr[6]||1,def:dr[5],w:lw,cx:(x1+x2)/2,wz:z,dec:[]}}
		strip([xa,ya,z],[0,0,-D],[0,H_,0],[1,0,0],a-7,c,a-1,g);strip([xb,ya,z-D],[0,0,D],[0,H_,0],[-1,0,0],e+1,c,e+7,g);strip([xa,yb,z-D],[xb-xa,0,0],[0,0,D],[0,1,0],a,g+1,e,g+6);
		if(D<.2&&D>.13)bump([a-9,g,e+9,g+15],.12);
		if(lit&&!o.nolamp){const cold=o.cold||lit===2,big=D>.3;lamp((xa+xb)/2,ya+H_*(big?.45:.55),z+(big?1.6:1.1),big?6.5:4.2,(cold?COLD:WARM).map(v=>v*(big?1:lit===2?.3:.5)),o.cir?{cir:o.cir}:{})}}
	// 招牌在雨棚下面时，雨棚收短、招牌挂到棚沿外，俯看才不会被盖住
	const under=(A,P)=>P[1]>A[3]-12&&P[1]<A[3]+70&&P[2]>A[0]&&P[0]<A[2]&&P[2]-P[0]>150,AD=A=>b.P.some(P=>under(A,P))?Math.min(.32,A[4]):A[4];
	b.P.forEach((r,i)=>{const A=b.A.find(q=>under(q,r)),D_=A?AD(A)+.05:r[4],pl=PLATE[k];if(SKP[k]&&SKP[k].includes(i))return;if(!pl||pl[0]!==i){bump(r,D_);return}
		const roofy=k==='hosp'||k==='food',xa=X(r[0]),xb=X(r[2]),ya=Y(r[1]),yb=Y(r[3]),W=PW[k],H_=W/SG[pl[1]].a,zz=z+(roofy?.34:k==='school'?.5:A?D_:.14)+.02,yt=roofy?yb+H_+.06:(ya+yb+H_)/2,x=(xa+xb-W)/2,cl=CLEAN[k];
		if(k==='food')M.box(xa-.04,yb-.02,z,xb+.04,Y(b.t)+.02,z+.19,'brick');else if(cl){const y0=roofy?b.t:r[1]-3,y1=r[3]+4,x0_=r[0]-4,x1_=r[2]+(k==='bank'?34:4),n=Math.max(1,Math.round((x1_-x0_)/(cl[2]-cl[0]))),dw=(x1_-x0_)/n,zc=z+(roofy?.175:.015);for(let j=0;j<n;j++){const p=X(x0_+j*dw),q=j&1;tq(M,[p,Y(y0),zc],[X(x0_+dw)-X(x0_),0,0],[0,Y(y1)-Y(y0),0],[0,0,1],[U(q?cl[2]:cl[0]),V(cl[1])],[(cl[2]-cl[0])*uk*(q?-1:1),0],[0,(cl[3]-cl[1])*vk],{...Q,e:0})}}
		const D_b=zz-z-.05;sg(pl[1],x+W/2,yt,zz,W,{M,h:H_,cir:o.cir});for(const[p,ex,ey,n]of[[[x,yt,z+.03],[W,0,0],[0,0,D_b+.02],[0,1,0]],[[x,yt,z+.03],[0,0,D_b+.02],[0,-H_,0],[-1,0,0]],[[x+W,yt,zz],[0,0,-D_b-.02],[0,-H_,0],[1,0,0]]])M.quad(p,ex,ey,n,'dwood',{bare:n[1]?0:1})});
	for(const A of b.A){const[a,c,e,g]=A,D=AD(A);const xa=X(a),W=X(e)-xa,H_=Y(c)-Y(g);tq(M,[xa,Y(c),z+.02],[W,0,0],[0,-H_,D],[0,D/Math.hypot(D,H_),H_/Math.hypot(D,H_)],[U(a),V(c)],[(e-a)*uk,0],[0,(g-c)*vk],Q);strip([xa,Y(g),z+D],[W,0,0],[0,-.1,0],[0,0,1],a,g-9,e,g-1)}
	for(const q of[...b.A.map(A=>[...A.slice(0,4),AD(A)]),...b.P])if(Y(q[3])<2.72&&q[4]>.15&&(!PLATE[k]||q!==b.P[PLATE[k][0]])&&!(k==='shop'&&q===b.P[1])){solid(X(q[0]),z,X(q[2]),z+q[4],Math.min(2,Y(q[1])));solids[solids.length-1].hang=1}
	const CR=cellLay(CL_,x0,x0+m,Y(b.e)-.08,k);if(HO[k])HO[k].cy=(CR.find(r=>r.f>1)||{f:99}).f-.06;
	facade(k,x,z,w,o);
	bump([0,b.pl,gw,gh],o.pd||.12);
	if(b.st){const[a,c,e,g]=b.st,n=4;for(let i=0;i<n;i++){const D=.16*(i+1.8),p=c+(g-c)*i/n,q=c+(g-c)*(i+1)/n,h=(i<n-1?Y(p):Y(p));strip([X(a),h,z],[X(e)-X(a),0,0],[0,0,D],[0,1,0],a,p,e,p+6);strip([X(a),h,z+D],[X(e)-X(a),0,0],[0,Y(q)-h,0],[0,0,1],a,p+4,e,q)}}
	// 侧面
	const S_=b.s,su=b.su,sc=d/(S_[3]-S_[2]),kx=(su[2]-su[0])/S_[0],ky=(su[3]-su[1])/S_[1],ye=Y(b.e),ph=k==='cold'?Math.min(S_[1],gh-b.e):S_[1];
	for(const[xx,n]of[[x0-.005,-1],[x0+m+.005,1]])for(const[p,q]of ph>hb+1?[[ph,hb],[hb,0]]:[[ph,0]])tq(M,[xx,Yh(p),z+S_[2]*sc],[0,0,-S_[0]*sc],[0,Yh(q)-Yh(p),0],[n,0,0],[su[0],su[1]+(S_[1]-p)*ky],[S_[0]*kx,0],[0,(p-q)*ky],{...Q,e:0});
	{const c=b.sc,u0=mix(su[0],su[2],c[0]),v0=mix(su[1],su[3],c[1]),du=(su[2]-su[0])*(c[2]-c[0]),dv=(su[3]-su[1])*(c[3]-c[1]),q={...Q,e:0,bare:1},rs=o.roof?(b.e-b.t)*sy:0,run=d/2+.5,yw=o.roof?ye+rs*.5/run-.05:Y(b.t)-.02,yr=ye+rs-.05;
		for(const[xx,n]of[[x0+.012,-1],[x0+m-.012,1]]){tq(M,[xx,yw,z-.01],[0,0,.02-d],[0,-yw,0],[n,0,0],[u0,v0],[du,0],[0,dv],q);if(o.roof)for(const s of[0,1])tq(M,[xx+n*-.006,yw,s?z-d+.01:z-.01],[0,yr-yw,(s?1:-1)*(d/2-.01)],[0,yw-yr-.05,0],[n,0,0],[u0,v0],[du/2,0],[0,dv*Math.min(1,(yr-yw)/yw)],q)}
		tq(M,[x0+m,yw,z-d+.01],[-m,0,0],[0,-yw,0],[0,0,-1],[u0,v0],[du,0],[0,dv],q)}
	if(Y(b.t)>6.8)G.quad([x0+.02,Y(b.e)-.06,z-d],[m-.04,0,0],[0,0,d],[0,1,0],'concrete');
	if(o.roof){const rise=(b.e-b.t)*sy,zm=z-d/2,ov=.5,run=d/2+ov,l=Math.hypot(run,rise),y=ye+rise,W=X(gw)-X(0);
		tq(M,[X(0),y,zm],[W,0,0],[0,-rise,run],[0,run/l,rise/l],[U(0),V(b.t)],[gw*uk,0],[0,(b.e-b.t)*vk],Q);tq(M,[X(0),y,zm],[W,0,0],[0,-rise,-run],[0,run/l,-rise/l],[U(0),V(b.t)],[gw*uk,0],[0,(b.e-b.t)*vk],Q);
		{const c=b.rc,dn=.035;for(const s of[1,-1])tq(M,[X(3),y-dn,zm-s*.02],[X(gw-3)-X(3),0,0],[0,-rise,s*(run-.03)],[0,run/l,s*rise/l],[U(c[0]),V(c[1])],[(c[2]-c[0])*uk,0],[0,(c[3]-c[1])*vk],{...Q,e:0})}
		strip([X(12),ye+.03,z+ov],[X(gw-12)-X(12),0,0],[0,-.14,0],[0,0,1],12,b.e-10,gw-12,b.e+3);strip([X(12),ye-.11,z],[X(gw-12)-X(12),0,0],[0,0,ov],[0,-1,0],12,b.e,gw-12,b.e+8);
		if(k==='cold')for(const xx of[x0,x0+m])for(let i=0;i<6;i++){const q=(i+.5)/6;G.box(xx-.02,ye+rise*i/6,zm-d/2*(1-q),xx+.02,ye+rise*(i+1)/6,zm+d/2*(1-q),'btin')}
		return y}
	const yt=Y(b.t),q=k==='shop'?'brick':'concrete';bump([0,b.t,gw,b.e],.16);G.quad([x0,yt-.3,z-d],[m,0,0],[0,0,d],[0,1,0],'concrete');for(const[a,c,e,g]of[[x0,z-.22,x0+m,z],[x0,z-d,x0+.22,z],[x0+m-.22,z-d,x0+m,z],[x0,z-d,x0+m,z-d+.22]])G.box(a,yt-.35,c,e,yt,g,q);return yt}
// 道具：正面、侧面、俯视三张图围成立体；顶面高低跟着正面轮廓走
const TILE={"wallr": [0.056, 0, 0.944, 1], "wallg": [0.031, 0, 0.972, 1], "hoard": [0.026, 0, 0.97, 1], "rail2": [0.058, 0, 0.942, 1]};
function prop(k,o){const g=MD.g[k],M=o.M||G,F=g[o.face||'f'],{x,z,W}=o,D=o.D||0,y=o.y||0,H_=o.H||F.s[1]/F.s[0]*W,Q={bare:o.bare,tint:o.tint,e:o.e,cir:o.cir},[u0,v0,u1,v1]=F.u,cr=o.crop||TILE[k]||[0,0,1,1],fu=v=>{v=cr[0]+(cr[2]-cr[0])*v;return u0+(u1-u0)*(o.flip?1-v:v)},fv=v=>v0+(v1-v0)*(cr[1]+(cr[3]-cr[1])*v);
	const P=(a,b,c)=>o.turn?[x+c*o.turn,y+b,z-a*o.turn]:[x+a,y+b,z+c],E=(a,b,c)=>o.turn?[c*o.turn,b,-a*o.turn]:[a,b,c],sh=o.back===2?[.45,.45,.5]:o.tint;
	const pc=(l,r,a,b,zz,q)=>tq(M,P(W*l,H_*(1-a),zz),E(W*(r-l),0,0),E(0,-H_*(b-a),0),E(0,0,1),[fu(l),fv(a)],[fu(r)-fu(l),0],[0,fv(b)-fv(a)],{...Q,...q}),hl=o.hole,pic=(a,b,zz,q)=>{if(!hl)return pc(0,1,a,b,zz,q);pc(0,1,a,hl[1],zz,q);pc(0,1,hl[3],b,zz,q);pc(0,hl[0],hl[1],hl[3],zz,q);pc(hl[2],1,hl[1],hl[3],zz,q)};
	const ty=o.ty||0;if(ty){pic(0,ty,-D*(o.up===undefined?.5:o.up));pic(ty,1,0)}else pic(0,1,0);if(o.back)pic(ty,1,-D,{tint:sh,e:0});if(!D)return H_;
	const s=g[o.side||'s'];if(s&&o.sides!==0){const hs=s.s[1]/F.s[1]*H_/(cr[3]-cr[1]),t=ty?1-(1-ty)*H_/hs:0,a=s.u;for(const[e,n]of[[0,-1],[W,1]])tq(M,P(e,hs*(1-t),0),E(0,0,-D),E(0,-hs*(1-t),0),E(n,0,0),[a[0],a[1]+(a[3]-a[1])*t],[a[2]-a[0],0],[0,(a[3]-a[1])*(1-t)],Q)}
	if(o.top===0)return H_;const T=g.t&&o.top!==1?g.t.u:null,N=ty||o.flat?1:16,pr=i=>{if(ty)return H_*(1-ty);if(o.flat)return H_*o.flat;let j=clamp(i,0,15),a=F.t[j|0],b=F.t[Math.min(15,(j|0)+1)],v=mix(a,b,j%1);if(o.flip){j=15-j;a=F.t[j|0];b=F.t[Math.min(15,(j|0)+1)];v=mix(a,b,j%1)}return H_*(1-Math.min(v,.97))};
	for(let i=0;i<N;i++){const a=i/N,b=(i+1)/N,ya=pr(a*16-.5),yb=pr(b*16-.5),l=Math.hypot(yb-ya,W/N),n=E(-(yb-ya)/l,W/N/l,0),p=P(a*W,ya-.004,-D),ex=E(W/N,yb-ya,0),ez=E(0,0,D);
		if(!T)tq(M,p,ex,ez,n,[fu(a),fv(ty+.01)],[fu(b)-fu(a),0],[0,(v1-v0)*.03],{...Q,e:0});else if(o.rot){const q=o.flip?1-a:a,r=o.flip?1-b:b;tq(M,p,ex,ez,n,[T[2],mix(T[1],T[3],q)],[0,(T[3]-T[1])*(r-q)],[T[0]-T[2],0],Q)}else{const c=o.tc||[0,0,1,1];tq(M,p,ex,ez,n,[mix(T[0],T[2],mix(c[0],c[2],a)),mix(T[1],T[3],c[1])],[(T[2]-T[0])*(c[2]-c[0])/N,0],[0,(T[3]-T[1])*(c[3]-c[1])],Q)}}
	return H_}
// 有斜面的整件（车、冰柜）：四面墙按正面图和侧面图的轮廓逐行收放，缓坡处改贴俯视图
function carve(k,o){const g=MD.g[k],M=o.M||G,F=g[o.face||'f'],S=g[o.side||'s'],T=g.t.u,{x,z,W,D,H:h}=o,N=18,[l0,l1]=o.lim||[0,1],Q={tint:o.tint},[a0,b0,a1,b1]=F.u,[c0,d0,c1,d1]=S.u;
	const at=(r,s,j,lo=0,hi=1)=>{const v=i=>clamp(r[clamp(i,0,N-1)][s],lo,hi);return j===0?v(0):(v(j-1)+v(j))/2},X0=j=>at(F.r,0,j)*W,X1=j=>at(F.r,1,j)*W,Z0=j=>-at(S.r,0,j,l0,l1)*D,Z1=j=>-at(S.r,1,j,l0,l1)*D,Y=j=>h*(1-j/N);
	// 俯视图上的一块：x 从 p 到 q，深度从 r（后）到 s（前），四角各有高度
	const top=(p,q,r,s,yp,yq,yr,ys,n,B)=>{const u=p/W,du=(q-p)/W,v=1+r/D,dv=(s-r)/D,ex=[q-p,yq-yp,0],ez=[0,ys-yr,s-r],P=[x+p,yp+(yr-yp)*(yr!==ys?1:0),z+r];if(o.rot)tq(M,P,ex,ez,n,[mix(T[2],T[0],v),mix(T[1],T[3],u)],[0,(T[3]-T[1])*du],[(T[0]-T[2])*dv,0],{...Q,bare:B});else tq(M,P,ex,ez,n,[mix(T[0],T[2],u),mix(T[1],T[3],v)],[(T[2]-T[0])*du,0],[0,(T[3]-T[1])*dv],{...Q,bare:B})};
	for(let j=0;j<N;j++){const ya=Y(j),yb=Y(j+1),dy=yb-ya,va=j/N,B=j<(o.clear||0)?1:0;
		{const za=Z0(j),zb=Z0(j+1),dz=zb-za,l=Math.hypot(dy,dz),n=[0,dz/l,-dy/l];if(dz>-1.4*dy)top(X0(j),X1(j),za,zb,ya,ya,ya,yb,n,B);else tq(M,[x,ya,z+za],[W,0,0],[0,dy,dz],n,[a0,mix(b0,b1,va)],[a1-a0,0],[0,(b1-b0)/N],{...Q,bare:B})}
		{const za=Z1(j),zb=Z1(j+1),dz=zb-za,l=Math.hypot(dy,dz);tq(M,[x+W,ya,z+za],[-W,0,0],[0,dy,dz],[0,Math.max(0,-dz)/l,dy/l],[a1,mix(b0,b1,va)],[a0-a1,0],[0,(b1-b0)/N],{...Q,tint:[.45,.45,.5],e:0})}
		for(const[E,s]of[[X0,-1],[X1,1]]){const xa=E(j),xb=E(j+1),dx=xb-xa,l=Math.hypot(dx,dy),n=[-s*dy/l,Math.max(0,s*dx)/l,0];
			if(s*dx>-1.4*dy)s<0?top(xb,xa,Z1(j),Z0(j),yb,ya,0,0,n,B):top(xa,xb,Z1(j),Z0(j),ya,yb,0,0,n,B);
			else if(s>0&&o.tail)tq(M,[x+xa,ya,z+Z0(j)],[0,0,Z1(j)-Z0(j)],[dx,dy,0],n,[mix(a0,a1,o.tail[0]),mix(b0,b1,va)],[(a1-a0)*(o.tail[1]-o.tail[0]),0],[0,(b1-b0)/N],Q);
			else tq(M,[x+xa,ya,z],[0,0,-D],[dx,dy,0],n,[c0,mix(d0,d1,va)],[c1-c0,0],[0,(d1-d0)/N],{...Q,bare:B})}}
	top(X0(0),X1(0),Z1(0),Z0(0),h-.004,h-.004,0,0,[0,1,0],0);return h}
// 圆的东西：按正面轮廓绕轴转一圈
function lathe(k,o){const g=MD.g[k],M=o.M||G,F=g[o.face||'f'],{x,z,H:h}=o,y=o.y||0,N=o.n||10,W=o.W||F.s[0]/F.s[1]*h,c=o.cx===undefined?.5:o.cx,[u0,v0,u1,v1]=F.u,K=F.r.length,Q={bare:o.bare,tint:o.tint,e:o.e},R=F.r.map(r=>Math.min(o.max||9,o.half?Math.abs((o.half<0?r[0]:r[1])-c):(r[1]-r[0])/2)),at=i=>i<=0?R[0]:i>=K?R[K-1]:(R[i-1]+R[i])/2;
	for(let j=0;j<K;j++){const ra=at(j),rb=at(j+1),ya=y+h*(1-j/K),yb=y+h*(1-(j+1)/K),va=mix(v0,v1,j/K),vb=mix(v0,v1,(j+1)/K);if(ra+rb<.004)continue;for(let i=0;i<N;i++){const a=i/N*TAU,b=(i+1)/N*TAU,m=(a+b)/2,sl=(rb-ra)*W/(h/K),nl=Math.hypot(1,sl),n=[Math.sin(m)/nl,sl/nl,Math.cos(m)/nl],p=(t,r,yy)=>[x+Math.sin(t)*r*W,yy,z+Math.cos(t)*r*W],u=(t,r)=>{const s=Math.sin(t)*r*.97;return mix(u0,u1,c+(o.half?Math.abs(s)*o.half:s))};
		const L=ATL+(o.bare?20:0),t=o.tint||[1,1,1],e=o.e===undefined?1:o.e,v=[[...p(a,ra,ya),u(a,ra),va],[...p(a,rb,yb),u(a,rb),vb],[...p(b,rb,yb),u(b,rb),vb],[...p(b,ra,ya),u(b,ra),va]];for(const q of[0,1,2,0,2,3]){const w=v[q];M.a.push(w[0],w[1],w[2],...n,w[3],w[4],0,0,-1,1,L,...t,e)}}}
	if(o.cap){const T=g.t.u,r=o.cr||W/2;tq(M,[x-r,y+h*o.cap,z-r],[2*r,0,0],[0,0,2*r],[0,1,0],[T[0],T[1]],[T[2]-T[0],0],[0,T[3]-T[1]],Q)}}

// 立体件：由正面、侧面、俯视三张图的轮廓相交做出外皮，各面贴对应的图。x z 是占地中心，a 是正面朝向（0 朝南，按弧度转），d 是宽高深
const HL=__HULLS__,B64=(s,T)=>new T(Uint8Array.from(atob(s),c=>c.charCodeAt(0)).buffer),HC={};
function hull(k,o){if(PT[k])return kitPut(k,o);const h=HL[k],g=MD.g[o.tex||k],M=o.M||G,vn=o.v||{},c=HC[k]||(HC[k]={v:B64(h.v,Uint16Array),i:B64(h.i,Uint16Array),c:B64(h.c,Uint8Array)}),d=o.d||h.d,y0=o.y||0,A=o.a||0,ca=Math.cos(A),sa=Math.sin(A),fl=o.flip?-1:1,lt=o.lean||0,n=h.n,P=c.v,I=c.i,C=c.c,V=q=>g[vn[q]||q],F=V('f'),S=V('s')||F,T=V('t'),BK=V('b'),L=ATL+(CIRI[o.cir]||0)+(o.bare?20:0)+40,e=o.e===undefined?1:o.e,t=o.tint||[1,1,1];
	const pos=i=>[(P[i*3]/4095-.5)*d[0],P[i*3+1]/4095*d[1],(P[i*3+2]/4095-.5)*d[2]],pt=[],N=[],adj=[];for(let i=0;i<P.length/3;i++){pt.push(pos(i));adj.push([])}
	for(let j=0;j<n;j++){const[a,b,q]=[0,1,2].map(r=>pt[I[j*3+r]]),u=b.map((v,r)=>v-a[r]),w=q.map((v,r)=>v-a[r]),m=[u[1]*w[2]-u[2]*w[1],u[2]*w[0]-u[0]*w[2],u[0]*w[1]-u[1]*w[0]];N.push(m);for(let r=0;r<3;r++)adj[I[j*3+r]].push(j)}
	const U=N.map(m=>{const l=Math.hypot(...m)||1;return m.map(v=>v/l)}),uv=(u,q)=>[mix(q.u[0]+.5,q.u[2]-.5,u[0]),mix(q.u[1]+.5,q.u[3]-.5,u[1])],tc=o.tc||[0,0,1,1];
	for(let j=0;j<n;j++){const k_=C[j],nf=U[j],ks=k_===4&&!BK?.5:1;for(const r of fl>0?[0,1,2]:[0,2,1]){const i=I[j*3+r],p=pt[i],X=P[i*3]/4095,Y=P[i*3+1]/4095,Z=P[i*3+2]/4095,s=[0,0,0];for(const q of adj[i])if(U[q][0]*nf[0]+U[q][1]*nf[1]+U[q][2]*nf[2]>.62)for(let w=0;w<3;w++)s[w]+=N[q][w];const l=Math.hypot(...s)||1,nx=s[0]/l*fl,nz=s[2]/l,q=k_===0?uv([X,1-Y],F):k_===4?(BK?uv([1-X,1-Y],BK):uv([X,1-Y],F)):k_===3&&T?uv(h.up?[1-X,1-Z]:[mix(tc[0],tc[2],X),mix(tc[1],tc[3],Z)],T):k_===3?uv([X,1-Y],F):uv([1-Z,1-Y],S),x=p[0]*fl+p[1]*lt;
		M.a.push(o.x+x*ca+p[2]*sa,y0+p[1],o.z-x*sa+p[2]*ca,nx*ca+nz*sa,s[1]/l,-nx*sa+nz*ca,q[0],q[1],0,0,-1,1,L,t[0]*ks,t[1]*ks,t[2]*ks,k_===0?e:0)}}}
// 树：枝条按生长算法预先长好，存成一节一节的管子；树皮取自设计图的树干
const TREES=HL.tree.map(s=>B64(s,Int16Array));
function treeMesh(x,z,s,k,a,o={}){const T=TREES[k%TREES.length],q=MD.g.tree.f,u=q.u,r=q.r[15],cx=mix(u[0],u[2],(r[0]+r[1])/2),hw=(u[2]-u[0])*(r[1]-r[0])*.4,vh=u[3]-u[1],M=o.M||G,c=Math.cos(a),n_=Math.sin(a),L=ATL+60;for(let i=0;i<T.length;i+=8){const g=j=>T[i+j]/4000,R=(X,Y,Z)=>[X*c+Z*n_,Y,-X*n_+Z*c],p=R(g(0),g(1),g(2)),b=R(g(4),g(5),g(6)),ra=g(3),rb=g(7),d=b.map((v,j)=>v-p[j]),l=Math.hypot(...d)||1,w=d.map(v=>v/l),e0=Math.abs(w[1])>.8?[1,0,0]:[0,1,0];let e=[w[1]*e0[2]-w[2]*e0[1],w[2]*e0[0]-w[0]*e0[2],w[0]*e0[1]-w[1]*e0[0]];const el=Math.hypot(...e);e=e.map(v=>v/el);const f=[w[1]*e[2]-w[2]*e[1],w[2]*e[0]-w[0]*e[2],w[0]*e[1]-w[1]*e[0]],N=ra>.12?9:ra>.05?6:ra>.022?4:3,big=ra>.09,v0=big?p[1]/6.4:.38+(i%7)*.01,v1=big?b[1]/6.4:v0+Math.min(.14,l/6.4),V=(m,t)=>{const h=m/N*TAU,n=e.map((v,j)=>v*Math.cos(h)+f[j]*Math.sin(h)),P=t?b:p,ex=t?rb:ra+(big?0:.004),uu=cx+hw*(big?Math.cos(h)*.92:.6*Math.cos(h));M.a.push(x+(P[0]+n[0]*ex)*s,(P[1]+n[1]*ex)*s,z+(P[2]+n[2]*ex)*s,...n,uu,u[3]-1-vh*(t?v1:v0),0,0,-1,1,L,...(o.tint||[1,1,1]),0)};for(let m=0;m<N;m++){V(m,0);V(m+1,1);V(m,1);V(m,0);V(m+1,0);V(m+1,1)}}
	if(k%2===0)for(let i=0;i<22;i++){const h=i/22*TAU*2+H(i,k,5),q=.2+.07*H(i,k,6),y=4.62+.16*H(i,k,7),w=h+.9;M.rod([x+(Math.cos(h)*q+.1)*s,y*s,z+Math.sin(h)*q*s],[x+(Math.cos(w)*q+.1)*s,(y+.05)*s,z+Math.sin(w)*q*s],.02,'dwood',{n:3,bare:1})}}
