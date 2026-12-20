// What the land does to the wind, and to rain and snow that fall in it.
#include <algorithm>
#include <cmath>
#include <utility>

#include "weather.hpp"

namespace tessera::weather {

void Ground::shape(const Context& ctx, double toward) {
  const Channel* hc = ctx.find("terrain.height");
  const int n = ctx.n;
  const size_t cells = size_t(n) * n;
  const bool fresh = n_ != n || (hc ? land_ != hc->data : !land_.empty() || wind.size() != cells);
  if (fresh) {
    n_ = n, toward_ = 1e9;
    land_ = hc ? hc->data : std::vector<float>();
    slope_x.assign(cells, 0), slope_z.assign(cells, 0), hollow.assign(cells, 0);
    if (hc) {
      auto at = [&](int x, int z) { return double(land_[size_t(std::clamp(z, 0, n - 1)) * n + std::clamp(x, 0, n - 1)]); };
      const int reach = std::clamp(n / 12, 4, 50);
      double most = .08;  // gentler land than this is left nearly as it is
      for (int z = 0, k = 0; z < n; ++z)
        for (int x = 0; x < n; ++x, ++k) {
          const int x0 = std::max(0, x - 2), x1 = std::min(n - 1, x + 2), z0 = std::max(0, z - 2), z1 = std::min(n - 1, z + 2);
          slope_x[k] = float((at(x1, z) - at(x0, z)) / (x1 - x0)), slope_z[k] = float((at(x, z1) - at(x, z0)) / (z1 - z0));
          const int r = reach, s = int(std::lround(reach * M_SQRT1_2));
          double around = (at(x - r, z) + at(x + r, z) + at(x, z - r) + at(x, z + r) + at(x - s, z - s) + at(x + s, z + s) + at(x - s, z + s) + at(x + s, z - s)) / 8;
          hollow[k] = float((around - at(x, z)) / (2 * r));
          most = std::max<double>(most, std::fabs(hollow[k]));
        }
      for (float& v : hollow) v = float(v / (2 * most));
    }
  }
  if (std::fabs(std::remainder(toward - toward_, 2 * M_PI)) < .05 && wind.size() == cells) return;
  toward_ = toward;
  wind.assign(cells, 1), turn.assign(cells, 0), along.assign(cells, 0);
  const double dx = std::cos(toward), dz = std::sin(toward);
  double most = .3;
  for (size_t k = 0; k < cells; ++k) along[k] = float(slope_x[k] * dx + slope_z[k] * dz), most = std::max<double>(most, std::fabs(along[k]));
  for (size_t k = 0; k < cells; ++k) {
    const double face = along[k] / (2 * most), up = std::atan2(slope_z[k], slope_x[k]);
    wind[k] = float(1 + .5 * face - .5 * hollow[k]);
    turn[k] = float(.5 * face * std::sin(2 * (up - toward)));  // flows round what stands in its way
  }
}

void Ground::share(double speed, bool snow, std::vector<float>& out) const {
  out.resize(wind.size());
  // Drops fall at about 6 m/s and slant with the wind; flakes drift, and
  // settle where the wind slackens.
  const double slant = std::min(snow ? 1.0 : 2.0, speed / 6), lee = snow ? 1.2 * std::min(1.0, speed / 5) : 0;
  double sum = 0;
  for (size_t k = 0; k < out.size(); ++k) out[k] = float(clamp((1 + slant * along[k]) * (1 - lee * (wind[k] - 1)), .2, 3)), sum += out[k];
  const float even = float(double(out.size()) / std::max(1e-9, sum));
  for (float& v : out) v *= even;
}

void Ground::shelter(const Context& ctx, double lean_x, double lean_z) {
  const Channel* rc = ctx.find("settlement.roof");
  const int n = ctx.n;
  const size_t cells = size_t(n) * n;
  if (!rc || rc->data.size() != cells) {
    cover.clear(), roof_.clear();
    return;
  }
  lean_x = std::round(lean_x * 10) / 10, lean_z = std::round(lean_z * 10) / 10;
  const bool fresh = roof_ != rc->data || cover.size() != cells;
  if (!fresh && lean_x == lean_x_ && lean_z == lean_z_) return;
  lean_x_ = lean_x, lean_z_ = lean_z;
  if (fresh) {
    roof_ = rc->data;
    eaves_.assign(cells, -1);
    std::vector<int> line;
    for (size_t k = 0; k < cells; ++k)
      if (!(roof_[k] > 0)) eaves_[k] = int(k), line.push_back(int(k));
    for (size_t i = 0; i < line.size(); ++i) {
      const int k = line[i], x = k % n, z = k / n;
      for (auto [dx, dz] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
        const int a = x + dx, b = z + dz, j = b * n + a;
        if (a >= 0 && b >= 0 && a < n && b < n && eaves_[size_t(j)] < 0) eaves_[size_t(j)] = eaves_[size_t(k)], line.push_back(j);
      }
    }
  }
  cover.assign(cells, -1);
  const double lean = std::hypot(lean_x, lean_z);
  for (int z = 0, k = 0; z < n; ++z)
    for (int x = 0; x < n; ++x, ++k) {
      const double up = roof_[size_t(k)];
      if (!(up > 0)) continue;
      cover[size_t(k)] = k;
      const double top = ctx.height(x, z) + up;
      for (double s = .7; lean > .05 && s / lean < up + 20; s += .7) {
        const int a = int(std::lround(x + lean_x / lean * s)), b = int(std::lround(z + lean_z / lean * s));
        if (a < 0 || b < 0 || a >= n || b >= n) break;
        const double left = top - s / lean - ctx.height(a, b);
        if (left <= 0) break;
        int& c = cover[size_t(b) * n + a];
        if (c < 0 && !(roof_[size_t(b) * n + a] > 0)) c = k;
      }
    }
}

void Ground::roofs(std::vector<float>& fall, bool drips) const {
  if (cover.size() != fall.size()) return;
  std::vector<std::pair<int, float>> runs;
  for (size_t k = 0; k < fall.size(); ++k) {
    const int c = cover[k];
    if (c < 0) continue;
    if (drips && eaves_[size_t(c)] >= 0) runs.push_back({eaves_[size_t(c)], fall[k]});
    fall[k] = 0;
  }
  for (const auto& [k, v] : runs) fall[size_t(k)] += v;
}

double Ground::mist(const Context& ctx, double fog, double speed, std::vector<float>& out) const {
  const int n = ctx.n;
  out.assign(size_t(n) * n * 2, 0.f);
  const double calm = 1 - eased((speed - 2) / 4);
  if (!(fog > 0) || land_.empty() || calm <= 0) return 0;
  // Floor of the valley and height of the hills about a cell, on samples some
  // metres apart: the lowest and highest land within reach, evened out.
  const int m = std::min(n, 65), reach = std::max(2, m / 8);
  const double step = double(n - 1) / std::max(1, m - 1);
  std::vector<float> low(size_t(m) * m), high;
  for (int z = 0; z < m; ++z)
    for (int x = 0; x < m; ++x) low[size_t(z) * m + x] = float(ctx.height(x * step, z * step) + ctx.depth(x * step, z * step));
  high = low;
  auto pass = [&](std::vector<float>& v, auto take, float start, bool mean) {
    for (int way = 0; way < 2; ++way) {
      const std::vector<float> was = v;
      for (int z = 0; z < m; ++z)
        for (int x = 0; x < m; ++x) {
          float r = start;
          for (int i = -reach; i <= reach; ++i) {
            const int a = std::clamp(way ? x : x + i, 0, m - 1), b = std::clamp(way ? z + i : z, 0, m - 1);
            r = take(r, was[size_t(b) * m + a]);
          }
          v[size_t(z) * m + x] = mean ? r / float(2 * reach + 1) : r;
        }
    }
  };
  auto sum = [](float a, float b) { return a + b; };
  pass(low, [](float a, float b) { return std::min(a, b); }, 1e9f, false), pass(low, sum, 0, true);
  pass(high, [](float a, float b) { return std::max(a, b); }, -1e9f, false), pass(high, sum, 0, true);
  double relief = 0;
  for (size_t k = 0; k < low.size(); ++k) relief += (high[k] - low[k]) / double(low.size());
  const double share = calm * eased((relief - 4) / 8);
  if (share <= 0) return 0;
  for (int z = 0, k = 0; z < n; ++z)
    for (int x = 0; x < n; ++x, ++k) {
      const double u = std::min(x / step, m - 1.001), v = std::min(z / step, m - 1.001);
      const int i = int(u), j = int(v);
      auto at = [&](const std::vector<float>& of) {
        const float* q = &of[size_t(j) * m + i];
        return (q[0] * (1 - u + i) + q[1] * (u - i)) * (1 - v + j) + (q[m] * (1 - u + i) + q[m + 1] * (u - i)) * (v - j);
      };
      const double floor = at(low), depth = std::min(40.0, (.15 + .35 * fog) * (at(high) - floor));
      out[size_t(k) * 2] = float(floor + depth);
      out[size_t(k) * 2 + 1] = float(.07 * std::pow(fog, 1.5) * share);
    }
  return share;
}

}  // namespace tessera::weather
