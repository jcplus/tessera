// Optional posed vertices for the review camera in fit.py.
import { runDoll } from "../doll.mjs";
import { writeFileSync } from "node:fs";
const pose = {};
for (const p of await runDoll(true,1))
	if (/^(emitter|glove\.L|sleeve\.L|fingers\.L)/.test(p.name))
		pose[p.name] = Array.from(p.positions);
writeFileSync(process.argv[2],JSON.stringify(pose));
