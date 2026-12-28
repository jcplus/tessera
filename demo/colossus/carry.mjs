// Both renderers feed posed thigh and forearm transforms in millimetres.
export function carryRig(bands=[]) {
	const mount = [-153,583,16];
	const items = [];
	const ink = [.014,.016,.021], steel = [.082,.086,.092], rim = [.17,.17,.16];
	const leather = [.032,.033,.039], red = [.36,.036,.014];
	const sub = (a,b)=>a.map((x,k)=>x-b[k]);
	const unit = a=>a.map(x=>x/(Math.hypot(...a)||1));
	const cross = ([x,y,z],[u,v,w])=>[y*w-z*v,z*u-x*w,x*v-y*u];
	const mix = (a,b,t)=>a.map((x,k)=>x+(b[k]-x)*t);
	function mesh(name,build) {
		const vertices = [], colors = [], indices = [];
		const shared = new Map();
		function face(color,...points) {
			// Reuse the station vertices within each finish. Split only at colour seams.
			const ids = points.map(p=>{
				if (!shared.has(p))
					shared.set(p,new Map());
				const finishes = shared.get(p);
				if (!finishes.has(color)) {
					finishes.set(color,vertices.length);
					vertices.push(p);
					colors.push(...color);
				}
				return finishes.get(color);
			});
			for (let j=2;j<ids.length;j++)
				indices.push(ids[0],ids[j-1],ids[j]);
		}
		function bridge(a,b,color) {
			for (let i = 0; i < a.length; i++) {
				const j = (i+1)%a.length;
				face(color,a[i],a[j],b[j],b[i]);
			}
		}
		// Chamfer both cut faces of a profiled plate.
		function profile(path,w,color,x=0,bevel=1) {
			const cy = path.reduce((v,p)=>v+p[0],0)/path.length;
			const cz = path.reduce((v,p)=>v+p[1],0)/path.length;
			let last;
			for (const dx of [-w,-w+bevel,w-bevel,w]) {
				const ring = path.map(([y,z])=>{
					const cut = Math.abs(dx)===w ? bevel : 0;
					return [x+dx,y-Math.sign(y-cy)*cut,z-Math.sign(z-cz)*cut];
				});
				if (last)
					bridge(last,ring,Math.abs(dx)===w ? rim : color);
				else
					face(color,...ring.slice().reverse());
				last = ring;
			}
			face(color,...last);
		}
		build(face,bridge,profile);
		items.push({name,vertices,colors:new Float32Array(colors),indices:new Uint32Array(indices)});
	}
	mesh("holster",(face,bridge,profile)=>{
		// One folded wall, open mouth and drain. Return around the lip and
		// continue down the inside so the bore stays clear along its length.
		function ring(y,w,d) {
			return [[-w+5,-d],[-w,-d+6],[-w,d-6],[-w+5,d],[w-5,d],[w,d-6],[w,-d+6],[w-5,-d]]
				.map(([x,z])=>[x,y+(z<0 && y>-12 ? -9 : 0),z]);
		}
		const sections = [[-132,16,23],[-124,18,25],[-38,20,27],[-9,20,27],[-5,22,29],[0,22,29],[2,21,28],[2,17,24],[0,16,23],[-114,14,21],[-132,13,20]];
		const rings = sections.map(s=>ring(...s));
		for (let i = 0; i < rings.length; i++)
			bridge(rings[i],rings[(i+1)%rings.length],i>=7 ? ink : i===6 || i===3 ? steel : leather);
		// Mould the backing against the outermost denim or webbing triangle.
		// All sampled rows lie above the knee blend, in the thigh's rigid frame.
		if (bands.length) {
			const rows = 57, cols = 18;
			const contact = Array.from({length:rows},(_,i)=>Array.from({length:cols},(_,j)=>[Infinity,-10-2*i,-17+2*j]));
			for (const g of bands) {
				const at = i=>sub(g.p.slice(i*3,i*3+3),mount);
				const count = g.rows*g.cols*6;
				for (let k=0;k<count;k+=3) {
					const [a,b,c] = g.faces.slice(k,k+3).map(at);
					if (Math.min(a[0],b[0],c[0])>70) continue;
					const u = sub(b,a), v = sub(c,a), det = u[1]*v[2]-u[2]*v[1];
					if (Math.abs(det)<1e-7) continue;
					const lo = Math.max(0,Math.ceil((-10-Math.max(a[1],b[1],c[1]))/2));
					const hi = Math.min(rows-1,Math.floor((-10-Math.min(a[1],b[1],c[1]))/2));
					for (let i=lo;i<=hi;i++) {
						for (const p of contact[i]) {
							const y = p[1]-a[1], z = p[2]-a[2];
							const s = (y*v[2]-z*v[1])/det, t = (u[1]*z-u[2]*y)/det;
							if (s>=-1e-6 && t>=-1e-6 && s+t<=1.000001)
								p[0] = Math.min(p[0],a[0]+s*u[0]+t*v[0]);
						}
					}
				}
			}
			let prev;
			for (const row of contact) {
				const y = row[0][1], base = Math.min(20,18+(y+124)*2/86);
				if (row.some(p=>!Number.isFinite(p[0]) || p[0]<base))
					throw Error("Invalid thigh contact at "+y);
				const section = [[base,y,-17],...row,[base,y,17]];
				if (prev)
					bridge(prev,section,leather);
				else
					face(ink,...section.slice().reverse());
				prev = section;
			}
			face(ink,...prev);
		}
		for (const y of [-19,-95]) {
			const x = -(y < -38 ? 18+(y+124)*2/86 : 20);
			for (const z of [-14,14]) {
				const circle = Array.from({length:12},(_,i)=>[y+2.8*Math.cos(i*Math.PI/6),z+2.8*Math.sin(i*Math.PI/6)]);
				profile(circle,.65,steel,x-.25,.18);
			}
		}
		for (const z of [-1,1])
			for (let y = -115; y < -13; y += 6) {
				const x = -Math.min(20,18+(y+124)*2/86)-.16;
				face(steel,[x,y,z*14],[x,y+3,z*14],[x,y+3,z*15],[x,y,z*15]);
			}
	});
	mesh("emitter",(face,bridge,profile)=>{
		// Continuous chamfered casing. Side channels are recessed into its section.
		const shell = [.31,.293,.26], edge = [.42,.396,.35], oxide = [.052,.049,.047];
		function section(y,w,d,cut=0) {
			const b = d-2;
			return [[-w+2,-d],[-w,-b],[-w,-1.8],[-w+cut,-1],[-w+cut,1],[-w,1.8],[-w,b],[-w+2,d],
				[w-2,d],[w,b],[w,1.8],[w-cut,1],[w-cut,-1],[w,-1.8],[w,-b],[w-2,-d]].map(([x,z])=>[x,y,z]);
		}
		const stations = [
			[-123,10,14,0,steel],[-121.6,11.5,15.5,.5,edge],
			[-115,11.5,15.5,.65,shell],[-114.5,11.15,15.15,.5,oxide],
			[-114,11.5,15.5,.65,steel],[26,11.5,15.5,.65,shell],
			[26.5,11.05,15.05,.45,oxide],[27,11.5,15.5,.65,steel],
			[34,11.5,15.5,.65,shell],[40,10,12.5,0,steel]
		];
		const rings = stations.map(([y,w,d,c])=>section(y,w,d,c));
		for (let i=1;i<rings.length;i++) {
			const a = rings[i-1], b = rings[i];
			for (let j=0;j<a.length;j++) {
				const k = (j+1)%a.length;
				const stripe = j===3 || j===11;
				const shade = stripe ? red : [2,4,10,12].includes(j) ? oxide : stations[i][4];
				face(shade,a[j],a[k],b[k],b[j]);
			}
		}
		// Cut the emitter directly through the front plate, with concentric returns.
		function aperture(y,r) {
			return rings[0].map((_,i)=>{
				const a = (-5-i)*Math.PI/8;
				return [r*Math.cos(a),y,r*Math.sin(a)];
			});
		}
		let last = rings[0];
		for (const [y,r,tint] of [[-123,8.3,shell],[-122.5,7.7,oxide],[-122.5,6.5,steel],[-121,5.8,rim],[-110,5.8,ink],[-109,3.5,oxide]]) {
			const next = aperture(y,r);
			bridge(last,next,tint);
			last = next;
		}
		face(ink,...last);
		const back = rings.at(-1);
		const inset = back.map(([x,y,z])=>[x*.71,y,z*.76]);
		const plug = inset.map(([x,y,z])=>[x,y-1.2,z]);
		bridge(back,inset,oxide);
		bridge(inset,plug,ink);
		face(steel,...plug);
		// Stepped lower housing, relieved at the finger rest and rear tang.
		profile([[-117,-15],[-116,-18],[-110,-21],[-6,-21],[3,-18],[3,-15]],8.6,oxide,0,.55);
		profile([[6,-15],[9,-22],[14,-26],[30,-25],[34,-15]],8.2,steel,0,.7);

		// Sweep the changing silhouette through bevelled sections. Ribbing
		// belongs to the grip surface and the curved trigger has a free tip.
		function sweep(rows) {
			let last;
			for (const [z,y,w,d,b,tint] of rows) {
				const ring = [[-w+b,-d],[-w,-d+b],[-w,d-b],[-w+b,d],
					[w-b,d],[w,d-b],[w,-d+b],[w-b,-d]].map(([x,v])=>[x,y+v,z]);
				if (last)
					bridge(last,ring,tint);
				else
					face(tint,...ring.slice().reverse());
				last = ring;
			}
			face(ink,...last);
		}
		const handle = [[-24,21.5,7.1,8.5,1.4,ink],[-27,22,7.4,9,1.4,oxide]];
		for (let i=0;i<=32;i++) {
			const t = i/32, groove = i%4===2 ? .65 : 0;
			handle.push([-28-35*t,22+6*t,7.35-groove,8.9-.6*t,1.55,leather]);
		}
		handle.push([-64,28.3,7,8.2,1.4,ink],[-65,28.5,7.8,9,1.6,steel],
			[-68,29,7.8,9,1.6,oxide],[-69,29,7,8.2,1.4,ink]);
		sweep(handle);
		sweep([[-17,2,3.2,3.6,.7,ink],[-21,2.6,3,3,.6,steel],
			[-24,3.2,2.8,2.2,.6,oxide],[-27,3,2.7,1.9,.5,oxide],
			[-30,2,2.65,1.75,.5,oxide],[-33,.4,2.55,1.7,.5,oxide],
			[-35,-1.6,2.45,1.9,.5,oxide],[-36,-2.5,2.2,1.4,.45,steel],
			[-36.5,-2.8,1.85,.92,.35,oxide]]);
	});
	function evaluate(hip,hand,t,whole) {
		const smooth = x=>{
			const k = Math.max(0,Math.min(x,1));
			return k*k*(3-2*k);
		};
		const take = smooth(t/.2), lift = smooth((t-.2)/.38), swing = smooth((t-.58)/.42);
		const origin = hip(mount);
		const axis = (x,y,z)=>unit(sub(hip(mount.map((a,k)=>a+[x,y,z][k])),origin));
		const up = axis(0,10,0), out = axis(10,0,0), ahead = axis(0,0,10);
		const point = (o,x,y,z,p)=>o.map((v,k)=>v+x[k]*p[0]+y[k]*p[1]+z[k]*p[2]);
		const palm = hand([-414,750,44]);
		const right = unit(mix(out,unit(sub(hand([-406,742,44]),palm)),swing));
		const forward = unit(mix(ahead,unit(sub(hand([-410,754,54]),palm)),swing));
		const vertical = unit(cross(forward,right)), front = unit(cross(right,vertical));
		const socket = point(origin,out,up,ahead,[0,23+lift*139,-46]);
		const target = hand([-438,738,84]);
		const grip = mix(socket,target,swing).map((x,k)=>x-72*Math.sin(swing*Math.PI)*out[k]);
		const offset = sub(grip,palm).map(x=>x*take);
		const parts = items.map(g=>{
			const positions = new Float32Array(g.vertices.length*3), normals = new Float32Array(positions.length);
			const pts = g.vertices.map(p=>g.name==="holster" ? point(origin,out,up,ahead,p)
				: point(grip,right,vertical,front,[p[0],p[1]-23,p[2]+46]));
			for (let i = 0; i < pts.length; i++)
				for (let k = 0; k < 3; k++)
					positions[i*3+k] = pts[i][k]*.001;
			for (let i = 0; i < g.indices.length; i += 3) {
				const [a,b,c] = g.indices.subarray(i,i+3);
				const n = unit(cross(sub(pts[b],pts[a]),sub(pts[c],pts[a])));
				for (const id of [a,b,c])
					for (let k=0;k<3;k++)
						normals[id*3+k] += n[k];
			}
			for (let i=0;i<normals.length;i+=3) {
				const length = Math.hypot(normals[i],normals[i+1],normals[i+2]) || 1;
				for (let k=0;k<3;k++)
					normals[i+k] /= length;
			}
			return {name:g.name,bone:"hipL",positions,normals,...(whole?{indices:g.indices,colors:g.colors}:{})};
		});
		// Wrap the distal glove around the grip, expressed in the moving
		// forearm frame so the same bend follows a roll and a walking swing.
		const knuckle = unit(sub(hand([-406,742,44]),palm));
		const wrist = unit(sub(hand([-406,758,44]),palm));
		const across = unit(cross(knuckle,wrist));
		const dot = (a,b)=>a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
		function grasp(p) {
			const local = sub(p,palm);
			const d = -dot(local,wrist);
			const angle = Math.min(2.74,Math.max(0,(d-5)/17));
			const radius = 15.5-.5*dot(local,knuckle);
			const closed = point(grip,right,vertical,front,[
				-radius*Math.cos(angle),-2-radius*Math.sin(angle),.88*dot(local,across)
			]);
			return mix(p.map((v,k)=>v+offset[k]),closed,take*smooth((d+4)/17));
		}
		return {parts,offset,grasp};
	}
	return evaluate;
}
