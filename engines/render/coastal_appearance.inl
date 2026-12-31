// Hardware-independent shallow ray marches against the optically visible bed.
// The surface shading point is the rasterized kernel surface, not a second height mesh.
COAST_FN int coast_optical_index(int n, int x, int z) {
	return 6 * ((z < 0 ? 0 : z >= n ? n-1 : z)*n + (x < 0 ? 0 : x >= n ? n-1 : x));
}

COAST_FN float coast_sample(int base, int n, float step, O3 p, int c OPT_ARGS) {
	float x = clamp(p.x/step,0.f,float(n-1)), z = clamp(p.z/step,0.f,float(n-1));
	int i = int(x), j = int(z);
	return mix(mix(OPTICS[base+coast_optical_index(n,i,j)+c], OPTICS[base+coast_optical_index(n,i+1,j)+c], x-float(i)),
	           mix(OPTICS[base+coast_optical_index(n,i,j+1)+c], OPTICS[base+coast_optical_index(n,i+1,j+1)+c], x-float(i)), z-float(j));
}

COAST_FN float coast_hit(int base, int n, float step, O3 p, O3 ray, float nearStep OPT_ARGS) {
	float a = 0.f, b = nearStep;
	for (int i = 0; i < 17; ++i) {
		O3 s = p + ray*b;
		if (s.x < 0.f || s.z < 0.f || max(s.x,s.z) > float(n-1)*step) return -1.f;
		if (s.y <= coast_sample(base,n,step,s,0 OPT_PASS)) {
			for (int k = 0; k < 4; ++k) {
				float m = .5f*(a+b);
				O3 v = p + ray*m;
				if (v.y > coast_sample(base,n,step,v,0 OPT_PASS)) a=m;
				else b=m;
			}
			return b;
		}
		a=b;
		b=b*1.45f+nearStep;
	}
	return -1.f;
}

COAST_FN O3 coast_color(int base, int n, float step, O3 hit OPT_ARGS) {
	return O3(coast_sample(base,n,step,hit,2 OPT_PASS),
	          coast_sample(base,n,step,hit,3 OPT_PASS),
	          coast_sample(base,n,step,hit,4 OPT_PASS));
}

COAST_FN O3 coast_ray(O3 view, O3 n, float eta) {
	float c = clamp(dot(n,view), 0.f, 1.f);
	return view*(-eta) + n*(eta*c-sqrt(max(0.f,1.f-eta*eta*(1.f-c*c))));
}

COAST_FN O4 coast_shade(O3 p, O3 normal, O3 view, float film, O3 sun, O3 beam, O3 ambient OPT_ARGS) {
	int base = int(OPTICS[32]), n = int(OPTICS[33]);
	float step = OPTICS[34], model = OPTICS[35], limit = float(n-1)*step;
	if (base == 0 || film < 1.54f || view.y < -.01f || p.x < 0.f || p.z < 0.f || max(p.x,p.z) > limit)
		return O4(0.f,0.f,0.f,0.f);
	float level = coast_sample(base,n,step,p,1 OPT_PASS);
	float floorY = coast_sample(base,n,step,p,0 OPT_PASS);
	if (max(level,p.y) <= floorY + .006f)
		return O4(0.f,0.f,0.f,0.f);
	O3 w = normal.y < 0.f ? normal * -1.f : normal;
	float foam = clamp((2.f-film)/.45f,0.f,1.f);
	// The reflection and transmission rays need the same small-wave normal.
	O3 small = OPT_RIPPLES;
	float fine = 1.f-.72f*(1.f-exp(-4.f*foam));
	w = normalize(O3(w.x*.75f-small.x*fine,w.y,w.z*.75f-small.y*fine));
	if (dot(w,view) < .02f) w = normalize(w+view*(.03f-dot(w,view)));
	float nv = clamp(dot(w,view),.015f,1.f);
	float F = .021f + .979f*pow(1.f-nv,5.f);
	O3 refl = w*(2.f*nv)-view;
	O3 ray = coast_ray(view,w,1.f/1.34f);
	float depth = max(p.y-floorY,.01f), waterStep = max(.12f,step*.30f);
	float seen = coast_hit(base,n,step,p,ray,waterStep OPT_PASS);
	O3 hit = p + ray*(seen > 0.f ? seen : depth/max(-ray.y,.3f));
	depth = max(p.y-hit.y,.01f);
	O3 albedo = coast_color(base,n,step,hit OPT_PASS);
	O3 solarRay = coast_ray(sun,O3(0.f,1.f,0.f),1.f/1.34f);
	O3 entry = hit - solarRay*(depth/max(-solarRay.y,.3f));
	float gain = coast_sample(base,n,step,entry,5 OPT_PASS);
	float ca = mix(.85f,pow(clamp(gain,.1f,4.f),1.45f)*.97f,.88f);
	float mirrorHit = coast_hit(base,n,step,p+O3(0.f,.02f,0.f),refl,waterStep OPT_PASS);
	refl.y = max(.012f,refl.y);
	O3 reflected = OPT_SKY;
	if (mirrorHit > 0.f)
		reflected = coast_color(base,n,step,p+refl*mirrorHit OPT_PASS) * (ambient*.45f + beam*.30f);
	float D = depth*model, mv = clamp(-ray.y,.64f,1.f), ms = -solarRay.y;
	float x[6], h0[12], h1[12], y[12];
	x[0] = log(clamp(D*mix(.62f,1.f,smoothstep(.2f,1.4f,D)),.01f,25.f))*.35f;
	x[1] = (mv-.8f)*4.f; x[2] = (ms-.85f)*5.f;
	x[3] = albedo.x*2.f-.6f; x[4] = albedo.y*2.f-.6f; x[5] = albedo.z*2.f-.6f;
	int m = base + n*n*6;
	for (int j = 0; j < 12; ++j) {
		float a = OPTICS[m+72+j];
		for (int i = 0; i < 6; ++i) a += x[i]*OPTICS[m+i*12+j];
		h0[j] = a/(1.f+abs(a));
	}
	for (int j = 0; j < 12; ++j) {
		float a = OPTICS[m+228+j];
		for (int i = 0; i < 12; ++i) a += h0[i]*OPTICS[m+84+i*12+j];
		h1[j] = a/(1.f+abs(a));
	}
	for (int j = 0; j < 12; ++j) {
		float a = OPTICS[m+384+j];
		for (int i = 0; i < 12; ++i) a += h1[i]*OPTICS[m+240+i*12+j];
		y[j] = log(1.f+exp(clamp(a,-24.f,24.f)));
	}
	float s = clamp(sun.y,0.f,1.f);
	O3 Es = beam*(s*(.979f-.979f*pow(1.f-s,5.f)));
	float gray = dot(ambient,O3(.3f,.5f,.2f));
	O3 Ek = mix(O3(gray,gray,gray),ambient,.75f);
	O3 tail = O3(y[9],y[10],y[11])*.2f;
	O3 water = (O3(y[0],y[1],y[2])*.006f + O3(y[3],y[4],y[5])*(.2f*ca))*Es
		+ (O3(y[6],y[7],y[8])*.006f+tail)*Ek + tail*Es*O3(.17f,.19f,.175f);
	water = water*(1.75f/1.7956f*(1.f-F));
	water = mix(water,O3(.90f,1.04f,1.02f)*dot(water,O3(.25f,.5f,.25f)),.85f*smoothstep(.4f,1.2f,D)*(1.f-smoothstep(3.2f,7.f,D)));
	float coverage = (1.f-exp(-foam*2.4f))*smoothstep(0.f,.12f,D);
	O3 aerated = mix(O3(.052f,.104f,.102f),O3(.150f,.195f,.195f),smoothstep(.35f,.85f,foam));
	water = mix(water,aerated*(Es+Ek)*(1.f-F),min(.9f*coverage,.85f));
	O3 result = water+reflected*F;
	O3 froth = O3(.78f,.86f,.83f)*(Ek*.31831f+beam*(.31831f*max(0.f,dot(w,sun))));
	result = mix(result,froth,smoothstep(.12f,.95f,foam)*coverage);
	return O4(result.x,result.y,result.z,1.f);
}
