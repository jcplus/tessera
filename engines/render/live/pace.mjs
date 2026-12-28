// Keeps pictures coming in time: from how long each one took it goes down and
// up a stair of how much is spent on them. It knows nothing of the renderer.

// How fine the picture is, how many lamps shine, at how many places a blurred point is looked up.
export const STAIR = [[1, 24, 48], [1, 20, 32], [0.9, 20, 32], [0.8, 16, 24], [0.7, 12, 20], [0.6, 10, 16], [0.5, 8, 12]].map(([scale, lamps, lens]) => ({ scale, lamps, lens }));

export class Pace {
  // want: milliseconds for a picture; at: the step to start from; top: the finest step it may go to.
  constructor({ want = 1000 / 60, stair = STAIR, at = 0, top = 0 } = {}) {
    this.want = want, this.stair = stair, this.top = top, this.at = Math.max(at, top), this.took = [], this.rest = 10, this.calm = 0, this.shy = stair.map(() => ({ wait: 5000, till: 0 })), this.lamps = this.now.lamps, this.from = null, this.rose = -1, this.clock = 0;
  }
  get now() { return this.stair[this.at]; }
  go(at) { this.at = Math.min(this.stair.length - 1, Math.max(this.top, at)), this.took.length = 0, this.rest = 6, this.calm = 0; }
  // Told how many milliseconds lie between this picture and the last one. True when the step is another.
  frame(ms) {
    if (!(ms > 0) || ms > 1000) return this.took.length = 0, this.rest = 6, false;  // it was not being looked at
    this.clock += ms;
    // Lamps go out and come on one after the other, four in a second.
    const by = ms * 0.004, d = this.now.lamps - this.lamps; this.lamps += Math.max(-by * 3, Math.min(by, d));
    if (this.rest > 0) return --this.rest, false;
    if (this.took.push(ms) < 30) return false;
    // The mean, without the few that something else held up; how long a stumble was does not count.
    const kept = this.took.sort((a, b) => a - b).slice(0, 27), over = most => kept.reduce((s, v) => s + Math.min(v, most), 0) / 27, mean = over(1e9), was = this.at, last = this.stair.length - 1, slow = over(this.want * 3) > this.want * 1.18; this.took.length = 0, this.mean = mean;
    if (slow) {
      this.calm = 0; if (this.clock < (this.held ?? 0)) return false;
      // A little too slow has to be so twice in a row.
      if (mean < this.want * 1.9 && !this.twice) return this.twice = true, false;
      this.twice = false;
      // This step is too much: leave it alone for a while, each time longer; from one just tried, back to where it was well.
      const shy = this.shy[this.at], tried = this.rose >= 0 && this.clock - this.rose < 6000;
      shy.wait = Math.min(shy.wait * 2, 120000), shy.till = this.clock + shy.wait, this.rose = -1, this.from ??= { at: this.at, mean };
      if (this.at < last) this.go(this.at + (mean > this.want * 1.9 && !tried ? 2 : 1));
      // Not one bit faster at the bottom: it is not the pictures that take the time, or the screen is a slow one.
      else if (mean > this.from.mean * 0.93 && this.from.at < last) this.go(this.from.at), this.held = this.clock + 60000, this.from = null;
    } else {
      this.from = null, this.twice = false, this.calm += mean * 30;
      if (this.rose >= 0 && this.clock - this.rose > 6000) this.shy[this.at].wait = 5000, this.rose = -1;
      if (this.at > this.top && this.calm > 3000 && this.clock > this.shy[this.at - 1].till) this.go(this.at - 1), this.rose = this.clock;
    }
    return this.at !== was;
  }
}
