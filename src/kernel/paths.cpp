// Walk masks and A* path search on the grid.
#include <algorithm>
#include <cmath>
#include <queue>

#include "tessera/kernel/grid.hpp"

namespace tessera {

std::vector<uint8_t> walk_mask(Context& ctx, double wade) {
  const int n = ctx.n;
  std::vector<uint8_t> blocked(size_t(n) * n, 0);
  if (const Channel* d = ctx.find("hydro.depth"))
    for (size_t k = 0; k < blocked.size(); ++k) blocked[k] = d->data[k] > wade;
  // Stones too high to step over: [form, x, z, size, yaw, rock, wear, variant, stands].
  auto stones = ctx.records.find("stone.instances");
  if (stones != ctx.records.end())
    for (const auto& s : stones->second.items()) {
      if (s[8].number() < .6) continue;
      const double sx = s[1].number(), sz = s[2].number(), r = s[3].number() * .42;
      blocked[size_t(ctx.index(sx, sz))] = 1;
      for (int z = std::max(0, int(std::ceil(sz - r))); z <= std::min<double>(n - 1, sz + r); ++z)
        for (int x = std::max(0, int(std::ceil(sx - r))); x <= std::min<double>(n - 1, sx + r); ++x)
          if (std::hypot(x - sx, z - sz) <= r) blocked[size_t(z) * n + x] = 1;
    }
  auto it = ctx.records.find("settlement.sites");
  if (it == ctx.records.end()) return blocked;
  for (const auto& b : it->second.items()) {
    std::string type = b.text("type", "");
    if (type == "lane") continue;
    double bx = b.num("x", 0), bz = b.num("z", 0), w = b.num("w", 1), dd = b.num("d", 1), yaw = b.num("yaw", 0);
    double c = std::cos(yaw), s = std::sin(yaw), r = std::hypot(w, dd) / 2 + 1;
    for (int z = std::max(0, int(bz - r)); z < std::min<double>(n, bz + r); ++z)
      for (int x = std::max(0, int(bx - r)); x < std::min<double>(n, bx + r); ++x) {
        double u = c * (x - bx) - s * (z - bz), v = s * (x - bx) + c * (z - bz);
        if (std::fabs(u) > w / 2 || std::fabs(v) > dd / 2) continue;
        if (type == "gate" && std::fabs(u) < w * .19) continue;  // the gateway stays open
        blocked[z * n + x] = 1;
      }
  }
  return blocked;
}

std::vector<int> grid_search(const Context& ctx, const std::vector<uint8_t>& blocked, int from, int to, double max_step,
                             bool diagonal, double slope_cost) {
  const int n = ctx.n;
  const Channel* hc = ctx.find("terrain.height");
  auto h = [&](int k) { return hc ? hc->data[k] : 0.f; };
  std::vector<int> prev(size_t(n) * n, -1);
  std::vector<double> cost(prev.size(), 1e30);
  using Item = std::pair<double, int>;
  std::priority_queue<Item, std::vector<Item>, std::greater<>> open;
  auto guess = [&](int k) {
    if (to < 0) return 0.0;
    double dx = std::abs(k % n - to % n), dz = std::abs(k / n - to / n);
    return diagonal ? std::max(dx, dz) + (M_SQRT2 - 1) * std::min(dx, dz) : dx + dz;
  };
  prev[from] = from, cost[from] = 0;
  open.push({guess(from), from});
  const int moves[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
  while (!open.empty()) {
    auto [f, k] = open.top();
    open.pop();
    if (k == to) break;
    if (f - guess(k) > cost[k] + 1e-9) continue;
    int x = k % n, z = k / n;
    for (int m = 0; m < (diagonal ? 8 : 4); ++m) {
      int jx = x + moves[m][0], jz = z + moves[m][1];
      if (jx < 0 || jz < 0 || jx >= n || jz >= n) continue;
      int j = jz * n + jx;
      if (blocked[j] || std::fabs(h(j) - h(k)) > max_step) continue;
      if (m >= 4) {  // no corner cutting
        int a = z * n + jx, b = jz * n + x;
        if (blocked[a] || blocked[b] ||
            std::max({std::fabs(h(a) - h(k)), std::fabs(h(b) - h(k)), std::fabs(h(a) - h(j)), std::fabs(h(b) - h(j))}) > max_step)
          continue;
      }
      double c = cost[k] + (m >= 4 ? M_SQRT2 : 1) + slope_cost * std::max(0.f, h(j) - h(k));
      if (c >= cost[j]) continue;
      cost[j] = c, prev[j] = k;
      open.push({c + guess(j), j});
    }
  }
  return prev;
}

std::vector<int> trace_path(const std::vector<int>& prev, int from, int to) {
  std::vector<int> cells;
  if (to < 0 || size_t(to) >= prev.size() || prev[to] < 0) return cells;
  for (int k = to; k != from; k = prev[k]) cells.push_back(k);
  cells.push_back(from);
  std::reverse(cells.begin(), cells.end());
  return cells;
}

double world_hour(const Context& ctx, double) { return ctx.clock.hour(); }

}  // namespace tessera
