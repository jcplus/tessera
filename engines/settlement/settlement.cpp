// Settlement engine: ops, records and presentation.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <tuple>

#include "rooms.hpp"

namespace tessera::settlement {

Json Settlement::describe() const {
  Json d = Json::object();
  d["name"] = "settlement";
  d["version"] = kVersion;
  d["summary"] = "Roads and buildings: whole places laid out by the planet's population and climate, single buildings, castles.";
  d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "terrain.cover", "hydro.depth", "flora.instances", "stone.instances", "planet.state", "flora.moss (display only)", "flora.climbers (display only)", "weather.wet (display only)", "weather.roof_snow (display only)", "weather.state (display only)"});
  declare(d, R"J({
    "settlement.sites":{"kind":"list","for":"engines","holds":{"type":"id from types","x":"middle, m","z":"m","yaw":"radians","w":"width, m","d":"depth, m",
        "floors":"count","group":"settlement it belongs to","shape?":"L | T | U | court; without it a rectangle","mirror?":"1 for an L the other way round",
        "style?":"id from styles","theme?":"look of a fortification","door?":"[x,z] in front of the door","facade?":"{rows, bays, door_bay, height m, door_gap m}",
        "wings?":"[[middle across, middle along, width, depth, height of the walls, of the ridge, 1 if the ridge runs across, 1 if its ends slope too],...] in m, in the axes of the building",
        "rooms?":"1 when it is fitted out inside: see settlement.rooms"},
        "when":"every operation that builds or clears"},
    "settlement.rooms":{"kind":"list","for":"engines","holds":{"site":"index into settlement.sites","plan":"id; the same for buildings that are alike",
        "rooms":"[{use, floor, wing, y of the floor, high, area [x0,z0,x1,z1]},...]","ways":"[{kind: front | inner | window | glass, floor, y, h, area},...]: holes through walls",
        "pieces":"[{what, room, at [x,y,z], yaw, size [across, deep, high]},...]","spots":"[{for: sit | lie | stand | work, room, at, yaw, path [[x,y,z],...] from in front of the door},...]",
        "solid":"[[x,y,z,half sizes],...]: boxes that stop things","stair?":"[x0,z0,x1,z1,floors it joins]; it climbs towards x0"},
        "when":"with settlement.sites, for those with rooms; metres and radians in the axes of the building, y from the ground it stands on"},
    "settlement.roads":{"kind":"list","for":"engines","holds":{"class":"id","width":"m","group":"settlement it belongs to","surface":"id","age":"years",
        "path":"[[x,z],...]"},"when":"with settlement.sites"},
    "settlement.bridges":{"kind":"list","for":"engines","holds":{"road":"index into settlement.roads","class":"class of the road","width":"m","span":"m",
        "material":"stone | concrete | timber","water_y":"height of the water below, m","clearance":"m between water and deck","piers":"count",
        "group":"settlement it belongs to","path":"[[x,y,z],...] along the deck"},"when":"with settlement.roads, and when the water below changes"},
    "settlement.edge":{"kind":"channel","for":"engines","holds":["metres inside the edge of a road, below 0 outside, 1000 under a building",
        "side in cells of the paved block that starts here, 255 inside one, 0 for none"],"when":"with settlement.sites"},
    "settlement.roof":{"kind":"channel","for":"engines","holds":["highest roof over the cell, m above the ground; 0 under the open sky"],"range":[0,null],
        "when":"with settlement.sites"},
    "settlement.solid":{"kind":"channel","for":"engines","holds":["metres above the higher ground of the two cells below which no water passes to the cell in the east; 0 where nothing stands",
        "the same to the south"],"range":[0,null],"when":"with settlement.sites and settlement.bridges; only while something stops water"},
    "settlement.spill":{"kind":"channel","for":"engines","holds":["red","green","blue","cover of the earth and stones that roads shed"],"range":[0,1],
        "when":"with settlement.sites"},
    "settlement.flues":{"kind":"rows","for":"engines","holds":["x of the chimney mouth, m","y, m","z, m","index into settlement.sites"],"when":"with settlement.sites"},
    "settlement.lots":{"kind":"list","for":"host","holds":{"road":"class of the road in front","group":"settlement it belongs to","use":"what stands on it, or open",
        "front":"m along the road","area":"m2","x":"middle of the front, m","z":"m","yaw":"radians","outline":"[[x,z],...]"},
        "when":"settlement.develop"},
    "settlement.flags":{"kind":"list","for":"host","holds":{"x":"foot of the pole, m","z":"m","height":"of the pole, m","length":"of the cloth away from what holds it, m","width":"m",
        "fabric":"id from people.fabrics","color":"sRGB","hangs":"true: a banner under an arm","yaw":"radians, the way the arm points","group":"settlement it belongs to"},
        "when":"settlement.flag, settlement.remove"}})J", {"terrain.height (level roads and platforms)", "flora.instances", "stone.instances"});
#ifdef TESSERA_MESH_COLLISION
  d["reads"].push("physics.bodies");
  d["writes"].push("settlement.colliders");
  d["outputs"]["settlement.colliders"] = Json::parse(R"J({"kind":"object","for":"engines","holds":{"meshes":"one {positions[], indices[]} for each distinct building, about its own middle","refs":"index into meshes for each of settlement.sites"},"when":"once there are bodies; removed when buildings change"})J");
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
    "age":"years since the roads were built or repaired, 0..200, default 8","rooms":"fit the buildings out inside, as settlement.furnish does, up to its limit; default false"})J"));
  o["road"] = op_spec("Add one road.", Json::parse(R"J({"class":"arterial|street|road|lane|alley|track|path, default street",
    "path":"[[x,z],...]","from":"or [x,z], routed over the land","to":"[x,z]","width":"metres, default by class",
    "level":"default true","surface":"asphalt|concrete|stone|gravel|earth|mud, default by class",
    "age":"years since it was built or repaired, 0..200, default 8"})J"));
  o["wear"] = op_spec("Let roads age or repair them: they crack, fray and shed more with the years, loose surfaces soonest.", Json::parse(R"J({
    "years":"years to add, -200..200","age":"or the age to set, 0..200; 0 is as new","group":"group id, default every road"})J"));
  o["place"] = op_spec("Place one building, a castle or a rampart.", Json::parse(R"J({
    "mode":"single|castle|rampart","x":"centre or start","z":"centre or start","to":"{x,z} end of a rampart",
    "type":"building type","style":"building style","shape":"rect|L|T|U|courtyard, default rect","mirror":"0 or 1: handedness for L shape",
    "w":"width","d":"depth","floors":"1..40",
    "yaw":"degrees; without it a single building turns its door to the nearest road","theme":"castle colours 0..2",
    "extent":"castle radius, default 16","seed":"castle variant","clear":"remove plants in the footprint",
    "fortify":"castle walls, default true","strict":"reject if any piece fails","rooms":"fit it out inside, as settlement.furnish does; default false"})J"));
  o["furnish"] = op_spec("Fit buildings out inside: rooms by what the building is for, furniture, a stair, open doors and windows. What stands behind a window is the room one walks into. Nearer than 60 m to the eye they are drawn with their rooms, else closed. Residents then live and work indoors. At most 300.", Json::parse(R"J({
    "index":"zero-based settlement.sites index","group":"or every building of a group","type":"only of this type","off":"take the rooms away again, default false"})J"));
  o["flag"] = op_spec("Put up a pole with a flag, or with a banner that hangs from an arm. The cloth flies in the wind and gusts of the weather. At most 12.", Json::parse(R"J({
    "x":"metres","z":"metres","height":"of the pole, 1.5..20 m, default 6","length":"of the cloth away from what holds it, 0.3..4 m, default 1.5","width":"0.2..3 m, default 1",
    "fabric":"from people.fabrics, default nylon","color":"sRGB","hangs":"bool: a banner, default false","yaw":"degrees, the way the arm of a banner points, default 0","group":"group id, default a new one"})J"));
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
    ctx.records.erase("settlement.flags");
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
    size_t struck = 0;
    if (auto it = ctx.records.find("settlement.flags"); it != ctx.records.end()) {
      Json left = Json::array();
      for (const Json& f : it->second.items())
        if (f.integer("group", 0) != g) left.push(f);
        else ++struck;
      it->second = std::move(left), ctx.touch("settlement.flags");
    }
    write(ctx, keep, keep_roads);
    Json r = stats(ctx);
    r["removed"] = sites.size() - keep.size() + roads.size() - keep_roads.size() + struck;
    return r;
  }
  int group = 1;
  for (auto& b : sites) group = std::max(group, b.group + 1);
  for (auto& r : roads) group = std::max(group, r.group + 1);
  if (auto it = ctx.records.find("settlement.flags"); it != ctx.records.end())
    for (const Json& f : it->second.items()) group = std::max(group, f.integer("group", 0) + 1);
  if (op == "flag") return raise(ctx, a, group);
  if (op == "furnish") return furnish(ctx, a, sites, roads);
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

// Rivers rise, dry up and move after the roads are laid; the bridges follow.
bool Settlement::tick(Context& ctx, double dt) {
#ifdef TESSERA_MESH_COLLISION
  build_colliders(ctx);
#endif
  fly(ctx, dt);
  since_ += dt;
  if (since_ < 1) return false;
  since_ = 0;
  auto roads = ctx.records.find("settlement.roads");
  if (roads != ctx.records.end() && roads->second.size() && span_water(ctx, read_roads(ctx))) {
    ctx.touch("settlement.bridges");
    mark_solid(ctx, read_sites(ctx), find_bridges(ctx, read_roads(ctx)));
  }
  return false;
}

#ifdef TESSERA_MESH_COLLISION
// Build only when physics is active, once per distinct local model. Site
// transforms stay in settlement.sites so terrain changes need no re-meshing.
void Settlement::build_colliders(Context& ctx) {
  auto bodies = ctx.records.find("physics.bodies");
  auto sites  = ctx.records.find("settlement.sites");
  if (bodies == ctx.records.end() || !bodies->second.size() ||
      sites == ctx.records.end() || !sites->second.size() ||
      ctx.records.count("settlement.colliders")) return;
  using Key = std::tuple<std::string,std::string,std::string,double,double,int,int,int,bool>;
  std::map<Key,size_t> variants;
  Json meshes = Json::array(), refs = Json::array();
  for (const auto& item : sites->second.items()) {
    auto b = site_from(item);
    auto [it,added] = variants.emplace(Key{b.type,b.style,b.shape,b.w,b.d,b.floors,b.theme,b.mirror,b.rooms},meshes.size());
    if (added) meshes.push(collision_mesh(b));
    refs.push(it->second);
  }
  Json data      = Json::object();
  data["meshes"] = std::move(meshes);
  data["refs"]   = std::move(refs);
  ctx.records["settlement.colliders"] = std::move(data);
  ctx.touch("settlement.colliders");
}
#endif

std::string mesh_key(const Site& b) {
  char key[240];
  if (is_fort(b.type))
    std::snprintf(key, sizeof key, "settlement.%s.%gx%gx%d.%d", b.type.c_str(), std::round(b.w * 100) / 100, std::round(b.d * 100) / 100, b.floors, b.theme);
  else if (b.shape == "rect")
    std::snprintf(key, sizeof key, "settlement.%s.%s.%gx%gx%d", b.type.c_str(), b.style.c_str(), std::round(b.w * 100) / 100, std::round(b.d * 100) / 100, b.floors);
  else
    std::snprintf(key, sizeof key, "settlement.%s.%s.%s%d.%gx%gx%d", b.type.c_str(), b.style.c_str(), b.shape.c_str(), b.mirror, std::round(b.w * 100) / 100, std::round(b.d * 100) / 100, b.floors);
  return key;
}

namespace {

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

// The mesh of a building where it stands.
Mesh standing(const Context& ctx, const Site& b, double snow, bool inside = false, bool seen = false) {
  Mesh m = is_fort(b.type) ? fortification(b) : building(b, nullptr, snow, inside, seen);
  const float x = float(b.x), y = float(ctx.height(b.x, b.z)), z = float(b.z), c = std::cos(float(b.yaw)), s = std::sin(float(b.yaw));
  for (size_t i = 0; i + 2 < m.positions.size(); i += 3) {
    float *p = &m.positions[i], *q = &m.normals[i];
    const float px = p[0], pz = p[2], qx = q[0], qz = q[2];
    p[0] = x + c * px + s * pz, p[1] += y, p[2] = z - s * px + c * pz;
    q[0] = c * qx + s * qz, q[2] = -s * qx + c * qz;
  }
  return m;
}

}  // namespace

void Settlement::present_climbers(const Context& ctx, const std::vector<Site>& sites, Scene& scene) {
  const std::vector<plant::Climber> all = plant::read_climbers(ctx);
  const int season = plant::climber_season(ctx);
  for (size_t i = 0; i < all.size(); ++i) {
    if (all[i].on != plant::kOnBuilding) continue;
    const Site* b = nullptr;
    double best = plant::kRootReach;
    for (const Site& s : sites) {
      const double dx = all[i].x - s.x, dz = all[i].z - s.z, c = std::cos(s.yaw), e = std::sin(s.yaw);
      const double d = std::hypot(std::max(0.0, std::fabs(c * dx - e * dz) - s.w / 2), std::max(0.0, std::fabs(e * dx + c * dz) - s.d / 2));
      if (d < best) best = d, b = &s;
    }
    if (!b) continue;
    const double base = ctx.height(b->x, b->z), c = std::cos(b->yaw), s = std::sin(b->yaw);
    const double place[] = {b->x, b->z, b->yaw, base};
    const std::string shape = mesh_key(*b);
    const std::vector<Pane> open = panes(*b, true);
    climbers_.add(ctx, scene, int(i), all[i], season, mark_of(shape.data(), shape.size()) ^ mark_of(place, sizeof place) * 31, [&] { return standing(ctx, *b, 0); },
                  [&, base, c, s](V3 p, V3 n) {
                    if (n.y > .4 && p.y > base + 1.5) return 0.;  // roofs and sills
                    const double dx = p.x - b->x, dz = p.z - b->z, x = c * dx - s * dz, y = p.y - base, z = s * dx + c * dz, nx = c * n.x - s * n.z, nz = s * n.x + c * n.z;
                    double room = 9;
                    for (const Pane& o : open) {
                      const double rx = x - o.at[0], rz = z - o.at[2];
                      if (std::fabs(rx * o.face[0] + rz * o.face[2]) > .6 || nx * o.face[0] + nz * o.face[2] < -.2) continue;
                      const double u = std::fabs(rx * o.face[2] - rz * o.face[0]) - o.half_w, v = std::fabs(y - o.at[1]) - o.half_h;
                      room = std::min(room, (u > 0 && v > 0 ? std::hypot(u, v) : std::max(u, v)) - .1);
                    }
                    return room;
                  });
  }
  climbers_.sweep();
}

void Settlement::present(Context& ctx, Scene& scene) {
  auto sites = read_sites(ctx);
  auto roads = read_roads(ctx);
  if (!ctx.find("settlement.edge")) mark_ground(ctx, roads, sites);  // records from elsewhere
  if (!ctx.find("settlement.roof")) mark_roofs(ctx, sites);
  const Channel* wet = ctx.find("weather.wet");
  const Channel* rsnow = ctx.find("weather.roof_snow");
  const Channel* moss = ctx.find("flora.moss");
  std::map<std::string, bool> made;
  std::vector<Glimpse> shown = glimpses(ctx, sites, scene, shells_);
  std::vector<char> seen_through(sites.size(), 0);
  for (const Glimpse& g : shown) seen_through[g.site] = 1;
  int number = -1;
  for (const Site& b : sites) {
    const double snow_m = rsnow ? rsnow->data[size_t(ctx.index(b.x, b.z))] : 0.0;
    const int snow_bin = int(std::lround(clamp(snow_m / .12, 0.0, 1.0) * 10));
    const bool inside = seen_inside(b, scene);
    const bool seen = seen_through[size_t(number + 1)];
    const std::string key = mesh_key(b) + (inside ? "_in" : seen ? "_seen" : "") + (snow_bin > 0 ? "_s" + std::to_string(snow_bin) : "");
    ++number;
    const bool mossy = plant::mossy(moss, b.x, b.z, std::hypot(b.w, b.d) / 2);
    if (!mossy && !made.count(key)) {
      Mesh m = is_fort(b.type) ? fortification(b) : building(b, nullptr, snow_bin * .012, inside, seen);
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
    if (mossy) {  // no two bear the same moss
      Mesh m = standing(ctx, b, snow_bin * .012, inside, seen);
      m.name = "settlement.mossy." + std::to_string(number);
      const float tone[3] = {in.r, in.g, in.b};
      for (size_t i = 0; i < m.colors.size(); ++i) m.colors[i] *= tone[i % 3];
      if (in.film > 0) {
        m.film.resize(m.positions.size() / 3, 0.f);
        for (float& f : m.film) f = std::max(f, in.film);
      }
      const double ground = in.y;
      // None on glass and metal, nor where snow lies on the roof. It stays
      // flat, for panes and frames stand out from the walls by little.
      moss_.add(scene, m, *moss, ctx.seed, {
        [&](size_t i, V3 p, V3 n) {
          if (inside && occupies(b, p.x, p.z, -.05)) return 0.;
          const float rough = m.materials.empty() ? m.material.roughness : m.materials[i * 4], metal = m.materials.empty() ? m.material.metal : m.materials[i * 4 + 1];
          return rough < .4f || metal > .3f || (snow_bin > 0 && n.y > .3) ? 0. : 1.;
        },
        [&](V3 p, V3 out) {  // walls bear it at the foot, where they are splashed, and little above
          const double foot = 1 - eased((p.y - ground - .2) / 1.3);
          return plant::MossPlace{.6 * foot, std::max({.3, foot, .8 * eased((out.y - .2) / .3)})};
        },
        .25});
      continue;
    }
    scene.instances[key].push_back(in);
  }
  moss_.sweep();
  present_climbers(ctx, sites, scene);
  present_roads(ctx, roads, sites, scene);
  present_bridges(ctx, find_bridges(ctx, roads), scene);
  present_lights(ctx, roads, sites, scene, shown);
  for (const Glimpse& g : shown) scene.glaze(g.window);
  present_flags(ctx, scene);
  // Cultivated field lots: plowed soil ridges, golden crop rows, and wooden perimeter fencing.
  auto lots_it = ctx.records.find("settlement.lots");
  if (lots_it != ctx.records.end() && lots_it->second.size()) {
    Kit fk;
    const Material m_soil{.92f, 0, .04f, .12f}, m_crop{.82f, 0, .45f, .18f}, m_fence{.78f, 0, 0, .25f};
    const uint32_t soil_col = 0x5c432c, crop_col = 0xd2a83c, fence_col = 0x745538;
    const Channel* dep = ctx.find("hydro.depth");
    for (const Json& lo : lots_it->second.items()) {
      if (lo.text("use", "") != "field") continue;
      const auto outline = read_path(lo.get("outline"));
      if (outline.size() < 3) continue;
      // Perimeter fence posts and two horizontal rails.
      fk.mat = m_fence;
      for (size_t i = 0; i < outline.size(); ++i) {
        const Vec2 a = outline[i], b = outline[(i + 1) % outline.size()];
        const double len = std::hypot(b.x - a.x, b.z - a.z);
        if (len < 1.0) continue;
        const int segs = std::max(1, int(std::round(len / 2.6)));
        for (int s = 0; s < segs; ++s) {
          const double t0 = double(s) / segs, t1 = double(s + 1) / segs;
          const double x0 = a.x + (b.x - a.x) * t0, z0 = a.z + (b.z - a.z) * t0;
          const double x1 = a.x + (b.x - a.x) * t1, z1 = a.z + (b.z - a.z) * t1;
          if (dep && (dep->data[size_t(ctx.index(x0, z0))] > .04f || dep->data[size_t(ctx.index(x1, z1))] > .04f)) continue;
          const double y0 = ctx.height(x0, z0), y1 = ctx.height(x1, z1);
          fk.box(x0, y0 - .15, z0, .14, 1.15, .14, fence_col);
          for (double ry : {.45, .85}) {
            const double dx = x1 - x0, dz = z1 - z0, dl = std::max(1e-6, std::hypot(dx, dz));
            const double nx = -dz / dl * .04, nz = dx / dl * .04;
            fk.quad({x0 + nx, y0 + ry - .04, z0 + nz}, {x1 + nx, y1 + ry - .04, z1 + nz},
                    {x1 + nx, y1 + ry + .04, z1 + nz}, {x0 + nx, y0 + ry + .04, z0 + nz}, fence_col);
          }
        }
      }
      // Furrows & golden wheat rows aligned with the lot's frontage direction.
      double minx = 1e9, maxx = -1e9, minz = 1e9, maxz = -1e9;
      for (const Vec2& p : outline) minx = std::min(minx, p.x), maxx = std::max(maxx, p.x), minz = std::min(minz, p.z), maxz = std::max(maxz, p.z);
      const double cx = (minx + maxx) * .5, cz = (minz + maxz) * .5;
      const double yaw = lo.num("yaw", 0), ux = std::cos(yaw), uz = -std::sin(yaw), vx = std::sin(yaw), vz = std::cos(yaw);
      const double span = std::hypot(maxx - minx, maxz - minz) * .55;
      int ridge_idx = 0;
      for (double v = -span; v <= span; v += 1.45, ++ridge_idx) {
        double u_start = -1e9;
        for (double u = -span; u <= span + .5; u += .8) {
          const double x = cx + u * ux + v * vx, z = cz + u * uz + v * vz;
          const bool ok = u <= span && x >= 1 && z >= 1 && x <= ctx.n - 2 && z <= ctx.n - 2 &&
                          within(outline, {x, z}) && (!dep || dep->data[size_t(ctx.index(x, z))] <= .04f);
          if (ok && u_start < -1e8) u_start = u;
          if ((!ok || u >= span) && u_start > -1e8) {
            const double u_end = ok ? u : u - .8;
            if (u_end - u_start >= 2.2) {
              // Step along the furrow in 1.6 m segments so plowed ridges hug rolling hills cleanly.
              int tuft = 0;
              for (double s = u_start + .7; s + .8 < u_end - .7; s += 1.6, ++tuft) {
                const double s2 = std::min(s + 1.6, u_end - .7);
                const double ax = cx + s * ux + v * vx, az = cz + s * uz + v * vz;
                const double bx = cx + s2 * ux + v * vx, bz = cz + s2 * uz + v * vz;
                const double ay = ctx.height(ax, az), by = ctx.height(bx, bz);
                const double wx = vx * .34, wz = vz * .34;
                fk.mat = m_soil;
                fk.quad({ax - wx, ay + .02, az - wz}, {bx - wx, by + .02, bz - wz},
                        {bx, by + .18, bz}, {ax, ay + .18, az}, soil_col);
                fk.quad({ax, ay + .18, az}, {bx, by + .18, bz},
                        {bx + wx, by + .02, bz + wz}, {ax + wx, ay + .02, az + wz}, soil_col);
                // Distinct wheat tufts along the crest of each ridge.
                fk.mat = m_crop;
                const double mx = (ax + bx) * .5, mz = (az + bz) * .5, my = (ay + by) * .5;
                const double h_crop = .48 + .14 * (((ridge_idx * 7 + tuft * 13) & 3) / 3.0);
                const uint32_t col = ((ridge_idx + tuft) & 1) ? crop_col : 0xc29b34;
                fk.box(mx, my + .14, mz, .42, h_crop, .42, col);
              }
            }
            u_start = -1e9;
          }
        }
      }
    }
    Mesh fm = fk.b.done("settlement.fields");
    if (!fm.indices.empty()) {
      fm.double_sided = true;
      scene.add(std::move(fm));
    }
  }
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

// Records the bridges the roads need over the water as it stands; true when they changed.
bool Settlement::span_water(Context& ctx, const std::vector<Road>& roads) {
  Json list = Json::array();
  for (const Bridge& br : find_bridges(ctx, roads)) list.push(to_json(br));
  Json& known = ctx.records["settlement.bridges"];
  if (known.is_array() && known.dump() == list.dump()) return false;
  known = std::move(list);
  return true;
}

void Settlement::write(Context& ctx, const std::vector<Site>& sites, const std::vector<Road>& roads) {
  Json list = Json::array(), rl = Json::array();
  for (const auto& s : sites) list.push(to_json(s));
  for (const auto& r : roads) rl.push(to_json(r));
  if (ctx.records.erase("settlement.colliders")) ctx.touch("settlement.colliders");
  ctx.records["settlement.sites"] = list;
  Json rooms = Json::array();
  for (size_t i = 0; i < sites.size(); ++i) {
    if (!sites[i].rooms || !has_rooms(sites[i])) continue;
    const Site b = site_from(list[i]);
    Json o = to_json(interior_of(b));
    o["site"] = i, o["plan"] = mesh_key(b);
    rooms.push(std::move(o));
  }
  if (rooms.size()) ctx.records["settlement.rooms"] = std::move(rooms), ctx.touch("settlement.rooms");
  else if (ctx.records.erase("settlement.rooms")) ctx.touch("settlement.rooms");
  ctx.records["settlement.roads"] = rl;
  auto saved_roads = read_roads(ctx);
  auto saved_sites = read_sites(ctx);
  span_water(ctx, saved_roads);
  mark_ground(ctx, saved_roads, saved_sites);  // as recorded: records are rounded
  mark_roofs(ctx, saved_sites);
  mark_solid(ctx, saved_sites, find_bridges(ctx, saved_roads));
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
  ctx.touch("settlement.sites"), ctx.touch("settlement.roads"), ctx.touch("settlement.bridges"), ctx.touch("settlement.flues");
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
  auto seg_dist2 = [](Vec2 p, Vec2 a, Vec2 b) {
    const double dx = b.x - a.x, dz = b.z - a.z, l2 = dx * dx + dz * dz;
    const double t = l2 > 1e-12 ? clamp(((p.x - a.x) * dx + (p.z - a.z) * dz) / l2, 0.0, 1.0) : 0.0;
    const double rx = p.x - (a.x + dx * t), rz = p.z - (a.z + dz * t);
    return rx * rx + rz * rz;
  };
  auto near_road = [&](double x, double z, double extra) {
    if (band[size_t(ctx.index(x, z))]) return true;
    if (extra <= 0) return false;
    Vec2 p{x, z};
    for (size_t i = first_road; i < roads.size(); ++i) {
      const double lim = roads[i].width / 2 + .6 + extra, lim2 = lim * lim;
      const auto& path = roads[i].path;
      for (size_t k = 1; k < path.size(); ++k)
        if (seg_dist2(p, path[k - 1], path[k]) < lim2) return true;
    }
    return false;
  };
  // Both records list [kind, x, z, size, ...].
  auto clear = [&](const char* name, double pad, bool canopy) {
    auto it = ctx.records.find(name);
    if (it == ctx.records.end()) return 0;
    Json keep = Json::array();
    int cut = 0;
    for (const auto& e : it->second.items()) {
      const double x = e[1].number(), z = e[2].number(), sz = e.size() > 3 ? e[3].number() : 0;
      // Keep tree crowns off road surfaces and building eaves; low shrubs stay near the verge.
      const double crown = canopy && sz > 2.5 ? clamp(sz * .22, 0.0, 3.0) : 0.0;
      bool hit = near_road(x, z, crown);
      for (const Site& b : added)
        if (!hit && occupies(b, x, z, pad + crown * .85)) hit = true;
      if (hit) ++cut;
      else keep.push(e);
    }
    if (cut) it->second = keep, ctx.touch(name);
    return cut;
  };
  clear("stone.instances", 1, false);
  return clear("flora.instances", .4, true);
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

// Fits buildings out inside, or takes their rooms away.
Json Settlement::furnish(Context& ctx, const Json& a, std::vector<Site>& sites, const std::vector<Road>& roads) {
  const bool off = a.flag("off", false);
  const std::string type = a.text("type", "");
  if (!type.empty() && !kind_of(type) && !is_fort(type)) throw Error("unknown building type '" + type + "'");
  if (a.has("index")) {
    const int i = a.integer("index", 0);
    if (i < 0 || size_t(i) >= sites.size()) throw Error("no building of that index");
    if (!off && !has_rooms(sites[size_t(i)])) throw Error("a " + sites[size_t(i)].type + " of this size has no rooms");
  }
  int changed = 0, without = 0, all = 0;
  for (size_t i = 0; i < sites.size(); ++i) {
    Site& b = sites[i];
    const bool asked = a.has("index") ? int(i) == a.integer("index", 0) : (!a.has("group") || b.group == a.integer("group", 0)) && (type.empty() || b.type == type);
    if (asked && !off && !has_rooms(b)) ++without;
    else if (asked && b.rooms == off) b.rooms = !off, ++changed;
    all += b.rooms;
  }
  if (all > kMostRooms) throw Error("at most " + std::to_string(kMostRooms) + " buildings with rooms");
  if (changed) write(ctx, sites, roads);
  Json out = Json::object();
  out["changed"] = changed, out["with_rooms"] = all, out["without"] = without;
  return out;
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
  r["with_rooms"] = std::count_if(sites.begin(), sites.end(), [](const Site& b) { return b.rooms; });
  auto lots = ctx.records.find("settlement.lots");
  r["lots"] = lots == ctx.records.end() ? size_t(0) : lots->second.size();
  auto bridges = ctx.records.find("settlement.bridges");
  r["bridges"] = bridges == ctx.records.end() ? size_t(0) : bridges->second.size();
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
