// Speaks the script with the voice of the system and notes when each line falls.
//   node tools/film/voice.mjs <out dir> [voice] [words a minute]
import {readFileSync, writeFileSync, mkdirSync} from 'node:fs';
import {execFileSync as run} from 'node:child_process';
const [dir, voice = 'Tingting', rate = '205'] = process.argv.slice(2), GAP = .28;
mkdirSync(dir, {recursive: true});
let at = 0;
const plan = JSON.parse(readFileSync(new URL('./script.json', import.meta.url), 'utf8')).map(part => {
  let t = part.before;
  const lines = part.say.map((text, i) => {
    const raw = `${dir}/${part.id}-${i}.aiff`, wav = raw.replace('.aiff', '.wav');
    run('say', ['-v', voice, '-r', rate, '-o', raw, text]);
    run('ffmpeg', ['-v', 'error', '-y', '-i', raw, '-af', 'silenceremove=start_periods=1:start_threshold=-50dB,areverse,silenceremove=start_periods=1:start_threshold=-50dB,areverse', '-ar', '48000', '-ac', '1', wav]);
    const long = +run('ffprobe', ['-v', 'error', '-show_entries', 'format=duration', '-of', 'csv=p=0', wav]).toString(), line = {text, at: +t.toFixed(3), long, wav};
    t += long + GAP;
    return line;
  });
  const long = Math.round((t - GAP + part.after) * 60) / 60, out = {id: part.id, at: +at.toFixed(4), long, lines};
  at += long;
  return out;
});
writeFileSync(`${dir}/plan.json`, JSON.stringify(plan, null, 1));
for (const p of plan) console.log(p.id.padEnd(8), p.at.toFixed(1), p.long.toFixed(1), p.lines.map(l => l.at.toFixed(1)).join(' '));
console.log('all', at.toFixed(1));
