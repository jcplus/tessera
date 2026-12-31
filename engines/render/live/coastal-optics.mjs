import { camera, skyLight, groundVertex, groundFragment, mesh, grid } from "./coastal-gpu.mjs";
import { glslNetwork } from "./water-model.mjs";

function cut(text, from, to, put = "") {
	const a = text.indexOf(from), b = text.indexOf(to, a + from.length);
	if (a < 0 || b < 0) throw new Error("无法绑定原版水面着色器。");
	return text.slice(0, a) + put + text.slice(b);
}

function waterShader(source) {
	const { weights: w } = source;
	let water = source.water;
	const focus = water.slice(water.indexOf("vec3 wq=(.5+.27"), water.indexOf("float av=textureLod(uBd"));
	water = cut(water, "vec2 top(", "vec2 lean(");
	water = cut(water, "vec3 mir(", "const mat2 Q1");
	water = cut(water, "if(P.z>50.)", "vec3 V=");
	water = cut(water, "if(fa>.02)", "vec2 vd=");
	water = cut(water, "else{float zb=1e3", "vec2 hs=");
	water = cut(water, "if(P.z>6.2)", "float mv=clamp");
	water = cut(water, "float bz=bed(P.z);", "if(g0.x>0.)", `
	vec3 al=vec3(.30);
	float D=max(P.y-textureLod(uBf,d,0.).r,.004),vis=1.,ca=1.,oc=1.;
	bool ok=false;vec2 k=sc;
`);
	water = cut(water, "float vb=.8;", "al=a.rgb*a.rgb;", `
	float vb=.8;
	vec2 e=dom(Hp.xz);
	const vec2 o=vec2(1./256.,0);
	vec2 gb=vec2(textureLod(uBf,e+o,0.).r-textureLod(uBf,e-o,0.).r,
		textureLod(uBf,e+o.yx,0.).r-textureLod(uBf,e-o.yx,0.).r)*16.;
	vec4 m=vec4(sqrt(localBed(e)),1.);
	a=mix(a,m,hid);
	${focus}
	g.z=mix(1.,cs,uEffects.z);g.w=1.;
`);
	water = water
		.replace("uniform float uEx,uEye;", "")
		.replace("uFm,uBf,uBd,uRc,uRg", "uFm,uBf")
		.replaceAll("vec3(uEx,uEye,0)", "uEyeAt")
		.replace("g0.x-P.z", "g0.x-sceneDepth(P)")
		.replace("hz=q.z", "hz=sceneDepth(q)")
		.replace("*CF", "*uCam.z")
		.replaceAll("Hp.z-gl.x", "sceneDepth(Hp)-gl.x")
		.replace("g.x-Hp.z", "g.x-sceneDepth(Hp)")
		.replace("vec3 T=refract(", "vec3 T=mix(-V,refract(")
		.replace("1./1.34);", "1./1.34),uEffects.x);")
		.replace("W+refl*F", "W+refl*F*uEffects.y")
		.replace("if(dz<0.)discard;", "if(dz<0.||((uCanonical<.5||uFieldGeometry>.5)&&texture(uH2,dom(P.xz)).z<.0025))discard;")
		.replace("float dep=Dm", "if(uCanonical>.5){vec3 m=normalize(cross(dPx,dPy));h.xyz=vec3(P.y,-m.xz/max(abs(m.y),.08)*sign(m.y));} float dep=Dm")
		.replace("O=vec4(col,1.);if(ok){float a=smoothstep(0.,.005,th);O=vec4(mix(textureLod(uO,sc,0.).rgb,col,a),1);}",
			"O=vec4(encode(mix(uFog,col,exp(-pow(dist*4.*uFogDensity,2.)))),1.);if(ok){float a=smoothstep(0.,.005,th);O=vec4(mix(encode(textureLod(uO,sc,0.).rgb),O.rgb,a),1.);}");
	const pre = `uniform float uT,uFogDensity,uCanonical,uFieldGeometry; uniform vec4 uCam; uniform vec3 uEffects;
	uniform sampler2D uSharedBed;
	vec3 localBed(vec2 t){return max(textureLod(uSharedBed,clamp(t,0.,1.),0.).rgb,vec3(.001));}
	`;
	return pre + camera + skyLight + glslNetwork("waterNet", w.water) + source.relief
		+ glslNetwork("foamNet", w.foam) + source.foam + source.lat
		+ glslNetwork("frothNet", w.froth) + source.froth + water;
}

const waterVertex = camera + `
layout(location=0)in vec2 p;
uniform sampler2D uH;
out vec3 P,Sw;
out vec2 Su;
out float Dm;
void main(){
	P=vec3(D0.x+p.x*DS,textureLod(uH,p,0.).x,D0.y+p.y*DS);
	Sw=vec3(0);Su=vec2(0);Dm=1.;
	gl_Position=clipAt(P);
}`;

// In world-backed mode the mesh comes from the kernel water surface, including
// its wet triangles and shifted crest vertices. The optical passes do not displace it.
const worldWaterVertex = camera + `
layout(location=0)in vec3 p;
uniform float uTide,uScale;
out vec3 P,Sw;
out vec2 Su;
out float Dm;
void main(){
	P=(p-vec3(0.,uTide,0.))/uScale+vec3(D0.x,0.,D0.y);
	Sw=vec3(0);Su=vec2(0);Dm=1.;
	gl_Position=clipAt(P);
}`;

// Sample the authoritative GPU state directly. The filtered optical fields
// below it can change normals and light, but not the geometric waterline.
const fieldWaterVertex = camera + `
layout(location=0)in vec2 p;
uniform sampler2D uState,uBf;
out vec3 P,Sw;
out vec2 Su;
out float Dm;
float level(ivec2 i){
	i=clamp(i,ivec2(0),textureSize(uState,0)-1);
	float b=texelFetch(uBf,i,0).x;
	return b+max(0.,texelFetch(uState,i,0).x+max(0.,-b));
}
void main(){
	vec2 q=p*vec2(textureSize(uState,0))-.5,f=fract(q);ivec2 i=ivec2(floor(q));
	float a=level(i),b=level(i+ivec2(1,0)),c=level(i+ivec2(0,1)),d=level(i+1);
	float h=f.x+f.y<=1.?a+(b-a)*f.x+(c-a)*f.y:d+(c-d)*(1.-f.x)+(b-d)*(1.-f.y);
	P=vec3(D0.x+p.x*DS,h,D0.y+p.y*DS);Sw=vec3(0);Su=vec2(0);Dm=1.;
	gl_Position=clipAt(P);
}`;

function dynamicSurface(gl) {
	const vao = gl.createVertexArray(), vertices = gl.createBuffer(), indices = gl.createBuffer();
	gl.bindVertexArray(vao);
	gl.bindBuffer(gl.ARRAY_BUFFER, vertices);
	gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 0, 0);
	gl.enableVertexAttribArray(0);
	gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, indices);
	gl.bindVertexArray(null);
	return part => {
		if (!part?.indices.length) return;
		gl.bindVertexArray(vao);
		gl.bindBuffer(gl.ARRAY_BUFFER, vertices);
		gl.bufferData(gl.ARRAY_BUFFER, part.positions, gl.DYNAMIC_DRAW);
		gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, part.indices, gl.DYNAMIC_DRAW);
		gl.drawElements(gl.TRIANGLES, part.indices.length, gl.UNSIGNED_INT, 0);
	};
}

export function createCoastalOptics(gpu, src, foam, scene, view, { canonical = false, fieldGeometry = false } = {}) {
	const { width, height } = gpu.canvas;
	const { eye, forward, side, up, fov, fog, scale } = view;
	const { gl, program, target, texture, run, use, bind } = gpu, W = src.weights;
	const soft = { format: gl.RGBA16F, linear: true }, flat = { format: gl.RGBA16F };
	const ground = program("Shared reef geometry", groundFragment, groundVertex);
	const water = program("Water optics", waterShader(src), fieldGeometry ? fieldWaterVertex : canonical ? worldWaterVertex : waterVertex);
	const background = program("Sky and reefs", skyLight + camera + `
	in vec2 uv;uniform sampler2D uO,uG;uniform float uFogDensity;
	out vec4 O;
	void main(){vec4 g=texture(uG,uv);vec3 ray=uForward+uRight*(uv.x*2.-1.)/uLens.x+uUp*(uv.y*2.-1.)/uLens.y;
		vec3 color=g.x>0.?mix(uFog,texture(uO,uv).rgb,exp(-pow(g.x*4.*uFogDensity,2.))):sky(ray);
		O=vec4(encode(color),1.);
	}`);
	const flowPass = program("Foam velocity", src.flow);
	const latherPass = program("Foam microstructure", src.lather);
	const raftPass = program("Foam patches", src.raft);
	const ripplePass = program("Micro-ripples", glslNetwork("rippleNet", W.rip) + src.ripple);
	const surfPass = program("Water surface assembly", src.surf);
	const ca1 = program("Caustics first layer", glslNetwork("conv1", [W.cau[0]]) + src.caustic1);
	const ca2 = program("Caustics second layer", glslNetwork("conv2", W.cau.slice(1)) + src.caustic2);
	const drawGround = mesh(gpu, scene.terrain.indices, [
		[scene.terrain.positions, 3], [scene.terrain.normals, 3], [scene.terrain.colors, 3],
	]);
	const drawWater = canonical && !fieldGeometry ? dynamicSurface(gl) : grid(gpu, view.meshCells ?? 128);
	const gbuf = target(width, height, [soft, flat, soft], true);
	const flow = target(256, 256, [soft]);
	const lather = [0, 1].map(() => target(384, 384, [{ ...soft, mip: true }]));
	const rafts = [0, 1].map(() => {
		const tex = texture(128, 128, { layers: 2, format: gl.RGBA32UI });
		return { tex, out: target(128, 128, [{ tex, layer: 0 }, { tex, layer: 1 }]) };
	});
	const rp = texture(256, 256, { ...soft, layers: 3, repeat: true, mip: true });
	const ripple = [0, 1, 2].map(layer => target(256, 256, [{ tex: rp, layer }]));
	const surface = target(384, 384, [soft, soft]), mid = target(384, 384, [flat, flat]), caustic = target(384, 384, [soft]);
	const rings = texture(384, 384, soft);
	const sky = texture(scene.skySize[0], scene.skySize[1], { ...soft, repeat: true, mip: true });
	gpu.upload(sky, scene.sky);
	gpu.mipmaps(sky);
	const bed = texture(scene.grid, scene.grid, soft);
	gpu.upload(bed, scene.bed);
	const uLens = [height / width / Math.tan(fov / 2), 1 / Math.tan(fov / 2)];
	const light = { uSun: scene.light.sun, uSunC: scene.light.sun_color, uSkyE: scene.light.sky,
		uSky: sky, uFog: scene.light.fog, uFogDensity: fog };
	const uLat = [0., 4., 1.4, 1. / Math.log(9.4 / 1.4)];
	let cameraAt, n = 0;

	return {
		reset(tide, field) {
			cameraAt = { uEyeAt: [eye[0] / scale - 4, (eye[1] - tide) / scale, eye[2] / scale + 1.4],
				uForward: forward, uRight: side, uUp: up, uLens, uTide: tide, uScale: scale };
			n = 0;
			for (const t of rafts) gpu.clear(t.out, true);
			for (const t of lather) {
				gpu.clear(t);
				gpu.mipmaps(t.tex[0]);
			}
			gpu.clear(gbuf);
			gl.enable(gl.DEPTH_TEST);
			use(ground, { ...cameraAt, ...light, uTide: tide, uBf: field.uBf });
			drawGround();
			gl.disable(gl.DEPTH_TEST);
		},
		draw(field, { refraction, reflection, caustics }, update = true, waterMesh = null) {
			const i = n & 1, j = update ? 1 - i : i, t = field.uT;
			const fd = { ...field, uFm: foam };
			if (update) {
				for (const [k, time] of [t, t / 2.2 + 90, 2 * t + 37].entries())
					run(ripplePass, ripple[k], { uT: time });
				gpu.mipmaps(rp);
				run(flowPass, flow, fd);
				run(latherPass, lather[j], { ...fd, uLt: lather[i].tex[0], uV: flow.tex[0], uLat, uN: lather[j].w });
				gpu.mipmaps(lather[j].tex[0]);
				run(raftPass, rafts[j].out, { ...fd, uLa: rafts[i].tex, uS: t });
				const uVw = [0, 4.01];
				run(surfPass, surface, { ...fd, uLa: rafts[j].tex, uP: rp, uR: rings, uVw });
				run(ca1, mid, { uH: surface.tex[1], uVw });
				run(ca2, caustic, { uH: surface.tex[1], uA: mid.tex[0], uZ: mid.tex[1], uVw });
				n++;
			}
			const uO = gbuf.tex[0], uG = gbuf.tex[1], uAb = gbuf.tex[2];
			const base = { ...cameraAt, ...light, uO, uG };
			run(background, null, base);
			bind(null);
			use(water, { ...base, ...fd, uAb, uLat, uH: surface.tex[0], uH2: surface.tex[1], uRp: rp,
				uLa: rafts[j].tex, uLt: lather[j].tex[0], uSharedBed: bed, uC: caustic.tex[0],
				uCam: [0, 0, .5 * height * uLens.y, 0], uRes: [width, height], uCanonical: canonical || fieldGeometry ? 1 : 0,
				uFieldGeometry: fieldGeometry ? 1 : 0,
				uEffects: [refraction, reflection, caustics] });
			drawWater(waterMesh);
			gl.flush();
		},
	};
}
