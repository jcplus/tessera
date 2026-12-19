// Roads: classes, line helpers, routing over the land and road beds.
#include <algorithm>
#include <cmath>
#include <numeric>
#include <queue>

#include "settlement.hpp"

namespace tessera::settlement {

int road_class(const std::string& id) {
  for (int i = 0; i < int(std::size(kRoads)); ++i)
    if (id == kRoads[i].id) return i;
  return -1;
}

Json to_json(const Road& r) {
  Json o = Json::object(), p = Json::array();
  o["class"] = kRoads[r.cls].id, o["width"] = r.width, o["group"] = r.group;
  o["surface"] = surface_of(r).id, o["age"] = r.age;
  for (const Vec2& v : r.path) p.push(Json::list(std::vector<double>{std::round(v.x * 100) / 100, std::round(v.z * 100) / 100}));
  o["path"] = p;
  return o;
}

Road road_from(const Json& o) {
  Road r;
  r.cls = std::max(0, road_class(o.text("class", "street")));
  r.width = o.num("width", kRoads[r.cls].width), r.group = o.integer("group", 0);
  r.surface = surface_index(o.text("surface", "")), r.age = o.num("age", r.age);
  r.path = read_path(o.get("path"));
  return r;
}

double length(const std::vector<Vec2>& p) {
  double l = 0;
  for (size_t i = 1; i < p.size(); ++i) l += std::hypot(p[i].x - p[i - 1].x, p[i].z - p[i - 1].z);
  return l;
}

double segment_distance(Vec2 p, Vec2 a, Vec2 b) {
  double dx = b.x - a.x, dz = b.z - a.z, l2 = dx * dx + dz * dz;
  double t = l2 > 0 ? clamp(((p.x - a.x) * dx + (p.z - a.z) * dz) / l2, 0, 1) : 0;
  return std::hypot(p.x - a.x - t * dx, p.z - a.z - t * dz);
}

double road_distance(const Road& r, Vec2 p) {
  double best = 1e30;
  for (size_t i = 1; i < r.path.size(); ++i) best = std::min(best, segment_distance(p, r.path[i - 1], r.path[i]));
  if (r.path.size() == 1) best = std::hypot(p.x - r.path[0].x, p.z - r.path[0].z);
  return best;
}

// Shortest path over a lattice whose links reach several nodes away, so that
// a road can take any of 32 headings. The state holds the heading as well:
// turns cost, and the grade of every link is judged over its whole length.
std::vector<Vec2> route(const Context& ctx, Vec2 a, Vec2 b, int cls, const std::vector<uint8_t>* taken) {
  const RoadClass& rc = kRoads[cls];
  const Channel* depth = ctx.find("hydro.depth");
  const double cell = std::max(3.0, (ctx.n - 1) / 160.0);
  const int m = int((ctx.n - 1) / cell) + 1;
  struct Link {
    int x, z;
    double len, dx, dz;
  };
  static const std::vector<Link> links = [] {
    std::vector<Link> v;
    for (int z = -3; z <= 3; ++z)
      for (int x = -3; x <= 3; ++x)
        if (std::gcd(x, z) == 1) v.push_back({x, z, std::hypot(x, z), x / std::hypot(x, z), z / std::hypot(x, z)});
    return v;
  }();
  const int L = int(links.size());
  auto node = [&](Vec2 p) { return std::clamp(int(std::lround(p.z / cell)), 0, m - 1) * m + std::clamp(int(std::lround(p.x / cell)), 0, m - 1); };
  const int from = node(a), to = node(b);
  if (from == to) return {a, b};
  // Land as the road would meet it, without bumps shorter than its width.
  std::vector<double> y(size_t(m) * m);
  std::vector<uint8_t> wet(y.size(), 0), used(y.size(), 0);
  for (int k = 0; k < m * m; ++k) {
    double x = k % m * cell, z = k / m * cell;
    for (int j = -1; j <= 1; ++j)
      for (int i = -1; i <= 1; ++i) y[size_t(k)] += ctx.height(x + i * cell / 2, z + j * cell / 2) / 9;
    if (taken) used[size_t(k)] = (*taken)[size_t(ctx.index(x, z))];
    wet[size_t(k)] = depth && depth->data[size_t(ctx.index(x, z))] > .3f;
  }
  auto at = [&](int x, int z) { return y[size_t(std::clamp(z, 0, m - 1)) * m + std::clamp(x, 0, m - 1)]; };
  std::vector<float> cost(y.size() * L, 1e30f);
  std::vector<int> prev(cost.size(), -1);
  using Item = std::pair<float, int>;
  std::priority_queue<Item, std::vector<Item>, std::greater<>> open;
  auto guess = [&](int k) { return float(std::hypot(k % m - to % m, k / m - to / m) * cell); };
  int goal = -1;
  auto relax = [&](int k, int heading, float base, int state) {
    int x = k % m, z = k / m;
    for (int l = 0; l < L; ++l) {
      const Link& e = links[size_t(l)];
      int jx = x + e.x, jz = z + e.z;
      if (jx < 0 || jz < 0 || jx >= m || jz >= m) continue;
      double turn = 0;
      if (heading >= 0) {
        double c = e.dx * links[size_t(heading)].dx + e.dz * links[size_t(heading)].dz;
        // No bend tighter than the road can take; neighbouring headings always pass.
        if (std::acos(clamp(c, -1, 1)) > std::max(.34, e.len * cell / (1.2 * rc.width))) continue;
        turn = (1 - c) * 4 * rc.width;
      }
      int j = jz * m + jx, mx = x + (e.x + (e.x > 0)) / 2, mz = z + (e.z + (e.z > 0)) / 2;
      double run = e.len * cell, rise = std::fabs(y[size_t(j)] - y[size_t(k)]) / run / rc.grade;
      double gx = (at(mx + 1, mz) - at(mx - 1, mz)) / (2 * cell), gz = (at(mx, mz + 1) - at(mx, mz - 1)) / (2 * cell);
      double side = std::fabs(gz * e.dx - gx * e.dz);
      double rate = 1 + rise * rise + (rise > .9 ? 40 * (rise - .9) : 0) + 3 * side * side * rc.width / 5;
      if (wet[size_t(j)] || wet[size_t(std::clamp(mz, 0, m - 1)) * m + std::clamp(mx, 0, m - 1)]) rate += 15;
      if (used[size_t(j)]) rate += 5;
      float c = float(base + run * rate + turn);
      size_t q = size_t(j) * L + l;
      if (c >= cost[q]) continue;
      cost[q] = c, prev[q] = state;
      open.push({c + guess(j), int(q)});
    }
  };
  relax(from, -1, 0, -1);
  while (!open.empty()) {
    auto [f, q] = open.top();
    open.pop();
    int k = q / L;
    if (k == to) {
      goal = q;
      break;
    }
    if (f > cost[size_t(q)] + guess(k) + 1e-3f) continue;
    relax(k, q % L, cost[size_t(q)], q);
  }
  std::vector<Vec2> p;
  for (int q = goal; q >= 0; q = prev[size_t(q)]) p.push_back({(q / L) % m * cell, (q / L) / m * cell});
  p.push_back(a);
  std::reverse(p.begin(), p.end());
  p.back() = b;
  p = resample(p, 2);
  for (int pass = 0; pass < 6; ++pass) {  // round the corners of the lattice
    std::vector<Vec2> q = p;
    for (size_t i = 1; i + 1 < p.size(); ++i) {
      int r = int(std::min({size_t(2), i, p.size() - 1 - i}));
      double sx = 0, sz = 0;
      for (int j = -r; j <= r; ++j) sx += p[size_t(int(i) + j)].x, sz += p[size_t(int(i) + j)].z;
      q[i] = {sx / (2 * r + 1), sz / (2 * r + 1)};
    }
    p = q;
  }
  return resample(p, 3);
}

std::vector<uint8_t> bed_mask(int n, const std::vector<Road>& roads) {
  std::vector<uint8_t> mask(size_t(n) * n, 0);
  for (const Road& r : roads)
    for (const Area& a : fill_band(n, r.path, r.width / 2 + 1.45)) mask[size_t(a.k)] = 1;
  return mask;
}

RoadBedReport level_roads(Context& ctx, const std::vector<Road>& roads, size_t from, const std::vector<Site>& sites) {
  Channel* hc = ctx.find("terrain.height");
  if (!hc) return {};
  const Channel* dc = ctx.find("hydro.depth");
  auto fixed = bed_mask(ctx.n, {roads.begin(), roads.begin() + long(from)});
  for (const Site& s : sites) {
    if (s.type == "gate") continue;
    double r = std::hypot(s.w, s.d) / 2 + 2;
    for (int z = std::max(0, int(s.z - r)); z <= std::min(ctx.n - 1, int(s.z + r)); ++z)
      for (int x = std::max(0, int(s.x - r)); x <= std::min(ctx.n - 1, int(s.x + r)); ++x)
        if (occupies(s, x, z, .6)) fixed[size_t(z) * ctx.n + x] = 1;
  }
  std::vector<const Road*> order;
  for (size_t i = from; i < roads.size(); ++i) order.push_back(&roads[i]);
  std::stable_sort(order.begin(), order.end(), [](const Road* a, const Road* b) { return a->cls < b->cls; });
  std::vector<RoadBed> beds;
  for (const Road* r : order) {
    const RoadClass& c = kRoads[r->cls];
    beds.push_back({r->path, r->width / 2, c.grade, c.crossfall, c.depth});
  }
  auto report = build_road_beds(ctx.n, hc->data, beds, std::move(fixed), dc ? &dc->data : nullptr);
  ctx.touch("terrain.height");
  return report;
}

Json to_json(const RoadBedReport& r) {
  Json o = Json::object();
  auto cents = [](double v) { return std::round(v * 100) / 100; };
  o["cut"] = std::round(r.cut), o["fill"] = std::round(r.fill), o["max_grade"] = cents(r.grade);
  o["steepest_side"] = cents(r.side), o["benched"] = std::round(r.benched);
  return o;
}

}  // namespace tessera::settlement
