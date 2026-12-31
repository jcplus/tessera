// River relief: land rises, rivers cut down, slopes creep and collapse.
//
// The balance is solved on a coarse grid first and refined step by step. One
// step orders the cells from the outlets upstream, sums the drained area and
// solves the cutting of every cell against its receiver, implicitly, in one
// pass: dh/dt = uplift - k * area^m * slope.
#include "relief.hpp"

#include <algorithm>
#include <cmath>
#include <queue>

namespace tessera::terrain {
namespace {

constexpr int kDx[8] = {1, -1, 0, 0, 1, 1, -1, -1}, kDz[8] = {0, 0, 1, -1, 1, -1, 1, -1};
constexpr double kLen[8] = {1, 1, 1, 1, M_SQRT2, M_SQRT2, M_SQRT2, M_SQRT2};

const Landform kLandforms[] = {
    // name       amp  scale oct ridged  m    talus  creep valley
    {"plains", 3, 90, 4, false, .45, .2, 30, .3},
    {"hills", 10, 60, 5, false, .45, .55, 14, .22},
    {"mountains", 26, 70, 6, true, .45, 1.05, 6, .2},
    {"coast", 7, 55, 5, false, .45, .6, 14, .2}};

struct Noise {
  std::vector<float> field = std::vector<float>(256 * 256);
  explicit Noise(Rng& r) {
    for (auto& f : field) f = float(r() * 2 - 1);
  }
  double at(double x, double z) const {
    int i = int(std::floor(x)), j = int(std::floor(z));
    double u = eased(x - i), v = eased(z - j);
    auto c = [&](int p, int q) { return field[size_t((p & 255) + 256 * (q & 255))]; };
    return (c(i, j) * (1 - u) + c(i + 1, j) * u) * (1 - v) + (c(i, j + 1) * (1 - u) + c(i + 1, j + 1) * u) * v;
  }
  double fractal(double x, double z, int octaves, bool ridged) const {
    double sum = 0, norm = 0, w = 1, f = 1;
    for (int o = 0; o < octaves; ++o, f *= 2, w *= .5) {
      double s = at(x * f + o * 17.3, z * f - o * 9.1);
      sum += w * (ridged ? 1 - 2 * std::fabs(s) : s), norm += w;
    }
    return sum / norm;
  }
};

struct Grid {
  int n;
  double cell, origin;  // map coordinate of the first sample
  std::vector<float> h;
  double x(int k) const { return origin + (k % n) * cell; }
  double z(int k) const { return origin + (k / n) * cell; }
  // Smooth (cubic) sampling at map coordinates.
  double sample(double px, double pz) const {
    double u = clamp((px - origin) / cell, 0, n - 1), v = clamp((pz - origin) / cell, 0, n - 1);
    int i = std::min(n - 2, int(u)), j = std::min(n - 2, int(v));
    u -= i, v -= j;
    auto weights = [](double t, double w[4]) {
      w[0] = ((-t + 2) * t - 1) * t / 2, w[1] = ((3 * t - 5) * t * t + 2) / 2, w[2] = ((-3 * t + 4) * t + 1) * t / 2, w[3] = (t - 1) * t * t / 2;
    };
    double a[4], b[4], sum = 0;
    weights(u, a), weights(v, b);
    for (int q = 0; q < 4; ++q)
      for (int p = 0; p < 4; ++p)
        sum += a[p] * b[q] * h[size_t(std::clamp(j + q - 1, 0, n - 1)) * n + std::clamp(i + p - 1, 0, n - 1)];
    return sum;
  }
};

// Lowers whatever stands steeper than `slope` towards a neighbour. A lowered
// cell still has a lower neighbour, so no hollows appear.
void collapse(std::vector<float>& h, int n, double cell, const std::vector<float>& slope) {
  for (int pass = 0; pass < 2; ++pass) {
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        float& v = h[size_t(z) * n + x];
        const float s = float(slope[size_t(z) * n + x] * cell), d = float(s * M_SQRT2);
        if (x) v = std::min(v, h[size_t(z) * n + x - 1] + s);
        if (z) {
          const float* up = &h[size_t(z - 1) * n + x];
          v = std::min(v, up[0] + s);
          if (x) v = std::min(v, up[-1] + d);
          if (x + 1 < n) v = std::min(v, up[1] + d);
        }
      }
    for (int z = n; z-- > 0;)
      for (int x = n; x-- > 0;) {
        float& v = h[size_t(z) * n + x];
        const float s = float(slope[size_t(z) * n + x] * cell), d = float(s * M_SQRT2);
        if (x + 1 < n) v = std::min(v, h[size_t(z) * n + x + 1] + s);
        if (z + 1 < n) {
          const float* dn = &h[size_t(z + 1) * n + x];
          v = std::min(v, dn[0] + s);
          if (x) v = std::min(v, dn[-1] + d);
          if (x + 1 < n) v = std::min(v, dn[1] + d);
        }
      }
  }
}

// Soil creep: smooths crests; `fixed` cells stay.
void creep(std::vector<float>& h, int n, double rate, const std::vector<uint8_t>& fixed) {
  int passes = std::clamp(int(std::ceil(rate / .2)), 1, 5);
  float a = float(std::min(.2, rate / passes));
  std::vector<float> src;
  for (int p = 0; p < passes; ++p) {
    src = h;
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        size_t k = size_t(z) * n + x;
        if (fixed[k]) continue;
        float c = src[k], l = x ? src[k - 1] : c, r = x + 1 < n ? src[k + 1] : c, u = z ? src[k - n] : c, d = z + 1 < n ? src[k + n] : c;
        h[k] = c + a * (l + r + u + d - 4 * c);
      }
  }
}

// Rivers shift their bed sideways and leave a flat floor as wide as the
// water they carry asks for. A cell takes the height of the nearest reach, so
// the floor falls with the river.
void widen_valleys(std::vector<float>& h, const Flow& flow, int n, double cell, double width, const std::vector<uint8_t>& fixed) {
  std::vector<float> near(h.size(), 1e9f), floor(h.size(), 1e9f);
  for (int k = 0; k < n * n; ++k) {
    double r = std::min(40.0, width * std::sqrt(double(flow.area[size_t(k)])) / 2) / cell;
    if (r < 1 || flow.area[size_t(k)] < 1500) continue;  // gullies stay sharp
    int x0 = k % n, z0 = k / n, q = int(r);
    for (int z = std::max(0, z0 - q); z <= std::min(n - 1, z0 + q); ++z)
      for (int x = std::max(0, x0 - q); x <= std::min(n - 1, x0 + q); ++x) {
        double d = std::hypot(x - x0, z - z0);
        size_t j = size_t(z) * n + x;
        if (d > r || d >= near[j]) continue;
        near[j] = float(d), floor[j] = float(h[size_t(k)] + .025 * d * cell);
      }
  }
  for (size_t k = 0; k < h.size(); ++k)
    if (!fixed[k]) h[k] = std::min(h[k], floor[k]);
}

}  // namespace

const Landform* landform(const std::string& name) {
  for (const Landform& l : kLandforms)
    if (name == l.name) return &l;
  return nullptr;
}

std::vector<uint8_t> rim(int n, const std::vector<float>* inflow) {
  std::vector<uint8_t> out(size_t(n) * n, 0);
  auto open = [&](size_t k) { out[k] = !inflow || (*inflow)[k] <= 0; };
  for (int i = 0; i < n; ++i) open(size_t(i)), open(size_t(n - 1) * n + i), open(size_t(i) * n), open(size_t(i) * n + n - 1);
  return out;
}

Flow route_flow(int n, double cell, const std::vector<float>& h, const std::vector<uint8_t>& outlet, const std::vector<float>* inflow) {
  Flow f;
  const size_t cells = size_t(n) * n;
  f.order.reserve(cells), f.receiver.assign(cells, -1), f.area.assign(cells, float(cell * cell));
  if (inflow)
    for (size_t k = 0; k < cells; ++k) f.area[k] += (*inflow)[k];
  // Flood upwards from the outlets; `level` is the height water must reach.
  using Item = std::pair<float, int>;
  std::priority_queue<Item, std::vector<Item>, std::greater<>> open;
  std::vector<float> level(cells, 0);
  std::vector<uint8_t> state(cells, 0);  // 1 queued, 2 done
  for (size_t k = 0; k < cells; ++k)
    if (outlet[k]) f.receiver[k] = int(k), level[k] = h[k], state[k] = 1, open.push({h[k], int(k)});
  while (!open.empty()) {
    int k = open.top().second;
    open.pop();
    int x = k % n, z = k / n, best = -1;
    double steepest = 0;
    for (int d = 0; d < 8; ++d) {
      int jx = x + kDx[d], jz = z + kDz[d];
      if (jx < 0 || jz < 0 || jx >= n || jz >= n) continue;
      int j = jz * n + jx;
      if (state[size_t(j)] == 2) {
        double s = (h[size_t(k)] - h[size_t(j)]) / kLen[d];
        if (s > steepest) steepest = s, best = j;
      } else if (!state[size_t(j)]) {
        state[size_t(j)] = 1, f.receiver[size_t(j)] = k, level[size_t(j)] = std::max(h[size_t(j)], level[size_t(k)]);
        open.push({level[size_t(j)], j});
      }
    }
    if (best >= 0 && !outlet[size_t(k)] && level[size_t(k)] <= h[size_t(k)]) f.receiver[size_t(k)] = best;
    state[size_t(k)] = 2;
    f.order.push_back(k);
  }
  for (size_t i = f.order.size(); i-- > 0;) {
    int k = f.order[i], r = f.receiver[size_t(k)];
    if (r != k) f.area[size_t(r)] += f.area[size_t(k)];
  }
  return f;
}

void fill_hollows(std::vector<float>& h, const Flow& flow, int n, double cell) {
  for (int k : flow.order) {
    int r = flow.receiver[size_t(k)];
    if (r == k) continue;
    double d = std::hypot(k % n - r % n, k / n - r / n) * cell;
    h[size_t(k)] = std::max(h[size_t(k)], float(h[size_t(r)] + 2e-3 * d));
  }
}

void cut_gullies(std::vector<float>& h, int n, const GullyForm& form, double share, const std::vector<float>* where) {
  if (share <= 0) return;
  // The lie of the land at the size of the great gullies, and at three times it.
  const auto blurred = [&](std::vector<float> v, double sigma) {
    const int r = std::max(1, int(std::lround(sigma )));
    std::vector<float> line(size_t(n) + 1);
    for (int pass = 0; pass < 3; ++pass)
      for (int dir = 0; dir < 2; ++dir)
        for (int row = 0; row < n; ++row) {
          const auto at = [&](int i) -> float& { return v[dir ? size_t(i) * n + row : size_t(row) * n + i]; };
          for (int i = 0; i < n; ++i) line[size_t(i)] = at(i);
          double sum = 0;
          const auto held = [&](int i) { return double(line[size_t(std::clamp(i, 0, n - 1))]) + (i < 0 ? double(line[0] - line[size_t(std::min(-i, n - 1))]) : i >= n ? double(line[size_t(n - 1)] - line[size_t(std::max(0, 2 * (n - 1) - i))]) : 0.); };
          for (int i = -r; i <= r; ++i) sum += held(i);
          for (int i = 0; i < n; ++i) at(i) = float(sum / (2 * r + 1)), sum += held(i + r + 1) - held(i - r);
        }
    return v;
  };
  const std::vector<float> lie = blurred(h, form.size / 6), wide = blurred(h, form.size * .6);
  const auto at = [&](int x, int z) { return double(lie[size_t(std::clamp(z, 0, n - 1)) * n + std::clamp(x, 0, n - 1)]); };
  for (int z = 0; z < n; ++z)
    for (int x = 0; x < n; ++x) {
      const size_t k = size_t(z) * n + x;
      const double here = where ? (*where)[k] : 1;
      if (here <= 0) continue;
      Hillside land;
      land.at = {double(x), 0, double(z)};
      const int x0 = std::max(0, x - 1), x1 = std::min(n - 1, x + 1), z0 = std::max(0, z - 1), z1 = std::min(n - 1, z + 1);
      land.uphill = {(at(x1, z) - at(x0, z)) / (x1 - x0), 0, (at(x, z1) - at(x, z0)) / (z1 - z0)};
      land.stand = (lie[k] - wide[k]) / (.15 * form.size);
      h[k] += float(share * here * gullied(land, form).rise);
    }
}

std::vector<float> river_relief(int n, const Landform& form, const ReliefOptions& o, std::vector<float>& inflow) {
  Rng rng(o.seed);
  const Noise noise(rng);
  const double side = n - 1, pad = side / 2, span = side + 2 * pad, target = 2 * o.amplitude, pi = M_PI;
  const double lean = rng() * 2 * pi, dirx = std::cos(lean), dirz = std::sin(lean);  // the region drains this way
  // Below 0: sea. Distance to the shore in map sides.
  auto shore = [&](double x, double z) {
    double u = x / side, v = z / side, wob = .07 * noise.fractal(x / o.scale + 41, z / o.scale + 7, 4, false);
    switch (o.sea) {
      case 'e': return .68 - u + wob;
      case 'w': return u - .32 + wob;
      case 's': return .68 - v + wob;
      case 'n': return v - .32 + wob;
      case 'i': return .42 - std::hypot(u - .5, v - .5) + wob;
      default: return 1.0;
    }
  };
  auto uplift = [&](double x, double z) {
    double v = noise.fractal(x / o.scale, z / o.scale, o.octaves, o.ridged);
    return std::max(.15, 1 + .9 * v);
  };
  auto erodible = [&](double x, double z) { return std::exp(.7 * noise.fractal(x / o.scale * 1.7 + 90, z / o.scale * 1.7 + 30, 3, false)); };

  // One round of cutting on a grid. `still` cells keep their height.
  struct Field {
    std::vector<float> rise, soft, stand;  // uplift, erodibility, steepest slope
  };
  auto fields = [&](const Grid& g) {
    Field f;
    f.rise.resize(g.h.size()), f.soft.resize(g.h.size()), f.stand.resize(g.h.size());
    for (int k = 0; k < int(g.h.size()); ++k) {
      double soft = erodible(g.x(k), g.z(k));
      f.rise[size_t(k)] = float(uplift(g.x(k), g.z(k))), f.soft[size_t(k)] = float(soft);
      f.stand[size_t(k)] = float(form.talus * clamp(1.5 - .7 * soft, .55, 1));  // soft ground does not stand as steep
    }
    return f;
  };
  double strength = 1;  // erodibility; steered so that the relief comes out right
  auto spread = [&](const Grid& g) {
    double lo = 1e30, hi = -1e30;
    for (int k = 0; k < int(g.h.size()); ++k) {
      double x = g.x(k), z = g.z(k);
      if (x < 0 || z < 0 || x > side || z > side) continue;
      lo = std::min<double>(lo, g.h[size_t(k)]), hi = std::max<double>(hi, g.h[size_t(k)]);
    }
    return o.sea ? hi : hi - lo;
  };
  auto round = [&](Grid& g, const Field& f, const std::vector<uint8_t>& outlet, const std::vector<float>* inflow, double dt) {
    Flow flow = route_flow(g.n, g.cell, g.h, outlet, inflow);
    for (int k : flow.order) {
      int r = flow.receiver[size_t(k)];
      if (r == k) continue;
      double d = (k % g.n != r % g.n && k / g.n != r / g.n) ? M_SQRT2 : 1, hr = g.h[size_t(r)];
      double cut = strength * f.soft[size_t(k)] * dt * std::pow(double(flow.area[size_t(k)]), form.concavity) / (d * g.cell);
      double y = (g.h[size_t(k)] + dt * f.rise[size_t(k)] + cut * hr) / (1 + cut);
      g.h[size_t(k)] = float(clamp(y, hr + 2e-3 * d * g.cell, hr + f.stand[size_t(k)] * g.cell * d));
    }
    // Creep balances cutting a given distance from the crests.
    double rate = strength * std::pow(form.hillslope, 1 + 2 * form.concavity) * .25 * dt / (g.cell * g.cell);
    creep(g.h, g.n, std::min(rate, 1.0), outlet);
    return flow;
  };

  double cell = 2;
  while (span / cell > 1100) cell *= 2;
  const double finest = cell;
  while (span / (cell * 2) >= 40) cell *= 2;
  Grid g;
  std::vector<uint8_t> outlet;
  for (bool first = true;; cell /= 2, first = false) {
    Grid next{int(std::ceil(span / cell)) + 1, cell, -pad, {}};
    next.h.resize(size_t(next.n) * next.n);
    outlet.assign(next.h.size(), 0);
    for (int k = 0; k < int(next.h.size()); ++k) {
      double x = next.x(k), z = next.z(k), rough = noise.at(x / cell * .63 + 3, z / cell * .63 + 8);
      int ix = k % next.n, iz = k / next.n;
      if (o.sea) outlet[size_t(k)] = shore(x, z) <= 0;
      else outlet[size_t(k)] = (ix == 0 && dirx < -.38) || (ix == next.n - 1 && dirx > .38) || (iz == 0 && dirz < -.38) || (iz == next.n - 1 && dirz > .38);
      double y = first ? target * (.5 + .3 * rough) * .3 - (x * dirx + z * dirz) / span * target * .5 + target * .5 : g.sample(x, z) + target * .004 * rough * cell / finest;
      next.h[size_t(k)] = float(outlet[size_t(k)] ? 0 : std::max(y, 1e-3));
    }
    g = std::move(next);
    Field f = fields(g);
    int rounds = first ? 80 : cell > finest ? 24 : 12;
    for (int i = 0; i < rounds; ++i) {
      double now = spread(g);
      if (i) strength *= clamp(std::pow(now / target, .7), .7, 1.4);
      round(g, f, outlet, nullptr, target * (first ? .25 : .12));
    }
    if (cell <= finest) break;
  }

  // The map itself, at one metre, fed by the rivers of the region.
  Flow region = route_flow(g.n, g.cell, g.h, outlet);
  Grid m{n, 1, 0, std::vector<float>(size_t(n) * n)};
  auto edge = rim(n);
  inflow.assign(m.h.size(), 0);
  for (int k = 0; k < n * n; ++k) {
    double x = k % n, z = k / n;
    double y = g.sample(x, z) + (edge[size_t(k)] ? 0 : target * .003 * noise.at(x * .41 + 5, z * .41 + 2));
    m.h[size_t(k)] = float(y);
    if (o.sea && shore(x, z) <= 0) edge[size_t(k)] = 1, m.h[size_t(k)] = 0;
  }
  auto inside = [&](int k) { return g.x(k) >= 0 && g.z(k) >= 0 && g.x(k) <= side && g.z(k) <= side; };
  // Does water from here cross the map, or only clip its border?
  auto stays = [&](int k) {
    for (int i = 0; i < int(std::ceil(20 / g.cell)); ++i) {
      if (!inside(k)) return false;
      int r = region.receiver[size_t(k)];
      if (r == k) break;
      k = r;
    }
    return inside(k);
  };
  for (int k = 0; k < n * n; ++k) {
    if (!edge[size_t(k)] || (o.sea && m.h[size_t(k)] <= 0)) continue;
    int i = int(std::lround((k % n - g.origin) / g.cell)), j = int(std::lround((k / n - g.origin) / g.cell));
    if (stays(j * g.n + i)) edge[size_t(k)] = 0, inflow[size_t(k)] = 1;
  }
  for (int k = 0; k < int(g.h.size()); ++k) {
    int r = region.receiver[size_t(k)];
    if (r == k || inside(k) || !inside(r) || !stays(r)) continue;
    int x = int(std::lround(g.x(r))), z = int(std::lround(g.z(r))), gap = std::min({x, z, n - 1 - x, n - 1 - z});
    int at = gap == x ? z * n : gap == n - 1 - x ? z * n + n - 1 : gap == z ? x : (n - 1) * n + x;
    if (o.sea && m.h[size_t(at)] <= 0) continue;
    edge[size_t(at)] = 0, inflow[size_t(at)] += region.area[size_t(k)];
  }
  const Field f = fields(m);
  if (n <= 2600)
    for (int i = 0; i < 5; ++i) round(m, f, edge, &inflow, target * .05);
  Flow flow = route_flow(n, 1, m.h, edge, &inflow);
  widen_valleys(m.h, flow, n, 1, form.valley, edge);
  creep(m.h, n, .4, std::vector<uint8_t>(m.h.size(), 0));
  collapse(m.h, n, 1, f.stand);
  if (o.gullies > 0) {
    GullyForm cut;
    cut.size = std::max(12., o.scale * .5), cut.steep = std::max(.3, form.talus * .8), cut.seed = o.seed;
    cut_gullies(m.h, n, cut, o.gullies);
  }
  if (o.ribs > 0) {  // frost and falling rock work on steep faces only
    GullyForm cut;
    cut.size = std::max(8., o.scale * .3), cut.gentle = .15, cut.steep = .9, cut.round = .35, cut.seed = o.seed + 101;
    cut_gullies(m.h, n, cut, o.ribs);
  }
  double lo = 1e30, hi = -1e30;
  for (float v : m.h) lo = std::min<double>(lo, v), hi = std::max<double>(hi, v);
  // Never scaled up: slopes would stand too steep.
  double gain = std::min(1.0, target / std::max(1e-6, o.sea ? hi : hi - lo));
  for (float& v : m.h) v = float(o.sea ? v * gain : (v - (lo + hi) / 2) * gain);
  if (o.sea) {
    for (int k = 0; k < n * n; ++k) {
      double s = shore(k % n, k / n);
      if (s <= 0) m.h[size_t(k)] = float(-o.amplitude * 1.3 * (1 - std::exp(s * 5)));
      else m.h[size_t(k)] = float(m.h[size_t(k)] * eased(s * side / 12 + .1));  // a beach before the hills
    }
  }
  fill_hollows(m.h, route_flow(n, 1, m.h, rim(n, &inflow)), n, 1);
  return m.h;
}

}  // namespace tessera::terrain
