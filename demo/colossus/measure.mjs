// Walks her through the whole place without a picture and measures whether
// it stands, whether the way is open and what a step costs.
import { createTessera } from "../../build/wasm/host.mjs";
import { build, DT, swim, poses, TOUR } from "./scene.mjs";

const T = await createTessera();
{
  const w = T.open("world"), s = build(w), first = poses(w), costs = [], PACE = [0, 1.55, 2.81, 4.03];
  let peak = 0;
	const offsets = s.jellies.map(() => 0);
  let time = 0, leg = 0, far = 0;
  for (let n = 0; n < 130 / DT && leg < TOUR.length; ++n, time += DT) {
    const all = poses(w), me = all.get(s.girl), [x, z, pace] = TOUR[leg], dx = x - me[0], dz = z - me[2], d = Math.hypot(dx, dz);
		if (n % 4 === 0) {
			for (const [i, j] of s.jellies.entries()) {
				const distance = Math.hypot(...j.home.map((v, k) => v - all.get(j.id)[k]));
				offsets[i] = Math.max(offsets[i], distance);
				peak = Math.max(peak, distance);
			}
			swim(w, s.jellies, all, time);
		}
    if (d < 0.8) { console.log(`到第 ${++leg} 点 ${time.toFixed(1)} s，脚高 ${(me[1] - 0.66).toFixed(2)} m`); continue; }
    w.call("physics.walk", { bodies: [s.girl], velocity: [dx / d * PACE[pace], dz / d * PACE[pace]], accel: 9 });
    const t = performance.now(); w.tick(DT), costs.push(performance.now() - t);
  }
  const last = poses(w), moved = s.ids.map((id, i) => [s.roles[i], i, Math.hypot(...[0, 1, 2].map(k => last.get(id)[k] - first.get(id)[k]))]).filter(([role, , d]) => role !== "jelly" && role !== "grub" && d > 0.25);
	console.log("水母最大离位（米）", peak, offsets);
  costs.sort((a, b) => a - b);
  console.log(`走完 ${leg}/${TOUR.length}，用时 ${time.toFixed(1)} s；每步中位 ${costs[costs.length >> 1].toFixed(1)} ms，95% ${costs[Math.floor(costs.length * 0.95)].toFixed(1)} ms，每步 ${(DT * 1000).toFixed(0)} ms`);
  console.log("位移超过 0.25 m 的建筑与物件：", moved.map(([r, i, d]) => `${r}#${i} ${d.toFixed(2)}`).join("，") || "无");
  const sum = [...last.values()].flat().map(v => Array.from(v)).flat().reduce((a, v) => a + v, 0);
  console.log("末状态之和（两次运行应相同）：", sum);
}
