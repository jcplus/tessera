// What deep water does that water spread thin does not: under short waves the
// weight of the surface is not felt all the way down, so they run slower than
// long ones. The fall that drives the flow is that of the surface, eased by
// 0.8626 a + 0.1102 b + 0.0272 c, where
//     a - div(B D^2 grad a) = div(B D^2 grad surface)
// and b and c likewise with bonds that are d_part as strong. That gives every
// wave its speed within 0.6 %, and groups of waves theirs within 3 %, while the
// water is no deeper than 6 times their length. All are solved on ever coarser
// grids, the weaker ones on fewer. One text for the CPU, Metal and, through
// tools/shader_twin.py, Vulkan.
//   h, d   ground and depth, m;  w  height of walls between cells (east, south), -1e9 for none, down to -2e9 for none near a hull
//   l      cells along a side, first cell, the same of the next coarser grid, colour, cells of all grids,
//          cells that swell comes in over, how many of a, b and c this grid and the coarser one have
//   e      planes with a value for each cell of all grids, with room for a row before the first and two after the last:
//          0, 1   bonds to the east and the south, 0 where one of the two is held
//          2, 3   the same whether held or not
//          4, 5   surface, m, and depth, m
//          6      1 where swell comes in: there the easing is that of the swell
//          7      what the bonds and the fall of the surface owe a cell
//          8..10  weight in a, b and c, below 0 where held; 11..13  one over weight and bonds; 14..16  owed
//   c      planes of a, b and c, m, and of each as it was one pass before
//   s      cells that swell comes in over: which one, still water there, a, b and c for each metre above it
//   o      for each cell and its edges to the east and the south: what the easing adds to the fall, m, and what
//          spills or tumbles, m2/s
DEEP_LAWS(
HELP float d_ramp(float a, float b, float v) {
  float t = clamp((v - a) / (b - a), 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
}
HELP float d_part(int j) { return j == 0 ? 1.f : j == 1 ? 0.03207f : 0.000893f; }
HELP int d_at(FIELDS int plane, int i) { return plane * int(l[5]) + i; }
HELP int d_first(FIELDS int x, int z) { return z * int(l[0]) + x + int(l[1]); }

HELP void lay(FIELDS int i) {
  int k = i + int(l[1]);
  e[d_at(HERE 4, k)] = h[i] + d[i];
  e[d_at(HERE 5, k)] = min(d[i], 240.f);
  e[d_at(HERE 6, k)] = 0.f;
}
// Bond between two cells that lie `fall` apart at the surface. None in thin
// water, over a wall and on the steep front of a wave that breaks. Only where
// so short a front still reaches the bed: over deep water a steep wave without its
// easing would be driven like a long one, several times too hard, and grow.
// The steps that a hull makes about it are no waves: there it is let go at any depth.
HELP float d_bond(float fall, float deep, float wall) {
  float b = 0.361616f * deep * deep * d_ramp(0.6f, 1.5f, deep) * (1.f - d_ramp(0.12f, 0.3f, abs(fall)) * (1.f - d_ramp(8.f, 11.f, deep) * clamp(2.f + 1e-9f * wall, 0.f, 1.f)));
  return wall > -1e8f ? 0.f : b;
}
HELP void bind(FIELDS int x, int z) {
  int n = int(l[0]);
  int i = d_first(HERE x, z);
  float own = e[d_at(HERE 4, i)];
  float deep = e[d_at(HERE 5, i)];
  float east = d_bond(e[d_at(HERE 4, i + 1)] - own, min(deep, e[d_at(HERE 5, i + 1)]), w[(z * n + x) * 2]);
  float south = d_bond(e[d_at(HERE 4, i + n)] - own, min(deep, e[d_at(HERE 5, i + n)]), w[(z * n + x) * 2 + 1]);
  e[d_at(HERE 2, i)] = x + 1 < n ? east : 0.f;
  e[d_at(HERE 3, i)] = z + 1 < n ? south : 0.f;
}
HELP void hold(FIELDS int id) {
  int n = int(l[0]);
  int i = int(s[id * 5]) + int(l[1]);
  if (e[d_at(HERE 2, i)] + e[d_at(HERE 3, i)] + e[d_at(HERE 2, i - 1)] + e[d_at(HERE 3, i - n)] <= 0.f) return;
  float up = e[d_at(HERE 4, i)] - s[id * 5 + 1];
  e[d_at(HERE 6, i)] = 1.f;
  for (int j = 0; j < 3; ++j) c[d_at(HERE j, i)] = up * s[id * 5 + 2 + j];
}
HELP void tie(FIELDS int i) {
  int n = int(l[0]);
  float free = 1.f - e[d_at(HERE 6, i)];
  float own = e[d_at(HERE 4, i)];
  float ke = e[d_at(HERE 2, i)];
  float ks = e[d_at(HERE 3, i)];
  e[d_at(HERE 0, i)] = ke * free * (1.f - e[d_at(HERE 6, i + 1)]);
  e[d_at(HERE 1, i)] = ks * free * (1.f - e[d_at(HERE 6, i + n)]);
  e[d_at(HERE 7, i)] = ke * (e[d_at(HERE 4, i + 1)] - own) + ks * (e[d_at(HERE 4, i + n)] - own) +
                       e[d_at(HERE 2, i - 1)] * (e[d_at(HERE 4, i - 1)] - own) + e[d_at(HERE 3, i - n)] * (e[d_at(HERE 4, i - n)] - own);
}
HELP void owe(FIELDS int i, int j) {
  int n = int(l[0]);
  float r = d_part(j);
  float ke = e[d_at(HERE 2, i)];
  float ks = e[d_at(HERE 3, i)];
  float kw = e[d_at(HERE 2, i - 1)];
  float kn = e[d_at(HERE 3, i - n)];
  float all = ke + ks + kw + kn;
  ke *= e[d_at(HERE 6, i + 1)];
  ks *= e[d_at(HERE 6, i + n)];
  kw *= e[d_at(HERE 6, i - 1)];
  kn *= e[d_at(HERE 6, i - n)];
  float now = c[d_at(HERE j, i)];
  float past = c[d_at(HERE j + 3, i)];
  float held = e[d_at(HERE 6, i)];
  float owed = r * (e[d_at(HERE 7, i)] + ke * c[d_at(HERE j, i + 1)] + ks * c[d_at(HERE j, i + n)] + kw * c[d_at(HERE j, i - 1)] + kn * c[d_at(HERE j, i - n)]);
  float weight = all > 0.f ? 1.f + r * (ke + ks + kw + kn) : 0.f;
  float over = all > 0.f ? 1.f / (1.f + r * all) : 0.f;
  float next = all > 0.f ? 2.f * now - past : 0.f;  // it goes on as it went
  e[d_at(HERE 8 + j, i)] = held > 0.f ? -1.f : weight;
  e[d_at(HERE 11 + j, i)] = held > 0.f ? 1.f : over;
  e[d_at(HERE 14 + j, i)] = held > 0.f ? now : owed;
  c[d_at(HERE j, i)] = held > 0.f ? now : next;
  c[d_at(HERE j + 3, i)] = all > 0.f ? now : 0.f;
}
// What a cell would have if it owed nothing.
HELP float d_even(FIELDS int i, int j) {
  int n = int(l[0]);
  float sum = e[d_at(HERE 0, i)] * c[d_at(HERE j, i + 1)] + e[d_at(HERE 1, i)] * c[d_at(HERE j, i + n)] +
              e[d_at(HERE 0, i - 1)] * c[d_at(HERE j, i - 1)] + e[d_at(HERE 1, i - n)] * c[d_at(HERE j, i - n)];
  return (e[d_at(HERE 14 + j, i)] + d_part(j) * sum) * e[d_at(HERE 11 + j, i)];
}
HELP void ease(FIELDS int i, int j) { c[d_at(HERE j, i)] = d_even(HERE i, j); }
// One cell of the coarser grid from four: a bond is half of those it takes
// together, as it is twice as long; and what is still owed to them.
HELP void gather(FIELDS int x, int z, int j) {
  int n = int(l[0]);
  float east = 0.f;
  float south = 0.f;
  float weight = 0.f;
  float owed = 0.f;
  for (int q = 0; q < 2; ++q)
    for (int p = 0; p < 2; ++p) {
      int u = x * 2 + p < n ? x * 2 + p : n - 1;
      int v = z * 2 + q < n ? z * 2 + q : n - 1;
      int k = d_first(HERE u, v);
      float own = e[d_at(HERE 8 + j, k)];
      float bond = p == 1 ? e[d_at(HERE 0, k)] : 0.f;
      float below = q == 1 ? e[d_at(HERE 1, k)] : 0.f;
      float over = e[d_at(HERE 11 + j, k)];
      float still = (d_even(HERE k, j) - c[d_at(HERE j, k)]) / (own > 0.f ? over : 1.f);
      own = x * 2 + p < n ? own : 0.f;  // past the last column
      own = z * 2 + q < n ? own : 0.f;
      east += own > 0.f ? 0.5f * bond : 0.f;
      south += own > 0.f ? 0.5f * below : 0.f;
      weight += own > 0.f ? own : 0.f;
      owed += own > 0.f ? still : 0.f;
    }
  int to = z * int(l[2]) + x + int(l[3]);
  if (j == 0) {
    e[d_at(HERE 0, to)] = east;
    e[d_at(HERE 1, to)] = south;
  }
  e[d_at(HERE 8 + j, to)] = weight;
  e[d_at(HERE 14 + j, to)] = owed;
  c[d_at(HERE j, to)] = 0.f;
}
HELP void settle(FIELDS int i, int j) {
  float all = e[d_at(HERE 0, i)] + e[d_at(HERE 1, i)] + e[d_at(HERE 0, i - 1)] + e[d_at(HERE 1, i - int(l[0]))];
  float weight = e[d_at(HERE 8 + j, i)];
  float over = 1.f / (weight + d_part(j) * all);
  e[d_at(HERE 11 + j, i)] = weight > 0.f ? over : 0.f;
}
HELP void hand_down(FIELDS int x, int z, int j) {
  int i = d_first(HERE x, z);
  int m = int(l[2]);
  int u = x / 2 + (x & 1) * 2 - 1;
  int v = z / 2 + (z & 1) * 2 - 1;
  u = u < 0 ? x / 2 : u;
  u = u >= m ? x / 2 : u;
  v = v < 0 ? z / 2 : v;
  v = v >= m ? z / 2 : v;
  int here = z / 2 * m + int(l[3]);
  int next = v * m + int(l[3]);
  float own = c[d_at(HERE j, i)];
  float more = 0.75f * (0.75f * c[d_at(HERE j, here + x / 2)] + 0.25f * c[d_at(HERE j, here + u)]) +
               0.25f * (0.75f * c[d_at(HERE j, next + x / 2)] + 0.25f * c[d_at(HERE j, next + u)]);
  c[d_at(HERE j, i)] = e[d_at(HERE 8 + j, i)] > 0.f ? own + more : own;
}
// The easing between a cell and the one `step` further on.
HELP float d_fall(FIELDS int i, int step, float bond) {
  float deep = min(e[d_at(HERE 5, i)], e[d_at(HERE 5, i + step)]);
  float more = 0.86259f * (c[d_at(HERE 0, i + step)] - c[d_at(HERE 0, i)]) + 0.11018f * (c[d_at(HERE 1, i + step)] - c[d_at(HERE 1, i)]) +
               0.02723f * (c[d_at(HERE 2, i + step)] - c[d_at(HERE 2, i)]);
  float part = bond / (0.361616f * max(deep * deep, 0.01f)) * more;
  return bond > 0.f ? part : 0.f;
}
// The shortest waves spill and are gone: by the fourth power of their number,
// so that waves of 20 m hardly notice.
HELP float d_spill(FIELDS int i, int step, float bond) {
  float p = e[d_at(HERE 5, i)];
  float q = e[d_at(HERE 5, i + step)];
  float part = 0.3f / 0.361616f * (e[d_at(HERE 7, i + step)] / max(q * q, 0.01f) - e[d_at(HERE 7, i)] / max(p * p, 0.01f));
  return bond > 0.f ? part : 0.f;
}
// Where the surface goes up and down from cell to cell and steeply, it
// tumbles: that evens it out. A front that all falls one way is left alone.
HELP float d_roll(FIELDS int i, int step, float wall) {
  float own = e[d_at(HERE 4, i)];
  float next = e[d_at(HERE 4, i + step)];
  float fall = next - own;
  float beside = 0.5f * (own - e[d_at(HERE 4, i - step)] + e[d_at(HERE 4, i + 2 * step)] - next);
  float deep = min(e[d_at(HERE 5, i)], e[d_at(HERE 5, i + step)]);
  float jagged = clamp(-beside * fall / max(fall * fall, 1e-6f), 0.f, 1.f);
  // The higher the harder, but never so much that a cell runs dry.
  float stir = clamp(1.f + 3.f * (abs(fall) - 0.5f), 1.f, 4.f);
  float part = -jagged * d_ramp(0.6f, 1.5f, deep) * d_ramp(0.12f, 0.3f, abs(fall)) * clamp(stir * fall, -4.f * deep, 4.f * deep);
  return wall > -1e8f ? 0.f : part;
}
HELP void tell(FIELDS int x, int z) {
  int n = int(l[0]);
  int i = z * n + x;
  int k = i + int(l[1]);
  float east = d_roll(HERE k, 1, w[i * 2]);
  float south = d_roll(HERE k, n, w[i * 2 + 1]);
  o[i * 4] = d_fall(HERE k, 1, e[d_at(HERE 2, k)]);
  o[i * 4 + 1] = d_fall(HERE k, n, e[d_at(HERE 3, k)]);
  o[i * 4 + 2] = d_spill(HERE k, 1, e[d_at(HERE 0, k)]) + (x + 1 < n ? east : 0.f);
  o[i * 4 + 3] = d_spill(HERE k, n, e[d_at(HERE 1, k)]) + (z + 1 < n ? south : 0.f);
}
)
