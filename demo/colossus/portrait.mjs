import { portraitData } from "./portrait-data.mjs";

export async function portrait() {
	const { groups, angles, size, data } = portraitData;
	const packed = Uint8Array.from(atob(data), c => c.charCodeAt(0));
	const stream = new Blob([packed]).stream().pipeThrough(new DecompressionStream("gzip"));
	const buffer = await new Response(stream).arrayBuffer();
	const bytes = new Uint8Array(buffer);
	const ink = [];
	const marks = new Float32Array(size);
	const paint = new Float32Array(size*3);
	const skin = [.909,.756,.655], edge = [1,.86,.73];
	const linear = Float32Array.from({length:4097}, (_, i) => (i/4096)**2.2);
	const smooth = (a,b,x) => {
		const t = Math.min(1,Math.max(0,(x-a)/(b-a)));
		return t*t*(3-2*t);
	};
	for (const g of groups) {
		for (const k in g.keys)
			g.keys[k] = new Int16Array(buffer,g.keys[k],3*g.n);
		if (g.height !== null)
			g.height = new Int16Array(buffer,g.height,3*g.n);
		marks.fill(g.style === 1 ? -1 : -2, g.first,g.first+g.n);
		// Fade portrait lighting down the neck before it meets the torso.
		if (g.style === 1 && g.height)
			for (let i=0; i<g.n; ++i)
				marks[g.first+i] = -.5-.5*smooth(-.112,-.076,g.height[3*i+2]/118000);
		if (!g.outline)
			continue;
		const [offset,count,rgb] = g.outline;
		for (const index of new Uint16Array(buffer,offset,count)) {
			const i = g.first+index;
			ink.push(i);
			marks[i] = -3;
			for (let k=0;k<3;k++)
				paint[i*3+k] = rgb[k]**2.2;
		}
	}
	const dot = (a,b) => a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
	const unit = v => {
		const length = Math.hypot(...v);
		return v.map(x => x/length);
	};
	const sky = unit([-.32,.84,.43]);
	const saved = new Map();
	return (part,eye) => {
		const {positions:p,normals:n} = part;
		if (p.length < size*3)
			return;
		if (part.indices) {
			const all = new Uint32Array(part.indices.length+ink.length);
			all.set(part.indices);
			all.set(ink,part.indices.length);
			part.indices = all;
			saved.set(part.name,{colors:part.colors,film:new Float32Array(p.length/3)});
		}
		const cache = saved.get(part.name);
		if (!cache)
			return;
		// Recover the posed head frame from three symmetric landmarks, before view correction.
		const point = i => Array.from(p.subarray(i*3,i*3+3));
		const a = point(10806), b = point(10866), c = point(2940);
		const span = b.map((v,k) => v-a[k]);
		const scale = Math.hypot(...span)*118000/13362;
		const x = unit(span);
		const up = unit(c.map((v,k) => v-(a[k]+b[k])/2));
		const front = x.map((_,k) => x[(k+1)%3]*up[(k+2)%3]-x[(k+2)%3]*up[(k+1)%3]);
		const y = up.map((v,k) => v*.98467-front[k]*.17436);
		const z = front.map((v,k) => v*.98467+up[k]*.17436);
		const view = unit(eye);
		const lateral = dot(view,x), facing = dot(view,z);
		const angle = Math.atan2(lateral,facing)*180/Math.PI;
		let j = 1;
		while (j < angles.length-1 && angle > angles[j])
			j++;
		const lo = angles[j-1], hi = angles[j];
		const t = Math.max(0,Math.min(1,(angle-lo)/(hi-lo)));
		const fade = scale*1e-6*smooth(.07,.37,Math.hypot(lateral,facing));
		const turn = .91*smooth(.035,.37,1-facing);
		for (const g of groups) {
			const l = g.keys[lo], r = g.keys[hi];
			for (let i=0;i<g.n;i++) {
				const id = g.first+i, base = 3*id, u = 3*i;
				if (l || r) {
					const dx = fade*((l?.[u]??0)*(1-t)+(r?.[u]??0)*t);
					const dy = fade*((l?.[u+2]??0)*(1-t)+(r?.[u+2]??0)*t);
					const dz = -fade*((l?.[u+1]??0)*(1-t)+(r?.[u+1]??0)*t);
					for (let k=0;k<3;k++)
						p[base+k] += dx*x[k]+dy*y[k]+dz*z[k];
				}
				if (marks[id] === -3)
					continue;
				const at = g.color+4*i;
				if (g.style === 5)
					marks[id] = -6+2*bytes[at+3]/255-1-.311*lateral;
				const nx = n[base], ny = n[base+1], nz = n[base+2];
				const v = Math.min(1,Math.abs(nx*view[0]+ny*view[1]+nz*view[2]));
				const sun = Math.max(0,Math.min(1,.5+.5*(nx*sky[0]+ny*sky[1]+nz*sky[2])));
				const rim = .105*(1-v)**3*sun;
				const blend = g.height ? smooth(-.127,-.083,g.height[u+2]/118000) : 0;
				for (let k=0;k<3;k++) {
					let color = bytes[at+k]/255;
					if (g.height) {
						if (g.side !== null)
							color += (bytes[g.side+u+k]/255-color)*turn;
						color *= .954+.056*sun+.018*v;
						color = skin[k]+(color-skin[k])*blend;
						color += (edge[k]-color)*rim;
					}
					paint[base+k] = linear[Math.min(4096,Math.round(color*4096))];
				}
			}
		}
		cache.colors.set(paint);
		cache.film.set(marks);
		if (part.colors) {
			part.colors = cache.colors;
			part.film = cache.film;
			return;
		}
		// The rest of her keeps its colours: only what this shades goes over again.
		const first = Math.min(...groups.map(g => g.first)), end = Math.max(...groups.map(g => g.first+g.n));
		part.some = [{ first, colors: cache.colors.slice(first*3,end*3), film: cache.film.slice(first,end) }];
	};
}
