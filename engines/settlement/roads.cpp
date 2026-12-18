// Roads: classes, line helpers, routing over the land, road beds and the road mesh.
#include <algorithm>
#include <cmath>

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
  for (const Vec2& v : r.path) p.push(Json::list(std::vector<double>{std::round(v.x * 100) / 100, std::round(v.z * 100) / 100}));
  o["path"] = p;
  return o;
}

Road road_from(const Json& o) {
  Road r;
  r.cls = std::max(0, road_class(o.text("class", "street")));
  r.width = o.num("width", kRoads[r.cls].width), r.group = o.integer("group", 0);
  r.path = read_path(o.get("path"));
  return r;
}

double length(const std::vector<Vec2>& p) {
  double l = 0;
  for (size_t i = 1; i < p.size(); ++i) l += std::hypot(p[i].x - p[i - 1].x, p[i].z - p[i - 1].z);
  return l;
}

// Points every `step` metres along the line, ends included.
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

// Road over the land from a to b, avoiding deep water and steep climbs.
std::vector<Vec2> route(const Context& ctx, Vec2 a, Vec2 b, double slope_cost) {
  const int n = ctx.n;
  std::vector<uint8_t> blocked(size_t(n) * n, 0);
  if (const Channel* d = ctx.find("hydro.depth"))
    for (size_t k = 0; k < blocked.size(); ++k) blocked[k] = d->data[k] > .6f;
  int from = ctx.index(a.x, a.z), to = ctx.index(b.x, b.z);
  blocked[size_t(from)] = blocked[size_t(to)] = 0;
  auto cells = trace_path(grid_search(ctx, blocked, from, to, 3, true, slope_cost), from, to);
  if (cells.size() < 2) return {a, b};
  std::vector<Vec2> p;
  for (int k : cells) p.push_back({double(k % n), double(k / n)});
  p.front() = a, p.back() = b;
  for (int pass = 0; pass < 3; ++pass) {  // smooth the grid steps away
    std::vector<Vec2> q = p;
    for (size_t i = 2; i + 2 < p.size(); ++i) {
      double sx = 0, sz = 0;
      for (int j = -2; j <= 2; ++j) sx += p[i + j].x, sz += p[i + j].z;
      q[i] = {sx / 5, sz / 5};
    }
    p = q;
  }
  return resample(p, 3);
}

// Even out the ground under roads (flat across, smoothed along) and
// blend the shoulders back into the land.
void level_roads(Context& ctx, const std::vector<Road>& roads, size_t from) {
  Channel* hc = ctx.find("terrain.height");
  if (!hc) return;
  const Channel* dc = ctx.find("hydro.depth");
  const int n = ctx.n;
  auto& h = hc->data;
  std::vector<float> core_sum(h.size(), 0), core_n(h.size(), 0), edge_w(h.size(), 0), edge_y(h.size(), 0);
  for (size_t i = from; i < roads.size(); ++i) {
    const Road& r = roads[i];
    if (r.cls == kPath) continue;
    auto pts = resample(r.path, 1);
    std::vector<double> y(pts.size()), s(pts.size());
    for (size_t j = 0; j < pts.size(); ++j) y[j] = ctx.height(pts[j].x, pts[j].z);
    for (int pass = 0; pass < 2; ++pass) {
      for (size_t j = 0; j < y.size(); ++j) {
        double sum = 0;
        int c = 0;
        for (int o = -6; o <= 6; ++o)
          if (int(j) + o >= 0 && size_t(int(j) + o) < y.size()) sum += y[size_t(int(j) + o)], ++c;
        s[j] = sum / c;
      }
      y = s;
    }
    double core = r.width / 2 + .5, edge = core + 2.5;
    for (size_t j = 0; j < pts.size(); ++j) {
      int x0 = std::max(0, int(pts[j].x - edge)), x1 = std::min(n - 1, int(pts[j].x + edge) + 1);
      int z0 = std::max(0, int(pts[j].z - edge)), z1 = std::min(n - 1, int(pts[j].z + edge) + 1);
      for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
          double dd = std::hypot(x - pts[j].x, z - pts[j].z);
          size_t k = size_t(z) * n + x;
          if (dd <= core) core_sum[k] += float(y[j]), core_n[k] += 1;
          else if (dd < edge) {
            float wgt = float((edge - dd) / (edge - core));
            if (wgt > edge_w[k]) edge_w[k] = wgt, edge_y[k] = float(y[j]);
          }
        }
    }
  }
  for (size_t k = 0; k < h.size(); ++k) {
    if (dc && dc->data[k] > .05f) continue;
    if (core_n[k] > 0) h[k] = core_sum[k] / core_n[k];
    else if (edge_w[k] > 0) h[k] += (edge_y[k] - h[k]) * edge_w[k];
  }
  ctx.touch("terrain.height");
}

// ------------------------------------------------------------- roads mesh
Mesh road_mesh(const Context& ctx, const std::vector<Road>& roads) {
  const int n = ctx.n;
  const Channel* dc = ctx.find("hydro.depth");
  // Which road owns each cell, to keep markings out of crossings.
  std::vector<int> owner(size_t(n) * n, -1);
  for (size_t i = 0; i < roads.size(); ++i) {
    if (roads[i].cls == kPath) continue;
    for (const Area& a : fill_band(n, roads[i].path, kRoads[roads[i].cls].carriage / 2 + 1)) {
      int& o = owner[size_t(a.k)];
      o = o == -1 ? int(i) : -2;
    }
  }
  Kit kit;
  auto Y = [&](double x, double z) {
    double h = ctx.height(clamp(x, 0, n - 1), clamp(z, 0, n - 1));
    double d = dc ? dc->data[size_t(ctx.index(clamp(x, 0, n - 1), clamp(z, 0, n - 1)))] : 0;
    return d > .05 ? h + d + .5 : h;  // a plain deck over water
  };
  for (size_t i = 0; i < roads.size(); ++i) {
    const Road& rd = roads[i];
    const RoadClass& rc = kRoads[rd.cls];
    auto pts = resample(rd.path, 2);
    if (pts.size() < 2) continue;
    std::vector<Vec2> nrm(pts.size());
    for (size_t j = 0; j < pts.size(); ++j) {
      const Vec2 &a = pts[j ? j - 1 : 0], &b = pts[std::min(pts.size() - 1, j + 1)];
      double tx = b.x - a.x, tz = b.z - a.z, l = std::max(1e-9, std::hypot(tx, tz));
      nrm[j] = {-tz / l, tx / l};
    }
    double lift = .05 + .012 * (kPath - rd.cls), carriage = std::min(rc.carriage, rd.width);
    auto strip = [&](size_t j, double o0, double o1, double up, uint32_t col) {
      auto P = [&](size_t q, double o) {
        double x = pts[q].x + nrm[q].x * o, z = pts[q].z + nrm[q].z * o;
        return P3{x, Y(x, z) + up, z};
      };
      kit.quad(P(j, o0), P(j, o1), P(j + 1, o1), P(j + 1, o0), col);
    };
    for (size_t j = 0; j + 1 < pts.size(); ++j) {
      strip(j, -carriage / 2, carriage / 2, lift, rc.surface);
      if (rd.width > carriage + .5) {  // pavements behind kerbs
        for (int s : {-1, 1}) {
          double mid = s * (carriage + rd.width) / 4;
          int o = owner[size_t(ctx.index(pts[j].x + nrm[j].x * mid, pts[j].z + nrm[j].z * mid))];
          if (o != -1 && o != int(i)) continue;  // the pavement stops at a crossing
          strip(j, s * carriage / 2, s * rd.width / 2, lift + .15, 0xb8b3a9);
          auto K = [&](size_t q, double up) {
            double x = pts[q].x + nrm[q].x * s * carriage / 2, z = pts[q].z + nrm[q].z * s * carriage / 2;
            return P3{x, Y(x, z) + up, z};
          };
          kit.quad(K(j, lift), K(j + 1, lift), K(j + 1, lift + .15), K(j, lift + .15), 0x9a968e);
        }
      }
      if (!rc.lanes) continue;
      int k0 = ctx.index(pts[j].x, pts[j].z), k1 = ctx.index(pts[j + 1].x, pts[j + 1].z);
      if (owner[size_t(k0)] != int(i) || owner[size_t(k1)] != int(i)) continue;
      double up = lift + .02;
      bool dash = j % 3 == 0;
      if (rc.lanes >= 4) {
        for (int s : {-1, 1}) strip(j, s * .1, s * .25, up, 0xe2b53c);
        if (dash)
          for (int s : {-1, 1}) strip(j, s * carriage / 4 - .07, s * carriage / 4 + .07, up, 0xf2f2f0);
      } else if (dash) strip(j, -.07, .07, up, 0xf2f2f0);
      if (rc.edges)
        for (int s : {-1, 1}) strip(j, s * (carriage / 2 - .35), s * (carriage / 2 - .22), up, 0xf2f2f0);
    }
  }
  Mesh m = kit.b.done("");
  m.double_sided = true;
  return m;
}

}  // namespace tessera::settlement
