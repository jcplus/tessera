export function mountCampaign(mist, boot, doc = document, host = window) {
	const title   = doc.getElementById("chapter");
	const status  = doc.getElementById("objective");
	const bearing = doc.getElementById("bearing");
	const action  = doc.getElementById("mission-action");
	const frame   = doc.createElement("iframe");

	const dialogue = doc.getElementById("dialogue");
	let started = -Infinity, timer;
	let phase = "mist";
	let hatchReady = false;
	let atRelay = false;

	const show = (text, label = "") => {
		status.textContent = text;
		action.textContent = label;
		action.hidden      = !label;
	};

	function interact() {
		if (phase === "mist" && hatchReady) {
			phase = "descent";
			host.removeEventListener("message", fromMist);
			frame.remove();
			title.textContent = "02 / 下层竖井";
			show("灯塔的信号已送达下层。正在开启检修通道。");
			doc.getElementById("world").hidden = false;
			boot();
		} else if (phase === "descent" && atRelay) {
			phase = "complete";
			bearing.hidden = true;
			show("回传成功。上下两层的中继已连通，可继续探索。");
		}
	}

	function fromMist(event) {
		if (event.source !== frame.contentWindow)
			return;
		switch (event.data?.mistRelay) {
			case "search":
				hatchReady = false;
				show("收集三组回声，点亮中继灯塔。WASD 移动 · E 调频 · F 朝向目标 · T 限时 · 1 手枪 · 0 空手");
				frame.focus();
				break;
			case "lit":
				show("灯塔已点亮。正在等待下层检修通道回应。");
				break;
			case "ready":
				hatchReady = true;
				show("下层收到灯塔信号。按 G，或从灯塔进入检修通道。", "进入下层");
				break;
			case "enter":
				interact();
				break;
		}
	}

	action.addEventListener("click", interact);
	host.addEventListener("message", fromMist);
	frame.id     = "mist-deck";
	frame.title  = "上层：雾潮栈道";
	frame.srcdoc = mist;
	doc.body.append(frame);

	return {
		selectWeapon(e) {
			if (e.repeat || e.metaKey || e.altKey || e.ctrlKey)
				return false;
			switch (e.code) {
				case "Digit1": case "Numpad1":
					host.weaponDrawn = true;
					break;
				case "Digit0": case "Numpad0":
					host.weaponDrawn = false;
					break;
				case "KeyQ":
					host.weaponDrawn = !host.weaponDrawn;
					break;
				default:
					return false;
			}
			return true;
		},
		speak() {
			started = host.performance.now();
			dialogue.textContent = "探索员：这里是探索队，收到请回答。";
			dialogue.hidden = false;
			host.clearTimeout(timer);
			timer = host.setTimeout(()=>{ dialogue.hidden = true; },2400);
		},
		get speech() {
			const t = (host.performance.now()-started)/1000;
			return t<2.4?t:-1;
		},
		updateRelay(girl, yaw, target) {
			if (phase !== "descent")
				return;
			const dx       = target.x - girl[0];
			const dz       = target.z - girl[2];
			const distance = Math.hypot(dx, dz);
			atRelay = distance <= target.reach && Math.abs(girl[1] - target.y) <= target.reachY;
			bearing.hidden          = atRelay;
			bearing.style.transform = `rotate(${Math.atan2(dx, -dz) + yaw}rad)`;
			const text = atRelay
				? "已到竖井观测台。按 E 回传灯塔信号。"
				: `前往竖井观测台 · ${Math.ceil(distance)} m。沿地面通道前进，方向键＋空格闪避酸液。`;
			if (status.textContent !== text)
				show(text, atRelay ? "回传信号" : "");
		},
		interact,
	};
}
