// develop: roads, the land between them cut into lots, a building on each.
#include <algorithm>
#include <cmath>
#include <map>

#include "settlement.hpp"

namespace tessera::settlement {

// ----------------------------------------------------------------- layout
// How a place of each density is laid out.
struct Profile {
  const char* id;
  bool grid;
  double block_u, block_v;
  int arterial_every;
  bool alleys;
  double set_min, set_max, depth_min, depth_max, tol, pad;
  LotRules lots;  // farms_from: share of the radius
};

const Profile kProfiles[] = {{"rural", false, 0, 0, 0, false, 12, 20, 0, 0, 4.5, 1.5, {70, 120, 14, 40, 60, 0, 0}},
                             {"village", false, 0, 0, 0, false, 3, 6, 0, 0, 4, .8, {13, 19, 12, 22, 40, .12, .6}},
                             {"town", true, 52, 40, 3, false, 0, 1.2, 9, 13, 2.5, .6, {7, 11, 8, 14, 30, 0, 0}},
                             {"city", true, 76, 56, 2, true, 0, 0, 14, 22, 2.5, .3, {16, 30, 11, 22, 40, 0, 0}}};

Json Settlement::develop(Context& ctx, const Json& a, std::vector<Site>& sites, std::vector<Road>& roads, int group) {
  const int n = ctx.n;
  const double pi = M_PI;
  // Area.
  Ground g = ground(ctx, roads);
  Vec2 c{(n - 1) / 2.0, (n - 1) / 2.0};
  double R = (n - 1) / 2.0;
  g.inside.assign(size_t(n) * n, 0);
  int cells = 0;
  if (a.has("circle") || a.has("path")) {
    double sx = 0, sz = 0;
    auto area = read_area(n, a, 10);
    for (const Area& ar : area) g.inside[size_t(ar.k)] = 1, sx += ar.x, sz += ar.z, ++cells;
    if (cells) c = {sx / cells, sz / cells};
    R = 0;
    for (const Area& ar : area) R = std::max(R, std::hypot(ar.x - c.x, ar.z - c.z));
  } else
    for (int z = 2; z < n - 2; ++z)
      for (int x = 2; x < n - 2; ++x) g.inside[size_t(z) * n + x] = 1, ++cells;
  if (cells < 400) throw Error("develop needs an area of at least 400 m2");
  // Density and style from the planet unless given.
  std::string climate = "temperate", population = "village";
  double elevation = 0;
  auto ps = ctx.records.find("planet.state");
  if (ps != ctx.records.end() && ps->second.is_object()) {
    climate = ps->second.text("climate", climate), elevation = ps->second.num("elevation", 0);
    if (ps->second.has("population")) population = ps->second.get("population").text("class", population);
  }
  std::string density = a.text("density", "auto"), style = a.text("style", "auto");
  if (density == "auto") density = population;
  const Profile* prof = nullptr;
  for (const Profile& p : kProfiles)
    if (density == p.id) prof = &p;
  if (!prof) throw Error("density must be auto, rural, village, town or city");
  if (style == "auto") {
    double mean = 0;
    if (g.h)
      for (float v : g.h->data) mean += v;
    style = climate_style(climate, elevation + (g.h ? mean / g.h->data.size() : 0));
  }
  int si = style_index(style);
  if (si < 0 || si > 5) throw Error("style must be auto, alpine, nordic, temperate, mediterranean, desert or tropical");
  double age = a.num("age", Road().age);
  if (!(age >= 0 && age <= 200)) throw Error("age must be 0..200");
  uint32_t seed = uint32_t(a.num("seed", ctx.seed * 7 + 11));
  Rng r(seed);
  auto rr = [&](double lo, double hi) { return lo + (hi - lo) * r(); };
  bool level = a.flag("level", true), clear = a.flag("clear", true);
  const size_t first_road = roads.size();
  auto dry = [&](Vec2 p) {
    if (p.x < 1 || p.z < 1 || p.x > n - 2 || p.z > n - 2) return false;
    int k = ctx.index(p.x, p.z);
    if (!g.inside[size_t(k)] || (g.dep && g.dep->data[size_t(k)] > .3f)) return false;
    if (!g.h || !prof->grid) return true;  // routed roads already pick their way
    double gx = ctx.height(p.x + 1, p.z) - ctx.height(p.x - 1, p.z), gz = ctx.height(p.x, p.z + 1) - ctx.height(p.x, p.z - 1);
    return std::hypot(gx, gz) / 2 < .3;
  };
  // Keep only the runs of a line that lie on usable land.
  auto add_runs = [&](const std::vector<Vec2>& line, int cls) {
    std::vector<Vec2> run;
    auto flush = [&] {
      if (run.size() >= 2 && length(run) >= 12) {
        roads.push_back({cls, kRoads[cls].width, run, group});
      }
      run.clear();
    };
    for (const Vec2& p : resample(line, 2)) {
      if (dry(p)) run.push_back(p);
      else flush();
    }
    flush();
  };
  if (prof->grid) {
    double th = a.has("angle") ? a.num("angle", 0) * pi / 180 : r() * pi / 2;
    Vec2 U{std::cos(th), std::sin(th)}, V{-std::sin(th), std::cos(th)};
    double E = R * 1.5;
    auto line = [&](double off, bool along_u) {
      std::vector<Vec2> pts;
      for (double t = -E; t <= E; t += 2) {
        Vec2 d = along_u ? U : V, o = along_u ? V : U;
        pts.push_back({c.x + d.x * t + o.x * off, c.z + d.z * t + o.z * off});
      }
      return pts;
    };
    for (int j = -int(E / prof->block_v) - 1; j <= int(E / prof->block_v) + 1; ++j) {
      int cls = j % prof->arterial_every == 0 ? kArterial : kStreet;
      add_runs(line(j * prof->block_v, true), cls);
      if (prof->alleys) add_runs(line((j + .5) * prof->block_v, true), kAlley);
    }
    for (int i = -int(E / prof->block_u) - 1; i <= int(E / prof->block_u) + 1; ++i) {
      int cls = i % prof->arterial_every == 0 ? kArterial : kStreet;
      add_runs(line(i * prof->block_u, false), cls);
    }
  } else {
    // A main road across the place, then side roads off it.
    // It runs through the gentlest ground of the area, the way that climbs least.
    if (g.h) {
      double best = 1e30;
      Vec2 spot = c;
      for (double z = 24; z < n - 24; z += 6)
        for (double x = 24; x < n - 24; x += 6) {
          if (std::hypot(x - c.x, z - c.z) > R * .6 || !g.inside[size_t(ctx.index(x, z))]) continue;
          double steep = 0;
          for (int j = -20; j <= 20; j += 5)
            for (int i = -20; i <= 20; i += 5)
              steep += std::hypot(ctx.height(x + i + 2, z + j) - ctx.height(x + i - 2, z + j), ctx.height(x + i, z + j + 2) - ctx.height(x + i, z + j - 2)) / 4;
          steep = steep / 81 + .2 * std::hypot(x - c.x, z - c.z) / R + (g.dep && g.dep->data[size_t(ctx.index(x, z))] > .1f ? 1 : 0);
          if (steep < best) best = steep, spot = {x, z};
        }
      c = spot;
    }
    double phi = a.has("angle") ? a.num("angle", 0) * pi / 180 : r() * pi;
    if (g.h && !a.has("angle")) {
      double best = 1e30, from = phi;
      for (int i = 0; i < 12; ++i) {
        double th = from + i * pi / 12, climb = 0;
        for (double t = -60; t <= 60; t += 6) climb += std::fabs(ctx.height(c.x + std::cos(th) * t, c.z + std::sin(th) * t) - ctx.height(c.x, c.z));
        if (climb < best - .5) best = climb, phi = th;
      }
    }
    Vec2 dir{std::cos(phi), std::sin(phi)};
    auto edge = [&](double sgn) {
      double t = 1e9;
      for (int ax = 0; ax < 2; ++ax) {
        double dv = (ax ? dir.z : dir.x) * sgn, cv = ax ? c.z : c.x;
        if (std::fabs(dv) > 1e-9) t = std::min(t, ((dv > 0 ? n - 2.0 : 1.0) - cv) / dv);
      }
      return Vec2{c.x + dir.x * sgn * t, c.z + dir.z * sgn * t};
    };
    int main_cls = kCountry;
    add_runs(route(ctx, edge(-1), edge(1), main_cls), main_cls);
    size_t mains_end = roads.size();
    double main_len = 0;
    for (size_t i = first_road; i < mains_end; ++i) main_len += length(roads[i].path);
    int sides = prof->id == std::string("village") ? std::max(2, int(main_len / 30)) : 2 + int(r() * 2);
    std::vector<double> used;
    for (int s = 0, tries = 0; s < sides && tries < 40 && mains_end > first_road; ++tries) {
      const Road& m = roads[first_road + size_t(r() * (mains_end - first_road)) % (mains_end - first_road)];
      auto pts = resample(m.path, 1);
      if (pts.size() < 30) continue;
      size_t at = 10 + size_t(r() * (pts.size() - 20));
      Vec2 p = pts[at], q = pts[std::min(pts.size() - 1, at + 3)], o = pts[at > 3 ? at - 3 : 0];
      double tx = q.x - o.x, tz = q.z - o.z, tl = std::hypot(tx, tz);
      if (tl < 1e-6) continue;
      bool close = false;
      bool village = prof->id == std::string("village");
      for (size_t k = 0; k < used.size(); k += 2) close |= std::hypot(p.x - used[k], p.z - used[k + 1]) < (village ? 24 : 40);
      if (close) continue;
      double first = r() < .5 ? -1 : 1;
      bool made = false;
      for (double side : {first, -first}) {  // villages often cross the main road
        if (side != first && (!village || r() < .4)) break;
        double len = std::min(R, village ? rr(35, 70) : rr(60, 110));
        Vec2 tgt{p.x - tz / tl * side * len, p.z + tx / tl * side * len};
        tgt.x = clamp(tgt.x, 6, n - 7), tgt.z = clamp(tgt.z, 6, n - 7);
        if (std::hypot(tgt.x - p.x, tgt.z - p.z) < 20) continue;
        size_t before = roads.size();
        int cls = village ? kLane : kTrack;
        auto taken = bed_mask(n, roads);
        auto way = route(ctx, p, tgt, cls, &taken);
        if (length(way) > 1.8 * std::hypot(tgt.x - p.x, tgt.z - p.z)) continue;  // too steep a hillside to be worth a road
        bool tangled = false;  // a bend too close to another leg to fit both beds
        for (size_t i = 0; i < way.size(); ++i)
          for (size_t j = i + 2 + size_t(kRoads[cls].width); j < way.size(); ++j) tangled |= std::hypot(way[i].x - way[j].x, way[i].z - way[j].z) < kRoads[cls].width * 1.6 + 2;
        if (tangled) continue;
        add_runs(way, cls);
        made |= roads.size() > before;
      }
      if (made) used.push_back(p.x), used.push_back(p.z), ++s;
    }
  }
  if (roads.size() == first_road) throw Error("no room for roads here: the area is under water, too steep or too small");
  RoadBedReport beds;
  const std::vector<float> land = g.h ? g.h->data : std::vector<float>();
  if (level) beds = level_roads(ctx, roads, first_road, sites);
  for (size_t i = first_road; i < roads.size(); ++i) reserve(g, roads[i], 0);
  LotRules rules = prof->lots;
  rules.farms_from *= R;
  LotPlan plan = cut_lots(g, land, roads, first_road, rules, c, r);
  std::vector<Lot>& lots = plan.lots;
  std::stable_sort(lots.begin(), lots.end(), [](const Lot& x, const Lot& y) { return x.dist < y.dist; });
  // Buildings.
  std::string town_style = style;
  std::vector<std::string> specials;
  if (density == "village") specials = {"chapel", "inn", "shop"};
  if (density == "town") specials = {"chapel", "inn"};
  std::vector<Site> added;
  std::map<std::string, int> rejects;
  // Later tries move the building about its lot and make it smaller.
  auto make = [&](const std::string& type, const Lot& lot, int attempt, Site& s) -> bool {
    const Kind& k = *kind_of(type);
    double w = k.w, d = k.d, set = std::max(.8, rr(prof->set_min, prof->set_max)) + (attempt ? rr(0, attempt) : 0);
    int fl = k.floors;
    bool grid = prof->grid;
    if (!grid && attempt > 2) set = rr(3, 6);  // closer to the road where the land behind is poor
    double room = grid ? lot.f : lot.f - 3;
    if (type == "house") w = rr(7.5, 10.5), d = rr(7, 9), fl = r() < .6 ? 2 : 1;
    else if (type == "farmhouse") w = rr(11, 14), d = rr(8.5, 10), fl = 2;
    else if (type == "terrace") w = lot.f, d = rr(prof->depth_min, prof->depth_max), fl = 2 + int(r() * 3);
    else if (type == "shop") w = grid ? lot.f : 9, d = grid ? rr(prof->depth_min, prof->depth_max) : 10, fl = 2 + int(r() * 2);
    else if (type == "inn") w = grid ? lot.f : 12, d = grid ? rr(prof->depth_min, prof->depth_max) : 10, fl = 3;
    else if (type == "chapel") w = 9.5, d = 16, fl = 1;
    else if (type == "apartment") w = lot.f - .4, d = rr(14, 20), fl = 5 + int(r() * 6);
    else if (type == "office") {
      w = lot.f - .4, d = rr(16, 22);
      double base = 30 - 22 * std::min(1.0, lot.dist / (.45 * R));
      fl = std::clamp(int(base * rr(.7, 1.3)), 6, 32);
    }
    const double small = 1 - .08 * attempt;
    if (attempt && type != "chapel") w *= grid ? 1 - .05 * attempt : small, d *= small;
    w = std::min(w, room), d = std::min(d, lot.cap - set - .5);
    w = std::floor(w * 2) / 2, d = std::floor(d * 2) / 2;
    if (w < 5 || d < 5) return false;
    fl = std::min(fl, int(1.8 * std::min(w, d)));  // no needles
    s = Site();
    s.type = type, s.w = w, s.d = d, s.floors = fl, s.group = group;
    if (density == "city" && (type == "office" || type == "apartment"))
      s.style = type == "office" ? (r() < .6 ? "glass" : "concrete")
                                 : (style == "temperate" || style == "nordic" || style == "alpine") && r() < .7 ? "brick" : "concrete";
    else s.style = town_style;
    const double out = set + d / 2, along = attempt ? (room - w) / 2 * rr(-1, 1) : 0;
    s.x = lot.p.x + lot.n.x * out + lot.t.x * along, s.z = lot.p.z + lot.n.z * out + lot.t.z * along;
    s.yaw = std::atan2(-lot.n.x, -lot.n.z);
    finish(s);
    return true;
  };
  auto pad_for = [&](const Site& s, const Site& q) {
    bool row = kind_of(s.type) && kind_of(q.type) && kind_of(s.type)->party && kind_of(q.type)->party;
    return row ? -.05 : prof->pad;
  };
  std::vector<Road> paths;
  std::string issue;
  auto try_site = [&](Site& s, const Lot& lot, double path_width) -> bool {
    issue = footprint_issue(g, s, prof->tol);
    for (int i = 0; i < 24 && issue.empty(); ++i) {  // a hand's breadth inside its own lot
      const double a = (i % 6) / 3.0 - 1, u = s.w / 2 - .4, v = s.d / 2 - .4;
      const Vec2 e = i < 6 ? Vec2{a * u, -v} : i < 12 ? Vec2{-a * u, v} : i < 18 ? Vec2{u, a * v} : Vec2{-u, -a * v};
      if (!within(lot.outline, local_point(s, e.x, e.z))) issue = "lot_shape";
    }
    if (issue.empty()) {
      for (const Site& q : sites)
        if (overlaps(s, q, pad_for(s, q))) issue = "occupied";
      for (const Site& q : added)
        if (issue.empty() && overlaps(s, q, pad_for(s, q))) issue = "occupied";
    }
    if (issue.empty() && !clear && on_plants(ctx, s)) issue = "plants";
    Road path;
    double reach = 0;
    if (issue.empty()) {
      std::vector<Road> all(roads.begin(), roads.end());
      reach = door_reach(s, all);
      if (reach > 30) issue = "no_road";
      else if (reach > .3) {
        std::vector<Site> others = sites;
        others.insert(others.end(), added.begin(), added.end());
        if (!door_path(g, s, others, reach + .7, path_width, path)) issue = "door_blocked";
      }
    }
    if (!issue.empty()) return false;
    added.push_back(s);
    if (reach > .3) {
      reserve(g, path, .2);
      paths.push_back(path);
    }
    return true;
  };
  auto settle = [&](const std::string& type, Lot& lot, double path_width, Site& s) {
    // On a slope only a small building may fit.
    for (int attempt = 0; attempt < 6 || (attempt < 10 && issue == "too_steep"); ++attempt) {
      if (!make(type, lot, attempt, s)) issue = "small_lot";
      else if (try_site(s, lot, path_width)) {
        lot.use = type;
        return true;
      }
    }
    return false;
  };
  for (Lot& lot : lots) {
    if (sites.size() + added.size() >= 2000) {
      ++rejects["limit"];
      break;
    }
    if (!lot.buildable) continue;
    Site s;
    const bool main = lot.cls == (prof->grid ? kArterial : kCountry);
    if (!specials.empty() && lot.dist < .45 * R && (main || prof->grid) && settle(specials.front(), lot, 1.6, s)) {
      specials.erase(specials.begin());
      continue;
    }
    std::string type;
    if (density == "rural") type = r() < .8 ? "farmhouse" : "house";
    else if (density == "village") type = lot.farm ? "farmhouse" : "house";
    else if (density == "town") type = main && r() < .7 ? "shop" : "terrace";
    else type = lot.dist < .45 * R ? (r() < .85 ? "office" : "apartment") : (r() < .8 ? "apartment" : "office");
    bool farm = type == "farmhouse";
    if (!settle(type, lot, farm ? 3 : 1.6, s)) {
      ++rejects[issue];
      continue;
    }
    if (farm) {  // a barn beside the farmhouse, its doors to the road as well
      const Site home = s;
      for (int i = 0; i < 6; ++i) {
        const int dir = i % 2 ? -1 : 1;
        Site barn;
        barn.type = "barn", barn.style = s.style, barn.group = group, barn.floors = 1;
        barn.w = std::round(rr(12, 16) * 2) / 2, barn.d = std::round(rr(9, 11) * 2) / 2;
        double along = home.w / 2 + 5 + barn.w / 2, back = rr(1, 5) + (barn.d - home.d) / 2;
        barn.x = home.x + lot.t.x * dir * along + lot.n.x * back, barn.z = home.z + lot.t.z * dir * along + lot.n.z * back;
        barn.yaw = home.yaw;
        finish(barn);
        if (try_site(barn, lot, 3)) break;
      }
    }
  }
  // Every door must reach a road or a path.
  std::vector<Road> all = roads;
  all.insert(all.end(), paths.begin(), paths.end());
  int unconnected = 0;
  for (const Site& s : added)
    if (door_reach(s, all) > .6) ++unconnected;
  if (level) {
    auto keep = bed_mask(n, roads);
    std::vector<Site> all_sites = sites;
    all_sites.insert(all_sites.end(), added.begin(), added.end());
    for (const Site& s : added) level_site(ctx, s, keep, all_sites, door_reach(s, roads));
  }
  const size_t first_path = roads.size();
  roads.insert(roads.end(), paths.begin(), paths.end());
  int cut = clear_plants(ctx, added, roads, first_road);
  sites.insert(sites.end(), added.begin(), added.end());
  if (level) level_roads(ctx, roads, first_path, sites);
  for (size_t i = first_road; i < roads.size(); ++i) roads[i].age = age;
  Json& book = ctx.record("settlement.lots");
  if (!book.is_array()) book = Json::array();
  for (const Lot& lot : lots) book.push(to_json(lot));
  ctx.touch("settlement.lots");
  write(ctx, sites, roads);
  Json out = Json::object();
  out["ok"] = !added.empty();
  out["group"] = group, out["density"] = density, out["style"] = style;
  out["buildings"] = added.size(), out["roads"] = roads.size() - first_road - paths.size(), out["paths"] = paths.size();
  double total = 0;
  for (size_t i = first_road; i < roads.size(); ++i) total += length(roads[i].path);
  out["road_length"] = std::round(total);
  if (level) out["earthwork"] = to_json(beds);
  std::map<std::string, int> types;
  int tallest = 0;
  for (const Site& s : added) ++types[s.type], tallest = std::max(tallest, s.floors);
  for (auto& [k, v] : types) out["types"][k] = v;
  Json& share = out["lots"];
  share["count"] = lots.size();
  share["built"] = std::count_if(lots.begin(), lots.end(), [](const Lot& l) { return l.use != "open"; });
  share["land"] = plan.land, share["coverage"] = plan.land > 0 ? std::round(plan.taken / plan.land * 1000) / 1000 : 0;
  out["tallest"] = tallest, out["unconnected"] = unconnected, out["plants_cleared"] = cut;
  for (auto& [k, v] : rejects) out["rejected"][k] = v;
  return out;
}

}  // namespace tessera::settlement
