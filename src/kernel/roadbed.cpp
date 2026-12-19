// Road beds: longitudinal profile, crossfall, benches and side slopes.
#include "tessera/kernel/roadbed.hpp"

#include <algorithm>
#include <cmath>

#include "tessera/kernel/math.hpp"

namespace tessera {
namespace {

constexpr double kMargin = 1.45;       // level ground kept beyond the road edge, so interpolated heights stay level
constexpr double kCut = 1, kFill = 2 / 3.0;  // rise per metre of cut and fill slopes
constexpr double kBenchFrom = .45, kBenchFull = .55;  // hillside on which fill stops holding

double height(int n, const std::vector<float>& h, double x, double z) {
  x = clamp(x, 0, n - 1), z = clamp(z, 0, n - 1);
  int i = std::min(n - 2, int(x)), j = std::min(n - 2, int(z));
  double u = x - i, v = z - j;
  const float* a = &h[size_t(j) * n + i];
  return (a[0] * (1 - u) + a[1] * u) * (1 - v) + (a[n] * (1 - u) + a[n + 1] * u) * v;
}

// Closest line to y whose steps stay below `step`: halfway between the lowest
// such line above it and the highest one below it.
std::vector<double> limit_steps(const std::vector<double>& y, double step) {
  std::vector<double> up = y, down = y;
  size_t m = y.size();
  for (size_t i = 1; i < m; ++i) up[i] = std::max(up[i], up[i - 1] - step), down[i] = std::min(down[i], down[i - 1] + step);
  for (size_t i = m - 1; i-- > 0;) up[i] = std::max(up[i], up[i + 1] - step), down[i] = std::min(down[i], down[i + 1] + step);
  for (size_t i = 0; i < m; ++i) up[i] = (up[i] + down[i]) / 2;
  return up;
}

std::vector<double> smoothed(const std::vector<double>& y, int reach, int passes) {
  std::vector<double> a = y, b = y;
  int m = int(y.size());
  for (int p = 0; p < passes; ++p) {
    for (int i = 0; i < m; ++i) {
      int r = std::min({reach, i, m - 1 - i});  // symmetric, so the ends stay put
      double sum = 0;
      for (int k = -r; k <= r; ++k) sum += a[size_t(i + k)];
      b[size_t(i)] = sum / (2 * r + 1);
    }
    a.swap(b);
  }
  return a;
}

// Moves y into the cones that open from the pinned values.
void meet_pins(std::vector<double>& y, const std::vector<uint8_t>& pinned, const std::vector<double>& pin, double step) {
  int m = int(y.size()), last = -1;
  for (int i = 0; i < m; ++i)
    if (pinned[size_t(i)]) {
      if (last >= 0) step = std::max(step, std::fabs(pin[size_t(i)] - pin[size_t(last)]) / (i - last));
      last = i;
    }
  if (last < 0) return;
  std::vector<double> lo(y.size(), -1e18), hi(y.size(), 1e18);
  for (size_t i = 0; i < y.size(); ++i)
    if (pinned[i]) lo[i] = hi[i] = pin[i];
  for (size_t i = 1; i < y.size(); ++i) lo[i] = std::max(lo[i], lo[i - 1] - step), hi[i] = std::min(hi[i], hi[i - 1] + step);
  for (size_t i = y.size() - 1; i-- > 0;) lo[i] = std::max(lo[i], lo[i + 1] - step), hi[i] = std::min(hi[i], hi[i + 1] + step);
  for (size_t i = 0; i < y.size(); ++i) y[i] = std::min(std::max(y[i], lo[i]), hi[i]);
}

}  // namespace

std::vector<Vec2> resample(const std::vector<Vec2>& p, double step) {
  std::vector<Vec2> out;
  if (p.empty()) return out;
  out.push_back(p[0]);
  double carry = 0;
  for (size_t i = 1; i < p.size(); ++i) {
    double dx = p[i].x - p[i - 1].x, dz = p[i].z - p[i - 1].z, l = std::hypot(dx, dz);
    double t = step - carry;
    for (; t <= l; t += step) out.push_back({p[i - 1].x + dx * t / l, p[i - 1].z + dz * t / l});
    carry = l - (t - step);
  }
  if (std::hypot(out.back().x - p.back().x, out.back().z - p.back().z) > step * .3) out.push_back(p.back());
  return out;
}

RoadBedReport build_road_beds(int n, std::vector<float>& h, const std::vector<RoadBed>& beds, std::vector<uint8_t> fixed,
                              const std::vector<float>* water) {
  RoadBedReport report;
  const std::vector<float> before = h;
  std::vector<float> ground = h;  // a road crosses water on a deck above it
  if (water)
    for (size_t k = 0; k < h.size(); ++k)
      if ((*water)[k] > .05f) ground[k] += (*water)[k] + .5f, fixed[k] |= 2;
  std::vector<float> low(h.size(), -1e9f), high(h.size(), 1e9f);  // bounds set by the side slopes
  struct Near {
    float d = 1e9f, s = 0, o = 0;  // distance, position along, offset across
  };
  std::vector<Near> near(h.size());
  std::vector<int> touched;
  for (const RoadBed& bed : beds) {
    auto pts = resample(bed.path, 1);
    const size_t m = pts.size();
    if (m < 2) continue;
    std::vector<Vec2> across(m);
    for (size_t j = 0; j < m; ++j) {
      size_t w = bed.half > 2 ? 3 : 1;
      const Vec2 &a = pts[j > w ? j - w : 0], &b = pts[std::min(m - 1, j + w)];
      double tx = b.x - a.x, tz = b.z - a.z, l = std::max(1e-9, std::hypot(tx, tz));
      across[j] = {-tz / l, tx / l};
    }
    auto land = [&](size_t j, double o) { return height(n, ground, pts[j].x + across[j].x * o, pts[j].z + across[j].z * o); };
    std::vector<double> y(m), tilt(m), pin(m, 0), pin_tilt(m, 0);
    std::vector<uint8_t> pinned(m, 0);
    for (size_t j = 0; j < m; ++j) {
      double mean = 0;
      for (int i = -2; i <= 2; ++i) mean += land(j, bed.half * i / 2) / 5;
      double q = (land(j, bed.half) - land(j, -bed.half)) / (2 * bed.half);
      report.side = std::max(report.side, std::fabs(q));
      double bench = eased((std::fabs(q) - kBenchFrom) / (kBenchFull - kBenchFrom));
      if (bench > .99) report.benched += 1;
      y[j] = mean - bench * std::fabs(q) * (bed.half + kMargin), tilt[j] = clamp(q, -bed.crossfall, bed.crossfall);
      // Where any part of the width lies on a fixed bed, the road is at its height.
      int held = 0;
      for (int i = -1; i <= 1; ++i) {
        double x = clamp(pts[j].x + across[j].x * bed.half * i, 0, n - 1), z = clamp(pts[j].z + across[j].z * bed.half * i, 0, n - 1);
        if (fixed[size_t(std::lround(z)) * n + size_t(std::lround(x))] == 1) pin[j] += height(n, h, x, z), ++held;
      }
      if (held) {
        pinned[j] = 1, pin[j] /= held;
        if (held == 3) pin_tilt[j] = clamp((height(n, h, pts[j].x + across[j].x, pts[j].z + across[j].z) - height(n, h, pts[j].x - across[j].x, pts[j].z - across[j].z)) / 2, -.15, .15);
      }
    }
    const int reach = bed.half > 2 ? 6 : 2;
    const std::vector<double> want = y;
    y = smoothed(limit_steps(y, bed.grade), reach, 2);
    for (size_t j = 0; j < m; ++j) y[j] = clamp(y[j], want[j] - bed.depth, want[j] + bed.depth);
    y = smoothed(y, reach, 1);
    tilt = smoothed(tilt, reach, 1);
    meet_pins(y, pinned, pin, bed.grade);
    meet_pins(tilt, pinned, pin_tilt, .02);
    for (size_t j = 1; j < m; ++j)
      if (!pinned[j] || !pinned[j - 1]) report.grade = std::max(report.grade, std::fabs(y[j] - y[j - 1]));

    const double flat = bed.half + kMargin, run = clamp(bed.half * 1.6, 2.5, 14), edge = flat + run;
    // Side slopes, steepened where the hillside would not be met within `run`.
    std::vector<double> cut[2], fill[2];
    for (int s = 0; s < 2; ++s) {
      cut[s].resize(m), fill[s].resize(m);
      for (size_t j = 0; j < m; ++j) {
        double sign = s ? 1 : -1, base = y[j] + tilt[j] * sign * flat, up = 1e9, down = 1e9;
        for (double e = 1; e <= run; e += 1) {
          double rise = (land(j, sign * (flat + e)) - base) / e;
          up = std::min(up, rise), down = std::min(down, -rise);
        }
        cut[s][j] = std::max(kCut, up * 1.05), fill[s][j] = std::max(kFill, down * 1.05);
      }
    }
    for (size_t j = 0; j + 1 < m; ++j) {
      const Vec2 &a = pts[j], &b = pts[j + 1];
      double dx = b.x - a.x, dz = b.z - a.z, l2 = dx * dx + dz * dz;
      if (l2 < 1e-12) continue;
      int x0 = std::max(0, int(std::floor(std::min(a.x, b.x) - edge))), x1 = std::min(n - 1, int(std::ceil(std::max(a.x, b.x) + edge)));
      int z0 = std::max(0, int(std::floor(std::min(a.z, b.z) - edge))), z1 = std::min(n - 1, int(std::ceil(std::max(a.z, b.z) + edge)));
      for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
          double t = clamp(((x - a.x) * dx + (z - a.z) * dz) / l2, 0, 1), ox = x - a.x - t * dx, oz = z - a.z - t * dz, d = std::hypot(ox, oz);
          Near& c = near[size_t(z) * n + x];
          if (d >= edge || d >= c.d) continue;
          if (c.d > 1e8f) touched.push_back(z * n + x);
          double side = (ox * -dz + oz * dx) / std::sqrt(l2);
          c = {float(d), float(double(j) + t), float(side)};
        }
    }
    for (int k : touched) {
      const Near c = near[size_t(k)];
      near[size_t(k)] = {};
      if (fixed[size_t(k)]) continue;
      size_t j = std::min(m - 2, size_t(c.s));
      double t = c.s - double(j);
      auto mix = [&](const std::vector<double>& v) { return v[j] + (v[j + 1] - v[j]) * t; };
      double bed_y = mix(y) + mix(tilt) * clamp(c.o, -flat, flat);
      if (c.d <= flat) {
        h[size_t(k)] = float(bed_y), fixed[size_t(k)] = 1;
        continue;
      }
      int s = c.o > 0;
      low[size_t(k)] = std::max(low[size_t(k)], float(bed_y - mix(fill[s]) * (c.d - flat)));
      high[size_t(k)] = std::min(high[size_t(k)], float(bed_y + mix(cut[s]) * (c.d - flat)));
    }
    touched.clear();
  }
  for (size_t k = 0; k < h.size(); ++k) {
    if (!fixed[k]) {
      float lo = low[k], hi = high[k];
      h[k] = lo > hi ? (lo + hi) / 2 : std::min(std::max(h[k], lo), hi);
    }
    double d = h[k] - before[k];
    (d > 0 ? report.fill : report.cut) += std::fabs(d);
  }
  return report;
}

}  // namespace tessera
