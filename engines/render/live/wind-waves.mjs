// Small waves that the wind raises, by the dispersion of gravity and capillary
// waves, in square patches that repeat without a seam.
// Integer wave vectors make the two physical patches seamless. Store height,
// both first derivatives and slope energy so filtering preserves roughness.
export function oceanSpectrum(period, longest, shortest, wind, heading, rms) {
	const modes = [], count = 36;
	const windFactor = Math.sqrt(Math.max(0,wind)/10);
	for (let i=0; i<count; i++) {
		const angle = heading + 1.2*Math.sin(i*2.399963);
		const cycles = period/longest * (longest/shortest)**(i/(count-1));
		const x = Math.round(cycles*Math.cos(angle)), z = Math.round(cycles*Math.sin(angle));
		if (modes.some(m => m.x === x && m.z === z)) continue;
		const k = 2*Math.PI*Math.hypot(x,z)/period;
		modes.push({x,z,k,omega:Math.sqrt(9.81*k + .000072*k**3), phase:(i+1)**2 % (2*Math.PI)});
	}
	const slope = rms * windFactor * Math.sqrt(2/modes.length);
	for (const m of modes) m.amplitude = slope/m.k;
	return {period,modes};
}

export function sampleSpectrum({period,modes}, x, z, time) {
	let height=0, dx=0, dz=0;
	const k = 2*Math.PI/period;
	for (const m of modes) {
		const p = k*(m.x*x+m.z*z) + m.phase - m.omega*time;
		height += m.amplitude*Math.cos(p);
		const slope = -k*m.amplitude*Math.sin(p);
		dx += slope*m.x;
		dz += slope*m.z;
	}
	return [height,dx,dz,dx*dx+dz*dz];
}

export function wavePatch(gpu, spectrum, size) {
	const {period,modes} = spectrum;
	const shader = gpu.program("Wind waves "+period+" m", `
		in vec2 uv;
		uniform float seconds;
		out vec4 fieldOut;
		void main(){
			vec3 wave=vec3(0.);
			${modes.map(({x,z,amplitude,omega,phase}) => `{
				vec2 k=2.*PI*vec2(${x}.0,${z}.0);
				float p=dot(k,uv)+${phase.toFixed(9)}-${omega.toFixed(9)}*seconds;
				wave+=${amplitude.toFixed(10)}*vec3(cos(p),-sin(p)*k/${period.toFixed(6)});
			}`).join("\n")}
			fieldOut=vec4(wave,dot(wave.yz,wave.yz));
		}`);
	const out = gpu.target(size,size,[{format:gpu.gl.RGBA16F,linear:true,mip:true,repeat:true}]);
	return {
		texture:out.tex[0],
		update(seconds){
			gpu.run(shader,out,{seconds});
			gpu.mipmaps(out.tex[0]);
		},
		check(seconds){
			// Diagnostic only. Match the fragment centre, allowing for RGBA16F storage.
			const {gl}=gpu, pixel=new Float32Array(4);
			const i=Math.floor(size*.31), j=Math.floor(size*.67);
			const expected=sampleSpectrum(spectrum,(i+.5)*period/size,(j+.5)*period/size,seconds);
			const previous=gl.getParameter(gl.READ_FRAMEBUFFER_BINDING);
			gl.bindFramebuffer(gl.READ_FRAMEBUFFER,out.f);
			gl.readPixels(i,j,1,1,gl.RGBA,gl.FLOAT,pixel);
			gl.bindFramebuffer(gl.READ_FRAMEBUFFER,previous);
			for(let c=0;c<4;c++){
				if(!Number.isFinite(pixel[c]) || Math.abs(pixel[c]-expected[c])>.0001+.002*Math.abs(expected[c]))
					throw Error(`Wave patch ${period} m at ${seconds} s: ${pixel[c]} != ${expected[c]}`);
			}
		},
	};
}
