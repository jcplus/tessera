// Cuts field recordings into the short sounds and the loops the film plays:
// node tools/cut-sounds.mjs <folder of recordings>
// Writes sounds/shots.m4a, sounds/beds.m4a and sounds/index.json, which says
// where in them each sound lies. SOURCE.md names the recordings.
import { execFileSync } from 'node:child_process';
import { mkdirSync, readdirSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { join } from 'node:path';

const RATE = 44100, from = process.argv[2], out = fileURLToPath(new URL('../sounds/', import.meta.url));
if (!from) throw Error('Give the folder that holds the recordings');
const files = readdirSync(from, {recursive:true}).filter(f => /\.(flac|wav)$/.test(f));
const find = name => { const hit = files.filter(f => f.includes(name)); if (!hit.length) throw Error('No recording ' + name); return join(from, hit.sort((a, b) => a.length - b.length)[0]); };
// Part of a recording: where from, how long, and how fast it runs.
function take(name, at, long, {speed = 1, low = 0, high = 30, stereo = false} = {}) {
  const chain = [`aresample=${RATE}`, `asetrate=${Math.round(RATE * speed)}`, `aresample=${RATE}`, `highpass=f=${high}`, ...(low ? [`lowpass=f=${low}`, `lowpass=f=${low}`] : [])];
  const b = execFileSync('ffmpeg', ['-v', 'error', '-threads', '1', '-ss', Math.max(0, at - .004), '-t', long * speed, '-i', find(name), '-af', chain.join(','), '-ac', stereo ? 2 : 1, '-ar', RATE, '-f', 'f32le', '-'], {maxBuffer:1 << 28});
  return new Float32Array(b.buffer.slice(b.byteOffset, b.byteOffset + (b.length & ~3)));
}
const top = a => a.reduce((m, x) => Math.max(m, Math.abs(x)), 1e-9);
// One sound: its layers, each brought to the same height, then its own gain and
// delay; `drive` is how hard the recorder is pushed.
function build(layers, long, drive, squeeze = .12, tail = .35) {
  const a = new Float32Array(Math.round(long * RATE));
  for (const [name, at, {gain = 1, delay = 0, ...how} = {}] of layers) {
    const b = take(name, at, long - delay, how), g = gain / top(b.subarray(0, Math.round(.5 * RATE))), o = Math.round(delay * RATE);
    for (let i = 0; i < b.length && i + o < a.length; i++) a[i + o] += b[i] * g;
  }
  // The recorder holds the first jump down, so that what follows it is heard.
  let hold = 0; const t = top(a), fall = Math.exp(-1 / (.045 * RATE));
  for (let i = 0; i < a.length; i++) { const x = a[i] / t; hold = Math.max(Math.abs(x), hold * fall); a[i] = Math.tanh(x / (.045 + hold) ** squeeze * drive); }
  const m = top(a), n = a.length, fade = n * tail;
  for (let i = 0; i < n; i++) { const u = Math.min(1, (n - i) / fade); a[i] *= .92 / m * u * u * (3 - 2 * u) * Math.min(1, i / 40); }
  return a;
}
const each = (list, long, drive, more = () => [], squeeze) => list.map(([name, at, how], i) => [[[name, at, how], ...more(i)], long, drive, squeeze]);
const AK = 'C_28P', AK2 = 'C_31P', AR = 'D_32P', SKS = 'U_14P', PK = 'M_21P', BIG = 'M_26P', FAR = 'W_29P';
const thump = (gain, speed = .5) => ['Single_heavy_explosions_1', .02, {speed, low:150, gain}];
const snap = (gain, speed = .55) => [BIG, 1.13, {speed, gain}];
// The valley answering a rifle, and the push of its muzzle.
const answer = (i, gain, speed = 1) => [['Distant_rifle_shot','Rifle_shot_at_some'][i % 2], [.69,.01][i % 2], {gain, speed:speed * (.94 + .04 * (i % 4)), delay:.012, low:3800}];
const push = (gain, speed) => ['Grenade_explodes', .03, {speed, low:420, gain}];
const debris = (at, gain, delay) => ['Falling_rock_dirt', at, {gain, delay, high:120}];

const SHOTS = {
  rifle: each([[AK,.60],[AK,3.22],[AK,6.01],[AK,9.12],[SKS,3.54],[SKS,10.20],[AR,.69],[AR,5.64]], 1.5, 1.1, i => [push(.45, 1.7 + .05 * i), answer(i, .24)], .42),
  machine: each([[PK,1.02],[PK,5.01],[PK,9.15],[PK,14.13],[SKS,6.75,{speed:.86}],[SKS,13.28,{speed:.84}]], 1.6, 1.15, i => [push(.6, 1.35 + .05 * i), answer(i, .3, .88)], .42),
  heavy: each([[BIG,1.13,{speed:.8}],[BIG,6.10,{speed:.78}],[BIG,10.74,{speed:.8}],[FAR,.57,{speed:.74}]], 2.0, 1.15, i => [push(.8, 1 + .06 * i), answer(i, .36, .7)], .4),
  cannon: each([[FAR,.57,{speed:.6}],[FAR,5.66,{speed:.58}],[BIG,6.10,{speed:.55}],[BIG,10.74,{speed:.57}]], 2.6, 1.2, i => [push(1, .72 + .05 * i), thump(.35, .8), answer(i, .4, .6)], .36),
  main: each([['6_inch_navel',.23],['8_inch_navel',40.92]], 5.5, 1.5, () => [snap(.8, .4), thump(.9)]),
  farGun: each([['Distant_rifle_shot',.13],['Rifle_shot_at_some',.01],['Distant_rifle_shot',.13,{speed:.88}],['Rifle_shot_at_some',.01,{speed:.85}],[AK2,.33,{low:1700}],[FAR,.57,{low:1400}]], 1.9, 1.2),
  launch: each([['Bazooka_shot.',.01],['Bazooka_shooting',1.34],['Bazooka_shooting',6.18]], 2.8, 1.3, () => [snap(.45, .6)]),
  flare: each([['Flare_gun_fires.',.08]], 2.6, 1.1),
  blast: [
    ...each([['Dynamite',.05],['EXPLReal_Explosion_good',.09],['Large_explosion_with_debris',.04],['R09-48',1.14],['Land_explosion',.01],['R30-06',3.16]], 4.4, 1.25, i => [snap(.7, .5 + .03 * i), thump(.8, .5 + .04 * i), debris(20.01 - i * 2, .22, .9)])],
  huge: each([['R09-52',.42],['R30-07',40.13],['R30-01',14.26]], 8.5, 1.3, i => [snap(.8, .36), thump(1, .38 + .04 * i), ['Large_explosion_with_debris',.04,{gain:.7,speed:.8}], debris(4 + i * 9, .3, 1.3)]),
  pop: each([['Grenade_explodes',.03],['Explosion_with_falling',.01],['Heavy_sharp_explosion',.03],['G33-03',4.71],['G33-03',7.89]], 2.4, 1.25, () => [snap(.6, .7), thump(.45, .8)]),
  // Coming in, cut where it strikes; and what it threw up raining down after.
  incoming: [['G33-14',17.05],['G33-14',31.55],['G33-14',57.05],['G33-14',43.7]].map(([name, at]) => [[[name, at]], 1.75, 1.1, .25, .03]),
  rain: each([['Falling_rock_dirt',4.2],['Falling_rock_dirt',11.5],['Falling_rock_dirt',18.4]], 3.2, 1.2),
  crack: each([2.37,3.00,3.59,4.20,4.78,5.37].map(at => ['receiving_end_of_a_50', at]), .5, 1.1),
  whizz: each([['Bullets_flying_overhead',8.54],['Bullets_flying_overhead',9.34],['Bullets_flying_overhead',5.14]], .7, 1.2),
  whine: each([['Rifle_ricochets',1.78],['Rifle_ricochets',3.61],['Rifle_ricochets',5.18],['Rifle_ricochets',9.65],['Rifle_ricochets',.19]], 1.2, 1.2),
  // Struck: earth and stone, plate, a man.
  snow: each([['Body_falls_in_hard',10.66,{speed:1.5}],['Body_falls_in_hard',22.55,{speed:1.6}],['Body_falls_in_hard',24.20,{speed:1.5}],['Body_falls_in_hard',5.04,{speed:1.7}]], .4, 2.2),
  stone: each([['Heavy_stone',.21,{speed:1.7}],['Heavy_stone',2.64,{speed:1.6}],['Heavy_stone',4.54,{speed:1.8}],['Heavy_stone',7.17,{speed:1.7}]], .55, 1.2),
  metal: each([2.48,3.20,3.84,4.53,6.78].map(at => ['gun_bullet_impacts', at]), .45, 1.2, i => [['Heavy_stone',[.21,2.64,4.54,6.65,7.17][i],{speed:2.6,gain:.7}]]),
  hit: each([[1.60],[3.50],[4.98],[6.95],[8.87]].map(([at]) => ['Soft_Punches', at]), .4, 1.4, i => [['Padded_Punches',[1.45,4.68,4.94,6.85,8.60][i],{gain:.6}]]),
  fall: each([['Body_falls_in_hard',5.04],['Body_falls_in_hard',10.66],['Body_falls_in_hard',16.59],['Body_falls_in_hard',22.42]], 1.1, 1.6)
};
const gap = Math.round(.12 * RATE), index = {shots:{}, beds:{}};
function encode(file, channels, rate) {
  const n = channels[0].length, all = new Float32Array(n * channels.length);
  channels.forEach((c, k) => { for (let i = 0; i < n; i++) all[i * channels.length + k] = c[i]; });
  execFileSync('ffmpeg', ['-v', 'error', '-y', '-f', 'f32le', '-ar', RATE, '-ac', channels.length, '-i', '-', '-c:a', 'aac', '-b:a', rate, out + file], {input:Buffer.from(all.buffer)});
}
mkdirSync(out, {recursive:true});
{
  const parts = []; let at = gap;
  for (const [name, list] of Object.entries(SHOTS)) index.shots[name] = list.map(([layers, long, drive, squeeze, tail]) => {
    const a = build(layers, long, drive, squeeze, tail), place = [+(at / RATE).toFixed(5), long]; parts.push([a, at]); at += a.length + gap; return place;
  });
  const all = new Float32Array(at); for (const [a, o] of parts) all.set(a, o);
  encode('shots.m4a', [all], '96k'); console.log(`shots.m4a ${(at / RATE).toFixed(0)} s, ${parts.length} sounds`);
}
// Loops: the end runs into the beginning. A little of each side is kept beyond
// the cut, so that it does not matter where exactly a decoder begins.
{
  const over = Math.round(1.5 * RATE), pad = Math.round(.25 * RATE);
  const BEDS = {wind:[['Jim_Cook',3],['Jim_Cook',37],30,.16,{high:35}], aloft:[['good_rumble',2],['good_rumble',29],22,.15,{high:45}], front:[['Distant_cannon_fire',3.3],['Bombardment_with_distant',8],26,.13,{low:900}], fire:[['Heavy_fire_crackle',.3],['Heavy_fire_crackle',1.2],8,.17,{high:60}],
    // Engines: standing, a heavy truck at a steady pace, and what runs on tracks.
    idle:[['Truck_Idling_and_Stop',24.5],['Truck_Idling_and_Stop',26],8,.16,{high:28}], diesel:[['Steady_Army_Truck',38.5],['Steady_Army_Truck',47],12,.17,{high:32}],
    tracks:[['Tanks_Close_Up',148],['Tanks_Close_Up',163],13,.17,{high:32}]};
  const L = [], R = []; let at = 0;
  for (const [name, [a, b, long, loud, how]] of Object.entries(BEDS)) {
    const n = Math.round(long * RATE);
    const two = [a, b].map(([file, t]) => {
      const raw = take(file, t, long + 1.6, how), c = raw.slice(0, n);
      for (let i = 0; i < over; i++) { const u = i / over; c[i] = raw[i] * Math.sqrt(u) + (raw[n + i] || 0) * Math.sqrt(1 - u); }
      let s = 0; for (const x of c) s += x * x; const g = loud / Math.sqrt(s / n); return c.map(x => Math.tanh(x * g * 1.05) / 1.05);
    });
    [L, R].forEach((list, k) => list.push(two[k].slice(n - pad), two[k], two[k].slice(0, pad)));
    index.beds[name] = [+((at + pad) / RATE).toFixed(5), long]; at += n + 2 * pad;
  }
  const join_ = list => { const all = new Float32Array(at); let o = 0; for (const a of list) { all.set(a, o); o += a.length; } return all; };
  encode('beds.m4a', [join_(L), join_(R)], '112k'); console.log(`beds.m4a ${(at / RATE).toFixed(0)} s`);
}
writeFileSync(out + 'index.json', JSON.stringify(index));
