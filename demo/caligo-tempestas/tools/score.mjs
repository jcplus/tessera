// Writes the score of the film as a MIDI file: node tools/score.mjs
// Three pieces lie one after another on one timeline (seconds): the march at 0,
// the battle at 80, what is left of it at 190. GarageBand picks its own
// orchestra for the tracks when it opens the file.
import { writeFileSync, mkdirSync } from 'node:fs';
const here = f => new URL('../music/' + f, import.meta.url);

let seed = 7; const rnd = () => (seed = seed * 16807 % 2147483647) / 2147483647;
const N = {C:0,D:2,E:4,F:5,G:7,A:9,B:11};
const key = s => { const [, l, a, o] = /^([A-G])([#b]?)(-?\d)$/.exec(s); return N[l] + (a === '#' ? 1 : a === 'b' ? -1 : 0) + 12 * (+o + 1); };
const tracks = {
  low:{name:'Low strings',prog:48}, high:{name:'High strings',prog:48}, horns:{name:'Horns',prog:60}, bones:{name:'Trombones',prog:57},
  tuba:{name:'Tuba',prog:58}, brass:{name:'Full brass',prog:61}, trumpets:{name:'Trumpets',prog:56}, choir:{name:'Choir',prog:52}, drums:{name:'Drums',prog:47}, taiko:{name:'More drums',prog:47}
};
for (const t of Object.values(tracks)) { t.notes = []; t.level = []; }
// Nobody plays exactly on the beat, or twice as loud.
const put = (who, at, long, what, loud, loose = .012) => {
  for (const n of [what].flat()) tracks[who].notes.push([Math.max(0, at + (rnd() - .5) * 2 * loose), long, typeof n === 'string' ? key(n) : n, Math.max(1, Math.min(127, Math.round(loud + (rnd() - .5) * 9)))]);
};
// Swells: the expression of a part, from one level to the next.
const swell = (who, a, b, from, to) => { for (let i = 0; i <= 24; i++) tracks[who].level.push([a + (b - a) * i / 24, Math.round(from + (to - from) * i / 24)]); };

const DRUM = {casa:36, soft:35, snare:37, field:40, roll:33, tom:[41,43,45], taiko:[47,48,50], crash:49, rise:46, tam:55, rub:56, gong:71, rail:77, china:32};
const CHORD = {Dm:['D','F','A'],F:['F','A','C'],Bb:['Bb','D','F'],C:['C','E','G'],Gm:['G','Bb','D'],A:['A','C#','E'],Fm:['F','Ab','C'],Db:['Db','F','Ab'],Ab:['Ab','C','Eb'],Eb:['Eb','G','Bb'],Bbm:['Bb','Db','F'],Cj:['C','E','G']};
const spell = (c, o) => CHORD[c].map((n, i, all) => { let k = key(n + o); while (i && k < key(all[0] + o)) k += 12; return k; });
const root = (c, o) => key(CHORD[c][0] + o);

// The theme: eight bars, [note, beats].
const THEME = [['D4',1.5],['E4',.5],['F4',2], ['A4',3],['G4',1], ['Bb4',1.5],['A4',.5],['F4',2], ['G4',2],['E4',2],
  ['D4',1.5],['E4',.5],['F4',2], ['C5',3],['Bb4',1], ['A4',1.5],['G4',.5],['F4',1],['E4',1], ['D4',4]];
const UNDER = ['Dm','Dm','Bb','C','Dm','F','A','Dm'];
const sing = (who, at, beat, loud, up = 0, stretch = 1, list = THEME) => { let t = at; for (const [n, d] of list) { put(who, t, d * stretch * beat * .97, key(n) + up, loud, .018); t += d * stretch * beat; } return t; };

/* 1. The march, 66 s: 20 bars of 3.3 s. Cold, slow, something is waiting. */
{
  const beat = .825, bar = 4 * beat, B = n => n * bar;
  const way = ['Dm','Dm','Dm','Bb','Dm','Dm','Bb','C','Dm','F','A','Dm','Gm','Dm','Bb','A','Dm','Bb','Gm','A'];
  way.forEach((c, i) => {
    const t = B(i), grow = i / 19;
    put('low', t, bar * 1.02, [root(c, 1), root(c, 2)], 46 + 34 * grow);
    if (i >= 2) put('tuba', t, bar * .95, root(c, 1), 38 + 40 * grow);
    // A heart, then a tread, then drums.
    put('drums', t, 1, DRUM.casa, 58 + 45 * grow); put('drums', t + .36 * beat, 1, DRUM.soft, 34 + 30 * grow);
    if (i >= 4) for (const [q, k, v] of [[1.5,0,50],[2,0,72],[3,1,58],[3.5,2,46]]) put('taiko', t + q * beat, .8, DRUM.taiko[k], v + 40 * grow);
    // The strings begin to walk.
    if (i >= 4) for (let k = 0; k < 8; k++) { const [a, b, d] = spell(c, 3); put('low', t + k * beat / 2, beat * .3, [a, b, a, d, a, b, d, b][k], (k % 4 ? 50 : 68) + 34 * grow); }
    if (i >= 12) for (let k = 0; k < 16; k++) { const [a, b, d] = spell(c, 4); put('high', t + k * beat / 4, beat * .16, [a, d, b, d][k % 4], (k % 4 ? 42 : 60) + 36 * grow); }
    if (i >= 12) put('choir', t, bar * 1.02, spell(c, 3), 50 + 45 * grow);
    if (i >= 16) { put('bones', t, bar * .9, [root(c, 2), root(c, 2) + 7], 84 + 6 * (i - 16)); put('drums', t + 2 * beat, 1, DRUM.field, 80); }
  });
  for (const n of ['A5','Bb5']) put('high', B(1), B(3), n, 26);
  swell('high', B(1), B(3.9), 20, 74); swell('high', B(3.9), B(4), 74, 90);
  sing('horns', B(4), beat, 76); sing('horns', B(12), beat, 92, 0, 1, THEME.slice(0, 12)); sing('trumpets', B(12), beat, 66, 12, 1, THEME.slice(0, 12));
  put('horns', B(16), bar, ['D4','A4'], 100); put('horns', B(17), bar, ['Bb3','F4'], 104); put('horns', B(18), bar, ['Bb3','G4'], 108); put('horns', B(19), bar * .8, ['C#4','A4'], 114);
  for (const [n, q] of [[8,0],[12,0],[16,0]]) { put('drums', B(n) - 2, 2, DRUM.rise, 62 + n * 2); put('drums', B(n) + q, 2, DRUM.crash, 60 + 2.4 * n); }
  put('drums', B(18), bar * 1.8, DRUM.roll, 74); put('drums', B(19.7), 2, DRUM.tam, 60);
  for (let k = 0; k < 8; k++) put('taiko', B(19) + k * beat * .4, .5, DRUM.taiko[k % 3], 70 + 6 * k);
}

/* 2. The battle, from 80. The first charge goes off at 2.6 s; the ammunition
      at 38.4, the tank at 55.5; the last shots about 86. 144 beats a minute. */
{
  const O = 80, S = O + 2.6, beat = .416667, bar = 4 * beat, B = n => S + n * bar;
  // Held breath.
  put('high', O, 2.55, ['D5','Eb5','A5'], 60); swell('high', O, O + 2.5, 24, 120); swell('high', O + 2.55, O + 2.6, 120, 104);
  put('drums', O + .6, 2, DRUM.rise, 96); put('drums', O + .1, 2.4, DRUM.rub, 60);
  const blow = (t, c = 'Dm', v = 122) => {
    put('drums', t, 3, [DRUM.casa, DRUM.crash, DRUM.tam], v, .004); put('taiko', t, 2, DRUM.taiko, v, .008);
    put('bones', t, 1.4, [root(c, 1), root(c, 2), root(c, 2) + 7], v, .006); put('tuba', t, 1.6, root(c, 1), v); put('brass', t, 1.1, spell(c, 3), v, .006); put('low', t, 1.4, [root(c, 1), root(c, 2)], v);
  };
  // Three, three, two: the engine under everything.
  const drive = (n, c, v, top) => {
    const t = B(n), [a, b, d] = spell(c, 3), run = [a, a, b, a, a, d, a, b, a, a, d, a, b, a, d, b];
    for (let k = 0; k < 16; k++) { const hard = [0,3,6,8,11,14].includes(k); put('low', t + k * beat / 4, beat * .17, k % 8 ? run[k] : [run[k], a - 12], hard ? v : v - 26); if (top) put('high', t + k * beat / 4, beat * .16, run[k] + 12, (hard ? v : v - 26) - 8); }
    for (const [q, k, w] of [[0,0,0],[.75,1,-22],[1.5,0,-8],[2,2,-26],[2.75,1,-18],[3,0,-6],[3.5,2,-20],[3.75,2,-24]]) put('taiko', t + q * beat, .6, DRUM.taiko[k], v + 8 + w);
    put('drums', t, 1, DRUM.casa, v + 6); put('drums', t + 1.5 * beat, 1, DRUM.casa, v - 12); put('drums', t + 3 * beat, 1, DRUM.casa, v - 6);
    for (const q of [1, 3]) put('drums', t + q * beat, .5, DRUM.field, v - 10);
    for (let k = 0; k < 8; k++) if (rnd() < .6) put('drums', t + (k + .5) * beat / 2, .3, DRUM.snare, v - 48 + 14 * rnd());
    put('tuba', t, beat * 1.3, root(c, 1), v - 8); put('tuba', t + 1.5 * beat, beat * 1.2, root(c, 1), v - 18); put('tuba', t + 3 * beat, beat * .9, root(c, 1), v - 14);
  };
  const stab = (n, c, v) => { for (const [q, l] of [[0,.5],[1.5,.4],[3,.35]]) { put('bones', B(n) + q * beat, l * beat, [root(c, 2), root(c, 2) + 7, root(c, 3)], v); put('brass', B(n) + q * beat, l * beat, spell(c, 3), v - 14); } };
  const fill = (n, v) => { for (let k = 0; k < 8; k++) put('taiko', B(n) + (2 + k / 4) * beat, .4, k % 2 ? DRUM.tom[k % 3] : DRUM.taiko[k % 3], v - 24 + 4 * k); };

  blow(B(0));
  ['Dm','Dm','Bb','A','Dm','Dm'].forEach((c, i) => { drive(i, c, 88 + 2 * i, i > 2); if (i > 1) stab(i, c, 92 + 2 * i); }); fill(5, 112);
  // The theme, broad, in the horns; two bars of drums to each of its own.
  UNDER.forEach((c, i) => { for (const k of [0, 1]) { drive(6 + 2 * i + k, c, 94 + (i > 3 ? 6 : 0), i > 3 || k); if (k) stab(6 + 2 * i + k, c, 92); } if (i > 3) put('choir', B(6 + 2 * i), 2 * bar, spell(c, 3), 92); });
  put('drums', B(6), 2, DRUM.crash, 104); put('drums', B(14) - 2, 2, DRUM.rise, 96); put('drums', B(14), 2, DRUM.crash, 110);
  sing('horns', B(6), beat, 108, 0, 2); sing('trumpets', B(14), beat, 88, 12, 2, THEME.slice(10));
  // 38.4: the ammunition. Three half steps up, and quicker in its speech.
  blow(B(21.5), 'Dm'); put('drums', B(21.5), 3, DRUM.gong, 116);
  ['Fm','Fm','Db','Eb','Fm','Ab','Cj','Fm'].forEach((c, i) => { drive(22 + i, c, 104, 1); stab(22 + i, c, 100); put('choir', B(22 + i), bar, spell(c, 3).concat(root(c, 4)), 104); });
  put('drums', B(22), 2, DRUM.china, 110); put('drums', B(26), 2, DRUM.crash, 112);
  sing('horns', B(22), beat, 114, 3); sing('trumpets', B(22), beat, 104, 15);
  for (const [n, c] of [[30,'Bbm'],[31,'Cj']]) { drive(n, c, 108, 1); stab(n, c, 108); fill(n, 118); put('choir', B(n), n === 31 ? .7 * bar : bar, spell(c, 4), 108); }
  put('drums', B(30), 1.7 * bar, DRUM.roll, 100);
  // 55.5: the tank. Then the ears ring: voices, a heart, one high string.
  blow(B(31.74), 'Dm', 127); put('drums', B(31.74), 4, [DRUM.gong, DRUM.rail], 120);
  for (const [n, c] of [[32.6,'Dm'],[34,'Bb']]) { put('choir', B(n), 1.5 * bar, spell(c, 4), 70); put('low', B(n), 1.4 * bar, [root(c, 1), root(c, 2)], 62); }
  put('high', B(32.5), 3.2 * bar, ['A5','D6'], 34); for (let n = 33; n < 36; n += .5) { put('drums', B(n), 1, DRUM.casa, 54 + 14 * (n - 33)); put('drums', B(n) + .15, 1, DRUM.soft, 38 + 10 * (n - 33)); }
  put('drums', B(36) - 2, 2, DRUM.rise, 110); put('drums', B(35), bar, DRUM.roll, 92); fill(35, 118);
  // Everyone.
  put('drums', B(36), 2, [DRUM.crash, DRUM.tam], 118);
  UNDER.concat(['Bb','C','Dm','Bb','Gm','A']).forEach((c, i) => {
    const n = 36 + i; if (n > 49) return; drive(n, c, 108, 1); put('choir', B(n), bar, spell(c, 4).concat(root(c, 3)), 110); put('bones', B(n), bar * .92, [root(c, 2), root(c, 2) + 7, root(c, 3)], 106);
    if (i % 4 === 3) fill(n, 120); if (i % 4 === 0) put('drums', B(n), 2, DRUM.crash, 112);
  });
  sing('horns', B(36), beat, 118); sing('trumpets', B(36), beat, 112, 12); sing('brass', B(36), beat, 104);
  sing('horns', B(44), beat, 116, 0, 1, [['F4',2],['Bb4',2],['G4',2],['C5',2],['A4',4],['Bb4',3],['A4',1],['G4',2],['Bb4',2],['A4',4]]); sing('trumpets', B(44), beat, 108, 12, 1, [['F4',2],['Bb4',2],['G4',2],['C5',2],['A4',4],['Bb4',3],['A4',1],['G4',2],['Bb4',2],['A4',4]]);
  put('drums', B(48), 1.9 * bar, DRUM.roll, 104);
  blow(B(50), 'Dm', 120); put('low', B(50), 7, ['D1','D2','A2'], 84); put('choir', B(50), 5, ['D3','A3','D4'], 78); put('drums', B(50.5), 6, DRUM.rub, 50);
}

/* 3. After it, from 190: 66 s of snow falling on it. */
{
  const O = 190, beat = 1.03, bar = 4 * beat, B = n => O + n * bar;
  ['Dm','Bb','Gm','A','Dm','Bb','F','C','Dm','Gm','Bb','A','Dm','Gm','Dm','Dm'].forEach((c, i) => {
    const mid = i < 12 ? i / 12 : (16 - i) / 5;
    put('low', B(i), bar * 1.04, [root(c, 1), root(c, 2), root(c, 2) + 7], 44 + 26 * mid, .03);
    if (i >= 4) put('high', B(i), bar * 1.04, spell(c, 4), 36 + 34 * mid, .04);
    if (i >= 8 && i < 15) put('choir', B(i), bar * 1.02, spell(c, 3), 40 + 34 * mid, .05);
    if (i % 2 === 0) { put('drums', B(i), 2, DRUM.casa, 44 + 14 * mid); put('drums', B(i) + .4, 2, DRUM.soft, 28); }
  });
  const slow = [['A3',3],['G3',1],['F3',4],['Bb3',3],['A3',1],['E3',4]];
  sing('horns', B(0), beat, 58, 0, 1, slow);
  sing('high', B(4), beat, 66, 12, 1, [['D4',1.5],['E4',.5],['F4',2],['D4',4],['A4',3],['G4',1],['E4',4]]);
  sing('high', B(8), beat, 80, 12, 1, [['F4',2],['A4',2],['Bb4',3],['A4',1],['D5',3],['C5',1],['C#5',4]]);
  sing('horns', B(8), beat, 70, 0, 1, [['D4',4],['D4',4],['F4',4],['E4',4]]);
  sing('horns', B(12), beat, 54, 0, 1, [['A3',3],['F3',1],['G3',3],['E3',1],['D3',8]]);
  put('high', B(12), 4 * bar, 'D6', 24); put('drums', B(15), 5, DRUM.tam, 30);
}

const varlen = n => { const o = [n & 127]; while (n >>= 7) o.unshift(n & 127 | 128); return o; };
const chunk = (id, data) => [...Buffer.from(id), data.length >>> 24, data.length >>> 16 & 255, data.length >>> 8 & 255, data.length & 255, ...data];
const tick = s => Math.round(s * 960);
const body = [chunk('MTrk', [0,255,81,3,7,161,32, 0,255,47,0])];
Object.values(tracks).forEach((t, i) => {
  const ch = i < 9 ? i : i + 1, ev = [[0,0,[255,3,t.name.length,...Buffer.from(t.name)]],[0,1,[192|ch,t.prog]]];
  // The same key struck again ends the note before it.
  const last = new Map(); t.notes.sort((a, b) => a[0] - b[0]);
  for (const n of t.notes) { const p = last.get(n[2]); if (p && p[0] + p[1] > n[0] - .01) p[1] = Math.max(.02, n[0] - p[0] - .01); last.set(n[2], n); }
  for (const [s, l, k, v] of t.notes) ev.push([tick(s),3,[144|ch,k,v]],[tick(s + l),2,[128|ch,k,0]]);
  for (const [s, v] of t.level) ev.push([tick(s),1,[176|ch,11,v]]);
  ev.sort((a, b) => a[0] - b[0] || a[1] - b[1]);
  let at = 0; const out = []; for (const [s, , e] of ev) { out.push(...varlen(s - at), ...e); at = s; }
  body.push(chunk('MTrk', [...out, 0,255,47,0]));
});
mkdirSync(here(''), {recursive:true});
writeFileSync(here('caligo.mid'), Buffer.from([...chunk('MThd', [0,1,0,body.length,1,224]), ...body.flat()]));
const all = Object.values(tracks), n = all.reduce((s, t) => s + t.notes.length, 0);
console.log(`music/caligo.mid: ${n} notes, ${all.length} tracks, ${Math.max(...all.flatMap(t => t.notes.map(n => n[0] + n[1]))).toFixed(1)} s`);
