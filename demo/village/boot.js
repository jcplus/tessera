function launchWorker() {
	const bytes = name => Uint8Array.from(atob(document.getElementById("a1-" + name).textContent), c => c.charCodeAt(0));
	const string = name => new TextDecoder().decode(bytes(name));
	const core = string("engine").replace(/export default Module\s*;?/, "").replaceAll("import.meta.url", '"file:///"');
	const host = string("host").replace(/^import .*$/gm, "").replace(/^export /gm, "");
	const program = core + "\nconst createModule = Module;\n" + host +
		"\nconst fixture = " + string("fixture").trim() + ";\n" +
		"self.onmessage = async ({data}) => {\ntry { const wasm = await WebAssembly.compile(data.wasm); const engine = await createTessera({ instantiateWasm: (imports, done) => { done(new WebAssembly.Instance(wasm, imports), wasm); return {}; } });\n" +
		string("simulation") + "\n} catch (err) { postMessage({error: err.message}); }\n};";
	const worker = new Worker(URL.createObjectURL(new Blob([program], { type: "text/javascript" })));
	const wasm = bytes("wasm");
	worker.postMessage({ wasm }, [wasm.buffer]);
	return worker;
}
