// One shot of the march at an even crawl, as much of it as `variant` says:
//   clay  shapes alone    lit  light and paint    air  mist and snow    final  the finished picture
FILM.run = async () => {
  const {variant, stills, fps} = FILM.opt, from = Number(FILM.opt.from) || 6.64, to = Number(FILM.opt.to) || 10.56, long = Number(FILM.opt.long) || 10;
  while (!window.loading) await new Promise(go => setTimeout(go, 20));
  await new Promise(go => { const end = loading.finish; loading.finish = async () => { await end(); FILM.hold(); go(); }; });
  await new Promise(go => setTimeout(go, 50));
  const C = __CALIGO__, T = THREE, gl = C.renderer, lens = C.lens, finished = lens.draw, bare = variant !== 'final';
  const clay = new T.MeshStandardMaterial({color: 0xb9bcbf, roughness: .8, side: T.DoubleSide});
  if (bare) lens.draw = (scene, cam) => {
    const fog = scene.fog, sky = scene.background, hid = [], tone = gl.toneMapping, light = scene.environmentIntensity;
    if (variant !== 'air') { scene.fog = new T.FogExp2(0xa3aab4, 1e-6); scene.background = new T.Color(variant === 'clay' ? 0xf1f1ef : 0xc4c9cf);
      scene.traverse(o => { if (!o.visible || !(o.isMesh || o.isPoints || o.isLine || o.isSprite)) return; const m = [o.material].flat()[0]; if (m.isShaderMaterial || m.transparent || o.isPoints || o.isSprite) { o.visible = false; hid.push(o); } }); }
    if (variant === 'clay') scene.overrideMaterial = clay;
    gl.toneMapping = T.ACESFilmicToneMapping;
    gl.setRenderTarget(null); gl.render(scene, cam);
    gl.toneMapping = tone; scene.overrideMaterial = null; scene.fog = fog; scene.background = sky; for (const o of hid) o.visible = true;
  };
  const picture = () => { const g = document.getElementById('gameCanvas'), pen = FILM.pen; pen.filter = bare ? 'none' : 'blur(.57px) contrast(.93) saturate(.82)'; pen.drawImage(g, 0, 0, 1920, 803); pen.filter = 'none'; };
  FILM.sheet.height = 804;
  FILM.step(0); while (C.filmTime < from - .3) FILM.step(1 / 30); while (C.filmTime < from) FILM.step(1 / 60);
  const n = Math.round(long * fps), rate = (to - from) / n;
  for (let k = 0; k < n; k++) { FILM.step(rate); if (stills && !stills.includes(k)) continue; picture(); await FILM.send(); }
  await FILM.done();
};
