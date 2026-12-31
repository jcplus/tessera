import { createCoastalFields } from "./coastal-fields.mjs";
import { createCoastalOptics } from "./coastal-optics.mjs";

// Binds the coastal rendering passes to a Tessera world; only the host
// advances the world. Native channels and the presented mesh are read anew.
export function createWorldCoastalWater(gpu, source, foam, scene, view, world) {
	const { gl, program, run, target, texture } = gpu;
	const n = scene.grid, scale = view.scale;
	const map = texture(n, n);
	const data = new Float32Array(n * n * 4);
	const state = target(256);
	const fields = createCoastalFields(gpu, source, foam, { canonical: true });
	const optics = createCoastalOptics(gpu, source, foam, scene, view, { canonical: true });
	const expand = program("Tessera shallow-water channels", `
	uniform sampler2D uWorld,uBed;
	uniform float uScale;
	out vec4 O;
	void main(){
		vec2 a=gl_FragCoord.xy/256.*float(${n - 1});
		ivec2 k=ivec2(floor(a));
		vec2 f=fract(a);
		vec4 x=texelFetch(uWorld,k,0),y=texelFetch(uWorld,k+ivec2(1,0),0);
		vec4 z=texelFetch(uWorld,k+ivec2(0,1),0),w=texelFetch(uWorld,k+1,0);
		vec4 s=f.x+f.y<=1.?x+(y-x)*f.x+(z-x)*f.y:w+(z-w)*(1.-f.x)+(y-w)*(1.-f.y);
		float bed=texelFetch(uBed,ivec2(gl_FragCoord.xy),0).x;
		float h=max(s.x,0.)/uScale;
		O=vec4(h-max(0.,-bed),h*s.yz/sqrt(uScale),s.w);
	}`);
	let opticalField, mesh;

	function prepare(dt, seconds) {
		world.call("present", { engines: ["hydro"], meshes: ["water"], eye: view.eye });
		const depth = world.channel("hydro.depth").values;
		const current = world.channel("hydro.current")?.values;
		const bubbles = world.channel("hydro.foam")?.values;
		for (let i = 0; i < depth.length; i++) {
			data[4 * i] = depth[i];
			data[4 * i + 1] = current?.[2 * i] ?? 0;
			data[4 * i + 2] = current?.[2 * i + 1] ?? 0;
			data[4 * i + 3] = Math.min(1, bubbles?.[2 * i] ?? 0);
		}
		const positions = world.view("water", "positions")?.values.slice();
		const indices = world.view("water", "indices")?.values.slice();
		mesh = positions && indices ? { positions, indices } : null;
		gpu.upload(map, data, gl.FLOAT);
		run(expand, state, { uWorld: map, uBed: fields.bottom, uScale: scale });
		opticalField = fields.advance(state.tex[0], dt / Math.sqrt(scale), seconds / Math.sqrt(scale));
	}

	return {
		reset(tide, bed, dt, effects) {
			fields.reset(bed);
			prepare(dt, 0);
			optics.reset(tide, opticalField);
			optics.draw(opticalField, effects, true, mesh);
		},
		advance(dt, seconds, effects) {
			prepare(dt, seconds);
			optics.draw(opticalField, effects, true, mesh);
		},
		draw(effects) {
			optics.draw(opticalField, effects, false, mesh);
		},
	};
}
