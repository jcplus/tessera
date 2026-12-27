// Lays voice, music and sounds under the first part of the film.
//   node tools/film/mix.mjs <voice dir> <out.wav> [voice|tune|noise]    one of the three alone
import {readFileSync} from 'node:fs';
import {execFileSync as run} from 'node:child_process';
const [dir, out, solo] = process.argv.slice(2), root = new URL('../../', import.meta.url).pathname, plan = JSON.parse(readFileSync(dir + '/plan.json')), index = JSON.parse(readFileSync(root + 'sounds/index.json'));
const part = Object.fromEntries(plan.map(p => [p.id, p])), total = plan.at(-1).at + plan.at(-1).long, t = (id, s = 0) => part[id].at + s, say = (id, i) => part[id].at + part[id].lines[i].at;
const input = [], graph = [], add = (...a) => { input.push(...a); return input.filter(x => x === '-i').length - 1; };
const voice = [], tune = [], noise = [];
const ms = s => Math.max(0, Math.round(s * 1000));
for (const p of plan) for (const l of p.lines) { const n = add('-i', l.wav); graph.push(`[${n}:a]aresample=48000,adelay=${ms(p.at + l.at)}:all=1[v${n}]`); voice.push(`[v${n}]`); }
// music: file, from second, starts at, ends at, level
for (const [file, from, a, b, level] of [['after', 0, t('title'), t('column') + 2, 1.0], ['march', 4, t('column') - 1, t('snow') + 1, .85], ['battle', 6, t('fire') - .4, t('sound') + 1, .55], ['march', 40, t('sound') - 1, total - .2, .6]]) {
  const n = add('-ss', String(from), '-t', String(b - a), '-i', `${root}music/${file}.m4a`);
  graph.push(`[${n}:a]aresample=48000,volume=${level},afade=t=in:d=1.6,afade=t=out:st=${b - a - 2.2}:d=2.2,adelay=${ms(a)}:all=1[m${n}]`); tune.push(`[m${n}]`);
}
const shot = (name, k, at, level, more = '') => { const [from, long] = index.shots[name][k % index.shots[name].length], n = add('-ss', String(from), '-t', String(long), '-i', root + 'sounds/shots.m4a'); graph.push(`[${n}:a]aresample=48000,pan=stereo|c0=c0|c1=c0,volume=${level}${more},afade=t=out:st=${long - .1}:d=0.1,adelay=${ms(at)}:all=1[s${n}]`); noise.push(`[s${n}]`); };
const bed = (name, a, b, level) => { const [from] = index.beds[name], n = add('-ss', String(from + .5), '-t', String(b - a), '-i', root + 'sounds/beds.m4a'); graph.push(`[${n}:a]aresample=48000,volume=${level},afade=t=in:d=0.4,afade=t=out:st=${b - a - .5}:d=0.5,adelay=${ms(a)}:all=1[s${n}]`); noise.push(`[s${n}]`); };
const low = f => `,lowpass=f=${f}`;
bed('wind', 0, t('title') + .3, .55); bed('fire', .4, t('title'), .5);
shot('huge', 0, .55, 1.0); shot('blast', 1, 4.0, .8); shot('machine', 0, 6.6, .45); shot('rifle', 1, 6.9, .4); shot('rifle', 3, 7.5, .45); shot('machine', 2, 7.9, .4); shot('pop', 1, 8.1, .5);
shot('whizz', 0, t('title', .1), .5, low(2500)); shot('incoming', 1, t('title', 1.5), .16, low(1800)); shot('pop', 3, t('title', 3.35), .32, low(420));
shot('metal', 0, say('mech', 1) + .05, .45); shot('metal', 2, say('mech', 1) + .5, .35); shot('bolt' in index.shots ? 'bolt' : 'metal', 3, t('mech', part.mech.long - 1.5), .5); shot('metal', 4, t('mech', part.mech.long - 1.1), .45);
shot('main', 0, say('gun', 2) + .95, .85);
bed('idle', t('column'), t('track'), .35); bed('tracks', t('column') + 4, t('man') + .1, .55);
for (const [i, s] of [1.9, 2.5, 2.95].entries()) shot('fall', i, t('fall', s), .75);
for (let i = 0; i < 9; i++) shot('snow', i, t('moves', .35 + i * .31), .35);
bed('wind', t('snow'), t('fire') + .2, .6); bed('diesel', t('snow'), t('snow', 3), .5); for (let i = 0; i < 6; i++) shot('snow', i, t('snow', 3.2 + i * .5), .5);
shot('huge', 1, t('fire', .35), .5, low(900)); shot('huge', 2, t('crater') - 2.3, .8);
bed('wind', t('crater'), t('rounds') + .2, .5); shot('incoming', 0, t('crater') + .1, .4); shot('blast', 3, t('crater', 1.12), .95); shot('rain', 0, t('crater', 1.9), .8); shot('blast', 3, t('crater', 3.2), .6, low(1800));
for (const [i, k] of ['rifle', 'machine', 'heavy', 'cannon', 'main'].entries()) shot(k, i, t('rounds', .55 + i * .03), [.35, .3, .3, .35, .4][i]);
shot('rifle', 5, say('rounds', 1) + 1.2, .5); shot('metal', 1, say('rounds', 1) + 2.2, .8); shot('whine', 2, say('rounds', 1) + 2.23, .9);
for (const [i, s] of [.75, 3.0, 5.2].entries()) { shot('rifle', i, t('sound', s + .1), .6); shot('farGun', i, t('sound', s + .5), .5, low(1376)); shot('farGun', i + 3, t('sound', s + 1), .42, low(546)); }
bed('wind', t('build') + 4, t('lens') + .3, .5); bed('diesel', t('build') + 3, t('lens') + .3, .45); shot('pop', 0, t('end', 1.35), .45, low(500));
graph.push(`${voice.join('')}amix=inputs=${voice.length}:normalize=0,highpass=f=85,equalizer=f=220:t=q:w=1:g=1.5,equalizer=f=3200:t=q:w=1.2:g=2,acompressor=threshold=-20dB:ratio=3:attack=6:release=120:makeup=1.6,pan=stereo|c0=c0|c1=c0,volume=1.0,apad=whole_dur=${total},asplit=3[voice][k1][k2]`);
graph.push(`${tune.join('')}amix=inputs=${tune.length}:normalize=0,volume=1.9[tune0];[tune0][k1]sidechaincompress=threshold=0.03:ratio=3.2:attack=60:release=420[tune]`);
graph.push(`${noise.join('')}amix=inputs=${noise.length}:normalize=0,volume=1.0[noise0];[noise0][k2]sidechaincompress=threshold=0.04:ratio=2.6:attack=15:release=260[noise]`);
graph.push(`${solo ? `[voice]volume=${+(solo === 'voice')}[a];[tune]volume=${+(solo === 'tune')}[b];[noise]volume=${+(solo === 'noise')}[c];[a][b][c]` : '[voice][tune][noise]'}amix=inputs=3:normalize=0,alimiter=limit=0.89:level=0,atrim=0:${total},apad=whole_dur=${total}[out]`);
run('ffmpeg', ['-v', 'error', '-y', ...input, '-filter_complex', graph.join(';'), '-map', '[out]', '-ar', '48000', '-c:a', 'pcm_s24le', out], {stdio: 'inherit'});
console.log('mixed', total.toFixed(2), 's');
