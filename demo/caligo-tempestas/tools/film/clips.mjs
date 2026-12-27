// Cuts the pictures the first part borrows from the finished film.
//   node tools/film/clips.mjs <battle.mp4> <dir with layer-*.mp4> <clips dir>
import {execFileSync as run} from 'node:child_process';
import {mkdirSync, rmSync, readdirSync, writeFileSync} from 'node:fs';
const [film, layers, out] = process.argv.slice(2), list = {
  ammo: [104.25, 4], tank: [123.0, 3], charge: [74.6, 2.6], ruts: [7.0, 3.1], steps: [28.4, 2.8], lying: [162.0, 2.7], shell: [142.4, 4], pit: [209, 2.8],
  hand: [45.1, 4], long: [18.7, 4.6], rig: [16.25, 2.3], air2: [90.5, 4.8], heat: [41.05, 3.9]
}, sizes = {};
const cut = (name, args, crop) => { const d = `${out}/${name}`; rmSync(d, {recursive: true, force: true}); mkdirSync(d, {recursive: true}); run('nice', ['-n', '15', 'ffmpeg', '-v', 'error', '-y', '-threads', '2', ...args, '-vf', crop, '-q:v', '3', `${d}/%05d.jpg`]); sizes[name] = readdirSync(d).length; };
for (const [name, [at, long]] of Object.entries(list)) cut(name, ['-ss', String(at), '-t', String(long), '-i', film], 'crop=1920:802:0:140');
for (const name of ['clay', 'lit', 'air', 'final']) cut(name, ['-i', `${layers}/layer-${name}.mp4`], 'crop=1920:802:0:0');
writeFileSync(out + '/clips.json', JSON.stringify(sizes)); console.log(sizes);
