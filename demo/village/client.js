const el = id => document.getElementById(id);
const controls = ["play", "step", "storm", "night", "reset", "camera"];
const worker = launchWorker();
const labels = [
	["模拟时间", "time", " s"], ["居民", "total", " 人"], ["累计到过桥面", "crossers", " 人"],
	["当前在家", "indoors", " 人"], ["累计观测到逃火", "fled", " 人"], ["燃烧", "fires", " 处"],
	["雨量", "rain", " mm/h"], ["上游水深最大涨幅", "rise", " m"], ["雨滴实例", "rainInstances", " 个"],
	["引擎灯光", "lamps", " 盏"],
];
for (const [label, name] of labels) {
	const key = document.createElement("dt");
	const value = document.createElement("dd");
	key.textContent = label;
	value.id = "readout-" + name;
	value.textContent = "—";
	el("readout").append(key, value);
}

let busy = true, running = false, timer, current;
function sync() {
	for (const id of controls)
		el(id).disabled = busy || !current;
	el("play").disabled = !current || (busy && !running);
	if (current && !busy) {
		el("step").disabled = current.time >= 74;
		el("storm").disabled = current.time >= 38;
		el("play").disabled = current.time >= 74;
	}
	el("play").ariaPressed = String(running);
	el("play").textContent = running ? "暂停" : "播放";
}

function send(action, value) {
	if (busy)
		return;
	busy = true;
	sync();
	worker.postMessage({ action, value });
}

function pause() {
	running = false;
	clearTimeout(timer);
	sync();
}

worker.onmessage = async ({ data }) => {
	if (data.error) {
		busy = false;
		pause();
		el("notice").textContent = "引擎错误：" + data.error;
		return;
	}
	if (data.audit) {
		busy = false;
		sync();
		window.dispatchEvent(new CustomEvent("a1-audit", { detail: data.audit }));
		return;
	}
	el("frame").src = "data:image/png;base64," + data.picture;
	await el("frame").decode();
	current = data.readout;
	for (const [, name, unit] of labels)
		el("readout-" + name).textContent = current[name] + unit;
	el("night").ariaPressed = String(current.night);
	el("night").textContent = current.night ? "切回日景" : "切到夜景";
	el("notice").textContent = [
		current.night ? "夜间" : "白天", current.storm ? "风雨阶段" : "通勤阶段",
		"模拟时间 " + current.time.toFixed(1) + " 秒", "渲染 " + current.renderDevice.toUpperCase(),
	].join("  ·  ");
	Object.assign(document.querySelector("main").dataset, {
		time: current.time, hour: current.hour, camera: current.camera,
		pathBefore: current.pathBefore, pathAfter: current.pathAfter,
	});
	busy = false;
	if (current.time >= 74)
		pause();
	sync();
	if (running)
		timer = setTimeout(() => send("step"), 50);
};
worker.onerror = ({ message }) => {
	pause();
	el("notice").textContent = "加载失败：" + message;
};
el("play").onclick = () => {
	if (running)
		return pause();
	running = true;
	send("step");
};
for (const id of ["step", "storm", "night", "reset"])
	el(id).onclick = () => { pause(); send(id); };
el("camera").onchange = e => { pause(); send("camera", e.target.value); };

// Narrow local acceptance hooks: only the public simulation step and readback.
window.addEventListener("a1-inspect", ({ detail }) => {
	if (detail === "audit" || detail === "finish") {
		pause();
		send(detail);
	}
});
