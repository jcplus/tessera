
// ───────────────────────── 几何
// 顶点：位置3 法线3 贴图2 面内坐标2 面尺寸2 层1 颜色3 自发光1（负值表示不积雪）
class Mesh{constructor(){this.a=[]}
	quad(p,ex,ey,n,layer,o={}){const w=Math.hypot(...ex),h=Math.hypot(...ey),l=LN[layer],m=l<MATS,t=o.tint||[1,1,1],e=o.glow||(o.bare?-1:0);if(l===undefined)throw Error('缺贴图 '+layer);
		const v=(a,b)=>{const x=p[0]+ex[0]*a+ey[0]*b,y=p[1]+ex[1]*a+ey[1]*b,z=p[2]+ex[2]*a+ey[2]*b;let U=a,V=b;if(m){if(n[1]>.95){U=x/8;V=z/8}else{U=(p[0]+p[2]+a*w)/8;V=(b*h-p[1])/8}U+=o.seed||0}else if(o.uv){U=mix(o.uv[0],o.uv[2],a);V=mix(o.uv[1],o.uv[3],b)}
			this.a.push(x,y,z,n[0],n[1],n[2],U,V,a*w,b*h,o.soft?-1:w,h,l,t[0],t[1],t[2],e)};
		v(0,0);v(0,1);v(1,1);v(0,0);v(1,1);v(1,0)}
	box(x0,y0,z0,x1,y1,z1,mt,o={}){const w=x1-x0,h=y1-y0,d=z1-z0;
		this.quad([x0,y1,z0],[w,0,0],[0,0,d],[0,1,0],o.top||mt,o);this.quad([x0,y1,z1],[w,0,0],[0,-h,0],[0,0,1],o.front||mt,o);
		this.quad([x0,y1,z0],[0,0,d],[0,-h,0],[-1,0,0],mt,o);this.quad([x1,y1,z1],[0,0,-d],[0,-h,0],[1,0,0],mt,o);if(o.back)this.quad([x1,y1,z0],[-w,0,0],[0,-h,0],[0,0,-1],mt,o)}
	cyl(x,y,z,ax,r,len,mt,o={}){const N=o.n||8;const at=(a,t)=>{const c=Math.cos(a)*r,s=Math.sin(a)*r;return ax==='x'?[x+t,y+s,z+c]:ax==='z'?[x+c,y+s,z+t]:[x+c,y+t,z+s]},nn=a=>{const c=Math.cos(a),s=Math.sin(a);return ax==='x'?[0,s,c]:ax==='z'?[c,s,0]:[c,0,s]};
		for(let i=0;i<N;i++){const a=i/N*TAU,b=(i+1)/N*TAU,p=at(a,len),q=at(b,len),s=at(a,0);this.quad(p,q.map((v,k)=>v-p[k]),s.map((v,k)=>v-p[k]),nn((a+b)/2),mt,{soft:1,...o,seed:i*r*TAU/N/8});
			if(ax==='y'){const c=[x,y+len,z];for(const v of[c,p,q])this.a.push(v[0],v[1],v[2],0,1,0,v[0]/8,v[2]/8,0,0,-1,1,LN[mt],...(o.tint||[1,1,1]),o.glow||(o.bare?-1:0))}}}
	wire(a,b,sag=.7,r=.018){let p=a;for(let i=1;i<=8;i++){const t=i/8,q=a.map((v,k)=>mix(v,b[k],t)-(k===1?sag*4*t*(1-t):0));this.quad([p[0],p[1]+r,p[2]],q.map((v,k)=>v-p[k]),[0,-2*r,0],[0,0,1],'plain',{tint:[.05,.05,.06],bare:1});p=q}}
}
Mesh.prototype.rod=function(a,b,r,mt,o={}){const d=b.map((v,k)=>v-a[k]),l=Math.hypot(...d),u=d.map(v=>v/l),s=Math.abs(u[1])>.9?[1,0,0]:[0,1,0],cr=(p,q)=>[p[1]*q[2]-p[2]*q[1],p[2]*q[0]-p[0]*q[2],p[0]*q[1]-p[1]*q[0]];let e=cr(u,s);const el=Math.hypot(...e);e=e.map(v=>v/el);const f=cr(e,u),N=o.n||6,at=i=>e.map((v,k)=>(v*Math.cos(i/N*TAU)+f[k]*Math.sin(i/N*TAU)));for(let i=0;i<N;i++){const p=at(i),q=at(i+1),n=at(i+.5);this.quad(b.map((v,k)=>v+p[k]*r),q.map((v,k)=>(v-p[k])*r),d.map(v=>-v),n,mt,{soft:1,...o})}};
// 斜放的板：中心、半宽、半厚、半深、绕 x/z 的倾角、绕 y 的转角
Mesh.prototype.slab=function(c,h,rx,rz,ry,mt,o={}){const R=v=>{let[x,y,z]=v;[y,z]=[y*Math.cos(rx)-z*Math.sin(rx),y*Math.sin(rx)+z*Math.cos(rx)];[x,y]=[x*Math.cos(rz)-y*Math.sin(rz),x*Math.sin(rz)+y*Math.cos(rz)];return[x*Math.cos(ry)+z*Math.sin(ry),y,-x*Math.sin(ry)+z*Math.cos(ry)]},X=R([1,0,0]),Y=R([0,1,0]),Z=R([0,0,1]);const f=(n,a,ha,b,hb,hn,m)=>this.quad(c.map((v,k)=>v+n[k]*hn-a[k]*ha+b[k]*hb),a.map(v=>v*2*ha),b.map(v=>-v*2*hb),n,m,o),ng=v=>v.map(q=>-q);
	f(Y,X,h[0],ng(Z),h[2],h[1],o.top||mt);f(Z,X,h[0],Y,h[1],h[2],mt);f(X,ng(Z),h[2],Y,h[1],h[0],mt);f(ng(X),Z,h[2],Y,h[1],h[0],mt);f(ng(Z),ng(X),h[0],Y,h[1],h[2],mt)};
const G=new Mesh(),D=new Mesh(),solids=[],lights=[],uses=[],npcs=[];
// 登记一件物体：b 是占地和高；occ 挡住人时会变淡；sw 随风动 [幅度, 支点高, 方向]
const OBJ=[],obj=(b,fn,o={})=>{const g=G.a.length,d=D.a.length,r=fn();OBJ.push({i:OBJ.length+1,b,occ:1,fr:.75,g:[g,G.a.length],d:[d,D.a.length],...o});return r};
const solid=(x0,z0,x1,z1,h=2)=>solids.push([x0,z0,x1,z1,h]);
const lamp=(x,y,z,r,c,o={})=>{const l={x,y,z,r,c,...o};lights.push(l);return l};
const block=(x0,y0,z0,x1,y1,z1,m,o)=>{G.box(x0,y0,z0,x1,y1,z1,m,o);if(y0<1)solid(x0,z0,x1,z1,y1)};
const wa=(x,y,z,w,h,l,o)=>D.quad([x,y+h,z],[w,0,0],[0,-h,0],[0,0,1],l,o);
const fa=(x,z,w,d,l,o={})=>D.quad([x,o.y||.02,z],[w,0,0],[0,0,d],[0,1,0],l,o);
const RED=[1,.2,.12],GRN=[.4,1,.7],SOD=[1,.72,.4];

// ───────────────────────── 小镇布局。地图出图后，只改这一段的数字
const TOWN={x0:-46,x1:46,z0:-38,z1:26,
	roads:[[-46,-4,46,4,'主街'],[-45,-22.2,45,-18,'北街'],[-45,17,45,23,'河堤街'],[-27,-38,-21,23,'学校路'],[3,-18,9,34,'桥头路'],[29.5,-38,34.5,23,'窑厂路']],
	houses:[
	{id:'d01',x:-45,z:-24,w:7,f:1,roof:1,name:'三婶家'},{id:'d02',x:-37,z:-24,w:8,f:1,roof:1,name:'四兄弟家'},
	{id:'d03',x:-20,z:-24,w:8,f:2,name:'铁笼那家'},
	{id:'shen',x:-10,z:-31,w:18,f:1,roof:1,name:'沈家',big:1},
	{id:'d05',x:10,z:-24,w:7,f:1,roof:1,ajar:1,name:'关着灯的一家',dark:1},{id:'d06',x:18.5,z:-24,w:9.5,f:2,name:'老两口家'},
	{id:'d11',x:36,z:-24,w:9,f:2,name:'转钱的那家'},
	{id:'gov',x:-45,z:-4,w:9,f:2,gate:1,name:'便民服务大厅',cold:1},{id:'school',x:-35.5,z:-7,w:8,f:3,name:'中学'},
	{id:'shop',x:-20.5,z:-4,w:7,f:1,gate:1,name:'小卖部',cir:'shop'},{id:'hosp',x:-13,z:-4,w:15.5,f:2,gate:1,name:'镇卫生院',cold:1},
	{id:'paper',x:10,z:-4,w:7.5,f:1,roof:1,name:'纸扎铺'},{id:'data',x:18,z:-4,w:11,f:2,gate:1,name:'数据标注中心',cold:1},{id:'flat',x:35.5,z:-5,w:10,f:4,gate:1,name:'康居小区',cir:'flat'},
	{id:'care',x:-45,z:16,w:10,f:1,roof:1,gate:1,name:'托养中心',cold:1},{id:'d07',x:-34.5,z:16,w:7,f:1,ruin:1,name:'下棋的院子'},
	{id:'food',x:-20.5,z:16,w:8,f:1,gate:1,open:1,name:'面馆'},{id:'cold',x:-12,z:16,w:14.5,f:1,roof:2,shut:1,name:'种子公司冷库',cold:1,cir:'cold'},
	{id:'d09',x:10,z:16,w:8,f:1,roof:1,name:'丢坟的那家'},{id:'bank',x:19,z:16,w:9.5,f:2,d:4.6,gate:1,name:'农信点',cold:1},{id:'site',x:36,z:16,w:9,f:1,roof:2,name:'工棚'}]};
const HO={};
const inR=(x,z,r)=>x>=r[0]&&x<r[2]&&z>=r[1]&&z<r[3];
const PIT=[-46,-3,-41.7,3.2];
function ground(x,z){if(x>56)return null;if(inR(x,z,PIT))return null;if(z>=26&&!(x>=3&&x<9&&z<31))return null;for(const r of TOWN.roads)if(inR(x,z,r))return z>=26?'concrete':'asphalt';if(z>=-7&&z<6||z>=13&&z<26)return'paver';if(x>=-10&&x<8&&z>=-31&&z<-24)return'concrete';if(x<-27&&z>-17&&z<-9)return'field';return'dirt'}
for(let z=-46;z<34;z++){let s=-56,m=ground(-55.5,z+.5);for(let x=-55;x<=57;x++){const k=x<57?ground(x+.5,z+.5):-1;if(k!==m){if(m)G.quad([s,z>=26?.0:0,z],[x-s,0,0],[0,0,1],[0,1,0],m);s=x;m=k}}}
// 路沿与标线
for(const[z,L]of[[-4.2,[[-40,-27.2],[-20.8,29.3],[34.7,46]]],[4,[[-40,-27.2],[-20.8,2.8],[9.2,29.3],[34.7,46]]],[-22.4,[[-45,-27.2],[-20.8,29.3],[34.7,45]]],[-18,[[-45,-27.2],[-20.8,2.8],[9.2,29.3],[34.7,45]]],[16.8,[[-45,-27.2],[-20.8,2.8],[9.2,29.3],[34.7,45]]],[23,[[-45,2.8],[9.2,45]]]])for(const[a,b]of L)for(let x=a;x<b-.1;x+=1.55){const e=Math.min(x+1.5,b);if(H(x*3|0,z|0,201)>.06)G.box(x,0,z,e,.12+.03*H(x|0,z|0,203),z+.22,'concrete')}
for(const X of[-27.2,-21,2.8,9,29.3,34.5])for(const[a,b]of[[-17.8,-4.2],[4.2,16.8]])for(let z=a;z<b-.3;z+=1.55)G.box(X,0,z,X+.2,.12,Math.min(z+1.5,b),'concrete');
{const dash=(x,z,ns,l='mark')=>H(x*7|0,z*7|0,205)>.14&&D.quad(ns?[x+.07,.018,z]:[x,.018,z],ns?[0,0,1.6]:[1.6,0,0],ns?[-.14,0,0]:[0,0,.14],[0,1,0],l,{tint:[.62,.62,.62]});
for(let x=-37;x<44;x+=3.6)dash(x,.4,0);for(let x=-44;x<43;x+=3.6){dash(x,-20.1,0);dash(x,20,0,'markw')}for(const X of[-24,6,32])for(let z=-17;z<17;z+=3.6)if(Math.abs(z)>4.6&&!(X===6&&z<-17))dash(X,z,1);for(const X of[-24,32])for(let z=-35;z<-24;z+=3.6)if(X<0||z>-30)dash(X,z,1)}
// 塌陷坑
{const[a,b,c,d]=PIT,Q={bare:1,tint:[1.5,1.4,1.3]};for(let i=0;i<4;i++){const s=i*.8,y=-i*1.6;G.quad([a,y,b+s],[c-a-s*.7,0,0],[0,-1.6,.8],[0,.4,.9],'strata',Q);G.quad([c-s*.7,y,b],[0,0,d-b],[-.56,-1.6,0],[-1,.2,0],'strata',Q);G.quad([a+s*.4,y,b],[0,0,d-b],[.3,-1.6,0],[1,.2,0],'strata',Q)}
G.box(a,-.32,b-.1,c,-.02,b+.06,'asphalt',{bare:1});G.quad([a,-6.2,b],[c-a,0,0],[0,0,d-b],[0,1,0],'coal',{tint:[.14,.13,.13],bare:1});solid(a-12,b-1,c+.3,d+1,.1);fa(c-.6,-2.6,3,4.4,'hole',{y:.03});
for(let i=0;i<17;i++){const u=H(i,1,211),k=i%3,x=k===0?c+(H(i,2,211)-.7)*.5:a+u*(c-a),z=k===0?b+u*(d-b):k===1?b+(H(i,2,211)-.4)*.5:d+(H(i,2,211)-.6)*.5,s=.35+.55*H(i,3,211);G.slab([x,.02,z],[s,.1,s*.75],k===1?.1+.14*u:k===2?-.16:(u-.5)*.12,k===0?.2:(u-.5)*.16,H(i,4,211)*3,'asphalt',{bare:1})}
for(let i=0;i<9;i++)G.slab([a+.8+H(i,1,213)*4,-3.4+H(i,3,213)*.8,-1.6+H(i,2,213)*3.6],[.55,.12,.4],H(i,4,213)-.5,H(i,5,213)-.5,i,'asphalt',{bare:1});
for(const[p,q]of[[[-44.6,-3.6,.4],[-45.4,-.6,-1]],[[-42.4,-3.8,1.4],[-41.7,-.7,.2]],[[-43.4,-3.8,1.8],[-43.9,-1,1.2]]])G.rod(p,q,.05,'metal',{bare:1});
G.rod([-43.6,-4,1.2],[-41.7,3.9,-1.1],.12,'concrete');G.rod([-41.9,3.3,-.95],[-42.8,3.55,-.3],.05,'metal');G.slab([-42.95,3.5,-.2],[.24,.07,.13],0,.3,.4,'plain',{glow:3,tint:[1,.8,.5],lampId:lights.length});lamp(-42.9,3.1,.1,9,SOD.map(v=>v*1.3),{fl:1})}

const ICEP=[];
const HOPT={shen:{m:14,d:6},bank:{d:4.6}};
function house(h){const{x,z,w}=h,d=h.d||(h.big?6:7),z0=z-d;HO[h.id]=h;h.dx=x+w/2;if(h.ruin)return ruin(h,z0);
	h.h=bld(h.id,x,z,w,{d,roof:h.roof,cir:h.cir,cold:h.cold,e:h.dark?0:h.cold?.75:1,nolamp:h.dark,...HOPT[h.id]});solid(x,z0,x+w,z,h.h);solids[solids.length-1].wall=1;
	if(h.big)solid(h.dx-1.4,z,h.dx+1.4,z+.45,.4);if(h.shut)lamp(h.dx,2.55,z+1.3,8.5,[.28,1.05,.95],{cir:h.cir});if(!h.dark&&h.f===1&&!h.gate&&!h.shut)lamp(h.dx+.9,2,z+.9,5,WARM)}
function redLan(x,y,z,h=.72){obj([x-.4,z-.4,x+.4,z+.4,y+h],()=>lathe('rlan',{x,z,y:y-h*.35,H:h,N:12,bare:1}),{sw:[.09,y+h*.65,-1],occ:0});lamp(x,y+.2,z+.4,3.2,[1,.2,.1])}
// 没顶的红砖院子：墙是一段一段塌的，正面有个豁口，可以走进去
function ruin(h,z0){const{x,z,w}=h,g=MD.g.ruin;const ga=x-.3+(w+.6)*.442,gb=x-.3+(w+.6)*.613;for(const s of[[x-.3,z-.35,ga,z,1.4],[gb,z-.35,x+w+.3,z,1.1],[x,z0,x+w,z0+.35,2.6],[x,z0,x+.35,z,1.8],[x+w-.35,z0,x+w,z,1.8]])solid(...s);const R=(p,s)=>H(p*10|0,s,221);
	G.quad([x,.03,z0],[w,0,0],[0,0,z-z0],[0,1,0],'dirt');prop('ruin',{x:x-.3,z,W:w+.6,H:3.6,D:.35,back:2,sides:0,top:1,hole:[.196,.535,.298,.788]});{const W=w+.6,x0=x-.3+W*.196,x1=x-.3+W*.298,y1=3.6*(1-.535),y0=3.6*(1-.788);for(const[a,b,c,d]of[[x0-.01,y0,x0+.07,y1],[x1-.07,y0,x1+.01,y1],[x0,y1-.07,x1,y1+.01],[x0,y0-.01,x1,y0+.06],[(x0+x1)/2-.03,y0,(x0+x1)/2+.03,y1],[x0,y0+(y1-y0)*.68,(x0+x1)/2,y0+(y1-y0)*.68+.05]])G.box(a,b,z-.2,c,d,z-.13,'dwood',{back:1});G.quad([x0,y0,z-.35],[x1-x0,0,0],[0,0,.35],[0,1,0],'brick');for(const[X,n]of[[x0,1],[x1,-1]])G.quad([X,y1,z-(n>0?.35:0)],[0,0,n>0?.35:-.35],[0,y0-y1,0],[n,0,0],'brick')}
	for(let i=0;i<3;i++)prop('ruin',{face:'w',x:x+.1+i*w/3,z:z0+.35,W:w/3,H:2.7,flip:i===1,e:0});G.box(x,0,z0,x+w,2.62,z0+.33,'brick');
	for(const X of[x,x+w-.35])G.box(X,0,z0,X+.35,1.7+.3*R(X,1),z,'brick');for(const[X,n]of[[x-.01,-1],[x+w+.01,1]]){const s=g.s.u,hh=1.7+.3*R(n<0?x:x+w-.35,1),sw=s[2]-s[0],sh=s[3]-s[1];tq(G,[X,hh,z],[0,0,z0-z],[0,-hh,0],[n,0,0],[s[0]+sw*.45,s[1]+sh*.47],[sw*.45,0],[0,sh*.46],{e:0})}
	const c=x+w*.5,q=z-3;solid(c-.6,q-.55,c+.6,q+.55,.7);lathe('rtable',{x:c,z:q,H:.85,half:-1,cx:.5,N:12,cap:.985,cr:.74});for(const[a,b]of[[-1.3,.2],[1.3,.1],[.1,-1.2],[-.2,1.2]])solid(c+a-.2,q+b-.2,c+a+.2,q+b+.2,.4),lathe('rtable',{face:'q',x:c+a,z:q+b,H:.46,N:9});for(let i=0;i<16;i++)G.slab([x+.6+R(i,7)*(w-1.2),.08,z0+.6+R(i,8)*5.6],[.14,.07,.08],0,R(i,9)-.5,i,'brick')}
TOWN.houses.forEach(h=>{const d=h.d||(h.big?6:HOPT[h.id]?.d||7);obj([h.x,h.z-d,h.x+h.w,h.z,0],()=>house(h),{house:h.id});OBJ[OBJ.length-1].b[4]=h.ruin?2.6:h.h});
// 北街后面看不清的几户
for(const[x,z,w]of[[-44,-33,7.5],[12,-33,9],[-19.8,-33,7.5]]){const b=[x,z-4,x+w,z,0];b[4]=obj(b,()=>bld('back',x,z,w,{d:4,roof:1}));solid(x,z-4,x+w,z,2.7)}
for(const[x,z,h]of[[38,-45,15],[42.4,-45.6,10]])lathe('chim',{x,z,H:h,W:h*.24,N:14,bare:1});G.box(35,0,-46,45,4.4,-43.6,'plaster');
// 沈家院子：院墙、铁门、灵棚
{const wr=(a,b,z)=>{const n=Math.max(1,Math.round((b-a)/3.7)),W=(b-a)/n;for(let i=0;i<n;i++)prop('wallr',{x:a+i*W,z:z+.3,W,H:2.1,D:.3,flip:i&1,tc:[.12,0,.86,1]});solid(a,z,b,z+.3,2.1)};wr(-10,-3.2,-24.3);wr(1.2,8,-24.3);
for(const X of[-10,7.7]){for(let i=0;i<2;i++)prop('wallr',{x:X+(X<0?.3:0),z:-24+(X<0?0:-7)+(X<0?-1:1)*i*3.5,W:3.5,H:2.1,D:.3,turn:X<0?1:-1,tc:[.12,0,.86,1]});solid(X,-31,X+.3,-24,2.1)}
for(const X of[-10,6])prop('wallg',{x:X,z:-30.6,W:2,H:2.3,D:.35,crop:[.1,0,.72,1],top:1});
const F=MD.g.gate.f,k=(F.u[2]-F.u[0])/F.s[0];for(const[X,a]of[[-3.2,0],[.6,572]]){const W=.85,H_=2.95,z=-23.75,u=F.u[0]+a*k,v=F.u[1],uw=188*k,vh=F.u[3]-v,S=MD.g.gate.s.u;tq(G,[X,H_,z],[W,0,0],[0,-H_,0],[0,0,1],[u,v],[uw,0],[0,vh]);for(const[e,n]of[[0,-1],[W,1]])tq(G,[X+e,H_,z],[0,0,-W],[0,-H_,0],[n,0,0],[S[0]+(S[2]-S[0])*.13,S[1]],[(S[2]-S[0])*.87,0],[0,S[3]-S[1]]);const T=MD.g.gate.t.u;tq(G,[X-.03,H_-.02,z-W],[W+.06,0,0],[0,0,W+.03],[0,1,0],[T[0]+(T[2]-T[0])*.03,T[1]+3],[(T[2]-T[0])*.15,0],[0,(T[3]-T[1])*.68]);solid(X,-24.6,X+W,-23.75,2.5)}
for(const[X,s]of[[-2.33,1],[.6,-1]])solid(X-.08,-25.7,X+.1,-24.3,1);sg('n_reg',2.05,1.85,-23.95,.82);sg('n_big',3.15,1.8,-23.95,.74);lamp(-1,1.8,-29.5,7,WARM);
const TB=[-4.6,-30.6,2.6,-27.1,4.5];TB.under=1;obj(TB,()=>{const x=-4.6,W=7.2,z=-27.1,D=3.5,H_=4.7,F=MD.g.tent.f.u,S=MD.g.tent.s.u,T=MD.g.tent.t.u,ye=H_*.8,h=T[3]-T[1],w2=(T[2]-T[0])/2;tq(G,[x,H_,z],[W,0,0],[0,-H_,0],[0,0,1],[F[0],F[1]],[F[2]-F[0],0],[0,F[3]-F[1]],{bare:1});const e=(S[3]-S[1])*.2;for(const[X,n]of[[x+.12,-1],[x+W-.12,1]])tq(G,[X,ye,z],[0,0,-D],[0,-ye,0],[n,0,0],[S[0],S[1]+e],[S[2]-S[0],0],[0,S[3]-S[1]-e],{bare:1});
	for(const[a,b,u,du]of[[x,x+W/2,T[0],w2],[x+W/2,x+W,T[0]+w2,w2]])tq(G,[a,a===x?ye:H_-.12,z-D],[b-a,a===x?H_-.12-ye:ye-H_+.12,0],[0,0,D],[a===x?-.25:.25,.97,0],[u,T[1]],[du,0],[0,h*.95],{bare:1});solid(x-.1,z-.2,x+.35,z+.1,1);solid(x+W-.35,z-.2,x+W+.1,z+.1,1);solid(x-.05,z-D,x+.2,z,2.4);solid(x+W-.2,z-D,x+W+.05,z,2.4);solid(x,z-.1,x+1.15,z+.08,2.4);solid(x+W-1.15,z-.1,x+W,z+.08,2.4)},{fr:.05});
	for(const X of[-3.2,-1,1.2]){obj([X-.4,-27.1,X+.4,-26.3,3.8],()=>lathe('wlan',{x:X,z:-26.7,y:2.75,H:1.05,N:12,bare:1}),{sw:[.09,3.8,-1],occ:0});lamp(X,2.6,-26.2,5.4,[1.1,.92,.62])}
lathe('brazier',{x:-6.6,z:-26.6,H:.62,W:.92,N:12,max:.46,cap:.88,cr:.44,bare:1});solid(-7,-27,-6.2,-26.2,.5);lamp(-6.6,.9,-26.6,5,[1,.45,.15],{fl:1,fire:1})}
prop('wood',{x:4,z:-24.95,W:2.6,H:1.05,D:.75});solid(4,-25.7,6.6,-24.95,.6);hull('wreath',{x:5.6,z:-29.35,a:.12,bare:1});hull('wreath',{x:7,z:-29.05,a:-.15,bare:1});solid(5,-30.4,7.5,-29,.5);

// 贴在楼上的东西跟着那栋楼的高度走
const hy=(x,y,z)=>{const h=TOWN.houses.find(h=>!h.ruin&&!h.big&&x>h.x&&x<h.x+h.w&&(z===undefined?h.id===(x>38?'site':x<-27?'school':''):Math.abs(h.z-z)<.3));return h?mapXY(h.id,h.x,h.w,{roof:h.roof,...HOPT[h.id]}).Yh(y/MD.b[h.id].sy):y};
// 路灯、电线杆
const poles=[];// 杆子立在墙外：落点在哪家屋里，就挪到那家门前
const offWall=(x,z)=>{for(const h of TOWN.houses){const d=h.d||(h.big?6:HOPT[h.id]?.d||7);if(x>h.x-.2&&x<h.x+h.w+.2&&z>h.z-d-.2&&z<h.z+.4)return h.z+.5}return z};
const pole=(x,z0,on=1,o={})=>poleAt(x,offWall(x,z0),on,o),poleAt=(x,z,on,o)=>obj([x-.8,z-.3,x+.8,z+1.6,6.5],()=>{for(let i=0;i<4;i++)G.cyl(x,i*1.55,z,'y',.15-i*.012,1.56,'concrete',{n:10});G.cyl(x,0,z,'y',.2,.22,'concrete',{n:10});prop('pole',{x:x-.45,z:z+.14,y:5.45,W:1.25,H:.85,crop:[0,.0,.62,.135],e:0});solid(x-.15,z-.15,x+.15,z+.15,2);if(on){G.box(x-.06,4.6,z,x+.06,4.7,z+1.2,'metal');G.box(x-.16,4.5,z+.9,x+.16,4.64,z+1.5,'plain',{glow:3.4,tint:[1,.8,.5]});lamp(x,4.2,z+1.2,10,SOD.map(v=>v*1.5),{street:1,...o})}poles.push([x,5.8,z])},{occ:0});
for(const x of[-37,-28.5,-13.3,-1.5,9.6,22,35])pole(x,-4.7+(x===-1.5?.1:0),1,x===-13.3?{fl:1}:{});for(const x of[-28.8,-19.5,9,28,35.6])pole(x,-16.6,x!==28);for(const x of[-27.1,-13,9.8,28.6,45.6])pole(x,15.4+(x>9?.2:.2),x!==-13);
for(const[a,b]of[[0,7],[7,12],[12,17]])for(let i=a;i<b-1;i++)obj([Math.min(poles[i][0],poles[i+1][0])-1,poles[i][2]-1,Math.max(poles[i][0],poles[i+1][0])+1,poles[i][2]+1,6.5],()=>{for(const s of[-.38,.38])G.wire([poles[i][0]+s,5.85,poles[i][2]],[poles[i+1][0]+s,5.85,poles[i+1][2]])},{occ:0});
// 树、雪堆、杂物
const tree=(x,z,s=1)=>{solid(x-.25,z-.25,x+.25,z+.25,2);const h=6.4*s,q=Math.abs(x*7+z*3|0);obj([x-1.3*s,z-1*s,x+1.3*s,z+1*s,h*.9],()=>treeMesh(x,z,s,q,H(q,2,3)*TAU),{sw:[.016,1.2,1],tree:1})};
[[-38,6.8],[-30,7.5],[-17,7],[-9,8],[0,6.9],[13,7.6],[20,7],[26,8],[38,7.4],[43,8.5],[-43.4,-14.6],[-17,-12.6],[-7,-14],[13,-13],[24,-13.5],[38,-13],[-39.5,24.6],[-17,24.7],[-6,24.8],[13,24.7],[24,24.8],[38,24.6],[-41,-33],[14,-34],[42,-33]].forEach(([x,z],i)=>tree(x,z,.85+H(i,1,3)*.5));
const pile=(x,z,r,m='snow')=>{const K=8,N=22,hh=r*.52,F=(k,a)=>{const s=k/K,q=Math.sin(a*2+x)*.1+Math.sin(a*3+z)*.08+Math.sin(a*5+x*z)*.05,R=r*s*(1+q),px=x+Math.cos(a)*R,pz=z+Math.sin(a)*R*.72,lump=.16*Math.sin(px*3.1+z)*Math.cos(pz*3.7+x)+.09*Math.sin(px*7.3)*Math.sin(pz*6.7+r);return[px,Math.max(0,hh*(1-s*s)*(1-.25*s)*(1+lump*2.2))-.01*(k===K),pz]},P=[];for(let k=0;k<=K;k++)for(let a=0;a<N;a++)P.push(F(k,a/N*TAU));
	const nr=(k,a)=>{const p=F(Math.min(K,k+.5),a),q=F(Math.max(0,k-.5),a),u=F(Math.max(.5,k),a+.15),v=F(Math.max(.5,k),a-.15),A=p.map((c,i)=>c-q[i]),B=u.map((c,i)=>c-v[i]),n=[B[1]*A[2]-B[2]*A[1],B[2]*A[0]-B[0]*A[2],B[0]*A[1]-B[1]*A[0]],l=Math.hypot(...n)||1,s=n[1]<0?-1:1;return k?n.map(c=>c/l*s):[0,1,0]};
	const put=(k,a)=>{const p=P[k*N+a%N],n=nr(k,a/N*TAU);G.a.push(...p,...n,p[0]/2.4,p[2]/2.4,0,0,-1,1,LN[m],1,1,1,0)};for(let k=0;k<K;k++)for(let a=0;a<N;a++){for(const[c,d]of[[k,a],[k+1,a+1],[k+1,a]])put(c,d);if(k)for(const[c,d]of[[k,a],[k,a+1],[k+1,a+1]])put(c,d)}
	if(r>.8)solid(x-r*.7,z-r*.6,x+r*.7,z+r*.6,.5)};
[[-31,4.9,1],[-11,5.1,1.2],[15,5,.9],[27.6,5.2,1.2],[-14,-17.4,1],[16,-17.2,1.1],[-42,24.4,1.2],[27,24.3,1.1],[43.5,-17.4,1]].forEach(v=>pile(...v));pile(17,-16.6,1.1,'coal');
// 矮院墙，街南侧
const low=(x0,x1,z,m='brick',h=1.1,whole)=>{const g=m==='brick',H0=g?h+.12:h+.3,nat=H0*(g?1.75:1.54),n=Math.max(1,Math.round((x1-x0)/nat)),W=(x1-x0)/n;solid(x0,z,x1,z+.3,h);obj([x0,z,x1,z+.3,H0],()=>{for(let i=0;i<n;i++){const k=H(i,x0*3+z|0,233),x=x0+i*W,part=W<nat*.75,o={x,z:z+.3,W,D:.3,flip:H(i,z|0,234)>.5};if(!whole&&k<.18){prop(g?'wallr':'wallg',{...o,H:H0*.5,crop:[0,.5,1,1],top:1});for(let q=0;q<5;q++)G.slab([x+H(q,x|0,235)*W,.1,z+.5+H(q,z|0,237)*.5],[.16,.09,.1],0,H(q,3,239)-.5,q,m)}else prop(g?'wallr':'wallg',{...o,H:H0,crop:part?[.15,0,.15+Math.min(.8,W/nat),1]:0,...(g?{tc:[.12,0,.86,1]}:{top:1})})}},{fr:.1})};
low(-20.5,-9,6.2);low(-3,2.5,6.2);low(10,17,6.2,'brick',1.1,1);low(35,45.6,6.2,'brick',1.1,1);low(-39.5,-27.5,6.2,'gbrick',1.1,1);low(19.5,29,6.2,'gbrick');low(-20.8,-11,-17.4,'gbrick',.9);low(9.5,14.5,-17.4,'gbrick',.9);low(18.6,27,-17.4,'brick',.9);low(35,41,-17.4,'brick',.9);low(-5.5,2.6,-17.4,'brick',.9);
low(-44.5,-27.5,-17.5,'gbrick',.6);
for(const[a,b]of[[-45,3],[9,46]]){const n=Math.round((b-a)/2.7),W=(b-a)/n;for(let i=0;i<n;i++)prop('rail2',{x:a+i*W,z:25.65,W,H:1.15,D:.3,back:2});solid(a,25.3,b,26,1)}
for(let[k,x,y,z,w]of[['b_yi',-.2,3.5,-3.93,4],['b_safe',40.4,3.95,16.12,5],['b_gao',-31.5,5.45,-6.3,4.8]])y=hy(x,y),obj([x-w/2,z-.05,x+w/2,z+.05,y],()=>sg(k,x,y,z,w),{sw:[.05,y,-1],occ:0});
// 矮墙上的告示。海报比墙高一点，露出来的部分钉在木板上
const post=(k,x,z,y=1.12,w=.72)=>{const h=w/SG[k].a;if(y>1.2)G.box(x-w/2-.05,y-h-.05,z-.09,x+w/2+.05,y+.05,z-.02,'dwood');sg(k,x,y,z,w)};
// 海报都贴在街上看得见的墙面
const wl=(k,x,y,z,w)=>sg(k,x,hy(x,y,z),z,w);
wl('h_film',-14.25,2.6,-3.95,.95);wl('h_loan',28.55,2.05,-3.95,.8);wl('n_open',25.35,2.05,-3.95,.72);wl('h_blood',-12.46,2.25,-3.95,.82);wl('n_find',-8.7,2.05,-3.95,.68);wl('n_find',36.5,2,-4.95,.68);
wl('n_open',-19.62,2.15,-23.95,.62);wl('n_find',10.7,2.1,-23.95,.62);wl('n_find',36.6,2.05,-23.95,.62);wl('h_job',36.65,2.3,16.05,.9);wl('n_find',22,2.1,16.05,.66);wl('h_fraud',19.55,2.15,16.05,.8);
post('h_top',-34.75,-5.6,1.95,1.05);post('n_teach',-33.75,-5.6,1.8,.68);
// 门上的对联、门神和福字
const door=(id,k,o={})=>{const h=HO[id],b=MD.b[id],r=b.R[0],{X,Y}=mapXY(id,h.x,h.w,{roof:h.roof,...HOPT[id]}),z=h.z+.03,xl=X(r[0]),xr=X(r[2]),yt=Y(r[1]),H_=1.62*Math.min(1.35,FK[id]);if(k){const L=SG[k+'0'],T=SG[k+'1'],Q=SG[k+'2'];sg(k+'0',xl-.24,yt-.02,z,H_*Q.a);sg(k+'2',xr+.24,yt-.02,z,H_*Q.a);const W=Math.min(xr-xl+.1,1.5);sg(k+'1',(xl+xr)/2,yt+W/T.a+(o.dy||.04),z+(o.dz||0),W)}if(o.gods&&DRS[id]){const d=DRS[id];for(const i of[0,1]){const w=d.w*.84,q=SG['p_shen'+i];d.dec.push(['p_shen'+i,(i+.5)/2,d.y2-.12,w,w/q.a])}}else if(o.gods){const w=(xr-xl)*.4,z2=h.z-(r[5]||.16)+.03;sg('p_shen0',xl+(xr-xl)*.26,yt-.35,z2,w);sg('p_shen1',xl+(xr-xl)*.74,yt-.35,z2,w)}if(o.fu&&DRS[id])DRS[id].dec.push(['p_fu',.5,yt-.45,.6,.6/SG.p_fu.a]);else if(o.fu)sg('p_fu',(xl+xr)/2,yt-.45,h.z-(r[5]||.16)+.03,.6)};
door('d01','c_red',{gods:1,dz:.5});door('d02','c_old',{dz:.24});door('d09','c_white',{dz:.24});door('shen','c_white');door('d06','',{fu:1});door('d11','',{fu:1});door('d05','c_old',{dz:.02});
// 核酸亭、长椅、电动车、垃圾桶、冰柜
const booth=(x,z,w=2.2)=>{const b=[x,z-1.2,x+w,z,0];b[4]=obj(b,()=>bld('booth',x,z,w,{d:1.2,pd:.04}));solid(x,z-1.2,x+w,z,2.5)};booth(24.8,5.4);
const bench=(x,z)=>{hull('bench',{x:x+.87,z:z+.15,tc:[0,.5,1,.84]});solid(x,z-.2,x+1.76,z+.5,.45)};bench(-10.5,4.7);bench(20.5,4.7);bench(-31,23.7);
const bike=(x,z,t=[1,1,1])=>{hull('ebike',{x,z:z+.05,a:-Math.PI/2+(H(x*9|0,z*9|0,5)-.5)*.7,tint:t,bare:1});solid(x-.7,z-.25,x+.7,z+.35,.8)};
hull('freezer',{x:-14.45,z:-3.4});solid(-15.1,-3.7,-13.8,-2.95,1.1);
hull('stove',{x:-13.28,z:17.45,d:[1.3,1.3,.92]});solid(-13.9,17.1,-12.65,17.9,.95);lamp(-13.4,.6,18.4,2.6,[1,.45,.15],{fl:1,fire:1});
redLan(18.6,1.9,16.75);G.box(18.4,2.75,16,18.9,2.8,16.8,'metal');
for(let i=0;i<2;i++)prop('hoard',{x:35.05,z:-4.5-i*4.25,W:4.25,H:2.6,turn:1,D:.24,top:1,back:2});solid(34.95,-13,35.07,-4.5,2.5);
bike(-9.5,-2.9);bike(-18.7,17.6,[1,1.1,.9]);bike(41.5,-3.8,[.7,.9,1.3]);bike(20.4,-2.9,[.75,1.2,1.1]);bike(-42,17.3,[.8,.8,.85]);
const bin=(x,z,t)=>{hull('bin',{x:x+.3,z:z+.25,a:(H(x*5|0,z*5|0,7)-.5)*.9});solid(x,z,x+.6,z+.55,1)};bin(28.2,-3.3,[.2,.4,.3]);bin(28.2,-2.5,[.2,.3,.5]);bin(-20.4,24.2,[.2,.4,.3]);bin(9.6,-17.1,[.25,.27,.28]);
// 纸扎铺门口三个纸人与花圈
for(const[x,z]of[[10.6,-3.3],[11.3,-3.2],[16.8,-3.3]])hull('wreath',{x,z:z-.05,a:(x-13.6)*-.05,bare:1});solid(10,-3.6,12,-3.1,1.5);solid(16.2,-3.6,17.4,-3.1,1.5);
// 面包车
{const x=-10.8,z=3.2;obj([x,z-.9,x+4.6,z+.9,2.1],()=>hull('van',{x:x+2.3,z,d:[1.85,2.1,4.6],a:-Math.PI/2}),{fr:.1});solid(x,z-.9,x+4.6,z+.9,1.5);lamp(x-1.6,.8,z,6,[1,.9,.65])}
// 麦地坟头
lathe('grave',{x:-39.5,z:-15.3,H:1.15,W:2.6,half:1,cx:.52,N:14});{const u=MD.g.grave.f,k=(u.u[2]-u.u[0])/u.s[0];tq(G,[-39.85,1.2,-14.65],[.42,0,0],[0,-1.05,0],[0,0,1],[u.u[0]+276*k,u.u[1]],[104*k,0],[0,(u.u[3]-u.u[1])*.8])}solid(-40.3,-16,-38.7,-14.6,.5);lamp(-38.9,.5,-14.5,3.6,[1,.5,.2],{fl:1});
// 铁笼（三号门侧）
prop('cage',{x:-14.7,z:-22.35,W:2.2,H:1.85,D:1.5,back:2,top:'t',flat:.93});solid(-14.6,-23.8,-12.6,-22.3,1.9);
// 棋桌
hull('chess',{x:-31.1,z:18.6,d:[1.2,.82,1]});for(const[x,a]of[[-32.09,.1],[-30.19,-.2]])hull('chessq',{x,z:18.6,a,tex:'chess',v:{f:'q',s:'qs',t:'qt'}});solid(-31.6,18.2,-30.6,19,.62);
// 医院自动取款机一样的叫号机、配电箱
hull('queue',{x:29.02,z:-4.2});solid(28.55,-4.6,29.5,-3.9,1.7);

// ── 六处封死的出口
// 1 西：塌陷
for(const[x,z]of[[-40.4,-2.3],[-40,.4],[-40.5,3]])hull('barr',{x:x+.97,z:z+.05,a:(H(x*9|0,z*9|0,11)-.5)*.3,bare:1,tex:'barr'});for(const[x,z]of[[-40.4,-2.3],[-40,.4],[-40.5,3]])solid(x,z-.1,x+1.95,z+.12,2);solid(-39.62,-2.3,-39.5,3.4,1);solid(37.65,3.75,38.4,4.12,1.2);solid(37.65,-4.75,38.4,-4,1.2);solid(33.8,-31,35.4,-30.5,2.4);solid(18.35,16,18.85,17.05,2.2);solid(-35.45,-5.75,-33.35,-5.5,2);G.box(-37.95,0,-4.42,-37.87,1.75,-4.34,'dwood');sg('n_mine',-37.9,1.75,-4.31,.8);solid(-38.1,-4.5,-37.7,-4.3,1.2);lamp(-39.4,1.6,1.4,6,[1,.5,.1],{blink:1});
// 2 东：铁皮围挡
for(let i=0;i<4;i++)prop('hoard',{x:45.6,z:-7+i*4.05,W:4.05,H:2.8,turn:-1,D:.1,sides:0,top:1});solid(45.6,-7,45.8,9.2,2.7);for(let i=0;i<4;i++){const z=-6+i*4;G.rod([44.6,0,z+.5],[45.6,1.9,z+.5],.05,'rust')}for(const z of[-4.05,4.1])prop('cross',{x:37.76,z,W:.5,H:1.12,crop:[.2,.67,.46,1],D:.32,top:1,sides:0,back:2});for(let i=0;i<9;i++){const a=H(i,1,241)*3,x=41.6+H(i,2,241)*3.6,z=-1.2+H(i,3,241)*6;G.slab([x,.03,z],[.2,.008,.14],(i%4===0)*.35,0,a,'plain',{tint:[.86,.83,.74],bare:1})}for(let i=0;i<5;i++){const u=SG.n_open.u;tq(D,[45.55,1.3+H(i,1,243)*.9,5.4-i*2.1],[0,0,-.55],[0,-.72,0],[-1,0,0],[u[0],u[1]],[u[2]-u[0],0],[0,u[3]-u[1]],{bare:1,e:0})}
booth(40,-2.4,2.1);lamp(41,1.7,-1.4,6,WARM);
// 3 南：断桥
G.box(3,.0,26,3.25,1,31.4,'concrete');G.box(8.75,0,26,9,1,30.2,'concrete');solid(3,26,3.3,34,1);solid(8.7,26,9,34,1);solid(2,30,10,36,.1);G.box(3,-3,26,9,-.05,27,'concrete');G.box(3.6,-3.4,29.2,8.4,-.05,30.2,'concrete');
G.box(3,-.35,30.7,9,-.01,31,'concrete');for(let i=0;i<10;i++)G.slab([3.3+i*.6,-.08,31+.25*H(i,1,283)],[.34,.13,.25+.2*H(i,2,283)],.15*H(i,3,283),0,H(i,4,283)-.5,'concrete');
G.slab([4.4,-1.05,31.9],[1.3,.2,1.3],.75,-.2,.1,'concrete');G.slab([7.2,-1.2,32.2],[1.4,.2,1.1],.9,.25,-.2,'concrete');G.slab([.4,-1.6,29.6],[1.25,.45,.85],.06,-.1,.35,'concrete');for(let i=0;i<9;i++){const x=3.5+i*.62;G.rod([x,-.12,31.1],[x+(H(i,1,251)-.5)*.3,.05+H(i,2,251)*.4,31.8],.025,'rust',{n:4,bare:1})}for(let z=26.6;z<31;z+=1.5)for(const X of[3,8.75])G.box(X-.03,1,z,X+.28,1.22,z+.28,'concrete');
for(let i=0;i<3;i++)hull('barr',{x:4.16+i*1.83,z:26.7,d:[1.83,1.92,.42],a:(i-1)*-.08,bare:1});solid(3.3,26.6,8.7,26.75,1);
G.wire([8.9,.9,28.6],[12.6,-1.5,31],.1,.05);
// 4 北：铁道口，停着不走的货车
{for(const z of[-40.2,-39])G.box(-56,.1,z,56,.22,z+.08,'metal');for(let x=-50;x<50;x+=1.1)G.box(x,0,-40.6,x+.4,.1,-38.5,'dwood');for(let i=0;i<9;i++){const x=-52+i*12;hull('wagon',{x:x+5.9,z:-39.7,d:[2.6,4.2,11.8],a:-Math.PI/2,tint:i%2?[.85,.85,.85]:[1,1,1]})}
solid(-56,-42,56,-37.4,3);block(-27,.85,-35.2,-21,1,-35.05,'red');D.quad([-27,1.05,-35.03],[6,0,0],[0,-.26,0],[0,0,1],'stripe');D.quad([-21,1.25,-36.3],[-6,-.5,.6],[0,-.24,0],[0,0,1],'stripe');solid(-27,-37.4,-21,-35,1);for(const[X,k]of[[-27.25,1],[-20.95,2]]){hull('cross',{x:X+(k===1?.18:-.18)*2.55,z:-35.08,flip:k===2,bare:1});solid(X-.2,-35.35,X+.25,-34.9,.9);for(const q of[-.44,.44]){G.cyl(X+q,2.42,-34.97,'z',.1,.06,'plain',{n:9,glow:2.6,tint:[1,.1,.06],bare:1});lamp(X+q,2.3,-34.4,5.6,RED,{alt:q<0?1:2})}}sg('s_rail',-24,1.5,-34.99,2.2);
for(let i=0;i<70;i++)G.slab([-34+H(i,1,261)*20,.06,-37.9+H(i,2,261)*.9],[.16,.1,.13],H(i,3,261)-.5,H(i,4,261)-.5,i,'gbrick');
obj([-31.4,-37.2,-28.6,-35.4,3],()=>bld('rail',-31.4,-35.4,2.8,{d:1.8,pd:.05}));solid(-31.4,-37.2,-28.6,-35.4,2.4)}
// 5 东北：窑渣塌方
for(let i=0;i<70;i++){const z=-37.6+H(i,2,31)*5,x=28.4+H(i,1,31)*7.6,s=.25+H(i,3,31)*.5;if(x>33&&z>-33.5)continue;G.slab([x,Math.min(1.9,Math.max(.1,(-31.6-z)*.5))+.1,z],[s*1.1,s*.42,s*.7],H(i,5,31)*1-.5,H(i,6,31)*1-.5,i,H(i,4,31)>.6?'gbrick':H(i,4,31)>.3?'concrete':'brick')}pile(32,-36,4,'dirt');pile(30.6,-34.2,2.4,'dirt');pile(34,-35.6,2.2,'dirt');G.cyl(30.8,0,-32.4,'y',1.5,.55,'dirt',{n:10});G.cyl(30.6,0,-32.6,'y',1,1,'dirt',{n:9});solid(27,-40,37,-31.3,2);prop('kgate',{x:31.7,z:-31.6,W:5,H:2.95,D:.3,sides:0,top:1,back:2});
for(let i=0;i<46;i++){const u=H(i,1,273),v=H(i,2,273),x=29.6+u*5.4,z=-33.4+v*2.6;G.slab([x,Math.max(.08,(-31.2-z)*.45+.1),z],[.24+.12*H(i,3,273),.11,.15],H(i,4,273)-.5,H(i,5,273)-.5,i,H(i,6,273)>.45?'brick':'gbrick')}G.cyl(34.6,0,-31.5,'y',.9,.28,'dirt',{n:9});G.cyl(33.6,0,-31.7,'y',.7,.42,'dirt',{n:9});lamp(35.3,3.4,-30.2,7,SOD.map(v=>v*1.1));G.cyl(36.3,0,-30.6,'y',.1,4.2,'concrete',{n:7});G.box(35.2,3.9,-30.5,36.3,3.98,-30.4,'metal');G.box(35.05,3.75,-30.6,35.55,3.88,-30.3,'plain',{glow:3,tint:[1,.8,.5]});solid(36.1,-30.8,36.5,-30.4,2);solid(29.7,-30.7,32.5,-30.3,1);
for(let i=0;i<26;i++){const e=i<13,x=e?47.5+H(i,1,71)*7:-55+H(i,1,71)*7,z=-22+H(i,2,71)*44;treeMesh(x,z,.92+H(i,3,71)*.35,i,i*1.7)}
// 6 河：薄冰
G.quad([-56,-1.9,26],[112,0,0],[0,0,22],[0,1,0],'ice',{bare:1,tint:[2.5,2.5,2.5]});for(let i=0;i<34;i++){const x=-50+i*3+H(i,1,281)*2;if(x>1&&x<10)continue;G.slab([x,-1.86,27+H(i,2,281)*.9],[1+H(i,3,281),.07,.45+H(i,4,281)*.5],0,0,H(i,5,281)*.8-.4,'snow',{bare:1,tint:[.55,.6,.72]})}G.quad([-56,0,26],[59,0,0],[0,-2,.4],[0,.2,.98],'gbrick');G.quad([9,0,26],[47,0,0],[0,-2,.4],[0,.2,.98],'gbrick');
hull('boat',{x:-23.5,z:28.2,y:-1.95,a:-1.42});fa(-19,28.4,7.5,4.6,'blob',{y:-1.88});for(const[a,b,c,d]of[[-40,30.5,13,7],[-13,30,12,7],[14,29.5,15,7],[33,31,12,6]])fa(a,b,c,d,'blob',{y:-1.885});for(let i=0;i<8;i++)ICEP.push({x:-19.89+i*.46+(i&1)*.05,y:-1.865,z:27.13+i*.29+(i&1)*.24,fx:.846,fz:.533,s:i&1?1:-1,l:'fsnow',t:0,life:1e12});
// 其余边界：连着的院墙与山坡
solid(-56,-40,-45.4,26,3);solid(45.8,-40,56,26,3);solid(-56,25.6,3,40,.01);solid(9,25.6,56,40,.01);
low(-45.4,-45.2,-17.5);const edgeW=(x,a,b,t)=>{const n=Math.round((b-a)/3),W=(b-a)/n;for(let i=0;i<n;i++)prop('wallg',{x:x,z:t>0?b-i*W:a+i*W,W,H:2.2,D:.35,turn:t,top:1});solid(Math.min(x,x-.35*t),a,Math.max(x,x-.35*t),b,2)};edgeW(-45.35,-24,-17.4,1);edgeW(-45.35,17,25.6,1);edgeW(45.25,-24,-7,-1);edgeW(45.25,9,25.6,-1);
for(const[a,b]of[[-29,-27],[-21,-20],[-12,-10],[8,10],[17,18.5],[28,29.5],[34.5,36]])low(a,b,-24.6,'gbrick',1.8,1);
for(const[a,b,z]of[[-36,-35.5,-6],[-27.5,-27,-6],[-21,-20.5,-6],[-13.5,-13,-6],[2.5,3,-6],[9,10,-6],[17.5,18,-6],[34.5,35.5,-6],[-28,-27,15],[-21,-20.5,15],[-12.5,-12,15],[2.5,3,15],[9,10,15],[18,19,15],[28.5,29.5,15],[34.5,36,15]])low(a,b,z,'gbrick',1.8,1);

// ───────────────────────── 沈家屋里（与小镇分开放在东面）
const IN={x0:62,x1:92,z0:0,z1:10,hall:[70,84],kit:[62,70],back:[84,92]};
{const m='floor';G.quad([62,0,0],[30,0,0],[0,0,10],[0,1,0],m,{bare:1});G.box(61.8,-.6,10,92.2,0,10.2,'concrete',{bare:1});
const W=(a,b)=>{G.quad([a,3.6,0],[b-a,0,0],[0,-3.6,0],[0,0,1],'wall');G.box(a,0,0,b,1.05,.05,'gplaster',{tint:[.62,.78,.7],bare:1});G.box(a,1.05,0,b,1.12,.07,'dwood',{bare:1})};W(62,92);solid(61,-1,93,.12,3);solid(61,10,93,11,.1);solid(61,-1,62,11,3);solid(92,-1,93,11,3);
G.quad([62,3.6,10],[0,0,-10],[0,-3.6,0],[1,0,0],'wall');G.quad([92,3.6,0],[0,0,10],[0,-3.6,0],[-1,0,0],'wall');
for(const X of[70,84]){block(X-.12,0,0,X+.12,3.6,4.2,'wall',{bare:1});block(X-.12,0,6.6,X+.12,1,10,'wall',{bare:1});G.box(X-.16,2.85,4.2,X+.16,3.6,6.6,'wall',{bare:1})}
// 灵堂
prop('drape',{x:73.8,z:.16,W:6.4,H:3.55,bare:1});
prop('coffin',{face:'s',x:75.9,z:1.9,W:3.6,H:1.54,D:1.2,flip:1,rot:1,side:'f',back:2,bare:1});solid(74.8,.7,79.4,1.9,1.35);
prop('altar',{x:75.6,z:3.1,W:2.8,H:1.52,D:.75,ty:.31,up:.45,top:1,back:2,bare:1,e:1.4});solid(75.6,2.35,78.4,3.1,1.05);
lathe('brazier',{x:77,z:4.1,H:.55,W:.86,N:12,max:.46,cap:.88,cr:.41,bare:1});solid(76.7,3.8,77.3,4.4,.3);
for(const X of[74.6,75.8,77,78.2,79.4])lathe('mat',{x:X,z:6.1,H:.24,W:.86,N:12,cap:.8,cr:.42,bare:1});
hull('rdtable',{x:71.85,z:8.3,d:[1.7,.85,1.4],bare:1});solid(71,7.6,72.7,9,.72);
sg('p_por',77,2.05,2.62,.8);sg('c_hall0',73.35,3.3,.14,2.35*SG.c_hall0.a);sg('c_hall2',80.65,3.3,.14,2.35*SG.c_hall2.a);sg('c_hall1',77,3.62,.24,Math.min(6,.56*SG.c_hall1.a));
sg('p_zao',63.6,3.05,.09,.72);sg('p_cal',69.35,2.35,.09,.62);sg('p_crane',89.1,3,.09,.95);sg('p_fish',90.7,2.9,.09,.85);
for(const X of[70.35,71.75,81.3,82.6])hull('wreath',{x:X+.68,z:.5+(X%2>1?.12:0),bare:1});
// 厨房
prop('kstove',{x:62.2,z:1.4,W:2.9,H:1.9,D:1.1,ty:.45,up:.55,bare:1,e:1.2});solid(62.2,.3,65.1,1.4,.95);lamp(63,.6,2,3,[1,.42,.14],{fl:1,ind:1,fire:1});hull('fridge',{x:67.85,z:.75,bare:1});solid(67.3,.3,68.9,1.2,1.9);hull('rdtable',{x:65.05,z:5.2,d:[2.1,.85,1.3],bare:1});solid(64,4.6,66,5.8,.75);wa(65.3,1.6,.09,1.4,1.2,'win');
// 里屋
prop('bed',{x:88.4,z:3.2,W:3.2,H:1.5,D:2.7,ty:.5,up:.97,tc:[0,.16,1,1],bare:1});solid(88.4,.4,91.6,3.2,.55);prop('ward',{x:84.8,z:1.1,W:1.7,H:2.25,D:.8,bare:1,flat:.98});solid(84.8,.3,86.5,1.1,2.1);hull('phone',{x:87.55,z:7,bare:1});solid(87.1,6.6,88,7.4,.8);wa(86.9,1.5,.09,1,1.2,'win');}
const altar=lamp(77.9,1.75,3.2,11,[1.5,.85,.4],{fl:.3,ind:1});
lamp(76.7,1.6,3.3,5,[1,.4,.2],{fl:.3,ind:1});
const pan=lamp(77,.7,4.6,4.6,[1,.42,.14],{fl:1,ind:1,fire:1});const kitLamp=lamp(65,2.7,4,9.5,[1.1,.85,.5],{ind:1});G.box(64.8,2.9,3.8,65.2,3,4.2,'plain',{glow:3,tint:[1,.8,.5]});const backLamp=lamp(88,2.4,5,7,[.35,.5,.75],{ind:1});

// ───────────────────────── 高度、积雪、室内外
const MX=-60,MZ=-48,MWm=180,MHm=92,MR=5,MW=MWm*MR,MHt=MHm*MR,mapPx=new Uint8Array(MW*MHt*4);
{const hg=new Float32Array(MW*MHt),sn=new Float32Array(MW*MHt),tmp=new Float32Array(MW*MHt);
for(const s of solids){const i0=clamp((s[0]-MX)*MR|0,0,MW),i1=clamp(Math.ceil((s[2]-MX)*MR),0,MW),j0=clamp((s[1]-MZ)*MR|0,0,MHt),j1=clamp(Math.ceil((s[3]-MZ)*MR),0,MHt);for(let j=j0;j<j1;j++)for(let i=i0;i<i1;i++)hg[j*MW+i]=Math.max(hg[j*MW+i],Math.min(s[4],3))}
for(let j=0;j<MHt;j++)for(let i=0;i<MW;i++){const x=MX+(i+.5)/MR,z=MZ+(j+.5)/MR;let a=.95;for(const r of TOWN.roads)if(inR(x,z,r))a=Math.min(a,.42);if(Math.abs(z)<1.2&&x<46)a=.22;for(const r of TOWN.roads)if(r[2]-r[0]<7&&Math.abs(x-(r[0]+r[2])/2)<.9&&z>r[1]&&z<r[3])a=.3;if(z>-31&&z<-24&&x>-10&&x<8)a=.5;for(const h of TOWN.houses)if(!h.big&&Math.abs(x-h.dx)<1.2&&z>h.z&&z<h.z+3)a=.35;if(x>58)a=0;sn[j*MW+i]=a}
const blur=(a,r)=>{for(let q=0;q<2;q++){for(let j=0;j<MHt;j++)for(let i=0;i<MW;i++){let s=0;for(let d=-r;d<=r;d++)s+=a[j*MW+clamp(i+d,0,MW-1)];tmp[j*MW+i]=s/(2*r+1)}for(let j=0;j<MHt;j++)for(let i=0;i<MW;i++){let s=0;for(let d=-r;d<=r;d++)s+=tmp[clamp(j+d,0,MHt-1)*MW+i];a[j*MW+i]=s/(2*r+1)}}};blur(hg,2);blur(sn,2);
for(let j=0;j<MHt;j++)for(let i=0;i<MW;i++){const k=j*MW+i;mapPx.set([hg[k]/3*255,clamp(sn[k]*255,0,255),MX+i/MR>58?0:255,255],k*4)}}
