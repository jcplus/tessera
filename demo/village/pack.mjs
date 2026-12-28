import { readFileSync, writeFileSync } from "node:fs";

const root = new URL("../../", import.meta.url);
const read = path => readFileSync(new URL(path, root));
const out = process.argv[2];
if (!out)
	throw new Error("Usage: node demo/village/pack.mjs build/exams/village-a1-preview.html");
const sources = {
	engine: "build/wasm/tessera.mjs",
	wasm: "build/wasm/tessera.wasm",
	host: "bindings/wasm/host.mjs",
	fixture: "tests/scenes/village_a1.json",
	simulation: "demo/village/worker.js",
};
const tags = Object.entries(sources).map(([key, path]) =>
	'<script id="a1-' + key + '" type="text/plain">' + read(path).toString("base64") + '</script>');
const runtime = tags.join("\n") + "<script>" + read("demo/village/boot.js") + "\n" +
	read("demo/village/client.js") + "</script>";
const page = read("demo/village/index.html").toString().replace("<!-- A1_RUNTIME -->", () => runtime);
writeFileSync(new URL(out, root), page);
