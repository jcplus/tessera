// Put into a page before anything else runs. Once the page has loaded, time
// passes only when a frame is asked for, so that a slow machine still gives an
// even film; chance is seeded, so that the same film comes out twice.
(() => {
  let seed = 20260417;
  Math.random = () => { seed = seed + 0x6D2B79F5 | 0; let t = Math.imul(seed ^ seed >>> 15, 1 | seed); t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };
  const raf = window.requestAnimationFrame.bind(window), real = performance.now.bind(performance);
  const film = window.FILM = {held:false, t:0, base:0, queue:[], audio:null};
  window.requestAnimationFrame = f => film.held ? film.queue.push(f) : raf(f);
  performance.now = () => film.held ? film.base + film.t * 1000 : real();
  film.hold = () => { film.base = real(); film.held = true; };
  film.step = dt => { film.t += dt; const run = film.queue; film.queue = []; for (const f of run) f(film.base + film.t * 1000); };

  // Sound is laid out along the same clock and worked out at the end.
  const seconds = Number(new URLSearchParams(location.search).get('sound')) || 0;
  if (seconds) {
    window.AudioContext = function () {
      const ctx = new OfflineAudioContext(2, Math.ceil(seconds * 48000), 48000);
      Object.defineProperty(ctx, 'currentTime', {get: () => film.t});
      return film.audio = ctx;
    };
    // Levels are set anew each frame; only a change that can be heard is passed on,
    // for each one makes the rest slower to work out.
    const at = new WeakMap(), P = AudioParam.prototype, {setTargetAtTime, cancelScheduledValues} = P;
    P.setTargetAtTime = function (v, t, c) {
      const last = at.get(this);
      if (last && t >= last.t && (t - last.t < .08 || Math.abs(v - last.v) < .003 + .02 * Math.abs(last.v) && c === last.c)) return this;
      at.set(this, {v, t, c}); return setTargetAtTime.call(this, v, t, c);
    };
    P.cancelScheduledValues = function (t) { at.delete(this); return cancelScheduledValues.call(this, t); };
  }
  film.wav = async () => {
    const got = await film.audio.startRendering(), n = Math.min(got.length, Math.ceil(film.t * 48000)), out = new DataView(new ArrayBuffer(44 + n * 8));
    const word = (o, s) => [...s].forEach((c, i) => out.setUint8(o + i, c.charCodeAt(0)));
    word(0, 'RIFF'); out.setUint32(4, 36 + n * 8, true); word(8, 'WAVEfmt '); out.setUint32(16, 16, true); out.setUint16(20, 3, true); out.setUint16(22, 2, true);
    out.setUint32(24, 48000, true); out.setUint32(28, 384000, true); out.setUint16(32, 8, true); out.setUint16(34, 32, true); word(36, 'data'); out.setUint32(40, n * 8, true);
    const a = got.getChannelData(0), b = got.getChannelData(1);
    for (let i = 0; i < n; i++) { out.setFloat32(44 + i * 8, a[i], true); out.setFloat32(48 + i * 8, b[i], true); }
    await fetch('/film/sound', {method: 'POST', body: out.buffer});
  };
  // One finished picture, sent off as soon as it is taken.
  const sheet = document.createElement('canvas'); sheet.width = 1920; sheet.height = 1080;
  film.sheet = sheet; film.pen = sheet.getContext('2d', {alpha: false});
  let going = Promise.resolve();
  film.send = async () => {
    const blob = await new Promise(go => sheet.toBlob(go, 'image/jpeg', .95));
    await going; going = fetch('/film/frame', {method: 'POST', body: blob});
  };
  film.done = () => going;
})();
