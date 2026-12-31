#include "tessera/kernel/gullies.hpp"

#include <algorithm>
#include <cmath>

#include "tessera/kernel/math.hpp"
#include "tessera/kernel/noise.hpp"

namespace tessera {
namespace {

constexpr double kTurn = 6.283185307179586;
constexpr double kPitch = 1.43;  // gullies per unit of the lattice

uint32_t corner_seed(int x, int y, int z) { return stir(uint32_t(x) * 73856093u ^ uint32_t(y) * 19349663u ^ uint32_t(z) * 83492791u); }

// The four corners of the tetrahedron a point lies in, and the way to each.
struct Corners {
  uint32_t seed[4];
  V3 way[4];
};
Corners corners(V3 p) {
  const double skew = (p.x + p.y + p.z) / 3;
  const int i = int(std::floor(p.x + skew)), j = int(std::floor(p.y + skew)), k = int(std::floor(p.z + skew));
  const double back = double(i + j + k) / 6;
  const V3 q{p.x - i + back, p.y - j + back, p.z - k + back};
  int order[3];
  order[0] = q.x >= q.y, order[1] = q.y >= q.z, order[2] = !(q.x > q.z);
  const int other[3] = {1 - order[2], 1 - order[0], 1 - order[1]};
  int one[3], two[3];
  for (int c = 0; c < 3; ++c) one[c] = std::min(order[c], other[c]), two[c] = std::max(order[c], other[c]);
  Corners out;
  const auto put = [&](int at, int a, int b, int c, double shift) {
    out.seed[at] = corner_seed(i + a, j + b, k + c);
    out.way[at] = {q.x - a + shift, q.y - b + shift, q.z - c + shift};
  };
  put(0, 0, 0, 0, 0), put(1, one[0], one[1], one[2], 1. / 6), put(2, two[0], two[1], two[2], 1. / 3), put(3, 1, 1, 1, .5);
  return out;
}

// Stripes across a slope: x is 1 on a crest and -1 in a bed, y the quarter
// turn between them, which tells the two walls of a gully apart.
Vec2 stripes(V3 p, V3 across) {
  const Corners c = corners(p);
  double x = 0, y = 0, sum = 0;
  for (int i = 0; i < 4; ++i) {
    const double w = std::max(0., .5 - dot(c.way[i], c.way[i])), w3 = w * w * w;
    if (w3 <= 0) continue;
    const double a = kTurn * (kPitch * dot(c.way[i], across) + double(c.seed[i]) / 4294967296.);
    x += std::cos(a) * w3, y += std::sin(a) * w3, sum += w3;
  }
  // Waves that cancel stay small instead of growing into spikes.
  const double whole = std::max({.5 * sum, std::hypot(x, y), 1e-12});
  return {x / whole, y / whole};
}

double ease_out(double v) {
  const double t = clamp(1 - v, 0, 1);
  return 1 - t * t;
}
double worn(double v, double width) { return ease_out(width > 0 && v < width ? .5 * v * v / width : v - .5 * width); }

}  // namespace

Knoll knolls(V3 p) {
  const Corners c = corners(p);
  Knoll out;
  for (int i = 0; i < 4; ++i) {
    uint32_t seed = c.seed[i];
    const double w = std::max(0., .5 - dot(c.way[i], c.way[i]));
    if (w <= 0) continue;
    const V3 g = unit(V3{double(seed & 1023u) - 511.5, double((seed >> 10) & 1023u) - 511.5, double((seed >> 20) & 1023u) - 511.5});
    const double v = dot(g, c.way[i]);
    out.value += 32 * w * w * w * v;
    out.slope = out.slope + (g * w - c.way[i] * (6 * v)) * (32 * w * w);
  }
  return out;
}

Gullied gullied(const Hillside& land, const GullyForm& f) {
  Gullied out;
  const double slope = len(land.uphill);
  double mask = slope <= f.gentle ? 0 : worn((slope - f.gentle) / std::max(1e-6, f.steep - f.gentle), .22 * f.round);
  // Where the slope is nil the gullies take the lie of the land instead.
  double target = clamp(land.stand, -1, 1), rounding = .18 * f.round, wide = f.size;
  V3 steer = slope > 1e-9 ? land.uphill * (1 / slope) : V3{1, 0, 0};
  const V3 shift = V3{double(stir(f.seed) & 0xfff), double(stir(f.seed + 1) & 0xfff), double(stir(f.seed + 2) & 0xfff)} * .37;
  // Ground too gentle for gullies is left as it is, not raised or lowered.
  const double some = f.gentle > 0 ? clamp(mask * 3, 0, 1) : 1;
  double deep = .155 * f.size;
  for (int i = 0; i < f.sets; ++i, wide /= 2.06, deep *= .405) {
    // A set close to the finest fades out, so that no size ends at a step.
    const double fade = clamp((wide - f.finest) / (.6 * f.finest), 0, 1);
    if (fade <= 0) break;
    const V3 way = cross(land.up, steer);
    const V3 across = way * (1 / std::max(1e-9, len(way)));
    const Vec2 wave = stripes(land.at * (1 / (kPitch * wide)) + shift, across);
    target += (wave.x - target) * mask * fade;
    out.rise += deep * target * fade * some;
    if (i < 2) out.spur += (i ? .38 : .62) * target;
    mask += (ease_out(mask) * worn(std::fabs(wave.z), rounding) - mask) * fade;
    rounding = std::min(.65 * f.round, rounding * 1.6);
    // The next set turns towards the bed of this one; nothing jumps at a crest.
    const double u = clamp(wave.z / (.24 * std::max(.2, f.round)), -1, 1);
    steer = steer - across * (u * (1.5 - .5 * u * u) * .81);
  }
  out.crest = target * (1 - mask);
  return out;
}

}  // namespace tessera
