// Joins src/*.js and what the engine made in data/ into models.js, then packs template.html, three.js and the models
// into caligo-tempestas.html, one page that opens straight from disk.
import {existsSync, readdirSync, readFileSync, writeFileSync} from 'node:fs';

const at   = path => new URL(path, import.meta.url);
const read = path => readFileSync(at(path), 'utf8');

const desert = !process.argv.includes('--valley-only');
const has = path => existsSync(at(path));
const publicAssets = [
	'data/desert.json',
	'data/desert-dust.json',
	'data/desert-captions.json',
	'data/desert-public-kit.json',
	'data/desert-public-audio.json',
	'asset-credits.html',
];
const absent = desert ? publicAssets.filter(path => !has(path)) : [];
if (absent.length)
	throw Error('Missing public desert assets: ' + absent.join(', '));

const files = readdirSync(at('src/')).filter(f => f.endsWith('.js') && f !== '06a_fitted_infantry.js' && (desert || !/^4[345]/.test(f))).sort();
const fires = readdirSync(at('data/')).filter(f => f.startsWith('fire-')).sort();
const music = ['after.m4a', 'battle.m4a', 'march.m4a'].filter(f => has('music/' + f));
const desertAudio = desert ? JSON.parse(read('data/desert-public-audio.json')) : null;
const captions = desert ? JSON.parse(read('data/desert-captions.json')) : {};
for (const [id, cue] of Object.entries(captions)) {
	if (Object.keys(cue).sort().join(',') !== 'en,long,who,zh' || !Number.isFinite(cue.long) || cue.long <= 0)
		throw Error('Invalid public subtitle: ' + id);
}
const models = [
  '// Made by build.mjs from src/*.js. Edit those files instead.',
  "(function (root) {\n  'use strict';\n  const REGISTRY = {};",
  `  REGISTRY.fireData = {${fires.map(f => `"${f.slice(5, -5)}":${read('data/' + f)}`).join(',\n')}};`,
  ...(desert ? [
    `  REGISTRY.desertData = {ground:${read('data/desert.json')},dust:${read('data/desert-dust.json')},radio:${JSON.stringify(captions)}};`,
    `  REGISTRY.desertKitData = ${read('data/desert-public-kit.json')};`,
    `  REGISTRY.desertSounds = ${JSON.stringify(desertAudio.env)};`,
    `  REGISTRY.desertRoad = ${JSON.stringify(desertAudio.road)};`,
  ] : []),
  `  REGISTRY.soldierData = ${read('data/soldier.json')};`,
  `  REGISTRY.motionData = ${read('data/motion.json')};`,
  `  REGISTRY.musicData = {${music.map(f => `${f.split('.')[0]}:"${readFileSync(at('music/' + f)).toString('base64')}"`).join(',\n')}};`,
  `  REGISTRY.soundData = ${existsSync(at('sounds/index.json')) ? `{index:${read('sounds/index.json')},${['shots','beds'].map(f => `${f}:"${readFileSync(at(`sounds/${f}.m4a`)).toString('base64')}"`).join(',')}}` : 'null'};`,
  ...files.map(f => `// === ${f} ===\n${read('src/' + f)}`),
  '  root.CaligoModels = REGISTRY;\n})(globalThis);\n'
].join('\n');
const fitting = has('data/soldier-base.json') && has('src/06a_fitted_infantry.js')
	? `  REGISTRY.soldierBase = ${read('data/soldier-base.json')};\n${read('src/06a_fitted_infantry.js')}\n`
	: '';
writeFileSync(at('models.js'), models.replace('  root.CaligoModels = REGISTRY;', () => fitting + '  root.CaligoModels = REGISTRY;'));

function inline(html, marker, ...scripts) {
  const parts = html.split(marker);
  if (parts.length !== 2) throw Error('Expected exactly one ' + marker);
  // "<\/script" means the same to JavaScript and does not end the element.
  return parts.join(scripts.map(s => `<script>\n${s.replace(/<\/script/gi, '<\\/script')}\n</script>`).join('\n'));
}

let page = read('template.html').replace('<!-- asset-credits -->', () => desert ? read('asset-credits.html') : '');
if (!desert)
	page = page.replace(/^.*<button class="film" type="button" data-scene="desert".*\n/m, '');
for (const film of desert ? ['valley', 'desert'] : ['valley']) {
	const cover = `data/cover-${film}.jpg`;
	const tag   = `<img alt="" src="<!-- cover:${film} -->">`;
	page = has(cover)
		? page.replace(`<!-- cover:${film} -->`, () => `data:image/jpeg;base64,${readFileSync(at(cover)).toString('base64')}`)
		: page.replace(tag, '');
}
page = inline(page, '<!-- game-modeling -->', read('modeling/build.js'), models);
page = inline(page, '<script src="./vendor/three.js"></script>', read('vendor/three.js'));
writeFileSync(at('caligo-tempestas.html'), page);
console.log(`Built caligo-tempestas.html from ${files.length} modules, ${(page.length / 1e6).toFixed(1)} MB${music.length ? ', music: ' + music.join(', ') : ''}.`);
