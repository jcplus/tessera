// Flora engine: trees, shrubs, flowers and reeds placed by rules.
// Reads terrain.height, terrain.cover, hydro.depth, settlement.sites.
// Writes record flora.instances: [[kind, x, z, size], ...].
#include <algorithm>
#include <cmath>
#include <iterator>
#include <unordered_map>

#include "tessera/kernel.hpp"
#include "tessera/plant/plant.hpp"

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
  o.twin = a.flag("double", o.twin);
  o.offset = clamp(a.num("offset", o.offset), 0, 100);
  o.percent = clamp(a.num("percent", o.percent), 0, 100);
  o.filter = a.has("filter") ? kind_of(a.get("filter")) : -1;
  return o;
}

bool occupies(const Json& b, double x, double z, double pad) {
  double dx = x - b.num("x", 0), dz = z - b.num("z", 0), yaw = b.num("yaw", 0), c = std::cos(yaw), s = std::sin(yaw);
  return std::fabs(c * dx - s * dz) <= b.num("w", 1) / 2 + pad && std::fabs(s * dx + c * dz) <= b.num("d", 1) / 2 + pad;
}

class Flora : public Engine {
 public:
  std::string name() const override { return "flora"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "flora";
    d["version"] = kVersion;
    d["summary"] = "Vegetation placement by species mix, density, clustering and site rules.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "terrain.cover", "hydro.depth", "settlement.sites", "settlement.roads", "weather.state", "weather.snow"});
    d["writes"] = Json::list(std::vector<std::string>{"flora.instances"});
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
    const char* common = R"({"style":"see styles","kind":"one species","weights":"[number per kind] or {kind:weight}","density":"1..10","cluster":"0..10","scale":"percent, default 100","variation":"percent, default 22","seed":"int","avoid_cover":"skip painted ground, default true","shore":"only near water","slope":"max degrees, default 38","min_height":"m","max_height":"m"})";
    Json& o = d["ops"];
    o["reset"] = op_spec("Remove all plants.", Json());
    o["plant"] = op_spec("Plant at given points.", Json::parse(R"({"points":"[[x,z],...]","kind":"species","size":"metres, optional"})"));
    o["scatter"] = op_spec("Fill an area with a natural, clustered mix.", Json::parse(std::string(R"({"path":"closed [[x,z],...]","circle":"or {x,z,r}","radius":"band along path instead of a closed area",)") + std::string(common).substr(1)));
    o["avenue"] = op_spec("Rows along a line.", Json::parse(R"({"path":"[[x,z],...]","spacing":"metres, default 6","double":"two rows","offset":"row distance from the line","kind":"species"})"));
    o["thin"] = op_spec("Remove a share of plants in an area.", Json::parse(R"({"circle":"{x,z,r}","path":"area","percent":"default 40","filter":"species only"})"));
    o["replace"] = op_spec("Re-draw species and size in an area, keeping positions.", Json::parse(R"({"circle":"{x,z,r}","path":"area","style":"or kind/weights","filter":"species only"})"));
    o["erase"] = op_spec("Remove plants in an area.", Json::parse(R"({"circle":"{x,z,r}","path":"area","filter":"species only"})"));
    o["stats"] = op_spec("Counts per species.", Json());
    o["look"] = op_spec("Read or change how a species looks: any plant design (broadleaf, conifer, palm, shrub, herb, succulent). Returns every look and the archetype catalogue.",
                        Json::parse(R"J({"kind":"species to change, optional","plant":"preset name or {preset|archetype, params, colors}","reset":"bool: back to the default look"})J"));
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    std::vector<Tree> trees = read(ctx);
    if (op == "reset") {
      write(ctx, {});
      return stats(ctx);
    }
    if (op == "stats") return stats(ctx);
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
    Options o = read_options(a, ctx.seed);
    int count = 0, blocked = 0;
    if (op == "thin" || op == "replace" || op == "erase") {
      std::vector<uint8_t> chosen(size_t(ctx.n) * ctx.n, 0);
      for (const Area& c : read_area(ctx.n, a, 4)) chosen[c.k] = 1;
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

  void present(Context& ctx, Scene& scene) override {
    std::vector<Tree> trees = read(ctx);
    if (trees.empty()) return;
    // A few grown variants per species; a plant picks one by its position.
    std::vector<double> height(size_t(kKinds) * kVariants, 0);
    std::vector<bool> used(height.size(), false);
    std::vector<std::shared_ptr<const Skin>> skins(height.size());
    auto variant = [](const Tree& t) { return uint32_t(std::fabs(std::sin(t.x * 12.9898 + t.z * 78.233) * 43758.5453)) % kVariants; };
    for (const Tree& t : trees) used[size_t(t.kind) * kVariants + variant(t)] = true;
    for (int k = 0; k < kKinds; ++k)
      for (uint32_t v = 0; v < kVariants; ++v) {
        if (!used[size_t(k) * kVariants + v]) continue;
        Mesh m = *plant::cached(looks_[size_t(k)], v);
        m.name = mesh_name(k, v);
        double& h = height[size_t(k) * kVariants + v];
        skins[size_t(k) * kVariants + v] = m.skin;
        for (size_t i = 1; i < m.positions.size(); i += 3) h = std::max<double>(h, m.positions[i]);
        scene.add(std::move(m));
      }
    // Seasons: broadleaf trees turn in autumn and go grey in winter; snow
    // lying on the ground whitens what stands in it.
    std::string season;
    double wind = 1.5;
    auto ws = ctx.records.find("weather.state");
    if (ws != ctx.records.end() && ws->second.is_object()) season = ws->second.text("season", ""), wind = ws->second.num("wind_speed", wind);
    // Plants sway with the wind: calm air, a breeze or a gale.
    const char* air = wind < 3 ? "calm" : wind < 10 ? "breeze" : "gale";
    const double seconds = ctx.clock.t / std::max(1e-6, ctx.clock.scale);
    const Channel* snow = ctx.find("weather.snow");
    for (const Tree& t : trees) {
      if (ctx.depth(t.x, t.z) > .2) continue;
      double seed = std::sin(t.x * 32.67 + t.z * 91.33 + t.kind) * 4709.22;
      double frac = [](double v) { return v - std::floor(v); }(seed);
      double width = .89 + .22 * std::fabs(std::fmod(seed * 31, 1.0)), tint = .92 + .15 * std::fabs(std::fmod(seed * 13, 1.0));
      uint32_t v = variant(t);
      double s = t.size / std::max(.01, height[size_t(t.kind) * kVariants + v]);
      Instance in;
      in.x = float(t.x), in.y = float(ctx.height(t.x, t.z)), in.z = float(t.z);
      in.yaw = float(frac * 2 * M_PI);
      in.sx = in.sz = float(s * width), in.sy = float(s);
      in.r = in.g = float(tint), in.b = float(1.05 - tint * .1);
      if (const auto& sk = skins[size_t(t.kind) * kVariants + v]) in.clip = sk->clip(air), in.time = float(seconds + frac * 9);
      bool broadleaf = plant::seasonal(looks_[size_t(t.kind)]);
      if (broadleaf && season == "autumn") in.r *= 1.35f, in.g *= .78f, in.b *= .5f;
      if (broadleaf && season == "winter") in.r *= .82f, in.g *= .74f, in.b *= .7f;
      if (snow && snow->n == ctx.n) {
        float w = float(clamp(snow->data[size_t(ctx.index(t.x, t.z))] * 20, 0, .7));
        in.r += (1.5f - in.r) * w, in.g += (1.5f - in.g) * w, in.b += (1.6f - in.b) * w;
      }
      scene.instances[mesh_name(t.kind, v)].push_back(in);
    }
  }

  Json save(const Context&) const override {
    Json s = Json::object(), looks = Json::object();
    for (int k = 0; k < kKinds; ++k)
      if (looks_[size_t(k)].key() != plant::preset(kIds[k]).key()) looks[kIds[k]] = looks_[size_t(k)].describe();
    s["looks"] = looks;
    return s;
  }
  void load(Context&, const Json& s) override {
    for (int k = 0; k < kKinds; ++k) {
      const Json& l = s.get("looks").get(kIds[k]);
      looks_[size_t(k)] = l.is_object() ? plant::read(l) : plant::preset(kIds[k]);
    }
  }

 private:
  std::vector<uint8_t> roads_;
  std::vector<Design> looks_ = [] {
    std::vector<Design> v;
    for (const char* id : kIds) v.push_back(plant::preset(id));
    return v;
  }();
  static std::string mesh_name(int kind, uint32_t v) { return std::string("flora.") + kIds[kind] + "." + std::to_string(v); }
  // Canopy plants keep wide spacing from each other.
  bool upper(int kind) const {
    const std::string& t = looks_[size_t(kind)].type;
    return t == "broadleaf" || t == "conifer" || t == "palm";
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
    if (!roads_.empty() && roads_[size_t(k)]) return false;
    if (!o.shore) return true;
    if (!dc) return false;
    for (int j = -4; j <= 4; ++j)
      for (int i = -4; i <= 4; ++i)
        if (i * i + j * j <= 16 && dc->data[ctx.index(x + i, z + j)] > .04f) return true;
    return false;
  }

  // Each call keeps the existing plants and only adds; per-cell random
  // streams keep already painted areas stable as an area grows.
  void grow(Context& ctx, std::vector<Tree>& trees, std::vector<Area> cells, const std::vector<Vec2>& direct, const Options& o,
            bool shuffle, double fixed_size, int& count, int& blocked) {
    // Cells under roads stay bare.
    roads_.clear();
    auto rs = ctx.records.find("settlement.roads");
    if (rs != ctx.records.end() && rs->second.size()) {
      roads_.assign(size_t(ctx.n) * ctx.n, 0);
      for (const auto& r : rs->second.items())
        for (const Area& a : fill_band(ctx.n, read_path(r.get("path")), r.num("width", 4) / 2 + .6)) roads_[size_t(a.k)] = 1;
    }
    std::unordered_map<int, std::vector<size_t>> grid;
    auto key = [](double x, double z) { return int(std::floor(z / 5)) * 4096 + int(std::floor(x / 5)); };
    for (size_t i = 0; i < trees.size(); ++i) grid[key(trees[i].x, trees[i].z)].push_back(i);
    Rng random(o.seed);
    if (shuffle)
      for (size_t i = cells.size(); i > 1; --i) std::swap(cells[i - 1], cells[size_t(random() * i)]);
    bool is_direct = !direct.empty();
    size_t total = is_direct ? direct.size() : cells.size();
    for (size_t c = 0; c < total; ++c) {
      if (trees.size() >= kLimit) {
        ctx.notes.push_back("flora limit reached (" + std::to_string(kLimit) + ")");
        break;
      }
      double x, z;
      Rng cell_rng(is_direct ? 0 : uint32_t(uint32_t(cells[c].k + 1) * 0x9e3779b1u) ^ (o.seed * 16777619u));
      Rng& draw_rng = is_direct ? random : cell_rng;
      if (is_direct) x = direct[c].x, z = direct[c].z;
      else {
        double jitter = std::min(.42, cells[c].d * .65);
        x = cells[c].x + (draw_rng() * 2 - 1) * jitter, z = cells[c].z + (draw_rng() * 2 - 1) * jitter;
      }
      Tree t = draw(o, draw_rng, x, z);
      if (fixed_size > 0) t.size = fixed_size;
      if (!is_direct) {
        double a = o.seed * .075;
        double field = .5 + .24 * std::sin(x * .46 + std::sin(z * .29) + a) + .26 * std::cos(z * .36 - x * .18 - a);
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
    return r;
  }
};

}  // namespace
TESSERA_ENGINE(Flora, "flora")
}  // namespace tessera
