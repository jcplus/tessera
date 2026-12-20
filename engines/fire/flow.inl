// The flow of hot gas and smoke through a box of cells, written once in the
// language the CPU and Metal compilers share; tools/shader_twin.py writes the
// Vulkan twin. Every function gets every table (FIELDS), handed on by HERE.
//
//   p  the box: 0..2 cells along x, y, z; 3 metres to a cell; 4 seconds to a
//      step; 5 gravity; 6 share of the fuel that burns in a second; 7 heat
//      and 8 grams of smoke from a kJ; 9 how strongly eddies are kept; 10
//      seconds gone; 11..12 wind at 10 m; 13 height of the floor of the box
//      over the land; 14 roughness of the land; 15 most heat; 16 one over the
//      logarithm of 10 m over the roughness; 17 metres to a patch of uneven
//      rise
//   l  the level of the pressure solve: 0..2 its cells, 3 where they begin,
//      4..7 the same of the next coarser one, 8 colour, 9 scale
//   a  8 numbers to a cell: speed through its lower face along x, y and z in
//      m/s; 1 if solid; smoke in g/m3; heat; fuel in kJ/m3; kW/m3 burning.
//      Heat is 1 - (air temperature / gas temperature): how much lighter than
//      air the gas is, and at the same time its heat in a cubic metre.
//   b  the same, one stage further    c  eddies, d  the force that keeps them
//   f  what is let in: kW/m3 of fuel, g/m3 of smoke and heat a second, and
//      how fast the gas is driven out upwards
//   w  4 to a cell of every level: how open its lower faces are, and itself
//   q  pressure, r  what it has to make good
FLOW_LAWS(
HELP int beside(FIELDS int i) { return i == 0 ? 1 : i == 1 ? int(p[0]) : int(p[0]) * int(p[1]); }

// The wind that blows past the box, by height in cells.
HELP float ambient(FIELDS int i, float y) {
  if (i != 0 && i != 2) return 0.f;
  float high = max(p[13] + y * p[3], 0.f);
  return (i == 0 ? p[11] : p[12]) * log((high + p[14]) / p[14]) * p[16];
}

// One of the numbers of a, at a point in cells, with the least and the most
// of the eight about it.
HELP float3 taken(FIELDS int i, float3 at) {
  int nx = int(p[0]), ny = int(p[1]), nz = int(p[2]);
  if (at.x < 0.f || at.y < 0.f || at.z < 0.f || at.x > p[0] || at.y > p[1] || at.z > p[2]) {
    float v = ambient(HERE i, at.y);
    return float3(v, v, v);
  }
  float gx = clamp(at.x - (i == 0 ? 0.f : .5f), 0.f, p[0] - 1.001f);
  float gy = clamp(at.y - (i == 1 ? 0.f : .5f), 0.f, p[1] - 1.001f);
  float gz = clamp(at.z - (i == 2 ? 0.f : .5f), 0.f, p[2] - 1.001f);
  int x = int(gx), y = int(gy), z = int(gz);
  float u = gx - float(x), v = gy - float(y), t = gz - float(z), sum = 0.f, lo = 1e9f, hi = -1e9f;
  int k = ((z * ny + y) * nx + x) * 8 + i;
  for (int e = 0; e < 8; ++e) {
    float s = a[k + ((e & 1) + ((e >> 1) & 1) * nx + (e >> 2) * nx * ny) * 8];
    sum += s * ((e & 1) != 0 ? u : 1.f - u) * ((e & 2) != 0 ? v : 1.f - v) * ((e & 4) != 0 ? t : 1.f - t);
    lo = min(lo, s);
    hi = max(hi, s);
  }
  return float3(sum, lo, hi);
}
HELP float3 speed(FIELDS float3 at) { return float3(taken(HERE 0, at).x, taken(HERE 1, at).x, taken(HERE 2, at).x); }

// Carries everything along with the flow, and makes good half the blur that
// carrying it there and back again leaves.
HELP void advect(FIELDS int id) {
  int nx = int(p[0]), ny = int(p[1]), x = id % nx, y = id / nx % ny, z = id / (nx * ny), k = id * 8;
  float step = p[4] / p[3];
  float3 mid = float3(float(x) + .5f, float(y) + .5f, float(z) + .5f);
  b[k + 3] = a[k + 3];
  b[k + 7] = 0.f;
  for (int s = 0; s < 4; ++s) {
    float3 at = float3(mid.x - (s == 0 ? .5f : 0.f), mid.y - (s == 1 ? .5f : 0.f), mid.z - (s == 2 ? .5f : 0.f));
    float3 from = at - speed(HERE at) * step, back = from + speed(HERE from) * step;
    int most = s < 3 ? s : 6;
    for (int i = s < 3 ? s : 4; i <= most; ++i) {
      float3 v = taken(HERE i, from);
      b[k + i] = clamp(v.x + .5f * (a[k + i] - taken(HERE i, back).x), v.y, v.z);
    }
  }
}

// How the flow turns about each cell.
HELP void turning(FIELDS int id) {
  int nx = int(p[0]), ny = int(p[1]), nz = int(p[2]), x = id % nx, y = id / nx % ny, z = id / (nx * ny);
  int east = x + 1 < nx ? 8 : 0, west = x > 0 ? 8 : 0, t = y + 1 < ny ? nx * 8 : 0, n = y > 0 ? nx * 8 : 0;
  int e = z + 1 < nz ? nx * ny * 8 : 0, o = z > 0 ? nx * ny * 8 : 0, k = id * 8;
  float g = .5f / p[3];
  float wx = (b[k + t + 2] - b[k - n + 2]) - (b[k + e + 1] - b[k - o + 1]);
  float wy = (b[k + e] - b[k - o]) - (b[k + east + 2] - b[k - west + 2]);
  float wz = (b[k + east + 1] - b[k - west + 1]) - (b[k + t] - b[k - n]);
  c[id * 4] = wx * g;
  c[id * 4 + 1] = wy * g;
  c[id * 4 + 2] = wz * g;
  c[id * 4 + 3] = sqrt(wx * wx + wy * wy + wz * wz) * g;
}
// Eddies near the size of a cell fade too soon; this spins them up again.
HELP void keeping(FIELDS int id) {
  int nx = int(p[0]), ny = int(p[1]), nz = int(p[2]), x = id % nx, y = id / nx % ny, z = id / (nx * ny), k = id * 4;
  d[k] = 0.f;
  d[k + 1] = 0.f;
  d[k + 2] = 0.f;
  if (x == 0 || y == 0 || z == 0 || x + 1 == nx || y + 1 == ny || z + 1 == nz) return;
  float3 g = float3(c[k + 4 + 3] - c[k - 4 + 3], c[k + nx * 4 + 3] - c[k - nx * 4 + 3], c[k + nx * ny * 4 + 3] - c[k - nx * ny * 4 + 3]);
  float size = sqrt(dot(g, g));
  if (size < 1e-5f) return;
  // Only where there is gas to see: still air stays still.
  float3 turn = cross(g * (1.f / size), float3(c[k], c[k + 1], c[k + 2])) * (p[9] * p[3] * min(1.f, b[id * 8 + 5] * 20.f));
  d[k] = turn.x;
  d[k + 1] = turn.y;
  d[k + 2] = turn.z;
}

HELP float lattice(FIELDS int x, int y, int z) {
  uint h = uint(x) * 73856093u ^ uint(y) * 19349663u ^ uint(z) * 83492791u;
  h = (h ^ (h >> 13)) * 1540483477u;
  h = (h ^ (h >> 15)) * 668265263u;
  return float((h ^ (h >> 16)) & 65535u) / 65535.f;
}
HELP float uneven(FIELDS float3 at) {
  float fx = floor(at.x), fy = floor(at.y), fz = floor(at.z), u = at.x - fx, v = at.y - fy, t = at.z - fz, sum = 0.f;
  u = u * u * (3.f - 2.f * u);
  v = v * v * (3.f - 2.f * v);
  t = t * t * (3.f - 2.f * t);
  for (int e = 0; e < 8; ++e)
    sum += lattice(HERE int(fx) + (e & 1), int(fy) + ((e >> 1) & 1), int(fz) + (e >> 2)) * ((e & 1) != 0 ? u : 1.f - u) * ((e & 2) != 0 ? v : 1.f - v) * ((e & 4) != 0 ? t : 1.f - t);
  return sum;
}

// Fuel burns, hot gas rises, the wind leans on the rim of the box.
HELP void burning(FIELDS int id) {
  int nx = int(p[0]), ny = int(p[1]), nz = int(p[2]), x = id % nx, y = id / nx % ny, z = id / (nx * ny), k = id * 8;
  float dt = p[4];
  a[k + 3] = b[k + 3];
  if (b[k + 3] > .5f) {
    for (int i = 0; i < 8; ++i)
      if (i != 3) a[k + i] = 0.f;
    return;
  }
  // No more burns than there is air for.
  float fuel = b[k + 6] + f[id * 4] * dt, heat = b[k + 5], burnt = min(fuel * (1.f - exp(-p[6] * dt)), max(0.f, p[15] - heat) / p[7]);
  float gained = burnt * p[7] + f[id * 4 + 2] * dt, thin = 1.f / (1.f + gained);
  // Gas that is heated takes up more room, and there is less of it in each cell.
  a[k + 4] = (b[k + 4] + burnt * p[8] + f[id * 4 + 1] * dt) * thin;
  a[k + 5] = min((heat + gained) * thin, .9f);
  a[k + 6] = (fuel - burnt) * thin;
  a[k + 7] = burnt / dt;
  float rim = float(min(min(x, nx - 1 - x), min(z, nz - 1 - z)));
  float pull = rim < 2.f ? 1.f - exp(-3.f * dt) : 0.f;
  for (int i = 0; i < 3; ++i) {
    int at = i == 0 ? x : i == 1 ? y : z, m = at > 0 ? id - beside(HERE i) : id;
    float v = b[k + i] + .5f * dt * (d[id * 4 + i] + d[m * 4 + i]);
    if (i == 1) {
      if (f[m * 4 + 3] > 0.f) v += (f[m * 4 + 3] - v) * (1.f - exp(-20.f * dt));
      float warm = .5f * (heat + b[m * 8 + 5]);
      if (warm > 0.f) {
        float3 spot = float3(float(x) * p[3] / p[17], float(y) * p[3] / p[17] - p[10] * 2.f, float(z) * p[3] / p[17]);
        v += p[5] * warm / (1.f - warm) * (.7f + .6f * uneven(HERE spot)) * dt;
      }
    } else {
      // Left to itself a still column would rise whole; pushed about unevenly
      // it breaks up and draws in air at the rate measured over fires.
      float warm = .5f * (heat + b[m * 8 + 5]);
      if (warm > 0.f) {
        float3 spot = float3(float(x) * p[3] / p[17] + float(i) * 31.f + 7.f, float(y) * p[3] / p[17] - p[10] * 2.f, float(z) * p[3] / p[17]);
        v += p[5] * warm / (1.f - warm) * (.45f * uneven(HERE spot) - .225f) * dt;
      }
      v += (ambient(HERE i, float(y) + .5f) - v) * pull;
    }
    a[k + i] = b[m * 8 + 3] > .5f ? 0.f : v;
  }
}

// What flows out of each cell and should not.
HELP void leaving(FIELDS int id) {
  int nx = int(p[0]), ny = int(p[1]), nz = int(p[2]), x = id % nx, y = id / nx % ny, z = id / (nx * ny), k = id * 8;
  r[id] = 0.f;
  if (a[k + 3] > .5f) return;
  float sum = 0.f;
  // The far faces of the box have no numbers of their own: as much leaves
  // as came in before the pressure acts.
  sum += (x + 1 < nx ? a[k + 8] : a[k]) - a[k];
  sum += (y + 1 < ny ? a[k + nx * 8 + 1] : a[k + 1]) - a[k + 1];
  sum += (z + 1 < nz ? a[k + nx * ny * 8 + 2] : a[k + 2]) - a[k + 2];
  r[id] = sum - (a[k + 7] * p[7] + f[id * 4 + 2]) * p[3];
}

// Pressure of the cells about a cell of a level, weighted by how open the
// way is, and the sum of those weights. Outside the box it is nought.
HELP float2 about(FIELDS int x, int y, int z) {
  int nx = int(l[0]), ny = int(l[1]), nz = int(l[2]), from = int(l[3]), k = from + (z * ny + y) * nx + x;
  float own = w[k * 4 + 3], sum = 0.f, all = 0.f;
  for (int i = 0; i < 3; ++i) {
    int at = i == 0 ? x : i == 1 ? y : z, most = i == 0 ? nx : i == 1 ? ny : nz, off = i == 0 ? 1 : i == 1 ? nx : nx * ny;
    float low = w[k * 4 + i], high = at + 1 < most ? w[(k + off) * 4 + i] : own;
    all += low + high;
    if (at > 0) sum += low * q[k - off];
    if (at + 1 < most) sum += high * q[k + off];
  }
  return float2(sum, all);
}
HELP void relax(FIELDS int id) {
  int nx = int(l[0]), ny = int(l[1]), x = id % nx, y = id / nx % ny, z = id / (nx * ny), k = int(l[3]) + id;
  if (((x + y + z) & 1) != int(l[8])) return;
  float2 n = about(HERE x, y, z);
  q[k] = n.y > 0.f ? (n.x - r[k] / l[9]) / n.y : 0.f;
}
// What is still left to do, handed to the next coarser level.
HELP void coarsen(FIELDS int id) {
  int nx = int(l[4]), ny = int(l[5]), x = id % nx, y = id / nx % ny, z = id / (nx * ny);
  float sum = 0.f;
  for (int e = 0; e < 8; ++e) {
    int i = x * 2 + (e & 1), j = y * 2 + ((e >> 1) & 1), m = z * 2 + (e >> 2), k = int(l[3]) + (m * int(l[1]) + j) * int(l[0]) + i;
    float2 n = about(HERE i, j, m);
    sum += r[k] - l[9] * (n.x - n.y * q[k]);
  }
  r[int(l[7]) + id] = sum / 8.f;
  q[int(l[7]) + id] = 0.f;
}
HELP void refine(FIELDS int id) {
  int nx = int(l[0]), ny = int(l[1]), x = id % nx, y = id / nx % ny, z = id / (nx * ny), k = int(l[3]) + id;
  if (w[k * 4 + 3] <= 0.f) return;
  int cx = int(l[4]), cy = int(l[5]), cz = int(l[6]);
  float sum = 0.f;
  for (int e = 0; e < 8; ++e) {
    int i = x / 2 + (e & 1) * ((x & 1) * 2 - 1), j = y / 2 + ((e >> 1) & 1) * ((y & 1) * 2 - 1), m = z / 2 + (e >> 2) * ((z & 1) * 2 - 1);
    if (i < 0 || j < 0 || m < 0 || i >= cx || j >= cy || m >= cz) continue;
    float part = ((e & 1) != 0 ? .25f : .75f) * ((e & 2) != 0 ? .25f : .75f) * ((e & 4) != 0 ? .25f : .75f);
    sum += part * q[int(l[7]) + (m * cy + j) * cx + i];
  }
  q[k] += sum;
}
HELP void press(FIELDS int id) {
  int nx = int(p[0]), ny = int(p[1]), x = id % nx, y = id / nx % ny, z = id / (nx * ny);
  for (int i = 0; i < 3; ++i) {
    int at = i == 0 ? x : i == 1 ? y : z;
    if (w[id * 4 + i] > 0.f) a[id * 8 + i] -= q[id] - (at > 0 ? q[id - beside(HERE i)] : 0.f);
    else a[id * 8 + i] = 0.f;
  }
}
)
