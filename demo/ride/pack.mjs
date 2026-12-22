// Puts the whole demo into one page: every module and the engine as text in it,
// turned back into modules when it opens.
//   node demo/ride/pack.mjs demo/windplain-ride-1.html
import { readFileSync, writeFileSync } from "node:fs";
const root = new URL("../../", import.meta.url), out = process.argv[2];
const read = p => readFileSync(new URL(p, root));
const parts = {
  core: read("demo/ride/vendor/three.core.js"), three: read("demo/ride/vendor/three.module.js"),
  engine: read("build/wasm/tessera.mjs"), wasm: read("build/wasm/tessera.wasm"), host: read("build/wasm/host.mjs"),
  stage: read("demo/ride/stage.mjs"), worker: read("demo/ride/worker.mjs"), main: read("demo/ride/main.mjs"),
};
const page = read("demo/ride/index.html").toString().replace(/<script[\s\S]*<\/script>\s*$/, "");
const data = Object.entries(parts).map(([k, v]) => `<script type="text/plain" id="m-${k}">${v.toString("base64")}</script>`).join("\n");
const boot = `<script type="module">
const bytes = id => Uint8Array.from(atob(document.getElementById("m-" + id).textContent), c => c.charCodeAt(0));
const text = id => new TextDecoder().decode(bytes(id));
const url = (body, type = "text/javascript") => URL.createObjectURL(new Blob([body], { type }));
const swap = (source, from, to) => { if (!source.includes(from)) throw new Error("missing " + from); return source.split(from).join(to); };
const core = url(text("core"));
const three = url(swap(text("three"), "'./three.core.js'", JSON.stringify(core)));
// A page opened from a file may not start a module worker, so the engine, its
// loader, the stage and the worker are joined into one plain script.
const strip = source => source.replace(/^import .*$/gm, "").replace(/^export /gm, "");
const engine = swap(swap(text("engine"), "export default Module", ""), "import.meta.url", '"file:///"');
const worker = "const createModule = (() => {" + engine + "\\nreturn Module; })();\\n"
  + "const createTessera = (() => {" + strip(text("host")) + "\\nreturn createTessera; })();\\n"
  + "const {build, sky, DT, PACES} = (() => {" + strip(text("stage")) + "\\nreturn {build, sky, DT, PACES}; })();\\n"
  + "const wasm = new Promise(done => addEventListener('message', function first(e) { if (e.data.wasm) removeEventListener('message', first), done(e.data.wasm); }));\\n"
  + "(async () => {" + swap(strip(text("worker")), "createTessera();", "createTessera({ locateFile: p => p, instantiateWasm: (imports, done) => { wasm.then(b => WebAssembly.instantiate(b, imports)).then(r => done(r.instance, r.module)); return {}; } });") + "\\n})();";
let main = swap(text("main"), 'from "three"', "from " + JSON.stringify(three));
main = swap(main, 'new Worker("worker.mjs", { type: "module" });', "new Worker(" + JSON.stringify(url(worker)) + "); worker.postMessage({ wasm: bytes('wasm') });");
globalThis.bytes = bytes;
import(url(main)).catch(e => document.getElementById("hud").textContent = "载入失败: " + e.message);
</script>`;
writeFileSync(new URL(out, root), page + data + "\n" + boot + "\n");
console.log(out, (readFileSync(new URL(out, root)).length / 1e6).toFixed(1), "MB");
