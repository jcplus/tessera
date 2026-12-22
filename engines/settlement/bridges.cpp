// Bridges: river crossings detected along roads, their deck profile and geometry.
#include <algorithm>
#include <cmath>

#include "settlement.hpp"

namespace tessera::settlement {

namespace {

struct BridgeSpec {
  const char* material;
  double max_span;
  double pier_step;
  double rail_h;
  double deck_thick;
  uint32_t body_col, pier_col, deck_col;
};

const BridgeSpec kBridgeSpecs[] = {
    {"concrete", 60, 14, 1.05, .65, 0x9b9992, 0x7c7b75, 0x4b4d52},  // arterial
    {"concrete", 56, 12, 1.00, .55, 0x9b9992, 0x7c7b75, 0x4b4d52},  // street
    {"stone", 50, 11, 1.00, .50, 0x8d8578, 0x746d62, 0x625e58},     // road
    {"stone", 42, 10, .95, .45, 0x8f8779, 0x766f63, 0x7a7368},      // lane
    {"concrete", 36, 10, .95, .45, 0x9b9992, 0x7c7b75, 0x8e8c86},   // alley
    {"timber", 35, 7, .90, .35, 0x7c5b3e, 0x5c422c, 0x8a6949},      // track
    {"timber", 30, 6, .90, .28, 0x7c5b3e, 0x5c422c, 0x8e6e4e},      // path
};

const BridgeSpec& spec_of(int cls) {
  int i = std::clamp(cls, 0, int(std::size(kBridgeSpecs)) - 1);
  return kBridgeSpecs[i];
}

void add_quad(MeshBuilder& b, const P3& p0, const P3& p1, const P3& p2, const P3& p3, uint32_t col) {
  double c[3];
  MeshBuilder::rgb(col, 1, c);
  uint32_t i = uint32_t(b.m.positions.size() / 3);
  for (const P3* p : {&p0, &p1, &p2, &p3}) b.vertex((*p)[0], (*p)[1], (*p)[2], c);
  b.m.indices.insert(b.m.indices.end(), {i, i + 1, i + 2, i, i + 2, i + 3});
}

// Oriented box along (tx, tz) and right (rx, rz) centered at (cx, cz), from y0 to y1.
void add_oriented_box(MeshBuilder& b, double cx, double cz, double tx, double tz, double rx, double rz,
                      double half_t, double half_r, double y0, double y1, uint32_t col) {
  if (y1 <= y0 + 1e-4) return;
  auto pt = [&](double st, double sr, double y) -> P3 {
    return {cx + tx * st + rx * sr, y, cz + tz * st + rz * sr};
  };
  P3 b0 = pt(-half_t, -half_r, y0), b1 = pt(half_t, -half_r, y0), b2 = pt(half_t, half_r, y0), b3 = pt(-half_t, half_r, y0);
  P3 t0 = pt(-half_t, -half_r, y1), t1 = pt(half_t, -half_r, y1), t2 = pt(half_t, half_r, y1), t3 = pt(-half_t, half_r, y1);
  add_quad(b, t0, t1, t2, t3, col);
  add_quad(b, b3, b2, b1, b0, col);
  add_quad(b, b0, b1, t1, t0, col);
  add_quad(b, b1, b2, t2, t1, col);
  add_quad(b, b2, b3, t3, t2, col);
  add_quad(b, b3, b0, t0, t3, col);
}

// Extrudes a rectangular beam between two cross-sections a and b.
void add_beam(MeshBuilder& b, const P3& a0, const P3& a1, const P3& b0, const P3& b1, double thick, uint32_t top_col, uint32_t side_col) {
  P3 a0d{a0[0], a0[1] - thick, a0[2]}, a1d{a1[0], a1[1] - thick, a1[2]};
  P3 b0d{b0[0], b0[1] - thick, b0[2]}, b1d{b1[0], b1[1] - thick, b1[2]};
  add_quad(b, a0, a1, b1, b0, top_col);
  add_quad(b, b0d, b1d, a1d, a0d, side_col);
  add_quad(b, a0d, b0d, b0, a0, side_col);
  add_quad(b, a1, b1, b1d, a1d, side_col);
}

}  // namespace

double max_bridge_span(int cls) { return spec_of(cls).max_span; }

std::vector<Bridge> find_bridges(const Context& ctx, const std::vector<Road>& roads) {
  std::vector<Bridge> out;
  if (!ctx.find("hydro.depth") || !ctx.find("terrain.height")) return out;
  for (size_t ri = 0; ri < roads.size(); ++ri) {
    const Road& r = roads[ri];
    const BridgeSpec& sp = spec_of(r.cls);
    auto pts = resample(r.path, 1);
    const size_t m = pts.size();
    if (m < 4) continue;
    std::vector<uint8_t> wet(m, 0);
    for (size_t i = 0; i < m; ++i) wet[i] = ctx.depth(pts[i].x, pts[i].z) > .12;
    // Merge narrow dry sandbars (< 3 m) inside a river crossing.
    for (size_t i = 0; i < m;) {
      if (wet[i]) {
        ++i;
        continue;
      }
      size_t j = i;
      while (j < m && !wet[j]) ++j;
      if (i > 0 && j < m && j - i <= 3)
        for (size_t k = i; k < j; ++k) wet[k] = 1;
      i = j;
    }
    for (size_t i = 0; i < m;) {
      if (!wet[i]) {
        ++i;
        continue;
      }
      size_t j = i;
      while (j < m && wet[j]) ++j;
      const size_t w0 = i, w1 = j - 1;
      i = j;
      if (w0 == 0 || w1 + 1 >= m) continue;  // both ends must land on dry banks
      const size_t wet_len = w1 - w0 + 1;
      if (wet_len < 2 || double(wet_len) > sp.max_span + 6) continue;
      const size_t abut = 2;
      const size_t s0 = w0 > abut ? w0 - abut : 0;
      const size_t s1 = std::min(m - 1, w1 + abut);
      Bridge br;
      br.road = int(ri), br.cls = r.cls, br.width = r.width, br.material = sp.material, br.group = r.group;
      br.path.assign(pts.begin() + long(s0), pts.begin() + long(s1) + 1);
      const size_t bm = br.path.size();
      br.span = length(br.path);
      if (br.span < 3) continue;
      // Water surface elevation across the wet crossing.
      double water_y = -1e18;
      for (size_t k = w0; k <= w1; ++k) {
        double d = ctx.depth(pts[k].x, pts[k].z);
        if (d > .05) water_y = std::max(water_y, ctx.height(pts[k].x, pts[k].z) + d);
      }
      if (water_y < -1e17) continue;
      br.water_y = water_y;
      const double y0 = ctx.height(br.path.front().x, br.path.front().z) + .05;
      const double y1 = ctx.height(br.path.back().x, br.path.back().z) + .05;
      const double min_clear = clamp(.8 + .03 * double(wet_len), .8, 2.2);
      const double arch_rise = clamp(br.span * .025, .15, 1.1);
      const double deck_min_mid = water_y + min_clear + sp.deck_thick;
      const double y_mid = std::max(deck_min_mid, .5 * (y0 + y1) + arch_rise);
      const double camber = std::max(0.0, y_mid - .5 * (y0 + y1));
      br.y.resize(bm);
      double gone = 0;
      for (size_t k = 0; k < bm; ++k) {
        if (k > 0) gone += std::hypot(br.path[k].x - br.path[k - 1].x, br.path[k].z - br.path[k - 1].z);
        double t = br.span > 1e-6 ? gone / br.span : 0;
        br.y[k] = (1 - t) * y0 + t * y1 + 4 * t * (1 - t) * camber;
      }
      // Guarantee deck soffit clears the water over the entire wet span.
      const double floor_y = water_y + sp.deck_thick + .4;
      for (size_t k = w0 - s0; k <= w1 - s0; ++k) br.y[k] = std::max(br.y[k], floor_y);
      // Smooth the profile twice while keeping the abutment ends fixed.
      for (int pass = 0; pass < 2; ++pass) {
        std::vector<double> ny = br.y;
        for (size_t k = 1; k + 1 < bm; ++k) ny[k] = .25 * br.y[k - 1] + .5 * br.y[k] + .25 * br.y[k + 1];
        for (size_t k = w0 - s0; k <= w1 - s0; ++k) ny[k] = std::max(ny[k], floor_y);
        br.y = std::move(ny);
      }
      double min_c = 1e18;
      for (size_t k = w0 - s0; k <= w1 - s0; ++k) min_c = std::min(min_c, br.y[k] - sp.deck_thick - water_y);
      br.clearance = std::max(0.0, min_c);
      br.piers = br.span > sp.pier_step * 1.15 ? std::min(8, int(std::floor(br.span / sp.pier_step))) : 0;
      out.push_back(std::move(br));
    }
  }
  return out;
}

Json to_json(const Bridge& b) {
  auto r2 = [](double v) { return std::round(v * 100) / 100; };
  Json o = Json::object(), p = Json::array();
  o["road"] = b.road, o["class"] = kRoads[b.cls].id, o["width"] = r2(b.width);
  o["span"] = r2(b.span), o["material"] = b.material, o["water_y"] = r2(b.water_y);
  o["clearance"] = r2(b.clearance), o["piers"] = b.piers, o["group"] = b.group;
  for (size_t i = 0; i < b.path.size(); ++i)
    p.push(Json::list(std::vector<double>{r2(b.path[i].x), r2(b.y[i]), r2(b.path[i].z)}));
  o["path"] = p;
  return o;
}

std::vector<Pier> piers_of(const Bridge& br) {
  std::vector<Pier> out;
  const size_t m = br.path.size();
  const double half = br.width / 2;
  double gone = 0;
  size_t idx = 0;
  for (int k = 1; k <= br.piers; ++k) {
    const double target = br.span * double(k) / double(br.piers + 1);
    while (idx + 1 < m && gone < target) ++idx, gone += std::hypot(br.path[idx].x - br.path[idx - 1].x, br.path[idx].z - br.path[idx - 1].z);
    if (idx <= 1 || idx + 2 >= m) continue;
    const Vec2 &p = br.path[idx], &a = br.path[idx - 1], &b = br.path[idx + 1];
    const double dx = b.x - a.x, dz = b.z - a.z, l = std::max(1e-9, std::hypot(dx, dz));
    const Vec2 along{dx / l, dz / l}, across{-dz / l, dx / l};
    if (br.material == "stone") out.push_back({idx, p, along, across, .65, half + .3});
    else {
      const bool timber = br.material == "timber";
      const double off = timber ? std::max(.5, half - .35) : std::max(.6, half * .58), thick = timber ? .18 : .45;
      for (int side : {-1, 1}) out.push_back({idx, {p.x + across.x * off * side, p.z + across.z * off * side}, along, across, thick, thick});
    }
  }
  return out;
}

void present_bridges(const Context& ctx, const std::vector<Bridge>& bridges, Scene& scene) {
  if (bridges.empty()) return;
  MeshBuilder mb;
  for (const Bridge& br : bridges) {
    const size_t m = br.path.size();
    if (m < 2) continue;
    const BridgeSpec& sp = spec_of(br.cls);
    const double half = br.width / 2, thick = sp.deck_thick, rail_h = sp.rail_h;
    const bool stone = br.material == "stone", timber = br.material == "timber";
    const bool walk = br.width > kRoads[br.cls].carriage + 1 && !timber;
    const double carriage_half = walk ? kRoads[br.cls].carriage / 2 : half - (timber ? .12 : .28);

    std::vector<Vec2> tan(m), right(m);
    std::vector<double> dist(m, 0);
    for (size_t i = 0; i < m; ++i) {
      if (i > 0) dist[i] = dist[i - 1] + std::hypot(br.path[i].x - br.path[i - 1].x, br.path[i].z - br.path[i - 1].z);
      const Vec2 &a = br.path[i > 0 ? i - 1 : 0], &b = br.path[std::min(m - 1, i + 1)];
      double dx = b.x - a.x, dz = b.z - a.z, l = std::max(1e-9, std::hypot(dx, dz));
      tan[i] = {dx / l, dz / l}, right[i] = {-dz / l, dx / l};
    }
    auto pt = [&](size_t i, double off, double dy) -> P3 {
      return {br.path[i].x + right[i].x * off, br.y[i] + dy, br.path[i].z + right[i].z * off};
    };

    // Deck slab and optional raised sidewalks.
    for (size_t i = 0; i + 1 < m; ++i) {
      add_beam(mb, pt(i, -half, 0), pt(i, half, 0), pt(i + 1, -half, 0), pt(i + 1, half, 0), thick, sp.deck_col, sp.body_col);
      if (walk)
        for (int sd : {-1, 1}) {
          double a = sd > 0 ? carriage_half : -half + .28, b = sd > 0 ? half - .28 : -carriage_half;
          if (b - a > .25) add_beam(mb, pt(i, a, .14), pt(i, b, .14), pt(i + 1, a, .14), pt(i + 1, b, .14), .14, 0xb8b3a9, 0x9a968e);
        }
    }

    // Parapets or timber railings along both sides.
    for (int sd : {-1, 1}) {
      if (timber) {
        const double edge = sd * (half - .08);
        for (size_t i = 0; i + 1 < m; ++i) {
          add_beam(mb, pt(i, edge - .06, rail_h), pt(i, edge + .06, rail_h), pt(i + 1, edge - .06, rail_h), pt(i + 1, edge + .06, rail_h), .09, sp.body_col, sp.pier_col);
          add_beam(mb, pt(i, edge - .05, rail_h * .5), pt(i, edge + .05, rail_h * .5), pt(i + 1, edge - .05, rail_h * .5), pt(i + 1, edge + .05, rail_h * .5), .07, sp.body_col, sp.pier_col);
        }
        double next_post = 0;
        for (size_t i = 0; i < m; ++i) {
          if (dist[i] + 1e-4 < next_post && i + 1 < m) continue;
          add_oriented_box(mb, br.path[i].x + right[i].x * edge, br.path[i].z + right[i].z * edge,
                           tan[i].x, tan[i].z, right[i].x, right[i].z, .08, .08, br.y[i] - thick, br.y[i] + rail_h + .04, sp.pier_col);
          next_post = dist[i] + 2.0;
        }
      } else {
        const double w_rail = stone ? .32 : .26;
        const double inner = sd > 0 ? half - w_rail : -half, outer = sd > 0 ? half : -half + w_rail;
        const double cap_in = inner - .04, cap_out = outer + .04;
        for (size_t i = 0; i + 1 < m; ++i) {
          add_beam(mb, pt(i, inner, rail_h), pt(i, outer, rail_h), pt(i + 1, inner, rail_h), pt(i + 1, outer, rail_h), rail_h, sp.body_col, sp.body_col);
          add_beam(mb, pt(i, cap_in, rail_h + .08), pt(i, cap_out, rail_h + .08), pt(i + 1, cap_in, rail_h + .08), pt(i + 1, cap_out, rail_h + .08), .08, 0xb0aaa0, sp.pier_col);
        }
      }
    }

    // Abutments solidly anchored into both banks.
    for (size_t end : {size_t(0), m - 1}) {
      double g_min = ctx.height(br.path[end].x, br.path[end].z);
      for (double o : {-half, 0.0, half})
        g_min = std::min(g_min, ctx.height(br.path[end].x + right[end].x * o, br.path[end].z + right[end].z * o));
      add_oriented_box(mb, br.path[end].x, br.path[end].z, tan[end].x, tan[end].z, right[end].x, right[end].z,
                       1.1, half + .35, g_min - 2.0, br.y[end] - .05, sp.pier_col);
    }

    // Intermediate piers descending into the riverbed.
    std::vector<size_t> supports = {0};
    for (const Pier& leg : piers_of(br)) {
      const size_t idx = leg.station;
      const Vec2& p = br.path[idx];
      double bed = ctx.height(p.x, p.z);
      for (double o : {-half * .7, half * .7}) bed = std::min(bed, ctx.height(p.x + right[idx].x * o, p.z + right[idx].z * o));
      const double y_bot = bed - 1.5, y_top = br.y[idx] - thick + .05;
      add_oriented_box(mb, leg.at.x, leg.at.z, tan[idx].x, tan[idx].z, right[idx].x, right[idx].z, leg.half_along, leg.half_across, y_bot, stone || timber ? y_top : y_top - .4, sp.pier_col);
      if (supports.back() == idx) continue;
      supports.push_back(idx);
      // The beam that joins the legs.
      if (timber) add_oriented_box(mb, p.x, p.z, tan[idx].x, tan[idx].z, right[idx].x, right[idx].z, .2, half + .15, y_top - .35, y_top, sp.body_col);
      else if (!stone) add_oriented_box(mb, p.x, p.z, tan[idx].x, tan[idx].z, right[idx].x, right[idx].z, .55, half - .1, y_top - .45, y_top, sp.body_col);
    }
    supports.push_back(m - 1);

    // Stone arch spandrel walls and soffit between consecutive supports.
    if (stone) {
      for (size_t s = 0; s + 1 < supports.size(); ++s) {
        size_t a = supports[s], b = supports[s + 1];
        double bay = dist[b] - dist[a];
        if (bay < 3) continue;
        double drop = clamp(bay * .2, .4, 2.2);
        auto soffit = [&](size_t i) {
          double u = (dist[i] - dist[a]) / bay * 2 - 1;  // -1 .. 1
          double curve = 1 - std::sqrt(std::max(0.0, 1 - .85 * u * u));
          return br.y[i] - thick - drop * curve;
        };
        for (size_t i = a; i < b; ++i) {
          double ya = soffit(i), yb = soffit(i + 1);
          P3 la{br.path[i].x - right[i].x * half, ya, br.path[i].z - right[i].z * half};
          P3 ra{br.path[i].x + right[i].x * half, ya, br.path[i].z + right[i].z * half};
          P3 lb{br.path[i + 1].x - right[i + 1].x * half, yb, br.path[i + 1].z - right[i + 1].z * half};
          P3 rb{br.path[i + 1].x + right[i + 1].x * half, yb, br.path[i + 1].z + right[i + 1].z * half};
          add_quad(mb, lb, rb, ra, la, sp.pier_col);  // arch underside
          add_quad(mb, la, lb, pt(i + 1, -half, -thick), pt(i, -half, -thick), sp.body_col);
          add_quad(mb, pt(i, half, -thick), pt(i + 1, half, -thick), rb, ra, sp.body_col);
        }
      }
    } else {
      // Longitudinal underside girders / stringers.
      for (int sd : {-1, 1}) {
        double off = sd * std::max(.4, half * .62), gh = timber ? .28 : .45, gw = timber ? .14 : .25;
        for (size_t i = 0; i + 1 < m; ++i)
          add_beam(mb, pt(i, off - gw, -thick), pt(i, off + gw, -thick), pt(i + 1, off - gw, -thick), pt(i + 1, off + gw, -thick), gh, sp.pier_col, sp.pier_col);
      }
    }
  }
  Mesh mesh = mb.done("settlement.bridges");
  mesh.double_sided = true;
  mesh.material = {.8f, 0, 0, .28f};
  if (!mesh.indices.empty()) scene.add(std::move(mesh));
}

}  // namespace tessera::settlement
