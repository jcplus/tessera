// Cuts the land between the roads into lots.
// Rays leave the edge of every road at right angles, round its ends as well.
// Each ray runs until it meets another road, water, a steep slope or land
// another road has taken, so the rays of a road cover the strip of the block
// that belongs to it. Along a road the strip is then cut into lots. Every
// lot fronts its road, and neighbouring lots share their side line.
#include <algorithm>
#include <cmath>

#include "settlement.hpp"

namespace tessera::settlement {

namespace {

constexpr double kStep = .5;      // along a ray and between rays, metres
constexpr double kSteep = .6;     // land steeper than this is not worth owning
constexpr double kNarrow = 9;     // frontage that always makes a lot
constexpr double kOwnEdge = 1.3;  // the first cells of a ray may still be the road's own

struct Ray {
  Vec2 p, dir;         // foot on the edge of the road, direction out
  double s, far = 0;   // metres along the edge; where rays that converge must stop
  double deep = 0, gentle = 0;  // how far it got, and the last of it on gentle land
  bool live = true;
};
struct Edge {
  size_t road;
  std::vector<Ray> rays;
};

// Once round the road: one side, the end, the other side, the start.
std::vector<Ray> rays_round(const Road& road, double reach) {
  const auto pts = resample(road.path, kStep);
  const int m = int(pts.size());
  const double half = road.width / 2;
  std::vector<Vec2> along(static_cast<size_t>(m));
  for (int i = 0; i < m; ++i) {
    const Vec2 a = pts[size_t(std::max(0, i - 8))], b = pts[size_t(std::min(m - 1, i + 8))];
    const double l = std::max(1e-9, std::hypot(b.x - a.x, b.z - a.z));
    along[size_t(i)] = {(b.x - a.x) / l, (b.z - a.z) / l};
  }
  std::vector<Vec2> centre, dirs;
  auto cap = [&](Vec2 p, Vec2 t, double turn) {  // from the left of t round to its right
    for (int i = 1; i < 12; ++i) {
      const double a = turn * (1 - i / 6.0) * M_PI / 2;
      centre.push_back(p), dirs.push_back({t.x * std::cos(a) - t.z * std::sin(a), t.z * std::cos(a) + t.x * std::sin(a)});
    }
  };
  for (int i = 0; i < m; ++i) centre.push_back(pts[size_t(i)]), dirs.push_back({-along[size_t(i)].z, along[size_t(i)].x});
  cap(pts.back(), along.back(), 1);
  for (int i = m - 1; i >= 0; --i) centre.push_back(pts[size_t(i)]), dirs.push_back({along[size_t(i)].z, -along[size_t(i)].x});
  cap(pts.front(), {-along.front().x, -along.front().z}, 1);
  std::vector<Ray> out;
  for (size_t i = 0; i < centre.size(); ++i) {
    Ray r;
    r.dir = dirs[i], r.p = {centre[i].x + half * dirs[i].x, centre[i].z + half * dirs[i].z}, r.s = 0;
    if (!out.empty()) {
      const Ray q = out.back();
      const double gap = std::hypot(r.p.x - q.p.x, r.p.z - q.p.z);
      const double angle = std::acos(clamp(r.dir.x * q.dir.x + r.dir.z * q.dir.z, -1, 1));
      const int parts = std::max(1, int(std::ceil(angle * reach)));  // keep fanned rays a metre apart at their far ends
      for (int j = 1; j < parts; ++j) {
        const double f = double(j) / parts;
        Ray e;
        e.dir = {q.dir.x + f * (r.dir.x - q.dir.x), q.dir.z + f * (r.dir.z - q.dir.z)};
        const double l = std::max(1e-9, std::hypot(e.dir.x, e.dir.z));
        e.dir = {e.dir.x / l, e.dir.z / l}, e.p = {q.p.x + f * (r.p.x - q.p.x), q.p.z + f * (r.p.z - q.p.z)}, e.s = q.s + f * gap;
        out.push_back(e);
      }
      r.s = q.s + gap;
    }
    out.push_back(r);
  }
  // On the inside of a bend rays converge: stop well before they cross.
  for (size_t i = 0; i < out.size(); ++i) {
    const Ray &a = out[i >= 4 ? i - 4 : 0], &b = out[std::min(out.size() - 1, i + 4)];
    const Vec2 t{out[i].dir.z, -out[i].dir.x};
    const double near = (b.p.x - a.p.x) * t.x + (b.p.z - a.p.z) * t.z, change = (b.dir.x - a.dir.x) * t.x + (b.dir.z - a.dir.z) * t.z;
    out[i].far = near * change < 0 ? std::min(reach, .85 * std::fabs(near / change)) : reach;
  }
  return out;
}

double side_of(Vec2 a, Vec2 b, Vec2 p) { return (b.x - a.x) * (p.z - a.z) - (b.z - a.z) * (p.x - a.x); }

// Drops points that lie within `tol` of the line between their neighbours.
void straighten(std::vector<Vec2>& p, size_t from, size_t to, double tol, std::vector<Vec2>& out) {
  double worst = tol;
  size_t at = 0;
  for (size_t i = from + 1; i < to; ++i) {
    const double d = segment_distance(p[i], p[from], p[to]);
    if (d > worst) worst = d, at = i;
  }
  if (at) straighten(p, from, at, tol, out), straighten(p, at, to, tol, out);
  else out.push_back(p[to]);
}

}  // namespace

bool within(const std::vector<Vec2>& outline, Vec2 p) {
  bool in = false;
  for (size_t i = 0, j = outline.size() - 1; i < outline.size(); j = i++)
    if ((outline[i].z > p.z) != (outline[j].z > p.z) && (side_of(outline[j], outline[i], p) < 0) == (outline[i].z > outline[j].z)) in = !in;
  return in;
}

Json to_json(const Lot& lot) {
  Json o = Json::object(), p = Json::array();
  auto cents = [](double v) { return std::round(v * 100) / 100; };
  for (const Vec2& v : lot.outline) p.push(Json::list(std::vector<double>{cents(v.x), cents(v.z)}));
  o["road"] = kRoads[lot.cls].id, o["group"] = lot.group, o["use"] = lot.use, o["front"] = cents(lot.f), o["area"] = std::round(lot.area);
  o["x"] = cents(lot.p.x), o["z"] = cents(lot.p.z), o["yaw"] = std::atan2(-lot.n.x, -lot.n.z), o["outline"] = p;
  return o;
}

LotPlan cut_lots(const Ground& g, const std::vector<float>& land, const std::vector<Road>& roads, size_t first, const LotRules& rules, Vec2 centre, Rng& random) {
  const int n = g.ctx->n;
  auto inside = [&](double x, double z) { return x >= 1 && z >= 1 && x <= n - 2 && z <= n - 2; };
  // Land that can belong to a lot. Slopes are those from before the roads
  // were built: their banks are part of the lots.
  enum : uint8_t { kTaken, kGentle, kBanked };
  std::vector<uint8_t> free(size_t(n) * n, kTaken);
  for (int z = 1; z < n - 1; ++z)
    for (int x = 1; x < n - 1; ++x) {
      const size_t k = size_t(z) * n + x;
      if (g.reserved[k] || (!g.inside.empty() && !g.inside[k]) || (g.dep && g.dep->data[k] > .04f)) continue;
      free[k] = land.empty() || std::hypot(land[k + 1] - land[k - 1], land[k + size_t(n)] - land[k - size_t(n)]) / 2 < kSteep ? kGentle : kBanked;
    }
  // Earlier buildings and lots keep theirs.
  auto it = g.ctx->records.find("settlement.lots");
  if (it != g.ctx->records.end())
    for (const Json& o : it->second.items())
      for (const Area& a : fill_polygon(n, read_path(o.get("outline")))) free[size_t(a.k)] = 0;
  it = g.ctx->records.find("settlement.sites");
  if (it != g.ctx->records.end())
    for (const Json& o : it->second.items()) {
      const Site b = site_from(o);
      for (const Area& a : fill_polygon(n, {local_point(b, -b.w / 2 - 1, -b.d / 2 - 1), local_point(b, b.w / 2 + 1, -b.d / 2 - 1), local_point(b, b.w / 2 + 1, b.d / 2 + 1), local_point(b, -b.w / 2 - 1, b.d / 2 + 1)}))
        free[size_t(a.k)] = 0;
    }

  std::vector<Edge> edges;
  std::vector<size_t> order;
  for (size_t i = first; i < roads.size(); ++i)
    if (roads[i].cls != kPath && length(roads[i].path) >= 10) order.push_back(i);
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return roads[a].cls < roads[b].cls; });  // alleys last: they get what no street reaches
  for (size_t i : order) edges.push_back({i, rays_round(roads[i], rules.reach)});

  // owner: the ray that holds a cell, counted over all edges.
  std::vector<int> owner(free.size(), -1);
  std::vector<std::pair<int, double>> holder;  // edge and place along it, by ray
  auto advance = [&](int edge, int id, Ray& r, double d) {
    const double x = r.p.x + d * r.dir.x, z = r.p.z + d * r.dir.z;
    if (d > r.far || !inside(x, z)) return false;
    const size_t k = size_t(g.ctx->index(x, z));
    if (!free[k]) return d < kOwnEdge && g.reserved[k];
    const int o = owner[k];
    if (o >= 0 && o != id && (holder[size_t(o)].first != edge || std::fabs(holder[size_t(o)].second - r.s) > 6)) return false;
    if (free[k] == kGentle) r.gentle = d;
    else if (d - r.gentle > rules.reach) return false;
    if (o < 0 && free[k] == kGentle) owner[k] = id;
    r.deep = d;
    return true;
  };
  int count = 0;
  for (size_t e = 0; e < edges.size(); ++e)
    for (const Ray& r : edges[e].rays) holder.push_back({int(e), r.s}), ++count;
  // Near the road, the more important road takes the corner of a block, but
  // never more than half of what lies between two roads with lots.
  std::vector<uint8_t> back(free.size(), 0);
  for (size_t i = 0; i < roads.size(); ++i)
    if (roads[i].cls == kAlley || roads[i].cls == kPath)
      for (const Area& a : fill_band(n, roads[i].path, roads[i].width / 2)) back[size_t(a.k)] = 1;
  int id = 0;
  for (size_t e = 0; e < edges.size(); ++e)
    for (Ray& r : edges[e].rays) {
      double open = kOwnEdge;
      bool alley = false;
      for (; open < 2 * rules.core; open += kStep) {
        const double x = r.p.x + open * r.dir.x, z = r.p.z + open * r.dir.z;
        if (!inside(x, z)) break;
        const size_t k = size_t(g.ctx->index(x, z));
        if (!g.reserved[k]) continue;
        alley = back[k];
        break;
      }
      const double core = std::min(rules.core, alley ? open : open / 2);
      for (double d = kStep; d <= core && r.live; d += kStep) r.live = advance(int(e), id, r, d);
      ++id;
    }
  // Farther in, the nearest road takes the land.
  for (double d = kStep; d <= rules.reach; d += kStep) {
    id = 0;
    for (size_t e = 0; e < edges.size(); ++e)
      for (Ray& r : edges[e].rays) {
        if (r.live && d > r.deep + .01) r.live = advance(int(e), id, r, d);
        ++id;
      }
  }

  LotPlan plan;
  for (const Edge& edge : edges) {
    const Road& road = roads[edge.road];
    const auto& rays = edge.rays;
    const int m = int(rays.size());
    // One stray cell must not notch a lot.
    std::vector<double> deep(static_cast<size_t>(m));
    for (int i = 0; i < m; ++i) {
      double v[5];
      for (int j = -2; j <= 2; ++j) v[j + 2] = rays[size_t(std::clamp(i + j, 0, m - 1))].gentle;
      std::sort(v, v + 5);
      deep[size_t(i)] = v[2] > 0 ? v[2] + kStep / 2 : 0;  // the edge lies between two steps
    }
    // Stretches deep enough to build on. A short shallow stretch beside one
    // joins the lots at its ends; a long one makes open lots of its own.
    struct Run {
      int a, b, from, to;
      bool open;
    };
    for (int i = 0; i < m;) {
      if (deep[size_t(i)] <= 1) {
        ++i;
        continue;
      }
      int end = i;
      while (end + 1 < m && deep[size_t(end) + 1] > 1) ++end;
      std::vector<Run> runs;
      const double min_depth = std::min(rules.shallow, 9.0);
      for (int a = i; a <= end;) {
        if (deep[size_t(a)] < min_depth) {
          ++a;
          continue;
        }
        int b = a;
        while (b < end && deep[size_t(b) + 1] >= min_depth) ++b;
        if (rays[size_t(b)].s - rays[size_t(a)].s >= std::min(rules.front_min * .6, kNarrow)) runs.push_back({a, b, a, b, false});
        a = b + 1;
      }
      auto gap = [&](int a, int b, Run* before, Run* after) {
        const double len = rays[size_t(b)].s - rays[size_t(a)].s;
        if (len <= rules.front_max * 2.0 && (before || after)) {
          const int mid = !before ? a : !after ? b : (a + b) / 2;
          if (before) before->to = mid;
          if (after) after->from = mid;
          return Run{0, 0, 0, 0, false};
        }
        double area = 0;
        for (int q = a + 1; q <= b; ++q) area += deep[size_t(q)] * (rays[size_t(q)].s - rays[size_t(q) - 1].s);
        return Run{a, b, a, b, len >= 2.0 && area >= 0.8 * len};
      };
      std::vector<Run> spare;
      for (size_t k = 0; k <= runs.size(); ++k) {
        const int a = k ? runs[k - 1].b : i, b = k < runs.size() ? runs[k].a : end;
        if (b <= a) continue;
        const Run g = gap(a, b, k ? &runs[k - 1] : nullptr, k < runs.size() ? &runs[k] : nullptr);
        if (g.open) spare.push_back(g);
      }
      runs.insert(runs.end(), spare.begin(), spare.end());
      i = end + 1;
      for (const Run& run : runs) {
        const double s0 = rays[size_t(run.a)].s, len = rays[size_t(run.b)].s - s0;
        // Frontages at random, then scaled to fill the stretch.
        std::vector<double> fronts;
        std::vector<uint8_t> farms;
        double sum = 0;
        while (true) {
          double f = rules.front_min + (rules.front_max - rules.front_min) * random();
          const Vec2 at = rays[size_t(run.a + int((run.b - run.a) * std::min(1.0, sum / std::max(len, 1.0))))].p;
          const bool farm = random() < rules.farms && std::hypot(at.x - centre.x, at.z - centre.z) > rules.farms_from && sum + 2.4 * f <= len;
          if (farm) f *= 2.4;
          if (!fronts.empty() && sum + f / 2 > len) break;
          if (!fronts.empty() && len / (double(fronts.size()) + 1) < rules.front_min) break;
          fronts.push_back(f), farms.push_back(farm), sum += f;
          if (sum >= len) break;
        }
        double s = s0;
        int from = run.from;
        for (size_t k = 0; k < fronts.size(); ++k) {
          const bool last = k + 1 == fronts.size();
          double s1 = last ? s0 + len : s + std::max(1.0, std::round(fronts[k] * len / sum * 2) / 2);
          s1 = std::min(s1, s0 + len);
          int to = run.to;
          if (!last)
            for (to = from; to < run.b && rays[size_t(to)].s < s1 - .01;) ++to;
          Lot lot;
          lot.cls = road.cls, lot.group = road.group, lot.f = s1 - s, lot.farm = farms[k];
          int mid = run.a;
          while (mid < run.b && rays[size_t(mid)].s < (s + s1) / 2) ++mid;
          const Ray& r = rays[size_t(mid)];
          // The mid-point exactly, so that row houses meet.
          const double back = r.s - (s + s1) / 2;
          lot.n = r.dir, lot.t = {r.dir.z, -r.dir.x};
          lot.p = {r.p.x - back * lot.t.x, r.p.z - back * lot.t.z};
          lot.dist = std::hypot(lot.p.x - centre.x, lot.p.z - centre.z);
          lot.cap = deep[size_t(mid)];
          for (int j = std::max(from, run.a); j <= std::min(to, run.b); ++j)
            if (std::fabs(rays[size_t(j)].s - (s + s1) / 2) < .4 * lot.f) lot.cap = std::min(lot.cap, deep[size_t(j)]);
          lot.buildable = lot.f >= std::clamp(rules.front_min / 2, 5.0, 9.0) && lot.cap >= std::min(rules.shallow, 9.0);
          std::vector<Vec2> front, rear;
          for (int j = from; j <= to; ++j) {
            const Ray& q = rays[size_t(j)];
            front.push_back(q.p), rear.push_back({q.p.x + deep[size_t(j)] * q.dir.x, q.p.z + deep[size_t(j)] * q.dir.z});
          }
          if (front.size() >= 2) {
            std::reverse(rear.begin(), rear.end());
            lot.outline.push_back(front[0]);
            straighten(front, 0, front.size() - 1, .15, lot.outline);
            lot.outline.push_back(rear[0]);
            straighten(rear, 0, rear.size() - 1, .7, lot.outline);
            for (size_t a = 0, b = lot.outline.size() - 1; a < lot.outline.size(); b = a++) lot.area += (lot.outline[b].x * lot.outline[a].z - lot.outline[a].x * lot.outline[b].z) / 2;
            lot.area = std::fabs(lot.area);
            plan.lots.push_back(std::move(lot));
          }
          from = to, s = s1;
        }
      }
    }
  }
  // How much of the land within reach of the roads the lots take.
  std::vector<uint8_t> reach(free.size(), 0);
  for (size_t i : order)
    for (const Area& a : fill_band(n, roads[i].path, roads[i].width / 2 + rules.reach)) reach[size_t(a.k)] = free[size_t(a.k)] == kGentle;
  for (uint8_t v : reach) plan.land += v;
  for (const Lot& lot : plan.lots)
    for (const Area& a : fill_polygon(n, lot.outline)) plan.taken += reach[size_t(a.k)], reach[size_t(a.k)] = 0;
  return plan;
}

}  // namespace tessera::settlement
