import { camera, skyLight, groundVertex, groundFragment, mesh, grid } from "./coastal-gpu.mjs";
import { glslNetwork } from "./water-model.mjs";
import { createCoastalTransport } from "../../hydro/live/coastal-transport.mjs";

// Integer wave vectors make the two physical patches seamless. Store height,
// both first derivatives and slope energy so filtering preserves roughness.
export function oceanSpectrum(period, longest, shortest, wind, heading, rms) {
	const modes = [], count = 36;
	const windFactor = Math.sqrt(Math.max(0,wind)/10);
	for (let i=0; i<count; i++) {
		const angle = heading + 1.2*Math.sin(i*2.399963);
		const cycles = period/longest * (longest/shortest)**(i/(count-1));
		const x = Math.round(cycles*Math.cos(angle)), z = Math.round(cycles*Math.sin(angle));
		if (modes.some(m => m.x === x && m.z === z)) continue;
		const k = 2*Math.PI*Math.hypot(x,z)/period;
		modes.push({x,z,k,omega:Math.sqrt(9.81*k + .000072*k**3), phase:(i+1)**2 % (2*Math.PI)});
	}
	const slope = rms * windFactor * Math.sqrt(2/modes.length);
	for (const m of modes) m.amplitude = slope/m.k;
	return {period,modes};
}

export function sampleSpectrum({period,modes}, x, z, time) {
	let height=0, dx=0, dz=0;
	const k = 2*Math.PI/period;
	for (const m of modes) {
		const p = k*(m.x*x+m.z*z) + m.phase - m.omega*time;
		height += m.amplitude*Math.cos(p);
		const slope = -k*m.amplitude*Math.sin(p);
		dx += slope*m.x;
		dz += slope*m.z;
	}
	return [height,dx,dz,dx*dx+dz*dz];
}

export function wavePatch(gpu, spectrum, size) {
	const {period,modes} = spectrum;
	const shader = gpu.program("Wind waves "+period+" m", `
		in vec2 uv;
		uniform float seconds;
		out vec4 fieldOut;
		void main(){
			vec3 wave=vec3(0.);
			${modes.map(({x,z,amplitude,omega,phase}) => `{
				vec2 k=2.*PI*vec2(${x}.0,${z}.0);
				float p=dot(k,uv)+${phase.toFixed(9)}-${omega.toFixed(9)}*seconds;
				wave+=${amplitude.toFixed(10)}*vec3(cos(p),-sin(p)*k/${period.toFixed(6)});
			}`).join("\n")}
			fieldOut=vec4(wave,dot(wave.yz,wave.yz));
		}`);
	const out = gpu.target(size,size,[{format:gpu.gl.RGBA16F,linear:true,mip:true,repeat:true}]);
	return {
		texture:out.tex[0],
		update(seconds){
			gpu.run(shader,out,{seconds});
			gpu.mipmaps(out.tex[0]);
		},
		check(seconds){
			// Diagnostic only. Match the fragment centre, allowing for RGBA16F storage.
			const {gl}=gpu, pixel=new Float32Array(4);
			const i=Math.floor(size*.31), j=Math.floor(size*.67);
			const expected=sampleSpectrum(spectrum,(i+.5)*period/size,(j+.5)*period/size,seconds);
			const previous=gl.getParameter(gl.READ_FRAMEBUFFER_BINDING);
			gl.bindFramebuffer(gl.READ_FRAMEBUFFER,out.f);
			gl.readPixels(i,j,1,1,gl.RGBA,gl.FLOAT,pixel);
			gl.bindFramebuffer(gl.READ_FRAMEBUFFER,previous);
			for(let c=0;c<4;c++){
				if(!Number.isFinite(pixel[c]) || Math.abs(pixel[c]-expected[c])>.0001+.002*Math.abs(expected[c]))
					throw Error(`Wave patch ${period} m at ${seconds} s: ${pixel[c]} != ${expected[c]}`);
			}
		},
	};
}

const metricWaves = `
uniform float uScale;
uniform vec2 periods;
uniform sampler2D chopMap,capillaryMap;
vec2 metres(vec2 p){return (p-D0)*uScale;}
`;

// The surface history carries height, wet thickness, floating froth and air.
// Backtrace the floating layer separately from the volume tracer.
const history = `
uniform sampler2D column,bottomMap,previous;
uniform float elapsed,secondsStep;
in vec2 uv;
out vec4 surface;
vec2 sampleLevel(ivec2 k){
	k=clamp(k,ivec2(0),textureSize(column,0)-1);
	float b=texelFetch(bottomMap,k,0).r;
	float h=max(0.,texelFetch(column,k,0).x+max(-b,0.));
	return vec2(h+b,h);
}
void main(){
	ivec2 k=ivec2(gl_FragCoord.xy);
	vec4 s=texelFetch(column,k,0);
	vec2 ground=texelFetch(bottomMap,k,0).rg;
	vec2 cell=sampleLevel(k);
	float level=cell.x,h=cell.y;
	vec2 velocity=s.yz/max(h,.02);
	vec4 carried=texture(previous,uv-velocity*elapsed/DS);
	// Limit isolated spikes before computing the shoaling correction.
	float total=0.,weight=0.;
	vec4 outer;
	for(int j=0;j<4;j++){
		ivec2 shift=ivec2(j==0?1:j==1?-1:0,j==2?1:j==3?-1:0);
		vec2 adjacent=sampleLevel(k+shift),farther=sampleLevel(k+2*shift);
		if(adjacent.y>.006){total+=adjacent.x;weight++;}
		outer[j]=farther.y>.02?farther.x:level;
	}
	if(h<.004)level=weight>0.?min(total/weight,ground.x-.012):ground.x-.12;
	else if(weight>=2. && h>.01){
		float mean=total/weight,delta=level-mean;
		level=max(ground.x+.004,mean+.18*delta+.82*clamp(delta,-.012,.012));
	}
	float slope=length(outer.xz-outer.yw)*float(textureSize(column,0).x)/(4.*DS);
	float still=-ground.x;
	if(still>.07&&h>.03){
		float relative=clamp(mix(level,dot(outer,vec4(.25)),.35)/still,-.42,.5);
		float steep=min(slope,.6);
		vec4 features[1],rise[1];
		features[0]=vec4(3.*relative,3.*steep,.8*log(clamp(still,.12,1.3))+.6,0.);
		shoal(features,rise);
		float lift=clamp(.1*rise[0].x*sat(12.*(abs(relative)+steep)),-.08,.30);
		level=max(level+still*lift*smoothstep(.07,.16,still),ground.x+.01);
	}
	// Volume aeration is not projected white area: only breaking fronts
	// deposit froth, which then advects and drains independently.
	float speed=length(velocity);
	float breaking=max(smoothstep(.2,.42,slope),smoothstep(.45,.9,speed));
	float runup=smoothstep(.55,1.05,slope)*smoothstep(.02,.09,h)*
		(1.-smoothstep(.5,1.,ground.y))*smoothstep(.25,.6,speed);
	// Deposit short-lived caps on steep, convex crests. Use real
	// seconds for wind foam, and model time for column advection.
	float convexity=max(0.,level-dot(outer,vec4(.25)))*float(textureSize(column,0).x)/(2.*DS);
	float peak=smoothstep(.035,.18,convexity)*smoothstep(.09,.28,slope);
	float source=max(runup,smoothstep(.16,.85,s.w)*breaking);
	float froth=carried.z+max(0.,source-carried.z)*(1.-exp(-9.*elapsed));
	froth=max(0.,froth-elapsed*(.028+.045*froth));
	froth=mix(froth,max(froth,peak),1.-exp(-secondsStep*4.))*exp(-secondsStep*.22);
	float air=carried.w+max(0.,max(.9*runup,s.w*breaking)-carried.w)*(1.-exp(-7.*elapsed));
	surface=vec4(level,h,froth*smoothstep(.002,.03,h),air*exp(-elapsed*1.15));
}`;

const waterVertex = camera + metricWaves + `
layout(location=0) in vec2 coord;
uniform sampler2D surface;
uniform float meshLod;
out vec3 point;
void main(){
	vec2 xz=D0+coord*DS;
	vec4 columnAt=textureLod(surface,coord,0.);
	float chop=textureLod(chopMap,metres(xz)/periods.x,meshLod).x;
	point=vec3(xz.x,columnAt.x+chop*smoothstep(.1,2.,columnAt.y*uScale)/uScale,xz.y);
	gl_Position=clipAt(point);
}`;

const field = `
uniform sampler2D surface,bottomMap;
vec2 gradient(vec2 uv){
	vec2 dx=vec2(1./float(textureSize(surface,0).x),0.);
	vec4 h=textureLod(surface,uv,0.);
	vec4 a=textureLod(surface,uv-dx,0.),b=textureLod(surface,uv+dx,0.);
	vec4 c=textureLod(surface,uv-dx.yx,0.),d=textureLod(surface,uv+dx.yx,0.);
	return vec2((b.y>0.?b.x:h.x)-(a.y>0.?a.x:h.x),(d.y>0.?d.x:h.x)-(c.y>0.?c.x:h.x))/(2.*DS*dx.x);
}
`;

// Ray-bundle compression on the receiver plane, relative to a flat surface.
const focus = field + `
uniform vec3 uSun;
in vec2 uv;
out vec4 energy;
void main(){
	vec2 g=gradient(uv);
	vec3 ray=refract(-uSun,normalize(vec3(-g.x,1.,-g.y)),1./1.34);
	vec3 flatRay=refract(-uSun,vec3(0,1,0),1./1.34);
	float h=texture(surface,uv).y;
	vec2 hit=uv*DS+(ray.xz/max(.3,-ray.y)-flatRay.xz/(-flatRay.y))*min(1.5,h);
	vec2 x=dFdx(hit),y=dFdy(hit);
	float width=DS/float(textureSize(surface,0).x);
	float compression=width*width/max(abs(x.x*y.y-y.x*x.y),.25*width*width);
	energy=vec4(mix(1.,compression,smoothstep(0.,.08,h)),0,0,1);
}`;

const fragment = camera + skyLight + field + metricWaves + `
uniform sampler2D bedColor,sceneDepthMap,noiseMap,focusMap,groundLight;
uniform vec3 effects;
uniform float clockTime,uFogDensity;
in vec3 point;
out vec4 color;
bool insideBasin(vec2 uv){return all(greaterThanEqual(uv,vec2(0)))&&all(lessThanEqual(uv,vec2(1)));}
float intersectBed(vec3 ray){
	float nearT=0.,farT=.015;
	for(int j=0;j<15;j++){
		vec3 p=point+ray*farT;
		vec2 uv=dom(p.xz);
		if(!insideBasin(uv))break;
		if(p.y<textureLod(bottomMap,uv,0.).r){
			for(int n=0;n<5;n++){
				float mid=(nearT+farT)*.5;
				vec3 q=point+mid*ray;
				if(q.y>textureLod(bottomMap,dom(q.xz),0.).r)nearT=mid;
				else farT=mid;
			}
			return farT;
		}
		nearT=farT;
		farT=farT*1.45+.015;
	}
	return -1.;
}
vec3 transmitted(vec3 albedo,float depth,vec3 ray,float sunCos,float gain){
	vec4 inputData[2],answer[3];
	float path=depth*mix(.62,1.,smoothstep(.2,1.4,depth));
	inputData[0]=vec4(.35*log(clamp(path,.01,25.)),4.*(clamp(-ray.y,.64,1.)-.8),
		5.*(sunCos-.85),albedo.r*2.-.6);
	inputData[1]=vec4(albedo.gb*2.-.6,0.,0.);
	transfer(inputData,answer);
	for(int j=0;j<3;j++)answer[j]=log(1.+exp(clamp(answer[j],-24.,24.)));
	vec3 sun=uSunC*max(0.,uSun.y)*.979*(1.-pow(1.-sat(uSun.y),5.));
	vec3 diffuse=mix(vec3(dot(uSkyE,vec3(.3,.5,.2))),uSkyE,.75);
	vec3 sunBed=vec3(answer[0].w,answer[1].xy)*.2;
	vec3 skyWater=vec3(answer[1].zw,answer[2].x)*.006;
	vec3 skyBed=answer[2].yzw*.2;
	return ((answer[0].xyz*.006+sunBed*gain)*sun+(skyWater+skyBed)*diffuse+
		skyBed*sun*vec3(.17,.19,.175))*(1.75/1.7956);
}
void main(){
	vec2 uv=dom(point.xz),screen=gl_FragCoord.xy/vec2(textureSize(sceneDepthMap,0));
	vec4 h=texture(surface,uv),land=texture(sceneDepthMap,screen);
	vec3 eye=uEyeAt-point,V=normalize(eye);
	float dist=length(eye);
	vec2 slope=gradient(uv),p=metres(point.xz);
	vec4 chop=texture(chopMap,p/periods.x);
	// A second, rotated fetch breaks up the rectangular repeat pattern.
	mat2 turn=mat2(.8,.6,-.6,.8);
	vec4 ripple=texture(capillaryMap,turn*p/periods.y);
	vec2 fine=chop.yz+transpose(turn)*ripple.yz;
	float variance=max(0.,chop.w-dot(chop.yz,chop.yz))+max(0.,ripple.w-dot(ripple.yz,ripple.yz));
	vec2 drift=p-clockTime*vec2(.18,.29)+chop.yz;
	vec3 bubbles=texture(noiseMap,drift/3.2).rgb;
	vec3 lace=texture(noiseMap,turn*drift/.53).rgb;
	bubbles=mix(bubbles,lace,.35);
	float wet=smoothstep(.1,2.,h.y*uScale);
	float cap=wet*smoothstep(.04,.24,chop.x)*smoothstep(.24,.52,length(slope+chop.yz));
	float coverage=max(h.z,cap);
	coverage=sat(coverage*(.65+bubbles.g)+.24*(lace.b-.5)*smoothstep(.04,.35,coverage));
	if(h.y<.0025||(land.x>0.&&land.x<sceneDepth(point)))discard;
	vec2 tilt=slope+fine*wet*mix(1.,.28,coverage);
	vec3 N=normalize(vec3(-tilt.x,1.,-tilt.y));
	N=normalize(N+V*max(.03-dot(N,V),0.));
	float nv=sat(dot(N,V)),F=.021+.979*pow(1.-nv,5.);
	vec3 mirror=reflect(-V,N);
	mirror.y=max(.012,mirror.y);
	float rough=sqrt(.045*.045+variance*wet+coverage*.12);
	vec3 reflection=mir(mirror,3.+log2(1.+rough*16.));
	float t=intersectBed(mirror);
	if(t>0.){
		vec3 reef=point+t*mirror;
		vec2 pixel=proj(reef);
		if(insideBasin(pixel)&&abs(textureLod(sceneDepthMap,pixel,0.).x-sceneDepth(reef))<.7)
			reflection=textureLod(groundLight,pixel,0.).rgb;
	}
	vec2 st=.5*slope+.42*fine;
	st/=1.+.8*length(st);
	vec3 T=mix(-V,refract(-V,normalize(vec3(-st.x,1.,-st.y)),1./1.34),effects.x);
	float travel=intersectBed(T);
	vec3 hit=point+T*(travel>0.?travel:h.y/max(-T.y,.3));
	float D=max(.004,point.y-hit.y);
	vec3 bed=textureLod(bedColor,dom(hit.xz),0.).rgb;
	vec3 lightRay=refract(-uSun,vec3(0,1,0),1./1.34);
	float gain=textureLod(focusMap,dom(hit.xz+lightRay.xz*D/lightRay.y),0.).r;
	vec3 water=transmitted(bed,D,T,-lightRay.y,mix(1.,gain,effects.z));
	float air=(1.-exp(-2.4*max(h.w,.62*h.z)))*smoothstep(0.,.12,h.y);
	vec3 irradiance=uSkyE+uSunC*max(0.,uSun.y);
	water=mix(water,irradiance*mix(vec3(.052,.104,.102),vec3(.15,.195,.195),h.w),air);
	vec3 rgb=water*(1.-F)+reflection*F*effects.y;
	vec3 halfV=normalize(V+uSun);
	rough=clamp(rough,.045,1.);
	float a=pow(rough,4.),denom=1.+(a-1.)*pow(sat(dot(halfV,N)),2.);
	float spec=min(60.,a/(PI*denom*denom));
	rgb+=effects.y*uSunC*spec*.25*(.021+.979*pow(1.-sat(dot(halfV,V)),5.))/max(nv,.15);
	float density=(coverage-.45)*.62+.5*coverage*max(coverage-.35,0.)+.10*(bubbles.g-.43);
	float fresh=.12+.88*smoothstep(.15,.65,h.w);
	float radius=.003+(.012+.03*fresh)*sqrt(max(density,0.))+
		(bubbles.g-.4)*.011*(1.-.75*smoothstep(.1,.4,density))+(.015+.05*fresh)*(bubbles.b-.5);
	float layer=max(0.,radius*smoothstep(-.16,.24,density));
	float optical=layer*mix(26.,58.,fresh)*(.30+1.4*bubbles.b)*smoothstep(0.,.1,coverage);
	vec2 grad=vec2(dFdx(layer),dFdy(layer))/max(fwidth(p),vec2(.001));
	vec4 inputs[2],scatterOut[1];
	inputs[0]=vec4(log(1.+optical)*.7-1.,clamp(grad/vec2(1.2,1.),-2.,2.),2.*max(.05,dot(N,uSun))-1.);
	inputs[1]=vec4(2.*max(.2,nv)-1.,0,0,0);
	scatter(inputs,scatterOut);
	vec3 response=1.3/(1.+exp(-scatterOut[0].xyz));
	vec3 white=(response.x*vec3(.95,1.,1.05)*uSunC+response.y*
		(uSkyE*vec3(1.05,1.,.93)+uSunC*uSun.y*vec3(.075,.071,.064)))/PI;
	rgb=mix(rgb,rgb*response.z+white,smoothstep(0.,.30,optical));
	color=vec4(encode(mix(uFog,rgb,exp(-pow(dist*4.*uFogDensity,2.)))),1.);
}`;

export function createDefaultWater(gpu, weights, foam, scene, view) {
	const { gl, canvas, target, program, run, use, texture } = gpu;
	const { width, height } = canvas, size = scene.solverGrid;
	const transport = createCoastalTransport(gpu, { weights }, { size });
	const linear = { format: gl.RGBA16F, linear: true };
	const groundProgram = program("Terrain", groundFragment, groundVertex);
	const drawBed = mesh(gpu, scene.terrain.indices, ["positions","normals","colors"].map(k => [scene.terrain[k],3]));
	const span = 8*view.scale;
	const meshSize = Math.max(size,Math.min(512,Math.ceil(span)));
	const drawSea = grid(gpu, meshSize);
	const {wind_speed:wind=8,wind_dir:heading=0} = scene.weather ?? {};
	if (!Number.isFinite(wind) || !Number.isFinite(heading)) throw Error("Invalid wind vector");
	const medium = oceanSpectrum(48,12,1,wind,heading,.105);
	const micro = oceanSpectrum(1.28,.42,.04,wind,heading+Math.atan2(.6,.8),.075);
	const chop = wavePatch(gpu,medium,256), capillary = wavePatch(gpu,micro,128);
	const bed = target(width,height,[linear,{format:gl.RGBA16F},linear],true);
	const sky = texture(...scene.skySize,{...linear,mip:true,repeat:true});
	gpu.upload(sky,scene.sky);
	gpu.mipmaps(sky);
	const bedColor = texture(scene.grid,scene.grid,linear);
	gpu.upload(bedColor,scene.bed);
	const bottomMap = texture(size,size,{linear:Boolean(gpu.floatLinear)});
	const layers = [target(size,size,[linear]),target(size,size,[linear])];
	const caustic = target(size,size,[linear]);
	const film = program("Floating foam",glslNetwork("shoal",weights.shoal)+history);
	const caustics = program("Ray bundle",focus);
	const water = program("Tessera water",glslNetwork("transfer",weights.water)+glslNetwork("scatter",weights.froth)+fragment,waterVertex);
	const backdrop = program("Dry terrain",camera+skyLight+`
		in vec2 uv;uniform sampler2D groundLight,sceneDepthMap;out vec4 color;
		void main(){
			float z=texture(sceneDepthMap,uv).r;
			vec3 dir=uForward+uRight*(uv.x*2.-1.)/uLens.x+uUp*(uv.y*2.-1.)/uLens.y;
			color=vec4(encode(z>0.?texture(groundLight,uv).rgb:sky(dir)),1.);
		}`);
	const lens=1/Math.tan(view.fov/2);
	const uniforms={periods:[medium.period,micro.period],chopMap:chop.texture,capillaryMap:capillary.texture,
		meshLod:Math.max(0,Math.log2(span/meshSize*chop.texture.w/medium.period)),
		uLens:[lens*height/width,lens],uForward:view.forward,uRight:view.side,uUp:view.up,
		uSun:scene.light.sun,uSunC:scene.light.sun_color,uSkyE:scene.light.sky,uFog:scene.light.fog,
		uScale:view.scale,uFogDensity:view.fog,uSky:sky,uBf:bottomMap,bottomMap,bedColor,
		groundLight:bed.tex[0],sceneDepthMap:bed.tex[1],noiseMap:foam,focusMap:caustic.tex[0]};
	let index=0,time=0;
	function assemble(elapsed) {
		chop.update(time);
		capillary.update(time);
		run(film,layers[1-index],{column:transport.field,bottomMap,previous:layers[index].tex[0],elapsed,secondsStep:elapsed*Math.sqrt(view.scale)});
		index=1-index;
		uniforms.surface=layers[index].tex[0];
		run(caustics,caustic,uniforms);
	}
	return {
		checkSpectrum(){
			chop.check(time);
			capillary.check(time);
		},
		get state(){return transport.field;},
		get bottom(){return bottomMap;},
		reset(tide,ground,initial){
			gpu.upload(bottomMap,ground);
			transport.reset(initial);
			time=index=0;
			uniforms.uTide=tide;
			const [x,y,z]=view.eye;
			uniforms.uEyeAt=[x/view.scale-4,(y-tide)/view.scale,z/view.scale+1.4];
			gpu.clear(bed);
			gl.enable(gl.DEPTH_TEST);
			use(groundProgram,uniforms);
			drawBed();
			gl.disable(gl.DEPTH_TEST);
			gpu.clear(layers[0]);
			assemble(0);
		},
		advance(seconds,inlet){
			const dt=seconds/Math.sqrt(view.scale);
			transport.advance(bottomMap,dt);
			time+=seconds;
			if(inlet)transport.force(inlet,bottomMap,time);
			assemble(dt);
		},
		draw({refraction,reflection,caustics}){
			run(backdrop,null,uniforms);
			use(water,{...uniforms,clockTime:time,effects:[refraction,reflection,caustics]});
			drawSea();
			gl.flush();
		},
	};
}
