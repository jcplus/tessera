import assert from "node:assert/strict";
import { POOL_F } from "../engines/render/live/draw.mjs";
import { glslNetwork, waterTransfer } from "../engines/render/live/water-model.mjs";

const model = [[6, 12], [12, 12], [12, 12]].map(([i, o]) => ({
	i, o, w: Array(i * o).fill(0), b: Array(o).fill(.01),
}));
assert.throws(() => waterTransfer(POOL_F, model.slice(0, 2)), RangeError);
assert.throws(() => waterTransfer(POOL_F, [{ ...model[0], w: [Infinity, ...model[0].w.slice(1)] }, ...model.slice(1)]), RangeError);
assert.match(glslNetwork("waterTransferNet", model), /void waterTransferNet\(in vec4 x\[2\],out vec4 y\[3\]\)/);
const shader = waterTransfer(POOL_F, model);
assert.match(shader, /under = mix\(under, learned,/);
assert.match(shader, /f = 0\.02 \+ 0\.98 \* pow/);
assert.match(shader, /vec4 r = trace\(/);
assert.equal((shader.match(/void main\(/g) ?? []).length, 1);
assert.doesNotMatch(POOL_F, /transferBed|waterTransferNet/);
console.log("Opt-in water transfer changes the transmitted light without replacing pool geometry or reflections.");
