// Puts the hair stand into one page: every module and the engine as text in it.
//   node demo/hair/pack.mjs demo/hair-1.html
import { readFileSync, writeFileSync } from "node:fs";
const root = new URL("../../", import.meta.url), out = process.argv[2], read = p => readFileSync(new URL(p, root));
const parts = { engine: read("build/wasm/tessera.mjs"), wasm: read("build/wasm/tessera.wasm"), host: read("build/wasm/host.mjs") };
for (const n of ["math", "laws", "sheets", "styles", "snow", "draw", "grime", "post", "pace", "live"]) parts[n] = read(`engines/render/live/${n}.mjs`);
for (const n of ["portrait-data", "portrait"]) parts[n] = read(`demo/colossus/${n}.mjs`);
for (const n of ["scene", "worker", "main"]) parts[n] = read(`demo/hair/${n}.mjs`);
const page = read("demo/hair/index.html").toString().replace(/<script[\s\S]*<\/script>\s*(<\/html>\s*)?$/, "");
const data = Object.entries(parts).map(([k, v]) => `<script type="text/plain" id="m-${k}">${v.toString("base64")}</script>`).join("\n");
const boot = `<script type="module">
try {
const bytes = id => Uint8Array.from(atob(document.getElementById("m-" + id).textContent), c => c.charCodeAt(0));
const text = id => new TextDecoder().decode(bytes(id));
const url = body => URL.createObjectURL(new Blob([body], { type: "text/javascript" }));
const swap = (source, from, to) => { if (!source.includes(from)) throw new Error("missing " + from); return source.split(from).join(to); };
const at = {}, link = (id, ...from) => at[id] = url(from.reduce((s, n) => swap(s, 'from "./' + n + '.mjs"', "from " + JSON.stringify(at[n])), text(id)));
link("math"), link("laws"), link("sheets"), link("styles", "laws"), link("snow", "laws", "styles", "math", "sheets"), link("draw", "laws", "styles", "snow"), link("grime", "laws", "draw"), link("post", "laws", "styles"), link("pace"), link("live", "math", "draw", "post", "laws", "grime", "sheets", "styles", "snow", "pace"), link("scene");
// A page opened from a file may not start a module worker, so all it needs is joined into one plain script.
const strip = source => source.replace(/^import .*$/gm, "").replace(/^export /gm, "");
const engine = swap(swap(text("engine"), "export default Module", ""), "import.meta.url", '"file:///"');
const worker = "const createModule = (() => {" + engine + "\\nreturn Module; })();\\n"
  + "const createTessera = (() => {" + strip(text("host")) + "\\nreturn createTessera; })();\\n"
  + "const { LOOKS, CUTS } = (() => {" + strip(text("scene")) + "\\nreturn { LOOKS, CUTS }; })();\\n"
  + "const wasm = new Promise(done => addEventListener('message', function first(e) { if (e.data.wasm) removeEventListener('message', first), done(e.data.wasm); }));\\n"
  + strip(text("portrait-data")) + "\\n" + strip(text("portrait")) + "\\n" + strip(text("sheets")) + "\\n"
  + "(async () => {" + swap(strip(text("worker")), "createTessera(),", "createTessera({ locateFile: p => p, instantiateWasm: (imports, done) => { wasm.then(b => WebAssembly.instantiate(b, imports)).then(r => done(r.instance, r.module)); return {}; } }),") + "\\n})();";
globalThis.start = at => { const w = new Worker(at); w.postMessage({ wasm: bytes("wasm") }); return w; };
let main = swap(swap(text("main"), 'from "../../engines/render/live/live.mjs"', "from " + JSON.stringify(at.live)), 'from "./scene.mjs"', "from " + JSON.stringify(at.scene));
await import(url(swap(main, 'new Worker("worker.mjs", { type: "module" })', "start(" + JSON.stringify(url(worker)) + ")")));
} catch (error) { document.getElementById("hud").textContent = "加载失败：" + (error.message || error); }
</script>`;
writeFileSync(new URL(out, root), page + data + "\n" + boot + "\n");
console.log(out, (readFileSync(new URL(out, root)).length / 1e6).toFixed(1), "MB");
