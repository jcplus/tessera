// Single roads, single buildings, castles and ramparts.
#include <algorithm>
#include <cmath>
#include <map>

#include "rooms.hpp"

namespace tessera::settlement {

// -------------------------------------------------------------- road
Json Settlement::add_road(Context& ctx, const Json& a, std::vector<Site>& sites, std::vector<Road>& roads, int group) {
  const int n = ctx.n;
  int cls = road_class(a.text("class", "street"));
  if (cls < 0) throw Error("unknown road class '" + a.text("class", "") + "'");
  double width = a.num("width", kRoads[cls].width);
  if (width < 1 || width > 40) throw Error("width must be 1..40");
  std::string surface = a.text("surface", kSurfaces[kRoads[cls].surface].id);
  if (surface_index(surface) < 0) throw Error("unknown surface '" + surface + "'");
  double age = a.num("age", Road().age);
  if (!(age >= 0 && age <= 200)) throw Error("age must be 0..200");
  std::vector<Vec2> path;
  auto inside = [&](Vec2 p) { return p.x >= 0 && p.z >= 0 && p.x <= n - 1 && p.z <= n - 1; };
  if (a.has("path")) {
    path = read_path(a.get("path"));
    if (path.size() < 2) throw Error("a road path needs at least two points");
  } else if (a.has("from") && a.has("to")) {
    auto f = read_path(Json::list(std::vector<Json>{a.get("from")})), t = read_path(Json::list(std::vector<Json>{a.get("to")}));
    if (f.empty() || t.empty()) throw Error("from and to are [x,z]");
    if (!inside(f[0]) || !inside(t[0])) throw Error("road ends must lie on the map");
    path = route(ctx, f[0], t[0], cls);
  } else throw Error("road needs path or from and to");
  for (const Vec2& p : path)
    if (!inside(p)) throw Error("road points must lie on the map");
  for (const Site& s : sites)
    for (const Vec2& p : resample(path, 1))
      if (occupies(s, p.x, p.z, width / 2 - .2)) throw Error("the road runs into a building");
  size_t first = roads.size();
  roads.push_back({cls, width, path, group, surface_index(surface), age});
  bool level = a.flag("level", true);
  RoadBedReport bed;
  if (level) bed = level_roads(ctx, roads, first, sites);
  int cut = clear_plants(ctx, {}, roads, first);
  write(ctx, sites, roads);
  Json out = Json::object();
  out["ok"] = true, out["group"] = group, out["road"] = first, out["length"] = length(path), out["plants_cleared"] = cut;
  if (level) out["earthwork"] = to_json(bed);
  return out;
}

// ------------------------------------------------------------- place
Json Settlement::place(Context& ctx, const Json& a, std::vector<Site>& sites, std::vector<Road>& roads, int group) {
  std::string mode = a.text("mode", "single");
  if (mode != "single" && mode != "castle" && mode != "rampart") throw Error("mode must be single, castle or rampart");
  std::string type = a.text("type", mode == "rampart" ? "wall" : "house");
  const Kind* kind = kind_of(type);
  if (!kind && !is_fort(type)) throw Error("unknown building type '" + type + "'");
  std::string style = a.text("style", "temperate");
  if (style_index(style) < 0) throw Error("unknown style '" + style + "'");
  std::string shape = a.text("shape", "rect");
  if (!valid_shape(shape)) throw Error("unknown shape '" + shape + "'");
  int mirror = a.integer("mirror", 0) ? 1 : 0;
  int theme = 0;
  if (a.get("theme").is_string()) {
    std::string t = a.text("theme", "timber");
    theme = t == "stone" ? 1 : t == "whitewash" ? 2 : t == "timber" ? 0 : throw Error("unknown theme '" + t + "'");
  } else theme = std::clamp(a.integer("theme", 0), 0, 2);
  double dw = kind ? kind->w : kFort.at(type)[0], dd = kind ? kind->d : kFort.at(type)[1];
  int df = kind ? kind->floors : int(kFort.at(type)[2]);
  double w = clamp(a.num("w", dw), 2, 80), d = clamp(a.num("d", dd), 1.5, 80);
  int floors = std::clamp(a.integer("floors", df), 1, 40);
  Vec2 at{a.num("x", ctx.n / 2.0), a.num("z", ctx.n / 2.0)};
  bool clear = a.flag("clear", false), strict = a.flag("strict", false);
  const bool rooms = a.flag("rooms", false);
  std::vector<Site> items;
  std::vector<Road> lanes;
  if (mode == "single") {
    Site s;
    s.type = type, s.style = style, s.shape = shape, s.mirror = mirror, s.theme = theme, s.x = at.x, s.z = at.z, s.w = w, s.d = d, s.floors = floors, s.group = group;
    s.yaw = a.num("yaw", 0) * M_PI / 180;
    if (!a.has("yaw") && kind && !roads.empty()) {  // turn the door to the nearest road
      double best = 1e30;
      Vec2 q = at;
      for (const Road& r : roads)
        for (size_t i = 1; i < r.path.size(); ++i) {
          Vec2 p0 = r.path[i - 1], p1 = r.path[i];
          double dx = p1.x - p0.x, dz = p1.z - p0.z, l2 = dx * dx + dz * dz;
          double t = l2 > 0 ? clamp(((at.x - p0.x) * dx + (at.z - p0.z) * dz) / l2, 0, 1) : 0;
          Vec2 c{p0.x + t * dx, p0.z + t * dz};
          double dist = std::hypot(c.x - at.x, c.z - at.z);
          if (dist < best) best = dist, q = c;
        }
      if (best > .1) s.yaw = std::atan2(q.x - at.x, q.z - at.z);
    }
    finish(s);
    items.push_back(s);
  } else if (mode == "rampart") {
    Vec2 to = a.has("to") ? Vec2{a.get("to").num("x", at.x), a.get("to").num("z", at.z)} : at;
    double len = std::min(126.0, std::hypot(to.x - at.x, to.z - at.z));
    if (len < 3) throw Error("a rampart needs a 'to' point at least 3 m away");
    double yaw = std::atan2(at.z - to.z, to.x - at.x);
    int count = int(std::ceil(len / 7));
    Site frame;
    frame.x = at.x, frame.z = at.z, frame.yaw = yaw;
    for (int i = 0; i < count; ++i) {
      Vec2 p = local_point(frame, (i + .5) * len / count, 0);
      Site s;
      s.type = "wall", s.x = p.x, s.z = p.z, s.yaw = yaw, s.w = len / count, s.d = 1.5, s.floors = floors, s.theme = theme, s.group = group;
      items.push_back(s);
    }
  } else
    castle(at, a.num("yaw", 0) * M_PI / 180, clamp(a.num("extent", 16), 6, 64), floors, theme, uint32_t(a.num("seed", 31)),
           a.flag("fortify", true), group, items, lanes);
  if (rooms)
    for (Site& s : items) s.rooms = has_rooms(s);
  if (rooms && std::count_if(sites.begin(), sites.end(), [](const Site& q) { return q.rooms; }) + std::count_if(items.begin(), items.end(), [](const Site& q) { return q.rooms; }) > kMostRooms)
    throw Error("at most " + std::to_string(kMostRooms) + " buildings with rooms");
  // Validate each piece.
  Ground g = ground(ctx, roads);
  std::vector<Site> added;
  std::map<std::string, int> rejects;
  std::vector<Road> paths;
  for (Site& s : items) {
    std::string issue = sites.size() + added.size() >= 2000 ? "limit" : footprint_issue(g, s, is_fort(s.type) ? 1.5 : 2.5);
    if (issue == "road" && mode != "single") issue.clear();  // castle pieces sit on their own lanes
    if (issue.empty())
      for (const Site& q : sites)
        if (overlaps(s, q, .08)) issue = "occupied";
    if (issue.empty())
      for (const Site& q : added)
        if (overlaps(s, q, -.03)) issue = "too_close";
    if (issue.empty() && !clear && on_plants(ctx, s)) issue = "plants";
    if (issue.empty() && mode == "single" && s.has_door && !roads.empty()) {
      double reach = door_reach(s, roads);
      Road path;
      if (reach > .3 && reach < 40) {
        if (door_path(g, s, sites, reach + .7, 1.6, path)) paths.push_back(path);
        else issue = "door_blocked";
      }
    }
    if (!issue.empty()) ++rejects[issue];
    else added.push_back(s);
  }
  int count = int(added.size());
  bool ok = count > 0 && (!strict || added.size() == items.size());
  int cut = 0;
  if (ok) {
    size_t first = roads.size();
    roads.insert(roads.end(), lanes.begin(), lanes.end());
    roads.insert(roads.end(), paths.begin(), paths.end());
    bool level = a.flag("level", true);
    if (level) {
      std::vector<Site> all_sites = sites;
      all_sites.insert(all_sites.end(), added.begin(), added.end());
      auto keep = bed_mask(ctx.n, {roads.begin(), roads.begin() + long(first)});
      for (const Site& s : added)
        if (!is_fort(s.type)) level_site(ctx, s, keep, all_sites, mode == "single" && !paths.empty() ? door_reach(s, {roads.begin(), roads.begin() + long(first)}) : 1e9);
    }
    cut = clear_plants(ctx, added, roads, first);
    sites.insert(sites.end(), added.begin(), added.end());
    if (level) level_roads(ctx, roads, first, sites);
    write(ctx, sites, roads);
  } else ctx.notes.push_back("nothing placed; level the ground, move away from water, roads and plants, or pass clear:true");
  Json r = Json::object();
  r["ok"] = ok;
  r["group"] = ok ? group : 0;
  r["buildings"] = ok ? count : 0;
  r["paths"] = ok ? paths.size() : 0;
  r["plants_cleared"] = cut;
  for (auto& [k, v] : rejects) r["rejected"][k] = v;
  return r;
}

void Settlement::castle(Vec2 at, double yaw, double extent, int floors, int theme, uint32_t seed, bool fortify, int group,
                   std::vector<Site>& out, std::vector<Road>& lanes) {
  const double pi = M_PI, r = extent - 2;
  Rng random(seed);
  Site frame;
  frame.x = at.x, frame.z = at.z, frame.yaw = yaw;
  const char* styles[] = {"alpine", "temperate", "mediterranean"};
  auto put = [&](const std::string& type, double u, double v, double turn, double w, double d, int fl) {
    Vec2 p = local_point(frame, u, v);
    Site s;
    s.type = type, s.style = styles[theme], s.theme = theme, s.x = p.x, s.z = p.z, s.yaw = yaw + turn;
    s.w = w, s.d = d, s.floors = fl, s.group = group;
    finish(s);
    out.push_back(s);
  };
  auto fort = [&](const std::string& type, double u, double v, double turn = 0) {
    auto s = kFort.at(type);
    put(type, u, v, turn, s[0], s[1], int(s[2]));
  };
  auto lane = [&](double u0, double v0, double u1, double v1, double width) {
    lanes.push_back({kLane, width, {local_point(frame, u0, v0), local_point(frame, u1, v1)}, group});
  };
  int mirror = seed % 2 ? 1 : -1, courtyard = int(seed % 3);
  put("keep", 0, -r * (.29 + courtyard * .055), 0, std::min(12.0, r * .86), std::min(10.0, r * .68), floors);
  lane(0, r * .1, 0, r, 3.6);
  lane(-r * .64, r * .32, r * .64, r * .32, 3.2);
  for (int side : {-1, 1}) {
    // Halls along the walls face the courtyard.
    if (r >= 12) {
      bool inn = side * mirror < 0;
      put(inn ? "inn" : "chapel", side * (r - 5), -r * (.12 + courtyard * .13), -side * pi / 2, inn ? 8 : 6, inn ? 6 : 9, inn ? 2 : 1);
    }
    if (r >= 15) put(random() > .5 ? "shop" : "house", side * (r - 4.5), r * .55, -side * pi / 2, 7, 6, 2);
    if (fortify) {
      for (double z : {-r, r}) fort("tower", side * r, z);
      put("wall", side * r, 0, pi / 2, 2 * r - 4, 1.5, 1);
      put("wall", side * (r / 2 + .75), r, 0, r - 5.5, 1.5, 1);
    }
  }
  if (fortify) {
    put("wall", 0, -r, 0, 2 * r - 4, 1.5, 1);
    fort("gate", 0, r);
  }
}

}  // namespace tessera::settlement
