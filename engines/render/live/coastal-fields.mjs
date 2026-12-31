import { glslNetwork } from "./water-model.mjs";

// Model-space surfaces for the optical passes. State is (depth delta, x/z
// discharge, foam) and its ground datum is encoded in uBf.
export function createCoastalFields(gpu, source, foam, { canonical = false } = {}) {
	const { gl, program, texture, target, run } = gpu;
	const smooth = { format: gl.RGBA16F, linear: true };
	const bottom = texture(256, 256, { linear: Boolean(gpu.floatLinear) });
	const wet = [0, 1].map(() => target(256, 256, [smooth, smooth]));
	const skin = [0, 1].map(() => target(256, 256, [smooth]));
	const lace = [0, 1].map(() => target(512, 512, [smooth, smooth]));
	let extBody = source.ext;
	if (canonical) {
		// Keep the model's wetness and foam outputs, not its visual height correction.
		const first = extBody.indexOf("if(h<.004){float t=0.,w=0.;");
		const last = extBody.indexOf("O=vec4(e,c,u);", first);
		if (first < 0 || last < 0) throw new Error("Coastal surface pass does not match the pinned model.");
		extBody = extBody.slice(0, first) + extBody.slice(last);
	}
	const ext = program("Wetness and shoaling", glslNetwork("shoalNet", source.weights.shoal) + extBody);
	const film = program("Surface film", source.film);
	const lacePass = program("Foam transport", glslNetwork("birthNet", source.weights.birth) + source.lace);
	let frame = 0;

	function advance(state, dt, seconds) {
		const i = frame & 1, j = 1 - i;
		run(ext, wet[j], { uS: state, uB: bottom, uW: wet[i].tex[1], uDt: dt });
		run(film, skin[j], { uB: bottom, uE: wet[j].tex[0], uW: wet[j].tex[1], uFl: skin[i].tex[0], uLb: lace[i].tex[1], uDt: dt });
		run(lacePass, lace[j], { uE: wet[j].tex[0], uBf: bottom, uLa0: lace[i].tex[0], uLb: lace[i].tex[1],
			uFm: foam, uFl: skin[j].tex[0], uDt: dt, uT: seconds });
		frame++;
		return { uE: wet[j].tex[0], uW: wet[j].tex[1], uFl: skin[j].tex[0], uBf: bottom,
			uLb: lace[j].tex[1], uDt: dt, uT: seconds };
	}

	function reset(bed) {
		frame = 0;
		gpu.upload(bottom, bed);
		for (const t of [...wet, ...skin, ...lace]) gpu.clear(t);
	}

	return { bottom, reset, advance };
}
