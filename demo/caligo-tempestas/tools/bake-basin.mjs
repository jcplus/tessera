import {execFileSync} from 'node:child_process';
import {mkdtempSync, readFileSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {fileURLToPath} from 'node:url';

const dir = mkdtempSync(tmpdir() + '/basin-');
const at  = path => fileURLToPath(new URL(path, import.meta.url));
execFileSync(at('../../../build/tessera'), ['run', at('basin.json'), '--out', dir]);
const {heightmap, size} = JSON.parse(readFileSync(dir + '/manifest.json'));
const raw               = readFileSync(dir + '/heightmap.r16');
if (raw.length !== size * size * 2) throw Error('Incomplete terrain');
const field = Array.from({length:size*size}, (_,i) =>
  Math.round(100*(heightmap.min + raw.readUInt16LE(2*i)/65535*(heightmap.max-heightmap.min))));
writeFileSync(at('../src/08_basin.js'), 'REGISTRY.basin = '+JSON.stringify({size,field})+';\n');
