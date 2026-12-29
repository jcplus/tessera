// Render the desert director cut on the same fixed clock as its audio.
FILM.run = async () => {
	const begin = Date.now(), wait = () => new Promise(go => setTimeout(go, 50));
	while (document.querySelector('#loading') || !window.__CALIGO__?.desert) {
		if (Date.now() - begin > 120000 || document.querySelector('#loading.failed'))
			throw Error('Desert did not finish loading');
		await wait();
	}
	const {desert, sfx, renderer} = __CALIGO__;
	if (FILM.audio && sfx.ctx !== FILM.audio)
		throw Error('Desert sound is not on the film clock');

	FILM.hold();
	const {fps} = FILM.opt, frames = Math.round(desert.length * fps);
	const canvas = renderer.domElement, pen = FILM.pen, title = '"PingFang SC", "Microsoft YaHei", sans-serif';
	const width = canvas.clientWidth, height = canvas.clientHeight;
	const x = Math.round((1920 - width) / 2), y = Math.round((1080 - height) / 2);
	const baseline = y + height + (1080 - y - height) / 2;
	const onlySound = FILM.opt.only === 'sound';
	const calls = [], playCall = sfx.radio;
	if (FILM.audio) {
		sfx.radio = (buffer, offset) => {
			if (!buffer || offset >= buffer.duration)
				return;
			calls.push([FILM.t, offset, buffer.duration]);
			playCall(buffer, offset);
		};
	}

	function picture() {
		desert.render();
		pen.fillStyle = '#000';
		pen.fillRect(0, 0, 1920, 1080);
		pen.drawImage(canvas, x, y, width, height);
		const cue = desert.caption;
		if (!cue)
			return;
		pen.textAlign = 'center';
		pen.textBaseline = 'middle';
		pen.fillStyle = '#fff';
		pen.font = `500 23px ${title}`;
		pen.fillText(cue.zh, 960, baseline - 10, 1690);
		pen.fillStyle = '#e4e9ed';
		pen.font = `400 16px ${title}`;
		pen.fillText(cue.en, 960, baseline + 13, 1690);
	}

	console.log(`film: desert ${desert.length}s at ${fps} fps`);
	for (let n = 0; n < frames; n++) {
		FILM.t = n / fps;
		if (n)
			desert.advance(1 / fps);
		if (!onlySound) {
			picture();
			await FILM.send();
		}
		if ((n + 1) % 240 === 0) {
			console.log(`film: frame ${n + 1}/${frames}`);
			if (onlySound)
				await wait();
		}
	}
	FILM.t = frames / fps;
	desert.advance(1 / fps);
	await FILM.done();
	if (FILM.audio) {
		console.log('film: radio cues ' + JSON.stringify(calls));
		await FILM.wav();
		console.log('film: stereo mix rendered');
	}
};
