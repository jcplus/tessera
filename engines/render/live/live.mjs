// The live renderer: takes the meshes, lamps, water and textures that the
// engines give and draws them many times a second with WebGL 2. Everything in
// a scene goes through the same steps: sheets of colour, slope and matter,
// shadow maps, light by one set of laws, mirrors, air, clear things, and what
// a film camera does to it.
import { Pace } from "./pace.mjs";
import * as M from "./math.mjs";
import * as D from "./draw.mjs";
import * as P from "./post.mjs";
import { QUAD } from "./laws.mjs";
import { Silk, Acid } from "./grime.mjs";
import { SIZES, STEP } from "./sheets.mjs";
import { HEAVEN, MOTE_V, MOTE_F, PEEK, styleOf } from "./styles.mjs";
import { Snow } from "./snow.mjs";
import { waterTransfer } from "./water-model.mjs";

const FRAME = 624, THING = 64, MOST = 1024, LAMPS = 24, MAP = 2048, FOLK = 32, CARD = 20;
const PLACES = { positions: [0, 3], normals: [1, 3], colors: [2, 3], materials: [3, 4], positions1: [4, 3], normals1: [5, 3], tangents: [6, 3], film: [7, 1], charge: [8, 2] };
export const KIND = { solid: 0, hair: 1, soft: 2, ground: 3, drawn: 4 };
const groomed = t => t.kind === "hair" || t.kind === "drawn";

export class Live {
  constructor(canvas) {
    const gl = this.gl = canvas.getContext("webgl2", { antialias: false, alpha: false, depth: false, stencil: false, powerPreference: "high-performance" });
    if (!gl) throw new Error("需要 WebGL 2");
    if (!gl.getExtension("EXT_color_buffer_float")) throw new Error("需要浮点画布");
    gl.getExtension("OES_texture_float_linear"), this.fine = gl.getExtension("EXT_texture_filter_anisotropic");
    this.canvas = canvas, this.things = [], this.sheets = new Map(), this.frames = 0, this.programs = new Map(), this.scale = 1, this.most = { lamps: LAMPS, lens: 48 };
    this.frameData = new Float32Array(FRAME), this.frameBuffer = gl.createBuffer(), gl.bindBuffer(gl.UNIFORM_BUFFER, this.frameBuffer), gl.bufferData(gl.UNIFORM_BUFFER, FRAME * 4, gl.DYNAMIC_DRAW), gl.bindBufferBase(gl.UNIFORM_BUFFER, 0, this.frameBuffer);
    this.thingData = new Float32Array(THING * MOST), this.thingBuffer = gl.createBuffer(), gl.bindBuffer(gl.UNIFORM_BUFFER, this.thingBuffer), gl.bufferData(gl.UNIFORM_BUFFER, this.thingData.byteLength, gl.DYNAMIC_DRAW);
    this.none = gl.createVertexArray(); const ask = gl.createSampler();
    for (const [k, v] of [[gl.TEXTURE_MIN_FILTER, gl.LINEAR], [gl.TEXTURE_MAG_FILTER, gl.LINEAR], [gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE], [gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE], [gl.TEXTURE_COMPARE_MODE, gl.COMPARE_REF_TO_TEXTURE], [gl.TEXTURE_COMPARE_FUNC, gl.LEQUAL]]) gl.samplerParameteri(ask, k, v); gl.bindSampler(15, ask);
    gl.vertexAttrib4f(1, 0, 1, 0, 0), gl.vertexAttrib4f(2, 1, 1, 1, 1), gl.vertexAttrib4f(3, 0.8, 0, 0, 0.5), gl.vertexAttrib4f(6, 0, 1, 0, 0), gl.vertexAttrib4f(7, 0, 0, 0, 0), gl.vertexAttrib4f(8, 0, 0, 0, 0);
    this.lampTable = this.layers(1, 1, gl.R32F, true), this.tabled = 0, this.maps(4);
    this.figures = [], this.folkData = new ArrayBuffer(FOLK * 32 + 112), this.folkBuffer = gl.createBuffer(), gl.bindBuffer(gl.UNIFORM_BUFFER, this.folkBuffer), gl.bufferData(gl.UNIFORM_BUFFER, this.folkData.byteLength, gl.DYNAMIC_DRAW), gl.bindBufferBase(gl.UNIFORM_BUFFER, 2, this.folkBuffer);
    this.keyShade = [M.same(), M.same(), M.same()], this.lampShade = Array.from({ length: 4 }, M.same), this.wide = [7, 42, 300];
    const cube = (n, levels) => { const t = gl.createTexture(); gl.bindTexture(gl.TEXTURE_CUBE_MAP, t), gl.texStorage2D(gl.TEXTURE_CUBE_MAP, levels, gl.RGBA16F, n, n); for (const [k, v] of [[gl.TEXTURE_MIN_FILTER, levels > 1 ? gl.LINEAR_MIPMAP_LINEAR : gl.LINEAR], [gl.TEXTURE_MAG_FILTER, gl.LINEAR]]) gl.texParameteri(gl.TEXTURE_CUBE_MAP, k, v); t.kind = gl.TEXTURE_CUBE_MAP, t.size = n; return t; };
    this.roundRaw = cube(128, 8), this.round = [cube(128, 6), cube(128, 6)], this.soft = [cube(16, 1), cube(16, 1)], this.roundStep = 0, this.roundOf = 0, this.roundDepth = this.sheet(128, 128, gl.DEPTH_COMPONENT24);
    this.vis = [this.sheet(1, 1, gl.RGBA8, { deep: 1 }), this.sheet(1, 1, gl.RGBA8, { deep: 1 })], this.room = [[0, 0, 0], [1, 1, 1]];
    this.meters = [0, 1].map(() => this.target([this.sheet(1, 1, gl.R32F)])), this.lastEye = null;
    this.look = { bloom: 0.045, corner: 1, grain: 0.022, exposure: [0.215, 0.25, 22], shutter: 0.35, lens: [4, 0, 9], tilt: [0.5, 0.1, 0.5, 0] };
    this.still = this.ground = this.ripple = this.sheet(1, 1, gl.RGBA8), this.water = null, this.drops = null, this.marked = this.sheet(1, 1, gl.RG32F), this.markAt = [0, 0, 0, 0], this.strung = new Map(), this.silk = new Silk(this), this.acid = new Acid(this);
    this.gleam = this.still, this.gathers = 0, this.veils = null, this.peek = this.target([this.sheet(1, 1, gl.R16F)]), this.snow = new Snow(this), this.styleBuffer = gl.createBuffer(), this.style = {};
  }
  // Optional trained underwater light transfer; the water geometry and rays are unchanged.
  coastalWater(layers = null, { modelDepthScale = 1 } = {}) {
    if (layers === null) { this.coastalOptics = null; this.fresh = 1; return; }
    if (!Number.isFinite(modelDepthScale) || modelDepthScale <= 0 || modelDepthScale > 32)
      throw new RangeError("Model depth scale must be in (0,32].");
    const fragment = waterTransfer(D.POOL_F, layers);
    const name = "pool-coastal-" + (this.coastalRevision ?? 0), program = this.program(name, D.POOL_V, fragment);
    const last = this.coastalProgram;
    if (last) { this.gl.deleteProgram(last.program.id); this.programs.delete(last.name); }
    this.coastalRevision = (this.coastalRevision ?? 0) + 1;
    this.coastalOptics = this.coastalProgram = { name, program, modelDepthScale };
    this.fresh = 1;
  }
  // How the picture looks besides true to life: any of the numbers of PLAIN in styles.mjs, or one of its LOOKS.
  get style() { return this.styled.values; }
  set style(given) { const gl = this.gl; this.styled = styleOf(given), gl.bindBuffer(gl.UNIFORM_BUFFER, this.styleBuffer), gl.bufferData(gl.UNIFORM_BUFFER, this.styled.data, gl.DYNAMIC_DRAW), gl.bindBufferBase(gl.UNIFORM_BUFFER, 3, this.styleBuffer); }
  // ------------------------------------------------ parts
  // Shadow maps: three of the great light, one of four lamps, and once there are figures one of their outlines.
  maps(count) {
    const gl = this.gl; if (this.keyMap) { gl.deleteTexture(this.keyMap); for (const t of [...this.keyTo, this.lampTo]) gl.deleteFramebuffer(t.id); }
    this.keyMap = this.layers(MAP, count, gl.DEPTH_COMPONENT32F, true), this.keyTo = [0, 1, 2].map(k => this.target([], [this.keyMap, k])), this.lampTo = this.target([], [this.keyMap, 3]), this.folkTo = count > 4 ? this.target([], [this.keyMap, 4]) : null, this.anew = true, this.four = null;
  }
  program(name, vertex, fragment) {
    let p = this.programs.get(name);
    if (p) return p;
    const gl = this.gl, make = (type, source) => { const s = gl.createShader(type); gl.shaderSource(s, source), gl.compileShader(s); if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(name + ": " + gl.getShaderInfoLog(s)); return s; };
    const id = gl.createProgram(); gl.attachShader(id, make(gl.VERTEX_SHADER, vertex)), gl.attachShader(id, make(gl.FRAGMENT_SHADER, fragment)), gl.linkProgram(id);
    if (!gl.getProgramParameter(id, gl.LINK_STATUS)) throw new Error(name + ": " + gl.getProgramInfoLog(id));
    p = { id, at: new Map(), units: 0 }, gl.useProgram(id);
    for (const [block, k] of [["Frame", 0], ["Thing", 1], ["Folk", 2], ["Style", 3]]) { const i = gl.getUniformBlockIndex(id, block); if (i !== gl.INVALID_INDEX) gl.uniformBlockBinding(id, i, k); }
    // The last unit is kept for shadow maps that are asked, not read.
    for (let i = gl.getProgramParameter(id, gl.ACTIVE_UNIFORMS) - 1; i >= 0; --i) { const u = gl.getActiveUniform(id, i), at = gl.getUniformLocation(id, u.name); if (at) { const o = { at, type: u.type }; if ([gl.SAMPLER_2D, gl.SAMPLER_3D, gl.SAMPLER_CUBE, gl.SAMPLER_2D_ARRAY].includes(u.type)) o.unit = p.units++, gl.uniform1i(at, o.unit); else if (u.type === gl.SAMPLER_2D_ARRAY_SHADOW) o.unit = 15, gl.uniform1i(at, 15); p.at.set(u.name, o); } }
    if (p.units > 15) throw new Error(name + ": too many textures");
    this.programs.set(name, p);
    return p;
  }
  use(p, values = {}) {
    const gl = this.gl; gl.useProgram(p.id);
    for (const [name, v] of Object.entries(values)) {
      const u = p.at.get(name); if (!u) continue;
      if (u.unit !== undefined) gl.activeTexture(gl.TEXTURE0 + u.unit), gl.bindTexture(v.kind, v);
      else if (u.type === gl.FLOAT) gl.uniform1f(u.at, v); else if (u.type === gl.FLOAT_VEC2) gl.uniform2fv(u.at, v); else if (u.type === gl.FLOAT_VEC3) gl.uniform3fv(u.at, v); else if (u.type === gl.FLOAT_VEC4) gl.uniform4fv(u.at, v); else gl.uniformMatrix4fv(u.at, false, v);
    }
  }
  sheet(w, h, format, { deep = 0, levels = 1, smooth = true, wrap = false } = {}) {
    const gl = this.gl, t = gl.createTexture(), kind = deep ? gl.TEXTURE_3D : gl.TEXTURE_2D, depth = [gl.DEPTH_COMPONENT32F, gl.DEPTH_COMPONENT24].includes(format);
    gl.bindTexture(kind, t), deep ? gl.texStorage3D(kind, levels, format, w, h, deep) : gl.texStorage2D(kind, levels, format, w, h);
    const near = depth || !smooth;
    for (const [k, v] of [[gl.TEXTURE_MIN_FILTER, near ? gl.NEAREST : levels > 1 ? gl.LINEAR_MIPMAP_LINEAR : gl.LINEAR], [gl.TEXTURE_MAG_FILTER, near ? gl.NEAREST : gl.LINEAR], [gl.TEXTURE_WRAP_S, wrap ? gl.REPEAT : gl.CLAMP_TO_EDGE], [gl.TEXTURE_WRAP_T, wrap ? gl.REPEAT : gl.CLAMP_TO_EDGE], [gl.TEXTURE_WRAP_R, gl.CLAMP_TO_EDGE]]) if (k !== gl.TEXTURE_WRAP_R || deep) gl.texParameteri(kind, k, v);
    return Object.assign(t, { kind, w, h, format });
  }
  layers(n, count, format, depth = false, levels = 1) {
    const gl = this.gl, t = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D_ARRAY, t), gl.texStorage3D(gl.TEXTURE_2D_ARRAY, levels, format, n, n, count);
    for (const [k, v] of [[gl.TEXTURE_MIN_FILTER, depth ? gl.NEAREST : gl.LINEAR_MIPMAP_LINEAR], [gl.TEXTURE_MAG_FILTER, depth ? gl.NEAREST : gl.LINEAR], [gl.TEXTURE_WRAP_S, depth ? gl.CLAMP_TO_EDGE : gl.REPEAT], [gl.TEXTURE_WRAP_T, depth ? gl.CLAMP_TO_EDGE : gl.REPEAT]]) gl.texParameteri(gl.TEXTURE_2D_ARRAY, k, v);
    if (this.fine && !depth) gl.texParameterf(gl.TEXTURE_2D_ARRAY, this.fine.TEXTURE_MAX_ANISOTROPY_EXT, 8);
    return Object.assign(t, { kind: gl.TEXTURE_2D_ARRAY, w: n, h: n });
  }
  target(colors, depth = null) {
    const gl = this.gl, id = gl.createFramebuffer(), to = { id, colors, w: 0, h: 0 }; gl.bindFramebuffer(gl.FRAMEBUFFER, id);
    colors.forEach((t, i) => { gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0 + i, gl.TEXTURE_2D, t, 0), to.w = t.w, to.h = t.h; });
    if (Array.isArray(depth)) gl.framebufferTextureLayer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, depth[0], 0, depth[1]), to.w = depth[0].w, to.h = depth[0].h;
    else if (depth) gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, depth, 0), to.w = depth.w, to.h = depth.h;
    gl.drawBuffers(colors.length ? colors.map((_, i) => gl.COLOR_ATTACHMENT0 + i) : [gl.NONE]); if (!colors.length) gl.readBuffer(gl.NONE);
    return to;
  }
  into(to) { const gl = this.gl; gl.bindFramebuffer(gl.FRAMEBUFFER, to?.id ?? null), gl.viewport(0, 0, to?.w ?? this.canvas.width, to?.h ?? this.canvas.height); }
  pass(name, source, to, values) { const gl = this.gl; this.into(to), gl.disable(gl.DEPTH_TEST), gl.disable(gl.CULL_FACE), this.use(this.program(name, QUAD, source), values), gl.bindVertexArray(this.none), gl.drawArrays(gl.TRIANGLES, 0, 3); }

  // Textures of the engine as sheetsOf() packs them: {name: {size, span, relief, a, b}}.
  textures(all) {
    const gl = this.gl, names = Object.keys(all), n = all[names[0]].size, levels = Math.log2(n) + 1;
    this.sheetA = this.layers(n, names.length, gl.RGBA8, false, levels), this.sheetB = this.layers(n, names.length, gl.RGBA8, false, levels);
    this.wearA = this.wearB = this.layers(1, 1, gl.RGBA8), this.wearAt = [0, 0, 0, 0];
    names.forEach((name, k) => {
      const { a, b, span, relief } = all[name];
      for (const [t, d] of [[this.sheetA, a], [this.sheetB, b]]) gl.bindTexture(t.kind, t), gl.texSubImage3D(t.kind, 0, 0, 0, k, n, n, 1, gl.RGBA, gl.UNSIGNED_BYTE, d);
      this.sheets.set(name, { layer: k, span, relief });
    });
    for (const t of [this.sheetA, this.sheetB]) gl.bindTexture(t.kind, t), gl.generateMipmap(t.kind);
  }
  // The wear of surfaces as wearOf() packs it: {name of the texture: {cells, size, a, b, under}}, all of as many cells.
  worn(all) {
    const gl = this.gl, names = Object.keys(all), n = all[names[0]].cells, levels = Math.log2(n) + 1;
    this.wearA = this.layers(n, names.length, gl.RGBA8, false, levels), this.wearB = this.layers(n, names.length, gl.RGBA8, false, levels), this.wearAt = [0, 0, 0, 0];
    names.forEach((name, k) => {
      const { a, b, size, under } = all[name], s = this.sheets.get(name);
      for (const [t, d] of [[this.wearA, a], [this.wearB, b]]) gl.bindTexture(t.kind, t), gl.texSubImage3D(t.kind, 0, 0, 0, k, n, n, 1, gl.RGBA, gl.UNSIGNED_BYTE, d);
      this.wearAt[k] = 1 / size, s.worn = k, s.under = this.sheets.get(under).layer;
    });
    for (const t of [this.wearA, this.wearB]) gl.bindTexture(t.kind, t), gl.generateMipmap(t.kind);
  }
  mesh(parts) {
    const gl = this.gl, g = { vao: gl.createVertexArray(), buffers: {}, count: 0, middle: [0, 0, 0], reach: 0 };
    for (const name in PLACES) if (parts[name]?.length) this.put(g, name, parts[name]);
    if (parts.indices) this.put(g, "indices", parts.indices);
    g.unit = parts.unit ?? 1, g.pieces = parts.pieces ?? null; if (g.pieces) g.count = g.pieces.count;  // as piecesOf() and coarserOf() give them
    return this.measure(g, parts.positions), g;
  }
  measure(g, p) { const lo = [1e9, 1e9, 1e9], hi = [-1e9, -1e9, -1e9]; const small = p instanceof Int16Array, each = small ? 4 : 3, by = small ? g.unit / 32767 : 1; for (let i = 0; i < p.length; i += each) for (let k = 0; k < 3; ++k) { const v = p[i + k]; if (v < lo[k]) lo[k] = v; if (v > hi[k]) hi[k] = v; } g.middle = lo.map((v, k) => (v + hi[k]) / 2 * by), g.reach = Math.hypot(...lo.map((v, k) => (hi[k] - v) / 2)) * by; }
  // How the numbers of a buffer lie: plain, or packed as packedPlaces() and packedWays() do.
  point(name, b) { const gl = this.gl, [at, comps] = PLACES[name]; b.packed === 2 ? gl.vertexAttribPointer(at, 3, gl.SHORT, true, 8, 0) : b.packed === 1 ? gl.vertexAttribPointer(at, 4, gl.INT_2_10_10_10_REV, true, 0, 0) : gl.vertexAttribPointer(at, comps, gl.FLOAT, false, 0, 0); }
  put(g, name, values) {
    const gl = this.gl, index = name === "indices", kind = index ? gl.ELEMENT_ARRAY_BUFFER : gl.ARRAY_BUFFER; let b = g.buffers[name];
    gl.bindVertexArray(g.vao);
    if (!b) { b = g.buffers[name] = { id: gl.createBuffer(), size: 0, packed: values instanceof Int16Array ? 2 : values instanceof Int32Array ? 1 : 0 }, gl.bindBuffer(kind, b.id); if (!index) gl.enableVertexAttribArray(PLACES[name][0]), this.point(name, b); }
    else gl.bindBuffer(kind, b.id);
    if (values.byteLength > b.size) gl.bufferData(kind, values, gl.DYNAMIC_DRAW), b.size = values.byteLength; else gl.bufferSubData(kind, 0, values);
    if (index) g.count = values.length;
    gl.bindVertexArray(null);
  }
  // The next state of a body that is bent: the last one is kept, so that how it moved is known.
  shift(g, name, values) { const other = name + "1", a = g.buffers[name], b = g.buffers[other], gl = this.gl; if (!b || b.size !== a.size) return this.put(g, other, values);
    [g.buffers[name], g.buffers[other]] = [b, a], this.put(g, other, values), gl.bindVertexArray(g.vao);
    for (const n of [name, other]) gl.bindBuffer(gl.ARRAY_BUFFER, g.buffers[n].id), this.point(n, g.buffers[n]); gl.bindVertexArray(null); }
  // A thing takes its next state: bent on if it is of the same make, else made anew.
  next(t, parts) {
    if (t.snow) ++this.snow.stamp;
    const g = t.geom, same = g.buffers.positions?.size === parts.positions.byteLength && !parts.indices;
    if (!same && !parts.indices) return;
    if (same && parts.colors)
      this.put(g, "colors", parts.colors);
    if (same) { this.shift(g, "positions", parts.positions), parts.normals && this.shift(g, "normals", parts.normals), parts.tangents && this.put(g, "tangents", parts.tangents), parts.film && this.put(g, "film", parts.film);
      // Of colours and film only a run of places from the first one that is other than before.
      for (const { first, ...some } of parts.some ?? []) for (const [name, v] of Object.entries(some)) this.gl.bindBuffer(this.gl.ARRAY_BUFFER, g.buffers[name].id), this.gl.bufferSubData(this.gl.ARRAY_BUFFER, first * PLACES[name][1] * 4, v); }
    else { const now = this.mesh({ ...parts, positions1: parts.positions, normals1: parts.normals }); this.drop(g), t.geom = now; }
    t.between = t.was = 0;
  }
  drop(g) { for (const b of Object.values(g.buffers)) this.gl.deleteBuffer(b.id); this.gl.deleteVertexArray(g.vao); }
  add(o) {
    const s = o.sheet ? this.sheets.get(o.sheet) : null, top = o.top ? this.sheets.get(o.top) : null;
    const t = { kind: "solid", color: [1, 1, 1], glow: 0, rough: -1, metal: -1, fine: 1, slope: 1, flat: false, casts: true, clear: null, two: false, hidden: false, between: 0, was: 0, ...o, layer: s ? s.layer : -1, span: o.span ?? s?.span ?? 1, over: top ? top.layer : -1, worn: [s?.worn ?? -1, s?.under ?? -1, top?.worn ?? -1, top?.under ?? -1], model: M.same(), last: null };
    if (this.things.length >= MOST) throw new Error("太多物件");
    this.things.push(t); if (t.snow) ++this.snow.stamp;
    return t;
  }
  remove(t) { this.things.splice(this.things.indexOf(t), 1); if (t.snow) ++this.snow.stamp; }
  stand(t, p, q) { M.stand(t.model, p, q); if (t.snow) ++this.snow.stamp; }

  // Figures made of points. A cast holds their pictures, all cells of one size in
  // rows: pixels and relief as bytes, four to a point (reliefOf() works out the
  // latter), `dot` metres to a point, `foot` rows of points below the soles,
  // `deep` how far the highest relief stands out. live.figures lists who is
  // there: { cast, cell, at, flip, color, glow, casts, hidden, girth, owner }.
  // The 32 nearest to what is looked at throw shadows, from every light.
  cast({ pixels, relief, w, h, cell, dot, foot = 0, deep = 0.2 }) {
    const gl = this.gl, sheet = v => { const t = this.sheet(w, h, gl.RGBA8); gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, w, h, gl.RGBA, gl.UNSIGNED_BYTE, v); return t; };
    if (pixels.length !== w * h * 4 || relief.length !== w * h * 4) throw new Error("cast: the pictures do not fit their size");
    if (!this.folkTo) this.maps(5);
    return { points: sheet(pixels), relief: sheet(relief), cell, dot, foot, deep, across: Math.floor(w / cell[0]), count: Math.floor(w / cell[0]) * Math.floor(h / cell[1]) };
  }
  muster(to, lamps) {
    const gl = this.gl, all = this.figures.filter(f => !f.hidden), f32 = new Float32Array(this.folkData), u32 = new Uint32Array(this.folkData), masks = FOLK * 8; u32.fill(0), this.troops = [];
    for (const f of this.figures) if (f.hidden) f.was = null;
    if (!all.length && !this.mustered) return; this.mustered = all.length;
    const casting = all.filter(f => f.casts !== false).sort((a, b) => M.len(M.sub(a.at, to)) - M.len(M.sub(b.at, to))).slice(0, FOLK), which = new Map(casting.map((f, i) => [f, i]));
    casting.forEach((f, i) => {
      const c = f.cast, tall = c.cell[1] * c.dot, body = tall - c.foot * c.dot; f32.set([...f.at, c.cell[0] * c.dot / 2], i * 4), f32.set([tall, c.foot * c.dot, f.girth ?? body * 0.13, 0], FOLK * 4 + i * 4);
      u32[masks + 24] |= 1 << i; lamps.forEach((l, k) => { if (!(f.owner !== undefined && f.owner === l.id) && M.len(M.sub(l.at, f.at)) < l.reach + tall) u32[masks + k] |= 1 << i; });
    });
    u32[masks + 25] = casting.length, gl.bindBuffer(gl.UNIFORM_BUFFER, this.folkBuffer), gl.bufferSubData(gl.UNIFORM_BUFFER, 0, f32);
    if (!all.length) return;
    const d = new Float32Array(all.length * CARD), casts = [...new Set(all.map(f => f.cast))]; let n = 0;
    for (const c of casts) {
      const first = n;
      for (const f of all) if (f.cast === c) {
        const k = f.cell ?? 0; if (!(k >= 0 && k < c.count)) throw new Error("figures: no cell " + k);
        d.set([...f.at, which.get(f) ?? FOLK, ...(f.was ?? f.at), f.glow ?? 0, k % c.across * c.cell[0], Math.floor(k / c.across) * c.cell[1], f.flip ? -c.cell[0] : c.cell[0], c.cell[1], c.cell[0] * c.dot / 2, c.cell[1] * c.dot, c.foot * c.dot, c.deep, ...(f.color ?? [1, 1, 1]), 0], n++ * CARD), f.was = [...f.at];
      }
      this.troops.push({ cast: c, first, count: n - first });
    }
    if (!this.cards) { this.cards = { vao: gl.createVertexArray(), id: gl.createBuffer() }, gl.bindVertexArray(this.cards.vao); for (let i = 0; i < 5; ++i) gl.enableVertexAttribArray(i), gl.vertexAttribDivisor(i, 1); }
    gl.bindVertexArray(null), gl.bindBuffer(gl.ARRAY_BUFFER, this.cards.id), gl.bufferData(gl.ARRAY_BUFFER, d, gl.DYNAMIC_DRAW);
    this.into(this.folkTo), gl.enable(gl.DEPTH_TEST), gl.depthMask(true), gl.depthFunc(gl.LEQUAL), gl.clear(gl.DEPTH_BUFFER_BIT), this.march("outline", D.OUTLINE_V, D.OUTLINE_F);
  }
  march(name, vertex, fragment, values = {}) {
    const gl = this.gl; if (!this.troops.length) return; const p = this.program(name, vertex, fragment); gl.disable(gl.CULL_FACE);
    for (const { cast, first, count } of this.troops) { this.use(p, { ...values, points: cast.points, relief_: cast.relief }), gl.bindVertexArray(this.cards.vao), gl.bindBuffer(gl.ARRAY_BUFFER, this.cards.id); for (let i = 0; i < 5; ++i) gl.vertexAttribPointer(i, 4, gl.FLOAT, false, CARD * 4, (first * CARD + i * 4) * 4); gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, 4, count); }
    gl.bindVertexArray(null);
  }

  // Heights of standing water and of the ground under it on the grid, and a finer window of waves.
  pools(n, still, ground, grid = null) {
    if (grid) {
      const [x, z, cell] = grid;
      if (![x, z, cell].every(Number.isFinite) || cell <= 0) throw new RangeError("Pool grid must have a finite origin and positive cell size.");
    }
    const gl = this.gl;
    if (!this.water) this.still = this.sheet(n, n, gl.RGBA32F), this.ground = this.sheet(n, n, gl.R32F), this.water = { n, window: [0, 0, 0, 0] }, this.patch = this.grid(220), this.levels = new Float32Array(n * n * 4);
    // What it was and what it is to be: the picture goes from one to the other, so that no rim jumps.
    const s = this.levels, t = this.calm(); this.stillAt = performance.now(); this.water.grid = grid;
    for (let i = 0; i < n * n; ++i) { const k = i * 4, known = still[i] > -1e5 ? 1 : 0; s[k] += (s[k + 2] - s[k]) * t, s[k + 1] += (s[k + 3] - s[k + 1]) * t, s[k + 2] = known * still[i], s[k + 3] = known; if (!this.settled) s[k] = s[k + 2], s[k + 1] = s[k + 3]; }
    this.settled = true, gl.bindTexture(gl.TEXTURE_2D, this.still), gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, n, n, gl.RGBA, gl.FLOAT, s);
    if (ground) gl.bindTexture(gl.TEXTURE_2D, this.ground), gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, n, n, gl.RED, gl.FLOAT, ground);
  }
  calm() { return Math.min(1, (performance.now() - (this.stillAt ?? 0)) / 900); }
  // gleam: of each cell the light its waves gather on the bed and the foam on it, as hydro.gleam gives them.
  waves([x, z, cell, n], values, gleam = null) {
    const gl = this.gl; if (this.ripple.w !== n) this.ripple = this.sheet(n, n, gl.RG32F);
    gl.bindTexture(gl.TEXTURE_2D, this.ripple), gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, n, n, gl.RG, gl.FLOAT, values), this.water.window = [x, z, cell, n]; this.gathers = gleam ? 1 : 0; if (!gleam) return;
    if (this.gleam.w !== n) this.gleam = this.sheet(n, n, gl.RG16F); gl.bindTexture(gl.TEXTURE_2D, this.gleam), gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, n, n, gl.RG, gl.FLOAT, gleam);
  }
  grid(n) {
    const p = new Float32Array((n + 1) ** 2 * 2), q = []; for (let j = 0; j <= n; ++j) for (let i = 0; i <= n; ++i) { const k = j * (n + 1) + i; p[k * 2] = i / n, p[k * 2 + 1] = j / n; if (i < n && j < n) q.push(k, k + n + 1, k + 1, k + 1, k + n + 1, k + n + 2); }
    const gl = this.gl, vao = gl.createVertexArray(); gl.bindVertexArray(vao); gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer()), gl.bufferData(gl.ARRAY_BUFFER, p, gl.STATIC_DRAW), gl.enableVertexAttribArray(0), gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0), gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, gl.createBuffer()), gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, new Uint32Array(q), gl.STATIC_DRAW), gl.bindVertexArray(null);
    return { vao, count: q.length };
  }
  // Slime on the ground and where dust is swept off, as grime.window and grime.marks give them.
  // boxes: [first cell along x, along z, how many, how many, their values], as grime.marked lists them.
  // Each cell of the ground keeps its place in the texture, which goes round, while the window moves on.
  // What comes late, of a window that has moved on since, is not to move it back (`late`).
  marks([x, z, cell, n, dust], boxes, late = false) {
    const gl = this.gl, x0 = Math.round(x / cell), z0 = Math.round(z / cell), round = v => (v % n + n) % n; if (this.marked.w !== n) this.marked = this.sheet(n, n, gl.RG32F, { wrap: true });
    gl.bindTexture(gl.TEXTURE_2D, this.marked), gl.pixelStorei(gl.UNPACK_ALIGNMENT, 4);
    for (const [i, j, wide, deep, values] of boxes) {
      gl.pixelStorei(gl.UNPACK_ROW_LENGTH, wide);
      const u = round(x0 + i), v = round(z0 + j), a = Math.min(wide, n - u), b = Math.min(deep, n - v);
      for (const [s, t, w, h, si, tj] of [[u, v, a, b, 0, 0], [0, v, wide - a, b, a, 0], [u, 0, a, deep - b, 0, b], [0, 0, wide - a, deep - b, a, b]]) if (w > 0 && h > 0) gl.pixelStorei(gl.UNPACK_SKIP_PIXELS, si), gl.pixelStorei(gl.UNPACK_SKIP_ROWS, tj), gl.texSubImage2D(gl.TEXTURE_2D, 0, s, t, w, h, gl.RG, gl.FLOAT, values);
    }
    for (const k of [gl.UNPACK_ROW_LENGTH, gl.UNPACK_SKIP_PIXELS, gl.UNPACK_SKIP_ROWS]) gl.pixelStorei(k, 0);
    if (!late) this.markAt = [x, z, 1 / (cell * n), dust];
  }
  // Threads as the engine lays them, nine numbers for each piece; they go from
  // the last state to the next one by `share`. Of a new make they start there.
  threads(name, values, fresh = false) {
    const gl = this.gl; let t = this.strung.get(name);
    if (!t) { t = { vaos: [gl.createVertexArray(), gl.createVertexArray()], ids: [gl.createBuffer(), gl.createBuffer()], on: 0, size: 0, count: 0, share: 1 }, this.strung.set(name, t);
      t.vaos.forEach((v, k) => { gl.bindVertexArray(v); [t.ids[1 - k], t.ids[k]].forEach((id, j) => { gl.bindBuffer(gl.ARRAY_BUFFER, id); [[0, 4, 0], [1, 4, 16], [2, 1, 32]].forEach(([at, c, off]) => { if (j && at === 2) return; gl.enableVertexAttribArray(at + j * 3), gl.vertexAttribPointer(at + j * 3, c, gl.FLOAT, false, 36, off), gl.vertexAttribDivisor(at + j * 3, 1); }); }); }), gl.bindVertexArray(null); }
    const other = fresh || values.byteLength !== t.size; t.on = 1 - t.on, t.size = values.byteLength, t.count = values.length / 9, t.share = 0;
    for (const id of other ? t.ids : [t.ids[t.on]]) gl.bindBuffer(gl.ARRAY_BUFFER, id), gl.bufferData(gl.ARRAY_BUFFER, values, gl.DYNAMIC_DRAW);
    return t;
  }
  // Sheets of water in the air, as hydro.film gives them: seven numbers to a point, 17 rows of 192 to a sheet.
  sheetsInAir(values) {
    const gl = this.gl, each = 17 * 192, n = values.length / 7 / each; if (!Number.isInteger(n) || n > 6) throw new Error("sheetsInAir: not whole sheets");
    if (!this.veils) {
      const q = []; for (let s = 0; s < 6; ++s) for (let j = 0; j < 16; ++j) for (let i = 0; i < 192; ++i) { const a = (s * 17 + j) * 192 + i, b = (s * 17 + j) * 192 + (i + 1) % 192; q.push(a, b, a + 192, a + 192, b, b + 192); }
      const v = this.veils = { vao: gl.createVertexArray(), id: gl.createBuffer(), count: 0 }; gl.bindVertexArray(v.vao), gl.bindBuffer(gl.ARRAY_BUFFER, v.id), [[0, 3, 0], [1, 3, 12], [2, 1, 24]].forEach(([at, c, off]) => (gl.enableVertexAttribArray(at), gl.vertexAttribPointer(at, c, gl.FLOAT, false, 28, off))), gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, gl.createBuffer()), gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, new Uint32Array(q), gl.STATIC_DRAW), gl.bindVertexArray(null);
    }
    if (n) gl.bindBuffer(gl.ARRAY_BUFFER, this.veils.id), gl.bufferData(gl.ARRAY_BUFFER, values, gl.DYNAMIC_DRAW); this.veils.count = n * 16 * 192 * 6;
  }
  spray(values, ago = 0) {
    const gl = this.gl;
    if (!this.drops) { this.drops = { vao: gl.createVertexArray(), id: gl.createBuffer() }, gl.bindVertexArray(this.drops.vao), gl.bindBuffer(gl.ARRAY_BUFFER, this.drops.id); [[0, 3, 0], [1, 3, 12], [2, 1, 24]].forEach(([at, c, off]) => (gl.enableVertexAttribArray(at), gl.vertexAttribPointer(at, c, gl.FLOAT, false, 28, off), gl.vertexAttribDivisor(at, 1))), gl.bindVertexArray(null); }
    if (values) gl.bindBuffer(gl.ARRAY_BUFFER, this.drops.id), gl.bufferData(gl.ARRAY_BUFFER, values, gl.DYNAMIC_DRAW), this.drops.count = values.length / 7;
    this.drops.ago = ago;
  }

  // ------------------------------------------------ sizes
  size(w, h) {
    const gl = this.gl; w = Math.max(16, Math.round(w)), h = Math.max(16, Math.round(h));
    if (this.w === w && this.h === h) return;
    this.w = w, this.h = h;
    for (const t of this.owned ?? []) gl.deleteTexture(t); for (const t of this.bound ?? []) gl.deleteFramebuffer(t.id);
    this.owned = [], this.bound = [];
    const own = t => (this.owned.push(t), t), to = (...a) => { const t = this.target(...a); return this.bound.push(t), t; }, H = gl.RGBA16F;
    this.depth = own(this.sheet(w, h, gl.DEPTH_COMPONENT32F));
    this.g = [gl.RGBA8, H, H, gl.R11F_G11F_B10F].map(f => own(this.sheet(w, h, f, { smooth: false }))), this.toSheets = to(this.g, this.depth);
    const half = f => to([own(this.sheet(w >> 1, h >> 1, f))]);
    this.corners = [half(H), half(H)], this.mirrors = half(H), this.airs = half(H);
    this.lit = to([own(this.sheet(w, h, H))]), this.behind = to([own(this.sheet(w, h, H))]);
    this.past = [0, 1].map(() => to([own(this.sheet(w, h, H))])), this.shut = to([own(this.sheet(w, h, H))]), this.focused = to([own(this.sheet(w, h, H))]);
    this.apart = to([0, 1].map(() => own(this.sheet(w >> 1, h >> 1, H, { smooth: false })))), this.spread = to([0, 1].map(() => own(this.sheet(w >> 1, h >> 1, H)))), this.nearmost = to([own(this.sheet(Math.ceil((w >> 1) / 16), Math.ceil((h >> 1) / 16), gl.R16F, { smooth: false }))]);
    this.tiles = to([own(this.sheet(Math.ceil(w / 20), Math.ceil(h / 20), gl.RG16F, { smooth: false }))]);
    this.glow = []; for (let i = 1; i < 8 && Math.min(w, h) >> i > 4; ++i) this.glow.push(to([own(this.sheet(w >> i, h >> i, gl.R11F_G11F_B10F))]));
    this.fresh = 1;
  }

  // ------------------------------------------------ drawing things
  lay() {
    const d = this.thingData;
    this.things.forEach((t, i) => {
      const o = i * THING; d.set(t.model, o), d.set(t.last ?? t.model, o + 16); const unit = t.geom.unit; if (unit !== 1) for (let k = 0; k < 12; ++k) d[o + k] *= unit, d[o + 16 + k] *= unit;
      d[o + 32] = t.color[0], d[o + 33] = t.color[1], d[o + 34] = t.color[2], d[o + 35] = t.glow, d[o + 36] = t.layer, d[o + 37] = KIND[t.kind] ?? 0, d[o + 38] = t.rough, d[o + 39] = t.metal;
      d[o + 40] = t.span, d[o + 41] = t.fine, d[o + 42] = t.slope, d[o + 43] = t.dusty ? 1 : 0, d[o + 44] = t.between, d[o + 45] = t.was, d[o + 46] = t.flat ? 1 : 0, d[o + 47] = t.over, d.set(t.worn, o + 48), d[o + 52] = t.beat ?? 0, d[o + 53] = t.power ?? 0, d[o + 54] = t.wide ?? 0, d[o + 55] = t.snow ?? 0, t.index = i;
      const m = t.model, c = t.geom.middle; t.at = [0, 1, 2].map(k => m[k] * c[0] + m[4 + k] * c[1] + m[8 + k] * c[2] + m[12 + k]), t.far = t.reach ?? t.geom.reach;
    });
    const gl = this.gl; gl.bindBuffer(gl.UNIFORM_BUFFER, this.thingBuffer), gl.bufferSubData(gl.UNIFORM_BUFFER, 0, d, 0, this.things.length * THING);
  }
  // Of a mesh in pieces only those within `sight` are drawn, and of these only the parts that would show:
  // sight.planes, sight.eye and sight.grain, how large a point of the picture is a metre off; without an eye, everywhere.
  draw(list, hide = 0, sight = null) {
    const gl = this.gl; if (hide) gl.cullFace(hide);
    for (const t of list) {
      gl.bindBufferRange(gl.UNIFORM_BUFFER, 1, this.thingBuffer, t.index * THING * 4, 224); t.two && !hide ? gl.disable(gl.CULL_FACE) : gl.enable(gl.CULL_FACE); gl.bindVertexArray(t.geom.vao);
      if (sight && t.geom.pieces) this.some(t, sight); else gl.drawElements(gl.TRIANGLES, t.geom.count, gl.UNSIGNED_INT, 0);
    }
    gl.bindVertexArray(null); if (hide) gl.cullFace(gl.BACK);
  }
  some(t, { planes, eye, grain }) {
    const gl = this.gl, m = t.model, { rows, each, grids, whole } = t.geom.pieces, last = SIZES.length - 1; let first = 0, end = 0;
    next: for (let i = 0; i < rows.length; i += each) {
      let x, y, z, r;
      if (whole) [x, y, z] = t.at, r = t.far;
      else {
        const a = rows[i], b = rows[i + 1], c = rows[i + 2]; r = rows[i + 3], x = m[0] * a + m[4] * b + m[8] * c + m[12], y = m[1] * a + m[5] * b + m[9] * c + m[13], z = m[2] * a + m[6] * b + m[10] * c + m[14];
        for (const q of planes) if (q[0] * x + q[1] * y + q[2] * z + q[3] < -r) continue next;
      }
      const point = grain * (eye ? Math.max(0, Math.hypot(x - eye[0], y - eye[1], z - eye[2]) - r) : 1); let l = 0, g = grids.length - 1; while (l < last && SIZES[l] > 0.5 * point) ++l; while (g && grids[g] > 0.35 * point) --g;
      const row = i + 4 + g * STEP, from = rows[row], to = rows[row + 1 + l]; if (to === from) continue;
      if (from !== end) { if (end > first) gl.drawElements(gl.TRIANGLES, end - first, gl.UNSIGNED_INT, first * 4); first = from; }
      end = to;
    }
    if (end > first) gl.drawElements(gl.TRIANGLES, end - first, gl.UNSIGNED_INT, first * 4);
  }
  solids(planes) { return this.things.filter(t => !t.hidden && !t.clear && t.geom.count && (!planes || M.within(planes, t.at, t.far))); }
  shadow(matrix, to, tile = null, only = null, eye = null, grain = 0) {
    const gl = this.gl; this.into(to); if (tile) gl.viewport(...tile), gl.enable(gl.SCISSOR_TEST), gl.scissor(...tile);
    gl.enable(gl.DEPTH_TEST), gl.depthMask(true), gl.depthFunc(gl.LESS), gl.clear(gl.DEPTH_BUFFER_BIT), gl.disable(gl.SCISSOR_TEST);
    this.use(this.program("depth", D.DEPTH_V, D.DEPTH_F), { to: matrix });
    const planes = M.planes(matrix), list = this.solids(planes).filter(t => t.casts && (!only || only(t))); gl.enable(gl.POLYGON_OFFSET_FILL), gl.polygonOffset(1.2, 2); this.draw(list, 0, { planes, eye, grain }), gl.disable(gl.POLYGON_OFFSET_FILL);
  }
	// The room cascades are too coarse for individual locks. Reuse the depth
	// pass with a local metre-wide frustum at the nearest visible groom.
	hairOcclusion(eye, way, planes) {
		let hair = null, distance = 12;
		for (const t of this.things) {
			if (!groomed(t) || t.hidden || !t.casts || !t.geom.count || !M.within(planes,t.at,t.far))
				continue;
			const d = M.len(M.sub(t.at,eye));
			if (d < distance) {
				hair = t;
				distance = d;
			}
		}
		if (!hair)
			return { hairDepth: this.still, hairMatrix: M.same(), hairWeight: 0 };

		if (!this.hairDepth) {
			this.hairDepth = this.sheet(512,512,this.gl.DEPTH_COMPONENT32F);
			this.hairTarget = this.target([],this.hairDepth);
		}
		// Only the light sets the projection. Turning moves the caster, not the sky.
		const hairMatrix = this.keyFrom(way,hair.at,.5,.5);
		this.shadow(hairMatrix,this.hairTarget,null,t => t === hair);
		return { hairDepth: this.hairDepth, hairMatrix, hairWeight: Math.min(1,(12-distance)/4) };
	}

  keyFrom(way, centre, half, deep = 900) {
    // Moves by whole points of the map, so that its edges do not crawl.
    const v = M.look(way, [0, 0, 0]), step = 2 * half / MAP, c = [0, 1, 2].map(r => v[r] * centre[0] + v[4 + r] * centre[1] + v[8 + r] * centre[2]);
    v[12] = -Math.round(c[0] / step) * step, v[13] = -Math.round(c[1] / step) * step, v[14] = -c[2];
    return M.times(M.flat(half, -deep, deep), v);
  }

  // Once, for what is built: how much of the room each cell of air sees, each way.
  enclose(...args) {
		for (const step of this.encloseSteps(...args))
			void step;
	}
	*encloseSteps(from, size, cells, only = null, batch = 60) {
    const gl = this.gl, N = 60, map = this.sheet(1024, 1024, gl.DEPTH_COMPONENT32F), to = this.target([], map), centre = M.add(from, size, 0.5), half = M.len(size) / 2;
    this.lay(), this.room = [from, size], this.vis = [0, 1].map(() => this.sheet(cells[0], cells[2], gl.RGBA16F, { deep: cells[1], levels: 4 }));
    const [nx, ny, nz] = cells, ways = Array.from({ length: N }, (_, i) => { const y = 1 - 1.25 * (i + 0.5) / N, a = i * 2.399963, r = Math.sqrt(1 - y * y); return [r * Math.cos(a), y, r * Math.sin(a)]; }), all = ways.reduce((s, v) => s + Math.max(v[1], 0), 0);
    const boards = this.vis.map(t => Array.from({ length: ny }, (_, k) => { const id = gl.createFramebuffer(); gl.bindFramebuffer(gl.FRAMEBUFFER, id), gl.framebufferTextureLayer(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, t, 0, k), gl.clearColor(0, 0, 0, 0), gl.clear(gl.COLOR_BUFFER_BIT); return { id, w: nx, h: nz }; }));
		for (const [index, w] of ways.entries()) {
			// A worker may replace meshes between batches. Refresh their uniform indices.
			if (index && index % batch === 0) {
				yield { done: index, total: N };
				this.lay();
			}
      const matrix = this.keyFrom(w, centre, half, 700); this.shadow(matrix, to, null, only); gl.enable(gl.BLEND), gl.blendFunc(gl.ONE, gl.ONE);
      const gain = [[w[0], -w[0], w[1]], [-w[1], w[2], -w[2]]].map(g => g.map(d => Math.max(0, d) / all));
      boards.forEach((b, i) => b.forEach((t, k) => this.pass("cells", P.CELLS, t, { map, matrix, layer: (k + 0.5) / ny, gain: gain[i], from, size }))); gl.disable(gl.BLEND);
    }
    for (const b of boards.flat()) gl.deleteFramebuffer(b.id); for (const t of this.vis) gl.bindTexture(gl.TEXTURE_3D, t), gl.generateMipmap(gl.TEXTURE_3D);
    gl.deleteFramebuffer(to.id), gl.deleteTexture(map);
		return { done: N, total: N };
  }
  // The surroundings in high range, one side a frame, then softened level by level.
  surround(at) {
    const gl = this.gl, F = [[[1, 0, 0], [0, 0, -1], [0, -1, 0]], [[-1, 0, 0], [0, 0, 1], [0, -1, 0]], [[0, 1, 0], [1, 0, 0], [0, 0, 1]], [[0, -1, 0], [1, 0, 0], [0, 0, -1]], [[0, 0, 1], [1, 0, 0], [0, -1, 0]], [[0, 0, -1], [-1, 0, 0], [0, -1, 0]]], s = this.roundStep, next = 1 - this.roundOf;
    this.roundTo ??= gl.createFramebuffer(); if (s === 0) this.roundAt = at;
    const side = (cube, k, level, n) => (gl.bindFramebuffer(gl.FRAMEBUFFER, this.roundTo), gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_CUBE_MAP_POSITIVE_X + k, cube, level), { id: this.roundTo, w: n, h: n });
    if (s < 6) {
      const [face, , up] = F[s], v = M.look(this.roundAt, M.add(this.roundAt, face), up), to = M.times(M.lens(Math.PI / 2, 1, 0.3, 4000), v), board = side(this.roundRaw, s, 0, 128);
      gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, this.roundDepth, 0), this.into(board), gl.enable(gl.DEPTH_TEST), gl.depthMask(true); const c = this.frameData.subarray(144, 147); gl.clearColor(c[0], c[1], c[2], 1), gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
      if (this.style.sky > 0) this.pass("heaven", HEAVEN, board, { face, side: F[s][1], up_: up }), gl.enable(gl.DEPTH_TEST), gl.enable(gl.CULL_FACE);
      this.use(this.program("round", D.ROUND_V, D.ROUND_F), { to, from: this.roundAt, keyMap: this.keyMap, sheetA: this.sheetA, ...this.about() }), this.draw(this.solids(M.planes(to)).filter(t => !groomed(t) && !t.near), 0, { planes: M.planes(to), eye: this.roundAt, grain: 2 / 128 }), gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, null, 0);
    } else {
      if (s === 6) gl.bindTexture(gl.TEXTURE_CUBE_MAP, this.roundRaw), gl.generateMipmap(gl.TEXTURE_CUBE_MAP);
      const level = s - 6, last = level === 6;
      F.forEach(([face, right, up], k) => this.pass("soften", P.SOFTEN, last ? side(this.soft[next], k, 0, 16) : side(this.round[next], k, level, 128 >> level), { image: this.roundRaw, face, side: right, up_: up, rough: last ? [1, 1] : [Math.max(0.02, level / 5), 0] }));
      if (last) this.roundOf = next, this.roundStep = -1;
    }
    ++this.roundStep;
  }
  about() { return { round_: this.round[this.roundOf], soft_: this.soft[this.roundOf], vis0: this.vis[0], vis1: this.vis[1] }; }

  // What stands in the light of the lamps that stay where they are, as the op
  // render.lampshades and its table give it. A lamp of frame() that has `shade`,
  // its place in that list from 0, throws shadows from there, however many
  // there are; its place and reach must be those it was worked out for. When a
  // door has moved, ask again and give it here: only what changed is sent on.
  shades(told, values) {
    const gl = this.gl, { along, round } = told, count = told.lamps.length;
    if (values.length !== along * round * count * 2) throw new Error("lampshades: the table does not fit its list");
    if (count > gl.getParameter(gl.MAX_ARRAY_TEXTURE_LAYERS)) throw new Error("lampshades: too many lamps");
    const each = along * round * 2, was = this.lampTable;
    if (count && count === this.tabled && was.along === along && was.round === round) {
      gl.bindTexture(was.kind, was);
      told.lamps.forEach((l, k) => { if (l.changed !== false) gl.texSubImage3D(was.kind, 0, 0, 0, k, along, round, 1, gl.RG, gl.FLOAT, values, k * each); });
      return;
    }
    gl.deleteTexture(this.lampTable), this.lampTable = this.layers(1, 1, gl.R32F, true), this.tabled = count;
    if (!count) return;
    gl.deleteTexture(this.lampTable); const t = this.lampTable = gl.createTexture(); t.kind = gl.TEXTURE_2D_ARRAY, t.along = along, t.round = round;
    gl.bindTexture(t.kind, t), gl.texStorage3D(t.kind, 1, gl.RG32F, along, round, count);
    for (const k of [gl.TEXTURE_MIN_FILTER, gl.TEXTURE_MAG_FILTER]) gl.texParameteri(t.kind, k, gl.NEAREST);
    gl.texSubImage3D(t.kind, 0, 0, 0, 0, along, round, count, gl.RG, gl.FLOAT, values);
  }
  shadeOf(l) { return l.shade >= 0 && l.shade < this.tabled ? l.shade + 1 : 0; }

  // Given the milliseconds since the last picture, before each one: how fine
  // pictures are, how many lamps shine and how finely the lens blurs follow
  // from how fast they come. `this.pace` tells the step; one of the host's own may be put there.
  keepUp(ms) {
    const p = this.pace ??= new Pace(), other = p.frame(ms); this.scale = p.now.scale, this.most = { lamps: p.lamps, lens: p.now.lens };
    return other;
  }

  // ------------------------------------------------ one picture
  // focus: how far off it is sharp, or a place that is to be; it goes from one place to another within half a second.
  // look.lens: [unused, strength, most in points]; look.tilt: [middle of the sharp band as a share of the height from below, half of what is sharp, half of where the blur is full, how full].
  frame({ eye, to, up = [0, 1, 0], fov = 1, near = 0.15, far = 5000, time = 0, dt = 1 / 60, lamps = [], key, air, focus = 5 }) {
    const gl = this.gl, f = this.frameData, n = ++this.frames, L = this.look;
    this.size(this.canvas.width * this.scale, this.canvas.height * this.scale);
    const { w, h } = this, view = M.look(eye, to, up), proj = M.lens(fov, w / h, near, far), viewProj = M.times(proj, view, new Float64Array(16)), halton = (i, b) => { let r = 0, s = 1; while (i > 0) s /= b, r += s * (i % b), i = Math.floor(i / b); return r; };
    const jitter = [(halton(n % 16 + 1, 2) - 0.5) * 2 / w, (halton(n % 16 + 1, 3) - 0.5) * 2 / h], cut = !this.lastViewProj; if (cut) this.lastViewProj = viewProj;
    // Places are worked out from the picture as it was drawn, jitter and all.
    const shaken = Float64Array.from(viewProj); for (let c = 0; c < 4; ++c) shaken[c * 4] += jitter[0] * viewProj[c * 4 + 3], shaken[c * 4 + 1] += jitter[1] * viewProj[c * 4 + 3];
    const near4 = lamps.map(l => ({ ...l, d: M.len(M.sub(l.at, eye)) - l.reach * (l.way ? 9 : 0.3) })).sort((a, b) => a.d - b.d).slice(0, Math.min(LAMPS, Math.ceil(this.most.lamps))).map((l, i) => ({ ...l, cast: l.cast * Math.min(1, this.most.lamps - i) })).sort((a, b) => !!this.shadeOf(a) - !!this.shadeOf(b));
    const way = M.unit(key.way), ahead = M.unit(M.sub(to, eye));
    f.set(view, 0), f.set(proj, 16), f.set(viewProj, 32), f.set(M.inverse(shaken), 48), f.set(this.lastViewProj, 64);
    const put = (at, ...v) => f.set(v.flat(), at), centres = [M.add(eye, ahead, this.wide[0] * 0.62), M.add(eye, ahead, this.wide[1] * 0.55), this.middle ?? eye];
    put(128, eye, time), put(132, way, key.soft ?? 0.02), put(136, key.color, 0), put(140, air.thick, air.half, air.foot, air.glare ?? 0.6), put(144, air.color, 0), put(148, this.room[0], 0), put(152, this.room[1], 0), put(156, w, h, 1 / w, 1 / h), put(160, this.wide, n), put(164, near4.length, jitter, 1);
    put(168, this.water?.window ?? [0, 0, 0, 0]), put(172, this.water?.n ?? 1, this.water ? 1 : 0, this.calm(), this.gathers);
    near4.forEach((l, i) => (put(176 + i * 4, l.at, l.reach), put(272 + i * 4, l.color.map(v => v * l.cast), 0), put(368 + i * 4, l.beam?.[0] ?? 0, l.beam?.[1] ?? 0, this.shadeOf(l), l.size), put(528 + i * 4, l.way ?? [0, -1, 0], 0)));
    this.shining = near4, this.lay(), this.muster(to, near4);
    const flush = () => (this.keyShade.forEach((m, k) => f.set(m, 80 + k * 16)), this.lampShade.forEach((m, k) => f.set(m, 464 + k * 16)), gl.bindBuffer(gl.UNIFORM_BUFFER, this.frameBuffer), gl.bufferSubData(gl.UNIFORM_BUFFER, 0, f));
    for (const k of [0, 1, 2]) if (k < 2 || n % 5 === 1 || cut || this.anew) this.keyShade[k] = this.keyFrom(way, centres[k], this.wide[k]), this.shadow(this.keyShade[k], this.keyTo[k], null, null, null, 2 * this.wide[k] / MAP);
    // Of the lamps without a table the four nearest by have a map each; one or two are drawn anew each frame, and all when they change.
    const four = near4.slice(0, 4).filter(l => !this.shadeOf(l)).map(l => l.id ?? l.at.map(v => v.toFixed(0)).join());
    for (let i = 0; i < four.length; ++i) if (this.four?.[i] !== four[i] || i === n % 4 || near4[i].way) { const l = near4[i]; this.lampShade[i] = l.way ? M.times(M.lens(Math.min(2.6, l.beam[1] * 2.05), 1, 0.12, l.reach), M.look(l.at, M.add(l.at, l.way), Math.abs(l.way[1]) > 0.95 ? [0, 0, 1] : [0, 1, 0])) : M.times(M.lens(2.5, 1, 0.12, l.reach), M.look(l.at, M.add(l.at, [0, -1, 0]), [0, 0, 1])), this.shadow(this.lampShade[i], this.lampTo, [(i & 1) * 1024, (i >> 1) * 1024, 1024, 1024], t => (t.owner !== l.id || l.id === undefined) && !(l.way && t.near), l.at, 2 * Math.tan(l.way ? Math.min(2.6, l.beam[1] * 2.05) / 2 : 1.25) / 1024); }
    this.four = four, this.anew = false, flush(), this.snow.look(eye, to, way);
    if (cut) for (let i = 0; i < 39; ++i) this.surround(eye); else this.surround(eye);
    const seen = M.planes(viewProj), matter = { poolGrid: this.water?.grid ?? [0, 0, 1], wearA: this.wearA, wearB: this.wearB, wearAt: this.wearAt, sheetA: this.sheetA, sheetB: this.sheetB, still: this.still, marked: this.marked, markAt: this.markAt, acid: this.acid.eaten, acidAt: this.acid.at, ...this.snow.tiles() }, about = { ...this.about(), keyMap: this.keyMap, keyTest: this.keyMap, lampTable: this.lampTable };
    const groom = this.hairOcclusion(eye,way,seen);
    // Colour, slope, matter, movement.
    this.into(this.toSheets), gl.enable(gl.DEPTH_TEST), gl.depthMask(true), gl.depthFunc(gl.LEQUAL), gl.clearColor(0, 0, 0, 0), gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    const solid = this.solids(seen), sight = { planes: seen, eye, grain: 2 * Math.tan(fov / 2) / h }; gl.colorMask(false, false, false, false), this.use(this.program("ahead", D.AHEAD, D.AHEAD_F)), this.draw(solid, 0, sight), gl.colorMask(true, true, true, true);
    this.use(this.program("sheets", D.VERTEX, D.SHEETS), matter), this.draw(solid, 0, sight);
    this.march("figure", D.FIGURE_V, D.FIGURE_F, { stretch: Math.min(1.6, 1 / Math.max(1e-3, Math.hypot(ahead[0], ahead[2]))) });
    const G = { s0: this.g[0], s1: this.g[1], s2: this.g[2], s3: this.g[3], depth: this.depth }, past = this.past[n & 1], now = this.past[1 - (n & 1)];
    this.pass("corners", P.CORNERS, this.corners[0], G), this.pass("calm", P.CALM, this.corners[1], { image: this.corners[0].colors[0], step_: [2 / w, 0] }), this.pass("calm", P.CALM, this.corners[0], { image: this.corners[1].colors[0], step_: [0, 2 / h] });
    this.pass("mirror", P.MIRROR, this.mirrors, { ...G, last: past.colors[0] }), this.pass("airs", P.AIRS, this.airs, { ...G, ...about });
    this.pass("light", P.LIGHT, this.lit, { ...G, ...about, ...groom, corners: this.corners[0].colors[0], mirrors: this.mirrors.colors[0], airs: this.airs.colors[0] });
    this.snow.draw(this.lit, eye, Array.isArray(focus) ? focus : to, G, about);
    this.clears(sight, eye, dt, { ...about, ...matter, depth: this.depth, ground: this.ground, ripple: this.ripple, gleam: this.gleam });
    this.pass("time", P.TIME, now, { image: this.lit.colors[0], last: past.colors[0], moved: this.g[2], depth: this.depth, fresh: this.fresh || cut ? 1 : 0 }), this.fresh = 0;
    let image = now.colors[0];
    if (L.shutter > 0) this.pass("tiles", P.TILES, this.tiles, { moved: this.g[2] }), this.pass("shutter", P.SHUTTER, this.shut, { image, moved: this.g[2], tiles: this.tiles.colors[0], depth: this.depth, open: L.shutter }), image = this.shut.colors[0];
    if (Array.isArray(focus)) { const want = M.dot(M.sub(focus, eye), ahead); focus = this.sharpAt = cut || this.sharpAt === undefined ? want : want + (this.sharpAt - want) * Math.exp(-dt * 7); } else this.sharpAt = focus;
    if (L.lens[1] > 0 || L.tilt[3] > 0) {
      const lens = { image, depth: this.depth, lens: [focus, L.lens[1] * h, Math.min(L.lens[2], 32)], tilt: L.tilt }, [behind, before] = this.apart.colors;
      this.pass("apart", P.APART, this.apart, lens), this.pass("nearmost", P.NEARMOST, this.nearmost, { before }), this.pass("spread", P.SPREAD, this.spread, { behind, before, most: this.nearmost.colors[0], tries: this.most.lens });
      this.pass("lens", P.LENS, this.focused, { ...lens, far_: this.spread.colors[0], near_: this.spread.colors[1] }), image = this.focused.colors[0];
    }
    this.glow.forEach((t, i) => this.pass("down", P.DOWN, t, { image: i ? this.glow[i - 1].colors[0] : image, first: i ? 0 : 1 }));
    gl.enable(gl.BLEND), gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA); for (let i = this.glow.length - 1; i > 0; --i) this.pass("up", P.UP, this.glow[i - 1], { image: this.glow[i].colors[0] }); gl.disable(gl.BLEND);
    this.pass("meter", P.METER, this.meters[n & 1], { image: this.glow[Math.min(4, this.glow.length - 1)].colors[0], was: this.meters[1 - (n & 1)].colors[0], share: cut ? 1 : 1 - Math.exp(-dt * 1.2), range: this.style.exposure > 0 ? [L.exposure[0], this.style.exposure, this.style.exposure] : L.exposure });
    const c = [0, 1, 2, 3].map(r => viewProj[r] * way[0] + viewProj[4 + r] * way[1] + viewProj[8 + r] * way[2]), sunAt = [c[0] / c[3] * 0.5 + 0.5, c[1] / c[3] * 0.5 + 0.5, h / w, c[3] > 0 ? 1 : 0]; if (this.style.star > 0) this.pass("peek", PEEK, this.peek, { depth: this.depth, sunAt });
    this.pass("film", P.FILM, null, { image, soft: this.glow[0].colors[0], eye_: this.meters[n & 1].colors[0], look: [L.bloom, L.corner, L.grain, n % 61], depth: this.depth, peek: this.peek.colors[0], sunAt, sunHue: key.color.map(v => v / Math.PI) });
    this.lastViewProj = viewProj; for (const t of this.things) (t.last ??= new Float32Array(16)).set(t.model), t.was = t.between;
  }
  clears(sight, eye, dt, values) {
    const gl = this.gl, seen = sight.planes, clear = this.things.filter(t => t.clear && !t.hidden && t.geom.count && M.within(seen, t.at, t.far));
    this.litDeep ??= null; if (this.litOf !== this.lit) this.litOf = this.lit, this.litDeep = this.target(this.lit.colors, null), this.bound.push(this.litDeep);
    const copy = () => (gl.bindFramebuffer(gl.READ_FRAMEBUFFER, this.lit.id), gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, this.behind.id), gl.blitFramebuffer(0, 0, this.w, this.h, 0, 0, this.w, this.h, gl.COLOR_BUFFER_BIT, gl.NEAREST));
    copy(), this.clearDepth ??= null;
    // What is clear is cut off by what is solid by a copy of its depth: one may not be read and tested against at once.
    if (this.depthOf !== this.depth) this.depthOf = this.depth, this.depthToo = this.sheet(this.w, this.h, gl.DEPTH_COMPONENT32F), this.owned.push(this.depthToo), this.toClear = this.target(this.lit.colors, this.depthToo), this.bound.push(this.toClear), this.onlyDepth = this.target([], this.depth), this.bound.push(this.onlyDepth);
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, this.onlyDepth.id), gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, this.toClear.id), gl.blitFramebuffer(0, 0, this.w, this.h, 0, 0, this.w, this.h, gl.DEPTH_BUFFER_BIT, gl.NEAREST);
    this.into(this.toClear), gl.enable(gl.DEPTH_TEST), gl.depthMask(true), gl.enable(gl.BLEND), gl.blendFuncSeparate(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA, gl.ZERO, gl.ONE), gl.disable(gl.CULL_FACE);
    const v = { ...values, behind: this.behind.colors[0] };
    if (this.water) {
      const grid = this.water.grid;
      const s = grid ? this.water.n * grid[2] : 110;
      const x = grid ? grid[0] - grid[2] * .5 : Math.round(eye[0] - s / 2);
      const z = grid ? grid[1] - grid[2] * .5 : Math.round(eye[2] - s / 2);
      const coast = this.coastalOptics;
      const p = coast?.program ?? this.program("pool", D.POOL_V, D.POOL_F);
      this.use(p, { ...v, patch_: [x, z, s, s], poolGrid: grid ?? [0, 0, 1], transferBed: this.g[0], transferScale: coast?.modelDepthScale });
      gl.depthFunc(gl.ALWAYS), gl.bindVertexArray(this.patch.vao), gl.drawElements(gl.TRIANGLES, this.patch.count, gl.UNSIGNED_INT, 0), gl.depthFunc(gl.LEQUAL);
    }
    gl.depthMask(false);
    for (const [name, source] of [["foam", D.FOAM], ["gel", D.GEL]]) { const list = clear.filter(t => t.clear === name).sort((a, b) => M.len(M.sub(b.at, eye)) - M.len(M.sub(a.at, eye))); if (!list.length) continue;
      // Of each its far side first, then its near one.
      this.use(this.program(name, D.VERTEX, source), v); for (const t of list) this.draw([t], gl.FRONT, sight), this.draw([t], gl.BACK, sight); }
    gl.disable(gl.CULL_FACE);  // what follows faces the eye, whichever way it is wound
    this.silk.draw((p, r) => M.within(seen, p, r), eye, v, this.h, dt);
    for (const t of this.strung.values()) if (t.count) this.use(this.program("thread", D.THREAD_V, D.THREAD_F), { ...v, share: t.share }), gl.bindVertexArray(t.vaos[t.on]), gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, 4, t.count);
    if (this.drops?.count) this.use(this.program("drop", D.DROP_V, D.DROP_F), { ...v, ago: this.drops.ago }), gl.bindVertexArray(this.drops.vao), gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, 4, this.drops.count);
    if (this.veils?.count) this.use(this.program("veil", D.VEIL_V, D.VEIL_F), v), gl.bindVertexArray(this.veils.vao), gl.drawElements(gl.TRIANGLES, this.veils.count, gl.UNSIGNED_INT, 0);
    if (this.style.motes > 0) gl.blendFuncSeparate(gl.ONE, gl.ONE_MINUS_SRC_ALPHA, gl.ZERO, gl.ONE), this.use(this.program("mote", MOTE_V, MOTE_F)), gl.bindVertexArray(this.none), gl.drawArrays(gl.POINTS, 0, 900), gl.blendFuncSeparate(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA, gl.ZERO, gl.ONE);
    if (!this.warmed && this.things.length) this.warmed = true, this.warm(v, this.things[0]);
    this.acid.draw(v), gl.bindVertexArray(null), gl.disable(gl.BLEND), gl.depthMask(true);
  }
  // Everything that may come into the picture later is drawn once into no pixel at all:
  // the card makes a program ready at its first use, and that would hold up a picture on the way.
  warm(v, thing) {
    const gl = this.gl; gl.enable(gl.SCISSOR_TEST), gl.scissor(0, 0, 0, 0);
    for (const [name, source] of [["foam", D.FOAM], ["gel", D.GEL]]) this.use(this.program(name, D.VERTEX, source), v), this.draw([thing], gl.FRONT), this.draw([thing], gl.BACK);
    for (const [name, vertex, source] of [["thread", D.THREAD_V, D.THREAD_F], ["drop", D.DROP_V, D.DROP_F], ["veil", D.VEIL_V, D.VEIL_F]]) this.use(this.program(name, vertex, source), v), gl.bindVertexArray(this.none), gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, 4, 1);
    this.acid.warm(v), gl.disable(gl.SCISSOR_TEST);
  }
}
