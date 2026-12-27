// Plays a page frame by frame in a browser of its own and writes the film.
//   node tools/film/capture.mjs <page> <job.js> <out.mp4> [key=value ...]
// needs playwright, Chrome and ffmpeg. `still=1.5,3` writes those seconds as pictures instead.
import {createServer} from 'node:http';
import {createReadStream, readFileSync, writeFileSync, statSync} from 'node:fs';
import {spawn, execSync} from 'node:child_process';
import {createRequire} from 'node:module';
import {extname, join, normalize} from 'node:path';

const root = new URL('../../', import.meta.url).pathname;
const [page, job, out, ...rest] = process.argv.slice(2);
const opt = Object.fromEntries(rest.map(s => s.split(/=(.*)/s).slice(0, 2)));
const {chromium} = createRequire(execSync('npm root -g').toString().trim() + '/')('playwright');
const type = {'.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.json': 'application/json', '.m4a': 'audio/mp4', '.jpg': 'image/jpeg'};
const fps = Number(opt.fps) || 60, stills = opt.still !== undefined;
let ff, count = 0, sound = 0;
if (!stills) {
  ff = spawn('nice', ['-n', '15', 'ffmpeg', '-v', 'error', '-y', '-f', 'mjpeg', '-framerate', String(fps), '-i', '-', '-c:v', 'h264_videotoolbox', '-b:v', opt.rate || '45M', '-profile:v', 'high',
    '-vf', 'scale=in_range=pc:out_range=tv:in_color_matrix=bt601:out_color_matrix=bt709,format=yuv420p', '-colorspace', 'bt709', '-color_primaries', 'bt709', '-color_trc', 'bt709', '-color_range', 'tv', out], {stdio: ['pipe', 'inherit', 'inherit']});
}
const server = createServer(async (q, r) => {
  const path = decodeURIComponent(q.url.split('?')[0]);
  if (q.method === 'POST') {
    const parts = []; for await (const c of q) parts.push(c);
    const body = Buffer.concat(parts);
    if (path === '/film/sound') { writeFileSync(out.replace(/\.\w+$/, '.wav'), body); sound = 1; }
    else if (stills) writeFileSync(out.replace(/(\.\w+)?$/, `-${String(count++).padStart(2, '0')}.jpg`), body);
    else { count++; if (!ff.stdin.write(body)) await new Promise(go => ff.stdin.once('drain', go)); }
    return r.end();
  }
  const file = path.startsWith('/clips/') && opt.clips ? normalize(join(opt.clips, path.slice(7))) : normalize(join(root, path));
  try { if (!file.startsWith(root) && !(opt.clips && file.startsWith(normalize(opt.clips)))) throw 0; const s = statSync(file); r.writeHead(200, {'content-type': type[extname(file)] || 'application/octet-stream', 'content-length': s.size}); createReadStream(file).pipe(r); }
  catch { r.writeHead(404); r.end(); }
});
await new Promise(go => server.listen(0, '127.0.0.1', go));
const browser = await chromium.launch({channel: 'chrome', headless: true, args: ['--use-angle=metal', '--enable-gpu', '--ignore-gpu-blocklist', '--disable-background-timer-throttling', '--disable-renderer-backgrounding']});
let failed = 0;
try {
  const tab = await browser.newPage({viewport: {width: 1920, height: 1080}, deviceScaleFactor: Number(opt.dpr) || 1});
  tab.setDefaultTimeout(0);
  tab.on('pageerror', e => { failed = 1; console.error('PAGE', e.stack || e.message); });
  tab.on('console', m => { if (m.type() === 'error' || /^film:/.test(m.text())) console.log(m.text()); });
  await tab.addInitScript(readFileSync(new URL('./clock.js', import.meta.url), 'utf8'));
  await tab.addInitScript(o => { window.FILM.opt = o; }, {...opt, fps, stills: stills ? opt.still.split(',').map(Number) : null});
  const start = Date.now();
  await tab.goto(`http://127.0.0.1:${server.address().port}/${page}`);
  await tab.addScriptTag({content: readFileSync(job, 'utf8')});
  await tab.evaluate(() => window.FILM.run());
  console.log(`${count} pictures in ${((Date.now() - start) / 1000).toFixed(0)} s${sound ? ', with sound' : ''}`);
} catch (e) { failed = 1; console.error(e.message); }
await browser.close(); server.close();
if (ff) { ff.stdin.end(); await new Promise(go => ff.on('close', go)); }
process.exit(failed);
