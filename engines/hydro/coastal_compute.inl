// Storage uses model-space bed, cell-centred momentum and one shared outward
// flux per face. Each pass is a full device barrier between stencil stages.
struct Node { float h, b, e, wet; V2 u; };

INLINE float coast_ease(float a, float b, float x) {
  float t = clamp((x - a) / (b - a), 0.0, 1.0);
  return t * t * (3.0 - 2.0 * t);
}

INLINE int coast_at(int x, int z, int n) {
  return clamp(z, 0, n - 1) * n + clamp(x, 0, n - 1);
}

INLINE Node coast_cell(int i, bool turn COAST_READ) {
  V4 s = inputState[i];
  float h = s.x, b = modelBed[i].x;
  V2 u = s.yz * (2.0 * h / (h * h + max(1e-4, h * h)));
  Node c; c.h=h; c.b=b; c.e=h+b; c.wet=min(1.0,h/0.02); c.u=turn?u.yx:u;
  return c;
}

INLINE float coast_root(float v) { return sqrt(max(0.0, v) + 1e-4) - 0.01; }

INLINE void coast_face(Node a, Node b, Node c, Node d, Node bu, Node bd, Node cu, Node cd,
                       float wall, OUT(V4) f, OUT(V2) push COAST_READ) {
  f = V4(0.0);
  push = V2(0.0);
  float bm = max(max(b.b, c.b), wall);
  float wL = max(0.0, b.e - bm), wR = max(0.0, c.e - bm), hf = max(wL, wR);
  if (hf <= 0.0) return;
  float x[18];
  x[0] = (wR - wL) * 6.0;
  x[1] = (b.e - a.e) * a.wet * b.wet * 6.0;
  x[2] = (d.e - c.e) * d.wet * c.wet * 6.0;
  x[3] = ((bu.e - b.e) * bu.wet - (bd.e - b.e) * bd.wet) * b.wet * 3.0;
  x[4] = ((cu.e - c.e) * cu.wet - (cd.e - c.e) * cd.wet) * c.wet * 3.0;
  x[5] = a.u.x; x[6] = b.u.x; x[7] = c.u.x; x[8] = d.u.x;
  x[9] = b.u.y; x[10] = c.u.y; x[11] = (bu.u.y - bd.u.y + cu.u.y - cd.u.y) * 0.25;
  float m2 = 0.0;
  for (int i = 0; i < 12; ++i) m2 += x[i] * x[i];
  if (!(m2 > 1e-14)) return;
  float m = sqrt(m2 + 1e-6);
  for (int i = 0; i < 12; ++i) x[i] /= m;
  x[12] = coast_root(wL); x[13] = coast_root(wR);
  x[14] = coast_root(b.h); x[15] = coast_root(c.h);
  x[16] = min(m, 3.0); x[17] = clamp((b.b - c.b) * 4.0, -1.5, 1.5);
  float h0[28], h1[28], y[6];
  for (int o = 0; o < 28; ++o) {
    float v = weights[504 + o];
    for (int i = 0; i < 18; ++i) v += x[i] * weights[i * 28 + o];
    h0[o] = v / (1.0 + abs(v));
  }
  for (int o = 0; o < 28; ++o) {
    float v = weights[1316 + o];
    for (int i = 0; i < 28; ++i) v += h0[i] * weights[532 + i * 28 + o];
    h1[o] = v / (1.0 + abs(v));
  }
  for (int o = 0; o < 6; ++o) {
    float v = weights[1512 + o];
    for (int i = 0; i < 28; ++i) v += h1[i] * weights[1344 + i * 6 + o];
    y[o] = v;
  }
  float R = .26666667 * m, M = R * hf * y[0], blend = 1.0 / (1.0 + exp(-3.0 * y[2]));
  f = V4(M, R * hf * y[1] * .5, M * (b.u.y * blend + c.u.y * (1.0 - blend)), max(0.0, y[5]) * m / 120.0);
  push = R * V2(b.h * y[3], c.h * y[4]);
}

INLINE void coast_faces(int i COAST_READ) {
  int n = int(params[0].x), x = i % n, z = i / n;
  V4 a = V4(0.0), b = V4(0.0);
  V2 pa = V2(0.0), pb = V2(0.0);
  if (x + 1 < n)
    coast_face(C_NODE(-1,0,false), C_NODE(0,0,false), C_NODE(1,0,false), C_NODE(2,0,false),
               C_NODE(0,1,false), C_NODE(0,-1,false), C_NODE(1,1,false), C_NODE(1,-1,false), modelBed[i].y, a, pa COAST_USE);
  if (z + 1 < n)
    coast_face(C_NODE(0,-1,true), C_NODE(0,0,true), C_NODE(0,1,true), C_NODE(0,2,true),
               C_NODE(1,0,true), C_NODE(-1,0,true), C_NODE(1,1,true), C_NODE(-1,1,true), modelBed[i].z, b, pb COAST_USE);
  faces[3*i] = a;
  faces[3*i+1] = b;
  faces[3*i+2] = V4(pa, pb);
}

INLINE void coast_budget(int i COAST_READ) {
  int n = int(params[0].x);
  float outflow = max(faces[3*i].x, 0.0) + max(faces[3*i+1].x, 0.0);
  if (i % n != 0) outflow += max(-faces[3*(i-1)].x, 0.0);
  if (i >= n) outflow += max(-faces[3*(i-n)+1].x, 0.0);
  budget[i] = outflow > 0.0 ? min(1.0, inputState[i].x / (outflow * params[0].y)) : 1.0;
}

INLINE V4 coast_limit(V4 f, int a, int b COAST_READ) {
  f.xyz *= params[0].y * (f.x == 0.0 ? 1.0 : budget[f.x > 0.0 ? a : b]);
  return f;
}

INLINE float coast_tracer(float f, int a, int b COAST_READ) {
  return f == 0.0 ? 0.0 : f * inputState[f > 0.0 ? a : b].w;
}

INLINE void coast_update(int i COAST_READ) {
  int n = int(params[0].x), x = i % n, z = i / n;
  float part = params[0].y;
  bool west = x != 0, north = z != 0, east = x + 1 < n, south = z + 1 < n;
  V4 a = east ? coast_limit(faces[3*i], i, i+1 COAST_USE) : V4(0.0);
  V4 l = west ? coast_limit(faces[3*(i-1)], i-1, i COAST_USE) : V4(0.0);
  V4 b = south ? coast_limit(faces[3*i+1], i, i+n COAST_USE) : V4(0.0);
  V4 u = north ? coast_limit(faces[3*(i-n)+1], i-n, i COAST_USE) : V4(0.0);
  V4 p = faces[3*i+2], s = inputState[i];
  float h = max(0.0, s.x - (a.x - l.x + b.x - u.x));
  V2 q = s.yz - V2(a.y - l.y + b.z - u.z, b.y - u.y + a.z - l.z)
    + part * (p.xz + V2(west ? faces[3*(i-1)+2].y : 0.0, north ? faces[3*(i-n)+2].w : 0.0));
  // Compare the predicted head against the previous wet stencil. Relax
  // momentum, not cell volume: only the shared faces may move water.
  if (h > .05f) {
    float sum = 0.f, wet = 0.f;
    V2 mean = V2(0.f);
    for (int j = 0; j < 4; ++j) {
      int k = C_AT(j == 0 ? 1 : j == 1 ? -1 : 0, j == 2 ? 1 : j == 3 ? -1 : 0);
      if (inputState[k].x <= .03f) continue;
      sum += inputState[k].x + modelBed[k].x;
      mean += inputState[k].yz;
      wet += 1.f;
    }
    if (wet >= 3.f) {
      float residual = abs(h + modelBed[i].x - sum/wet);
      float relax = .9f * clamp((residual-.09f)/.09f,0.f,1.f);
      q = mix(q,mean/wet,relax);
    }
    float still = params[0].z - modelBed[i].x;
    if (still > 0.f && abs(h-still) > .60f && abs(h-still) > abs(s.x-still))
      q *= .5f;
  }
  q *= h > 1e-5 ? min(1.0, 3.0*h/sqrt(dot(q,q)+1e-6)) : 0.0;
  float c = (s.w*s.x - (coast_tracer(a.x,i,i+1 COAST_USE) - coast_tracer(l.x,i-1,i COAST_USE)
    + coast_tracer(b.x,i,i+n COAST_USE) - coast_tracer(u.x,i-n,i COAST_USE))) / max(h,.002);
  V2 gb = V2(modelBed[C_AT(1,0)].x-modelBed[C_AT(-1,0)].x, modelBed[C_AT(0,1)].x-modelBed[C_AT(0,-1)].x)*16.0;
  float slope = length(gb), rise = (h-s.x)*120.0/part, run = dot(s.yz,gb)/(max(s.x,.02)*(.15+slope));
  float hit = max(coast_ease(.35,1.3,slope)*coast_ease(.10,.60,run),
    coast_ease(.5,1.6,slope)*coast_ease(.10,.42,rise)*.8)*coast_ease(.006,.03,s.x);
  float adv = coast_ease(-.10,.03,rise), back = coast_ease(.4,.08,s.x)*coast_ease(.03,.25,-run)*(1.0-adv);
  c = clamp(c+part*(26.0*(a.w+l.w+b.w+u.w)*adv+hit*5.5/120.0)*(1.0-c),0.0,1.0);
  c *= max(0.0,1.0-part*(back*1.6+coast_ease(.010,.002,h)*5.0+1.0/1.6)/120.0);
  outputState[i] = V4(h,q,isfinite(c) ? c : 0.0);
  discharge[i] = V2(a.x,b.x);
}

// Regularize steep cell-to-cell crests in wet water. Each shared face applies
// an equal and opposite flux, so a bounded crest cannot create or lose water.
INLINE float coast_crest_face(int a, int b COAST_READ) {
  V4 l = inputState[a], r = inputState[b];
  if (min(l.x,r.x) < .022f) return 0.f;
  float wall = b == a+1 ? modelBed[a].y : modelBed[a].z;
  if (wall >= max(l.x+modelBed[a].x,r.x+modelBed[b].x)) return 0.f;
  float jump = (l.x - r.x) + (modelBed[a].x - modelBed[b].x);
  float move = coast_ease(.026f,.090f,abs(jump)) * abs(jump) * .24f * params[0].y;
  return jump >= 0.f ? min(move,.22f*l.x) : -min(move,.22f*r.x);
}

INLINE void coast_crest(int i COAST_READ) {
  int n = int(params[0].x), x = i % n, z = i / n;
  V4 c = inputState[i];
  if (c.x < .022f) { outputState[i] = c; return; }
  int east = x + 1 < n ? i + 1 : i, west = x > 0 ? i - 1 : i;
  int north = z > 0 ? i - n : i, south = z + 1 < n ? i + n : i;
  float a = coast_crest_face(i,east COAST_USE), b = coast_crest_face(i,south COAST_USE);
  float l = coast_crest_face(west,i COAST_USE), u = coast_crest_face(north,i COAST_USE);
  float keep = c.x - max(a,0.f) - max(b,0.f) + min(l,0.f) + min(u,0.f);
  float h = keep + max(l,0.f) + max(u,0.f) - min(a,0.f) - min(b,0.f);
  V4 A = inputState[east], B = inputState[south], L = inputState[west], U = inputState[north];
  V2 q = c.yz*(keep/c.x) + A.yz*(-min(a,0.f)/max(A.x,.022f)) + B.yz*(-min(b,0.f)/max(B.x,.022f))
    + L.yz*(max(l,0.f)/max(L.x,.022f)) + U.yz*(max(u,0.f)/max(U.x,.022f));
  float foam = (c.w*keep - A.w*min(a,0.f) - B.w*min(b,0.f) + L.w*max(l,0.f) + U.w*max(u,0.f)) / max(h,1e-6f);
  float damping = coast_ease(.015f,.10f,(abs(a)+abs(b)+abs(l)+abs(u))/max(c.x,.022f));
  outputState[i] = V4(h,q*(1.f-.42f*damping),foam);
  discharge[i] += V2(a,b);
}
