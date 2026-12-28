#include "tessera/kernel/slump.hpp"

#include <algorithm>
#include <cmath>

#include "tessera/kernel/math.hpp"

namespace tessera {
namespace {
constexpr int kSlices = 24;

// An oval that is cut off flat below: half axes `a` across and `b` upright,
// with `cut` of its height missing, as wide in area as a circle of radius 1
// and as high as `high`.
struct Cut { double a, b, cut; };
Cut flattened(double high, double share) {
  Cut c;
  c.cut = high * .32 * share / .5;  // the more it gives the more of it lies on
  c.b = (high + c.cut) / 2;
  // What the flat takes away, as a share of the whole oval.
  const double t = 1 - c.cut / c.b, gone = (std::acos(std::clamp(t, -1., 1.)) - t * std::sqrt(std::max(0., 1 - t * t))) / M_PI;
  c.a = 1 / (c.b * (1 - gone));
  return c;
}
}  // namespace

double slump_share(double density, double thick, double firm) {
  if (!(firm > 0)) return 0;
  const double x = .5 * density * 9.81 * thick / firm;
  return x / (1 + x);
}

void slump(std::vector<float>& points, const Slump& s) {
  const size_t n = points.size() / 3;
  const double k = std::clamp(s.share, 0., 1.);
  if (!n || k <= 0) return;
  const V3 up = unit(s.down * -1);
  V3 along = s.axis - up * dot(s.axis, up);
  const double level = len(along);
  along = level > .05 ? along * (1 / level) : unit(cross(up, std::fabs(up.x) < .9 ? V3{1, 0, 0} : V3{0, 0, 1}));
  const V3 side = cross(up, along);
  std::vector<V3> p(n);
  V3 lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30};
  for (size_t i = 0; i < n; ++i) {
    const V3 q{points[i * 3], points[i * 3 + 1], points[i * 3 + 2]};
    p[i] = {dot(q, side), dot(q, up), dot(q, along)};
    lo = {std::min(lo.x, p[i].x), std::min(lo.y, p[i].y), std::min(lo.z, p[i].z)}, hi = {std::max(hi.x, p[i].x), std::max(hi.y, p[i].y), std::max(hi.z, p[i].z)};
  }
  const double tall = hi.y - lo.y, L = hi.z - lo.z;
  if (!(tall > 0) || !(L > 0)) return;
  if (s.how == Slump::How::Hangs) {
    // Like a skin full of water: the pressure grows with the depth, and with it the girth.
    for (V3& q : p) {
      const double deep = (hi.y - q.y) / tall, wide = 1 + k * .55 * (deep - .62) * eased(std::min(1., deep * 3)) - k * .10;
      q.x *= wide, q.z *= wide, q.y = hi.y - (hi.y - q.y) * (1 + .12 * k);
    }
  } else {
    // Slice by slice along its length: where each lies and how thick it is.
    std::vector<double> low(kSlices + 1, 1e30), high(kSlices + 1, -1e30), most(kSlices + 1, 0), mid(kSlices + 1, 0), count(kSlices + 1, 0);
    const auto slot = [&](double z) { return std::clamp((z - lo.z) / L, 0., 1.) * kSlices; };
    for (const V3& q : p) {
      const int c = int(std::lround(slot(q.z)));
      low[size_t(c)] = std::min(low[size_t(c)], q.y), high[size_t(c)] = std::max(high[size_t(c)], q.y), mid[size_t(c)] += q.x, count[size_t(c)] += 1;
    }
    for (int c = 0; c <= kSlices; ++c)
      if (count[size_t(c)] > 0) mid[size_t(c)] /= count[size_t(c)];
    for (const V3& q : p) {
      const size_t c = size_t(std::lround(slot(q.z)));
      most[c] = std::max(most[c], std::fabs(q.x - mid[c]));
    }
    // Slices without a point take after their neighbours; bumps are evened out.
    for (int c = 1; c <= kSlices; ++c)
      if (count[size_t(c)] == 0) low[size_t(c)] = low[size_t(c - 1)], high[size_t(c)] = high[size_t(c - 1)], most[size_t(c)] = most[size_t(c - 1)], mid[size_t(c)] = mid[size_t(c - 1)];
    for (int c = kSlices - 1; c >= 0; --c)
      if (low[size_t(c)] > 1e29) low[size_t(c)] = low[size_t(c + 1)], high[size_t(c)] = high[size_t(c + 1)], most[size_t(c)] = most[size_t(c + 1)], mid[size_t(c)] = mid[size_t(c + 1)];
    for (std::vector<double>* v : {&low, &high, &most, &mid})
      for (int round = 0; round < 2; ++round) {
        const std::vector<double> was = *v;
        for (int c = 1; c < kSlices; ++c) (*v)[size_t(c)] = (was[size_t(c - 1)] + 2 * was[size_t(c)] + was[size_t(c + 1)]) / 4;
      }
    const auto at = [&](const std::vector<double>& v, double z) {
      const double x = slot(z);
      const int c = std::min(int(x), kSlices - 1);
      return v[size_t(c)] + (v[size_t(c + 1)] - v[size_t(c)]) * (x - c);
    };
    const bool lies = s.how == Slump::How::Lies;
    // Lying, half of its height goes at the most; hung up, its belly is a little fuller.
    const double thick = 1 - (lies ? .5 : .16) * k, through = lies ? 0 : .30 * k * L;
    const Cut c = flattened(2 * thick, k);
    const double bottom = -s.floor;
    for (V3& q : p) {
      const double b = at(low, q.z), t = at(high, q.z), m = at(mid, q.z), h = std::max(1e-9, (t - b) / 2);
      const double y = (q.y - (b + t) / 2) / h, x = q.x - m;  // -1..1 up its slice
      if (lies) {
        // Each slice comes down to the floor as far as it is soft, and what would go through it lies on it.
        const double rests = bottom + (b - lo.y) * (1 - eased(std::min(1., k * 1.8))) * thick;
        double up_ = (y + 1) * c.b - c.cut, wide = c.a;
        wide *= 1 + .16 * k * std::clamp(-y + .1, 0., 1.);  // it bulges over its foot
        // Round where it comes off the floor.
        const double r = .10 * k + 1e-6;
        up_ = up_ < -r ? 0 : up_ < r ? (up_ + r) * (up_ + r) / (4 * r) : up_;
        q.y = rests + up_ * h, q.x = m + x * wide;
      } else {
        const double u = 2 * (q.z - lo.z) / L - 1, belly = 1 - u * u;
        q.y = (b + t) / 2 + y * h * (1 + .10 * k * belly * (y < 0 ? 1 : -1)) - through * belly;
        q.x = m + x * (1 + .10 * k * belly);
        q.z = (lo.z + hi.z) / 2 + (q.z - (lo.z + hi.z) / 2) * (1 - .10 * k);  // its ends are drawn together
      }
    }
  }
  for (size_t i = 0; i < n; ++i) {
    const V3 q = side * p[i].x + up * p[i].y + along * p[i].z;
    points[i * 3] = float(q.x), points[i * 3 + 1] = float(q.y), points[i * 3 + 2] = float(q.z);
  }
}

}  // namespace tessera
