// A room seen through its window, for CPU, Metal and Vulkan alike. The room is
// 25 photos taken through the one opening, each with the metres from the
// opening straight into the room at every point, and a coarse field of the
// distance to the nearest surface, laid out in the table of around.hpp:
//
//   0..8   width, height and depth of the room, metres from the opening to the
//          end of what is stored, photo across and up in points, levels of the
//          colour, cells of the guide to a side, brightness stored as white
//   9..11  where the colour, the depth and the guide begin, from the room's start
//
// A colour is a point to a number, r * 65536 + g * 256 + b, 8 bits each in a
// gamma of 2.2; level by level, photo by photo, rows from the top. A window is
// 20 numbers: its top left corner, the unit vectors to its right and up, its
// width and height, the part u0 v0 u1 v1 of the opening it shows, where its
// room begins over 64, the gain of its colour and the strength of its glass.
//
// Distances in metres below suit rooms 6.4 m deep and grow with the depth; how
// near a surface the depths are asked is never less than a cell of the guide.

COAST_FN float pane_scale(float depth) { return clamp(depth / 6.4f, .25f, 2.f); }
// Where the cameras stand across and up, in widths and heights of the opening.
COAST_FN float pane_kx(int i) { return i == 0 ? -1.5f : i == 4 ? 1.5f : float(i - 2) * .5f; }
COAST_FN float pane_ky(int j) { return j == 0 ? -2.5f : j == 4 ? 2.5f : float(j - 2) * .5f; }
COAST_FN int pane_interval(float a) { return a < -.5f ? 0 : a < 0.f ? 1 : a < .5f ? 2 : 3; }

// Where the line from camera k to a point of the room crosses the opening: that
// is the point of its photo that shows it.
COAST_FN O2 pane_project(float u, float v, float t, float kx, float ky) {
	return O2(.5f + (u - .5f - kx * t) / (1.f + t), .5f + (v - .5f - ky * t) / (1.f + t));
}

// Nearest point only, never filtered. Outside the photo the answer is 0, "sees nothing".
COAST_FN float pane_texel(int base, int layer, int x, int y OPT_ARGS) {
	int w = int(OPTICS[base+4]), h = int(OPTICS[base+5]);
	if (x < 0 || y < 0 || x >= w || y >= h) return 0.f;
	return OPTICS[base + int(OPTICS[base+10]) + (layer*h + y)*w + x];
}
COAST_FN float pane_depth(int base, int layer, O2 uv OPT_ARGS) {
	return pane_texel(base, layer, int(floor(uv.x*OPTICS[base+4])), int(floor(uv.y*OPTICS[base+5])) OPT_PASS);
}
// The four photos about a ray, corner n of the cell i, j.
COAST_FN O2 pane_corner(int i, int j, int n, float u, float v, float t) {
	return pane_project(u, v, t, pane_kx(i + (n & 1)), pane_ky(j + (n >> 1)));
}
COAST_FN O4 pane_depths(int base, int i, int j, float u, float v, float z OPT_ARGS) {
	float t = z / OPTICS[base+2];
	int l = j*5 + i;
	return O4(pane_depth(base, l,   pane_corner(i,j,0,u,v,t) OPT_PASS), pane_depth(base, l+1, pane_corner(i,j,1,u,v,t) OPT_PASS),
	          pane_depth(base, l+5, pane_corner(i,j,2,u,v,t) OPT_PASS), pane_depth(base, l+6, pane_corner(i,j,3,u,v,t) OPT_PASS));
}
// The furthest of the four that count. A photo that sees past a point shows it
// to be empty.
COAST_FN float pane_furthest(O4 d, O4 s) { return max(max(d.x*s.x, d.y*s.y), max(d.z*s.z, d.w*s.w)); }

COAST_FN float pane_guide(int base, float u, float v, float z OPT_ARGS) {
	int n = int(OPTICS[base+7]), at = base + int(OPTICS[base+11]);
	float top = float(n - 1);
	float x = clamp(u*float(n) - .5f, 0.f, top), y = clamp(v*float(n) - .5f, 0.f, top), w = clamp(z/OPTICS[base+3]*float(n) - .5f, 0.f, top);
	int i = min(int(x), n - 2), j = min(int(y), n - 2), k = min(int(w), n - 2);
	float tx = x - float(i), ty = y - float(j), tz = w - float(k);
	int a = at + (k*n + j)*n + i, up = n*n;
	float front = mix(mix(OPTICS[a], OPTICS[a+1], tx), mix(OPTICS[a+n], OPTICS[a+n+1], tx), ty);
	float back = mix(mix(OPTICS[a+up], OPTICS[a+up+1], tx), mix(OPTICS[a+up+n], OPTICS[a+up+n+1], tx), ty);
	return mix(front, back, tz);
}

COAST_FN O3 pane_colour_texel(int at OPT_ARGS) {
	int c = int(OPTICS[at]), r = c / 65536, g = c / 256 - r*256, b = c - (c / 256)*256;
	return O3(pow(float(r)/255.f, 2.2f), pow(float(g)/255.f, 2.2f), pow(float(b)/255.f, 2.2f));
}
// One level of one photo, bilinear, held at its edges.
COAST_FN O3 pane_level(int base, int layer, int level, O2 uv OPT_ARGS) {
	int w = int(OPTICS[base+4]), h = int(OPTICS[base+5]), at = base + int(OPTICS[base+9]);
	for (int l = 0; l < level; ++l) {
		at += 25*w*h;
		w = max(w / 2, 1); h = max(h / 2, 1);
	}
	at += layer*w*h;
	float x = clamp(uv.x*float(w) - .5f, 0.f, float(w - 1)), y = clamp(uv.y*float(h) - .5f, 0.f, float(h - 1));
	int i = int(x), j = int(y), i1 = min(i + 1, w - 1), j1 = min(j + 1, h - 1);
	float tx = x - float(i), ty = y - float(j);
	return mix(mix(pane_colour_texel(at + j*w + i OPT_PASS), pane_colour_texel(at + j*w + i1 OPT_PASS), tx),
	           mix(pane_colour_texel(at + j1*w + i OPT_PASS), pane_colour_texel(at + j1*w + i1 OPT_PASS), tx), ty);
}
COAST_FN O3 pane_colour(int base, int layer, O2 uv, float lod OPT_ARGS) {
	int level = int(lod);
	O3 c = pane_level(base, layer, level, uv OPT_PASS);
	if (lod > float(level)) c = mix(c, pane_level(base, layer, level + 1, uv OPT_PASS), lod - float(level));
	return c;
}

// A photo is trusted less near a silhouette, where its filtered colour takes in
// what is in front: unless all four points about the spot agree on the depth.
COAST_FN float pane_coverage(int base, int layer, O2 uv, float z OPT_ARGS) {
	int x = int(floor(uv.x*OPTICS[base+4] - .5f)), y = int(floor(uv.y*OPTICS[base+5] - .5f));
	float off = max(max(abs(pane_texel(base,layer,x,y OPT_PASS) - z), abs(pane_texel(base,layer,x+1,y OPT_PASS) - z)),
	                max(abs(pane_texel(base,layer,x,y+1 OPT_PASS) - z), abs(pane_texel(base,layer,x+1,y+1 OPT_PASS) - z)));
	float k = pane_scale(OPTICS[base+2]);
	return mix(1.f, .06f, smoothstep(.09f*k, .225f*k, off));
}

// None of the four sees this point: all 25 are asked, and those that agree on
// the depth and look from a like angle count most.
COAST_FN O3 pane_everyone(int base, float ax, float ay, float u, float v, float z, float lod OPT_ARGS) {
	float deep = OPTICS[base+2], wide = OPTICS[base]/deep, high = OPTICS[base+1]/deep, k = pane_scale(deep), weight = 0.f;
	O3 sum = O3(0.f,0.f,0.f);
	for (int i = 0; i < 25; ++i) {
		float kx = pane_kx(i - (i/5)*5), ky = pane_ky(i/5);
		O2 uv = pane_project(u, v, z/deep, kx, ky);
		float d = pane_depth(base, i, uv OPT_PASS);
		if (d <= 0.f) continue;
		float error = (d - z)*(36.f/k), tx = (ax - kx)*wide, ty = (ay - ky)*high;
		float w = 1.f/((1.f + error*error)*(.0025f + tx*tx + ty*ty));
		w *= w;
		sum = sum + pane_colour(base, i, uv, lod OPT_PASS)*w;
		weight += w;
	}
	return sum*(1.f/max(weight, 1e-18f));
}

// Linear colour, as stored, of what the ray through (u, v) of the opening meets;
// mx and my are the metres it goes right and up for each metre into the room.
COAST_FN O3 pane_room(int base, float u, float v, float mx, float my, float lod OPT_ARGS) {
	float wide = OPTICS[base], high = OPTICS[base+1], deep = OPTICS[base+2], k = pane_scale(deep);
	float su = mx/wide, sv = -my/high;
	float axial = 1.f/sqrt(1.f + mx*mx + my*my);  // depth gained per metre of ray
	// Where the ray leaves the box.
	float ex = (.5f - (su < 0.f ? -1.f : 1.f)*(u - .5f))/max(abs(su), 1e-7f);
	float ey = (.5f - (sv < 0.f ? -1.f : 1.f)*(v - .5f))/max(abs(sv), 1e-7f);
	float end = max(1e-4f, min(deep, min(ex, ey)));
	// The ray followed back to the plane the cameras stand on: its place among them.
	float ax = su*deep - (u - .5f), ay = sv*deep - (v - .5f);
	int i = pane_interval(ax), j = pane_interval(ay);
	float fx = clamp((ax - pane_kx(i))/(pane_kx(i+1) - pane_kx(i)), 0.f, 1.f);
	float fy = clamp((ay - pane_ky(j))/(pane_ky(j+1) - pane_ky(j)), 0.f, 1.f);
	// Photos fade out before others take their place, or whole things pop.
	float l0 = smoothstep(0.f, .05f, 1.f - fx), l1 = smoothstep(0.f, .05f, 1.f - fy);
	float r0 = smoothstep(0.f, .05f, fx), r1 = smoothstep(0.f, .05f, fy);
	if (i == 3) l0 = 1.f;
	if (j == 3) l1 = 1.f;
	if (i == 0) r0 = 1.f;
	if (j == 0) r1 = 1.f;
	O4 bilinear = O4((1.f-fx)*(1.f-fy), fx*(1.f-fy), (1.f-fx)*fy, fx*fy);
	O4 support = O4(l0*l1, r0*l1, l0*r1, r0*r1);

	// The first surface: steps along the guide, depths only near a surface.
	float lo = 0.f, hi = end, before = 1.f, after = 0.f, z = 0.f;
	for (int step = 0; step < 34; ++step) {
		float room = pane_guide(base, u + su*z, v + sv*z, z OPT_PASS);
		float cell = max(max(wide, high), deep + .02f)/OPTICS[base+7];
		if (room < max(.05f*k, .75f*cell)) {
			float gap = pane_furthest(pane_depths(base,i,j,u + su*z,v + sv*z,z OPT_PASS), support) - z;
			if (gap <= 0.f) { hi = z; after = gap; break; }
			before = gap;
		} else {
			before = room*axial;
		}
		lo = z;
		z += max(.022f*k, .99f*room)*axial;
		if (z >= end) break;
	}
	// One secant step, kept away from the ends, then a last interpolation.
	float mid = mix(lo, hi, clamp(before/max(before - after, 1e-5f), .1f, .9f));
	float gap = pane_furthest(pane_depths(base,i,j,u + su*mid,v + sv*mid,mid OPT_PASS), support) - mid;
	if (gap > 0.f) { lo = mid; before = gap; } else { hi = mid; after = gap; }
	z = mix(lo, hi, clamp(before/max(before - after, 1e-5f), .04f, .96f));
	O4 d = pane_depths(base,i,j,u + su*z,v + sv*z,z OPT_PASS);

	// All four can be blocked well in front of the point: follow the guide further.
	if (pane_furthest(d, support) < z - .35f*k) {
		for (int step = 0; step < 4; ++step) {
			float room = pane_guide(base, u + su*z, v + sv*z, z OPT_PASS);
			if (room <= 0.f || z >= end) break;
			z = min(z + min(max(room, .012f*k)*axial, .25f*k), end);
		}
		d = pane_depths(base,i,j,u + su*z,v + sv*z,z OPT_PASS);
	}

	// The photos that see the point, blended.
	float match = .04f*k, pu = u + su*z, pv = v + sv*z, t = z/deep;
	O4 e = O4(abs(d.x - z)/match + 3.f*(1.f - support.x), abs(d.y - z)/match + 3.f*(1.f - support.y),
	          abs(d.z - z)/match + 3.f*(1.f - support.z), abs(d.w - z)/match + 3.f*(1.f - support.w));
	float w0 = d.x <= 0.f ? 0.f : (mix(bilinear.x, sqrt(bilinear.x), .4f) + .004f*support.x)/(1.f + e.x*e.x);
	float w1 = d.y <= 0.f ? 0.f : (mix(bilinear.y, sqrt(bilinear.y), .4f) + .004f*support.y)/(1.f + e.y*e.y);
	float w2 = d.z <= 0.f ? 0.f : (mix(bilinear.z, sqrt(bilinear.z), .4f) + .004f*support.z)/(1.f + e.z*e.z);
	float w3 = d.w <= 0.f ? 0.f : (mix(bilinear.w, sqrt(bilinear.w), .4f) + .004f*support.w)/(1.f + e.w*e.w);
	int l = j*5 + i;
	O2 q0 = pane_corner(i,j,0,pu,pv,t), q1 = pane_corner(i,j,1,pu,pv,t), q2 = pane_corner(i,j,2,pu,pv,t), q3 = pane_corner(i,j,3,pu,pv,t);
	w0 *= pane_coverage(base, l, q0, z OPT_PASS);
	w1 *= pane_coverage(base, l+1, q1, z OPT_PASS);
	w2 *= pane_coverage(base, l+5, q2, z OPT_PASS);
	w3 *= pane_coverage(base, l+6, q3, z OPT_PASS);
	float total = w0 + w1 + w2 + w3;
	if (min(min(e.x, e.y), min(e.z, e.w)) > 1.25f || total < 1e-4f) return pane_everyone(base, ax, ay, pu, pv, z, lod OPT_PASS);
	O3 sum = pane_colour(base, l, q0, lod OPT_PASS)*w0 + pane_colour(base, l+1, q1, lod OPT_PASS)*w1
	       + pane_colour(base, l+5, q2, lod OPT_PASS)*w2 + pane_colour(base, l+6, q3, lod OPT_PASS)*w3;
	return sum*(1.f/total);
}

// Light of the pane of window `index` at p, seen along `ray` from `away` metres,
// with `ambient` for its reflection where the sky is not filled in.
COAST_FN O3 pane_seen(int index, O3 p, O3 ray, float away, O3 ambient OPT_ARGS) {
	int at = int(OPTICS[37])*64 + index*20;
	O3 corner = O3(OPTICS[at], OPTICS[at+1], OPTICS[at+2]), right = O3(OPTICS[at+3], OPTICS[at+4], OPTICS[at+5]),
	   up = O3(OPTICS[at+6], OPTICS[at+7], OPTICS[at+8]);
	float width = OPTICS[at+9], height = OPTICS[at+10], u0 = OPTICS[at+11], v0 = OPTICS[at+12], du = OPTICS[at+13] - u0, dv = OPTICS[at+14] - v0;
	int base = int(OPTICS[at+15])*64;
	if (OPTICS[38] == 0.f) ray = O3(OPTICS[40], OPTICS[41], OPTICS[42]);  // a parallel view
	O3 out_of = cross(right, up), within = p - corner;
	float into = max(-dot(ray, out_of), 1e-5f);
	float u = u0 + du*clamp(dot(within, right)/width, 0.f, 1.f), v = v0 + dv*clamp(-dot(within, up)/height, 0.f, 1.f);
	float wide = OPTICS[base], high = OPTICS[base+1], across = du*wide/width, upward = dv*high/height;
	float mx = dot(ray, right)/into*across, my = dot(ray, up)/into*upward;
	// Photo points under one point of the picture.
	float foot = (OPTICS[38] == 0.f ? OPTICS[39] : away*OPTICS[38])/max(into, .05f)*max(across, upward);
	float texels = foot*max(OPTICS[base+4]/wide, OPTICS[base+5]/high);
	float lod = clamp(log(max(texels, 1e-6f))*1.4426950f - .3f, 0.f, OPTICS[base+6] - 1.f);
	O3 room = pane_room(base, u, v, mx, my, lod OPT_PASS)*OPTICS[base+8];
	room = room*O3(OPTICS[at+16], OPTICS[at+17], OPTICS[at+18]);
	float glass = OPTICS[at+19];
	if (glass <= 0.f) return room;
	float c = 1.f - clamp(into, 0.f, 1.f), back = glass*(.04f + .96f*c*c*c*c*c);
	O3 mirrored = ambient;
	if (OPTICS[0] > 0.f) mirrored = ROOM_SKY(normalize(ray + out_of*(2.f*into)));
	return room*(1.f - back) + mirrored*back;
}
