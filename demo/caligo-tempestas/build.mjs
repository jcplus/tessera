// Joins src/*.js and what the engine made in data/ into models.js, then packs template.html, three.js and the models
// into caligo-tempestas.html, one page that opens straight from disk.
import {existsSync, readdirSync, readFileSync, writeFileSync} from 'node:fs';

const at   = path => new URL(path, import.meta.url);
const read = path => readFileSync(at(path), 'utf8');

const files  = readdirSync(at('src/')).filter(f => f.endsWith('.js')).sort();
const fires  = readdirSync(at('data/')).filter(f => f.startsWith('fire-')).sort();
// music/march.* before the ambush, music/battle.* while it lasts, music/after.* when it is over.
const tunes  = existsSync(at('music/')) ? readdirSync(at('music/')).filter(f => /^(march|battle|after)\.(mp3|m4a|ogg|opus|wav)$/.test(f)).sort() : [];
const models = [
  '// Made by build.mjs from src/*.js. Edit those files instead.',
  "(function (root) {\n  'use strict';\n  const REGISTRY = {};",
  `  REGISTRY.fireData = {${fires.map(f => `"${f.slice(5, -5)}":${read('data/' + f)}`).join(',\n')}};`,
  `  REGISTRY.soldierData = ${read('data/soldier.json')};`,
  `  REGISTRY.motionData = ${read('data/motion.json')};`,
  `  REGISTRY.musicData = {${tunes.map(f => `${f.split('.')[0]}:"${readFileSync(at('music/' + f)).toString('base64')}"`).join(',\n')}};`,
  `  REGISTRY.soundData = ${existsSync(at('sounds/index.json')) ? `{index:${read('sounds/index.json')},${['shots','beds'].map(f => `${f}:"${readFileSync(at(`sounds/${f}.m4a`)).toString('base64')}"`).join(',')}}` : 'null'};`,
  ...files.map(f => `// === ${f} ===\n${read('src/' + f)}`),
  '  root.CaligoModels = REGISTRY;\n})(globalThis);\n'
].join('\n');
writeFileSync(at('models.js'), models);

function inline(html, marker, ...scripts) {
  const parts = html.split(marker);
  if (parts.length !== 2) throw Error('Expected exactly one ' + marker);
  // "<\/script" means the same to JavaScript and does not end the element.
  return parts.join(scripts.map(s => `<script>\n${s.replace(/<\/script/gi, '<\\/script')}\n</script>`).join('\n'));
}

let page = read('template.html');
page = inline(page, '<!-- game-modeling -->', read('modeling/build.js'), models);
page = inline(page, '<script src="./vendor/three.js"></script>', read('vendor/three.js'));
writeFileSync(at('caligo-tempestas.html'), page);
console.log(`Built caligo-tempestas.html from ${files.length} modules, ${(page.length / 1e6).toFixed(1)} MB${tunes.length ? ', music: ' + tunes.join(', ') : ''}.`);
