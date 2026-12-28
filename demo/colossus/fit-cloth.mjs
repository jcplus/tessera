import { draft } from "./pattern.mjs";
import { execFileSync } from "node:child_process";
import { writeFileSync, mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const clothes = draft().filter(g=>g.solve);
const temp = mkdtempSync(join(tmpdir(),"depths-fit-"));
const exe = join(temp,"fit");
const results = {};
try {
	execFileSync("c++",["-std=c++20","-O2","-Iinclude","demo/colossus/fit-cloth.cpp","src/body/cloth.cpp","-o",exe],{cwd:new URL("../../",import.meta.url)});
	const rows = [];
	for (const g of clothes) {
		rows.push([g.fabric,(g.p.length/3),g.faces.length/3].join(" "));
		for (let i = 0; i < g.p.length; i += 3)
			rows.push(g.p.slice(i,i+3).map(x=>x*.001).join(" "));
		rows.push(g.faces.join(" "));
	}
	const values = execFileSync(exe,[],{input:rows.join("\n"),maxBuffer:16000000}).toString().trim().split(/\s+/).map(Number);
	let cursor = 0;
	for (const g of clothes) {
		const samples = new Int16Array((g.p.length/3)*4);
		for (let j = 0; j < (g.p.length/3); j++) {
			for (let k = 0; k < 3; k++)
				samples[j*4+k] = Math.round(values[cursor++]*1e6);
			const thickness = Math.round(values[cursor++]*1e6);
			samples[j*4+3] = values[cursor++] ? -thickness : thickness;
		}
		results[g.name] = Buffer.from(samples.buffer).toString("base64");
	}
	if (cursor !== values.length || !values.every(Number.isFinite))
		throw Error("Incomplete cloth solution");
	writeFileSync(new URL("fit-data.mjs",import.meta.url),"export const fitted = "+JSON.stringify(results)+";\n");
	console.log(clothes.length,"panels,",cursor/5,"samples");
} finally {
	rmSync(temp,{recursive:true,force:true});
}
