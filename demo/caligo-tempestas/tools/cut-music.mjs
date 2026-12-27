// Cuts the song exported from GarageBand into the three pieces the film plays:
// node tools/cut-music.mjs [music/caligo.m4a]
import { execFileSync, spawnSync } from 'node:child_process';
import { readdirSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
const dir = fileURLToPath(new URL('../music/', import.meta.url));
const from = process.argv[2] || dir + (readdirSync(dir).find(f => /^caligo\.(wav|aiff?|m4a|mp3)$/i.test(f)) ?? (() => { throw Error('Export the song from GarageBand to music/caligo first'); })());
for (const [name, at, long, fade] of [['march', 0, 72, 4], ['battle', 80, 97, 6], ['after', 190, 69, 6]]) {
  // One gain for the whole piece, so that its quiet stays quiet; only the peaks are held.
  const part = ['-ss', at, '-t', long, '-i', from], want = name === 'battle' ? -15 : -18;
  const heard = spawnSync('ffmpeg', ['-hide_banner', '-nostats', '-threads', '2', ...part, '-af', 'ebur128', '-f', 'null', '-'], {encoding:'utf8'}).stderr;
  const is = +/I:\s+(-?[\d.]+) LUFS(?![\s\S]*I:\s)/.exec(heard)[1], gain = (want - is).toFixed(1);
  execFileSync('ffmpeg', ['-v', 'error', '-y', '-threads', '2', ...part, '-af',
    `volume=${gain}dB,alimiter=limit=.8:attack=4:release=120:level=0,afade=t=out:st=${long - fade}:d=${fade}`, '-ar', '44100', '-c:a', 'aac', '-b:a', '112k', `${dir}${name}.m4a`]);
  console.log(`${name}: ${is} LUFS, ${gain} dB`);
}
console.log('music/march.m4a, music/battle.m4a, music/after.m4a');
