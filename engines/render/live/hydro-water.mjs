// Water of the hydro engine by itself, drawn from its channels: how deep, how
// fast, foam, the shift of crests that go over, and the film a wave leaves.
// Everything between two cells is worked out here from physical laws.
import { camera, skyLight, groundVertex, groundFragment, mesh, grid } from "./water-gpu.mjs";
import { oceanSpectrum, wavePatch } from "./wind-waves.mjs";

const FINE = 512;

// Cubic B-spline over the nodes of the engine, whose first and last lie on the rim.
const spline = `
vec4 cubic(sampler2D m,vec2 t){
	vec2 n=vec2(textureSize(m,0)),p=clamp(t,0.,1.)*(n-1.),i=floor(p),f=p-i,g=1.-f;
	vec2 a=g*g*g/6.,b=(4.+f*f*(3.*f-6.))/6.,c=(4.+g*g*(3.*g-6.))/6.,d=f*f*f/6.;
	vec4 s=vec4(0);
	for(int y=0;y<4;y++)for(int x=0;x<4;x++){
		vec2 w=vec2(x==0?a.x:x==1?b.x:x==2?c.x:d.x,y==0?a.y:y==1?b.y:y==2?c.y:d.y);
		s+=w.x*w.y*texelFetch(m,clamp(ivec2(i)+ivec2(x-1,y-1),ivec2(0),ivec2(n)-1),0);
	}
	return s;
}
vec4 line(sampler2D m,vec2 t){
	vec2 n=vec2(textureSize(m,0)),p=clamp(t,0.,1.)*(n-1.);ivec2 i=ivec2(floor(p)),e=ivec2(n)-1;vec2 f=p-vec2(i);
	return mix(mix(texelFetch(m,i,0),texelFetch(m,min(i+ivec2(1,0),e),0),f.x),mix(texelFetch(m,min(i+ivec2(0,1),e),0),texelFetch(m,min(i+1,e),0),f.x),f.y);
}`;

// The surface between the cells: a smooth level cut by the fine bed, and where
// water runs thin down a slope its depth laid on that bed.
const composeShader = spline + `
in vec2 uv; uniform sampler2D uCells,uFlow,uFine; uniform float uNodes;
layout(location=0) out vec4 A; layout(location=1) out vec4 B;
void main(){
	float bed=texture(uFine,uv).x; vec2 e=vec2(1./${FINE}.,0.);
	vec2 tilt=vec2(texture(uFine,uv+e).x-texture(uFine,uv-e).x,texture(uFine,uv+e.yx).x-texture(uFine,uv-e.yx).x)*${FINE / 2}./uNodes;
	vec4 c=cubic(uCells,uv),l=line(uCells,uv);
	// Water that runs down a slope has the slope of the bed; a pool against a rock has not.
	float o=1./uNodes;vec2 lean=vec2(cubic(uCells,uv+vec2(o,0)).x-cubic(uCells,uv-vec2(o,0)).x,cubic(uCells,uv+vec2(0,o)).x-cubic(uCells,uv-vec2(0,o)).x)*.5;
	float d=max(0.,c.y),t2=dot(tilt,tilt),along=clamp(dot(lean,tilt)/max(t2,1e-9),0.,1.);
	float flat_=max(1.-smoothstep(.35,.8,along),smoothstep(.6,2.,d/max(sqrt(t2),1e-5)));
	float level=mix(bed+d,c.x,flat_),h=level-bed;
	if(l.y<=0.&&c.y<1e-5||c.y<1e-3/uNodes*8.&&t2>.6)h=min(h,-1e-4);
	vec4 v=cubic(uFlow,uv);
	A=vec4(bed+h,h,max(0.,c.z),max(0.,c.w)); B=v;
}`;

// Foam as it drifts: what the engine laid down, carried on between its cells.
const driftShader = `
in vec2 uv; uniform sampler2D uSurface,uMotion,uOld; uniform float uStep,uFresh; out vec4 O;
void main(){
	vec2 v=texture(uMotion,uv).xy; vec4 s=texture(uSurface,uv);
	float was=texture(uOld,uv-v*uStep/SIDE).x;
	float now=mix(was,s.z,1.-exp(-uFresh));
	O=vec4(now*step(0.,s.y),s.w,0.,1.);
}`;

// Bubbles: cells of three sizes, thin walls where little is left of them.
const bubbleShader = `
in vec2 uv; out vec4 O;
vec2 pick(vec2 p,float n){p=mod(p,n);return fract(sin(vec2(dot(p,vec2(127.1,311.7)),dot(p,vec2(269.5,183.3))))*43758.5453);}
vec2 cells(vec2 p,float n){
	p*=n;vec2 i=floor(p),f=p-i;float a=9.,b=9.;
	for(int y=-1;y<2;y++)for(int x=-1;x<2;x++){vec2 g=vec2(x,y);vec2 r=g+pick(i+g,n)-f;float d=dot(r,r);if(d<a){b=a;a=d;}else b=min(b,d);}
	return sqrt(vec2(a,b));
}
void main(){
	vec2 warp=.035*vec2(sin(2.*PI*(uv.y*3.+.2*sin(2.*PI*uv.x))),cos(2.*PI*(uv.x*2.+.3*sin(2.*PI*uv.y))));
	vec2 a=cells(uv+warp,7.),b=cells(uv+warp*.6,17.),c=cells(uv,41.);
	float net=1.-smoothstep(.0,.42,a.y-a.x),fine=1.-smoothstep(.0,.5,b.y-b.x),froth=1.-smoothstep(0.,.6,c.y-c.x);
	O=vec4(net*.52+fine*.31+froth*.17,c.x,fine,1.);
}`;

const micro = `
uniform sampler2D uSurface,uMotion,uChop,uFineWaves,uFoam,uBubbles;
uniform float uScale,uWind,uSeconds; uniform vec2 uPeriods; uniform vec4 uCaps;
vec2 metres(vec2 t){return t*SIDE*uScale;}
// slope of the resolved surface, taken only over wet neighbours
vec2 lean(vec2 t){
	vec2 e=vec2(1./${FINE}.,0.); vec4 m=textureLod(uSurface,t,0.);
	vec4 a=textureLod(uSurface,t+e,0.),b=textureLod(uSurface,t-e,0.),c=textureLod(uSurface,t+e.yx,0.),d=textureLod(uSurface,t-e.yx,0.);
	float ax=a.y>0.?a.x:m.x,bx=b.y>0.?b.x:m.x,cx=c.y>0.?c.x:m.x,dx=d.y>0.?d.x:m.x;
	return vec2(ax-bx,cx-dx)*${FINE / 2}./SIDE;
}`;

const causticVertex = micro + `
layout(location=0) in vec2 p; uniform sampler2D uFine; uniform vec3 uSun; out vec2 from,to; out float wet;
void main(){
	vec4 s=textureLod(uSurface,p,0.); vec2 g=lean(p)+textureLod(uChop,metres(p)/uPeriods.x,2.).yz*uWind; float h=max(0.,s.y);
	vec3 r=refract(-uSun,normalize(vec3(-g.x,1.,-g.y)),.75),q=refract(-uSun,vec3(0,1,0),.75);
	from=p*SIDE+q.xz/max(-q.y,.2)*h; to=p*SIDE+r.xz/max(-r.y,.2)*h; wet=h;
	gl_Position=vec4(to/SIDE*2.-1.,0.,1.);
}`;
const causticFragment = `
in vec2 from,to; in float wet; out vec4 O;
void main(){vec2 a=dFdx(from),b=dFdy(from),c=dFdx(to),d=dFdy(to);O=vec4(min(6.,abs(a.x*b.y-a.y*b.x)/max(abs(c.x*d.y-c.y*d.x),1e-9)));}`;

const waterVertex = camera + spline + `
layout(location=0) in vec2 p; uniform sampler2D uSurface,uShift,uChop,uFine; uniform float uScale,uWind; uniform vec2 uPeriods;
#ifdef FACETS
flat
#endif
out vec2 T; out vec3 P; out float over;
void main(){
	vec4 s=textureLod(uSurface,p,0.),m=cubic(uShift,p); T=p; over=m.w;
	float chop=textureLod(uChop,p*SIDE*uScale/uPeriods.x,0.).x*uWind/uScale*smoothstep(.0,2.,s.y*uScale);
	P=vec3(p.x*SIDE,s.x+chop,p.y*SIDE)+m.xyz;
	// A crest that goes over lands on the bed it reaches, not in it.
	if(dot(m.xyz,m.xyz)>0.&&s.y>0.)P.y=max(P.y,textureLod(uFine,across(P.xz),0.).x+.6*s.y);
	gl_Position=clipAt(P);
}`;

const waterFragment = camera + skyLight + micro + `
#ifdef FACETS
flat
#endif
in vec2 T; in vec3 P; in float over;
uniform sampler2D uFine,uGround,uTerrain,uCaustic; uniform vec2 uRes; uniform float uFogDensity,uRain; uniform vec3 uTake,uGive;
#ifdef LAYERS
uniform sampler2D uCalm;
layout(location=0) out vec4 O; layout(location=1) out vec4 oN; layout(location=2) out vec4 oW; layout(location=3) out vec4 oA; layout(location=4) out vec4 oX;
#else
out vec4 O;
#endif
float D(float c,float a){float q=c*c*(a*a-1.)+1.;return a*a/(PI*q*q);}
vec3 land(vec2 t,vec3 n,float seen){return texture(uTerrain,t).rgb*(uSkyE*(.46+.2*n.y)+uSunC*max(dot(n,uSun),0.)*seen);}
vec3 bedNormal(vec2 t){vec2 e=vec2(1.5/${FINE}.,0.);return normalize(vec3(-(texture(uFine,t+e).x-texture(uFine,t-e).x)*${FINE}./(3.*SIDE),1.,-(texture(uFine,t+e.yx).x-texture(uFine,t-e.yx).x)*${FINE}./(3.*SIDE)));}
bool out_(vec2 t){return any(lessThan(t,vec2(0)))||any(greaterThan(t,vec2(1)));}
void main(){
	vec4 s=texture(uSurface,T); float h=s.y;
	if(h<=0.)discard;
	float ahead=texelFetch(uGround,ivec2(gl_FragCoord.xy),0).x,z=sceneDepth(P); if(ahead>0.&&ahead<z-.0005)discard;
	vec3 V=normalize(uEyeAt-P); float far=length(uEyeAt-P); vec2 m=metres(T),v=texture(uMotion,T).xy;
	// waves too small for the cells: wind sea, capillaries, and what fast water does to its own skin
	float deep=smoothstep(.0,.35,h*uScale);
	vec4 a=texture(uChop,m/uPeriods.x),b=texture(uFineWaves,m/uPeriods.y),b2=texture(uFineWaves,(m.yx*vec2(1.,-1.)+uSeconds*.05)/uPeriods.y*.37);
	float speed=length(v)*sqrt(uScale),rough_=clamp(speed*.45-.12,0.,1.);
	vec2 raw=lean(T),g1=raw,f0=vec2(fract(uSeconds*.6),fract(uSeconds*.6+.5)),vm=v*sqrt(uScale)/.6;
	vec2 skin=mix(texture(uFineWaves,(m-vm*f0.x)/(uPeriods.y*1.7)).yz,texture(uFineWaves,(m-vm*f0.y)/(uPeriods.y*1.7)+.31).yz,abs(2.*f0.x-1.));
	vec2 g2=(a.yz*deep+(b.yz+.6*b2.yz)*sqrt(deep))*uWind+skin*rough_*1.6;
	float spread=max(0.,a.w-dot(a.yz,a.yz))*uWind*uWind*deep+max(0.,b.w-dot(b.yz,b.yz))*uWind*uWind+uRain*.02+rough_*.01;
	g1*=min(1.,1.6/max(length(g1),1e-4)); vec2 g=g1+g2; vec3 N=normalize(vec3(-g.x,1.,-g.y)),F_=normalize(vec3(-g1.x,1.,-g1.y));
	float nv=max(dot(N,V),.03);
	// light that enters: to the bed, or as far as the water lets it
	vec3 R=refract(-V,N,.75); vec3 q=P; float run_=0.,stepLength=max(h*.16,.004); bool hit=false;
	for(int i=0;i<22;i++){
		vec3 n=q+R*stepLength; vec2 t=across(n.xz); float ground_=texture(uFine,t).x;  // past the rim the bed goes on as it is there
		if(n.y<ground_){float lo=0.,hi=stepLength;for(int k=0;k<5;k++){float c=(lo+hi)*.5;vec3 w=q+R*c;if(w.y<texture(uFine,across(w.xz)).x)hi=c;else lo=c;}q+=R*hi;run_+=hi;hit=true;break;}
		q=n;run_+=stepLength;stepLength*=1.22;
	}
	float path=run_*uScale; vec2 bt=across(q.xz); vec3 under=vec3(0);
	float mist=smoothstep(0.,1.4,s.w);
	vec3 take=uTake+vec3(.9,.7,.65)*mist;
	if(hit){
		vec3 bn=bedNormal(bt); float down=max(0.,texture(uSurface,bt).x-q.y)*uScale;
		float gather=mix(1.,texture(uCaustic,bt).x,smoothstep(0.,.03*uScale,down)+.0);
		vec3 lit=.60*texture(uTerrain,bt).rgb*(uSkyE*(.42+.16*bn.y)*exp(-take*down)+uSunC*max(dot(bn,uSun),0.)*.92*gather*exp(-take*down*1.15));
		under=lit*exp(-take*path);
	}
	vec3 day=uSkyE*.55+uSunC*max(uSun.y,0.)*.5;
	vec3 body=day*(uGive+vec3(.20,.30,.29)*mist)*(1.-exp(-take*path));
	// thin crests with the sun behind them
	float back=pow(max(dot(-V,uSun*vec3(1,.25,1)),0.),3.)*smoothstep(.05,.5,length(g1));
	body+=uSunC*vec3(.02,.17,.14)*back;
	under+=body;
	// light thrown back: sky, or the land it meets
	vec3 r=reflect(-V,N); r.y=abs(r.y)+.004; r=normalize(r);
	float a2=clamp(sqrt(spread)*1.4+.03,.03,.6); vec3 thrown=mirrored(r,4.*a2);
	{vec3 p=P;float l=.03;for(int i=0;i<18;i++){p+=r*l;l*=1.33;vec2 t=across(p.xz);if(out_(t))break;float ground_=texture(uFine,t).x;if(p.y<ground_){vec3 n=bedNormal(t);thrown=mix(thrown,land(t,n,.85),smoothstep(0.,.05,ground_-p.y+.03));break;}}}
	float fres=.02+.98*pow(1.-nv,5.)/(1.+3.*a2);
	vec3 H=normalize(V+uSun); float nh=max(dot(N,H),0.),nl=max(dot(N,uSun),0.),vh=max(dot(V,H),0.);
	float al=max(a2*a2,.0025); vec3 glint=uSunC*min(D(nh,sqrt(al))*(.02+.98*pow(1.-vh,5.))*.25/max(nv,.12),14.)*step(0.,uSun.y)*nl;
	float edge=smoothstep(0.,.006*max(1.,1./uScale),h*max(uScale,1.));
	vec3 col=mix(under,thrown,fres*edge)+glint*edge;
	// foam breaks up into a net as it thins, and lies in the light like snow
	float tile=clamp(1.45*uScale,1e-4,12.); vec2 fm=m/tile,fv=v*sqrt(uScale)/.35/tile; float ph=fract(uSeconds*.35),pg=fract(uSeconds*.35+.5);
	vec4 x=mix(texture(uBubbles,fm-fv*ph),texture(uBubbles,fm-fv*pg+.37),abs(2.*ph-1.)),y=texture(uBubbles,fm*3.1+.2);
	float steep_=length(raw),falls=smoothstep(.9,2.2,steep_)*smoothstep(.0,.02,h*uScale)*smoothstep(.3,1.2,length(v)*sqrt(uScale)*2.8);
	vec2 fallTo=raw/max(steep_,1e-4); float strand=texture(uBubbles,vec2(dot(m,vec2(-fallTo.y,fallTo.x))/(.05*SIDE*uScale),P.y*uScale/(.25*SIDE*uScale)+uSeconds*1.1)).x;
	float froth=max(texture(uFoam,T).x+over*.8,falls*(.35+.9*strand)),lace=x.x*.7+y.x*.42;
	// a gale tears the tops off its waves and draws them out along the wind
	float top=a.x/max(uCaps.z,1e-5)+1.6*smoothstep(.1,.45,length(g1)),blown=texture(uBubbles,vec2(dot(m,uCaps.xy)*.012,dot(m,vec2(-uCaps.y,uCaps.x))*.07)).x;
	float solid_=max(froth,uCaps.w*deep*smoothstep(1.5,3.4,top)*.95);
	froth=max(froth,uCaps.w*deep*(smoothstep(1.5,3.4,top)*.95+.34*smoothstep(.4,.8,blown)));
	float cover=smoothstep(1.02-1.05*min(froth,1.),1.34-.98*min(froth,1.),lace+.12*froth)*smoothstep(.02,.12,froth);
	float body_=smoothstep(.35,1.25,froth+.35*(x.x-.4));
	vec3 white=mix(vec3(.50,.56,.57),vec3(.78,.81,.82),body_)*(uSkyE*(.50+.16*F_.y)+uSunC*(.16+.56*max(dot(normalize(F_+vec3((x.x-.5)*.5,0.,(y.x-.4)*.5)),uSun),0.)))*(.72+.36*y.x);
	col=mix(col,white,cover*mix(.62,.94,body_));
	col=mix(uFog,col,exp(-pow(z*4.*uFogDensity,2.)));
#ifdef LAYERS
	vec2 gn=g1+a.yz*deep*uWind*.7; vec3 n=normalize(vec3(-gn.x,1.,-gn.y));
#ifdef FACETS
	n=normalize(cross(dFdx(P),dFdy(P))); if(dot(n,V)<0.)n=-n;
#endif
	vec4 calm=texture(uCalm,T);
	O=vec4(col,z); oN=vec4(n,2.); oW=vec4(h*uScale,solid_,calm.x,texture(uCaustic,T).x);
	oA=vec4(v*sqrt(uScale)*2.8,(P.y-calm.y)*uScale,dot(glint,vec3(.33))*edge); oX=vec4(m,P.y*uScale,x.x);
#else
	O=vec4(encode(col),1.);
#endif
}`;

const backShader = camera + skyLight + spline + `
in vec2 uv; uniform sampler2D uLit,uGround,uShore,uSurface; uniform float uFogDensity; out vec4 O;
void main(){
	vec4 g=texture(uGround,uv); vec3 ray=uForward+uRight*(uv.x*2.-1.)/uLens.x+uUp*(uv.y*2.-1.)/uLens.y,c;
	if(g.x>0.){
		vec3 p=uEyeAt+ray*g.x; vec2 t=across(p.xz); vec4 w=cubic(uShore,t); vec3 lit=texture(uLit,uv).rgb;
		float pores=clamp(w.y,0.,1.),film=clamp(w.x,0.,1.),lay=clamp(w.z,0.,1.);
		lit*=mix(1.,.52,pores);                                       // water in the pores keeps light in
		vec3 v=normalize(-ray),r=reflect(-v,vec3(0,1,0)); r.y=max(abs(r.y),.01);
		lit=mix(lit,mirrored(r,.6),film*(.02+.98*pow(1.-max(v.y,0.),5.))*step(texture(uSurface,t).y,0.));
		lit=mix(lit,.8*(uSkyE*.8+uSunC*.6),smoothstep(.15,.9,lay)*.55*step(texture(uSurface,t).y,0.));
		c=mix(uFog,lit,exp(-pow(g.x*4.*uFogDensity,2.)));
	}else c=sky(ray);
	O=vec4(encode(c),1.);
}`;

// The same view as layers instead of a picture, for styles that draw it their own
// way: linear light and distance; normal and matter (0 sky, 1 land, 2 water);
// depth in metres, foam, nearness of the shore and gathered light; then the
// current, crest height and glint of water, or the colour and sunlight of land;
// last the place in metres. Past the rim the sea goes on to the horizon.
const layShader = camera + skyLight + spline + `
in vec2 uv; uniform sampler2D uLit,uGround,uTint,uShore,uSurface,uChop,uCalm; uniform float uFogDensity,uScale,uWind,uSeconds,uSea; uniform vec2 uPeriods; uniform vec3 uTake,uGive; uniform vec4 uRidge;
layout(location=0) out vec4 O; layout(location=1) out vec4 oN; layout(location=2) out vec4 oW; layout(location=3) out vec4 oA; layout(location=4) out vec4 oX;
float hash(float n){return fract(sin(n*91.7)*4375.5);}
float hill(float x){float i=floor(x),f=x-i;f=f*f*(3.-2.*f);return mix(hash(i),hash(i+1.),f);}
float ridge(float a){return uRidge.x*(.55*hill(a*uRidge.y+uRidge.z)+.28*hill(a*uRidge.y*2.7+3.)+.12*hill(a*uRidge.y*7.+1.)+.05*hill(a*uRidge.y*19.)-uRidge.w);}
void main(){
	vec4 g=texture(uGround,uv); vec3 ray=uForward+uRight*(uv.x*2.-1.)/uLens.x+uUp*(uv.y*2.-1.)/uLens.y,d=normalize(ray);
	float hit=ray.y<0.?-uEyeAt.y/ray.y:-1.; vec3 q=uEyeAt+ray*hit; vec2 o=across(q.xz);
	bool past=any(lessThan(o,vec2(.08)))||any(greaterThan(o,vec2(.92)));  // under the rim as well, where a trough lets the eye past the mesh
	if(uSea>.5&&hit>0.&&past&&(g.x<=0.||g.x>hit)){
		vec2 m=o*SIDE*uScale; vec4 a=texture(uChop,m/uPeriods.x),b=texture(uChop,m.yx/uPeriods.x*.23+uSeconds*.004);
		vec2 s=(a.yz+b.yz*.8)*uWind; vec3 n=normalize(vec3(-s.x,1.,-s.y)),r=reflect(d,n); r.y=abs(r.y)+.004;
		float path=g.x>0.?(g.x-hit)*length(ray)*uScale:1e3,soft_=.15+.4*smoothstep(4.,40.,hit),far=exp(-pow(hit*4.*uFogDensity,2.));
		vec3 c=(uSkyE*.55+uSunC*max(uSun.y,0.)*.5)*uGive*(1.-exp(-uTake*path));
		if(g.x>0.)c+=.6*texture(uLit,uv).rgb*exp(-uTake*path);
		float nv=max(dot(n,-d),.02),nh=max(dot(n,normalize(uSun-d)),0.); c=mix(c,mirrored(r,3.*soft_),.02+.98*pow(1.-nv,5.)/(1.+3.*soft_));
		float glint=pow(nh,mix(420.,90.,soft_))*mix(7.,2.,soft_); c+=uSunC*glint;
		O=vec4(mix(uFog,c,far),hit); oN=vec4(n,2.); oW=vec4(g.x>0.?max(0.,(g.x-hit)*-ray.y*uScale):99.,0.,1.,1.); oA=vec4(0.,0.,a.x*uWind,glint); oX=vec4(m,0.,.5); return;
	}
	if(g.x>0.){
		vec3 p=uEyeAt+ray*g.x; vec2 t=across(p.xz); bool in_=all(greaterThan(t,vec2(0)))&&all(lessThan(t,vec2(1)));
		vec4 w=in_?cubic(uShore,t):vec4(0); vec3 lit=texture(uLit,uv).rgb; vec4 tint=texture(uTint,uv);
		float dry=step(texture(uSurface,t).y,0.);
		lit*=mix(1.,.52,clamp(w.y,0.,1.)); vec3 r=reflect(d,vec3(0,1,0)); r.y=max(abs(r.y),.01);
		lit=mix(lit,mirrored(r,.6),clamp(w.x,0.,1.)*(.02+.98*pow(1.-max(-d.y,0.),5.))*dry);
		lit=mix(lit,.8*(uSkyE*.8+uSunC*.6),smoothstep(.15,.9,clamp(w.z,0.,1.))*.55*dry);
		O=vec4(mix(uFog,lit,exp(-pow(g.x*4.*uFogDensity,2.))),g.x);
		oN=vec4(g.z,sqrt(max(0.,1.-dot(g.zw,g.zw))),g.w,1.); oW=vec4(p.y*uScale,clamp(max(w.y,w.x),0.,1.),in_?texture(uCalm,t).x:0.,clamp(w.z,0.,1.)*dry); oA=vec4(tint.rgb*tint.rgb,tint.w); oX=vec4(t*SIDE*uScale,p.y*uScale,.5); return;
	}
	float az=atan(d.x,-d.z),up=ridge(az);
	oN=vec4(0),oW=vec4(0),oA=vec4(0),oX=vec4(0);
	if(uRidge.x>0.&&d.y<up){
		float s=(ridge(az+.012)-ridge(az-.012))*18.,k=.5+.5*clamp(s*sign(dot(uRight,uSun))+.3*(hill(az*90.+d.y*200.)-.5),-1.,1.);
		vec3 c=vec3(.10,.15,.07)*(uSkyE*.6+uSunC*k); O=vec4(mix(uFog,c,.42),90.); oN=vec4(normalize(-d*vec3(1,0,1)+uRight*(k-.5)*2.+vec3(0,.6,0)),1.); oW=vec4(d.y/max(up,1e-4)*40.,0.,0.,0.); oA=vec4(.10,.15,.07,k); oX=vec4(az*400.,0.,d.y*400.,.5); return;
	}
	O=vec4(sky(ray),0.);
}`;

// How near the shore is and how high the water stands all around.
const calmShader = `
in vec2 uv; uniform sampler2D uFrom; uniform vec2 uWay; uniform float uFirst; out vec4 O;
void main(){vec3 s=vec3(0);for(int i=-8;i<9;i++){float w=exp(-float(i*i)/22.);vec4 v=texture(uFrom,uv+uWay*float(i));float wet=step(0.,v.y);s+=w*(uFirst>.5?vec3(wet,v.x*wet,1.):vec3(v.xy,1.));}
	s/=s.z; O=uFirst>.5?vec4(s,1.):vec4(s.x,s.y/max(s.x,1e-3),0.,1.);}`;

export function createHydroWater(gpu, scene, view, { n, bed, wind = 0, heading = .6, rain = false, sea = false, ridge = [0, 1, 0, 0] }) {
	const { gl, program, target, texture, run, use, bind } = gpu, { width, height } = gpu.canvas, { scale, fov, eye } = view, span = 8 * scale;
	const half = { format: gl.RGBA16F, linear: true }, full = { format: gl.RGBA32F, linear: Boolean(gpu.floatLinear) };
	const compose = program("Surface between the cells", composeShader), drift = program("Drifting foam", driftShader), bubbles = program("Bubbles", bubbleShader);
	const focus = program("Gathered light", causticFragment, causticVertex), ground = program("Ground", groundFragment, groundVertex), water = program("Hydro water", waterFragment, waterVertex), back = program("Sky and ground", backShader);
	const cells = texture(n, n), flow = texture(n, n), shift = texture(n, n), shore = texture(n, n), fine = texture(FINE, FINE, full);
	const surface = target(FINE, FINE, [full, half]), foam = [0, 1].map(() => target(FINE, FINE, [half])), gathered = target(FINE, FINE, [{ ...half }]), gbuf = target(width, height, [half, { format: gl.RGBA16F }, half], true);
	const lace = target(FINE, FINE, [{ ...half, mip: true, repeat: true }]);
	run(bubbles, lace, {}), gpu.mipmaps(lace.tex[0]);
	{
		const at = new Float32Array(FINE * FINE * 4);
		for (let j = 0, k = 0; j < FINE; ++j) for (let i = 0; i < FINE; ++i, ++k) at[4 * k] = bed((i + .5) / FINE * span, (j + .5) / FINE * span) / scale;
		gpu.upload(fine, at);
	}
	const coarse = texture(scene.grid, scene.grid, half);
	{
		const m = scene.grid, at = new Float32Array(m * m * 4);
		for (let j = 0, k = 0; j < m; ++j) for (let i = 0; i < m; ++i, ++k) at[4 * k] = bed((i + .5) / m * span, (j + .5) / m * span) / scale;
		gpu.upload(coarse, at);
	}
	const terrain = texture(scene.grid, scene.grid, half), sky = texture(...scene.skySize, { ...half, repeat: true, mip: true });
	gpu.upload(terrain, scene.bed), gpu.upload(sky, scene.sky), gpu.mipmaps(sky);
	const blow = Math.max(wind, span > 20 ? 2.2 : span > 10 ? .6 : 0);
	const swell = oceanSpectrum(48, 12, 1, blow || 1, heading, .13), tall = Math.sqrt(swell.modes.reduce((sum, m) => sum + m.amplitude ** 2 / 2, 0));
	const chop = wavePatch(gpu, swell, 256), ripples = wavePatch(gpu, oceanSpectrum(1.28, .42, .04, blow || 1, heading + .64, .11), 128);
	const drawGround = mesh(gpu, scene.terrain.indices, [[scene.terrain.positions, 3], [scene.terrain.normals, 3], [scene.terrain.colors, 3]]), drawWater = grid(gpu, 384), drawLight = grid(gpu, 384);
	const lens = [height / width / Math.tan(fov / 2), 1 / Math.tan(fov / 2)];
	const base = {
		uEyeAt: eye.map(v => v / scale), uForward: view.forward, uRight: view.side, uUp: view.up, uLens: lens, uScale: scale,
		uSun: scene.light.sun, uSunC: scene.light.sun_color, uSkyE: scene.light.sky, uFog: scene.light.fog, uSky: sky, uFogDensity: view.fog, uFine: fine, uTerrain: terrain,
		uRes: [width, height], uPeriods: [48, 1.28], uWind: blow ? 1 : 0, uCaps: [Math.cos(heading), Math.sin(heading), tall, Math.min(1, Math.max(0, (wind - 6) / 16))], uRain: rain ? 1 : 0, uChop: chop.texture, uFineWaves: ripples.texture, uBubbles: lace.tex[0],
		uTake: [.36, .085, .062], uGive: [.008, .034, .040], uShift: shift, uShore: shore,
	};
	const pack = Array.from({ length: 4 }, () => new Float32Array(n * n * 4)), level = new Float32Array(n * n), known = new Uint8Array(n * n);
	let on = 0, seconds = 0, fresh = true, calm = null, kits = null;
	// Shaders and meshes of the layers, made when they are first asked for.
	const kit = facets => {
		const head = "#define LAYERS\n" + (facets ? "#define FACETS\n" : ""), swap = (text, ...pairs) => pairs.reduce((t, [a, b]) => { if (!t.includes(a)) throw new Error("Shader has no " + a); return t.replace(a, b); }, text);
		const keep = ["G=vec4(sceneDepth(P),P.y,1.,1.)", "G=vec4(sceneDepth(P),P.y,n.xz)"];
		const land = facets
			? program("Ground in facets", swap(groundFragment, ["in vec3 P,N,C;", "in vec3 P,N; flat in vec3 C;"], ["vec3 n=normalize(N);", "vec3 n=normalize(cross(dFdx(P),dFdy(P))); if(dot(n,uEyeAt-P)<0.)n=-n;"], keep), swap(groundVertex, ["out vec3 P,N,C;", "out vec3 P,N; flat out vec3 C;"]))
			: program("Ground in layers", swap(groundFragment, keep), groundVertex);
		const t = facets ? scene.facets : scene.terrain;
		return { land, wet: program("Water in layers", head + waterFragment, head + waterVertex), drawLand: t === scene.terrain ? drawGround : mesh(gpu, t.indices, [[t.positions, 3], [t.normals, 3], [t.colors, 3]]), drawWet: facets ? grid(gpu, 72) : drawWater };
	};
	return {
		// A set of layers of a size, and the drawing of the view into it.
		sheet(w, h) { return { w, h, ground: target(w, h, [half, half, half], true), out: target(w, h, [half, half, half, half, { format: gl.RGBA32F }], true) }; },
		lay(sheet, view, facets = false) {
			kits ??= { sky: program("Land, sea and sky in layers", layShader) };
			const { land, wet, drawLand, drawWet } = kits[facets] ??= kit(facets), args = { ...base, uEyeAt: view.eye.map(v => v / scale), uForward: view.forward, uRight: view.side, uUp: view.up, uLens: [sheet.h / sheet.w / Math.tan(view.fov / 2), 1 / Math.tan(view.fov / 2)], uSea: sea ? 1 : 0, uRidge: ridge };
			gpu.clear(sheet.ground), gl.enable(gl.DEPTH_TEST), use(land, { ...args, uCoarse: coarse }), drawLand(), gl.disable(gl.DEPTH_TEST);
			const [uLit, uGround, uTint] = sheet.ground.tex;
			gpu.clear(sheet.out), run(kits.sky, sheet.out, { ...args, uLit, uGround, uTint }), gl.enable(gl.DEPTH_TEST), use(wet, { ...args, uGround }), drawWet(), gl.disable(gl.DEPTH_TEST);
			return args;
		},
		// Beside the layers: the shore field once more for a frame.
		settle() {
			calm ??= { pass: program("Shore and mean level", calmShader), at: [0, 1].map(() => target(256, 256, [half])) };
			run(calm.pass, calm.at[0], { uFrom: base.uSurface, uWay: [1.5 / 256, 0], uFirst: 1 }), run(calm.pass, calm.at[1], { uFrom: calm.at[0].tex[0], uWay: [0, 1.5 / 256], uFirst: 0 });
			base.uCalm = calm.at[1].tex[0];
		},
		reset() {
			on = 0, seconds = 0, fresh = true;
			foam.forEach(f => gpu.clear(f)), gpu.clear(gbuf);
			gl.enable(gl.DEPTH_TEST), use(ground, { ...base, uCoarse: coarse }), drawGround(), gl.disable(gl.DEPTH_TEST);
		},
		// channels in the engine's metres, L of the scene's metres to one of them
		update({ depth, bed: low, foam: white, current, shift: moved, shore: left }, L, clock, dt) {
			const k = L / scale, [a, b, c, e] = pack, few = 1e-3;
			for (let i = 0; i < n * n; ++i) known[i] = depth[i] > few ? 1 : 0, level[i] = low[i] + depth[i];
			// The level goes on under the banks, so that the fine bed cuts the shoreline.
			for (let ring = 2; ring < 6; ++ring) for (let z = 0, i = 0; z < n; ++z) for (let x = 0; x < n; ++x, ++i) {
				if (known[i]) continue;
				let sum = 0, count = 0;
				for (let v = Math.max(0, z - 1); v <= Math.min(n - 1, z + 1); ++v) for (let u = Math.max(0, x - 1); u <= Math.min(n - 1, x + 1); ++u) if (known[v * n + u] && known[v * n + u] < ring) sum += level[v * n + u], ++count;
				if (count) level[i] = Math.min(sum / count, low[i] - .004), known[i] = ring;
			}
			for (let z = 0, i = 0; z < n; ++z) for (let x = 0; x < n; ++x, ++i) {
				let l = known[i] ? level[i] : low[i] - .05;
				if (known[i] === 1 && x && z && x < n - 1 && z < n - 1 && known[i - 1] === 1 && known[i + 1] === 1 && known[i - n] === 1 && known[i + n] === 1) l -= (level[i - 1] + level[i + 1] + level[i - n] + level[i + n] - 4 * level[i]) / 6;  // what the spline takes off a crest
				const j = 4 * i;
				a[j] = l * k, a[j + 1] = depth[i] > few ? depth[i] * k : 0, a[j + 2] = white ? white[2 * i] : 0, a[j + 3] = white ? white[2 * i + 1] : 0;
				b[j] = current ? current[2 * i] * k / clock : 0, b[j + 1] = current ? current[2 * i + 1] * k / clock : 0;
				for (let q = 0; q < 3; ++q) c[j + q] = moved ? moved[j + q] * k : 0, e[j + q] = left ? left[3 * i + q] : 0;
				c[j + 3] = moved ? moved[j + 3] : 0;
			}
			gpu.upload(cells, a), gpu.upload(flow, b), gpu.upload(shift, c), gpu.upload(shore, e);
			seconds += dt;
			run(compose, surface, { uCells: cells, uFlow: flow, uFine: fine, uNodes: n - 1 });
			run(drift, foam[1 - on], { uSurface: surface.tex[0], uMotion: surface.tex[1], uOld: foam[on].tex[0], uStep: dt, uFresh: fresh ? 50 : dt / clock * 3 }), on = 1 - on, fresh = false;
			chop.update(seconds), ripples.update(seconds);
			base.uSurface = surface.tex[0], base.uMotion = surface.tex[1], base.uFoam = foam[on].tex[0], base.uSeconds = seconds;
			gpu.clear(gathered), gl.enable(gl.BLEND), gl.blendFunc(gl.ONE, gl.ONE), use(focus, base), drawLight(), gl.disable(gl.BLEND);
			base.uCaustic = gathered.tex[0];
		},
		draw() {
			gl.bindFramebuffer(gl.FRAMEBUFFER, null), gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
			run(back, null, { ...base, uLit: gbuf.tex[0], uGround: gbuf.tex[1] });
			gl.enable(gl.DEPTH_TEST), bind(null), use(water, { ...base, uGround: gbuf.tex[1] }), drawWater(), gl.disable(gl.DEPTH_TEST), gl.flush();
		},
	};
}
