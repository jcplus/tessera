// Draft in millimetres. Each station gives drop, centre, two half widths,
// sleeve pitch and optional forefoot taper. Seams share a cutting line.
export function draft() {
	const pieces = [];
	const pi = Math.PI, sin = Math.sin, cos = Math.cos;
	const ink = [.018,.021,.028], twill = [.038,.045,.054], hide = [.024,.026,.031];
	const thread = [.126,.132,.139], trim = [.052,.058,.065];
	function sheet(name,fabric,rows,cols,surface,tint,reverse=false,solve=false) {
		const p = [], colors = [], faces = [];
		for (let i = 0; i <= rows; i++)
			for (let j = 0; j <= cols; j++) {
				const [x,y,z,c=1] = surface(i/rows,j/cols);
				p.push(x,y,z);
				const light = c*(1+.065*sin(x*51+y*43+z*72));
				for (const v of tint)
					colors.push(v*light);
				if (i && j) {
					const d = i*(cols+1)+j, a = d-cols-2;
					faces.push(a,d-1,d,a,d,a+1);
				}
			}
		if (reverse)
			faces.reverse();
		pieces.push({name,fabric,p,colors,faces,solve,rows,cols});
	}
	function garment(name,fabric,path,side,panels,tint,creases=[],details=[]) {
		const L = [0];
		for (let i = 1; i < path.length; i++)
			L.push(L[i-1]+Math.max(3,Math.hypot(...path[i].slice(0,3).map((x,k)=>x-path[i-1][k]))));
		const length = L.at(-1);
		function point(d,a,extra=0) {
			let i = 1;
			while (i < L.length-1 && d > L[i])
				i++;
			const t = (d-L[i-1])/(L[i]-L[i-1]);
			const [y,x,z,w,h,r=0,shape=1] = path[i-1].map((v,k)=>v+(path[i][k]-v)*t);
			let fold = 0;
			for (const [at,slope,size,phase] of creases) {
				const u = (d-at-slope*sin(a+phase)-4*sin(2*a+phase))/(size*1.24);
				const falloff = (.53+.47*cos(a-phase))*(.73+.27*cos(3*a+d*.02+side));
				fold += size*falloff*(Math.exp(-u*u)-.54*Math.exp(-((u-1.25)**2)));
			}
			const seam = Math.min(...panels.map(b=>Math.abs(sin((a-b)*.5))*2*w));
			const ridge = seam < 4 ? 1.7*(1-seam/4) : 0;
			const ease = fold+extra+ridge+.8*sin(7*a+.021*d)*sin(.03*d+a);
			const u = (w+ease)*Math.sign(sin(a))*Math.abs(sin(a))**shape;
			return [side*(x+cos(r)*u),y+sin(r)*u,z+(h+ease)*Math.sign(cos(a))*Math.abs(cos(a))**shape];
		}
		const rows = Math.max(5,Math.ceil(length/4));
		for (let k = 1; k < panels.length; k++) {
			const a = panels[k-1], span = panels[k]-a;
			const n = Math.max(9,Math.ceil(span*path[1][3]/6));
			sheet(name+"."+k,fabric,rows,n,(v,u)=>{
				const p = point(length*v,a+span*u);
				return [...p,u===0||u===1 ? .49 : 1];
			},tint,side<0,true);
		}
		// Turn the exposed edges inward, returning under the outer panel.
		for (const end of (name==="seat" ? [0] : [0,1]))
			sheet(name+".hem"+end,fabric,4,64,(v,u)=>{
				const [d,e] = [[7,.4],[4,1.7],[0,1.8],[0,-2],[6,-2.1]][Math.round(v*4)];
				return point(end*length+(end?-d:d),u*2*pi,e);
			},trim,(side<0)!==!end);
		const radius = path[1][3];
		function tape(label,start,stop,a,b,height,color,stitches=false) {
			const m = Math.max(2,Math.ceil((stop-start)/2));
			sheet(name+"."+label,fabric,m,Math.max(6,Math.ceil((b-a)*radius/6)),(v,u)=>{
				const d = start+(stop-start)*v;
				let bias = 0;
				if (label.startsWith("lace"))
					bias = (u-.5)*13*(Number(label.slice(4))%2 ? 1 : -1);
				else if (label==="back-yoke")
					bias = 24*sin(pi*u);
				else if (label==="flap")
					bias = 7*sin(pi*u);
				const edge = Math.min(1,u*6,6-u*6,(d-start)/2,(stop-d)/2);
				const raise = stitches ? (Math.round(v*m)%3 ? 1.2 : 0) : 0;
				return [...point(d+bias,a+(b-a)*u,.45+height*edge+raise),stitches && !raise ? .16 : .75+.25*edge];
			},color,side<0);
		}
		for (const [k,a] of panels.slice(1).entries())
			tape("seam"+k,1,length-1,a+2/radius,a+3.4/radius,1,thread,true);
		for (const [label,s,e,a,b,h,color,stitch] of details)
			tape(label,s*length,e*length,a,b,h,color,stitch);
	}
	const torso = [[1085,0,4,43,45],[1067,0,-2,121,66],[1020,0,1,115,79],[970,0,5,106,84],[908,0,1,93,76],[844,0,0,90,77],[791,0,-10,112,88],[753,0,-20,133,103],[738,0,-20,132,102]];
	garment("jacket","jersey",torso,1,[0,.92,1.98,pi,2*pi-1.98,2*pi-.92,2*pi],twill,
		[[98,24,6,.3],[169,-23,7,-1],[204,21,8,1],[231,29,6,.6],[264,-18,8,2],[304,17,7,-.5],[329,-11,5,1]],
		[["back-yoke",.09,.13,1.91,4.37,2,trim],["placket",0,1,-.11,.11,3,ink],["zip",0,1,-.025,.025,4,thread,true],
		["pocket",.18,.42,-.86,-.19,5,ink],["flap",.18,.25,-.89,-.17,8,trim],
		["welt",.56,.8,.59,.7,4,ink],["weltL",.56,.8,-.7,-.59,4,ink],
		["waist",.90,.99,-pi,pi,3,ink],["zipper-pull",.10,.153,-.045,.044,7,thread],["chest-welt",.21,.24,.21,.86,4,ink]]);
	garment("collar","leather",[[1100,0,7,39,43],[1096,0,7,40,44],[1084,0,5,45,47],[1064,0,0,69,59]],1,[0,pi,2*pi],hide,[[17,4,1.5,1]],[["fastener",.12,.86,-.35,.39,3,trim],["tab",.19,.78,.09,.31,5,ink]]);
	garment("seat","denim",[[787,0,-16,111,89],[745,0,-20,123,97],[700,0,-21,123,88],[656,0,-12,110,68]],1,[0,1.55,pi,4.73,2*pi],[.028,.033,.041],[[91,21,6,0]]);
	for (const side of [-1,1]) {
		const id = side<0 ? ".L" : ".R";
		const cuts = [-.84,1.05,3.82,2*pi-.84];
		garment("sleeve"+id,"jersey",[[1046,77,-4,45,52,.5],[1030,125,-10,48,52,.72],[976,177,-19,41,43,.78],[922,242,-25,39,39,.78],[897,266,-21,41,41,.78],[864,301,-8,38,40,.78],[818,350,14,30,32,.78]],side,cuts,twill,
			[[57,10,5,side],[110,15,6,1],[157,-14,5,-.3],[184,17,8,side],[208,13,7,1],[238,-16,6,2],[280,9,5,-1]],
			[["cuff",.87,1,-.84,2*pi-.84,3,ink],["yoke",.05,.29,.14,2.5,3,trim]]);
		garment("glove"+id,"leather",[[852,313,0,42,43,.78],[837,330,6,39,38,.78],[795,369,28,28,30,.78],[762,405,43,29,36,.78],[743,420,50,24,31,.78]],side,cuts,hide,
			[[58,6,4,.4],[75,-7,3,-.6]],[["strap",.36,.49,-.84,2*pi-.84,3,trim],["palm",.59,.91,.2,2.5,3,ink],...Array.from({length:4},(_,i)=>["dart"+i,.63,.91,.36+i*.55,.41+i*.55,4,trim,true])]);
		garment("trousers"+id,"denim",[[726,57,-21,60,78],[680,60,-15,61,78],[622,62,1,60,74],[548,65,8,53,70],[467,67,12,48,61],[404,68,11,47,54],[360,70,1,48,55],[310,73,-12,44,49],[261,75,-23,39,47],[205,75,-31,35,42]],side,cuts,[.028,.033,.041],
			[[85,17,8,side],[109,-30,6,.8],[151,27,8,1],[206,-28,7,1.1],[253,20,7,-.7],[283,-17,9,.5],[311,22,8,2.7],[343,-19,7,3],[381,20,9,1],[407,13,8,side],[429,-14,6,1],[462,12,6,-.5]],
			[...(side<0 ? [["loopTop",.287,.333,-.84,2*pi-.84,3,ink],["loopLow",.434,.477,-.84,2*pi-.84,3,ink]] : [["cargo",.21,.44,.54,2.29,7,hide],["flap",.21,.28,.48,2.33,11,trim]]),["knee",.59,.75,-.79,.97,2,trim]]);
		const boot = [[296,75,-19,48,54,0,.91],[273,75,-21,48,54,0,.91],[220,75,-28,43,51,0,.92],[156,75,-34,35,44,0,.89],[107,73,-26,35,45,0,.81],[80,71,-13,36,55,0,.78],[59,70,8,40,81,0,.73],[45,70,14,43,95,0,.64],[17,70,13,44,98,0,.63]];
		garment("boot"+id,"leather",boot,side,cuts,hide,[[88,13,5,1],[128,-12,5,1],[161,8,5,2],[190,-9,6,0],[207,9,5,.8]],
			[["top",0,.075,-.84,2*pi-.84,3,trim],["tongue",.06,.74,-.44,.44,2,ink],["toe",.81,.998,-1.07,1.07,4,trim],["vamp",.82,.84,-1.08,1.08,5,ink],["heel",.58,.98,2.1,4.18,3,ink],
			...Array.from({length:7},(_,i)=>["lace"+i,.11+i*.088,.126+i*.088,-.61,.61,5,trim])]);
		sheet("sole"+id+".tread","leather",28,14,(v,u)=>{
			const t = v*2-1;
			const w = 45*Math.max(.0001,1-Math.abs(t)**3.28)**.305;
			return [70*side+(u*2-1)*w,1+.7*Math.cos(v*28*Math.PI),13+100*t];
		},ink);
		garment("sole"+id,"leather",[[22,70,13,46,101,0,.61],[17,70,13,47,102,0,.61],[5,70,13,47,102,0,.61],[1,70,13,45,100,0,.61]],side,[0,pi,2*pi],ink);
	}
	return pieces;
}
