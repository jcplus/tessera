// Puts the whole demo into one page: every module and the engine as text in it,
// turned back into modules when it opens.
//   node demo/colossus/pack.mjs demo/mistborne-depths.html
import { readFileSync, writeFileSync } from "node:fs";
import { gzipSync } from "node:zlib";
import { runDoll } from "./doll.mjs";

// Bake an idle bind pose from the actual simulation, not a second avatar.
const layout = [], chunks = [];
for (const {name,bone,fabric,anchors,channel,positions,normals,colors,indices,rest,morph} of await runDoll(true)) {
	const fields = {};
	for (const [key,array] of Object.entries({positions,normals,colors,indices,rest,morph})) {
		if (!array)
			continue;
		fields[key] = array.length;
		chunks.push(Buffer.from(array.buffer,array.byteOffset,array.byteLength));
	}
	layout.push({name,bone,fabric,anchors,channel,fields});
}
const root = new URL("../../", import.meta.url), out = process.argv[2];
const read = p => readFileSync(new URL(p, root));
const own = Object.fromEntries(["expression", "head-data", "hair-data", "head", "fit-data", "pattern", "carry", "explorer", "scene", "worker", "doll", "grubs", "main"].map(n => [n, read(`demo/colossus/${n}.mjs`)]));
const drawn = Object.fromEntries(["math", "laws", "sheets", "styles", "snow", "draw", "grime", "post", "pace", "live"].map(n => [n, read(`engines/render/live/${n}.mjs`)]));
const parts = {
  engine: read("build/wasm/tessera.mjs"), wasm: read("build/wasm/tessera.wasm"), host: read("build/wasm/host.mjs"), ...drawn, ...own,
  avatar: gzipSync(Buffer.concat(chunks)), layout: Buffer.from(JSON.stringify(layout)),
  campaign: read("demo/colossus/campaign.mjs"), mist: read("demo/colossus/mistborne.fragment"),
};
const notice = read("demo/colossus/THREE-LICENSE.txt");
const page = read("demo/colossus/shell.fragment").toString() + "\n<!-- Three.js\n" + notice + "\n-->\n";
const data = Object.entries(parts).map(([k, v]) => `<script type="text/plain" id="m-${k}">${v.toString("base64")}</script>`).join("\n");
const boot = `<script type="module">
const bootFailure = error => {
	document.getElementById("stage").textContent = "加载失败";
	document.getElementById("detail").textContent = error.message || String(error);
};
const bytes = id => Uint8Array.from(atob(document.getElementById("m-" + id).textContent), c => c.charCodeAt(0));
const text = id => new TextDecoder().decode(bytes(id));
const url = (body, type = "text/javascript") => URL.createObjectURL(new Blob([body], { type }));
const { mountCampaign } = await import(url(text("campaign")));
const stream = new Blob([bytes("avatar")]).stream().pipeThrough(new DecompressionStream("gzip"));
const mesh = await new Response(stream).arrayBuffer();
let offset = 0;
globalThis.explorerParts = JSON.parse(text("layout")).map(({name,bone,fabric,anchors,channel,fields}) => {
	const part = {name,bone,fabric,anchors,channel};
	for (const [key,length] of Object.entries(fields)) {
		const Type = key === "indices" ? Uint32Array : Float32Array;
		part[key] = new Type(mesh,offset,length);
		offset += length*4;
	}
	return part;
});
globalThis.expression = ${read("demo/colossus/expression.mjs").toString().replace("export function","function")};
globalThis.carryRig = ${read("demo/colossus/carry.mjs").toString().replace("export function","function")};
globalThis.depths = mountCampaign(text("mist"), bootWorld);

async function bootWorld() {
try {
document.getElementById("say").textContent = "解包场景与渲染模块";
await new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
const swap = (source, from, to) => { if (!source.includes(from)) throw new Error("missing " + from); return source.split(from).join(to); };
const at = {}, link = (id, ...from) => at[id] = url(from.reduce((s, n) => swap(s, 'from "./' + n + '.mjs"', "from " + JSON.stringify(at[n])), text(id)));
link("math"), link("laws"), link("sheets"), link("styles", "laws"), link("snow", "laws", "styles", "math", "sheets"), link("draw", "laws", "styles", "snow"), link("grime", "laws", "draw"), link("post", "laws", "styles"), link("pace"), link("live", "math", "draw", "post", "laws", "grime", "sheets", "styles", "snow", "pace");
const scene = url(text("scene"));
// A page opened from a file may not start a module worker, so the engine, its
// loader, the scene and each worker are joined into one plain script.
const strip = source => source.replace(/^import .*$/gm, "").replace(/^export /gm, "");
const engine = swap(swap(text("engine"), "export default Module", ""), "import.meta.url", '"file:///"');
const names = [...text("scene").matchAll(/^export (?:const|function) (\\w+)/gm)].map(m => m[1]).concat("DT").join(", ");
const joined = (id, wanted) => "const createModule = (() => {" + engine + "\\nreturn Module; })();\\n"
  + "const createTessera = (() => {" + strip(text("host")) + "\\nreturn createTessera; })();\\n"
  + "const " + wanted + " = (() => {" + strip(text("scene")) + "\\nreturn {" + names + "}; })();\\n"
  + "const wasm = new Promise(done => addEventListener('message', function first(e) { if (e.data.wasm) removeEventListener('message', first), done(e.data.wasm); }));\\n"
  + (id === "doll" ? strip(text("expression")) + "\\n" + strip(text("fit-data")) + "\\n" + strip(text("pattern")) + "\\n" + strip(text("carry")) + "\\n" + strip(text("explorer")) + "\\n" + strip(text("head-data")) + "\\n" + strip(text("hair-data")) + "\\n" + strip(text("head")) + "\\n" : "")
  + strip(text("sheets")) + "\\n" + "(async () => {" + swap(strip(text(id)), "createTessera(),", "createTessera({ locateFile: p => p, instantiateWasm: (imports, done) => { wasm.then(b => WebAssembly.instantiate(b, imports)).then(r => done(r.instance, r.module)); return {}; } }),") + (id === "doll" ? "\\nawait runDoll();" : "") + "\\n})();";
let main = swap(swap(text("main"), 'from "../../engines/render/live/live.mjs"', "from " + JSON.stringify(at.live)), 'from "./scene.mjs"', "from " + JSON.stringify(scene));
main = swap(main, 'new Worker("worker.mjs", { type: "module" })', "start(" + JSON.stringify(url(joined("worker", "{YEARS, build, enter, swim, poses, DT, TALL, GIRL}"))) + ")");
main = swap(main, 'new Worker("doll.mjs", { type: "module" })', "start(" + JSON.stringify(url(joined("doll", "{GIRL, HAIR}"))) + ")");
main = swap(main, 'new Worker("grubs.mjs", { type: "module" })', "start(" + JSON.stringify(url(joined("grubs", "{}"))) + ")");
globalThis.start = at => { const w = new Worker(at); w.postMessage({ wasm: bytes("wasm") }); return w; };
await import(url(main));
} catch (error) { bootFailure(error); }
}
</script>
</body>
</html>`;
writeFileSync(new URL(out, root), page + data + "\n" + boot + "\n");
console.log(out, (readFileSync(new URL(out, root)).length / 1e6).toFixed(1), "MB");
