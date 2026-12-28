// Run with Node: the stair of how much is spent on pictures, against made-up
// machines whose cards take a given time for each step and whose screens show a
// picture only at every turn of theirs.
import assert from "node:assert/strict";
import { Pace, STAIR } from "../engines/render/live/pace.mjs";

let seed = 5; const dice = () => (seed = seed * 16807 % 2147483647) / 2147483647;
// The time a picture takes grows with its points and with the lamps on them.
const cost = (full, own = 0) => s => own + full * (0.15 + 0.85 * s.scale ** 2 * (0.4 + 0.4 * s.lamps / 24 + 0.2 * s.lens / 48));
function run(work, seconds, { turn = 1000 / 60, pace = new Pace(), hitch = 0 } = {}) {
  let t = 0, moves = 0, trail = [], lamps = pace.lamps, jump = 0, slow = 0, frames = 0;
  while (t < seconds * 1000) {
    const need = (typeof work === "function" ? work : work.at(t))(pace.now, t) * (0.96 + 0.08 * dice()) + (dice() < hitch ? 90 : 0), ms = Math.max(turn, Math.ceil(need / turn - 1e-6) * turn);
    t += ms, frames++, slow += ms > 20; if (pace.frame(ms)) moves++, trail.push([Math.round(t / 100) / 10, pace.at]);
    jump = Math.max(jump, Math.abs(pace.lamps - lamps) / ms), lamps = pace.lamps;
  }
  return { at: pace.at, moves, trail, jump, slow: slow / frames, pace };
}
const need = full => STAIR.findIndex(s => cost(full)(s) * 1.04 <= 1000 / 60);

const quick = run(cost(9), 60); assert.deepEqual([quick.at, quick.moves], [0, 0], "a quick machine is left alone");
const stutter = run(cost(9), 60, { hitch: 0.03 }); assert.equal(stutter.moves, 0, "a stumble now and then is not slowness");
for (const full of [20, 26, 34, 45]) {
  const r = run(cost(full), 120), good = need(full); assert.ok(good > 0);
  // Down within some seconds, then steady there: only now and then it tries the step above.
  const first = r.trail.find(([, at]) => at >= good); assert.ok(first && first[0] < 6, `${full} ms: soon enough ${JSON.stringify(r.trail)}`);
  assert.ok(Math.abs(r.at - good) <= 1 && r.moves < 16 && r.slow < 0.12, `${full} ms: steady ${JSON.stringify([good, r.at, r.moves, r.slow, r.trail])}`);
  assert.ok(r.jump < 0.0121, "lamps go out one after the other");
}
// A hard place for half a minute, then an easy one: all comes back.
const back = run((s, t) => cost(t < 30000 ? 34 : 9)(s), 120); assert.equal(back.at, 0, JSON.stringify(back.trail)); assert.ok(back.trail.some(([, at]) => at >= 2));
// Where less of a picture does not help, it is not taken away for long: a screen of 30 a second, or a slow computer.
for (const [name, r] of [["screen", run(cost(9), 50, { turn: 1000 / 30 })], ["computer", run(cost(5, 40), 50)]]) assert.equal(r.at, 0, name + JSON.stringify(r.trail)), assert.ok(r.moves <= 5, name);
const fast = run(cost(5), 30, { turn: 1000 / 120 }); assert.equal(fast.at, 0);
// Out of sight for a while: nothing is learnt from that.
const away = new Pace(); for (let i = 0; i < 200; ++i) away.frame(i % 10 ? 16.7 : 5000); assert.equal(away.at, 0);
// It never goes above the step the host allows.
assert.equal(run(cost(2), 30, { pace: new Pace({ top: 2 }) }).at, 2);
console.log("Pace: steady on every machine tried.");
