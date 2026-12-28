import {
	AnimationMixer, BufferGeometry, Color, DirectionalLight, GridHelper,
	HemisphereLight, Line, LineBasicMaterial, Mesh, MeshBasicMaterial,
	OrthographicCamera, PlaneGeometry, Scene, Vector3, WebGLRenderer,
} from 'three';
import { GLTFLoader } from 'three/addons/loaders/GLTFLoader.js';
import { clone } from 'three/addons/utils/SkeletonUtils.js';

const frames = 120;
const root = document.querySelector('#board');
const stride = +root.dataset.stride;
const allTracks = root.dataset.gait === 'trot';
const paired = root.dataset.paired === 'yes';
const transition = root.dataset.transition === 'yes';
const pelvisPhase = root.dataset.pelvisPhase === 'yes';
const status = document.querySelector('#status');
const phaseInput = document.querySelector('#phase');
const phaseText = document.querySelector('#phaseText');
const play = document.querySelector('#play');
const prev = document.querySelector('#prev');
const next = document.querySelector('#next');
const seam = document.querySelector('#seam');
const secondBeat = document.querySelector('#secondBeat');
const variants = [...root.querySelectorAll('.variant:not([hidden])')];
const names = ['左后', '右后', '左前', '右前'];
const svgNS = 'http://www.w3.org/2000/svg';

function cameraFor(kind, aspect, travel = 0) {
	const side = kind === 'side';
	const fit = Math.max(side ? 2.44 : .90, (side ? 3.40 : 1.69) / aspect);
	const camera = new OrthographicCamera(-fit * aspect / 2, fit * aspect / 2, fit / 2, -fit / 2, .01, 30);
	if (side) {
		camera.position.set(-6, 1.02, .25 + travel);
		camera.lookAt(0, 1.02, .25 + travel);
	} else {
		camera.position.set(-4.3, 1.28, -3.35 + travel);
		camera.lookAt(0, .23, -.59 + travel);
	}
	camera.updateMatrixWorld();
	return camera;
}

function getToes(mesh) {
	const p = mesh.geometry.attributes.position;
	return [true, false, true, false].slice(0, allTracks ? 4 : 2).map((left, foot) => {
		const points = [];
		for (let i = 0; i < p.count; i++) {
			if (p.getY(i) < .004 && (p.getZ(i) > 0) === (foot >= 2) && (p.getX(i) > 0) === left)
				points.push(i);
		}
		points.sort((a, b) => p.getZ(b) - p.getZ(a));
		if (points.length < 3)
			throw new Error('对照模型缺少蹄趾点');
		return points.slice(0, 3);
	});
}

function toePosition(mesh, indices) {
	const p = mesh.geometry.attributes.position;
	const point = new Vector3();
	const sum = new Vector3();
	for (const i of indices) {
		mesh.applyBoneTransform(i, point.fromBufferAttribute(p, i));
		sum.add(mesh.localToWorld(point));
	}
	return sum.divideScalar(indices.length);
}

function pose(group, phase) {
	group.mixer.setTime(Math.min(phase * group.clip.duration, group.clip.duration - 1e-7));
	group.scene.updateMatrixWorld(true);
}

function contactStates(heights) {
	const within = y => y >= -.020 && y <= .006;
	return heights.map((y, f) => {
		if (y < -.020)
			return 'deep';
		if (!within(y))
			return 'air';
		for (let start = -2; start <= 0; start++) {
			if ([0, 1, 2].every(d => {
				const i = f + start + d;
				return within(heights[transition ? i : (i + frames) % frames]);
			}))
				return 'contact';
		}
		return 'air';
	});
}

function makeTrack(container, label, states) {
	const name = document.createElement('span');
	name.textContent = label;
	const track = document.createElement('span');
	track.className = 'track';
	track.title = label + '蹄：紫色边界为 0% / 100% 接缝';
	const svg = document.createElementNS(svgNS, 'svg');
	svg.setAttribute('viewBox', '0 0 120 12');
	svg.setAttribute('preserveAspectRatio', 'none');
	for (let start = 0; start < frames;) {
		const state = states[start];
		let end = start + 1;
		while (end < frames && states[end] === state)
			end++;
		if (state !== 'air') {
			const rect = document.createElementNS(svgNS, 'rect');
			rect.setAttribute('x', start);
			rect.setAttribute('width', end - start);
			rect.setAttribute('height', 12);
			rect.setAttribute('fill', state === 'contact' ? 'var(--stance)' : 'var(--amber)');
			svg.append(rect);
		}
		start = end;
	}
	const cursor = document.createElement('i');
	track.append(svg, cursor);
	container.append(name, track);
	return cursor;
}

function floor(scene) {
	const mat = new MeshBasicMaterial({ color: 0xdce5e3, polygonOffset: true, polygonOffsetFactor: 1 });
	const plane = new Mesh(new PlaneGeometry(12, 12), mat);
	plane.rotation.x = -Math.PI / 2;
	plane.position.y = -.001;
	scene.add(plane);

	const ruler = new GridHelper(stride * 8, 48, 0x72a49d, 0xb9ccc8);
	ruler.position.y = -.0004;
	scene.add(ruler);

	const line = new Line(
		new BufferGeometry().setFromPoints([new Vector3(0, 0, -5), new Vector3(0, 0, 5)]),
		new LineBasicMaterial({ color: 0x41827b }),
	);
	scene.add(line);
	return { ruler, plane, line };
}

function attach(gltf, element) {
	const host = clone(gltf.scene);
	const scene = new Scene();
	scene.background = new Color(0xf9fbf8);
	scene.add(host, new HemisphereLight(0xfffbef, 0xa0aeb2, 2.1));
	const key = new DirectionalLight(0xfff1de, 2.8);
	key.position.set(-3, 5, 3);
	scene.add(key);
	const fill = new DirectionalLight(0xe2f0ff, 1.15);
	fill.position.set(3, 3, -4);
	scene.add(fill);
	const grid = floor(scene);

	let mesh;
	host.traverse(object => {
		if (object.isSkinnedMesh) {
			mesh = object;
			mesh.frustumCulled = false;
		}
	});
	if (!mesh)
		throw new Error('GLB 没有可播放的马匹骨架');
	const clip = gltf.animations.find(clip => clip.name === element.dataset.clip);
	if (!clip)
		throw new Error('缺少动作：' + element.dataset.clip);

	const mixer = new AnimationMixer(host);
	mixer.clipAction(clip).play();
	element.querySelector('.duration').textContent = clip.duration.toFixed(3) + (transition ? ' s' : ' s／圈');
	const views = [...element.querySelectorAll('.view')];
	const marks = names.slice(0, 2).map(() => {
		const dot = document.createElement('span');
		dot.className = 'toe-point';
		dot.hidden = true;
		const label = document.createElement('span');
		label.className = 'foot';
		label.hidden = true;
		views[1].append(dot, label);
		return { dot, label };
	});
	const toes = getToes(mesh);
	const group = { scene, mesh, clip, mixer, views, marks, toes, grid };
	if (pelvisPhase || transition) {
		const track = clip.tracks.find(track => track.name.endsWith('_pelvis.position'));
		if (!track)
			throw new Error('动作没有骨盆位移轨道：' + clip.name);
		group.pelvis = track.createInterpolant();
		if (pelvisPhase) {
			group.speedLabel = document.createElement('span');
			group.speedLabel.className = 'pelvis-speed';
			views[0].append(group.speedLabel);
		}
	}
	const heights = toes.map(() => []);
	for (let f = 0; f < frames; f++) {
		pose(group, f / frames);
		toes.forEach((ids, i) => heights[i].push(toePosition(mesh, ids).y));
	}
	group.states = heights.map(contactStates);
	const tracks = element.querySelector('.tracks');
	const order = paired ? [2, 1, 3, 0] : group.states.map((_, i) => i);
	group.cursors = order.map(i => makeTrack(tracks, names[i], group.states[i]));
	return group;
}

async function main() {
	const blob = document.querySelector('#horse-glb');
	const binary = Uint8Array.from(atob(blob.textContent.trim()), c => c.charCodeAt(0));
	blob.remove();
	const gltf = await new GLTFLoader().parseAsync(binary.buffer, '');
	const groups = variants.map(element => attach(gltf, element));

	const renderer = new WebGLRenderer({ antialias: true, alpha: true });
	renderer.setPixelRatio(Math.min(devicePixelRatio, 1.6));
	renderer.setClearColor(0xffffff, 0);
	renderer.domElement.setAttribute('aria-label', '并排动作，各有侧面全身和后蹄近景');
	root.prepend(renderer.domElement);
	renderer.autoClear = false;

	let phase = 0, playing = !matchMedia('(prefers-reduced-motion: reduce)').matches;
	let last, raf = 0;

	function draw() {
		const width = root.clientWidth, height = root.clientHeight;
		if (renderer.domElement.style.width !== width + 'px' || renderer.domElement.style.height !== height + 'px')
			renderer.setSize(width, height);
		renderer.setScissorTest(false);
		renderer.setViewport(0, 0, width, height);
		renderer.clear();
		renderer.setScissorTest(true);
		const boardRect = root.getBoundingClientRect();
		for (const group of groups) {
			pose(group, phase);
			const travel = transition ? group.pelvis.evaluate(phase * group.clip.duration)[2] : 0;
			if (group.speedLabel) {
				const seconds = group.clip.duration;
				const heightAt = at => group.pelvis.evaluate(((at + 1) % 1) * seconds)[1];
				const velocity = 1000 * (heightAt(phase + 1 / frames) - heightAt(phase - 1 / frames)) / (2 * seconds / frames);
				const speed = Math.round(velocity);
				group.speedLabel.textContent = `骨盆 ${speed < 0 ? '↓' : speed > 0 ? '↑' : '—'} ${Math.abs(speed)} mm/s`;
			}
			if (transition) {
				const tick = stride / 6;
				group.grid.ruler.position.z = Math.round(travel / tick) * tick;
				group.grid.plane.position.z = group.grid.line.position.z = travel;
			} else {
				group.grid.ruler.position.z = -(phase * stride) % (stride / 6);
			}
			group.cursors.forEach(cursor => cursor.style.left = `calc(${phase * 100}% - 1px)`);
			group.views.forEach((view, i) => {
				const rect = view.getBoundingClientRect();
				const w = view.clientWidth, h = view.clientHeight;
				const x = Math.round(rect.left - boardRect.left) + view.clientLeft;
				const y = height - Math.round(rect.top - boardRect.top) - view.clientTop - h;
				const camera = cameraFor(i === 0 ? 'side' : 'hind', w / h, travel);
				renderer.setViewport(x, y, w, h);
				renderer.setScissor(x, y, w, h);
				renderer.clearDepth();
				renderer.render(group.scene, camera);
				if (i === 0)
					return;
				group.marks.forEach(({ dot, label }, j) => {
					const p = toePosition(group.mesh, group.toes[j]);
					const mm = Math.round(p.y * 1000);
					const state = group.states[j][transition ? Math.min(frames - 1, Math.floor(phase * frames)) : Math.floor(phase * frames) % frames];
					const symbol = state === 'contact' ? '●' : state === 'deep' ? '▲' : '○';
					const point = p.clone().project(camera);
					dot.hidden = label.hidden = Math.abs(point.x) > 1 || Math.abs(point.y) > 1;
					dot.dataset.state = label.dataset.state = state;
					label.textContent = `${symbol} ${names[j]} ${mm} mm`;
					const screenX = (point.x + 1) * w / 2;
					const screenY = (1 - point.y) * h / 2;
					dot.style.left = `${screenX}px`;
					dot.style.top = `${screenY}px`;
					label.style.left = `${Math.max(54, Math.min(w - 54, screenX + (j === 0 ? 13 : -13)))}px`;
					label.style.top = `${Math.max(30, Math.min(h - 11, screenY + (j === 0 ? -13 : 13)))}px`;
				});
			});
		}
		phaseInput.value = Math.round(phase * frames);
		const p = Math.round(phase * 100);
		const onSeam = phase <= 1 / frames || phase >= 1 - 1 / frames;
		const crossing = playing && (phase < .045 || phase > .955);
		phaseText.dataset.seam = onSeam || crossing;
		phaseText.value = transition ? (phase * groups[0].clip.duration).toFixed(2) + ' s' : `${p}%${onSeam ? ' · 接缝' : crossing ? ' · 过缝' : ''}`;
		root.dataset.phase = phase.toFixed(4);
	}

	function refresh() {
		if (!raf)
			raf = requestAnimationFrame(update);
	}

	function update(now) {
		raf = 0;
		if (playing && last !== undefined) {
			const delta = Math.min(now - last, 50);
			if (transition) {
				phase = Math.min(1, phase + delta / (1000 * groups[0].clip.duration));
				if (phase === 1) {
					playing = false;
					play.textContent = '重播';
				}
			} else {
				phase = (phase + delta / 2350) % 1;
			}
		}
		last = now;
		draw();
		if (playing)
			refresh();
	}

	function toggle(on) {
		playing = on;
		last = undefined;
		play.textContent = on ? '暂停' : '播放';
		refresh();
	}

	function seek(frame) {
		phase = Math.max(0, Math.min(frames, frame)) / frames;
		toggle(false);
	}

	play.addEventListener('click', () => {
		if (transition && phase === 1)
			phase = 0;
		toggle(!playing);
	});
	for (const button of document.querySelectorAll('[data-seek-time]')) {
		button.addEventListener('click', () => seek(+button.dataset.seekTime / groups[0].clip.duration * frames));
		button.disabled = false;
	}
	phaseInput.addEventListener('input', () => seek(+phaseInput.value));
	prev.addEventListener('click', () => seek(+phaseInput.value - 1));
	next.addEventListener('click', () => seek(+phaseInput.value + 1));
	seam.addEventListener('click', () => seek(0));
	if (secondBeat) {
		secondBeat.addEventListener('click', () => seek(65));
		secondBeat.disabled = false;
	}
	new ResizeObserver(refresh).observe(root);
	for (const control of [play, prev, next, seam, phaseInput])
		control.disabled = false;
	status.textContent = transition ? '两组动作已载入。暂停后可逐步比较；末帧停止，可重播。' : '3 组动作已载入。默认慢放：每圈 2.35 秒；暂停后可按 1／120 圈逐步比较。';
	toggle(playing);
}

main().catch(error => {
	status.dataset.error = '';
	status.textContent = '预览未能启动：' + error.message + '。请确认浏览器支持 WebGL 2。';
	console.error(error);
});
