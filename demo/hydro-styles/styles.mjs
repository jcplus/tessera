import { camera } from "../../engines/render/live/water-gpu.mjs";

// How each style draws the same water. A style is a chain of passes over the
// layers of the hydro water; the last one gives the picture. `hold` is how many
// drawings a second the style is made of; without it every frame is new.
const ink = hex => `vec3(${[1, 3, 5].map(i => (parseInt(hex.slice(i, i + 2), 16) / 255).toFixed(4)).join(",")})`;

export const COMMON = camera + `
in vec2 uv; out vec4 O;
uniform sampler2D uC,uN,uW,uA,uX,uPrev,uBase,uText,uBubbles,uSurface;
uniform vec2 uRes; uniform float uLift,uPx,uSeconds,uDeep,uSpan,uScale; uniform vec2 uMood;
uniform vec3 uSun;
struct S{vec3 c;float z;vec3 n;float m;vec4 w,a,x;};
S at(vec2 p){vec4 c=texture(uC,p),n=texture(uN,p);if(n.a>1.5)n.xyz=normalize(n.xyz*vec3(uLift,1.,uLift));return S(c.rgb,c.a,n.xyz,n.a,texture(uW,p),texture(uA,p),texelFetch(uX,ivec2(clamp(p,0.,.9999)*vec2(textureSize(uX,0))),0));}
vec3 ray(vec2 p){return normalize(uForward+uRight*(p.x*2.-1.)/uLens.x+uUp*(p.y*2.-1.)/uLens.y);}
float lum(vec3 c){return dot(c,vec3(.299,.587,.114));}
float h21(vec2 p){p=fract(p*vec2(.1031,.11369));p+=dot(p,p.yx+33.33);return fract((p.x+p.y)*p.y*1.7);}
vec2 h22(vec2 p){return vec2(h21(p),h21(p+71.7));}
float vn(vec2 p){vec2 i=floor(p),f=p-i;f=f*f*(3.-2.*f);return mix(mix(h21(i),h21(i+vec2(1,0)),f.x),mix(h21(i+vec2(0,1)),h21(i+1.),f.x),f.y);}
float fbm(vec2 p){float s=0.,a=.5;for(int i=0;i<4;i++){s+=a*vn(p);p=p*2.03+17.3;a*=.5;}return s;}
float puff(vec2 p){vec2 i=floor(p),f=p-i;float d=9.;for(int y=-1;y<2;y++)for(int x=-1;x<2;x++){vec2 g=vec2(x,y),r=g+h22(i+g)-f;d=min(d,dot(r,r));}return 1.-sqrt(d);}
float billow(vec2 p){return puff(p)*.55+puff(p*2.2+3.7)*.28+puff(p*4.6+9.1)*.17;}
vec3 srgb(vec3 c){return pow(clamp(c,0.,1.),vec3(1./2.2));}
vec3 sat3(vec3 c,float k){return mix(vec3(lum(c)),c,k);}
vec3 ramp(float t,vec3 a,vec3 b,vec3 c,vec3 d){t=clamp(t,0.,1.)*3.;return t<1.?mix(a,b,t):t<2.?mix(b,c,t-1.):mix(c,d,t-2.);}
float steps(float v,float n,float soft_){float x=v*n,f=fract(x);return (floor(x)+smoothstep(.5-soft_,.5+soft_,f))/n;}
// the hour and the weather of the scene laid over colours chosen for a clear day
vec3 mood(vec3 c){float l=lum(c);c=mix(c,c*vec3(1.05,.70,.62)+vec3(.15,.03,.05)*(1.-l),uMood.x);return mix(c,mix(vec3(l),c,.5)*vec3(.60,.68,.73),uMood.y);}
// lines where matter or distance breaks (x) and where the surface folds (y)
vec2 ink(vec2 p,float w){
	vec2 e=w*uPx/uRes;S o=at(p);float z=o.z>0.?1./o.z:0.,s=0.,k=0.;
	for(int i=0;i<2;i++){vec2 d=i==0?vec2(e.x,0):vec2(0,e.y);S a=at(p+d),b=at(p-d);
		float za=a.z>0.?1./a.z:0.,zb=b.z>0.?1./b.z:0.,top=max(z,max(za,zb));
		s=max(s,max(step(.6,abs(a.m-o.m)),step(.6,abs(b.m-o.m))));s=max(s,smoothstep(.035,.09,abs(za+zb-2.*z)/max(top,1e-4)));
		if(o.m>.5&&o.m<1.5)k=max(k,max(1.-dot(a.n,o.n),1.-dot(b.n,o.n)));}
	return vec2(s,k);
}
// heaped clouds along the horizon: x how much covers, y how lit
float heap(vec2 p){float c=vn(vec2(p.x*1.15+7.,.3)),d=vn(vec2(p.x*2.9+2.,.7));return c*.62+d*.22-p.y*1.65+(billow(p*vec2(5.,6.5))-.5)*.62-.33;}
vec2 clouds(vec3 r){vec2 p=vec2(atan(r.x,-r.z)*1.25+uSeconds*.0025,r.y*1.15);if(p.y<-.02)return vec2(0);float d=heap(p),k=d-heap(p+vec2(.035*sign(uSun.x),.055));return vec2(smoothstep(.0,.035,d),clamp(.5+k*3.2-.16*smoothstep(.5,.0,d),0.,1.));}
// foam with the net of bubbles taken as a pattern; cut it at about a half
float foamOf(S s){return s.m>1.5?s.w.y*1.05+(s.x.w-.45)*.62*smoothstep(.04,.3,s.w.y):0.;}
float away(S s){return clamp(s.w.z*2.-1.,0.,1.);}   // 0 at the water's edge, 1 out at sea
float rim(S s,float w){return s.m>1.5&&s.w.z<.985?1.-smoothstep(w*.6,w,away(s)+.05*(vn(s.x.xy*22./uSpan*3.+uSeconds*.25)-.5)):0.;}
// thin rings that leave the shore, broken by noise
float rings(S s){if(s.m<1.5||s.w.z>.985)return 0.;float d=away(s),f=fract(d*4.2-uSeconds*.16+.35*vn(s.x.xy*30./uSpan));return smoothstep(.10,.05,abs(f-.5))*smoothstep(.95,.35,d)*smoothstep(.40,.52,vn(s.x.xy*46./uSpan+uSeconds*.1));}
float tint(S s){return 1.-exp(-s.w.x/uDeep);}
float grainOf(vec2 p){return h21(floor(p)+floor(uSeconds*24.)*13.7)-.5;}
float paper(vec2 q){return fbm(q/3.2)*.6+fbm(q/11.+5.)*.4;}
`;

const COPY = { code: `void main(){O=vec4(min(texture(uC,uv).rgb,6.),1.);}`, mip: true };
const GLOW = `vec3 glow(vec2 p,float from){vec3 s=vec3(0);float w=0.;for(int i=0;i<5;i++){float l=from+float(i),k=1./(1.+.35*float(i));vec2 e=exp2(l)*.5/uRes;s+=k*.25*(textureLod(uPrev,p+e,l).rgb+textureLod(uPrev,p-e,l).rgb+textureLod(uPrev,p+e*vec2(1,-1),l).rgb+textureLod(uPrev,p-e*vec2(1,-1),l).rgb);w+=k;}return s/w;}`;
const SCREEN = `vec3 over(vec3 a,vec3 b){return 1.-(1.-clamp(a,0.,1.))*(1.-clamp(b,0.,1.));}`;

export const STYLES = [
	{
		id: "real", name: "写实", note: "折射、焦散、反射与白沫都按光路计算", passes: [{ code: `void main(){vec3 c=texture(uC,uv).rgb*.86;c=(c*(2.51*c+.03))/(c*(2.43*c+.59)+.14);O=vec4(srgb(c),1.);}` }],
	},
	{
		id: "cinema", name: "电影", note: "变形宽银幕：青橙调色、高光横向拉丝、浅景深与颗粒", hold: 24,
		passes: [COPY, {
			code: GLOW + SCREEN + `
			void main(){
				vec2 p=uv+vec2(vn(vec2(uSeconds*3.,1.))-.5,vn(vec2(uSeconds*3.,9.))-.5)*.0009;
				float z=texture(uC,p).a,mid=texture(uC,vec2(.5,.36)).a;float blur=z<=0.?1.5:clamp(abs(z-mid)/max(z,.01)*1.8-.7,0.,1.6);
				vec3 c=vec3(0);for(int i=0;i<16;i++){float a=float(i)*2.4,r=sqrt(float(i)/16.);c+=textureLod(uPrev,p+vec2(cos(a)*.75,sin(a)*1.2)*r*blur*3.2*uPx/uRes,blur*.35).rgb;}c/=16.;
				vec3 g=glow(p,3.);vec3 streak=vec3(0);for(int i=-10;i<11;i++){vec3 s=textureLod(uPrev,p+vec2(float(i)*.022,0),3.5).rgb;streak+=max(s-1.1,0.)*exp(-abs(float(i))*.24);}
				c=mix(c,g,.09)+max(g-.75,0.)*.35+streak*vec3(.05,.10,.17);
				c*=.92;c=(c*(2.51*c+.03))/(c*(2.43*c+.59)+.14);float l=lum(c);
				c=mix(c,c*vec3(.70,1.02,1.12)+vec3(-.005,.018,.032),(1.-smoothstep(.0,.55,l))*.85);
				c=mix(c,c*vec3(1.16,1.0,.80)+vec3(.025,.008,-.01),smoothstep(.30,.85,l)*.9);
				c=srgb(c);c=mix(c,smoothstep(0.,1.,c),.62);c+=vec3(.05,.012,.0)*smoothstep(.5,1.3,lum(g));
				vec2 q=uv-.5;c*=1.-dot(q,q)*.75;c+=grainOf(gl_FragCoord.xy/uPx/1.3)*.055*(1.-.6*l);
				float bar=max(0.,.5-.5*(uRes.x/uRes.y)/2.39);c*=step(bar,uv.y)*step(uv.y,1.-bar);O=vec4(c,1.);
			}` }],
	},
	{
		id: "noir", name: "黑白胶片", note: "红滤镜压暗天空，水面只剩银盐的明暗", hold: 24,
		passes: [COPY, {
			code: GLOW + `
			void main(){
				vec2 p=uv;vec3 c=textureLod(uPrev,p,0.).rgb,g=glow(p,2.5);S s=at(p);
				float v=dot(c,vec3(.78,.27,-.05)),h=dot(g,vec3(.6,.3,.1));if(s.m<.5){v=mix(v,pow(max(v,0.),1.5)*.85,.9);vec2 k=clouds(ray(p));v=mix(v,.30+.75*k.y,k.x*.8*(1.-uMood.x));}
				if(s.m>1.5)v*=mix(1.,.62,away(s)*tint(s))+.6*foamOf(s);
				v=v+max(h-.35,0.)*.55;v=1.-exp(-v*1.75);v=pow(v,.72);v=mix(v,smoothstep(.06,.94,v),.85);
				vec2 q=uv-.5;v*=1.-dot(q,q)*1.15;float n=grainOf(gl_FragCoord.xy/uPx/1.6)*.6+(vn(gl_FragCoord.xy/uPx/2.1+floor(uSeconds*24.)*7.)-.5)*.6;v+=n*.15*(1.-abs(v-.45));
				float t=floor(uSeconds*12.),x=h21(vec2(t,3.));v+=.16*step(.72,h21(vec2(t,8.)))*smoothstep(.0012,.0,abs(uv.x-x+.002*sin(uv.y*9.)));
				O=vec4(vec3(1.,.985,.955)*v+vec3(.012,.010,.012),1.);
			}` }],
	},
	{
		id: "water", name: "水彩", note: "颜料按水深沉积，边缘积色，白沫是留白的纸", hold: 8,
		passes: [{
			mip: true, code: `
			void main(){
				vec2 px=gl_FragCoord.xy/uPx,p=uv+(vec2(fbm(px/34.),fbm(px/34.+40.))-.47)*11.*uPx/uRes+(vec2(vn(px/6.),vn(px/6.+9.))-.5)*3.*uPx/uRes;S s=at(p);vec3 r=ray(p);vec3 d=vec3(0);float k=1.;
				float wash=fbm(px/90.+3.);
				if(s.m<.5){vec2 c=clouds(r);float up=clamp(r.y*2.2,0.,1.);d=mix(vec3(.16,.07,.03),vec3(1.05,.46,.10),up*(.5+.9*wash));d*=1.-c.x*.94;d+=c.x*(1.-c.y)*vec3(.24,.20,.13)*(.4+wash);
					d=mix(d,mix(vec3(.10,.55,.85),vec3(.62,.62,.22),up)*(.55+.8*wash),uMood.x*(1.-.3*c.x));d=mix(d,vec3(.85,.72,.58)*(.35+1.1*wash)*(1.-.5*c.y*c.x),uMood.y);}
				else if(s.m<1.5){float lit=dot(s.n,uSun)*.5+.5;lit=min(lit,.35+.65*s.a.w);vec3 a=clamp(s.a.rgb,.02,1.);d=-log(pow(a,vec3(.40)))*1.0;d=d*mix(1.55,.55,steps(lit,3.,.18))+vec3(.42,.34,.12)*(1.-smoothstep(.35,.6,lit))*.9;d*=.75+.6*wash;d+=s.w.y*vec3(.22,.26,.32);if(s.z>40.)d=mix(vec3(.55,.36,.22),d,.35)*.8;}
				else{float t=steps(tint(s),4.,.12);vec3 sh=vec3(.62,.16,.17),md=vec3(1.35,.42,.24),dp=vec3(1.9,.92,.38);d=mix(mix(sh,md,smoothstep(.1,.55,t)),dp,smoothstep(.55,1.,t));
					float wave=s.n.x*sign(uSun.x)*1.6-s.n.z*.9+(s.a.z/(.1+.025*uSpan))*.25;d*=.62+.55*steps(clamp(.5-wave*1.6,0.,1.),3.,.10)+.35*(wash-.45);d+=vec3(.1,.18,.3)*max(0.,.2-t);
					float sky_=pow(1.-max(dot(s.n,-r),0.),4.);d*=1.-.55*sky_;d=mix(d,d*vec3(.55,1.05,1.15)+vec3(.05,.22,.18),uMood.x);d=mix(d,vec3(lum(d))*vec3(1.15,1.,.85),uMood.y*.7);
					float f=smoothstep(.42,.52,foamOf(s)+.30*rim(s,.10));d*=1.-.95*f;d+=f*vec3(.10,.05,.02)*step(.55,vn(px/14.));d*=1.-smoothstep(.25,.9,s.a.w);}
				O=vec4(d,s.m);
			}` }, {
			code: `
			void main(){
				vec2 px=gl_FragCoord.xy/uPx;float t=paper(px);vec3 d=textureLod(uPrev,uv,.9+log2(uPx)).rgb,m=textureLod(uPrev,uv,2.2+log2(uPx)).rgb,w=textureLod(uPrev,uv,4.6+log2(uPx)).rgb;
				d=mix(d,m,.45);float e=clamp(lum(m)-lum(w),-.3,.5);d*=1.+1.15*max(e,0.);d+=d*max(0.,lum(d)-lum(m))*1.2;
				float dry=smoothstep(.50,.62,fbm(px/vec2(9.,2.6)))*smoothstep(.55,.1,lum(d));d*=1.-.35*dry;d*=.80+.62*(t-.18);
				vec2 q=min(uv,1.-uv)*uRes/uPx+(fbm(px/22.)-.5)*26.+(vn(px/3.)-.5)*3.;float in_=smoothstep(17.,20.,min(q.x,q.y));d*=in_*(1.+.45*smoothstep(27.,20.,min(q.x,q.y)));
				vec3 c=vec3(.985,.968,.93)*(.965+.09*(t-.4))*exp(-d);O=vec4(c,1.);
			}` }],
	},
	{
		id: "oil", name: "印象派油画", note: "笔触顺着浪的走向，厚涂的颜料自己也受光", hold: 6,
		passes: [{ mip: true, code: `
			void main(){S s=at(uv);vec3 c=srgb(s.c),r=ray(uv);
				if(s.m<.5){vec2 k=clouds(r);float u=clamp(r.y*2.,0.,1.);vec3 b=mix(${ink("#cfe0dc")},${ink("#3f7fc4")},u);c=mix(mix(b,mix(${ink("#8e9cc0")},${ink("#fff3d6")},k.y),k.x),c,max(uMood.x*.75,uMood.y*.6));}
				if(s.m>1.5){float w=clamp(.5+s.n.x*2.*sign(uSun.x)-s.n.z*1.2,0.,1.);vec3 b=mix(ramp(tint(s),${ink("#d9c48a")},${ink("#5fc0a8")},${ink("#1f86a6")},${ink("#1b4b8f")}),${ink("#173a78")},.35*(1.-w));b=mix(b,${ink("#e9d9a0")},.22*smoothstep(.6,1.,w));b=mix(b,${ink("#f7f3e4")},smoothstep(.35,.65,foamOf(s)+.3*rim(s,.08)));c=mix(mix(c,b,.62),c,uMood.x*.6);c=mood(c)*.35*uMood.y+c*(1.-.35*uMood.y);c+=smoothstep(.2,1.4,s.a.w)*vec3(.5,.42,.25);}
				c=sat3(c,1.32);O=vec4(clamp(c,0.,1.2),s.m);}` },
		{ scale: .25, mip: true, code: `
			void main(){vec2 e=1.6/uRes;float l=1.5;
				#define L(x,y) lum(textureLod(uPrev,uv+vec2(x,y)*e,l).rgb)
				float a=L(-1,-1),b=L(0,-1),c=L(1,-1),d=L(-1,0),f=L(1,0),g=L(-1,1),h=L(0,1),i=L(1,1);vec2 v=vec2(c+2.*f+i-a-2.*d-g,g+2.*h+i-a-2.*b-c);
				S s=at(uv);vec2 dir=vec2(v.x*v.x-v.y*v.y,2.*v.x*v.y);dir+=(s.m>1.5?vec2(-.035,0.):s.m<.5?vec2(-.02,.012*sin(uv.x*7.)):vec2(.004,.0));O=vec4(dir,0,1);}` },
		{ code: `
			vec4 lay(vec4 base,float size,float lod,float seed,float cover){
				vec2 px=gl_FragCoord.xy/uPx,g=floor(px/size);float top=-1.;vec4 best=base;
				for(int y=-2;y<3;y++)for(int x=-2;x<3;x++){vec2 id=g+vec2(x,y);vec2 j=h22(id+seed);vec2 c=(id+j)*size,p=c*uPx/uRes;float pr=h21(id*1.7+seed);if(pr<top||h21(id+seed*3.)>cover)continue;
					vec4 t=textureLod(uPrev,p,2.5);float a=.5*atan(t.y,t.x)+1.5708+(h21(id+5.)-.5)*.5;vec2 d=px-c,q=vec2(d.x*cos(a)+d.y*sin(a),d.y*cos(a)-d.x*sin(a));q.y+=q.x*q.x*.012*(j.x-.5)/size*12.;
					vec2 r=q/(size*vec2(1.75,.52));float edge=dot(r,r)+.35*(vn(vec2(q.x*.12,q.y*1.3)+id*7.)-.5);if(edge>1.)continue;
					vec3 col=textureLod(uBase,clamp(p,0.,1.),lod+log2(uPx)).rgb;col*=1.+(h21(id+9.)-.5)*.20;col+=(vec3(h21(id+1.),h21(id+2.),h21(id+3.))-.5)*.075;
					float bristle=vn(vec2(q.x*.05,q.y*1.5)+id*3.);best=vec4(col*(.94+.12*bristle),.35+.45*bristle+.35*(1.-edge)*(.5+pr*.5));top=pr;}
				return best;}
			void main(){vec4 c=vec4(textureLod(uBase,uv,4.).rgb,.2);c=lay(c,23.,3.6,1.,1.);c=lay(c,12.,2.4,40.,.80);float busy=length(textureLod(uBase,uv,1.).rgb-textureLod(uBase,uv,4.).rgb);if(busy>.07)c=lay(c,6.5,1.2,90.,.75);O=c;}` },
		{ code: `void main(){vec2 e=1.2*uPx/uRes;float a=texture(uPrev,uv+vec2(e.x,0)).a-texture(uPrev,uv-vec2(e.x,0)).a,b=texture(uPrev,uv+vec2(0,e.y)).a-texture(uPrev,uv-vec2(0,e.y)).a;vec3 c=texture(uPrev,uv).rgb;float l=dot(vec2(a,b),normalize(vec2(.7,-.7)));vec2 w=gl_FragCoord.xy/uPx/2.2;float weave=sin(w.x*3.14)*sin(w.y*3.14);c*=1.+clamp(l,-.5,.5)*.55+.022*weave;c+=max(l-.12,0.)*.35;O=vec4(c,1.);}` }],
	},
	{
		id: "sumi", name: "水墨", note: "浪以线出，远山以墨分层，水与雾都是留白", hold: 8,
		passes: [{ mip: true, code: `
			void main(){
				vec2 px=gl_FragCoord.xy/uPx,p=uv+(vec2(fbm(px/26.),fbm(px/26.+40.))-.47)*8.*uPx/uRes;S s=at(p);vec3 r=ray(p);float d=0.,wash=fbm(px/120.+vec2(2.,7.));
				if(s.m<.5){vec2 c=clouds(r);d=.10*smoothstep(.55,.9,uv.y+.4*wash)+.10*c.x*(1.-c.y);d+=uMood.x*.13*smoothstep(.0,.5,r.y)+uMood.y*(.55*smoothstep(.38,.75,wash+.25*r.y));}
				else if(s.m<1.5){if(s.z>40.)d=mix(.05,.42,clamp(s.w.x/40.,0.,1.))*(.7+.6*wash);else{float l=min(dot(s.n,uSun)*.5+.5,.3+.7*s.a.w),t=lum(s.a.rgb);d=mix(1.35,.10,smoothstep(.2,.85,l))*mix(1.25,.35,smoothstep(.10,.42,t));d*=.55+.9*fbm(s.x.xy*vec2(26.,26.)/uSpan+vec2(0.,s.w.x*2.));d+=.25*s.w.y*step(s.w.x,uDeep*.6);d*=mix(1.,.5,smoothstep(6.,30.,s.z));}}
				else{float w=clamp(.5-s.n.x*2.2*sign(uSun.x)+s.n.z*1.5,0.,1.);d=.05+.24*smoothstep(.55,1.,w)*(.4+wash)+.16*smoothstep(.3,1.,tint(s))*smoothstep(.45,.7,wash);d+=uMood.y*.35*smoothstep(.4,.9,w);d*=1.-smoothstep(.3,.5,foamOf(s));d*=mix(1.,.45,smoothstep(8.,40.,s.z));}
				O=vec4(d,0,0,1);
			}` }, { code: `
			float crest(vec2 p){S s=at(p);return s.m>1.5?s.a.z/(.12+.018*uSpan)+dot(s.n.xz,vec2(1.2,-1.8)):0.;}
			void main(){
				vec2 px=gl_FragCoord.xy/uPx,j=(vec2(vn(px/17.),vn(px/17.+30.))-.5)*3.5*uPx/uRes,p=uv+j;float t=paper(px),L=log2(uPx);
				float a=textureLod(uPrev,uv,1.2+L).r,b=textureLod(uPrev,uv,3.4+L).r,c=textureLod(uPrev,uv,5.+L).r,d=mix(a,b,.4)+.55*max(b-c,0.);
				float load=.35+1.1*fbm(px/46.+9.);S s=at(p);vec2 k=ink(p,.8+1.6*load);float line=0.;
				if(s.z<40.)line=max(k.x*.95,smoothstep(.10,.35,k.y)*.65)*mix(1.,.45,smoothstep(5.,30.,s.z));else line=k.x*.22;
				if(s.m>1.5){vec2 e=1.4*uPx/uRes;float g=foamOf(s),f=length(vec2(foamOf(at(p+vec2(e.x,0)))-g,foamOf(at(p+vec2(0,e.y)))-g));line=max(line*.8,.75*smoothstep(.10,.03,abs(g-.45))*smoothstep(.012,.05,f));
					float h=crest(p),v=length(vec2(crest(p+vec2(e.x,0))-h,crest(p+vec2(0,e.y))-h)),f2=fract(h*2.2+.12*vn(s.x.xy*9./uSpan));line=max(line,smoothstep(1.5*v*2.2+.02,.0,abs(f2-.5))*smoothstep(.45,.75,fbm(s.x.xy*vec2(20.,34.)/uSpan+4.))*.62*mix(1.,.0,smoothstep(8.,34.,s.z))*step(g,.4));}
				float dry=smoothstep(.40,.60,vn(px/vec2(7.,1.8))+.25*load);line*=mix(dry,1.,smoothstep(.45,.8,load));d=max(d,line*1.9*load)+line*.35;d*=.82+.55*(t-.3);
				vec3 c2=mix(vec3(.955,.935,.885)*(.97+.07*t),vec3(.075,.078,.09),1.-exp(-d*1.45));c2=mix(c2,c2*vec3(1.06,.86,.72),uMood.x*.32*smoothstep(.9,.2,uv.y));
				vec2 q=(px-vec2(uRes.x/uPx-74.,150.));if(max(abs(q.x),abs(q.y))<17.+2.*(vn(px/4.)-.5)){vec2 u=q/17.;float cut=step(abs(u.x),.10)*step(abs(u.y),.72);cut=max(cut,step(abs(abs(u.x)-.36-.18*u.y*sign(u.y)),.10)*step(abs(u.y),.55)*step(.12,abs(u.y)));c2=mix(c2,mix(vec3(.72,.13,.09),vec3(.95,.92,.86),cut),.9*smoothstep(.18,.4,vn(px/2.6)+.25));}
				O=vec4(c2,1.);
			}` }],
	},
	{
		id: "etch", name: "铜版画", note: "只用一种墨：线随浪面起伏，暗处加一层交叉线", hold: 8,
		passes: [{ code: `
			float hatch(float ph,float t){float w=max(fwidth(ph),1e-4),f=abs(fract(ph)-.5)*2.;return smoothstep(-1.,1.,(t-(1.-f))/(w*1.7));}
			void main(){
				vec2 px=gl_FragCoord.xy/uPx,p=uv+(vec2(vn(px/5.),vn(px/5.+20.))-.5)*1.2*uPx/uRes;S s=at(p);vec3 r=ray(p);float v,a=0.,b=0.;
				if(s.m<.5){vec2 c=clouds(r);v=mix(mix(.44,.93,smoothstep(.55,.0,r.y)),.52+.55*c.y,c.x);v=mix(v,clamp(lum(srgb(s.c))*1.15-.1,0.,1.),max(uMood.x*.7,uMood.y*.75));a=px.y/4.3+.35*sin(px.x/160.+px.y/70.)+c.x*(c.y-.5)*3.;b=(px.y+px.x*.6)/5.;}
				else if(s.m<1.5){float l=max(dot(s.n,uSun),0.)*s.a.w;v=.10+.42*(dot(s.n,vec3(0,1,0))*.5+.5)*smoothstep(.02,.3,lum(s.a.rgb))+.80*l*smoothstep(.0,.35,lum(s.a.rgb));v-=.22*s.w.y;float g=dot(s.n.xz,vec2(uRight.x,uRight.z));a=(px.x*.55-px.y*.8+g*34.+s.w.x/uSpan*300.)/4.1;b=(px.x*.8+px.y*.6-g*20.)/4.5;if(s.z>40.)v=.62+.2*(s.a.w-.5),a=(px.x*.3+px.y)/4.2;}
				else{float w=s.n.x*sign(uSun.x)*1.9-s.n.z*1.3,l=lum(srgb(s.c));v=.54+w*1.1-.26*tint(s)+(l-.42)*.75;v=mix(v,1.,smoothstep(.36,.52,foamOf(s)+.35*rim(s,.09)));v+=smoothstep(.15,.8,s.a.w);float dist=clamp(6./max(s.z,1.),.45,1.6);
					a=px.y/(3.1+1.5*dist)+dot(s.n.xz,vec2(uRight.x*3.+uForward.x*7.,uRight.z*3.+uForward.z*7.))*1.5+s.a.z/uSpan*36.;b=(px.y*.8+px.x*.35)/4.6+s.n.x*4.;}
				v=clamp(v,0.,1.);float d=hatch(a,clamp(1.02-v*1.12,0.,.86));d=max(d,hatch(b,clamp(.62-v*1.75,0.,.75)));
				vec2 k=ink(uv,1.1);d=max(d,max(k.x*(s.z>40.?.55:.95),smoothstep(.12,.4,k.y)*.7));if(s.m>1.5){float f=foamOf(s)+.35*rim(s,.09),fw=fwidth(f);d=max(d,smoothstep(fw*1.6,0.,abs(f-.44))*.8*step(.004,fw));}
				vec2 q=min(uv,1.-uv)*uRes/uPx;float m=min(q.x,q.y);float in_=step(26.,m);d=d*in_+(1.-in_)*smoothstep(1.2,.4,abs(m-21.));
				float t=paper(px);vec3 c=mix(${ink("#efe4cb")}*(.95+.10*t)-.06*smoothstep(.55,.75,fbm(px/170.)),${ink("#2a2420")},d*(.86+.14*vn(px/1.7)));c*=1.-.05*in_*(1.-smoothstep(26.,60.,m));O=vec4(c,1.);
			}` }],
	},
	{
		id: "anime", name: "动画电影", note: "赛璐璐分色加手绘积云，水色随深度跳阶，高光画成星点", hold: 12,
		passes: [{ mip: true, code: `
			vec3 skyOf(vec3 r){float u=clamp(r.y*1.7,0.,1.);vec3 d=ramp(u,${ink("#d3f1f6")},${ink("#86cdf0")},${ink("#3f93e0")},${ink("#1a55b8")});vec3 e=ramp(u*1.15,${ink("#ffd18a")},${ink("#ff9a76")},${ink("#b86aa8")},${ink("#3b3f8f")});vec3 g=ramp(u,${ink("#a9b7bd")},${ink("#7f929e")},${ink("#566a7b")},${ink("#3a4a5c")});d=mix(mix(d,e,uMood.x),g,uMood.y);
				vec2 c=clouds(r);float t=c.y;vec3 li=mix(mix(vec3(1.),${ink("#ffe2b8")},uMood.x),${ink("#8d9ba4")},uMood.y),mi=mix(mix(${ink("#c9def2")},${ink("#ec9a86")},uMood.x),${ink("#6b7c88")},uMood.y),sh=mix(mix(${ink("#8fb4dc")},${ink("#8a5f9e")},uMood.x),${ink("#4b5c69")},uMood.y);
				vec3 k=mix(sh,mi,smoothstep(.28,.36,t));k=mix(k,li,smoothstep(.50,.57,t));float s=max(dot(r,uSun),0.);d=mix(d,k,c.x*(.97-.2*uMood.y));d+=(.9*smoothstep(.9992,.9996,s)+.30*pow(s,60.)+.12*pow(s,8.))*mix(vec3(1.,.95,.8),vec3(1.,.75,.5),uMood.x)*(1.-uMood.y);
				return d;}
			void main(){
				S s=at(uv);vec3 r=ray(uv),c;vec2 px=gl_FragCoord.xy/uPx;
				if(s.m<.5)c=skyOf(r);
				else if(s.m<1.5){
					vec3 al=sat3(srgb(s.a.rgb),1.35);float l=dot(s.n,uSun)+.10*(fbm(s.x.xy*60./uSpan+s.w.x*3./uSpan*40.)-.5);l=min(l,s.a.w*1.2-.15);float g=smoothstep(.02,.07,l),g2=smoothstep(.52,.58,l);
					vec3 sh=al*mix(mix(vec3(.50,.55,.84),vec3(.55,.40,.62),uMood.x),vec3(.45,.52,.60),uMood.y)*1.05;c=mix(sh,al*mix(mix(vec3(1.12,1.07,.98),vec3(1.35,.92,.66),uMood.x),vec3(.72,.78,.80),uMood.y),g);c=mix(c,min(c*1.16+.03,1.),g2);c*=.94+.13*smoothstep(.50,.54,fbm(s.x.xy*vec2(34.,52.)/uSpan+s.w.x/uSpan*50.))*.6;
					c=mix(c,c*vec3(.62,.66,.74),smoothstep(.35,.6,s.w.y));if(s.z>40.)c=mix(mix(mix(${ink("#5f93a8")},${ink("#7aa79f")},step(.5,s.a.w)),${ink("#7a5a8c")},uMood.x),${ink("#5d6c76")},uMood.y);else c=mix(c,skyOf(vec3(r.x,.06,r.z)),.35*smoothstep(10.,70.,s.z));
				}else{
					float t=tint(s),w=s.n.x*2.*sign(uSun.x)-s.n.z*1.3;vec3 d=ramp(steps(t,5.,.16),${ink("#b8efd6")},${ink("#4fd2cc")},${ink("#1c9bd0")},${ink("#1552a4")});
					d=mix(d,ramp(t,${ink("#e8b08a")},${ink("#c07a90")},${ink("#6b5a9a")},${ink("#30356f")}),uMood.x*.85);d=mix(d,ramp(t,${ink("#8aa8a4")},${ink("#567f86")},${ink("#335a68")},${ink("#1c3a4a")}),uMood.y);
					c=d*mix(1.,.80,smoothstep(.02,.06,-w));c=mix(c,d*1.12+.05,smoothstep(.13,.17,w));float up=pow(1.-clamp(dot(s.n,-r),0.,1.),3.5);vec3 back=skyOf(normalize(vec3(r.x+s.n.x*1.6,abs(r.y)+.12+s.n.z*.4,r.z)));c=mix(c,back,.72*smoothstep(.12,.75,up));
					float net=smoothstep(1.45,1.75,s.w.w)*exp(-s.w.x/uDeep*1.1)*step(.04,s.w.x/uDeep);c+=net*vec3(.30,.32,.24)*(1.-uMood.y);
					float f=foamOf(s)+.40*rim(s,.08);vec3 fs=mix(mix(${ink("#a8d8ec")},${ink("#c98fa8")},uMood.x),${ink("#8fa5ad")},uMood.y),fl=mix(mix(vec3(1.),${ink("#ffe6cf")},uMood.x),${ink("#d5dfe0")},uMood.y);
					c=mix(c,fs,smoothstep(.33,.36,f)*.85);c=mix(c,fl,smoothstep(.47,.50,f));c=mix(c,fl,rings(s)*.7);
				}
				O=vec4(c,s.m>1.5?smoothstep(.5,1.6,s.a.w):0.);
			}` }, { code: GLOW + SCREEN + `
			void main(){
				vec3 c=texture(uPrev,uv).rgb;S s=at(uv);vec2 k=ink(uv,.75);float l=max(k.x*.55,smoothstep(.18,.5,k.y)*.35)*step(s.z,40.);c=mix(c,c*vec3(.42,.40,.58),l);
				vec2 px=gl_FragCoord.xy/uPx;float star=0.;for(int y=-1;y<2;y++)for(int x=-1;x<2;x++){vec2 g=(floor(px/19.)+vec2(x,y)),o=(g+h22(g+floor(uSeconds*4.)))*19.;vec2 q=o*uPx/uRes;float v=textureLod(uPrev,q,2.).a;if(v<.10)continue;vec2 d=abs(px-o);float r=3.+9.*v*h21(g+3.);star=max(star,smoothstep(1.,.35,(d.x+d.y)/r+4.*min(d.x,d.y)/r));}
				c=mix(c,vec3(1.,.99,.93),star*.95*(1.-uMood.y));vec3 g=glow(uv,3.);c=over(c,max(g-.55,0.)*.34);c=mix(c,c*c*(3.-2.*c),.22);O=vec4(sat3(c,1.08),1.);
			}` }],
	},
	{
		id: "toon", name: "卡通", note: "粗描边、纯平色块，泡沫是一圈圈向外走的线", hold: 12,
		passes: [{ code: `
			void main(){
				S s=at(uv);vec3 r=ray(uv),c;
				if(s.m<.5){vec2 p=vec2(atan(r.x,-r.z)*2.+uSeconds*.006,r.y*3.2);float n=vn(vec2(p.x*1.3,4.))*.75-p.y+.42*(puff(vec2(p.x*2.6,p.y*2.6))-.35)-.06;c=mix(${ink("#58c8f5")},${ink("#9fe6fb")},smoothstep(.25,.24,r.y));c=mix(c,${ink("#cfeefc")},smoothstep(-.07,-.065,n));c=mix(c,vec3(1.),smoothstep(.0,.006,n));c=mix(c,mix(${ink("#ffb45e")},${ink("#ff7f6b")},step(.2,r.y))+n*.12*step(0.,n),uMood.x*.9);float d=dot(r,uSun);c=mix(c,${ink("#fff0a0")},smoothstep(.9955,.9958,d)*(1.-uMood.y));}
				else if(s.m<1.5){vec3 a=srgb(s.a.rgb);bool green=a.g>a.r*1.04;bool rock=max(a.r,max(a.g,a.b))-min(a.r,min(a.g,a.b))<.16;c=green?${ink("#7ccf3e")}:rock?${ink("#a2856b")}:${ink("#ffdc8c")};float l=min(dot(s.n,uSun),s.a.w*1.3-.2);c=mix(green?${ink("#3f9a43")}:rock?${ink("#6a5257")}:${ink("#e8ad63")},c,smoothstep(.16,.18,l));if(rock)c=mix(c,${ink("#c9ab86")},smoothstep(.66,.68,l));c=mix(c,c*vec3(.78,.74,.72),smoothstep(.45,.47,s.w.y));if(s.z>40.)c=${ink("#5fb49a")};}
				else{float t=tint(s);c=t<.30?${ink("#7fe9dc")}:t<.66?${ink("#33c6e4")}:${ink("#1c93dc")};float w=s.n.x*2.*sign(uSun.x)-s.n.z*1.4;c=mix(c,c*vec3(.72,.82,.93),smoothstep(.09,.095,-w));c=mix(c,min(c*1.12+vec3(.10,.07,.04),1.),smoothstep(.20,.205,w));
					vec2 q=s.x.xy*26./uSpan+uSeconds*vec2(.05,.08);float sw=abs(vn(q+vec2(vn(q*1.7),0.)*1.1)-.5);c=mix(c,vec3(1.),smoothstep(.016,.010,sw)*step(.62,vn(q*.45+3.))*smoothstep(.4,.9,away(s))*smoothstep(40.,12.,s.z));
					float f=foamOf(s)+.55*rim(s,.10);c=mix(c,${ink("#c3f4fb")},smoothstep(.34,.35,f));c=mix(c,vec3(1.),smoothstep(.46,.47,f));c=mix(c,vec3(1.),smoothstep(.3,.5,rings(s)));c=mix(c,vec3(1.),smoothstep(.7,.8,s.a.w));}
				c=mood(c);vec2 k=ink(uv,1.7);float l=max(k.x,smoothstep(.22,.30,k.y));if(s.z>40.)l=k.x*.6;O=vec4(mix(c,${ink("#1d2440")},l),1.);
			}` }],
	},
	{
		id: "comic", name: "美漫", note: "黑墨大块压影，四色网点印在新闻纸上，套色略偏", hold: 8,
		passes: [{ code: `
			void main(){S s=at(uv);vec3 r=ray(uv),c;
				if(s.m<.5){vec2 k=clouds(r);c=mix(mix(${ink("#bfe9f5")},${ink("#2f9fe6")},smoothstep(.0,.20,r.y)),vec3(1),step(.5,k.x)*step(.40,k.y));c=mix(c,mix(${ink("#ffd23f")},${ink("#ef4b2d")},smoothstep(.0,.45,r.y)),uMood.x);c=mix(c,mix(${ink("#c9d3c8")},${ink("#5d7486")},smoothstep(.0,.30,r.y)),uMood.y);}
				else if(s.m<1.5){vec3 a=srgb(s.a.rgb);bool g=a.g>a.r*1.04;bool k=max(a.r,max(a.g,a.b))-min(a.r,min(a.g,a.b))<.16;c=g?${ink("#5fb233")}:k?${ink("#b98a5a")}:${ink("#ffd568")};if(s.z>40.)c=${ink("#6a8fb5")};}
				else{c=ramp(steps(tint(s),3.,.05),${ink("#9fe3cf")},${ink("#38c0d8")},${ink("#2c9ae0")},${ink("#3b82cc")});c=mix(c,c*vec3(1.1,.72,.75),uMood.x*.6);c=mix(c,c*vec3(.72,.74,.7),uMood.y);}
				O=vec4(c,1.);}` }, { code: `
			float dots(vec2 px,float a,float v,float n){float s=sin(a),c=cos(a);vec2 q=vec2(c*px.x-s*px.y,s*px.x+c*px.y)/n,f=fract(q)-.5;float r=sqrt(clamp(v,0.,1.))*.60;return smoothstep(.08,-.08,length(f)-r);}
			void main(){
				vec2 px=gl_FragCoord.xy/uPx,o=1.6*uPx/uRes;float n=5.4;S s=at(uv);
				float cy=dots(px,.26,1.-texture(uPrev,uv+vec2(-o.x,o.y*.5)).r,n),mg=dots(px,1.31,1.-texture(uPrev,uv+vec2(o.x,-o.y*.4)).g,n),ye=dots(px,0.,(1.-texture(uPrev,uv).b)*.95,n);
				vec3 pap=${ink("#f4ead2")}*(.95+.09*paper(px)),c=pap*mix(vec3(1),vec3(.10,.68,.92),cy)*mix(vec3(1),vec3(.93,.24,.52),mg)*mix(vec3(1),vec3(1.,.90,.14),ye);
				float k=0.;vec2 e=ink(uv,1.5);k=max(e.x,smoothstep(.14,.24,e.y));
				if(s.m>.5&&s.m<1.5&&s.z<40.){float l=min(dot(s.n,uSun),s.a.w*1.2-.15);float st=fract((px.x*.7+px.y)/5.2);k=max(k,step(.62,s.n.y<.5?0.:1.)*0.);k=max(k,step(st,clamp(.66-l*1.5,0.,.66)));k=max(k,smoothstep(.62,.66,fbm(s.x.xy*30./uSpan+s.w.x*24./uSpan))*step(l,.05));}
				if(s.z>40.)k*=.75;
				if(s.m>1.5){float w=s.n.x*2.*sign(uSun.x)-s.n.z*1.4,st=fract(px.y/6.+s.n.x*5.+s.a.z/uSpan*30.);float d=clamp((-w-.05)*2.2+.10*uMood.y*tint(s),0.,.80)*smoothstep(.10,.5,tint(s));k=max(k,smoothstep(.06,-.06,st-d));float f=foamOf(s)+.45*rim(s,.10),fw=fwidth(f);float in_=smoothstep(.42,.44,f);c=mix(c,pap*1.02,in_);k*=1.-in_;k=max(k,smoothstep(fw*2.2,fw*.8,abs(f-.42))*step(.003,fw));float g=smoothstep(.5,.6,s.a.w);c=mix(c,pap,g);k*=1.-g;}
				c=mix(c,vec3(.075,.07,.085),clamp(k,0.,1.)*.96);vec2 q=min(uv,1.-uv)*uRes/uPx;float m=min(q.x,q.y);c=mix(c,vec3(.075,.07,.085),step(m,20.));c=mix(c,pap,step(m,16.5));O=vec4(c,1.);
			}` }],
	},
	{
		id: "poster", name: "美国复古海报", note: "三十年代国家公园丝网海报：八块专色，无描边", hold: 6, text: "poster",
		passes: [{ code: `
			void main(){
				vec2 px=gl_FragCoord.xy/uPx;float H=uRes.y/uPx,band=108.;vec2 p=uv;p.y=(uv.y-(band+18.)/H)/(1.-(band+36.)/H);p=mix(vec2(.5),p,1.);
				vec3 cr=${ink("#f1e2bd")},nv=${ink("#12384a")},tl=${ink("#1f6f78")},aq=${ink("#6fb7a4")},or=${ink("#e2783a")},ye=${ink("#f3bd5c")},rd=${ink("#a8412c")},br=${ink("#4a2c26")},gn=${ink("#4f7a45")};
				vec3 c=cr;p+=(vec2(vn(px/3.),vn(px/3.+8.))-.5)*1.1*uPx/uRes;S s=at(clamp(p,0.,1.));vec3 r=ray(p);
				if(s.m<.5){vec3 sd=normalize(vec3(uForward.x-uRight.x*.30,.20,uForward.z-uRight.z*.30));if(uMood.x>.5)sd=uSun;float b=r.y+.02*sin(atan(r.x,-r.z)*9.);c=b<.055?cr:b<.13?ye:b<.23?mix(ye,or,.62):b<.36?or:rd;float d=dot(r,sd);if(uMood.y>.5)c=b<.07?cr:b<.15?aq:b<.26?tl:nv;else c=d>.9935?cr:d>.9895?ye:c;vec2 k=clouds(r);if(k.x>.5&&r.y<.34)c=k.y>.46?cr:uMood.y>.5?aq:mix(ye,or,.35);}
				else if(s.m<1.5){vec3 a=srgb(s.a.rgb);bool g=a.g>a.r*1.04,k=max(a.r,max(a.g,a.b))-min(a.r,min(a.g,a.b))<.16;float l=min(dot(s.n,uSun),s.a.w*1.3-.2)+.09*(fbm(s.x.xy*40./uSpan)-.5);c=g?(l>.42?gn:l>.12?mix(gn,nv,.5):nv):k?(l>.56?ye:l>.28?or:l>.03?rd:br):(l>.45?cr:l>.2?ye:mix(ye,or,.6));if(s.w.y>.45&&!g&&!k)c=mix(ye,or,.45);if(s.z>40.)c=s.a.w>.5?mix(tl,aq,.55):tl;}
				else{float t=tint(s),w=s.n.x*2.*sign(uSun.x)-s.n.z*1.3,v=t*1.1-w*1.3+.07*(vn(s.x.xy*vec2(30.,60.)/uSpan)-.5);c=v<.30?aq:v<.72?mix(aq,tl,.62):v<1.18?tl:nv;if(uMood.y>.5)c=v<.6?tl:nv;if(uMood.x>.5&&w>.12)c=or;float f=foamOf(s)+.45*rim(s,.09);if(f>.34)c=aq;if(f>.45||rings(s)>.55)c=cr;if(s.a.w>.6)c=uMood.x>.5?ye:cr;}
				vec2 q=vec2(min(px.x,uRes.x/uPx-px.x),px.y);bool out_=q.x<18.||px.y<band+18.||px.y>H-18.;if(out_)c=cr;if(!out_&&(q.x<19.6))c=cr;
				if(px.y<band+10.&&px.y>16.&&q.x>18.){c=nv;float a=(uRes.x/uPx-36.)/(band-6.);vec2 t=vec2((px.x-18.)/(uRes.x/uPx-36.),(px.y-16.)/(band-6.));t.x=(t.x-.5)*a/8.+.5;float m=t.x>0.&&t.x<1.?texture(uText,vec2(t.x,1.-t.y)).r:0.;c=mix(c,cr,smoothstep(.4,.6,m));}
				float wear=smoothstep(.74,.90,vn(px/1.9)*.62+fbm(px/60.)*.55);c=mix(c,cr,wear*.45);c*=.97+.06*paper(px);O=vec4(c,1.);
			}` }],
	},
	{
		id: "postcard", name: "五十年代明信片", note: "黑白照片手工上色，亚麻纹纸，边角发黄", hold: 8, text: "postcard",
		passes: [COPY, { code: `
			vec3 pic(vec2 p){S s=at(p);vec3 r=ray(p),c;float g=lum(srgb(textureLod(uPrev,p,.6).rgb));
				if(s.m<.5){vec2 k=clouds(r);c=mix(${ink("#f7dcc0")},${ink("#4fb0cf")},smoothstep(.0,.34,r.y));c=mix(c,mix(${ink("#d8b8b4")},${ink("#fff6e6")},smoothstep(.3,.6,k.y)),k.x*.95);c=mix(c,mix(${ink("#ffd27a")},${ink("#e2726a")},smoothstep(.02,.4,r.y)),uMood.x*.85);c=mix(c,vec3(g)*vec3(.92,.98,.96),uMood.y*.7);return c;}
				vec3 h;if(s.m<1.5){vec3 a=srgb(s.a.rgb);bool e=a.g>a.r*1.04,k=max(a.r,max(a.g,a.b))-min(a.r,min(a.g,a.b))<.16;h=e?${ink("#86b04a")}:k?${ink("#cf9a72")}:${ink("#f6d49a")};if(s.z>40.)h=${ink("#8fa6b8")};float l=min(dot(s.n,uSun)*.5+.5,.45+.55*s.a.w);g=mix(g,l,.55);}
				else{h=ramp(tint(s),${ink("#a6e6cc")},${ink("#3fc4b8")},${ink("#1f97b0")},${ink("#1b6f9c")});g=mix(g+.28,.62+s.n.x*1.6*sign(uSun.x)-s.n.z,.5);h=mix(h,${ink("#fffaf0")},smoothstep(.34,.56,foamOf(s)+.3*rim(s,.09)));g=mix(g,.95,smoothstep(.34,.56,foamOf(s)));h=mix(h,h*vec3(1.25,.8,.75),uMood.x*.8);h=mix(h,vec3(lum(h))*vec3(.88,1.,.98),uMood.y*.6);}
				return h*(.46+.80*smoothstep(.05,.9,g));}
			float dots(vec2 px,float a,float v){float s=sin(a),c=cos(a);vec2 f=fract(vec2(c*px.x-s*px.y,s*px.x+c*px.y)/3.1)-.5;return smoothstep(.16,-.16,length(f)-sqrt(clamp(v,0.,1.))*.60);}
			void main(){
				vec2 px=gl_FragCoord.xy/uPx,q=min(uv,1.-uv)*uRes/uPx,o=1.3*uPx/uRes;float m=min(q.x,q.y);vec3 c=vec3(pic(uv+vec2(o.x,0)).r,pic(uv).g,pic(uv-vec2(o.x,o.y)).b);c=sat3(c,1.12);
				vec3 k=mix(vec3(1),vec3(.16,.70,.86),dots(px,.26,1.-c.r))*mix(vec3(1),vec3(.90,.30,.48),dots(px,1.31,1.-c.g))*mix(vec3(1),vec3(1.,.88,.25),dots(px,.0,1.-c.b));c=mix(c,k*1.12,.26);
				float W=uRes.x/uPx;vec2 t=vec2((px.x-46.)/min(560.,W*.5),(px.y-(uRes.y/uPx-46.-min(560.,W*.5)*.25))/(min(560.,W*.5)*.25));if(all(greaterThan(t,vec2(0)))&&all(lessThan(t,vec2(1)))){vec4 a=texture(uText,vec2(t.x,1.-t.y));c=mix(c,a.rgb/max(a.a,.001),a.a);}
				vec3 pap=${ink("#f3e8cf")};c=mix(c,pap,step(m,24.+.8*(vn(px/4.)-.5)));vec2 w=px/2.3;float lin=(sin(w.x*3.1416)*.5+sin(w.y*3.1416)*.5)+.5*(vn(px*vec2(.9,.12))+vn(px*vec2(.12,.9))-1.);c*=1.+.045*lin;
				vec2 v=uv-.5;c=mix(c,c*vec3(.98,.93,.82),.25+.9*dot(v,v));c=c*.95+vec3(.030,.022,.012);c-=.05*smoothstep(.62,.8,fbm(px/130.+3.));O=vec4(c,1.);
			}` }],
	},
	{
		id: "ukiyo", name: "浮世绘", note: "普鲁士蓝晕染，浪面刻平行流线，浪头散成爪形飞白", hold: 6,
		passes: [{ code: `
			float curve(vec2 p){S s=at(p);return s.m>1.5?s.a.z/(.10+.012*uSpan)*.9+dot(s.n.xz,vec2(1.0,-2.6))*1.2+s.x.y/uSpan*7.:0.;}
			void main(){
				vec2 px=gl_FragCoord.xy/uPx,p=uv+(vec2(vn(px/9.),vn(px/9.+20.))-.5)*1.6*uPx/uRes;S s=at(p);vec3 r=ray(p),c;
				vec3 wa=${ink("#ecdfc0")},pr=${ink("#1d3f6e")},md=${ink("#3f77a3")},li=${ink("#a9c6c8")},ik=${ink("#14243f")};float grain_=fbm(vec2(px.x/160.,px.y/2.6))*.6+vn(vec2(px.x/40.,px.y/1.4))*.4;
				if(s.m<.5){c=mix(wa,${ink("#e5c9a4")},smoothstep(.35,.0,r.y)*.7);c=mix(c,mix(md,pr,.6),smoothstep(.70,1.04,uv.y+.05*grain_));vec2 p2=vec2(atan(r.x,-r.z)*1.6,r.y*2.4);float cl=vn(vec2(p2.x*1.4+uSeconds*.004,floor(p2.y*7.)*3.1))-.62+.10*sin(p2.y*44.);c=mix(c,${ink("#f7efda")},smoothstep(.0,.02,cl)*step(.05,r.y)*step(r.y,.42)*.9);c=mix(c,mix(${ink("#e08a5a")},c,smoothstep(.0,.32,r.y)),uMood.x);c=mix(c,mix(${ink("#b9b49e")},${ink("#4a5866")},smoothstep(.05,.42,r.y+.1*fbm(px/90.))),uMood.y*.85);}
				else if(s.m<1.5){vec3 a=srgb(s.a.rgb);bool g=a.g>a.r*1.04,k=max(a.r,max(a.g,a.b))-min(a.r,min(a.g,a.b))<.16;float l=min(dot(s.n,uSun),s.a.w*1.3-.2);c=g?mix(${ink("#4f6b4a")},${ink("#92a368")},step(.3,l)):k?mix(${ink("#5b5148")},${ink("#a8916c")},smoothstep(.1,.5,l)):mix(${ink("#cdaa74")},${ink("#e6cd98")},step(.35,l));c=mix(c,c*.72,smoothstep(.3,.7,s.w.y));if(s.z>40.)c=mix(${ink("#d9d0b4")},mix(md,pr,.35),smoothstep(4.,34.,s.w.x));}
				else{float t=tint(s),w=s.n.x*2.*sign(uSun.x)-s.n.z*1.4;c=mix(li,mix(md,pr,smoothstep(.45,1.,t)),smoothstep(.12,.55,t));c=mix(c,li,smoothstep(.16,.2,w)*.55);vec2 e=1.*uPx/uRes;float h=curve(p)*3.4,v=max(length(vec2(curve(p+vec2(e.x,0))*3.4-h,curve(p+vec2(0,e.y))*3.4-h)),1e-4),f=abs(fract(h)-.5);
					float st=smoothstep(v*1.6+.10,v*.6+.10,f)*smoothstep(.55,.2,v)*smoothstep(50.,8.,s.z);c=mix(c,t>.5?mix(pr,ik,.5):mix(md,pr,.4),st*.75);c=mix(c,wa,smoothstep(v*.9+.03,v*.3+.03,abs(fract(h*.5+.25)-.5))*step(.62,vn(s.x.xy*24./uSpan))*smoothstep(.5,.2,v)*.75);
					c=mix(c,mix(${ink("#d98c62")},c,.55),uMood.x*.6*step(.05,w));c=mix(c,c*.72,uMood.y*.7);
					float q=s.w.y*1.1+rim(s,.12)*.5,cell=puff(s.x.xy*150./uSpan+uSeconds*.12),fo=q+(cell-.55)*.75*smoothstep(.05,.25,q),fw=max(fwidth(fo),.004);c=mix(c,${ink("#f8f1de")},smoothstep(-fw,fw,fo-.40));c=mix(c,md,smoothstep(.62,.70,cell)*step(.62,fo)*.0);c=mix(c,ik,smoothstep(fw*1.9,fw*.6,abs(fo-.40))*.9);c=mix(c,mix(li,md,.3),smoothstep(fw*2.,fw*.6,abs(fo-.62))*.8);
					float sp=q*smoothstep(.08,.3,q)*step(q,.45);vec2 g=floor(px/8.);float dr=length(px-(g+.2+.6*h22(g))*8.);c=mix(c,${ink("#f8f1de")},step(dr,1.6)*step(.72,h21(g+7.))*smoothstep(.10,.25,sp));}
				vec2 k=ink(p,1.1);float l=max(k.x,smoothstep(.16,.3,k.y)*.8);if(s.z>40.)l=k.x*.45;c=mix(c,ik,l*.92);
				c*=.93+.13*grain_;vec2 q=min(uv,1.-uv)*uRes/uPx;float m=min(q.x,q.y);vec3 pap=${ink("#e9dcbc")};c=mix(c,ik,step(m,23.));c=mix(c,pap,step(m,21.));c*=.965+.07*paper(px);O=vec4(c,1.);
			}` }],
	},
	{
		id: "paper", name: "剪纸", note: "水深切成一层层彩纸，每层都有自己的厚度和投影", hold: 8,
		passes: [{ code: `
			void main(){vec2 px=gl_FragCoord.xy/uPx;S s=at(uv);vec3 r=ray(uv),c;float h;
				if(s.m<.5){float u=r.y+.018*sin(atan(r.x,-r.z)*7.+1.);float b=floor(clamp(u*9.,0.,5.));vec3 a=mix(mix(${ink("#d8eef0")},${ink("#5aa7cf")},b/5.),mix(${ink("#ffd9a0")},${ink("#c0506a")},b/5.),uMood.x);c=mix(a,mix(${ink("#b4bfc2")},${ink("#4f6072")},b/5.),uMood.y);h=5.-b;vec2 p=vec2(atan(r.x,-r.z)*2.,r.y*3.);float n=vn(vec2(p.x*1.4+uSeconds*.01,4.))*.8-p.y+.34*(puff(vec2(p.x*2.2,p.y*2.))-.35)-.08;if(n>0.){c=mix(${ink("#ffffff")},${ink("#8d9aa3")},uMood.y);h=8.;if(n>.17){c*=.94;h=9.5;}}}
				else if(s.m<1.5){vec3 a=srgb(s.a.rgb);bool g=a.g>a.r*1.04,k=max(a.r,max(a.g,a.b))-min(a.r,min(a.g,a.b))<.16;float st=max(.35,uSpan*.013),b=floor((s.w.x+.35*st*sin(s.x.x*40./uSpan))/st);float f=fract(b*.5)*2.;c=g?mix(${ink("#5f9e4c")},${ink("#8cc063")},f):k?mix(${ink("#8a6a5c")},${ink("#c39a78")},clamp(b*.13+.2*f,0.,1.)):mix(${ink("#efc987")},${ink("#f9e0ae")},f);h=18.+b*2.2;if(s.z>40.){c=mix(${ink("#7fa9a4")},${ink("#a08a92")},uMood.x);h=11.;}else c*=.86+.16*step(.25,dot(s.n,uSun));}
				else{float t=tint(s)+s.a.z/uSpan*1.6+.05*(vn(s.x.xy*16./uSpan)-.5),b=clamp(floor(t*6.),0.,6.);c=ramp(b/6.,${ink("#bfeadd")},${ink("#62c7c4")},${ink("#2a8fb5")},${ink("#1c4f86")});h=17.-b*1.1;float w=floor((s.n.x*sign(uSun.x)*2.-s.n.z*1.6+s.a.z/uSpan*20.)*3.+.5);h+=w*.9;c*=1.+w*.05;float f=foamOf(s)+.50*rim(s,.11);if(f>.40){c=mix(c,vec3(1.),.62);h+=1.6;}if(f>.56){c=vec3(.99);h+=1.6;}}
				c=mood(c);O=vec4(c,h);}` }, { code: `
			void main(){vec2 px=gl_FragCoord.xy/uPx,e=uPx/uRes;vec4 o=texelFetch(uPrev,ivec2(gl_FragCoord.xy),0);vec2 d=normalize(vec2(-.6,.8));float sh=0.;
				for(int i=1;i<13;i++){float k=float(i)*1.15;for(int j=-1;j<2;j++){vec2 q=uv+(d*k+vec2(d.y,-d.x)*float(j)*k*.35)*e;float dh=textureLod(uPrev,q,0.).a-o.a;sh+=smoothstep(.3,.6,dh)*step(k,2.5+dh*2.4)*(1.-k/15.);}}
				float li=step(.4,o.a-textureLod(uPrev,uv+d*1.3*e,0.).a),dk=step(.4,o.a-textureLod(uPrev,uv-d*1.3*e,0.).a);vec3 c=o.rgb;c*=1.-.52*min(sh/14.,1.);c=mix(c,min(c*1.25+.08,1.),li*.65);c*=1.-.10*dk;
				float t=paper(px+o.a*37.),t2=paper(px+o.a*37.+vec2(1.2,-1.2));c*=.97+.06*t;c*=1.+(t-t2)*.45;O=vec4(c,1.);}` }],
	},
	{
		id: "low", name: "低多边形", note: "水面网格真的减到 72 格，每个三角面一种颜色", facets: true, hold: 20,
		passes: [{ code: `
			void main(){S s=at(uv);vec3 r=ray(uv),c;
				if(s.m<.5||s.z>40.){float u=clamp(r.y*1.6,0.,1.);c=mix(mix(${ink("#e9f5ee")},${ink("#6fb9df")},u),mix(${ink("#ffd3a1")},${ink("#8d5a94")},u),uMood.x);c=mix(c,mix(${ink("#a7b4b6")},${ink("#4d5e6c")},u),uMood.y);
					if(s.m>.5){vec2 g=vec2(atan(r.x,-r.z)*9.,r.y*22.);vec2 i=floor(g),f=g-i;float k=step(f.x,f.y);c=mix(c,mix(${ink("#7fa6a6")},${ink("#9a7088")},uMood.x)*(.86+.22*h21(i+k*.5)),.75);}}
				else if(s.m<1.5){float l=max(dot(s.n,uSun),0.)*mix(.35,1.,s.a.w);vec3 a=sat3(srgb(s.a.rgb),1.35);c=a*(mix(vec3(.50,.55,.72),vec3(.50,.40,.60),uMood.x)+mix(vec3(.72,.68,.56),vec3(1.,.55,.32),uMood.x)*l);c=mix(c,c*vec3(.6,.66,.70),uMood.y);}
				else{if(any(lessThan(s.x.xy,vec2(0)))||any(greaterThan(s.x.xy,vec2(uSpan)))){vec2 g=s.x.xy/uSpan*72.,i=floor(g),f=g-i;i+=step(f.x,f.y)*.5;vec2 e=(h22(i+floor(uSeconds*1.5+h21(i)))-.5)*.16*smoothstep(90.,10.,s.z);s.n=normalize(vec3(e.x,1.,e.y));}float l=dot(s.n,uSun),w=s.n.x*2.*sign(uSun.x)-s.n.z*1.2;vec3 d=ramp(tint(s),${ink("#a7ecd2")},${ink("#3fc3c6")},${ink("#1c86bd")},${ink("#195596")});c=mood(d)*(.90+.55*clamp(w,-.55,.6)+.10*(h21(floor(s.x.xy*40./uSpan))-.5));vec3 h=normalize(uSun-r);c+=mix(vec3(1.),vec3(1.,.62,.35),uMood.x)*pow(max(dot(s.n,h),0.),mix(60.,140.,uMood.x))*mix(.55,.95,uMood.x)*(1.-uMood.y*.7);c=mix(c,vec3(.97,.99,1.)*mix(1.,.78,uMood.y),smoothstep(.12,.55,s.w.y));float fr=pow(1.-max(dot(s.n,-r),0.),4.);c=mix(c,mix(mix(${ink("#cfeaf0")},${ink("#ffb98a")},uMood.x),${ink("#90a0a6")},uMood.y),fr*.55);}
				O=vec4(c,1.);}` }],
	},
	{
		id: "pixel", name: "十六位像素", note: "每点四像素、三十二色、有序抖动，像老主机的过场", hold: 12, raw: true,
		passes: [{ code: `
			float bayer(ivec2 p){int m[16]=int[16](0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5);return float(m[(p.y&3)*4+(p.x&3)])/16.-.47;}
			const vec3 P[32]=vec3[32](${["#0d1b2a", "#13315c", "#1b4b91", "#2069b8", "#2a8fd6", "#46b8e6", "#83dcee", "#c9f4f2", "#ffffff", "#0f4c5c", "#17807e", "#38b69a", "#8fe0b0", "#2b3a2a", "#3f6b35", "#6b9c3c", "#a9c853", "#2e222f", "#51394a", "#7a5648", "#a87b56", "#d3a86c", "#f0d394", "#fdf0c4", "#5b3a6e", "#a14d74", "#e06f6a", "#f79f5f", "#ffcf73", "#4a5866", "#7d909a", "#b3c2c4"].map(ink).join(",")});
			void main(){
				float b=max(1.,floor(4.*uPx+.5));ivec2 i=ivec2(gl_FragCoord.xy/b);vec2 p=(vec2(i)+.5)*b/uRes;S s=at(p);vec3 r=ray(p),c;
				if(s.m<.5){vec2 k=clouds(r);float u=clamp(r.y*2.,0.,1.);c=ramp(u,${ink("#c9f4f2")},${ink("#83dcee")},${ink("#46b8e6")},${ink("#2069b8")});c=mix(c,ramp(u,${ink("#ffcf73")},${ink("#f79f5f")},${ink("#a14d74")},${ink("#5b3a6e")}),uMood.x);c=mix(c,ramp(u,${ink("#b3c2c4")},${ink("#7d909a")},${ink("#4a5866")},${ink("#13315c")}),uMood.y);if(k.x>.5)c=mix(k.y>.52?vec3(1.):k.y>.34?${ink("#c9f4f2")}:${ink("#83dcee")},mix(c,${ink("#ffcf73")},k.y),uMood.x);if(k.x>.5&&uMood.y>.5)c=k.y>.5?${ink("#b3c2c4")}:${ink("#4a5866")};}
				else if(s.m<1.5){vec3 a=sat3(srgb(s.a.rgb),1.3);float l=min(dot(s.n,uSun),s.a.w*1.2-.15);c=a*(l>.5?1.22:l>.12?.95:.55);c=mix(c,c*vec3(1.15,.75,.75),uMood.x);c=mix(c,c*.75,uMood.y);if(s.z>40.)c=mix(${ink("#17807e")},${ink("#51394a")},uMood.x);}
				else{float t=tint(s),w=s.n.x*2.*sign(uSun.x)-s.n.z*1.3;c=ramp(t*1.05-w*.30,${ink("#8fe0b0")},${ink("#46b8e6")},${ink("#2069b8")},${ink("#13315c")});c=mix(c,ramp(1.-t*.8-w*.4,${ink("#f79f5f")},${ink("#a14d74")},${ink("#5b3a6e")},${ink("#13315c")}),uMood.x*.8);c=mix(c,ramp(t-w*.5,${ink("#7d909a")},${ink("#4a5866")},${ink("#13315c")},${ink("#0d1b2a")}),uMood.y*.8);float f=foamOf(s)+.45*rim(s,.10);if(f>.32)c=${ink("#83dcee")};if(f>.46||rings(s)>.6)c=vec3(1.);if(s.a.w>.35)c=mix(vec3(1.),${ink("#fdf0c4")},uMood.x);}
				c+=bayer(i)*.085;float m=9.;vec3 o=c;for(int k=0;k<32;k++){vec3 d=c-P[k];float e=dot(d*d,vec3(.8,1.2,.7));if(e<m)m=e,o=P[k];}
				vec2 e=b/uRes;S q=at(p+vec2(0,e.y)),g=at(p+vec2(e.x,0));if(s.m>.5&&s.m<1.5&&s.z<40.&&(q.m<.5||q.z>s.z*1.25||g.m<.5||g.z>s.z*1.25))o=${ink("#2e222f")};O=vec4(o,1.);
			}` }],
	},
	{
		id: "wave", name: "合成器浪潮", note: "八十年代霓虹：网格贴着真实浪面起伏，条纹落日在海上", hold: 30,
		passes: [{ mip: true, code: `
			float wire(vec2 p,float n,float z){vec2 q=p*n,w=fwidth(q),g=abs(fract(q-.5)-.5);vec2 l=smoothstep(w*1.5,w*.2,g)*smoothstep(.75,.25,w);return max(l.x,l.y);}
			void main(){S s=at(uv);vec3 r=ray(uv),c;vec3 pk=vec3(1.,.18,.66),cy=vec3(.12,.92,1.),pu=vec3(.10,.03,.22);float glow_=0.;
				vec3 sd=normalize(vec3(uForward.x,.0,uForward.z));float x=dot(r,normalize(cross(vec3(0,1,0),sd)))*-1.,rad=.125;vec2 q=vec2(x,r.y-.055);
				if(s.m<.5||s.z>40.){float u=clamp(r.y*2.2,0.,1.);c=ramp(u,vec3(.98,.32,.50),vec3(.46,.10,.52),vec3(.14,.04,.32),vec3(.04,.01,.14));float d=length(q),b=r.y-.055;float cut=b<.0?step(fract(b*26.+uSeconds*.10),.34+.9*clamp((b+.055)/.10,0.,1.)*.62):1.;if(d<rad&&cut>.5)c=mix(vec3(1.,.16,.52),vec3(1.,.86,.28),smoothstep(-.13,.13,b))*1.25;c+=pk*.30*exp(-max(d-rad,0.)*8.);vec2 g=floor(gl_FragCoord.xy/uPx/3.);c+=step(.9975,h21(g))*smoothstep(.22,.5,r.y)*(.5+.5*sin(uSeconds*2.+h21(g+2.)*40.));
					if(s.m>.5){c=vec3(.07,.015,.17)+pk*.8*smoothstep(3.,.0,abs(s.w.x-39.5))+cy*.16*wire(vec2(s.x.x*.12,s.x.z*.12),1.,1.);}}
				else if(s.m<1.5){float l=wire(s.x.xy,42./uSpan,s.z),h=wire(vec2(s.w.x*1.,0.5),42./uSpan,s.z);c=vec3(.05,.015,.13)+.10*pk*max(dot(s.n,normalize(vec3(sd.x,.4,sd.z))),0.);c+=pk*max(l,h)*.95;c=mix(c,vec3(.98,.32,.50)*.45,smoothstep(8.,50.,s.z)*.6);}
				else{vec3 n=s.n,rf=reflect(r,n);rf.y=abs(rf.y);vec2 q2=vec2(-dot(rf,normalize(cross(vec3(0,1,0),sd))),rf.y-.055);float d=length(q2*vec2(1.,.42));c=mix(pu,vec3(.03,.06,.20),tint(s));c+=mix(vec3(1.,.2,.5),vec3(1.,.7,.3),.4)*smoothstep(rad,.05,d)*.75*pow(1.-max(dot(n,-r),0.),1.5);float g=wire(s.x.xy,34./uSpan,s.z);c+=mix(cy,pk,smoothstep(3.,22.,s.z))*g*(.75+1.2*clamp(s.a.z/(.03*uSpan+.1)+.2,0.,1.));c+=cy*smoothstep(.34,.5,foamOf(s)+.45*rim(s,.08))*.85;c+=pk*rings(s)*.5;c=mix(c,vec3(.98,.32,.50)*.55,smoothstep(14.,70.,s.z)*.65);}
				O=vec4(c,1.);}` }, { code: GLOW + SCREEN + `
			void main(){vec2 o=vec2(1.5,0)*uPx/uRes;float t=uSeconds,j=step(.985,vn(vec2(floor(uv.y*80.),floor(t*7.))))*.006;vec2 p=uv+vec2(j,0);vec3 c=vec3(texture(uPrev,p+o).r,texture(uPrev,p).g,texture(uPrev,p-o).b);c=over(c,glow(p,2.)*.62);float y=gl_FragCoord.y/uPx;c*=.90+.12*sin(y*2.094);c*=1.-.7*dot(uv-.5,uv-.5);c+=grainOf(gl_FragCoord.xy/uPx/2.)*.05;O=vec4(c,1.);}` }],
	},
	{
		id: "chart", name: "海图", steep: true, note: "等深线和数字都读自引擎此刻的水深，单位米", hold: 10, text: "digits",
		passes: [{ code: `
			float lineOf(float v,float w){float d=max(fwidth(v),1e-5);return smoothstep(w+1.,w,abs(fract(v-.5)-.5)/d)*smoothstep(.8,.3,d);}
			float digit(vec2 q,float n){if(q.x<0.||q.x>1.||q.y<0.||q.y>1.)return 0.;return textureLod(uText,vec2((n+q.x)/12.,1.-q.y),0.).r;}
			void main(){S s=at(uv);vec3 r=ray(uv),c;vec2 px=gl_FragCoord.xy/uPx;vec3 pap=${ink("#f5eedb")},nk=${ink("#24303c")},mg=${ink("#a8336e")};
				if(s.m<.5||s.z>40.){c=pap;float a=atan(r.x,-r.z)*57.2958,w=fwidth(a);if(s.m>.5)c=mix(pap,${ink("#d9c795")},.55);float t=smoothstep(w*1.4,w*.4,abs(fract(a/5.-.5)-.5)*5.)*step(r.y,.030)+smoothstep(w*1.4,w*.4,abs(fract(a/10.-.5)-.5)*10.)*step(r.y,.05);if(s.m<.5)c=mix(c,mg,clamp(t,0.,1.)*step(0.,r.y)*.8);vec2 k=ink(uv,.8);c=mix(c,nk,k.x*.7);}
				else if(s.m<1.5){c=mix(${ink("#efd9a0")},${ink("#d8bd7a")},smoothstep(0.,uSpan*.10,s.w.x));c=mix(c,${ink("#c5cfa0")},smoothstep(.3,.6,s.w.y)*.8);float st=max(.25,uSpan*.0125);c*=.90+.14*(dot(s.n,uSun)*.5+.5);c=mix(c,${ink("#7a5a30")},max(lineOf(s.w.x/st,.2)*.45,lineOf(s.w.x/st/5.,.7)*.8));}
				else{float t=tint(s);c=t<.28?${ink("#8fc3da")}:t<.55?${ink("#b4d9e6")}:t<.74?${ink("#d6eaec")}:pap;c*=.94+.10*clamp(.5+s.n.x*3.,0.,1.);float st=uDeep>10.?5.:uDeep>2.?.5:uDeep>1.?.25:.1;float l=s.w.x<90.?max(lineOf(s.w.x/st,.2)*.55,lineOf(s.w.x/st/5.,.8)):0.;c=mix(c,${ink("#2f6f96")},l);
					float g=uSpan/13.;vec2 id=floor(s.x.xy/g);float m=0.;
					for(int y=-1;y<2;y++)for(int x=-1;x<2;x++){vec2 o=(id+vec2(x,y)+.5)*g;if(any(lessThan(o,vec2(0)))||any(greaterThan(o,vec2(uSpan))))continue;vec4 f=textureLod(uSurface,o/uSpan,0.);float d=f.y*uScale;if(d<.02*uDeep)continue;
						vec4 q=clipAt(vec3(o.x/uScale,f.x,o.y/uScale));vec2 b=(uv-(.5+.5*q.xy/q.w))*uRes/uPx/vec2(11.5,25.);float a=d<10.?floor(d):floor(mod(d/10.,10.)),e=d<10.?floor(fract(d)*10.):floor(mod(d,10.));
						m=max(m,digit(b+vec2(1.05,.5),a));m=max(m,digit((b+vec2(.0,d<10.?.62:.5))/(d<10.?.70:1.),e));}
					c=mix(c,nk,m*.92);
					float gr=max(lineOf(s.x.x/(uSpan*.25),.1),lineOf(s.x.y/(uSpan*.25),.1));c=mix(c,nk,gr*.40);
					float fo=foamOf(s)+.3*rim(s,.07);vec2 h=floor(px/4.);c=mix(c,mg,step(length(px-(h+.5)*4.),1.15)*smoothstep(.34,.44,fo)*.85);}
				vec2 k=ink(uv,1.);if(s.z<=40.)c=mix(c,nk,max(k.x,smoothstep(.2,.5,k.y)*.35)*.85);vec2 q=min(uv,1.-uv)*uRes/uPx;float m=min(q.x,q.y);float al=q.x<q.y?px.y:px.x;if(m<24.)c=pap;c=mix(c,nk,smoothstep(1.3,.5,abs(m-24.))+smoothstep(1.,.4,abs(m-15.))+step(15.,m)*step(m,24.)*step(.5,fract(al/64.)));
				c*=.965+.06*paper(px);c-=.05*smoothstep(.6,.8,fbm(px/210.));O=vec4(c,1.);}` }],
	},
];
export const FINISH = `
in vec2 uv; uniform sampler2D uPrev; uniform vec2 uRes; uniform float uRaw; out vec4 O;
float l(vec3 c){return dot(c,vec3(.299,.587,.114));}
void main(){
	vec2 e=1./uRes;vec3 m=texture(uPrev,uv).rgb;if(uRaw>.5){O=vec4(m,1.);return;}
	float a=l(texture(uPrev,uv+e*vec2(-1,-1)).rgb),b=l(texture(uPrev,uv+e*vec2(1,-1)).rgb),c=l(texture(uPrev,uv+e*vec2(-1,1)).rgb),d=l(texture(uPrev,uv+e).rgb),o=l(m),lo=min(o,min(min(a,b),min(c,d))),hi=max(o,max(max(a,b),max(c,d)));
	if(hi-lo<max(.05,hi*.125)){O=vec4(m,1.);return;}
	vec2 v=vec2(-((a+b)-(c+d)),(a+c)-(b+d));float k=1./(min(abs(v.x),abs(v.y))+max((a+b+c+d)*.03125,.0078));v=clamp(v*k,-6.,6.)*e;
	vec3 x=.5*(texture(uPrev,uv+v*(1./3.-.5)).rgb+texture(uPrev,uv+v*(2./3.-.5)).rgb),y=x*.5+.25*(texture(uPrev,uv-v*.5).rgb+texture(uPrev,uv+v*.5).rgb);float q=l(y);O=vec4(q<lo||q>hi?x:y,1.);
}`;
