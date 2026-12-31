export function glslNetwork(name, layers) {
	const vecs = n => Math.ceil(n / 4);
	const value = n => Number.isInteger(n) ? n + ".0" : String(n);
	let code = `void ${name}(in vec4 x[${vecs(layers[0].i)}],out vec4 y[${vecs(layers.at(-1).o)}]){\n`;
	layers.forEach(({ i, o, w, b }, l) => {
		for (let g = 0; g < vecs(o); g++) {
			const terms = [];
			for (let h = 0; h < vecs(i); h++) {
				const matrix = Array.from({ length: 16 }, (_, p) => {
					const a = h * 4 + (p >> 2), c = g * 4 + p % 4;
					return value(a < i && c < o ? w[a * o + c] : 0);
				});
				const input = l ? `h${l - 1}_${h}` : `x[${h}]`;
				terms.push(`mat4(${matrix.join(",")})*${input}`);
			}
			const bias = Array.from({ length: 4 }, (_, p) => value(b[g * 4 + p] ?? 0)).join(",");
			const expr = `${terms.join("+")}+vec4(${bias})`;
			if (l < layers.length - 1) {
				const id = `h${l}_${g}`;
				code += `vec4 ${id}=${expr}; ${id}/=1.+abs(${id});\n`;
			} else code += `y[${g}]=${expr};\n`;
		}
	});
	return code + "}\n";
}

// The transfer model consumes bottom albedo, water depth and incident angles;
// the host still supplies the geometry, refracted hit, light and caustic gain.
export function waterTransfer(fragment, layers) {
	const widths = [6, 12, 12, 12];
	if (!Array.isArray(layers) || layers.length !== 3 || layers.some((l, k) =>
		!l || l.i !== widths[k] || l.o !== widths[k + 1] ||
		!Array.isArray(l.w) || l.w.length !== l.i * l.o || !Array.isArray(l.b) || l.b.length !== l.o ||
		![...l.w, ...l.b].every(v => typeof v === "number" && Number.isFinite(v) && Math.abs(v) <= 100)))
		throw new RangeError("Water transfer expects three finite layers of widths 6, 12, 12, 12.");
	const signature = "void main() {\n  vec2 s = stillAt(at.xz);";
	const insertion = "  // Paint is as bright";
	if (!fragment.includes(signature) || !fragment.includes(insertion))
		throw new Error("Water transfer needs the standing-water shader.");
	return fragment.replace(signature, `
uniform sampler2D transferBed;
uniform float transferScale;
${glslNetwork("waterTransferNet", layers)}
vec3 coastalTransfer(float h, vec3 al, vec3 refracted, vec3 sun, vec3 sunLight, vec3 skyLight, float vis, float ca) {
	float mv=clamp(-refracted.y,.64,1.), ms=sqrt(max(0.,1.-dot(sun.xz,sun.xz)/1.7956));
	float d=clamp(h*mix(.62,1.,smoothstep(.2,1.4,h)),.01,25.);
	vec4 x[2],y[3];
	x[0]=vec4(log(d)*.35,(mv-.8)*4.,(ms-.85)*5.,al.r*2.-.6);
	x[1]=vec4(al.gb*2.-.6,0.,0.);
	waterTransferNet(x,y);
	for (int i=0;i<3;i++) y[i]=log(1.+exp(clamp(y[i],-40.,24.)));
	vec3 sunBeam=sunLight*max(sun.y,0.)*(1.-.021-.979*pow(1.-clamp(sun.y,0.,1.),5.));
	vec3 skyBeam=mix(vec3(dot(skyLight,vec3(.3,.5,.2))),skyLight,.75);
	vec3 w=(y[0].xyz*.006*mix(.6,1.,vis)+vec3(y[0].w,y[1].xy)*.2*vis*ca)*sunBeam
		+(vec3(y[1].zw,y[2].x)*.006+y[2].yzw*.2)*skyBeam+y[2].yzw*.2*sunBeam*vec3(.17,.19,.175);
	w*=1.75/1.7956;
	return mix(w,dot(w,vec3(.25,.5,.25))*vec3(.90,1.04,1.02),.85*smoothstep(.4,1.2,h)*(1.-smoothstep(3.2,7.,h)));
}
${signature}`).replace(insertion, `
  vec3 bottomColor = textureLod(transferBed, u, 0.0).rgb;
  vec3 learned = coastalTransfer(deep * transferScale, bottomColor * bottomColor, in_, keyWay.xyz, keyColor.rgb,
    PI * roundOn(at, vec3(0.0, 1.0, 0.0)), key, gather);
  under = mix(under, learned, smoothstep(0.003, 0.075, deep) * step(texture(depth, u).r, 0.9999));
${insertion}`);
}
