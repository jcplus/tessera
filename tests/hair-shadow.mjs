// Run with Node and Playwright. Compare the live shader with scalar depth filtering.
import { createRequire } from "node:module";
import assert from "node:assert/strict";
import { LIGHT } from "../engines/render/live/post.mjs";
import { HEAD, QUAD, SHADE } from "../engines/render/live/laws.mjs";

const { chromium } = createRequire(import.meta.url)("playwright");
const disc = SHADE.match(/const vec2 DISC.*?;/)[0];
const offsets = Array.from(disc.matchAll(/vec2\(([-.\d]+), ([-.\d]+)\)/g), m => [+m[1],+m[2]]);
assert.equal(offsets.length,16);
const fragment = HEAD + disc + LIGHT.slice(LIGHT.indexOf("uniform sampler2D hairDepth"),LIGHT.indexOf("// How much of the light gets as far")) + `
uniform vec3 point;
out vec4 pixel;
void main() { pixel = vec4(hairVisibility(point)); }`;

function smooth(a,b,value) {
	const t = Math.min(1,Math.max(0,(value-a)/(b-a)));
	return t*t*(3-2*t);
}

function visibility([x,y,z,weight],depth) {
	if (Math.max(Math.abs(x),Math.abs(y),Math.abs(z)) > .98 || weight <= 0)
		return 1;
	const gapAt = ([dx,dy],radius) => {
		const i = Math.floor((.5+.5*x+radius*dx)*512);
		const j = Math.floor((.5+.5*y+radius*dy)*512);
		return .5+.5*z-depth[j*512+i];
	};
	const blockers = offsets.filter((_,i)=>i%2===0).map(o=>gapAt(o,.003)).filter(g=>g>.0005 && g<.14);
	const mean = blockers.reduce((a,b)=>a+b,0)/Math.max(1,blockers.length);
	const radius = Math.min(.012,.0015+.13*mean);
	let coverage = 0;
	for (const offset of offsets) {
		const gap = gapAt(offset,radius);
		coverage += smooth(.0005,.002,gap)*(1-smooth(.018,.108,gap));
	}
	return 1-.52*weight*coverage/offsets.length;
}

const points = [[-.4,0,0,1],[.4,0,0,1],[0,0,0,1],[-.4,0,.06,1],[-.4,0,.3,1],[-.4,0,0,0],[-.4,0,0,.5],[-1,0,0,1],[.004,0,-.034,1],[.004,0,.05,1]];
const depths = Float32Array.from({length:512*512},(_,i)=>i%512<256?.48:1);
const browser = await chromium.launch({channel:"chrome",headless:true});
try {
	const page = await browser.newPage();
	const actual = await page.evaluate(({points,fragment,vertex,depths})=>{
		const gl = document.createElement("canvas").getContext("webgl2");
		const program = gl.createProgram();
		for (const [type,source] of [[gl.VERTEX_SHADER,vertex],[gl.FRAGMENT_SHADER,fragment]]) {
			const shader = gl.createShader(type);
			gl.shaderSource(shader,source);
			gl.compileShader(shader);
			if (!gl.getShaderParameter(shader,gl.COMPILE_STATUS))
				throw Error(gl.getShaderInfoLog(shader));
			gl.attachShader(program,shader);
		}
		gl.linkProgram(program);
		if (!gl.getProgramParameter(program,gl.LINK_STATUS))
			throw Error(gl.getProgramInfoLog(program));
		gl.useProgram(program);
		const loc = name => gl.getUniformLocation(program,name);
		gl.bindTexture(gl.TEXTURE_2D,gl.createTexture());
		gl.texImage2D(gl.TEXTURE_2D,0,gl.R32F,512,512,0,gl.RED,gl.FLOAT,new Float32Array(depths));
		for (const param of [gl.TEXTURE_MIN_FILTER,gl.TEXTURE_MAG_FILTER])
			gl.texParameteri(gl.TEXTURE_2D,param,gl.NEAREST);
		gl.uniformMatrix4fv(loc("hairMatrix"),false,[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]);
		gl.viewport(0,0,1,1);
		return points.map(([x,y,z,w])=>{
			gl.uniform3f(loc("point"),x,y,z);
			gl.uniform1f(loc("hairWeight"),w);
			gl.drawArrays(gl.TRIANGLES,0,3);
			const pixel = new Uint8Array(4);
			gl.readPixels(0,0,1,1,gl.RGBA,gl.UNSIGNED_BYTE,pixel);
			return pixel[0]/255;
		});
	},{points,fragment,vertex:QUAD,depths:Array.from(depths)});
	points.forEach((point,i)=>assert.ok(Math.abs(actual[i]-visibility(point,depths)) <= 1/255, String(point)));
	assert.ok(actual[0]<actual[3] && actual[3]<actual[4]);
	assert.ok(actual[8]>actual[9], "the penumbra broadens away from contact");
	console.log("Hair visibility: CPU and GPU agree at all ten probes.");
} finally {
	await browser.close();
}
