import THREE from './three.mjs';
import { pathToFileURL } from 'node:url';
import './build.js';
import { ModelInspector } from './inspect.mjs';

// Snapshot actual deformed vertices in world space, not just bone rotations.
function snapshot(root) {
  const result = [];
  const v      = new THREE.Vector3();
  const m      = new THREE.Matrix4();
  root.traverse(mesh => {
    if (!mesh.isMesh) return;
    if (mesh.isInstancedMesh) {
      for (let i = 0; i < mesh.count; i++) {
        mesh.getMatrixAt(i, m);
        result.push(...m.premultiply(mesh.matrixWorld).elements);
      }
      return;
    }
    for (let i = 0; i < mesh.geometry.attributes.position.count; i++) {
      mesh.getVertexPosition(i, v).applyMatrix4(mesh.matrixWorld);
      result.push(v.x, v.y, v.z);
    }
  });
  return result;
}

const file = process.argv[2];
if (!file) throw Error('Usage: node modeling/check.mjs path/to/game.check.mjs');
const suite = await import(pathToFileURL(file));
const cases = await suite.default(THREE, globalThis.createModeling(THREE));
if (!Array.isArray(cases) || !cases.length) throw Error('No model cases');
const names = new Set();
for (const { name, root, limits, dynamic, poses = {} } of cases) {
  if (!name || names.has(name) || !root?.isObject3D || typeof dynamic !== 'boolean')
    throw Error('Invalid or duplicate case: ' + name);
  names.add(name);
  let skin = false;
  root.traverse(o => { if (o.isSkinnedMesh || o.morphTargetInfluences?.length) skin = true; });
  if ((skin || dynamic) && !Object.keys(poses).length) throw Error(name + ': missing poses');
  if ('rest' in poses) throw Error('Reserved pose: rest');
  let rest;
  for (const [pose, apply] of [['rest', null], ...Object.entries(poses)]) {
    if (pose !== 'rest') await apply(root);
    root.updateMatrixWorld(true);
    const report = ModelInspector(THREE, root, limits);
    if (!report.errors.length && Object.keys(poses).length) {
      const vertices = snapshot(root);
      if (pose === 'rest') rest = vertices;
      else if (rest && rest.length === vertices.length && vertices.every((v,i) => v === rest[i]))
        report.errors.push('pose unchanged');
    }
    console.log(JSON.stringify({ name, pose, ...report }));
    if (report.errors.length) process.exitCode = 1;
  }
}
