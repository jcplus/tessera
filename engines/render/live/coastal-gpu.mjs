const screen = `#version 300 es
out vec2 uv;
void main() {
	vec2 p = vec2(gl_VertexID == 1 ? 3. : -1., gl_VertexID == 2 ? 3. : -1.);
	uv = p * .5 + .5;
	gl_Position = vec4(p,0,1);
}`;

const defaultHeader = `#version 300 es
precision highp float;
precision highp int;
precision highp sampler2D;
const float PI=3.14159265;
const float DS=8.;
const vec2 D0=vec2(-4.,1.4);
vec2 dom(vec2 position){return (position-D0)/DS;}
float sat(float x){return clamp(x,0.,1.);}
`;

export function createGpu(canvas, head = defaultHeader, context = null) {
	const { width, height } = canvas;
	const gl = context ?? canvas.getContext("webgl2", { antialias: false, alpha: false, depth: true });
	if (!gl || !gl.getExtension("EXT_color_buffer_float"))
		throw new Error("水体需要 WebGL 2 和浮点渲染目标。");
	const floatLinear = gl.getExtension("OES_texture_float_linear");
	const info = gl.getExtension("WEBGL_debug_renderer_info");
	const renderer = info ? gl.getParameter(info.UNMASKED_RENDERER_WEBGL) : null;

	function shader(type, code, label) {
		const s = gl.createShader(type);
		gl.shaderSource(s, code);
		gl.compileShader(s);
		if (!gl.getShaderParameter(s, gl.COMPILE_STATUS))
			throw new Error(`${label}: ${gl.getShaderInfoLog(s)}`);
		return s;
	}

	const vs = shader(gl.VERTEX_SHADER, screen, "Fullscreen triangle");

	function program(label, body, vertex = null) {
		const p = gl.createProgram();
		const fs = shader(gl.FRAGMENT_SHADER, head + body, label);
		const v = vertex ? shader(gl.VERTEX_SHADER, head + vertex, label) : vs;
		gl.attachShader(p, v);
		gl.attachShader(p, fs);
		gl.linkProgram(p);
		gl.deleteShader(fs);
		if (vertex) gl.deleteShader(v);
		if (!gl.getProgramParameter(p, gl.LINK_STATUS))
			throw new Error(`${label}: ${gl.getProgramInfoLog(p)}`);
		const uniforms = new Map();
		for (let i = 0; i < gl.getProgramParameter(p, gl.ACTIVE_UNIFORMS); i++) {
			const { name, type } = gl.getActiveUniform(p, i);
			uniforms.set(name, { type, loc: gl.getUniformLocation(p, name) });
		}
		return { p, uniforms };
	}

	function texture(w, h, { linear = false, mip = false, format = gl.RGBA32F, layers = 0, repeat = false } = {}) {
		const type = layers ? gl.TEXTURE_2D_ARRAY : gl.TEXTURE_2D;
		const t = gl.createTexture();
		gl.bindTexture(type, t);
		const levels = mip ? 1 + Math.floor(Math.log2(Math.max(w, h))) : 1;
		if (layers) gl.texStorage3D(type, levels, format, w, h, layers);
		else gl.texStorage2D(type, levels, format, w, h);
		const filter = linear ? gl.LINEAR : gl.NEAREST;
		gl.texParameteri(type, gl.TEXTURE_MIN_FILTER, mip ? gl.LINEAR_MIPMAP_LINEAR : filter);
		gl.texParameteri(type, gl.TEXTURE_MAG_FILTER, filter);
		gl.texParameteri(type, gl.TEXTURE_WRAP_S, repeat ? gl.REPEAT : gl.CLAMP_TO_EDGE);
		gl.texParameteri(type, gl.TEXTURE_WRAP_T, repeat ? gl.REPEAT : gl.CLAMP_TO_EDGE);
		return { t, type, w, h };
	}

	function target(w, h = w, specs = [{}], depth = false) {
		const f = gl.createFramebuffer();
		gl.bindFramebuffer(gl.FRAMEBUFFER, f);
		const tex = specs.map((cfg, i) => {
			const color = cfg.tex ?? texture(w, h, cfg);
			if (typeof cfg.layer === "number")
				gl.framebufferTextureLayer(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0 + i, color.t, 0, cfg.layer);
			else gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0 + i, color.type, color.t, 0);
			return color;
		});
		if (depth) {
			const buffer = gl.createRenderbuffer();
			gl.bindRenderbuffer(gl.RENDERBUFFER, buffer);
			gl.renderbufferStorage(gl.RENDERBUFFER, gl.DEPTH_COMPONENT24, w, h);
			gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, buffer);
		}
		gl.drawBuffers(tex.map((_, i) => gl.COLOR_ATTACHMENT0 + i));
		if (gl.checkFramebufferStatus(gl.FRAMEBUFFER) !== gl.FRAMEBUFFER_COMPLETE)
			throw new Error("浮点帧缓冲不完整。");
		return { f, tex, w, h };
	}

	function bind(to) {
		gl.bindFramebuffer(gl.FRAMEBUFFER, to?.f ?? null);
		gl.viewport(0, 0, to?.w ?? width, to?.h ?? height);
	}

	function use(pass, args) {
		gl.useProgram(pass.p);
		let unit = 0;
		for (const [name, value] of Object.entries(args)) {
			const u = pass.uniforms.get(name);
			if (!u) continue;
			if (value?.t) {
				gl.activeTexture(gl.TEXTURE0 + unit);
				gl.bindTexture(value.type, value.t);
				gl.uniform1i(u.loc, unit++);
			} else if (u.type === gl.FLOAT) gl.uniform1f(u.loc, value);
			else if (u.type === gl.FLOAT_VEC2) gl.uniform2fv(u.loc, value);
			else if (u.type === gl.FLOAT_VEC3) gl.uniform3fv(u.loc, value);
			else if (u.type === gl.FLOAT_VEC4) gl.uniform4fv(u.loc, value);
		}
	}

	function run(pass, to, args) {
		bind(to);
		use(pass, args);
		gl.bindVertexArray(null);
		gl.drawArrays(gl.TRIANGLES, 0, 3);
	}

	function upload(tex, data, type = gl.FLOAT) {
		gl.bindTexture(tex.type, tex.t);
		if (ArrayBuffer.isView(data)) gl.texSubImage2D(tex.type, 0, 0, 0, tex.w, tex.h, gl.RGBA, type, data);
		else gl.texSubImage2D(tex.type, 0, 0, 0, gl.RGBA, type, data);
	}

	function mipmaps(tex) {
		gl.bindTexture(tex.type, tex.t);
		gl.generateMipmap(tex.type);
	}

	function clear(dst, integer = false) {
		bind(dst);
		if (integer) {
			for (let i = 0; i < dst.tex.length; i++)
				gl.clearBufferuiv(gl.COLOR, i, new Uint32Array(4));
		} else gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
	}

	const gpu = { canvas, gl, renderer, floatLinear, program, texture, target, run, use, bind, upload, mipmaps, clear };
	gpu.createWater = async (weights, foam, scene, view) => {
		const { createDefaultWater } = await import("./default-water.mjs");
		return createDefaultWater(gpu, weights, foam, scene, view);
	};
	return gpu;
}

const camera = `
uniform vec3 uEyeAt,uForward,uRight,uUp;
uniform vec2 uLens;
float sceneDepth(vec3 p){return dot(p-uEyeAt,uForward);}
vec4 clipAt(vec3 p){
	vec3 q=p-uEyeAt;
	float z=dot(q,uForward);
	return vec4(dot(q,uRight)*uLens.x,dot(q,uUp)*uLens.y,z-.14,z);
}
vec2 proj(vec3 p){vec4 v=clipAt(p);return .5+.5*v.xy/max(v.w,.0001);}
`;

const skyLight = `
uniform sampler2D uSky;
uniform vec3 uSun,uSunC,uSkyE,uFog;
vec3 sky(vec3 r) {
	vec3 d=normalize(r);
	vec2 uv=vec2(atan(d.x,d.z)/(2.*PI)+.5,max(asin(clamp(d.y,0.,1.))/(PI*.5),.5/float(textureSize(uSky,0).y)));
	return textureLod(uSky,uv,0.).rgb;
}
vec3 mir(vec3 r,float lod) {
	vec3 d=normalize(r);
	vec2 uv=vec2(atan(d.x,d.z)/(2.*PI)+.5,asin(clamp(d.y,0.,1.))/(PI*.5));
	return textureLod(uSky,uv,max(0.,lod-3.)).rgb;
}
vec3 encode(vec3 c){return pow(clamp(c,0.,1.),vec3(1./2.2));}
`;

const groundVertex = camera + `
layout(location=0)in vec3 p;
layout(location=1)in vec3 n;
layout(location=2)in vec3 c;
uniform float uTide,uScale;
out vec3 P,N,C;
void main(){P=(p-vec3(0.,uTide,0.))/uScale+vec3(D0.x,0.,D0.y);N=n;C=c;gl_Position=clipAt(P);}
`;

const groundFragment = camera + skyLight + `
in vec3 P,N,C;
uniform sampler2D uBf;
layout(location=0)out vec4 lit;
layout(location=1)out vec4 G;
layout(location=2)out vec4 A;
void main(){
	vec3 n=normalize(N);
	float vis=1.;
	for (int i=0;i<6;i++){
		float s=.035*pow(1.8,float(i));
		vec3 p=P+uSun*s;vec2 d=dom(p.xz);
		if(any(lessThan(d,vec2(0)))||any(greaterThan(d,vec2(1))))break;
		vis=min(vis,1.-smoothstep(.01,.07,textureLod(uBf,d,0.).r-p.y));
	}
	vec3 c=C*(uSkyE*(.46+.20*n.y)+uSunC*max(dot(n,uSun),0.)*vis);
	lit=vec4(c,1.);
	G=vec4(sceneDepth(P),P.y,1.,1.);
	A=vec4(sqrt(max(C,0.)),vis);
}`;

function mesh(gpu, indices, attrs) {
	const gl = gpu.gl, vao = gl.createVertexArray();
	gl.bindVertexArray(vao);
	for (const [loc, [values, comps]] of attrs.entries()) {
		const b = gl.createBuffer();
		gl.bindBuffer(gl.ARRAY_BUFFER, b);
		gl.bufferData(gl.ARRAY_BUFFER, values, gl.STATIC_DRAW);
		gl.vertexAttribPointer(loc, comps, gl.FLOAT, false, 0, 0);
		gl.enableVertexAttribArray(loc);
	}
	const ib = gl.createBuffer();
	gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, ib);
	gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, indices, gl.STATIC_DRAW);
	gl.bindVertexArray(null);
	return () => {
		gl.bindVertexArray(vao);
		gl.drawElements(gl.TRIANGLES, indices.length, gl.UNSIGNED_INT, 0);
	};
}

function grid(gpu, size) {
	if (gpu.surfaceGrid) {
		const { indices, xy } = gpu.surfaceGrid(size);
		return mesh(gpu, indices, [[xy, 2]]);
	}
	const xy = new Float32Array((size + 1) ** 2 * 2), indices = new Uint32Array(size ** 2 * 6);
	for (let z = 0; z <= size; z++) for (let x = 0; x <= size; x++) {
		const k = z * (size + 1) + x;
		xy.set([x / size, z / size], k * 2);
		if (x < size && z < size)
			indices.set([k, k + size + 1, k + 1, k + 1, k + size + 1, k + size + 2], (z * size + x) * 6);
	}
	return mesh(gpu, indices, [[xy, 2]]);
}

export { camera, skyLight, groundVertex, groundFragment, mesh, grid };
