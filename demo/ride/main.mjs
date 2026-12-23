// Draws what the worker sends: the engine's meshes, its light, its sky and its
// dust. Nothing in the world is shaped or moved here.
import * as THREE from "three";

const ROW = 21;  // numbers of a place: x y z yaw, scale, tint, clip, time, film, lean x z, feet, slope x z, pitch, roll
const SHUTTER = 1 / 40;  // s the lens is open, for the blur of what rushes by
const worker = new Worker("worker.mjs", { type: "module" });
const hud = document.getElementById("hud"), fade = document.getElementById("fade"), canvas = document.getElementById("view");

const renderer = new THREE.WebGLRenderer({ canvas, antialias: true });
renderer.setPixelRatio(Math.min(devicePixelRatio, 2));
renderer.shadowMap.enabled = true;
renderer.shadowMap.type = THREE.PCFShadowMap;
renderer.autoClear = false;
const scene = new THREE.Scene(), camera = new THREE.PerspectiveCamera(36, 9 / 16, 0.5, 2000);
const solid = new THREE.MeshLambertMaterial({ vertexColors: true });
const leaf = new THREE.MeshLambertMaterial({ vertexColors: true, side: THREE.DoubleSide });
const coat = new THREE.MeshPhongMaterial({ vertexColors: true, shininess: 14, specular: 0x222222, side: THREE.DoubleSide });

let view = null, sun = null, frame = null, blur = true, paused = false, fps = 0, shown = performance.now();
let target = null;  // the world without the mount, with its depth

function geometry(m) {
  const g = new THREE.BufferGeometry();
  g.setAttribute("position", new THREE.BufferAttribute(m.positions, 3));
  if (m.colors) g.setAttribute("color", new THREE.BufferAttribute(m.colors, 3));
  g.setIndex(new THREE.BufferAttribute(m.indices, 1));
  if (m.normals) g.setAttribute("normal", new THREE.BufferAttribute(m.normals, 3));
  else g.computeVertexNormals();
  return g;
}

function place(o, row, at) {
  o.position.set(row[at], row[at + 1], row[at + 2]);
  o.rotation.set(0, row[at + 3], 0);
  o.scale.set(row[at + 4], row[at + 5], row[at + 6]);
  o.updateMatrix();
}

// Still things, in strips along the lane so that what is off screen is skipped.
function scenery(list) {
  const dummy = new THREE.Object3D(), colour = new THREE.Color();
  for (const m of list) {
    if (!m.positions?.length || !m.indices?.length) continue;
    const g = geometry(m), material = m.engine === "flora" ? leaf : solid;
    if (!m.instances) {
      const mesh = new THREE.Mesh(g, material);
      mesh.receiveShadow = true;
      scene.add(mesh);
      continue;
    }
    const strips = new Map();
    for (let i = 0; i < m.count; ++i) {
      const key = Math.floor(m.instances[i * ROW] / 12);
      (strips.get(key) ?? strips.set(key, []).get(key)).push(i);
    }
    for (const ids of strips.values()) {
      const mesh = new THREE.InstancedMesh(g, material, ids.length);
      ids.forEach((i, k) => {
        place(dummy, m.instances, i * ROW);
        mesh.setMatrixAt(k, dummy.matrix);
        mesh.setColorAt(k, colour.setRGB(m.instances[i * ROW + 7], m.instances[i * ROW + 8], m.instances[i * ROW + 9]));
      });
      mesh.computeBoundingSphere();
      mesh.receiveShadow = true;
      scene.add(mesh);
    }
  }
}

// The moving meshes, kept by name and refilled.
const mounts = new THREE.Group(), live = new Map();
scene.add(mounts);
function moving(list) {
  const there = new Set();
  for (const m of list) {
    if (!m.positions?.length) continue;
    there.add(m.name);
    let o = live.get(m.name);
    if (!o || o.geometry.getAttribute("position").array.length !== m.positions.length) {
      if (o) mounts.remove(o), o.geometry.dispose();
      o = new THREE.Mesh(geometry(m), coat);
      o.castShadow = o.receiveShadow = true;
      o.frustumCulled = false;
      o.matrixAutoUpdate = false;
      mounts.add(o), live.set(m.name, o);
    } else {
      for (const [name, a] of [["position", m.positions], ["normal", m.normals], ["color", m.colors]]) {
        if (!a) continue;
        const at = o.geometry.getAttribute(name);
        at.array.set(a), at.needsUpdate = true;
      }
      if (!m.normals) o.geometry.computeVertexNormals();
    }
    if (m.instances) place(o, m.instances, 0);
    else o.position.set(0, 0, 0), o.rotation.set(0, 0, 0), o.scale.set(1, 1, 1), o.updateMatrix();
  }
  for (const [name, o] of live) if (!there.has(name)) mounts.remove(o), o.geometry.dispose(), live.delete(name);
}

// Dust: each speck of the engine's table as a soft round of its size and thickness.
const DUST = 4000, dustPos = new Float32Array(DUST * 3), dustSize = new Float32Array(DUST), dustThick = new Float32Array(DUST);
const dust = new THREE.Points(new THREE.BufferGeometry(), new THREE.ShaderMaterial({
  transparent: true, depthWrite: false,
  uniforms: { scale: { value: 1000 }, tint: { value: new THREE.Color() } },
  vertexShader: `attribute float size; attribute float thick; uniform float scale; varying float a;
    void main() { vec4 v = modelViewMatrix * vec4(position, 1.0); gl_Position = projectionMatrix * v; gl_PointSize = scale * size / -v.z; a = thick; }`,
  fragmentShader: `uniform vec3 tint; varying float a;
    void main() { float r = length(gl_PointCoord - 0.5) * 2.0; if (r > 1.0) discard; gl_FragColor = vec4(tint, a * (1.0 - r * r)); }`,
}));
for (const [name, a, n] of [["position", dustPos, 3], ["size", dustSize, 1], ["thick", dustThick, 1]]) dust.geometry.setAttribute(name, new THREE.BufferAttribute(a, n));
dust.frustumCulled = false;
scene.add(dust);
function specks(table) {
  const n = table ? Math.min(DUST, table.length / 5) : 0;
  for (let i = 0; i < n; ++i) {
    dustPos.set(table.subarray(i * 5, i * 5 + 3), i * 3);
    dustSize[i] = table[i * 5 + 3] * 2, dustThick[i] = table[i * 5 + 4] * 0.7;
  }
  dust.geometry.setDrawRange(0, n);
  for (const a of Object.values(dust.geometry.attributes)) a.needsUpdate = true;
}

// The blur of a camera that keeps pace with the rider: every point of the world
// streaks as far as it moves on screen while the lens is open, which follows
// from how deep it lies.
const smear = new THREE.ShaderMaterial({
  uniforms: { colour: { value: null }, depth: { value: null }, projection: { value: new THREE.Matrix4() }, inverse: { value: new THREE.Matrix4() }, travel: { value: 0 } },
  depthTest: true, depthWrite: true, depthFunc: THREE.AlwaysDepth,
  vertexShader: `varying vec2 at; void main() { at = uv; gl_Position = vec4(position.xy, 0.0, 1.0); }`,
  fragmentShader: `uniform sampler2D colour, depth; uniform mat4 projection, inverse; uniform float travel; varying vec2 at;
    void main() {
      float d = texture2D(depth, at).x;
      vec4 v = inverse * vec4(at * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
      v /= v.w;
      vec4 q = projection * vec4(v.x + travel, v.y, v.z, 1.0);
      float along = d < 1.0 ? clamp((q.x / q.w * 0.5 + 0.5) - at.x, -0.12, 0.12) : 0.0;
      vec3 sum = vec3(0.0);
      for (int i = 0; i < 16; ++i) sum += texture2D(colour, at + vec2(along * (float(i) / 15.0 - 0.5), 0.0)).rgb;
      gl_FragColor = vec4(sum / 16.0, 1.0);
      gl_FragDepth = d;
      #include <colorspace_fragment>
    }`,
});
const quad = new THREE.Scene(), flat = new THREE.OrthographicCamera(-1, 1, 1, -1, 0, 1);
quad.add(new THREE.Mesh(new THREE.PlaneGeometry(2, 2), smear));

function size() {
  const w = canvas.clientWidth, h = canvas.clientHeight;
  renderer.setSize(w, h, false);
  const ratio = renderer.getPixelRatio(), W = Math.round(w * ratio), H = Math.round(h * ratio);
  target?.dispose();
  target = new THREE.WebGLRenderTarget(W, H, { type: THREE.HalfFloatType, samples: 4, depthTexture: new THREE.DepthTexture(W, H, THREE.FloatType) });
  dust.material.uniforms.scale.value = H / (2 * Math.tan(THREE.MathUtils.degToRad(camera.fov) / 2));
}
addEventListener("resize", size);

function setup(s) {
  view = s.camera;
  camera.fov = view.fov, camera.updateProjectionMatrix();
  const l = s.light, rgb = c => new THREE.Color().setRGB(...c);
  sun = new THREE.DirectionalLight(rgb(l.sun_between_clouds), Math.PI * 0.75);
  sun.castShadow = true;
  sun.shadow.mapSize.set(2048, 2048);
  Object.assign(sun.shadow.camera, { left: -9, right: 9, top: 9, bottom: -9, near: 1, far: 80 });
  sun.shadow.bias = -0.0005, sun.shadow.normalBias = 0.03;
  sun.userData.from = new THREE.Vector3(...l.sun).multiplyScalar(40);
  scene.add(sun, sun.target, new THREE.HemisphereLight(rgb(l.sky), rgb(l.ground), Math.PI * 1.05));
  scene.fog = new THREE.FogExp2(rgb(l.fog), 0.0021);
  dust.material.uniforms.tint.value.setRGB(0.66, 0.6, 0.45);
  scenery(s.scenery);
  new THREE.TextureLoader().load("data:image/png;base64," + s.sky.png_base64, t => {
    t.colorSpace = THREE.SRGBColorSpace;
    scene.background = t;
  });
  size();
}

let lastX = null;
function draw() {
  const r = frame.rider, travel = blur && !paused ? r.speed * SHUTTER : 0;
  if (lastX !== null && Math.abs(r.x - lastX) > 20) fade.style.transition = "none", fade.style.opacity = 1, requestAnimationFrame(() => (fade.style.transition = "", fade.style.opacity = 0));
  lastX = r.x;
  const pitch = THREE.MathUtils.degToRad(view.pitch), aim = new THREE.Vector3(r.x + 0.2, view.aim, r.z);
  camera.position.set(aim.x, aim.y + Math.sin(pitch) * view.distance, aim.z + Math.cos(pitch) * view.distance);
  camera.lookAt(aim);
  camera.updateMatrixWorld();
  sun.position.copy(aim).add(sun.userData.from), sun.target.position.copy(aim);
  smear.uniforms.colour.value = target.texture, smear.uniforms.depth.value = target.depthTexture;
  smear.uniforms.projection.value.copy(camera.projectionMatrix), smear.uniforms.inverse.value.copy(camera.projectionMatrixInverse);
  smear.uniforms.travel.value = travel;
  // First the world, the mount there only for its shadow; then its streaks;
  // then the mount, sharp, for the camera keeps pace with it.
  coat.colorWrite = coat.depthWrite = false;
  renderer.setRenderTarget(target);
  renderer.clear();
  renderer.render(scene, camera);
  renderer.setRenderTarget(null);
  renderer.clear();
  renderer.render(quad, flat);
  coat.colorWrite = coat.depthWrite = true;
  const background = scene.background;
  scene.background = null;
  const rest = scene.children.filter(c => c !== mounts && !c.isLight && c !== sun.target && c.visible);
  for (const c of rest) c.visible = false;
  renderer.render(scene, camera);
  for (const c of rest) c.visible = true;
  scene.background = background;
}

const GAIT = { idle: "站立", walk: "慢步", trot: "快步", gallop: "疾驰" };
function tick() {
  requestAnimationFrame(tick);
  if (!frame || !view) return;
  draw();
  const now = performance.now();
  fps += (1000 / Math.max(1, now - shown) - fps) * 0.05, shown = now;
  hud.textContent = `${GAIT[frame.rider.clip] ?? frame.rider.clip} ${frame.rider.speed.toFixed(1)} m/s · 引擎 ${frame.ms.toFixed(1)} ms · ${fps.toFixed(0)} fps`;
}

worker.onmessage = e => {
  if (e.data.say) hud.textContent = e.data.say + "…";
  if (e.data.start) setup(e.data.start), fade.style.opacity = 0;
  if (e.data.frame) {
    frame = e.data.frame;
    moving(frame.moving), specks(frame.dust);
    worker.postMessage({ drawn: true });
  }
};
worker.onerror = e => (hud.textContent = "引擎出错: " + e.message);
addEventListener("keydown", e => {
  if ("123".includes(e.key)) worker.postMessage({ pace: e.key });
  else if (e.code === "Space") paused = !paused, worker.postMessage({ pause: paused }), e.preventDefault();
  else if (e.key === "b" || e.key === "B") blur = !blur;
});
tick();
