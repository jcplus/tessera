// What Tessera presents as three.js geometry. It turns lists into buffers and
// nothing else: materials and light are the host's.
//
//   const view = createView(THREE, world, { material: mesh => new THREE.MeshStandardMaterial({ vertexColors: true }) });
//   scene.add(view.group);
//   world.tick(0.05); view.update();   // after a step; or only some of it: view.update({ engines: ["hydro"] })
//   view.blend(rest / 0.05);           // each frame: 0 the step before the last .. 1 the last
//
// `material` gets the entry of the mesh as call("present") tells it: name,
// engine, material (roughness, metal, sheen, specular), double_sided, glows,
// thin: blades whose both sides are lit by the normals as they are, so do not
// turn these round for the back.
// Colours are linear. film and materials are attributes "film" and "surface".
// view.lamps holds LAMP numbers for each lamp that shines, blended like the
// rest: place x y z, colour, the way it faces, half its width and height,
// cast, reach, number of the body that carries it. A PointLight of that colour
// with an intensity of cast and a decay of 2 throws the same light. Then, for a
// beam, the way it points and the half angles, in radians, of its bright middle
// and of the weak light about it, 0 for a lamp that shines all round.

const NEW = 0xffffffff, ROW = 21;  // numbers of a place: x y z yaw, scale, tint, clip, time, film, lean x z, feet, slope x z, pitch, roll
export const LAMP = 19;
const FIXED = { colors: "color", film: "film", materials: "surface" };
const MOVING = { positions: "position", normals: "normal" };
const POSED = { posed: "position", posed_normals: "normal" };

export function createView(THREE, world, { material, jump = 4 } = {}) {
  const group = new THREE.Group(), props = new Map();
  let lit = [];

  function set(geometry, name, values, comps) {
    const old = geometry.getAttribute(name);
    if (old && old.array.length === values.length) old.array.set(values), old.needsUpdate = true;
    else geometry.setAttribute(name, new THREE.BufferAttribute(values.slice(), comps));
    return geometry.getAttribute(name);
  }

  // Remembers a list between its last two states. `source` tells which vertex
  // of the state before each one was, -1 for none; without it they are the same.
  function between(list, attribute, before, source) {
    const to = attribute.array.slice();
    let from = before?.length === to.length ? before : to;
    if (source) {
      from = to.slice();
      source.forEach((s, i) => { if (s >= 0) from.set(before.subarray(s * 3, s * 3 + 3), i * 3); });
    }
    list.push({ attribute, from, to });
    return to;
  }

  function matched(p, told) {
    if (!told.parts.ids) return p.where = null;
    const was = p.where, now = new Map(), ids = world.view(told.name, "ids").values, source = new Int32Array(ids.length).fill(-1);
    ids.forEach((id, i) => { if (id !== NEW) now.set(id, i), source[i] = was?.get(id) ?? -1; });
    p.where = now;
    return was ? source : null;
  }

  function shape(p, told) {
    const fresh = part => told.parts[part] && told.parts[part] !== p.parts[part];
    const read = part => world.view(told.name, part);
    p.moving = [];
    if (fresh("positions") || fresh("normals")) {
      const source = matched(p, told);
      for (const [part, name] of Object.entries(MOVING)) {
        if (!told.parts[part]) continue;
        const { values } = read(part);
        if (part === "positions") for (let i = p.top = 0; i < values.length; i += 3) p.top = Math.max(p.top, values[i + 1]);
        p.last[part] = between(p.moving, set(p.geometry, name, values, 3), p.last[part], source);
      }
      p.geometry.boundingSphere = null;
    }
    for (const [part, name] of Object.entries(FIXED)) if (fresh(part)) set(p.geometry, name, read(part).values, read(part).comps);
    if (fresh("indices")) p.geometry.setIndex(new THREE.BufferAttribute(read("indices").values.slice(), 1));
    if (p.kind === "each" && Object.keys(told.parts).some(part => part !== "instances" && !(part in POSED) && fresh(part))) p.kind = null;
  }

  // Each lamp on a body with where it was; the others hang still.
  function shine() {
    const rows = world.view("", "lamps")?.values.slice() ?? new Float32Array(0), was = new Map(lit.map(l => [l.key, l.to])), nth = {};
    lit = [];
    for (let i = 0; i < rows.length; i += LAMP) {
      const body = rows[i + 13], key = body + ":" + (nth[body] = (nth[body] ?? -1) + 1), to = rows.slice(i, i + 3), from = body ? was.get(key) : null;
      lit.push({ key, to, from: from && Math.hypot(...to.map((v, k) => v - from[k])) <= jump ? from : to });
    }
    return rows;
  }

  // One drawing for a mesh or for all its places; one for each place where joints move.
  function objects(p, told) {
    const single = told.instances === undefined, count = single ? 1 : told.instances, kind = single ? "one" : told.moves ? "each" : "all";
    if (p.kind === kind && (kind === "all" ? p.room >= count : p.objects.length === count)) return;
    remove(p);
    p.kind = kind, p.poses = {}, p.room = Math.max(1, Math.ceil(count * 1.5));
    const own = () => {
      const g = new THREE.BufferGeometry();
      for (const [name, a] of Object.entries(p.geometry.attributes)) g.setAttribute(name, a);
      return g.setIndex(p.geometry.index), g;
    };
    p.objects = kind === "all" ? [new THREE.InstancedMesh(p.geometry, p.material, p.room)]
      : Array.from({ length: count }, () => new THREE.Mesh(kind === "each" ? own() : p.geometry, p.material));
    for (const o of p.objects) {
      o.name = told.name, o.castShadow = told.casts_shadow, o.receiveShadow = !told.glows;
      o.frustumCulled = kind === "one", o.matrixAutoUpdate = false;
      group.add(o);
    }
    if (kind === "all") p.objects[0].instanceColor = new THREE.InstancedBufferAttribute(new Float32Array(p.room * 3), 3);
  }

  function places(p, told) {
    const { values } = world.view(told.name, "instances"), count = told.instances;
    p.was = p.now?.length === values.length ? p.now : values.slice(), p.now = values.slice(), p.settled = false;
    if (p.kind === "all") {
      const all = p.objects[0], tint = all.instanceColor;
      all.count = count;
      for (let i = 0; i < count; ++i) tint.array.set(p.now.subarray(i * ROW + 7, i * ROW + 10), i * 3);
      tint.needsUpdate = true;
      return;
    }
    for (const [part, name] of Object.entries(POSED)) {
      const { values: all } = world.view(told.name, part), each = all.length / count, before = p.poses[part] ?? [];
      const mine = p.objects.map((o, i) => {
        const a = o.geometry.getAttribute(name), shared = a === p.geometry.getAttribute(name), values = all.subarray(i * each, (i + 1) * each);
        if (shared) o.geometry.setAttribute(name, new THREE.BufferAttribute(values.slice(), 3));
        return between(p.moving, shared ? o.geometry.getAttribute(name) : set(o.geometry, name, values, 3), before[i]);
      });
      p.poses[part] = mine;
    }
  }

  // The turn of a place, x y z w: rolled about +Z, pitched nose up, then turned
  // about the upright.
  function turned(yaw, pitch, roll) {
    const cy = Math.cos(yaw / 2), sy = Math.sin(yaw / 2), cx = Math.cos(pitch / 2), sx = -Math.sin(pitch / 2), cz = Math.cos(roll / 2), sz = Math.sin(roll / 2);
    const x = cy * sx, y = sy * cx, z = -sy * sx, w = cy * cx;
    return [cz * x + sz * y, cz * y - sz * x, cz * z + sz * w, cz * w - sz * z];
  }
  // Between two turns the short way round.
  function midway(a, b, share) {
    const cos = a.reduce((sum, v, i) => sum + v * b[i], 0), angle = Math.acos(Math.min(1, Math.abs(cos))), sin = Math.sin(angle);
    const from = sin > 1e-6 ? Math.sin((1 - share) * angle) / sin : 1 - share, to = (sin > 1e-6 ? Math.sin(share * angle) / sin : share) * (cos < 0 ? -1 : 1);
    return a.map((v, i) => v * from + b[i] * to);
  }

  // Where a place puts a mesh: scaled, turned about the upright and set down,
  // its top as far aside as the wind pushes it.
  function stand(p, i, share, out, at) {
    const { was, now } = p, k = i * ROW;
    const far = Math.hypot(now[k] - was[k], now[k + 1] - was[k + 1], now[k + 2] - was[k + 2]) > (p.steady ? 1e-3 : jump);
    const mix = c => far ? now[k + c] : was[k + c] + (now[k + c] - was[k + c]) * share;
    const turn = now[k + 3] - was[k + 3], yaw = far ? now[k + 3] : was[k + 3] + Math.atan2(Math.sin(turn), Math.cos(turn)) * share;
    const c = Math.cos(yaw), s = Math.sin(yaw), x = mix(4), z = mix(6), lean = p.top > 0 ? 1 / p.top : 0;
    const up = now[k + 17], on = now[k + 18];  // it lies on a slope
    if (now[k + 19] || now[k + 20] || was[k + 19] || was[k + 20]) {
      const to = turned(now[k + 3], now[k + 19], now[k + 20]), [a, b, c, w] = far ? to : midway(turned(was[k + 3], was[k + 19], was[k + 20]), to, share), y = mix(5);
      const columns = [[(1 - 2 * (b * b + c * c)) * x, 2 * (a * b + w * c) * x, 2 * (a * c - w * b) * x], [2 * (a * b - w * c) * y, (1 - 2 * (a * a + c * c)) * y, 2 * (b * c + w * a) * y],
        [2 * (a * c + w * b) * z, 2 * (b * c - w * a) * z, (1 - 2 * (a * a + b * b)) * z]];
      columns.forEach(([p, q, r], i) => out.set([p, q + up * p + on * r, r, 0], at + i * 4)), out.set([mix(0), mix(1), mix(2), 1], at + 12);
      return;
    }
    [c * x, up * c * x - on * s * x, -s * x, 0, mix(13) * lean, mix(5), mix(14) * lean, 0, s * z, up * s * z + on * c * z, c * z, 0, mix(0), mix(1), mix(2), 1].forEach((v, e) => { out[at + e] = v; });
  }

  function remove(p) {
    for (const o of p.objects) {
      group.remove(o);
      if (p.kind === "all") o.dispose();
      if (o.geometry !== p.geometry) o.geometry.dispose();
    }
    p.objects = [];
  }
  function drop(name, p) {
    remove(p), p.geometry.dispose(), props.delete(name);
  }

  return {
    group,
    lamps: new Float32Array(0),
    // Takes in the state now, or of what is asked for as in call("present").
    // What did not change is left as it is. Returns what there is.
    update(which = {}) {
      const { meshes } = world.call("present", which), there = new Set(meshes.map(m => m.name));
      for (const [name, p] of [...props]) if (!there.has(name)) drop(name, p);
      for (const told of meshes) {
        let p = props.get(told.name);
        if (!p) props.set(told.name, p = { geometry: new THREE.BufferGeometry(), material: material(told), parts: {}, last: {}, moving: [], objects: [], top: 0, steady: told.steady });
        shape(p, told), objects(p, told);
        if (told.instances === undefined) p.now = null;
        else if (told.parts.instances !== p.parts.instances || told.parts.positions !== p.parts.positions) places(p, told);
        else p.was = p.now;
        p.parts = told.parts;
      }
      this.lamps = shine();
      this.blend(1);
      return meshes;
    },
    // Shows a time between the last two states. What went farther than `jump`
    // metres did not go there but began anew.
    blend(share) {
      lit.forEach(({ from, to }, i) => { for (let k = 0; k < 3; ++k) this.lamps[i * LAMP + k] = from[k] + (to[k] - from[k]) * share; });
      for (const p of props.values()) {
        for (const { attribute, from, to } of p.moving) {
          const { array } = attribute;
          for (let i = 0; i < to.length; ++i) array[i] = from[i] + (to[i] - from[i]) * share;
          attribute.needsUpdate = true;
        }
        if (!p.now || p.settled) continue;
        const count = p.now.length / ROW;
        if (p.kind === "all") {
          const { instanceMatrix } = p.objects[0];
          for (let i = 0; i < count; ++i) stand(p, i, share, instanceMatrix.array, i * 16);
          instanceMatrix.needsUpdate = true;
        } else p.objects.forEach((o, i) => { stand(p, i, share, o.matrix.elements, 0), o.matrixWorldNeedsUpdate = true; });
        p.settled = p.was === p.now;
      }
    },
    dispose() { for (const [name, p] of [...props]) drop(name, p); },
  };
}
