// Settlement engine: ops, records and presentation.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <tuple>

#include "settlement.hpp"

namespace tessera::settlement {

Json Settlement::describe() const {
  Json d = Json::object();
  d["name"] = "settlement";
  d["version"] = kVersion;
  d["summary"] = "Roads and buildings: whole places laid out by the planet's population and climate, single buildings, castles.";
  d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "terrain.cover", "hydro.depth", "flora.instances", "stone.instances", "planet.state", "weather.wet (display only)", "weather.state (display only)"});
  d["writes"] = Json::list(std::vector<std::string>{"settlement.sites", "settlement.roads", "settlement.lots", "settlement.edge", "settlement.spill", "settlement.roof", "settlement.flues", "terrain.height (level roads and platforms)", "flora.instances", "stone.instances"});
#ifdef TESSERA_MESH_COLLISION
  d["reads"].push("physics.bodies");
  d["writes"].push("settlement.colliders");
#endif
  d["presents"] = true;
#ifdef TESSERA_WITH_MANIFOLD
  d["walls"] = "manifold";
#else
  d["walls"] = "builtin";
#endif
  std::vector<std::string> types, styles, classes;
  for (const Kind& k : kKinds) types.push_back(k.id);
  for (const auto& f : kFort) types.push_back(f.first);
  for (const Style& s : kStyles) styles.push_back(s.id);
  for (const RoadClass& r : kRoads) classes.push_back(r.id);
  d["types"] = Json::list(types);
  d["styles"] = Json::list(styles);
  d["road_classes"] = Json::list(classes);
  d["densities"] = Json::list(std::vector<std::string>{"rural", "village", "town", "city"});
  Json& o = d["ops"];
  o["reset"] = op_spec("Remove all buildings and roads.", Json());
  o["develop"] = op_spec("Lay out a place: roads, the land between them cut into lots that all front a road, then a building on each lot that can take one. settlement.lots lists the lots; lots.coverage is the share of the land within reach of the roads that they take.", Json::parse(R"J({
    "density":"auto (planet.state population) | rural | village | town | city",
    "style":"auto (planet climate) | alpine | nordic | temperate | mediterranean | desert | tropical",
    "circle":"{x,z,r} area, default the whole map","path":"or a closed area [[x,z],...]",
    "angle":"street grid direction in degrees (town, city)","seed":"int","clear":"remove plants in the way, default true",
    "level":"level road beds and building platforms, default true",
    "age":"years since the roads were built or repaired, 0..200, default 8"})J"));
  o["road"] = op_spec("Add one road.", Json::parse(R"J({"class":"arterial|street|road|lane|alley|track|path, default street",
    "path":"[[x,z],...]","from":"or [x,z], routed over the land","to":"[x,z]","width":"metres, default by class",
    "level":"default true","surface":"asphalt|concrete|stone|gravel|earth|mud, default by class",
    "age":"years since it was built or repaired, 0..200, default 8"})J"));
  o["wear"] = op_spec("Let roads age or repair them: they crack, fray and shed more with the years, loose surfaces soonest.", Json::parse(R"J({
    "years":"years to add, -200..200","age":"or the age to set, 0..200; 0 is as new","group":"group id, default every road"})J"));
  o["place"] = op_spec("Place one building, a castle or a rampart.", Json::parse(R"J({
    "mode":"single|castle|rampart","x":"centre or start","z":"centre or start","to":"{x,z} end of a rampart",
    "type":"building type","style":"building style","w":"width","d":"depth","floors":"1..40",
    "yaw":"degrees; without it a single building turns its door to the nearest road","theme":"castle colours 0..2",
    "extent":"castle radius, default 16","seed":"castle variant","clear":"remove plants in the footprint",
    "fortify":"castle walls, default true","strict":"reject if any piece fails"})J"));
  o["solid"] = op_spec("Manifold: export one watertight building or a local terrain boolean, without editing the map.", Json::parse(R"J({
    "index":"zero-based settlement.sites index, default 0","operation":"building (default), union, intersection, above (building minus terrain), cut (terrain minus building)",
    "margin":"local terrain patch margin in metres, 0..64, default 2","format":"mesh (indexed positions and triangles), obj or glb (base64)"})J"));
  o["remove"] = op_spec("Remove a group of buildings and roads.", Json::parse(R"({"group":"group id"})"));
  o["stats"] = op_spec("Counts per type, roads per class.", Json());
  return d;
}

Json Settlement::call(Context& ctx, const std::string& op, const Json& a) {
  if (op == "solid") {
#ifdef TESSERA_WITH_MANIFOLD
    auto it   = ctx.records.find("settlement.sites");
    int index = a.integer("index",0);
    if (it == ctx.records.end() || index < 0 || size_t(index) >= it->second.size())
      throw Error("invalid building index");
    return solid_mesh(ctx,site_from(it->second[index]),a);
#else
    throw Error("solid export requires a Manifold build");
#endif
  }
  ctx.ensure_size();
  auto sites = read_sites(ctx);
  auto roads = read_roads(ctx);
  // Keeps the lots that pass; every lot goes with its group.
  auto keep_lots = [&](auto pass) {
    auto it = ctx.records.find("settlement.lots");
    if (it == ctx.records.end()) return;
    Json kept = Json::array();
    for (const Json& lot : it->second.items())
      if (pass(lot)) kept.push(lot);
    it->second = std::move(kept), ctx.touch("settlement.lots");
  };
  if (op == "reset") {
    keep_lots([](const Json&) { return false; });
    write(ctx, {}, {});
    return stats(ctx);
  }
  if (op == "stats") return stats(ctx);
  if (op == "wear") {
    if (a.has("years") == a.has("age")) throw Error("wear needs either years or age");
    double years = a.num("years", 0), age = a.num("age", 0);
    if (!(std::fabs(years) <= 200) || !(age >= 0 && age <= 200)) throw Error("years must be -200..200 and age 0..200");
    int changed = 0;
    for (Road& r : roads) {
      if (a.has("group") && r.group != a.integer("group", 0)) continue;
      r.age = a.has("age") ? age : clamp(r.age + years, 0, 200), ++changed;
    }
    write(ctx, sites, roads);
    Json out = Json::object();
    out["roads"] = changed;
    for (const Road& r : roads) {
      Json& w = out["wear"][surface_of(r).id];
      w = std::max(w.is_null() ? 0.0 : w.number(), std::round(wear_of(r) * 100) / 100);
    }
    return out;
  }
  if (op == "remove") {
    int g = a.integer("group", 0);
    std::vector<Site> keep;
    std::vector<Road> keep_roads;
    for (auto& s : sites)
      if (s.group != g) keep.push_back(s);
    for (auto& r : roads)
      if (r.group != g) keep_roads.push_back(r);
    keep_lots([&](const Json& lot) { return lot.integer("group", 0) != g; });
    write(ctx, keep, keep_roads);
    Json r = stats(ctx);
    r["removed"] = sites.size() - keep.size() + roads.size() - keep_roads.size();
    return r;
  }
  int group = 1;
  for (auto& b : sites) group = std::max(group, b.group + 1);
  for (auto& r : roads) group = std::max(group, r.group + 1);
  if (op == "develop") return develop(ctx, a, sites, roads, group);
  if (op == "road") {
    const Json out = add_road(ctx, a, sites, roads, group);
    const auto line = resample(roads.back().path, 1);
    keep_lots([&](const Json& lot) {  // open land a new road runs through is no lot any more
      const auto outline = read_path(lot.get("outline"));
      return lot.text("use", "open") != "open" || std::none_of(line.begin(), line.end(), [&](const Vec2& p) { return within(outline, p); });
    });
    return out;
  }
  if (op == "place") return place(ctx, a, sites, roads, group);
  throw Error("settlement has no op '" + op + "'");
}

#ifdef TESSERA_MESH_COLLISION
// Build only when physics is active, once per distinct local model. Site
// transforms stay in settlement.sites so terrain changes need no re-meshing.
bool Settlement::tick(Context& ctx, double) {
  auto bodies = ctx.records.find("physics.bodies");
  auto sites  = ctx.records.find("settlement.sites");
  if (bodies == ctx.records.end() || !bodies->second.size() ||
      sites == ctx.records.end() || !sites->second.size() ||
      ctx.records.count("settlement.colliders")) return false;
  using Key = std::tuple<std::string,std::string,double,double,int,int>;
  std::map<Key,size_t> variants;
  Json meshes = Json::array(), refs = Json::array();
  for (const auto& item : sites->second.items()) {
    auto b = site_from(item);
    auto [it,added] = variants.emplace(Key{b.type,b.style,b.w,b.d,b.floors,b.theme},meshes.size());
    if (added) meshes.push(collision_mesh(b));
    refs.push(it->second);
  }
  Json data      = Json::object();
  data["meshes"] = std::move(meshes);
  data["refs"]   = std::move(refs);
  ctx.records["settlement.colliders"] = std::move(data);
  ctx.touch("settlement.colliders");
  return false;
}
#endif

namespace {

std::string mesh_key(const Site& b) {
  char key[200];
  if (is_fort(b.type))
    std::snprintf(key, sizeof key, "settlement.%s.%gx%gx%d.%d", b.type.c_str(), std::round(b.w * 100) / 100, std::round(b.d * 100) / 100, b.floors, b.theme);
  else
    std::snprintf(key, sizeof key, "settlement.%s.%s.%gx%gx%d", b.type.c_str(), b.style.c_str(), std::round(b.w * 100) / 100, std::round(b.d * 100) / 100, b.floors);
  return key;
}

// Writes settlement.roof: metres from the ground up to the highest roof over
// each sample, 0 under the open sky.
void mark_roofs(Context& ctx, const std::vector<Site>& sites) {
  if (sites.empty()) {
    ctx.channels.erase("settlement.roof");
    return;
  }
  const int n = ctx.n;
  auto& roof = ctx.channel("settlement.roof").data;
  roof.assign(size_t(n) * n, 0.f);
  std::map<std::string, Mesh> meshes;
  for (const Site& b : sites) {
    Mesh& m = meshes[mesh_key(b)];
    if (m.indices.empty()) m = is_fort(b.type) ? fortification(b) : building(b);
    const double c = std::cos(b.yaw), s = std::sin(b.yaw), y0 = ctx.height(b.x, b.z);
    for (size_t f = 0; f + 2 < m.indices.size(); f += 3) {
      double x[3], y[3], z[3];
      for (size_t i = 0; i < 3; ++i) {
        const float* p = &m.positions[size_t(m.indices[f + i]) * 3];
        x[i] = b.x + c * p[0] + s * p[2], y[i] = y0 + p[1], z[i] = b.z - s * p[0] + c * p[2];
      }
      const double area = (x[1] - x[0]) * (z[2] - z[0]) - (x[2] - x[0]) * (z[1] - z[0]);
      if (std::fabs(area) < 1e-6) continue;  // a wall
      const int x0 = std::max(0, int(std::ceil(std::min({x[0], x[1], x[2]})))), x1 = std::min(n - 1, int(std::floor(std::max({x[0], x[1], x[2]}))));
      const int z0 = std::max(0, int(std::ceil(std::min({z[0], z[1], z[2]})))), z1 = std::min(n - 1, int(std::floor(std::max({z[0], z[1], z[2]}))));
      for (int j = z0; j <= z1; ++j)
        for (int i = x0; i <= x1; ++i) {
          const double v = ((i - x[0]) * (z[2] - z[0]) - (x[2] - x[0]) * (j - z[0])) / area, w = ((x[1] - x[0]) * (j - z[0]) - (i - x[0]) * (z[1] - z[0])) / area;
          if (v < -1e-9 || w < -1e-9 || v + w > 1 + 1e-9) continue;
          float& top = roof[size_t(j) * n + i];
          const double up = y[0] + v * (y[1] - y[0]) + w * (y[2] - y[0]) - ctx.height(i, j);
          if (up > 1.8 && up > top) top = float(up);
        }
    }
  }
}

}  // namespace

void Settlement::present(Context& ctx, Scene& scene) {
  auto sites = read_sites(ctx);
  auto roads = read_roads(ctx);
  if (!ctx.find("settlement.edge")) mark_ground(ctx, roads, sites);  // records from elsewhere
  if (!ctx.find("settlement.roof")) mark_roofs(ctx, sites);
  const Channel* wet = ctx.find("weather.wet");
  std::map<std::string, bool> made;
  for (const Site& b : sites) {
    const std::string key = mesh_key(b);
    if (!made.count(key)) {
      Mesh m = is_fort(b.type) ? fortification(b) : building(b);
      m.name = key;
      scene.add(std::move(m));
      made[key] = true;
    }
    Instance in;
    in.x = float(b.x), in.z = float(b.z), in.yaw = float(b.yaw);
    in.y = float(ctx.height(b.x, b.z));
    double tint = std::sin(b.x * 12.9898 + b.z * 78.233) * 43758.5453;
    tint = tint - std::floor(tint);
    double shade = 1;
    if (wet) {  // as wet as the ground about it
      const double r = std::hypot(b.w, b.d) / 2 + 2;
      double sum = 0;
      for (int i = 0; i < 8; ++i) sum += wet->data[size_t(ctx.index(b.x + r * std::cos(i * M_PI / 4), b.z + r * std::sin(i * M_PI / 4)))];
      shade = 1 - .28 * sum / 8, in.film = float(.35 * sum / 8);
    }
    in.r = float(shade * (.95 + .1 * tint)), in.g = float(shade * (.96 + .08 * tint)), in.b = float(shade * (.97 + .06 * (1 - tint)));
    scene.instances[key].push_back(in);
  }
  present_roads(ctx, roads, sites, scene);
  present_lights(ctx, roads, sites, scene);
}

std::vector<Site> Settlement::read_sites(Context& ctx) {
  std::vector<Site> out;
  for (const auto& s : ctx.record("settlement.sites").items()) out.push_back(site_from(s));
  return out;
}

std::vector<Road> Settlement::read_roads(Context& ctx) {
  std::vector<Road> out;
  for (const auto& r : ctx.record("settlement.roads").items()) out.push_back(road_from(r));
  return out;
}

void Settlement::write(Context& ctx, const std::vector<Site>& sites, const std::vector<Road>& roads) {
  Json list = Json::array(), rl = Json::array();
  for (const auto& s : sites) list.push(to_json(s));
  for (const auto& r : roads) rl.push(to_json(r));
  if (ctx.records.erase("settlement.colliders")) ctx.touch("settlement.colliders");
  ctx.records["settlement.sites"] = list;
  ctx.records["settlement.roads"] = rl;
  mark_ground(ctx, read_roads(ctx), read_sites(ctx));  // as recorded: records are rounded
  mark_roofs(ctx, read_sites(ctx));
  // Chimneys that smoke can come from: [x, y, z] of the mouth, and the site.
  Json flues = Json::array();
  for (size_t i = 0; i < sites.size(); ++i) {
    const Site& b = sites[i];
    P3 m;
    if (!flue(b, m)) continue;
    const double c = std::cos(b.yaw), s = std::sin(b.yaw);
    flues.push(Json::list(std::vector<double>{b.x + c * m[0] + s * m[2], ctx.height(b.x, b.z) + m[1], b.z - s * m[0] + c * m[2], double(i)}));
  }
  ctx.records["settlement.flues"] = flues;
  ctx.touch("settlement.sites"), ctx.touch("settlement.roads"), ctx.touch("settlement.flues");
}

Ground Settlement::ground(Context& ctx, const std::vector<Road>& roads) {
  Ground g;
  g.ctx = &ctx, g.h = ctx.find("terrain.height"), g.dep = ctx.find("hydro.depth");
  g.reserved.assign(size_t(ctx.n) * ctx.n, 0);
  for (const Road& r : roads) reserve(g, r, 0);
  return g;
}

// Plants and loose stones under roads and buildings are removed (or, without
// clear, buildings on plants are refused). Returns the plants removed.
int Settlement::clear_plants(Context& ctx, const std::vector<Site>& added, const std::vector<Road>& roads, size_t first_road) {
  std::vector<uint8_t> band(size_t(ctx.n) * ctx.n, 0);
  for (size_t i = first_road; i < roads.size(); ++i)
    for (const Area& a : fill_band(ctx.n, roads[i].path, roads[i].width / 2 + .6)) band[size_t(a.k)] = 1;
  // Both records list [kind, x, z, size, ...].
  auto clear = [&](const char* name, double pad) {
    auto it = ctx.records.find(name);
    if (it == ctx.records.end()) return 0;
    Json keep = Json::array();
    int cut = 0;
    for (const auto& e : it->second.items()) {
      double x = e[1].number(), z = e[2].number();
      bool hit = band[size_t(ctx.index(x, z))] != 0;
      for (const Site& b : added)
        if (!hit && occupies(b, x, z, pad)) hit = true;
      if (hit) ++cut;
      else keep.push(e);
    }
    if (cut) it->second = keep, ctx.touch(name);
    return cut;
  };
  clear("stone.instances", 1);
  return clear("flora.instances", .4);
}

bool Settlement::on_plants(Context& ctx, const Site& b) {
  for (const auto& t : ctx.record("flora.instances").items())
    if (occupies(b, t[1].number(), t[2].number(), .35)) return true;
  return false;
}

// Path from the door, straight out until it meets the road; false when
// another building or water is in the way.
bool Settlement::door_path(const Ground& g, const Site& b, const std::vector<Site>& others, double reach, double width, Road& out) {
  double fx = std::sin(b.yaw), fz = std::cos(b.yaw);
  Vec2 end{b.door.x + fx * reach, b.door.z + fz * reach};
  const Context& ctx = *g.ctx;
  for (double t = .3; t <= reach; t += .5) {
    double x = b.door.x + fx * t, z = b.door.z + fz * t;
    if (x < 0 || z < 0 || x > ctx.n - 1 || z > ctx.n - 1) return false;
    if (g.dep && g.dep->data[size_t(ctx.index(x, z))] > .04f) return false;
    for (const Site& q : others)
      if (occupies(q, x, z, .1)) return false;
  }
  out.cls = kPath, out.width = width, out.group = b.group, out.path = {b.door, end};
  return true;
}

// Distance from the door to the nearest road edge.
double Settlement::door_reach(const Site& b, const std::vector<Road>& roads, size_t* which) {
  double best = 1e30;
  for (size_t i = 0; i < roads.size(); ++i) {
    double d = road_distance(roads[i], b.door) - roads[i].width / 2;
    if (d < best) {
      best = d;
      if (which) *which = i;
    }
  }
  return best;
}

// ------------------------------------------------------------ stats
Json Settlement::stats(Context& ctx) {
  auto sites = read_sites(ctx);
  auto roads = read_roads(ctx);
  Json r = Json::object();
  r["total"] = sites.size();
  std::map<std::string, int> types;
  std::map<int, int> groups;
  for (auto& s : sites) ++types[s.type], ++groups[s.group];
  for (auto& rd : roads) ++groups[rd.group];
  for (auto& [k, v] : types) r["types"][k] = v;
  r["groups"] = groups.size();
  r["roads"] = roads.size();
  auto lots = ctx.records.find("settlement.lots");
  r["lots"] = lots == ctx.records.end() ? size_t(0) : lots->second.size();
  std::map<std::string, double> lengths;
  for (auto& rd : roads) lengths[kRoads[rd.cls].id] += length(rd.path);
  for (auto& [k, v] : lengths) r["road_length"][k] = std::round(v);
  return r;
}

}  // namespace tessera::settlement

namespace tessera {
using settlement::Settlement;
TESSERA_ENGINE(Settlement, "settlement")
}  // namespace tessera
