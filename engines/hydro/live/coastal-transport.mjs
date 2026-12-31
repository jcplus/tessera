import { glslNetwork } from "../../render/live/water-model.mjs";

// Cell-centred WebGL transport in model units. The host may supply variable
// frame intervals; only full 1/120 s increments advance the simulation.
export function createCoastalTransport(gpu, source, { size = 256 } = {}) {
	if (!Number.isInteger(size) || size < 4 || size > 256)
		throw new RangeError("Coastal WebGL grid size must be in [4,256].");
	const { gl, program, run, target } = gpu;
	const faces = target(size, size, [{}, {}, {}]);
	const steps = [target(size), target(size)];
	let front = 0, ticks = 0;
	const bounds = `const ivec2 END=ivec2(${size - 1});
	ivec2 inside(ivec2 p){return clamp(p,ivec2(0),END);}
	bool off(ivec2 p){return any(notEqual(p,inside(p)));}
	`;

	// Rotate the stencil, not the learned coefficients, for a north/south face.
	const face = bounds + `
	uniform sampler2D uS,uB;
	layout(location=0) out vec4 east;
	layout(location=1) out vec4 south;
	layout(location=2) out vec4 pressure;
	struct Column { float bed,depth,head,wet; vec2 velocity; };
	Column sampleColumn(ivec2 index,bool vertical){
		ivec2 k=inside(index);
		vec4 state=texelFetch(uS,k,0);
		float ground=texelFetch(uB,k,0).x;
		float h=max(0.,state.x+max(0.,-ground));
		vec2 v=state.yz*2.*h/(h*h+max(h*h,1e-4));
		return Column(ground,h,ground+h,sat(h/.02),vertical?v.yx:v);
	}
	float crossSlope(Column middle,Column plus,Column minus){
		return ((plus.head-middle.head)*plus.wet-(minus.head-middle.head)*minus.wet)*middle.wet;
	}
	vec4 exchange(ivec2 k,ivec2 axis,out vec2 push){
		bool turn=axis.y!=0;
		ivec2 side=axis.yx;
		Column l=sampleColumn(k,turn), r=sampleColumn(k+axis,turn);
		push=vec2(0);
		if(off(k+axis)||max(l.depth,r.depth)<=0.)return vec4(0);
		Column prev=sampleColumn(k-axis,turn),next=sampleColumn(k+2*axis,turn);
		Column lp=sampleColumn(k+side,turn),lm=sampleColumn(k-side,turn);
		Column rp=sampleColumn(k+axis+side,turn),rm=sampleColumn(k+axis-side,turn);
		vec2 wet=max(vec2(0),vec2(l.head,r.head)-max(l.bed,r.bed));
		vec4 slopes=vec4((wet.y-wet.x)*6.,(l.head-prev.head)*prev.wet*l.wet*6.,
			(next.head-r.head)*next.wet*r.wet*6.,crossSlope(l,lp,lm)*3.);
		vec4 along=vec4(crossSlope(r,rp,rm)*3.,prev.velocity.x,l.velocity.x,r.velocity.x);
		vec4 transverse=vec4(next.velocity.x,l.velocity.y,r.velocity.y,
			(lp.velocity.y-lm.velocity.y+rp.velocity.y-rm.velocity.y)*.25);
		float norm=sqrt(dot(slopes,slopes)+dot(along,along)+dot(transverse,transverse)+1e-6);
		vec4 features[5],result[2];
		features[0]=slopes/norm;
		features[1]=along/norm;
		features[2]=transverse/norm;
		features[3]=sqrt(vec4(wet,l.depth,r.depth)+1e-4)-.01;
		features[4]=vec4(min(norm,3.),clamp(4.*(l.bed-r.bed),-1.5,1.5),0,0);
		faceModel(features,result);
		float rate=.26666667*norm;
		float capacity=rate*max(wet.x,wet.y);
		float discharge=capacity*result[0].x;
		float blend=1./(1.+exp(-3.*result[0].z));
		push=rate*vec2(l.depth,r.depth)*vec2(result[0].w,result[1].x);
		return vec4(discharge,capacity*result[0].y*.5,
			discharge*(l.velocity.y*blend+r.velocity.y*(1.-blend)),max(0.,result[1].y)*norm/120.);
	}
	void main(){
		ivec2 k=ivec2(gl_FragCoord.xy);
		vec2 x,z;
		east=exchange(k,ivec2(1,0),x);
		south=exchange(k,ivec2(0,1),z);
		pressure=vec4(x,z);
	}`;
	const flux = program("Tessera coastal faces", glslNetwork("faceModel", source.weights.flux) + face);

	// Both paths constrain the predicted surface against the previous wet stencil.
	const crest = `
		float count=0.,level=0.;
		vec2 momentum=vec2(0.);
		for(int j=0;j<4;++j) {
			ivec2 k=clamp(I+ivec2(j==0?1:j==1?-1:0,j==2?1:j==3?-1:0),ivec2(0),ivec2(${size-1}));
			vec4 neighbor=texelFetch(uS,k,0);
			float bottom=texelFetch(uB,k,0).r;
			float water=max(0.,neighbor.x+max(0.,-bottom));
			if(water>.03){
				count+=1.;
				level+=water+bottom;
				momentum+=neighbor.yz;
			}
		}
		if(count>2.5 && h>.05){
			float offset=h+b-level/count;
			float weight=.9*sat((abs(offset)-.09)/.09);
			h=max(0.,h-weight*offset);
			q=mix(q,momentum/count,weight);
		}
		if(abs(h-h0)>.60){
			h=max(0.,clamp(h,h0-.60,h0+.60));
			q*=.5;
		}
		if(!(h<50.)||!(abs(q.x)+abs(q.y)<200.)){
			h=h0;
			q=vec2(0);
			c=0.;
		}
		q*=min(1.,3.*h/sqrt(dot(q,q)+1e-6));
`;

	function createIntegrator() {
		const inputs = `
		uniform sampler2D uS,uB,uA,uZ;
		uniform float uPart;
		const ivec2 X=ivec2(1,0),Z=ivec2(0,1);
		ivec2 at;
		vec4 edge(sampler2D t,ivec2 p){return off(p)?vec4(0):texelFetch(t,p,0);}
		float bed(ivec2 p){return texelFetch(uB,inside(p),0).r;}
		vec4 state(ivec2 p){return texelFetch(uS,inside(p),0);}
		float depth(vec4 s,float b){return max(0.,s.x+max(0.,-b));}
		`;
		return program("Tessera coastal transport and foam", bounds + inputs + `
		uniform sampler2D uP;
		out vec4 O;
		float budget(ivec2 k){
			float outflow=max(edge(uA,k).x,0.)+max(-edge(uA,k-X).x,0.)
				+max(edge(uZ,k).x,0.)+max(-edge(uZ,k-Z).x,0.);
			return min(1.,(depth(state(k),bed(k))+1e-5)/(uPart*outflow+1e-5));
		}
		float tracer(float f,ivec2 a,ivec2 b){return f*state(f>0.?a:b).w;}
		float ease(float a,float b,float v){float t=clamp((v-a)/(b-a),0.,1.);return t*t*(3.-2.*t);}
		void main(){
			at=ivec2(gl_FragCoord.xy);
			vec4 s=state(at);
			float floor_=bed(at), old=depth(s,floor_);
			vec4 a=edge(uA,at),l=edge(uA,at-X),south=edge(uZ,at),u=edge(uZ,at-Z);
			float center=budget(at);
			a.xyz*=uPart*(a.x>0.?center:budget(at+X));
			l.xyz*=uPart*(l.x>0.?budget(at-X):center);
			south.xyz*=uPart*(south.x>0.?center:budget(at+Z));
			u.xyz*=uPart*(u.x>0.?budget(at-Z):center);
			vec4 p=texelFetch(uP,at,0);
			float h=max(0.,old-(a.x-l.x+south.x-u.x));
			vec2 q=s.yz+vec2(-(a.y-l.y+south.z-u.z)+uPart*p.x+uPart*edge(uP,at-X).y,
				-(south.y-u.y+a.z-l.z)+uPart*p.z+uPart*edge(uP,at-Z).w);
			float c=(s.w*old-(tracer(a.x,at,at+X)-tracer(l.x,at-X,at)
				+tracer(south.x,at,at+Z)-tracer(u.x,at-Z,at)))/max(h,.002);
			vec2 gb=vec2(bed(at+X)-bed(at-X),bed(at+Z)-bed(at-Z))*16.;
			float slope=length(gb),rise=(h-old)*120./uPart,flow=dot(s.yz/max(old,.02),gb)/(.15+slope);
			float hit=max(ease(.35,1.3,slope)*ease(.10,.60,flow),
				ease(.5,1.6,slope)*ease(.10,.42,rise)*.8)*ease(.006,.03,old);
			float adv=ease(-.1,.03,rise),back=ease(.4,.08,old)*ease(.03,.25,-flow)*(1.-adv);
			c=clamp(c+uPart*(26.*(a.w+l.w+south.w+u.w)*adv+hit*5.5/120.)*(1.-c),0.,1.);
			c*=1.-uPart*(back*1.6+ease(.01,.002,h)*5.)/120.;

			ivec2 I=at;
			float b=floor_,h0=max(0.,-floor_);
			${crest}
			if(h<1e-5)q=vec2(0);
			c*=1.-uPart/120./1.6;
			if(!(c>=0. && c<=1.))c=0.;
			O=vec4(h-h0,q,c);
		}`);

	}
	const integrate = createIntegrator();
	return {
		reset(data = null) {
			front = 0;
			ticks = 0;
			if (data) gpu.upload(steps[0].tex[0], data, gl.FLOAT);
			else gpu.clear(steps[0]);
		},
		get field() { return steps[front].tex[0]; },
		advance(uB, modelSeconds) {
			if (!Number.isFinite(modelSeconds) || modelSeconds < 0) throw new RangeError("Invalid water timestep");
			ticks += modelSeconds * 120;
			const whole = Math.floor(ticks + 1e-9);
			ticks -= whole;
			for (let i = 0; i < whole; i++) this.step(uB);
		},
		step(uB, uPart = 1) {
			if (!(uPart > 0 && uPart <= 1)) throw new RangeError("Invalid model tick");
			const uS = steps[front].tex[0];
			run(flux, faces, { uS, uB });
			const uA = faces.tex[0], uZ = faces.tex[1], uP = faces.tex[2];
			run(integrate, steps[1 - front], { uS, uB, uA, uZ, uP, uPart });
			front = 1 - front;
		},
		force(program, uBed, uTime) {
			run(program, steps[1 - front], { uState: steps[front].tex[0], uBed, uTime });
			front = 1 - front;
		},
	};
}
