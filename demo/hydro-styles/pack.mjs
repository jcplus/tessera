// Puts the page, its modules and the engine into one file that opens by itself.
// node demo/hydro-styles/pack.mjs [out.html]
import { readFileSync, writeFileSync } from "node:fs";
import { gzipSync } from "node:zlib";
import { resolve, dirname, relative } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url)), root = resolve(here, "../.."), out = resolve(process.argv[2] ?? resolve(here, "../hydro-styles.html"));
const text = p => readFileSync(resolve(here, p), "utf8");

// Modules as functions in the order of need. The sources use named imports and plain exports.
function join(entry) {
	const seen = new Map(), parts = [];
	const add = path => {
		if (seen.has(path)) return seen.get(path);
		const name = "m" + seen.size, gives = [];
		seen.set(path, name);
		let s = readFileSync(path, "utf8").replaceAll("import.meta.url", '"file:///"');
		const uses = [];
		s = s.replace(/^import\s+([\s\S]*?)\s+from\s+"([^"]+)";?/gm, (_, what, from) => { const m = add(resolve(dirname(path), from)); uses.push(what.startsWith("{") ? `const ${what.replace(/\s+as\s+/g, ": ")} = ${m};` : `const ${what} = ${m}.default;`); return ""; });
		s = s.replace(/^export\s+default\s+(\w+);?\s*$/m, (_, n) => { gives.push("default: " + n); return ""; }).replace(/(?<=[;}])export default (\w+);\s*$/, (_, n) => { gives.push("default: " + n); return ""; });
		s = s.replace(/^export\s+((?:async\s+)?function\s*\*?|const|let|class)\s+(\w+)/gm, (_, kind, n) => { gives.push(n); return `${kind} ${n}`; });
		s = s.replace(/^export\s*\{([^}]*)\};?/gm, (_, list) => { gives.push(...list.split(",").map(x => x.trim()).filter(Boolean)); return ""; });
		if (/^\s*(import|export)\s[\w{*]/m.test(s)) throw new Error("Cannot join " + relative(root, path));
		parts.push(`// ${relative(root, path)}\nconst ${name} = (() => {\n${uses.join("\n")}\n${s}\nreturn { ${gives.join(", ")} };\n})();`);
		return name;
	};
	add(resolve(here, entry));
	return parts.join("\n");
}
const pack = data => gzipSync(data, { level: 9 }).toString("base64"), store = (id, data) => `<script type="text/plain" id="${id}">${pack(data)}</script>`;
const boot = `<script type="module">
const open = async id => new Uint8Array(await new Response(new Blob([Uint8Array.from(atob(document.getElementById(id).textContent), c => c.charCodeAt(0))]).stream().pipeThrough(new DecompressionStream("gzip"))).arrayBuffer());
const address = async id => URL.createObjectURL(new Blob([await open(id)], { type: "text/javascript" }));
try { globalThis.engineBytes = await open("wasm"), globalThis.workerUrl = await address("worker"), await import(await address("page")); }
catch (e) { const p = document.querySelector("#hint"); p.className = "bad", p.textContent = "无法载入：" + e.message; }
</script>`;
const html = text("index.html").replace("<!-- STYLE -->", () => `<style>\n${text("page.css")}</style>`).replace("<!-- CODE -->", () => [store("page", join("page.mjs")), store("worker", join("water-worker.mjs")), store("wasm", readFileSync(resolve(root, "build/wasm/tessera.wasm"))), boot].join("\n"));
writeFileSync(out, html);
console.log(relative(root, out), (html.length / 1e6).toFixed(1), "MB");
