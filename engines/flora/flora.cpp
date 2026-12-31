// Flora engine: trees, shrubs, flowers and reeds placed by rules.
// Reads terrain.height, terrain.cover, hydro.depth, settlement.sites,
// settlement.roads, stone.instances and planet.state (climate).
// Writes record flora.instances: [[kind, x, z, size], ...], and channel
// flora.turf, the grass that is a cover and no single plants (turf.cpp).
#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <unordered_map>

#include "tessera/kernel.hpp"
#include "climb.hpp"
#include "lichen.hpp"
#include "tessera/plant/climber.hpp"
#include "tessera/plant/laden.hpp"
#include "tessera/plant/plant.hpp"
#include "tessera/plant/stand_in.hpp"
#include "turf.hpp"

namespace tessera {
namespace {

// Species in record order: an index never changes meaning, new ones are
// appended. Each is the plant preset of the same name until flora.look
// changes it.
const char* const kIds[] = {"oak", "cedar", "cherry", "bush", "bloom", "reed", "birch", "maple", "willow", "poplar",
                            "pine", "spruce", "fir", "cypress", "larch", "palm", "date_palm", "juniper", "rose",
                            "berry_bush", "grass", "fern", "wheat", "lavender", "cactus", "barrel_cactus", "agave"};
constexpr int kKinds = int(std::size(kIds));
constexpr size_t kLimit = 20000;
constexpr uint32_t kVariants = 3;

struct Style {
  const char* id;
  std::vector<std::pair<const char*, double>> weights;
  double density, cluster;
  bool shore;
};
const Style kStyles[] = {
    {"mixed", {{"oak", 6}, {"cedar", 3}, {"cherry", 1}, {"birch", 2}, {"maple", 2}, {"bush", 3}, {"bloom", 2}, {"fern", 1}, {"grass", 2}}, 6, 5, false},
    {"pine", {{"pine", 5}, {"spruce", 4}, {"cedar", 2}, {"fir", 2}, {"bush", 2}, {"fern", 1}}, 7, 4, false},
    {"boreal", {{"spruce", 6}, {"larch", 3}, {"birch", 3}, {"juniper", 2}, {"fern", 1}}, 7, 4, false},
    {"blossom", {{"cherry", 8}, {"bush", 1}, {"bloom", 3}, {"rose", 1}}, 5, 3, false},
    {"meadow", {{"grass", 8}, {"bloom", 6}, {"lavender", 1}, {"bush", 1}}, 8, 7, false},
    {"wetland", {{"reed", 8}, {"bloom", 2}, {"grass", 2}, {"bush", 1}, {"willow", 1}}, 8, 4, true},
    {"tropical", {{"palm", 6}, {"date_palm", 2}, {"fern", 3}, {"bush", 2}, {"bloom", 1}}, 6, 4, false},
    {"desert", {{"cactus", 3}, {"barrel_cactus", 3}, {"agave", 3}, {"grass", 2}, {"date_palm", .5}}, 3, 3, false},
    {"garden", {{"rose", 4}, {"lavender", 4}, {"bloom", 3}, {"berry_bush", 2}, {"cypress", 1}}, 6, 2, false},
    {"field", {{"wheat", 1}}, 10, 0, false},
};

// What grows wild in a climate: the canopy on low and on high ground, trees
// at the water, and the layers below and beside them.
struct Biome {
  std::vector<const char*> climates;
  std::vector<std::pair<const char*, double>> low, high, shore, under, edge, open;
  double cover;  // how much of the land is wooded, 0..1
};
const Biome kBiomes[] = {
    {{"temperate"}, {{"oak", 5}, {"maple", 4}, {"birch", 2}}, {{"spruce", 5}, {"fir", 3}, {"pine", 2}}, {{"willow", 1}},
     {{"fern", 5}, {"bush", 1}}, {{"bush", 3}, {"berry_bush", 2}, {"cherry", .4}}, {{"grass", 7}, {"bloom", 2}}, .62},
    {{"boreal", "snowy", "subarctic"}, {{"spruce", 6}, {"birch", 3}, {"pine", 3}}, {{"spruce", 4}, {"larch", 4}}, {{"birch", 1}},
     {{"fern", 3}, {"berry_bush", 2}}, {{"juniper", 3}, {"berry_bush", 2}}, {{"grass", 5}, {"bloom", 1}}, .7},
    {{"mediterranean", "subtropical"}, {{"pine", 4}, {"oak", 3}, {"cypress", 2}}, {{"pine", 3}, {"cedar", 3}}, {{"poplar", 1}},
     {{"bush", 2}, {"fern", 1}}, {{"juniper", 3}, {"lavender", 3}, {"bush", 1}}, {{"grass", 5}, {"lavender", 2}}, .4},
    {{"equatorial", "tropical"}, {{"palm", 5}, {"oak", 2}, {"maple", 2}}, {{"oak", 3}, {"maple", 2}}, {{"palm", 1}},
     {{"fern", 6}, {"bush", 2}}, {{"bush", 3}, {"fern", 2}}, {{"grass", 4}, {"bloom", 2}}, .8},
    {{"desert"}, {{"cactus", 4}, {"date_palm", .3}}, {{"juniper", 2}, {"cactus", 1}}, {{"date_palm", 1}},
     {{"grass", 1}}, {{"agave", 3}, {"barrel_cactus", 2}}, {{"grass", 3}, {"agave", 1}, {"barrel_cactus", 1}}, .16},
    {{"polar"}, {{"juniper", 1}}, {{"juniper", 1}}, {{"juniper", 1}}, {{"grass", 1}}, {{"juniper", 1}}, {{"grass", 4}, {"bloom", 1}}, .04},
};

struct Tree {
  int kind;
  double x, z, size;
};

struct Options {
  double weights[kKinds] = {8};
  double density = 6, cluster = 4, scale = 100, variation = 22;
  uint32_t seed = 47;
  bool avoid = true, shore = false;
  double slope = 38, min = -1e9, max = 1e9, spacing = 6, offset = 4, percent = 40;
  double sward = .85;  // least metres between low plants
  bool twin = false;
  int filter = -1;
};

int kind_of(const Json& v) {
  if (v.is_number()) {
    int k = int(v.number());
    if (k < 0 || k >= kKinds) throw Error("kind index out of range");
    return k;
  }
  for (int k = 0; k < kKinds; ++k)
    if (v.string() == kIds[k]) return k;
  std::string all;
  for (const char* id : kIds) all += (all.empty() ? "" : ", ") + std::string(id);
  throw Error("unknown kind '" + v.string() + "' (" + all + ")");
}

Options read_options(const Json& a, uint32_t seed) {
  Options o;
  o.seed = uint32_t(a.num("seed", seed));
  if (a.has("style")) {
    std::string id = a.text("style", "mixed");
    const Style* s = nullptr;
    for (const auto& st : kStyles)
      if (id == st.id) s = &st;
    if (!s) {
      std::string all;
      for (const auto& st : kStyles) all += (all.empty() ? "" : ", ") + std::string(st.id);
      throw Error("unknown style '" + id + "' (" + all + ")");
    }
    std::fill(std::begin(o.weights), std::end(o.weights), 0);
    for (const auto& [kind, w] : s->weights) o.weights[kind_of(Json(std::string(kind)))] = w;
    o.density = s->density, o.cluster = s->cluster, o.shore = s->shore;
  }
  if (a.has("kind")) {
    std::fill(std::begin(o.weights), std::end(o.weights), 0);
    o.weights[kind_of(a.get("kind"))] = 1;
  }
  if (a.has("weights")) {
    const Json& w = a.get("weights");
    std::fill(std::begin(o.weights), std::end(o.weights), 0);
    if (w.is_array())
      for (size_t i = 0; i < w.size() && i < size_t(kKinds); ++i) o.weights[i] = std::max(0.0, w[i].number());
    else
      for (const auto& [k, v] : w.members()) o.weights[kind_of(Json(k))] = std::max(0.0, v.number());
  }
  double total = 0;
  for (double w : o.weights) total += w;
  if (total <= 0) throw Error("weights must not all be zero");
  o.density = clamp(a.num("density", o.density), 1, 10);
  o.cluster = clamp(a.num("cluster", o.cluster), 0, 10);
  o.scale = clamp(a.num("scale", o.scale), 10, 400);
  o.variation = clamp(a.num("variation", o.variation), 0, 90);
  o.avoid = a.flag("avoid_cover", o.avoid);
  o.shore = a.flag("shore", o.shore);
  o.slope = clamp(a.num("slope", o.slope), 1, 89);
  o.min = a.num("min_height", o.min), o.max = a.num("max_height", o.max);
  o.spacing = clamp(a.num("spacing", o.spacing), .5, 100);
  o.sward = clamp(a.num("sward", o.sward), .25, 4);
  o.twin = a.flag("double", o.twin);
  o.offset = clamp(a.num("offset", o.offset), 0, 100);
  o.percent = clamp(a.num("percent", o.percent), 0, 100);
  o.filter = a.has("filter") ? kind_of(a.get("filter")) : -1;
  return o;
}

}  // namespace

bool occupies(const Json& b, double x, double z, double pad) {
  double dx = x - b.num("x", 0), dz = z - b.num("z", 0), yaw = b.num("yaw", 0), c = std::cos(yaw), s = std::sin(yaw);
  return std::fabs(c * dx - s * dz) <= b.num("w", 1) / 2 + pad && std::fabs(s * dx + c * dz) <= b.num("d", 1) / 2 + pad;
}

namespace {

class Flora : public Engine {
 public:
  std::string name() const override { return "flora"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "flora";
    d["version"] = kVersion;
    d["summary"] = "Vegetation placement by species mix, density, clustering and site rules.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "terrain.cover", "hydro.depth", "hydro.wetness", "settlement.sites","settlement.rooms", "settlement.roads", "stone.instances", "stone.face", "settlement.edge", "planet.state", "weather.state", "weather.temperature", "weather.snow", "weather.wind", "fire.fires", "people.agents", "fauna.animals", "fauna.riders", "physics.bodies", "physics.poses", "game clock"});
    declare(d, R"J({
      "flora.instances":{"kind":"rows","for":"engines","holds":["kind, index into kinds","x, m","z, m","height, m"],"when":"every operation, growth and burning"},
      "flora.shed":{"kind":"rows","for":"engines","holds":["number, one more each time","x of the root of the bough, m","y, m","z, m","the way it points, radians in map axes","its length, m","how much snow it carried, 1 a usual load"],
        "when":"in the tick in which snow slides off boughs; absent after"},
      "flora.turf":{"kind":"channel","for":"engines","holds":["cover asked for, share of the ground seen from above","height, m","dry, 0 green .. 1 straw","flowers, share seen from above"],"range":[0,2],"when":"flora.turf, reset, erase and burning"},
      "flora.climbers":{"kind":"rows","for":"engines","holds":["kind: 0 ivy, 1 boston_ivy, 2 virginia_creeper","x of the root, m","z, m","metres its runners have come","density of shoots and leaves, 0..2","seed","what it climbs: 0 building, 1 bare rock, 2 stone"],"when":"flora.climb, grow, reset, erase and burning"},
      "flora.moss":{"kind":"channel","for":"engines","holds":["how far moss and lichens have come on rock and buildings there","kind, 0 a mix, else 1 + index: cushion_moss, feather_moss, star_moss, silver_lichen, golden_lichen, reindeer_lichen","damp","shade","side the midday sun does not reach, along x","along z"],"range":[-1,6],"when":"flora.moss, grow, reset and erase"}})J");
    d["presents"] = true;
    d["kinds"] = Json::array();
    for (int k = 0; k < kKinds; ++k) {
      Design look = plant::preset(kIds[k]);
      Json e = Json::object();
      e["id"] = kIds[k], e["archetype"] = look.type, e["height"] = look.get("height");
      d["kinds"].push(e);
    }
    std::vector<std::string> styles;
    for (const auto& st : kStyles) styles.push_back(st.id);
    d["styles"] = Json::list(styles);
    const char* common = R"({"style":"see styles","kind":"one species","weights":"[number per kind] or {kind:weight}","density":"1..10","sward":"least metres between low plants, 0.25..4, default 0.85; less for a closed sward","cluster":"0..10","scale":"percent, default 100","variation":"percent, default 22","seed":"int","avoid_cover":"skip painted ground, default true","shore":"only near water","slope":"max degrees, default 38","min_height":"m","max_height":"m"})";
    Json& o = d["ops"];
    o["reset"] = op_spec("Remove all plants, climbers, turf and moss.", Json());
    o["plant"] = op_spec("Plant at given points.", Json::parse(R"({"points":"[[x,z],...]","kind":"species","size":"metres, optional"})"));
    o["scatter"] = op_spec("Fill an area with a natural, clustered mix. On a planet with land (planet.configure mode real) every plant belongs to a place on the globe, so maps that overlap have the same ones there, but for a strip along their borders.", Json::parse(std::string(R"({"path":"closed [[x,z],...]","circle":"or {x,z,r}","radius":"band along path instead of a closed area",)") + std::string(common).substr(1)));
    o["turf"] = op_spec("Cover ground with grass, asked for by how it looks. It takes the place of what turf was there and does not count as plants. Returns the cover that came of it from above, as a share of the area and of its open cells, what keeps the rest bare in cells, and the reasons when it is less than asked. Blades are drawn about the eye of render.image or present; people, animals and bodies tread them down, and they rise again within seconds, the last of it over hours.",
                        Json::parse(R"J({"path":"closed [[x,z],...]; without an area the whole map","circle":"or {x,z,r}","radius":"band along path instead of a closed area","cover":"share of the ground hidden from above 0..1, default 0.9; 0 takes turf away","height":"metres 0.03..2, default 0.35","dry":"0 green .. 1 straw, default 0.15","flowers":"share seen from above 0..0.3, default 0","fade":"metres over which the edge thins out 0..50, default 1","avoid_cover":"skip painted ground, default true","slope":"max degrees, default 45","min_height":"m","max_height":"m"})J"));
    o["moss"] = op_spec("Let moss and lichens settle on the large stones, bare rock and buildings of an area. They keep to creases, level and shaded parts; lichens take the dry and open ones. Returns how damp and shaded the area is and the cover it carries for good, which flora.grow leads to.",
                        Json::parse(R"J({"path":"closed [[x,z],...]; without an area the whole map","circle":"or {x,z,r}","radius":"band along path instead of a closed area","cover":"how far it has come 0..1, default 0.5; 0 takes it away","kind":"mix|cushion_moss|feather_moss|star_moss|silver_lichen|golden_lichen|reindeer_lichen, default mix"})J"));
    o["climb"] = op_spec("Plant ivy or creepers at the foot of buildings, bare rock or large stones. They hold on by themselves: runners spread over the surface, step across ledges, turn corners and keep clear of windows, doors and roofs. flora.grow lets them come farther.",
                         Json::parse(R"J({"points":"[[x,z],...], each within 2 m of what it is to climb","path":"or closed [[x,z],...] to strew them over","circle":"or {x,z,r}","count":"with an area, 1..400, default 12","kind":"ivy|boston_ivy|virginia_creeper, default ivy; ivy is evergreen, the others redden in autumn and are bare in winter","length":"metres the runners have come, 0.2..20, default 4","density":"of shoots and leaves, 0..2, default 1","seed":"variation"})J"));
    o["forest"] = op_spec("Grow natural woodland in layers: canopy trees of every age compete for room, the undergrowth follows their shade, shrubs line the edges, flowers and grass fill the clearings, waterside trees and reeds follow the shore. Species suit the climate and the height.",
                          Json::parse(R"J({"path":"closed [[x,z],...]","circle":"or {x,z,r}","climate":"equatorial|tropical|desert|subtropical|mediterranean|temperate|boreal|snowy|subarctic|polar; default from planet.state","cover":"wooded share 0..1, default by climate","density":"1..10, undergrowth and clearings, default 5","seed":"int","avoid_cover":"skip painted ground, default true","slope":"max degrees, default 38","min_height":"m","max_height":"m"})J"));
    o["detail"] = op_spec("Read or set how finely plants are modelled. Lower levels keep fewer, larger leaves. Seen from an eye, a plant far away is a sheet of few triangles that shows what is seen of it from that side.",
                          Json::parse(R"J({"level":"0.05..1, or auto: finer when there are few plants (default)","turf":"distances to which blades of turf are drawn, against the usual ones, 0.25..4, default 1","far":"heights of a plant away from which it is such a sheet, 4..1000, default 14; 0 never"})J"));
    o["avenue"] = op_spec("Rows along a line.", Json::parse(R"({"path":"[[x,z],...]","spacing":"metres, default 6","double":"two rows","offset":"row distance from the line","kind":"species"})"));
    o["thin"] = op_spec("Remove a share of plants in an area.", Json::parse(R"({"circle":"{x,z,r}","path":"area","percent":"default 40","filter":"species only"})"));
    o["replace"] = op_spec("Re-draw species and size in an area, keeping positions.", Json::parse(R"({"circle":"{x,z,r}","path":"area","style":"or kind/weights","filter":"species only"})"));
    o["erase"] = op_spec("Remove plants in an area, and climbers, turf and moss unless only one species is asked for.", Json::parse(R"({"circle":"{x,z,r}","path":"area","filter":"species only"})"));
    o["grow"] = op_spec("Advance plant growth over years using shore wetness and temperature, let moss spread or dry up and climbers come farther, and remove fire-scorched plants.", Json::parse(R"({"years":"0..200, default 1"})"));
    o["stats"] = op_spec("Counts per species, the cells and mean cover of turf, and how much of it is trodden down: cells with any, and m2 as if it lay flat; the cells and mean cover of moss; the number of climbers.", Json());
    o["shake"] = op_spec("Knock on trees: the snow on their boughs slides off in a handful of falls, the top first, and the boughs swing up. New snow loads them again. What runs into a stem does the same.", Json::parse(R"J({"x":"m","z":"m","reach":"m about it, default 3"})J"));
    o["look"] = op_spec("Read or change how a species looks: any plant design (broadleaf, conifer, palm, shrub, herb, succulent). Returns every look and the archetype catalogue.",
                        Json::parse(R"J({"kind":"species to change, optional","plant":"preset name or {preset|archetype, params, colors}","reset":"bool: back to the default look"})J"));
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size(), sit(ctx);
    std::vector<Tree> trees = read(ctx);
    if (op == "shake") {
      const double x = a.num("x", (ctx.n - 1) / 2.), z = a.num("z", (ctx.n - 1) / 2.), reach = a.num("reach", 3);
      if (!(reach > 0 && reach <= 1e4)) throw Error("reach is out of range");
      int count = 0;
      for (const Tree& t : trees)
        if (std::hypot(t.x - x, t.z - z) <= reach) count += knock(ctx, t);
      Json r = Json::object();
      r["count"] = count;
      return r;
    }
    if (op == "reset") {
      shaken_.clear();
      write(ctx, {});
      if (Channel* turf = ctx.find("flora.turf")) std::fill(turf->data.begin(), turf->data.end(), 0.f), ctx.touch("flora.turf");
      turf_.trodden.clear();
      clear_moss(ctx, nullptr), clear_climbers(ctx, nullptr);
      return stats(ctx);
    }
    if (op == "stats") return stats(ctx);
    if (op == "turf") return turf_.lay(ctx, a);
    if (op == "climb") return plant_climbers(ctx, a);
    if (op == "moss") return lay_moss(ctx, crowns(trees), a);
    if (op == "look") {
      if (a.has("kind")) {
        int k = kind_of(a.get("kind"));
        if (a.has("plant")) looks_[size_t(k)] = plant::read(a.get("plant"));
        else if (a.flag("reset", false)) looks_[size_t(k)] = plant::preset(kIds[k]);
      }
      Json r = Json::object(), looks = Json::object();
      for (int k = 0; k < kKinds; ++k) looks[kIds[k]] = looks_[size_t(k)].describe();
      r["looks"] = looks;
      r["archetypes"] = plant::describe_archetypes();
      return r;
    }
    if (op == "grow") {
      const double years = a.num("years", 1);
      if (!(years >= 0 && years <= 200)) throw Error("years must be 0..200");
      const Channel *wet = ctx.find("hydro.wetness"), *temp = ctx.find("weather.temperature");
      int burned = scorch(ctx, trees), grown = 0;
      for (Tree& t : trees) {
        const double max_h = typical(t.kind) * 1.25;
        if (t.size >= max_h) continue;
        const size_t k = size_t(ctx.index(t.x, t.z));
        const double w = wet ? wet->data[k] : 0.25;
        const double tc = temp ? temp->data[k] : 15.0;
        const double warm = clamp((tc - 2.0) / 18.0, 0.1, 1.2);
        const double rate = (.04 + .06 * w) * warm;
        const double next = t.size + (max_h - t.size) * (1.0 - std::exp(-rate * years));
        if (next > t.size + 1e-4) t.size = next, ++grown;
      }
      if (burned || grown) write(ctx, trees);
      grow_moss(ctx, crowns(trees), years);
      grown += grow_climbers(ctx, years);
      Json r = stats(ctx);
      r["grown"] = grown, r["burned"] = burned;
      return r;
    }
    if (op == "detail") {
      const double beyond = a.num("far", far_);
      if (!(beyond == 0 || (beyond >= 4 && beyond <= 1000))) throw Error("far must be 0 or 4..1000");
      if (a.has("level")) {
        const Json& l = a.get("level");
        if (l.is_number() && l.number() >= .05 && l.number() <= 1) detail_ = l.number();
        else if (!l.is_number() && l.string() == "auto") detail_ = 0;
        else throw Error("level must be 0.05..1 or auto");
      }
      if (a.has("turf")) {
        const double far = a.num("turf", 1);
        if (!(far >= .25 && far <= 4)) throw Error("turf must be 0.25..4");
        turf_.reach = far;
      }
      far_ = beyond;
      Json r = Json::object();
      r["turf"] = turf_.reach, r["far"] = far_;
      r["level"] = detail_ > 0 ? Json(detail_) : Json(std::string("auto"));
      r["detail"] = detail(trees.size());
      return r;
    }
    Options o = read_options(a, ctx.seed);
    int count = 0, blocked = 0;
    if (op == "thin" || op == "replace" || op == "erase") {
      std::vector<uint8_t> chosen(size_t(ctx.n) * ctx.n, 0);
      const std::vector<Area> area = read_area(ctx.n, a, 4);
      for (const Area& c : area) chosen[c.k] = 1;
      if (op == "erase" && o.filter < 0) Turf::clear(ctx, area), clear_moss(ctx, &area), clear_climbers(ctx, &area);
      Rng random(o.seed);
      std::vector<Tree> out;
      for (const Tree& t : trees) {
        if (!chosen[ctx.index(t.x, t.z)] || (o.filter >= 0 && o.filter != t.kind) || (op == "thin" && random() * 100 >= o.percent)) {
          out.push_back(t);
          continue;
        }
        if (op == "replace") out.push_back(draw(o, random, t.x, t.z));
        ++count;
      }
      write(ctx, out);
    } else if (op == "forest") {
      std::string climate = forest(ctx, trees, read_area(ctx.n, a, 4), o, a, count, blocked);
      write(ctx, trees);
      Json r = stats(ctx);
      r["changed"] = count, r["blocked"] = blocked, r["climate"] = climate;
      return r;
    } else if (op == "plant" || op == "avenue" || op == "scatter") {
      std::vector<Area> cells;
      std::vector<Vec2> direct;
      if (op == "plant") {
        direct = read_path(a.get("points"));
      } else if (op == "avenue") {
        direct = rows(read_path(a.get("path")), o);
      } else cells = read_area(ctx.n, a, 4);
      grow(ctx, trees, cells, direct, o, op == "scatter" && !a.has("radius"), a.num("size", 0), count, blocked);
      write(ctx, trees);
    } else throw Error("flora has no op '" + op + "'");
    Json r = stats(ctx);
    r["changed"] = count;
    r["blocked"] = blocked;
    return r;
  }

  bool tick(Context& ctx, double dt) override {
    sit(ctx);
    const bool rising = turf_.trodden.tick(ctx, dt);
    shed(ctx, dt);
    fire_clock_ += dt;
    if (fire_clock_ < 1.0) return rising;
    fire_clock_ = 0;
    auto it = ctx.records.find("fire.fires");
    if (it == ctx.records.end() || !it->second.size()) return rising;
    std::vector<Tree> trees = read(ctx);
    if (scorch(ctx, trees) > 0) {
      write(ctx, trees);
      return true;
    }
    return rising;
  }

  void present(Context& ctx, Scene& scene) override {
    sit(ctx);
    turf_.present(ctx, scene);
    std::vector<Tree> trees = read(ctx);
    if (trees.empty()) return;
    // Seasons: broadleaf trees turn in autumn and stand bare in winter; snow
    // lying on the ground whitens what stands in it.
    std::string season;
    double wind = 1.5;
    auto ws = ctx.records.find("weather.state");
    if (ws != ctx.records.end() && ws->second.is_object()) season = ws->second.text("season", ""), wind = ws->second.num("wind_speed", wind);
    // Grown forms: a few variants per species, each as sapling, grown and
    // ancient tree; a plant picks one by its position and its size.
    struct Grown {
      std::string name;
      double height = 0;
      std::shared_ptr<const Skin> skin;
      std::shared_ptr<const Mesh> whole;
      bool shown = false;
      std::vector<uint8_t> sides = std::vector<uint8_t>(size_t(plant::kSides * plant::kSides), 0);  // stand-ins: 1 in use, 2 not worth it
    };
    std::map<int, Grown> grown, white;  // white: under snow, with what lies on the boughs
    const double fine = detail(trees.size());
    auto form = [&](const Tree& t) { return form_of(t); };
    for (const Tree& t : trees) {
      int f = form(t);
      Grown& g = grown[f];
      if (g.height > 0) continue;
      const Design look = aged(t);
      const int stage = f % 3;
      const plant::Form how = drawn(look, stage, fine, season);
      g.whole = plant::cached(look, uint32_t(f / 3 % int(kVariants)), how);
      static const char* const kStage[] = {".young", "", ".old"};
      g.name = std::string("flora.") + kIds[t.kind] + "." + std::to_string(f / 3 % int(kVariants)) + kStage[stage];
      g.skin = g.whole->skin, g.height = look.get("height");
    }
    const auto add = [&scene](const Mesh& from, const std::string& name) {
      Mesh m = from;
      m.name = name, m.material = {.72f, 0, .18f, .28f};  // waxy foliage and bark
      scene.add(std::move(m));
    };
    // Plants sway with the wind: calm air, a breeze or a gale.
    const char* air = wind < 3 ? "calm" : wind < 10 ? "breeze" : "gale";
    const double seconds = ctx.clock.t / std::max(1e-6, ctx.clock.scale);
    const Gusts gusts(ws != ctx.records.end() ? ws->second : Json());
    const Channel *snow = ctx.find("weather.snow"), *flow = ctx.find("weather.wind");
    // Boughs hold more than the ground shows: they are full at a hand's breadth.
    auto snow_on = [&](const Tree& t) { return snow && snow->n == ctx.n ? clamp((snow->data[size_t(ctx.index(t.x, t.z))] - .01) / .1, 0, 1) : 0; };
    size_t loaded = 0;
    for (const Tree& t : trees) loaded += snow_on(t) > 0 && plant::bears_snow(aged(t));
    for (const Tree& t : trees) {
      if (ctx.depth(t.x, t.z) > .2) continue;
      const double seed = chance_of(t), frac = seed - std::floor(seed);
      double width = .89 + .22 * std::fabs(std::fmod(seed * 31, 1.0)), tint = .92 + .15 * std::fabs(std::fmod(seed * 13, 1.0));
      // Far off, or in a great wood without an eye, the colour has to do.
      const double full = snow_on(t);
      const bool laden = full > 0 && grown[form(t)].skin && plant::bears_snow(aged(t)) && (scene.has_eye ? std::hypot(t.x - scene.eye[0], t.z - scene.eye[2]) < kNear : loaded <= 60);
      if (laden && !white.count(form(t))) {
        const int f = form(t);
        const Design look = aged(t);
        const auto made = plant::laden(look, uint32_t(f / 3 % int(kVariants)), drawn(look, f % 3, fine, season));
        Grown& w = white[f];
        w = grown[f], w.name += ".laden", w.skin = made->plant->skin;
        Mesh m = *made->plant, load = *made->snow;
        m.name = w.name, m.material = {.72f, 0, .18f, .28f}, load.name = w.name + ".snow";
        scene.add(std::move(m)), scene.add(std::move(load));
      }
      Grown& g = laden ? white[form(t)] : grown[form(t)];
      double s = t.size / std::max(.01, g.height);
      Instance in;
      in.x = float(t.x), in.y = float(ctx.height(t.x, t.z)), in.z = float(t.z);
      in.yaw = float(turn_of(t));
      in.sx = in.sz = float(s * width), in.sy = float(s);
      in.r = in.g = float(tint), in.b = float(1.05 - tint * .1);
      if (g.skin) in.clip = g.skin->clip(air), in.time = float(seconds + frac * 9);
      if (g.skin && flow && flow->n == ctx.n) {
        // Gusts run through the stand; each plant gives way in its own time.
        const float* v = flow->cell(ctx.index(t.x, t.z));
        const double speed = std::hypot(v[0], v[1]), own = std::fabs(std::fmod(seed * 7, 1.0));
        const double load = g.skin->give * (.82 + .36 * own) * .2 * speed * speed / (144 + speed * speed) * gusts.bend(t.x, t.z, .9 + .45 * std::sqrt(t.size), .035 * (own - .5));
        const double aside = t.size * load / (1 + std::fabs(load)) / std::max(1e-6, speed);
        in.lean_x = float(v[0] * aside), in.lean_z = float(v[1] * aside);
      }
      if (snow && snow->n == ctx.n) {
        const float w = float(clamp(snow->data[size_t(ctx.index(t.x, t.z))] * 20, 0, laden ? .25 : .7));
        in.r += (1.5f - in.r) * w, in.g += (1.5f - in.g) * w, in.b += (1.6f - in.b) * w;
      }
      if (laden) {
        auto mix = std::make_shared<std::vector<float>>(size_t(plant::kFalls), float(1 - full));
        const auto at = shaken_.find(key(t));
        if (at != shaken_.end())
          for (int k = 0; k < plant::kFalls; ++k) (*mix)[size_t(k)] = float(1 - full * (1 - at->second.off(k)));
        in.mix = mix;
        Instance load = in;
        load.r = load.g = load.b = 1;
        scene.instances[g.name + ".snow"].push_back(load);
      }
      // Far away a sheet with what is seen of it from here will do.
      const V3 off = scene.has_eye ? V3{scene.eye[0] - t.x, scene.eye[1] - in.y - t.size / 2, scene.eye[2] - t.z} : V3{};
      if (scene.has_eye && far_ > 0 && !laden && len(off) > far_ * t.size) {
        const double c = std::cos(in.yaw), s2 = std::sin(in.yaw);
        const int side = plant::side_of({c * off.x - s2 * off.z, off.y, s2 * off.x + c * off.z});
        const std::string name = g.name + ".far" + std::to_string(side);
        uint8_t& use = g.sides[size_t(side)];
        if (!use) {
          const auto sheet = plant::stand_in(g.whole, side);
          use = sheet->indices.size() * 2 < g.whole->indices.size() ? 1 : 2;
          if (use == 1) {
            add(*sheet, name);
          }
        }
        if (use == 1) {
          in.clip = -1, in.time = 0;
          scene.instances[name].push_back(in);
          continue;
        }
      }
      if (!laden && !g.shown) add(*g.whole, g.name), g.shown = true;
      scene.instances[g.name].push_back(in);
    }
  }

  Json save(const Context&) const override {
    Json s = Json::object(), looks = Json::object();
    for (int k = 0; k < kKinds; ++k)
      if (looks_[size_t(k)].key() != plant::preset(kIds[k]).key()) looks[kIds[k]] = looks_[size_t(k)].describe();
    s["looks"] = looks;
    s["detail"] = detail_, s["far"] = far_;
    s["turf_reach"] = turf_.reach;
    s["trodden"] = turf_.trodden.save();
    Json shaken = Json::array();
    for (const auto& [k, e] : shaken_) shaken.push(Json::list(std::vector<double>{double(k.first), double(k.second), e.age, e.bare, double(e.seed)}));
    s["shaken"] = shaken, s["shed"] = shed_, s["game"] = game_;
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    turf_.trodden.load(s.get("trodden"), ctx.n);
    shaken_.clear(), shed_ = s.num("shed", 0), game_ = s.num("game", -1);
    for (const Json& e : s.get("shaken").items())
      if (e.size() == 5) shaken_[{int(e[0].number()), int(e[1].number())}] = {e[2].number(), e[3].number(), uint32_t(e[4].number())};
    detail_ = clamp(s.num("detail", 0), 0, 1), far_ = clamp(s.num("far", 14), 0, 1000);
    turf_.reach = clamp(s.num("turf_reach", 1), .25, 4);
    for (int k = 0; k < kKinds; ++k) {
      const Json& l = s.get("looks").get(kIds[k]);
      looks_[size_t(k)] = l.is_object() ? plant::read(l) : plant::preset(kIds[k]);
    }
  }

 private:
  Turf turf_;
  std::vector<uint8_t> bare_;
  std::vector<Design> looks_ = [] {
    std::vector<Design> v;
    for (const char* id : kIds) v.push_back(plant::preset(id));
    return v;
  }();
  double far_ = 14;    // heights away from which a stand-in is shown; 0 never
  double detail_ = 0;  // 0: by the number of plants

  static constexpr double kNear = 70;  // metres to which snow on boughs is modelled
  // A tree that lost the snow on its boughs, by its place in centimetres.
  struct Shaken {
    double age = 0;   // seconds since the knock
    double bare = 1;  // 1 just now .. 0 loaded anew
    uint32_t seed = 0;
    double off(int fall) const { return plant::slid(age - plant::fall_begins(fall, seed)) * bare; }
  };
  std::map<std::pair<int, int>, Shaken> shaken_;
  double shed_ = 0, game_ = -1;
  static std::pair<int, int> key(const Tree& t) { return {int(std::lround(t.x * 100)), int(std::lround(t.z * 100))}; }
  int form_of(const Tree& t) const {
    const uint32_t v = seat_ ? own(t, 1) % kVariants : uint32_t(std::fabs(std::sin(t.x * 12.9898 + t.z * 78.233) * 43758.5453)) % kVariants;
    const double share = t.size / std::max(.01, typical(t.kind));
    const int stage = !plant::ages(looks_[size_t(t.kind)]) ? 1 : share < .55 ? 0 : share > 1.22 ? 2 : 1;
    return (t.kind * int(kVariants) + int(v)) * 3 + stage;
  }
  Design aged(const Tree& t) const {
    Design look = looks_[size_t(t.kind)];
    const int stage = form_of(t) % 3;
    if (stage != 1) look.values["age"] = stage ? std::max(.9, look.get("age")) : std::min(.12, look.get("age"));
    return look;
  }
  static plant::Form drawn(const Design& look, int stage, double fine, const std::string& season) {
    plant::Form how;
    how.detail = stage ? fine : fine * .5;  // small plants need less
    if (plant::seasonal(look)) how.bare = season == "winter", how.autumn = season == "autumn";
    return how;
  }
  // A number of the plant's own, from where it stands: on a planet with land
  // that is a place on the globe, so that it looks the same on every map.
  uint32_t own(const Tree& t, uint32_t salt) const {
    const V3 at = seat_->under(t.x - middle_, t.z - middle_) * (seat_->radius * 2);
    return stir(uint32_t(int64_t(std::floor(at.x))) + stir(uint32_t(int64_t(std::floor(at.y))) + stir(uint32_t(int64_t(std::floor(at.z))) + salt)));
  }
  double chance_of(const Tree& t) const { return seat_ ? own(t, 0) / 65536. : std::sin(t.x * 32.67 + t.z * 91.33 + t.kind) * 4709.22; }
  double turn_of(const Tree& t) const {
    const double seed = chance_of(t);
    // The heading turns the map, not the plant.
    return (seed - std::floor(seed)) * 2 * M_PI + (seat_ ? std::atan2(dot(seat_->x, north_), dot(seat_->z, north_)) : 0);
  }
  std::optional<Seat> seat_;  // of the map on a planet with land
  V3 north_;                  // on it, where the map lies
  double middle_ = 0;
  void sit(const Context& ctx) {
    seat_ = seat_of(ctx), middle_ = (ctx.n - 1) / 2.;
    if (seat_) north_ = V3{0, 1, 0} - seat_->up * seat_->up.y;
  }
  // True when there was snow to come down.
  bool knock(const Context& ctx, const Tree& t) {
    const Channel* snow = ctx.find("weather.snow");
    if (!snow || snow->data[size_t(ctx.index(t.x, t.z))] < .02f || !plant::bears_snow(aged(t))) return false;
    const auto at = shaken_.find(key(t));
    if (at != shaken_.end() && at->second.bare > .5) return false;
    shaken_[key(t)] = {0, 1, stir(uint32_t(key(t).first) * 31u + uint32_t(key(t).second))};
    return true;
  }
  // Knocks from what runs into a stem, what falls meanwhile, and new snow.
  void shed(Context& ctx, double dt) {
    ctx.records.erase("flora.shed");
    const double hours = game_ < 0 ? 0 : clamp((ctx.clock.t - game_) / 3600, 0, 240);
    game_ = ctx.clock.t;
    const Channel* snow = ctx.find("weather.snow");
    if (!snow || std::none_of(snow->data.begin(), snow->data.end(), [](float v) { return v > .02f; })) {
      shaken_.clear();
      return;
    }
    const auto poses = ctx.tables.find("physics.poses");
    std::vector<Tree> trees;
    if (poses != ctx.tables.end() && poses->second.comps == 15) {
      const auto& p = poses->second.data;
      for (size_t i = 0; i + 14 < p.size(); i += 15) {
        if (std::hypot(p[i + 8], p[i + 10]) < 1.5) continue;
        if (trees.empty()) trees = read(ctx);
        for (const Tree& t : trees)
          if (std::hypot(p[i + 1] - t.x, p[i + 3] - t.z) < .5 + .02 * t.size && p[i + 2] < ctx.height(t.x, t.z) + .4 * t.size) knock(ctx, t);
      }
    }
    if (shaken_.empty()) return;
    const Json& air = ctx.record("weather.state");
    const double laid = air.flag("snowing", false) ? air.num("mm_per_hour", 0) * hours / 8 : 0;  // 8 mm of water load a bough anew
    Json rows = Json::array();
    for (auto it = shaken_.begin(); it != shaken_.end();) {
      Shaken& e = it->second;
      const double was = e.age;
      e.age += dt;
      if (e.age > 3) e.bare -= laid;
      bool begins = false;
      for (int k = 0; k < plant::kFalls; ++k) begins |= was < plant::fall_begins(k, e.seed) && e.age >= plant::fall_begins(k, e.seed);
      if (begins) {
        if (trees.empty()) trees = read(ctx);
        const auto t = std::find_if(trees.begin(), trees.end(), [&](const Tree& q) { return key(q) == it->first; });
        if (t != trees.end()) {
          const Design look = aged(*t);
          const int f = form_of(*t);
          const auto made = plant::laden(look, uint32_t(f / 3 % int(kVariants)), drawn(look, f % 3, detail(trees.size()), air.text("season", "")));
          const double s = t->size / std::max(.01, look.get("height")), yaw = turn_of(*t), full = clamp((snow->data[size_t(ctx.index(t->x, t->z))] - .01) / .1, 0, 1);
          for (int k = 0; k < plant::kFalls; ++k) {
            if (!(was < plant::fall_begins(k, e.seed) && e.age >= plant::fall_begins(k, e.seed))) continue;
            // The largest of them stand for all that let go together.
            std::vector<const plant::Laden::Load*> all;
            for (const auto& l : made->loads)
              if (l.fall == k && l.load >= .3) all.push_back(&l);
            std::sort(all.begin(), all.end(), [](const auto* p, const auto* q) { return p->length * p->load > q->length * q->load; });
            for (size_t i = 0; i < std::min<size_t>(4, all.size()); ++i) {
              const auto& l = *all[i];
              const double c = std::cos(yaw), n = std::sin(yaw), way = l.way + yaw;
              rows.push(Json::list(std::vector<double>{++shed_, t->x + (l.at.x * c + l.at.z * n) * s, ctx.height(t->x, t->z) + l.at.y * s, t->z + (l.at.z * c - l.at.x * n) * s, std::atan2(std::cos(way), std::sin(way)), l.length * s, l.load * full}));
            }
          }
        }
      }
      if (e.bare <= 0) it = shaken_.erase(it);
      else ++it;
    }
    if (rows.size()) ctx.records["flora.shed"] = rows;
  }
  double fire_clock_ = 0;
  static int scorch(Context& ctx, std::vector<Tree>& trees) {
    auto it = ctx.records.find("fire.fires");
    if (it == ctx.records.end() || !it->second.size()) return 0;
    struct Heat { double x, z, r2; };
    std::vector<Heat> hot;
    for (const Json& f : it->second.items()) {
      if (f.num("out", -1) >= 0) continue;
      const double kw = f.num("kw", 0), rad = f.num("radius", 0.5);
      if (kw < 20) continue;
      const double reach = rad + clamp(std::sqrt(kw) * .12, 1.0, 8.0);
      hot.push_back({f.num("x", 0), f.num("z", 0), reach * reach});
    }
    if (hot.empty()) return 0;
    for (const Heat& h : hot) Turf::burn(ctx, h.x, h.z, std::sqrt(h.r2)), burn_climbers(ctx, h.x, h.z, std::sqrt(h.r2));
    std::vector<Tree> kept;
    kept.reserve(trees.size());
    int burned = 0;
    for (const Tree& t : trees) {
      bool hit = false;
      for (const Heat& h : hot) {
        const double dx = t.x - h.x, dz = t.z - h.z;
        if (dx * dx + dz * dz <= h.r2) { hit = true; break; }
      }
      if (hit) ++burned;
      else kept.push_back(t);
    }
    if (burned) trees.swap(kept);
    return burned;
  }
  double detail(size_t plants) const { return detail_ > 0 ? detail_ : clamp(std::pow(60.0 / double(std::max<size_t>(plants, 1)), .42), .12, 1); }
  // Canopy plants keep wide spacing from each other.
  bool upper(int kind) const {
    const std::string& t = looks_[size_t(kind)].type;
    return t == "broadleaf" || t == "conifer" || t == "palm";
  }
  // Half the width of a plant's crown.
  double crown(int kind, double size) const {
    const Design& d = looks_[size_t(kind)];
    const char* width = d.type == "broadleaf" ? "crown_width" : d.type == "conifer" || d.type == "shrub" ? "width" : d.type == "palm" ? "frond_length" : "";
    return size * (*width ? d.get(width) : .5) * (d.type == "palm" ? .9 : .5);
  }
  std::vector<Crown> crowns(const std::vector<Tree>& trees) const {
    std::vector<Crown> out;
    for (const Tree& t : trees)
      if (upper(t.kind)) out.push_back({t.x, t.z, crown(t.kind, t.size)});
    return out;
  }
  double typical(int kind) const { return looks_[size_t(kind)].get("height"); }
  static std::vector<Tree> read(Context& ctx) {
    std::vector<Tree> out;
    for (const auto& t : ctx.record("flora.instances").items())
      out.push_back({std::clamp(int(t[0].number()), 0, kKinds - 1), t[1].number(), t[2].number(), t[3].number()});
    return out;
  }
  static void write(Context& ctx, const std::vector<Tree>& trees) {
    Json list = Json::array();
    for (const Tree& t : trees) {
      Json e = Json::array();
      e.push(t.kind), e.push(std::round(t.x * 1000) / 1000), e.push(std::round(t.z * 1000) / 1000), e.push(std::round(t.size * 1000) / 1000);
      list.push(e);
    }
    ctx.records["flora.instances"] = list;
    ctx.touch("flora.instances");
  }

  Tree draw(const Options& o, Rng& random, double x, double z) const {
    double total = 0;
    for (double w : o.weights) total += w;
    double pick = random() * total;
    int kind = 0;
    for (; kind < kKinds - 1; ++kind)
      if ((pick -= o.weights[kind]) < 0) break;
    double size = typical(kind) * o.scale / 100 * (1 + (random() * 2 - 1) * o.variation / 100);
    return {kind, x, z, size};
  }

  static std::vector<Vec2> rows(const std::vector<Vec2>& path, const Options& o) {
    std::vector<Vec2> out;
    double left = 0;
    for (size_t i = 1; i < path.size(); ++i) {
      const Vec2& a = path[i - 1];
      double dx = path[i].x - a.x, dz = path[i].z - a.z, len = std::hypot(dx, dz);
      if (!len) continue;
      while (left <= len) {
        for (double side : o.twin ? std::vector<double>{-o.offset, o.offset} : std::vector<double>{0})
          out.push_back({a.x + (dx * left - dz * side) / len, a.z + (dz * left + dx * side) / len});
        left += o.spacing;
      }
      left -= len;
    }
    return out;
  }

  bool site(Context& ctx, double x, double z, const Options& o) {
    const int n = ctx.n;
    if (x < 1 || z < 1 || x > n - 2 || z > n - 2) return false;
    int k = ctx.index(x, z);
    const Channel* hc = ctx.find("terrain.height");
    const Channel* dc = ctx.find("hydro.depth");
    const Channel* cc = ctx.find("terrain.cover");
    if (dc && dc->data[k] > .04f) return false;
    if (hc) {
      const auto& h = hc->data;
      if (h[k] < o.min || h[k] > o.max) return false;
      if (std::hypot(h[k + 1] - h[k - 1], h[k + n] - h[k - n]) > 2 * std::tan(o.slope * M_PI / 180)) return false;
    }
    if (o.avoid && cc && cc->cell(k)[3] > 80 / 255.f) return false;
    auto it = ctx.records.find("settlement.sites");
    if (it != ctx.records.end())
      for (const auto& b : it->second.items())
        if (occupies(b, x, z, .3)) return false;
    if (!bare_.empty() && bare_[size_t(k)]) return false;
    if (!o.shore) return true;
    if (!dc) return false;
    for (int j = -4; j <= 4; ++j)
      for (int i = -4; i <= 4; ++i)
        if (i * i + j * j <= 16 && dc->data[ctx.index(x + i, z + j)] > .04f) return true;
    return false;
  }

  void mark_bare(Context& ctx) {
    // Cells under roads and large stones stay bare.
    bare_.clear();
    auto stones = ctx.records.find("stone.instances");
    if (stones != ctx.records.end())
      for (const auto& s : stones->second.items()) {
        if (s[3].number() < .5) continue;
        if (bare_.empty()) bare_.assign(size_t(ctx.n) * ctx.n, 0);
        const double x = s[1].number(), z = s[2].number(), r = s[3].number() * .5;
        for (const Area& a : fill_band(ctx.n, {{x, z}}, r)) bare_[size_t(a.k)] = 1;
        bare_[size_t(ctx.index(x, z))] = 1;
      }
    auto rs = ctx.records.find("settlement.roads");
    if (rs != ctx.records.end() && rs->second.size()) {
      bare_.resize(size_t(ctx.n) * ctx.n, 0);
      for (const auto& r : rs->second.items())
        for (const Area& a : fill_band(ctx.n, read_path(r.get("path")), r.num("width", 4) / 2 + .6)) bare_[size_t(a.k)] = 1;
    }
  }

  static int pick(const std::vector<std::pair<const char*, double>>& mix, double u) {
    double total = 0;
    for (const auto& m : mix) total += m.second;
    u *= total;
    for (const auto& m : mix)
      if ((u -= m.second) < 0) return kind_of(Json(std::string(m.first)));
    return kind_of(Json(std::string(mix.back().first)));
  }

  // Natural woodland. Standing plants stay and take part in the competition.
  std::string forest(Context& ctx, std::vector<Tree>& trees, const std::vector<Area>& cells, Options o, const Json& a, int& count, int& blocked) {
    std::string climate = a.text("climate", "");
    auto ps = ctx.records.find("planet.state");
    if (climate.empty()) climate = ps != ctx.records.end() && ps->second.is_object() ? ps->second.text("climate", "temperate") : "temperate";
    const Biome* biome = nullptr;
    for (const Biome& b : kBiomes)
      for (const char* c : b.climates)
        if (climate == c) biome = &b;
    if (!biome) throw Error("unknown climate '" + climate + "'");
    const double cover = clamp(a.num("cover", biome->cover), 0, 1), lush = clamp(a.num("density", 5), 1, 10) / 5;
    o.shore = false;
    mark_bare(ctx);
    const int n = ctx.n;
    const Channel* dc = ctx.find("hydro.depth");
    auto water = [&](double x, double z, int reach) {
      if (!dc) return false;
      for (int j = -reach; j <= reach; j += 2)
        for (int i = -reach; i <= reach; i += 2) {
          double px = x + i, pz = z + j;
          if (px >= 0 && pz >= 0 && px <= n - 1 && pz <= n - 1 && dc->data[size_t(ctx.index(px, pz))] > .04f) return true;
        }
      return false;
    };
    auto field = [&](double x, double z, double size, double salt) {  // smooth noise, 0..1
      V3 p{x / size + o.seed * .37 + salt, salt * 3.1, z / size - o.seed * .61};
      if (seat_) p = seat_->under(x - middle_, z - middle_) * (seat_->radius / size) + V3{o.seed * .37 + salt, salt * 3.1, -(o.seed * .61)};
      double v = noise3(p) * .62 + noise3(p * 2.07 + V3{5, 9, 2}) * .27 + noise3(p * 4.3) * .11;
      return clamp((v - .5) * 1.7 + .5, 0, 1);
    };
    // Woodland where the field is below the wooded share; the rest is open.
    auto wood = [&](double x, double z) { return clamp((cover * 1.12 - .06 - field(x, z, 26, 1)) * 6 + .5, 0, 1); };
    double lo = 1e9, hi = -1e9;
    if (seat_) lo = ps->second.num("mean_sea_level", 0), hi = lo + .4 * ps->second.num("relief", 1);  // the same on every map
    else for (const Area& c : cells) lo = std::min(lo, double(ctx.height(c.x, c.z))), hi = std::max(hi, double(ctx.height(c.x, c.z)));
    const std::vector<Spot> ground = spots(n, cells, seat_);
    auto stream = [&](const Spot& c, uint32_t salt) { return Rng((c.id * 0x9e3779b1u) ^ (o.seed * 16777619u) ^ (salt * 0x85ebca6bu)); };

    // Canopy: more seedlings than there is room for; the widest crowns win.
    struct Candidate {
      Tree t;
      double r;
      bool edge;
      const Spot* spot;
    };
    std::vector<Candidate> canopy;
    for (const Spot& c : ground) {
      Rng r = stream(c, 1);
      for (int skip = 0; skip < 3; ++skip) r();
      if (r() > .34) continue;
      const double jx = (r() - .5) * .9, jz = (r() - .5) * .9;
      const auto [x, z] = c.place(jx, jz);
      const double w = wood(x, z);
      const bool bank = water(x, z, 5);
      const bool lone = !bank && r() < .012 * cover;  // a tree standing by itself
      if (!lone && !(bank && r() < .3 * cover) && r() > std::pow(w, .65)) continue;
      if (!lone && !bank && w < .14) continue;
      double up = hi - lo > 4 ? (ctx.height(x, z) - lo) / (hi - lo) : .3;
      const bool high = field(x, z, 18, 7) * .5 + up * .8 > .78;
      // Species gather in groves.
      double taste = clamp(field(x, z, 34, 13) * .75 + r() * .25, 0, .9999);
      int kind = pick(bank && r() < .6 ? biome->shore : high ? biome->high : biome->low, taste);
      double life = r(), grow = r();
      double share = life < .2 ? .28 + .26 * grow : life > .94 ? 1.24 + .2 * grow : .72 + .42 * grow;
      double size = typical(kind) * share * o.scale / 100;
      canopy.push_back({{kind, x, z, size}, crown(kind, size), w < .75, &c});
    }
    std::stable_sort(canopy.begin(), canopy.end(), [](const Candidate& p, const Candidate& q) { return p.r > q.r; });
    std::vector<Tree> all = trees;
    std::unordered_map<int, std::vector<size_t>> grid;
    auto key = [](double x, double z) { return int(std::floor(z / 6)) * 8192 + int(std::floor(x / 6)); };
    for (size_t i = 0; i < all.size(); ++i) grid[key(all[i].x, all[i].z)].push_back(i);
    std::vector<float> shade(size_t(n) * n, 0.f);
    auto cast = [&](const Tree& t) {
      if (!upper(t.kind)) return;
      double r = crown(t.kind, t.size) * 1.3;
      for (int z = std::max(0, int(t.z - r)); z <= std::min(n - 1, int(t.z + r) + 1); ++z)
        for (int x = std::max(0, int(t.x - r)); x <= std::min(n - 1, int(t.x + r) + 1); ++x) {
          double q = std::hypot(x - t.x, z - t.z) / r;
          float& s = shade[size_t(z) * n + x];
          if (q < 1) s = std::min(1.f, s + float(.8 * (1 - q * q)));
        }
    };
    for (const Tree& t : trees) cast(t);
    // `gap` gives the least distance to a neighbour.
    auto settle = [&](const Tree& t, auto gap) {
      if (all.size() >= kLimit) return false;
      if (!site(ctx, t.x, t.z, o)) { ++blocked; return false; }
      const int k = key(t.x, t.z);
      for (int j = -3; j <= 3; ++j)
        for (int i = -3; i <= 3; ++i) {
          auto it = grid.find(k + j * 8192 + i);
          if (it == grid.end()) continue;
          for (size_t q : it->second) {
            double g = gap(all[q]);
            if ((t.x - all[q].x) * (t.x - all[q].x) + (t.z - all[q].z) * (t.z - all[q].z) < g * g) return false;
          }
        }
      grid[k].push_back(all.size());
      all.push_back(t), ++count;
      return true;
    };
    std::vector<Candidate> stand;
    for (const Candidate& c : canopy) {
      bool kept = settle(c.t, [&](const Tree& b) {
        if (!upper(c.t.kind)) return (c.r + crown(b.kind, b.size)) * 2.2;  // dry ground feeds few
        if (!upper(b.kind)) return .8;
        // Crowns mesh inside a wood and stand freer at its edge.
        return std::max(1.4, (c.r + crown(b.kind, b.size)) * (c.edge ? .82 : .64));
      });
      if (kept) cast(c.t), stand.push_back(c);
    }
    auto small = [&](int kind, double x, double z, double share, double room) {
      Tree t{kind, x, z, typical(kind) * share * o.scale / 100};
      const double own = crown(kind, t.size);
      settle(t, [&](const Tree& b) { return upper(b.kind) ? .35 + b.size * .035 : (own + crown(b.kind, b.size)) * room; });
    };
    // Companions at the foot of the trees.
    for (const Candidate& c : stand) {
      Rng r(seat_ ? stream(*c.spot, 3) : Rng(uint32_t(c.t.x * 731) * 2654435761u ^ uint32_t(c.t.z * 977) ^ o.seed));
      for (int skip = 0; skip < 3; ++skip) r();
      const int tries = int(lush * (c.edge ? 3 : 2) + r());
      for (int i = 0; i < tries; ++i) {
        double az = r() * 6.2831853, out = c.r * (.25 + .95 * r()), u = r(), g = r();
        small(pick(c.edge ? biome->edge : biome->under, u), c.t.x + (std::sin(az) * c.spot->ex - std::cos(az) * c.spot->ez) * out, c.t.z + (std::sin(az) * c.spot->ez + std::cos(az) * c.spot->ex) * out, .65 + .6 * g, .7);
      }
    }
    // Banks, clearings and the forest floor.
    for (const Spot& c : ground) {
      Rng r = stream(c, 2);
      for (int skip = 0; skip < 3; ++skip) r();
      const double jx = (r() - .5) * .9, jz = (r() - .5) * .9;
      const auto [x, z] = c.place(jx, jz);
      const double u = r(), g = r(), chance = r();
      const double dark = shade[size_t(ctx.index(x, z))], patch = field(x, z, 9, 21);
      if (water(x, z, 2)) {
        if (chance < .3 * lush * patch * cover * 1.6) small(kind_of(Json(std::string("reed"))), x, z, .7 + .5 * g, .5);
      } else if (dark > .35) {
        if (chance < .05 * lush * patch) small(pick(biome->under, u), x, z, .6 + .5 * g, .7);
      } else if (chance < .24 * lush * std::max(0.0, patch - .25) * std::min(1.0, cover * 3)) {
        // Flowers keep to their own drifts.
        small(pick(biome->open, clamp(field(x, z, 7, 33) * .7 + u * .3, 0, .9999)), x, z, .7 + .6 * g, .62);
      }
    }
    if (all.size() >= kLimit) ctx.notes.push_back("flora limit reached (" + std::to_string(kLimit) + ")");
    trees = std::move(all);
    return climate;
  }

  // Each call keeps the existing plants and only adds; per-cell random
  // streams keep already painted areas stable as an area grows.
  void grow(Context& ctx, std::vector<Tree>& trees, const std::vector<Area>& area, const std::vector<Vec2>& direct, const Options& o,
            bool shuffle, double fixed_size, int& count, int& blocked) {
    mark_bare(ctx);
    std::unordered_map<int, std::vector<size_t>> grid;
    auto key = [](double x, double z) { return int(std::floor(z / 5)) * 4096 + int(std::floor(x / 5)); };
    for (size_t i = 0; i < trees.size(); ++i) grid[key(trees[i].x, trees[i].z)].push_back(i);
    Rng random(o.seed);
    std::vector<Spot> cells = spots(ctx.n, area, seat_);
    if (shuffle && !seat_)
      for (size_t i = cells.size(); i > 1; --i) std::swap(cells[i - 1], cells[size_t(random() * i)]);
    bool is_direct = !direct.empty();
    // A sward offers more than one place to a cell.
    const size_t passes = !is_direct && o.sward < .85 ? size_t(std::ceil(1 / (o.sward * o.sward))) : 1;
    size_t total = is_direct ? direct.size() : cells.size() * passes;
    for (size_t i = 0; i < total; ++i) {
      const size_t c = is_direct ? i : i % cells.size(), pass = is_direct ? 0 : i / cells.size();
      if (trees.size() >= kLimit) {
        ctx.notes.push_back("flora limit reached (" + std::to_string(kLimit) + ")");
        break;
      }
      double x, z;
      Rng cell_rng(is_direct ? 0 : uint32_t(cells[c].id * 0x9e3779b1u) ^ (o.seed * 16777619u) ^ uint32_t(pass * 0x85ebca6bu));
      Rng& draw_rng = is_direct ? random : cell_rng;
      if (is_direct) x = direct[c].x, z = direct[c].z;
      else {
        double jitter = passes > 1 ? .5 : std::min(.42, cells[c].d * .65);
        const double jx = (draw_rng() * 2 - 1) * jitter, jz = (draw_rng() * 2 - 1) * jitter;
        const Vec2 p = cells[c].place(jx, jz);
        x = p.x, z = p.z;
      }
      Tree t = draw(o, draw_rng, x, z);
      if (fixed_size > 0) t.size = fixed_size;
      if (!is_direct) {
        double a = o.seed * .075;
        double field = .5 + .24 * std::sin(x * .46 + std::sin(z * .29) + a) + .26 * std::cos(z * .36 - x * .18 - a);
        if (seat_) field = clamp(noise3(seat_->under(x - middle_, z - middle_) * (seat_->radius / 7) + V3{a, 0, a}) * 1.6 - .3, 0, 1);
        double crowd = 1 - o.cluster / 10 * clamp(1.5 - field * 2, 0, 1);
        if (draw_rng() > crowd * (.12 + .088 * o.density) * clamp(cells[c].d / 1.6, .2, 1)) continue;
      }
      if (!site(ctx, x, z, o)) { ++blocked; continue; }
      int k = key(x, z);
      bool close = false;
      for (int j = -2; j <= 2 && !close; ++j)
        for (int i = -2; i <= 2 && !close; ++i) {
          auto it = grid.find(k + j * 4096 + i);
          if (it == grid.end()) continue;
          for (size_t idx : it->second) {
            const Tree& b = trees[idx];
            bool both = upper(b.kind) && upper(t.kind);
            double gap = is_direct ? (both ? 1.35 : .45)
                         : both ? clamp((b.size + t.size) * (.53 - .035 * o.density), 2, 9)
                         : (upper(t.kind) || upper(b.kind)) ? 1.3
                                                                             : o.sward < .85 ? o.sward  // a sward: low plants stand as close as asked
                                                                             : clamp((t.size + b.size) * (.94 - .05 * o.density), .85, 4);
            if ((x - b.x) * (x - b.x) + (z - b.z) * (z - b.z) < gap * gap) { close = true; break; }
          }
        }
      if (close) continue;
      grid[k].push_back(trees.size());
      trees.push_back(t);
      ++count;
    }
  }

  Json stats(Context& ctx) {
    auto trees = read(ctx);
    Json r = Json::object();
    r["total"] = trees.size();
    int counts[kKinds] = {};
    r["kinds"] = Json::object();
    for (const Tree& t : trees) ++counts[t.kind];
    for (int k = 0; k < kKinds; ++k)
      if (counts[k]) r["kinds"][kIds[k]] = counts[k];
    r["turf"] = turf_.stats(ctx), r["moss"] = moss_stats(ctx), r["climbers"] = plant::read_climbers(ctx).size();
    return r;
  }
};

}  // namespace
TESSERA_ENGINE(Flora, "flora")
}  // namespace tessera
