// Lays the explorer's hair with the locks of the body library and writes
// hair-data.mjs in the form of head-data.mjs.
//   node demo/colossus/fit-hair.mjs
import { execFileSync } from "node:child_process";
import { writeFileSync, mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const temp = mkdtempSync(join(tmpdir(),"depths-hair-")), exe = join(temp,"hair");
try {
	execFileSync("c++",["-std=c++20","-O2","-Wall","-Wextra","-Iinclude","demo/colossus/fit-hair.cpp","src/body/locks.cpp","-o",exe],{cwd:new URL("../../",import.meta.url),stdio:"inherit"});
	const words = execFileSync(exe,[],{maxBuffer:1<<28}).toString().split(/\s+/), parts = {};
	const text = a=>Buffer.from(a.buffer).toString("base64");
	for (let i = 0; words[i];) {
		const name = words[i++], n = +words[i++], faces = +words[i++];
		if (n>65535)
			throw Error(name+" has too many points: "+n);
		const xyz = new Int32Array(n*3), rgb = new Uint16Array(n*3), tri = new Uint16Array(faces*3);
		for (let j = 0; j < n*3; j += 3) {
			for (let k = 0; k < 3; k++)
				xyz[j+k] = Math.round(words[i++]*1e5);
			for (let k = 0; k < 3; k++)
				rgb[j+k] = Math.round(Math.min(1,words[i++])*65535);
		}
		for (let j = 0; j < tri.length; j++)
			tri[j] = words[i++];
		parts[name] = [text(xyz),text(rgb),text(tri)];
		console.log(name,n,faces);
	}
	writeFileSync(new URL("hair-data.mjs",import.meta.url),"export const hairData = "+JSON.stringify(parts)+";\n");
} finally {
	rmSync(temp,{recursive:true,force:true});
}
