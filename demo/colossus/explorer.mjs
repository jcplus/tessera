import { headParts } from "./head.mjs";
import { carryRig } from "./carry.mjs";
import { draft } from "./pattern.mjs";
import { fitted } from "./fit-data.mjs";

// Metres in the body's bind frame. Three non-collinear skin landmarks define
// each mount, so the metal stays rigid even through a roll or a change of LOD.
export function explorer(rest, indices) {
	const sub = (a, b) => a.map((v, i) => v - b[i]);
	const dot = (a, b) => a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
	const unit = v => v.map(x => x / Math.max(1e-8, Math.hypot(...v)));
	const cross = ([x,y,z], [a,b,c]) => [y*c-z*b, z*a-x*c, x*b-y*a];
	function nearest(x,y,z) {
		let best = Infinity, index = 0;
		for (let i = 0; i < rest.length; i += 3) {
			const d = (rest[i]-x)**2 + (rest[i+1]-y)**2 + (rest[i+2]-z)**2;
			if (d < best) {
				best = d;
				index = i;
			}
		}
		return index;
	}
	function mount(...targets) {
		const ids = targets.map(t => nearest(...t));
		const frame = p => {
			const [a,b,c] = ids.map(i => [p[i],p[i+1],p[i+2]]);
			const x = unit(sub(b,a)), z = unit(cross(x,sub(c,a)));
			return { a, axes: [x,cross(z,x),z] };
		};
		const bind = frame(rest);
		return { bind, frame };
	}
	const chest = mount([-.08,.96,-.05],[.08,.96,-.05],[0,1.06,-.07]);
	const waist = mount([-.09,.74,-.06],[.09,.74,-.06],[0,.82,-.06]);
	const skull = mount([-.061,1.22,.045],[.061,1.22,.045],[0,1.29,.05]);
	const frames = [skull,chest,waist];
	for (const sign of [-1,1]) {
		for (const [x,y,z] of [[.195,.963,-.02],[.315,.85,0],[.06,.55,.01],[.07,.26,-.025],[.071,.041,.05]])
			frames.push(mount([sign*x-.022,y,z],[sign*x+.022,y,z],[sign*x,y+.039,z+.022]));
	}
	const fingers = [[],[]];
	for (let i = 0; i < indices.length; i += 3) {
		const ids = indices.subarray(i,i+3);
		const mid = k => ids.reduce((a,id)=>a+rest[id*3+k],0)/3;
		const x = mid(0), y = mid(1);
		if (Math.abs(x)>.377 && y<.83)
			fingers[+(x>0)].push(...ids);
	}
	const digits = fingers.map((list,index)=>{
		const ids = Array.from(new Set(list));
		const map = new Map(ids.map((id,j)=>[id,j]));
		const faces = Uint32Array.from(list,id=>map.get(id));
		const bind = Float32Array.from(ids.flatMap(id=>Array.from(rest.slice(id*3,id*3+3))));
		const colors = Float32Array.from(bind,(_,i)=>[.024,.025,.032][i%3]);
		return (body,whole,snapshot)=>{
			const positions = new Float32Array(bind.length), normals = new Float32Array(bind.length);
			for (let j = 0; j < ids.length; j++)
				for (let k = 0; k < 3; k++) {
					const at = 3*ids[j]+k;
					normals[3*j+k] = body.normals[at];
					positions[3*j+k] = body.positions[at]+body.normals[at]*.0017;
				}
			return {name:index?"fingers.R":"fingers.L",fabric:"leather",positions,normals,...(whole?{indices:faces,colors}:{}),...(snapshot?{rest:bind}:{})};
		};
	});
	const pieces = draft();
	const contact = [];
	pieces.push(...headParts());
	const smooth = t=>Math.max(0,Math.min(1,t));
	// Extrude the reverse face by the measured textile thickness, closing
	// all four cut edges. Both faces inherit the same deformation weights.
	function linePanel(g,fit) {
		const n = g.p.length/3, count = g.faces.length;
		const normals = new Float32Array(g.p.length);
		const boundary = new Map();
		for (let i = 0; i < count; i += 3) {
			const [a,b,c] = g.faces.slice(i,i+3);
			const at = j=>g.p.slice(j*3,j*3+3);
			const normal = cross(sub(at(b),at(a)),sub(at(c),at(a)));
			for (const [j,k] of [[a,b],[b,c],[c,a]]) {
				for (let l = 0; l < 3; l++)
					normals[j*3+l] += normal[l];
				if (!boundary.delete(k*n+j))
					boundary.set(j*n+k,[j,k]);
			}
			g.faces.push(c+n,b+n,a+n);
		}
		for (const [a,b] of boundary.values())
			g.faces.push(b,a,a+n,b,a+n,b+n);
		for (let i = 0; i < n; i++) {
			const d = unit(Array.from(normals.subarray(3*i,3*i+3)));
			for (let k = 0; k < 3; k++) {
				const j = 3*i+k;
				g.p[j] += fit[4*i+k]*.001;
				g.p.push(g.p[j]-d[k]*Math.abs(fit[4*i+3])*.001);
				g.colors.push(g.colors[j]*.63);
			}
		}
	}
	for (const g of pieces) {
		const fit = g.solve ? new Int16Array(Uint8Array.from(atob(fitted[g.name]),c=>c.charCodeAt(0)).buffer) : null;
		if (fit && fit.length!==4*g.p.length/3)
			throw Error("Rebake "+g.name);
		if (fit)
			linePanel(g,fit);
		const n = g.p.length/3;
		g.bind = Float32Array.from(g.p,x=>x*.001);
		g.indices = new Uint32Array(g.faces);
		g.colors = new Float32Array(g.colors);
		g.links = new Uint8Array(n);
		g.mix = new Float32Array(n);
		g.to = new Uint8Array(n);
		const kind = g.name.split(".")[0];
		const base = g.name.split(".")[1]==="L" ? 3 : 8;
		for (let i = 0; i < n; i++) {
			const x = Math.abs(g.p[3*i]), y = g.p[3*i+1];
			let id = 1, weight = (890-y)/143;
			if (g.head) {
				id = 0;
				weight = g.name==="face.neck" ? (1143-y)/46 : 0;
			} else if (kind==="sleeve" || kind==="glove") {
				id = base;
				weight = (x-227)/76;
			} else if (kind==="trousers") {
				id = base+2;
				weight = (427-y)/124;
			} else if (kind==="boot" || kind==="sole") {
				id = base+3;
				weight = (142-y)/93;
			}
			g.to[i] = id+1;
			if (kind==="sleeve" && x<180) {
				id = 1;
				g.to[i] = base;
				weight = (x-108)/72;
			} else if (kind==="trousers" && y>570) {
				id = 2;
				g.to[i] = base+2;
				weight = (730-y)/160;
			}
			g.links[i] = id;
			g.mix[i] = smooth(weight);
		}
		if (/^trousers\.L\.(2|loopTop|loopLow)$/.test(g.name))
			contact.push({...g});
		delete g.p;
		delete g.faces;
	}
	const carry = carryRig(contact);
	contact.length = 0;
	function transform(joint,p) {
		const q = joint.frame(p), b = joint.bind;
		const m = [];
		for (let i = 0; i < 3; i++) {
			const row = q.axes.map(a=>a[i]);
			const v = [0,1,2].map(k=>dot(row,b.axes.map(a=>a[k])));
			m.push(...v,q.a[i]-dot(v,b.a));
		}
		return m;
	}
	function pose(g,m,whole,snapshot,values) {
		const weights = g.channel?.split("+").map(name=>values[name] || 0);
		const morph = snapshot && g.delta ? new Float32Array(g.delta.length) : null;
		const positions = new Float32Array(g.bind.length), normals = new Float32Array(g.bind.length);
		for (let j = 0; j < g.links.length; j++) {
			const i = j*3;
			let x = g.bind[i], y = g.bind[i+1], z = g.bind[i+2];
			if (weights) {
				for (let h=0;h<weights.length;h++) {
					const at = i+h*g.bind.length;
					x += weights[h]*g.delta[at];
					y += weights[h]*g.delta[at+1];
					z += weights[h]*g.delta[at+2];
				}
			}
			const a = m[g.links[j]], b = m[g.to[j]], t = g.mix[j];
			for (let k = 0; k < 3; k++) {
				const r = k*4;
				if (morph) {
					for (let at=i;at<morph.length;at+=g.bind.length)
						morph[at+k] = a[r]*g.delta[at]+a[r+1]*g.delta[at+1]+a[r+2]*g.delta[at+2];
				}
				positions[i+k] = (1-t)*(a[r]*x+a[r+1]*y+a[r+2]*z+a[r+3])+t*(b[r]*x+b[r+1]*y+b[r+2]*z+b[r+3]);
			}
		}
		const f = g.indices, p = positions;
		for (let i = 0; i < f.length; i += 3) {
			const a = f[i]*3,b = f[i+1]*3,c = f[i+2]*3;
			const x = p[b]-p[a],y = p[b+1]-p[a+1],z = p[b+2]-p[a+2];
			const u = p[c]-p[a],v = p[c+1]-p[a+1],w = p[c+2]-p[a+2];
			for (let j = i; j < i+3; j++) {
				const k = f[j]*3;
				normals[k] += y*w-z*v;
				normals[k+1] += z*u-x*w;
				normals[k+2] += x*v-y*u;
			}
		}
		for (let i = 0; i < normals.length; i += 3) {
			const l = Math.hypot(normals[i],normals[i+1],normals[i+2])||1;
			for (let k = 0; k < 3; k++)
				normals[i+k] /= l;
		}
		const paint = g.head && whole && !snapshot ? {film:new Float32Array(positions.length/3).fill(-1)} : {};
		return {name:g.name,fabric:g.fabric,positions,normals,...paint,...(morph?{morph,channel:g.channel}:{}),...(whole?{indices:f,colors:g.colors}:{}),...(snapshot && !g.head?{rest:g.bind}:{})};
	}
	// Correct the bent idle legs around the hip and ankle, keeping feet planted.
	function pitch(m,pivot,angle) {
		const c = Math.cos(angle), s = Math.sin(angle);
		for (let i=0;i<4;i++) {
			const y = m[4+i]-(i===3?pivot:0), z = m[8+i];
			m[4+i] = c*y-s*z+(i===3?pivot:0);
			m[8+i] = s*y+c*z;
		}
	}
	return (body,snapshot,draw=0,style=0,values={},standing=0)=>{
		const whole = !!body.indices;
		const m = frames.map(joint=>transform(joint,body.positions));
		if (standing) {
			for (const thigh of [5,10]) {
				pitch(m[thigh],.702,.096*standing);
				pitch(m[thigh+1],.071,-.109*standing);
			}
		}
		const place = a=>([x,y,z])=>[0,4,8].map(i=>a[i]*x+a[i+1]*y+a[i+2]*z+a[i+3]*1000);
		const kit = carry(place(m[5]),place(m[4]),draw,whole);
		if (snapshot)
			kit.parts[0].anchors = [m[5],m[4]];
		const garments = pieces.map(g=>pose(g,m,whole,snapshot,values));
		for (const [i,g] of pieces.entries()) {
			if (!/^(glove|sleeve)\.L/.test(g.name))
				continue;
			const p = garments[i].positions;
			for (let j = 0; j < p.length; j += 3) {
				const w = smooth((-g.bind[j]-.14)/.2);
				for (let k = 0; k < 3; k++)
					p[j+k] += w*kit.offset[k]*.001;
			}
		}
		const gloves = digits.map(fn=>fn(body,whole,snapshot));
		const f = gloves[0].positions;
		if (draw)
			for (let i = 0; i < f.length; i += 3) {
				const curled = kit.grasp([f[i]*1000,f[i+1]*1000,f[i+2]*1000]);
				for (let k = 0; k < 3; k++)
					f[i+k] = curled[k]*.001;
			}
		return [...garments.filter((_,i)=>!style || !pieces[i].hair),...gloves,...kit.parts];
	};
}
