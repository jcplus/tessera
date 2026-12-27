// Classic script (also side-effect importable). Inject the game's THREE instance.
globalThis.createModeling = function createModeling(T) {
  class MeshBuilder {
    positions = [];
    indices   = [];
    uvs       = [];

    vertex(x, y, z, u, v) {
      this.positions.push(x, y, z);
      this.uvs.push(u, v);
      return this.positions.length / 3 - 1;
    }

    face(a, b, c) {
      this.indices.push(a, b, c);
      return this;
    }

    build() {
      const g = new T.BufferGeometry();
      g.setAttribute('position', new T.Float32BufferAttribute(this.positions, 3));
      g.setAttribute('uv', new T.Float32BufferAttribute(this.uvs, 2));
      g.setIndex(this.indices);
      g.computeVertexNormals();
      return g;
    }
  }

  // Local XZ rings, ordered along local +Y. Duplicate UV seams, not topology.
  function ProfileLoft(rings, { segments = 16, caps = [true, true], profile } = {}) {
    if (rings.length < 2 || !Number.isInteger(segments) || segments < 3)
      throw Error('Need two rings and at least three segments');
    const mesh  = new MeshBuilder();
    const seams = [];
    const last  = rings.length - 1;
    rings.forEach(({ center, radii, rotation = [0, 0, 0] }, i) => {
      const origin = new T.Vector3(...center);
      const angles = new T.Euler(...rotation);
      const row    = mesh.positions.length / 3;
      const points = [];
      for (let j = 0; j < segments; j++) {
        const a      = j * 2 * Math.PI / segments;
        const [x, z] = profile ? profile(a, i) : [Math.cos(a), Math.sin(a)];
        const p      = new T.Vector3(x * radii[0], 0, z * radii[1]);
        points.push(p.applyEuler(angles).add(origin));
      }
      points.concat(points[0]).forEach((p, j) => {
        const k = mesh.vertex(...p.toArray(), j / segments, i / last);
        const b = k - segments - 1;
        if (i && j) mesh.face(b - 1, k - 1, b).face(b, k - 1, k);
      });
      seams.push([row, row + segments]);
    });
    for (const i of [0, last]) {
      if (!caps[i ? 1 : 0]) continue;
      const hub = mesh.vertex(...rings[i].center, .5, .5);
      const row = i * (segments + 1);
      for (let j = 0; j < segments; j++) {
        const a = j * 2 * Math.PI / segments;
        mesh.vertex(...mesh.positions.slice((row + j) * 3, (row + j) * 3 + 3),
          .5 + .5 * Math.cos(a), .5 + .5 * Math.sin(a));
      }
      for (let j = 0; j < segments; j++) {
        const a = hub + 1 + j;
        const b = hub + 1 + (j + 1) % segments;
        if (i) mesh.face(hub, b, a);
        else mesh.face(hub, a, b);
      }
    }
    const g = mesh.build();
    const n = g.attributes.normal;
    for (const [a, b] of seams) {
      const v = new T.Vector3().fromBufferAttribute(n, a)
        .add(new T.Vector3().fromBufferAttribute(n, b)).normalize();
      for (const k of [a, b]) n.setXYZ(k, v.x, v.y, v.z);
    }
    return g;
  }

  function SkinningBuilder(geometry, material, joints, influences) {
    const g       = geometry.clone();
    const mesh    = new T.SkinnedMesh(g, material);
    const bones   = [];
    const indices = [];
    const weights = [];
    for (const { name, parent = -1, offset } of joints) {
      const bone = new T.Bone();
      bone.name  = name;
      bone.position.fromArray(offset);
      (parent === -1 ? mesh : bones[parent]).add(bone);
      bones.push(bone);
    }
    for (let i = 0; i < g.attributes.position.count; i++) {
      const p    = new T.Vector3().fromBufferAttribute(g.attributes.position, i);
      const list = influences(p, i);
      const sum  = list.reduce((s, [, w]) => s + w, 0);
      if (list.length > 4 || !(sum > 0) || !Number.isFinite(sum))
        throw Error('Invalid influences at ' + i);
      for (let j = 0; j < 4; j++) {
        const [id, w] = list[j] ?? [0, 0];
        if (!Number.isInteger(id) || !bones[id] || id > 65535 || !Number.isFinite(w) || w < 0)
          throw Error('Invalid bone or weight at ' + i);
        indices.push(id);
        weights.push(w / sum);
      }
    }
    g.setAttribute('skinIndex', new T.Uint16BufferAttribute(indices, 4));
    g.setAttribute('skinWeight', new T.Float32BufferAttribute(weights, 4));
    mesh.bind(new T.Skeleton(bones));
    return mesh;
  }

  function MaterialBuilder({ style = 'standard', orm, ...params } = {}) {
    if (style === 'toon' && !orm) return new T.MeshToonMaterial(params);
    if (style !== 'standard') throw Error('Expected standard or toon (without ORM)');
    if (orm) Object.assign(params, { aoMap: orm, roughnessMap: orm, metalnessMap: orm });
    return new T.MeshStandardMaterial(params);
  }

  return { MeshBuilder, ProfileLoft, SkinningBuilder, MaterialBuilder };
};
