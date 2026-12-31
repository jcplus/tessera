// Guard the browser solver's dependency boundary and tick count without a GPU.
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { createDefaultWater, oceanSpectrum, sampleSpectrum } from "../engines/render/live/default-water.mjs";

const root = new URL("../", import.meta.url);
const visited = new Set();
async function inspect(url) {
	if (visited.has(url.href)) return;
	visited.add(url.href);
	const js = await readFile(url, "utf8");
	assert.doesNotMatch(js, /water-compare\/(?!water-weights\.)[\w-]+\.json|coastal-(?:fields|optics)\.mjs|source\.(?:step|flux|head|water)\b/i, url.pathname);
	for (const match of js.matchAll(/(?:from\s+|import\s*\(\s*)["'](\.[^"']+\.mjs)["']/g)) {
		const child = new URL(match[1], url);
		if (!child.pathname.includes("/build/") && !child.pathname.includes("/vendor/")) await inspect(child);
	}
}
await inspect(new URL("demo/water-compare/tessera-pane.mjs", root));
assert(visited.has(new URL("engines/hydro/live/coastal-transport.mjs",root).href));

const weights = JSON.parse(await readFile(new URL("build/water-compare/water-weights.json",root),"utf8"));
for (const layers of Object.values(weights)) {
	for (const layer of layers) {
		assert.equal(layer.w.length, layer.i * layer.o);
		assert.equal(layer.b.length, layer.o);
		assert([...layer.w,...layer.b].every(Number.isFinite));
	}
}
const noop = () => {};
const gl = new Proxy({}, { get: () => noop });
let faces = 0, updates = 0;
const gpu = {
	gl, canvas:{width:480,height:328}, texture:()=>({}), target:w=>({tex:[{w},{},{}]}),
	clear:noop, upload:noop, mipmaps:noop, use:noop, surfaceGrid:()=>({indices:[],xy:[]}),
	program:(label, text) => {assert(!text.includes("undefined"));return label;},
	run:(_,target,args) => {
		if (args.uP) updates++;
		else if (args.uS && args.uB) faces++;
	},
};
const scene = {solverGrid:256,grid:33,skySize:[96,48],light:{},terrain:{indices:[]}};
const water = createDefaultWater(gpu,weights,{},scene,{eye:[0,1,0],scale:4,fov:.6});
water.reset(0,[],null);
water.advance(.05);
water.draw({reflection:1,refraction:1,caustics:1});
assert.deepEqual([faces,updates],[3,3]);
console.log("Independent browser water: imports, numeric inputs and full ticks passed");

// Physical wavelengths and analytic derivatives must not depend on the domain.
for (const [period, longest, shortest] of [[48,12,1],[1.28,.42,.04]]) {
	const band = oceanSpectrum(period,longest,shortest,28,1.28,.1);
	const sample = (x,z,t=7) => sampleSpectrum(band,x,z,t);
	const x=312.25, z=691.8, step=1e-5;
	const [h,dx,dz,energy]=sample(x,z);
	assert.ok(Math.abs(h-sample(x+period,z-period)[0])<1e-9);
	assert.ok(Math.abs(dx-(sample(x+step,z)[0]-sample(x-step,z)[0])/(2*step))<1e-6);
	assert.ok(Math.abs(dz-(sample(x,z+step)[0]-sample(x,z-step)[0])/(2*step))<1e-6);
	assert.equal(energy,dx*dx+dz*dz);
	assert.notEqual(h,sample(x,z,0)[0]);
	assert.deepEqual(sampleSpectrum(oceanSpectrum(period,longest,shortest,0,0,.1),x,z,7),[0,0,0,0]);
}
console.log("Metric waves: seamless periods, derivatives, energy, motion and calm passed.");
