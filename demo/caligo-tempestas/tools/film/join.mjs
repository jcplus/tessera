// The talk and then the whole battle, as one film.
//   node tools/film/join.mjs <dir with intro.mp4, intro.wav, battle.mp4, battle.wav> <out.mp4>
import {execFileSync as run} from 'node:child_process';
const [dir, out] = process.argv.slice(2), read = {encoding: 'utf8'};
const long = f => parseFloat(run('ffprobe', ['-v', 'error', '-select_streams', 'v', '-show_entries', 'stream=duration', '-of', 'csv=p=0', f], read));
const a = long(dir + '/intro.mp4'), b = long(dir + '/battle.mp4');
// Each sound is made exactly as long as its picture; the battle, recorded louder, comes down to sit just above the talk.
const graph = [`[1:a]apad,atrim=0:${a},asetpts=N/SR/TB[s0]`, `[3:a]volume=-3.5dB,apad,atrim=0:${b},asetpts=N/SR/TB[s1]`,
  '[0:v]setsar=1[v0]', '[2:v]setsar=1[v1]', '[v0][s0][v1][s1]concat=n=2:v=1:a=1[v][s2]', '[s2]alimiter=limit=0.63:level=0:attack=2:release=60[s]'].join(';');
run('nice', ['-n', '10', 'ffmpeg', '-v', 'error', '-y', ...['intro.mp4', 'intro.wav', 'battle.mp4', 'battle.wav'].flatMap(f => ['-threads', '2', '-i', `${dir}/${f}`]), '-filter_complex', graph, '-map', '[v]', '-map', '[s]',
  '-c:v', 'h264_videotoolbox', '-profile:v', 'high', '-b:v', '16M', '-maxrate', '28M', '-bufsize', '32M', '-g', '120', '-pix_fmt', 'yuv420p', '-r', '60', '-color_primaries', 'bt709', '-color_trc', 'bt709', '-colorspace', 'bt709',
  '-c:a', 'aac', '-b:a', '320k', '-ar', '48000', '-metadata', 'title=雪谷伏击', '-movflags', '+faststart', out], {stdio: 'inherit'});
console.log(`${(a + b).toFixed(2)} s, the battle from ${a.toFixed(2)}`);
