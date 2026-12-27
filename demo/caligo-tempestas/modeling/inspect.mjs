// Weld coincident positions only for connectivity; keep rendering attributes intact.
export function TopologyValidator(g, { boundary = [], reason, posed = false } = {}) {
  const errors = new Set();
  const p      = g.attributes.position;
  const n      = g.attributes.normal;
  const count  = g.index?.count ?? p?.count;
  if (!Number.isInteger(p?.count) || !count || count % 3 || p?.itemSize !== 3 || g.index && g.index.itemSize !== 1)
    return ['invalid triangle buffer'];
  if (!posed && n?.itemSize !== 3) errors.add('missing normals');
  if (g.attributes.uv && g.attributes.uv.itemSize !== 2) errors.add('invalid UV');
  for (const [key, attr] of Object.entries(g.attributes)) {
    if (attr.isInstancedBufferAttribute) continue;
    if (attr.count !== p.count) return ['attribute length: ' + key];
    for (let i = 0; i < attr.count; i++)
      for (let j = 0; j < attr.itemSize; j++)
        if (!Number.isFinite(attr.getComponent(i, j))) return ['nonfinite: ' + key];
  }
  const weld  = new Map();
  const ids   = [];
  const fans  = new Map();
  const edges = new Map();
  const faces = new Set();
  const used  = new Set();
  const point = i => [p.getX(i), p.getY(i), p.getZ(i)];
  for (let i = 0; i < p.count; i++) {
    const key = point(i).join(',');
    if (!weld.has(key)) weld.set(key, i);
    ids.push(weld.get(key));
    if (!posed && n && Math.abs(Math.hypot(n.getX(i), n.getY(i), n.getZ(i)) - 1) > .001)
      errors.add('invalid normal');
  }
  const edgeKey = (a, b) => a < b ? a + ':' + b : b + ':' + a;
  const sub     = (a, b) => a.map((v, i) => v - b[i]);
  const cross   = ([x,y,z], [u,v,w]) => [y*w-z*v, z*u-x*w, x*v-y*u];
  const dot     = (a, b) => a.reduce((sum, x, i) => sum + x*b[i], 0);
  for (let i = 0; i < count; i += 3) {
    const raw = [i, i+1, i+2].map(k => g.index ? g.index.getX(k) : k);
    if (raw.some(k => !Number.isInteger(k) || ids[k] === undefined)) return ['invalid index'];
    raw.forEach(k => used.add(k));
    const tri     = raw.map(k => ids[k]);
    const key     = [...tri].sort((a,b) => a-b).join(':');
    const [a,b,c] = tri.map(point);
    const normal  = cross(sub(b,a), sub(c,a));
    if (!dot(normal, normal)) errors.add('degenerate face');
    if (faces.has(key)) errors.add('duplicate face');
    faces.add(key);
    if (!posed && n && raw.every(k => dot(normal, [n.getX(k), n.getY(k), n.getZ(k)]) <= 0))
      errors.add('opposed normals');
    tri.forEach((u, j) => {
      const v = tri[(j+1)%3];
      const w = tri[(j+2)%3];
      const e = edgeKey(u,v);
      if (!edges.has(e)) edges.set(e, []);
      edges.get(e).push(u);
      if (!fans.has(u)) fans.set(u, []);
      fans.get(u).push([v,w]);
    });
  }
  if (used.size !== p.count) errors.add('unused vertex');
  const allowed = new Set(boundary.map(([a,b]) => edgeKey(ids[a], ids[b])));
  if (boundary.length && !reason?.trim()) errors.add('missing boundary reason');
  const open = new Set();
  for (const [key, starts] of edges) {
    if (starts.length > 2) errors.add('non-manifold edge');
    if (starts.length === 2 && starts[0] === starts[1]) errors.add('winding');
    if (starts.length === 1) {
      open.add(starts[0]);
      if (!allowed.delete(key)) errors.add('unexpected boundary');
    }
  }
  if (allowed.size) errors.add('missing expected boundary');

  // A vertex link must be a single path or cycle, not two shells touching at a point.
  for (const pairs of fans.values()) {
    const links = new Map();
    for (const [a,b] of pairs) {
      if (!links.has(a)) links.set(a, []);
      if (!links.has(b)) links.set(b, []);
      links.get(a).push(b);
      links.get(b).push(a);
    }
    const todo = [pairs[0][0]];
    while (todo.length) {
      const id = todo.pop();
      if (!links.has(id)) continue;
      for (const v of links.get(id)) todo.push(v);
      links.delete(id);
    }
    if (links.size) errors.add('non-manifold vertex');
  }
  // Signed volume per closed component, relative to a local origin.
  for (const start of fans.keys()) {
    const origin = point(start);
    const todo   = [start];
    let closed   = true;
    let volume   = 0;
    while (todo.length) {
      const id = todo.pop();
      if (!fans.has(id)) continue;
      if (open.has(id)) closed = false;
      for (const [a,b] of fans.get(id)) {
        todo.push(a,b);
        volume += dot(sub(point(id),origin), cross(sub(point(a),origin), sub(point(b),origin)));
      }
      fans.delete(id);
    }
    if (closed && volume <= 0) errors.add('inverted or flat shell');
  }
  return [...errors];
}

function checkSkin(mesh) {
  const { skinIndex: ids, skinWeight: weights, position } = mesh.geometry.attributes;
  const bones = mesh.skeleton?.bones;
  if (!bones?.length || ids?.itemSize !== 4 || weights?.itemSize !== 4) return 'missing skin';
  for (let i = 0; i < position.count; i++) {
    let sum = 0;
    for (let j = 0; j < 4; j++) {
      const id = ids.getComponent(i,j);
      const w  = weights.getComponent(i,j);
      if (!Number.isInteger(id) || !bones[id]?.isBone || !(w >= 0)) return 'invalid influence';
      sum += w;
    }
    if (Math.abs(sum - 1) > .0001) return 'weight sum';
  }
}

export function PerformanceBudget(stats, limits) {
  const errors = [];
  for (const key of ['triangles', 'calls', ...('fps' in stats ? ['fps'] : [])]) {
    if (!Number.isFinite(limits[key]) || limits[key] <= 0 || !Number.isFinite(stats[key]) ||
        stats[key] < 0 || (key === 'fps' ? stats[key] < limits[key] : stats[key] > limits[key]))
      errors.push('budget: ' + key);
  }
  return errors;
}

export function ModelInspector(T, root, limits) {
  const stats  = { triangles: 0, calls: 0 };
  const errors = [];
  root.updateWorldMatrix(true, false);
  root.updateMatrixWorld(true);
  root.traverse(mesh => {
    if (!mesh.isMesh) return;
    const g      = mesh.geometry;
    const label  = mesh.name || mesh.uuid;
    const { boundary, reason } = mesh.userData.openEdges ?? {};
    const issues = TopologyValidator(g, { boundary, reason });
    const count  = mesh.isInstancedMesh ? mesh.count : 1;
    if (!Number.isInteger(count) || count < 1 || mesh.isInstancedMesh && count > mesh.instanceMatrix.count)
      issues.push('invalid instance count');
    if (!mesh.matrixWorld.elements.every(Number.isFinite) || !mesh.matrixWorld.determinant())
      issues.push('invalid transform');
    if (!issues.length && mesh.isSkinnedMesh) {
      const error = checkSkin(mesh);
      if (error) issues.push(error);
    }
    if (!issues.length && (mesh.isSkinnedMesh || mesh.morphTargetInfluences?.length)) {
      const posed = new T.BufferGeometry();
      const pos   = g.attributes.position.clone();
      const v     = new T.Vector3();
      for (let i = 0; i < pos.count; i++) {
        mesh.getVertexPosition(i, v);
        pos.setXYZ(i, v.x, v.y, v.z);
      }
      posed.setAttribute('position', pos);
      posed.setIndex(g.index);
      issues.push(...TopologyValidator(posed, { boundary, reason, posed: true }));
    }
    if (mesh.isInstancedMesh) {
      const m = new T.Matrix4();
      for (let i = 0; i < Math.min(count, mesh.instanceMatrix.count); i++) {
        mesh.getMatrixAt(i, m);
        if (!m.elements.every(Number.isFinite) || !(m.determinant() > 0)) {
          issues.push('invalid instance transform: ' + i);
          break;
        }
      }
    }
    const size = g.index?.count ?? g.attributes.position?.count ?? 0;
    stats.triangles += size / 3 * count;
    stats.calls     += Array.isArray(mesh.material) ? g.groups.length : 1;
    const materials = Array.isArray(mesh.material) ? mesh.material : [mesh.material];
    for (const mat of materials) {
      if (!mat?.isMaterial) issues.push('invalid material');
      for (const map of ['map','normalMap','aoMap','metalnessMap','roughnessMap']) {
        const channel = mat?.[map]?.channel;
        if (channel != null && !g.attributes[channel ? 'uv' + channel : 'uv'])
          issues.push('missing UV: ' + map);
      }
    }
    if (Array.isArray(mesh.material) && (!g.groups.length || g.groups.some(x => !mesh.material[x.materialIndex])))
      issues.push('missing material group');
    errors.push(...issues.map(issue => label + ': ' + issue));
  });
  if (!stats.triangles) errors.push('empty model');
  errors.push(...PerformanceBudget(stats, limits));
  return { stats, errors };
}

export function viewCameras(T, root, aspect = 1) {
  root.updateWorldMatrix(true, false);
  root.updateMatrixWorld(true);
  const box    = new T.Box3().setFromObject(root, true);
  const center = box.getCenter(new T.Vector3());
  const radius = box.getSize(new T.Vector3()).length() / 2;
  if (!(radius > 0 && aspect > 0)) throw Error('Invalid view bounds');
  const range = radius * 3.3 / Math.min(1, aspect);
  const views = { front: [0,0,1], side: [1,0,0], back: [0,0,-1], top: [0,1,0], detail: [1,.4,1] };
  return Object.fromEntries(Object.entries(views).map(([name, dir]) => {
    const cam = new T.PerspectiveCamera(40, aspect, radius / 100, range * 3);
    if (name === 'top') cam.up.set(0,0,-1);
    cam.position.fromArray(dir).setLength(name === 'detail' ? range * .55 : range).add(center);
    cam.lookAt(center);
    cam.updateMatrixWorld();
    return [name, cam];
  }));
}

// Call once after each complete frame; renderer.info is owned/reset by the caller.
export function frameMeter(limits, frames = 60) {
  if (!Number.isInteger(frames) || frames < 1) throw Error('Invalid frame count');
  let start;
  let previous;
  let sampled = 0;
  const stats = { triangles: 0, calls: 0, fps: 0 };
  return (render, time) => {
    if (!Number.isFinite(time) || time <= previous || sampled >= frames) throw Error('Invalid sample');
    previous = time;
    if (start === undefined) {
      start = time;
      return;
    }
    stats.triangles = Math.max(stats.triangles, render.triangles);
    stats.calls     = Math.max(stats.calls, render.calls);
    if (++sampled < frames) return;
    stats.fps = 1000 * frames / (time - start);
    return { stats, errors: PerformanceBudget(stats, limits) };
  };
}
