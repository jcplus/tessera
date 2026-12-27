// The whole film as the page itself plays it, march and ambush.
FILM.ready = async () => {
  while (!window.loading) await new Promise(go => setTimeout(go, 20));
  await new Promise(go => { const end = loading.finish; loading.finish = async () => { await end(); FILM.hold(); go(); }; });
  await new Promise(go => setTimeout(go, 50));
  if (__CALIGO__.sfx.ctx !== FILM.audio) throw Error('The sound is not on the film clock.');
};
FILM.picture = () => {
  const g = document.getElementById('gameCanvas'), hud = document.getElementById('airHUD'), pen = FILM.pen;
  const h = g.clientHeight, y = Math.round((1080 - h) / 2);
  pen.fillStyle = '#000'; pen.fillRect(0, 0, 1920, 1080);
  pen.save(); pen.beginPath(); pen.rect(0, y, 1920, h); pen.clip();
  pen.filter = 'blur(.57px) contrast(.93) saturate(.82)'; pen.drawImage(g, 0, y, 1920, h); pen.filter = 'none';
  if (!hud.hidden) pen.drawImage(hud, 0, y, 1920, h);
  pen.restore();
};
FILM.run = async () => {
  await FILM.ready();
  const C = __CALIGO__, {fps, stills, until = 156} = FILM.opt, first = Number(FILM.opt.first) || 0, log = [];
  console.log('film: ' + C.renderer.getContext().getParameter(37446) + ' share ' + C.lens.share);
  let last = -1, n = 0, began = Date.now();
  const total = 66 + Number(until);
  const mute = FILM.opt.only === 'sound'; if (mute) C.lens.draw = () => ({});   // nothing to see, much sooner done
  FILM.step(0);
  for (;;) {
    FILM.step(1 / fps);
    const story = C.ambushTime > 0 ? 66 + C.ambushTime : C.filmTime;
    if (C.ambushTime > 0 && !log.length) log.push(FILM.t);
    if (story >= total) break;
    const take = stills ? stills.some(s => last < s && story >= s) : story >= first;
    last = story;
    if (take && !mute) {
      FILM.picture();
      const dark = Math.max(1 - FILM.t / 1.2, 1 - (total - story) / 2.5, 0);
      if (dark && !stills) { FILM.pen.fillStyle = `rgba(0,0,0,${dark})`; FILM.pen.fillRect(0, 0, 1920, 1080); }
      await FILM.send();
    }
    else if (mute && n % 30 === 0) await new Promise(go => setTimeout(go));
    if (++n % 600 === 0) console.log(`film: ${FILM.t.toFixed(0)} s, story ${story.toFixed(1)}, ${((Date.now() - began) / n).toFixed(0)} ms a frame, share ${C.lens.share}`);
    if (stills && story > Math.max(...stills)) break;
  }
  await FILM.done();
  console.log(`film: ends at ${FILM.t.toFixed(2)} s, ambush from ${log[0]}`);
  if (!stills) { await FILM.wav(); console.log('film: sound done'); }
};
