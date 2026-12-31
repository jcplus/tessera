import assert from "node:assert/strict";
import { SPAN } from "../demo/water-compare/basin.mjs";
import { WAVE_PERIOD, incoming, driveDepth } from "../demo/water-compare/forcing.mjs";

import { SEA_WIDTH, SEA_FLOOR, stormData } from "../demo/water-compare/giant-wave.mjs";

const x = SPAN / 2;
assert.equal(incoming(0, x, SPAN), 0);
assert.ok(Math.abs(incoming(2.3, x, SPAN) - incoming(2.3 + WAVE_PERIOD, x, SPAN)) < 1e-12);
const crest = WAVE_PERIOD * 1.25, trough = WAVE_PERIOD * 1.75;
assert.ok(driveDepth(2, -2, 0, x, SPAN, crest) > 2);
assert.ok(driveDepth(2, -2, 0, x, SPAN, trough) < 2);
assert.equal(driveDepth(2, -2, 0, x, 16, crest), 2);
assert.ok(driveDepth(1, -2, 0, x, 0, trough) > 1);
assert.ok(driveDepth(0, 1, 0, x, SPAN, crest) === 0);
assert.ok(Math.abs(driveDepth(2.35, -2, .35, x, SPAN, crest) -
	driveDepth(2, -2, 0, x, SPAN, crest) - .35) < 1e-12);
console.log("Continuous inlet phase, tidal shift, dry land, interior isolation and outlet damping checked.");

const storm = stormData(.35);
assert.equal(SEA_WIDTH, 1000);
assert.equal(storm.length, 256 * 256 * 4);
let min = Infinity, max = -Infinity, sum = 0;
for (let i = 0; i < storm.length; i += 4) {
	assert.equal(storm[i], SEA_FLOOR);
	assert.ok(storm[i+1] > 0 && Number.isFinite(storm[i+2]) && Number.isFinite(storm[i+3]));
	const level = storm[i] + storm[i+1];
	min = Math.min(min, level);
	max = Math.max(max, level);
	sum += level;
}
assert.ok(Math.abs(max - min - 20) < 1e-5);
assert.ok(Math.abs(sum / (storm.length / 4) - .35) < 1e-5);
console.log("Storm domain, initial range, tide and currents checked.");
