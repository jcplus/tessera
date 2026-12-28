// Seconds on the pose clock and on the current radio line respectively.
export function expression(time,speech=-1) {
	const smooth = x=>x<=0?0:x>=1?1:x*x*(3-2*x);
	let Blink = 0;
	for (const start of [2.6,6.4,10.8]) {
		const t = time%12-start;
		Blink += smooth(t/.08)-smooth((t-.12)/.14);
	}
	const Look = .56*Math.sin(time*1.7)+.23*Math.sin(time*3.1);
	let Speak = 0;
	if (speech>=0 && speech<2.4) {
		// 这里是探索队，收到请回答。One beat of silence at the comma.
		const beat = speech*5, i = Math.floor(beat), t = beat-i;
		Speak = [.52,.35,.42,.88,.61,.46,0,.68,.93,.39,.55,1][i]*
			smooth((t+.12)/.55)*smooth((1.12-t)/.62);
	}
	return {Blink,Look,Speak};
}
