// Terrain engine: height field, surface cover, sculpting, regions, routes and
// procedural generation with presets, droplet erosion and automatic surface
// cover by height, slope, water and snow line.
// Channels: terrain.height (1), terrain.cover (rgba).
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>

#include "relief.hpp"
#include "rivers.hpp"
#include "tracks.hpp"

namespace tessera {
namespace {

const std::map<std::string, uint32_t>& kSoils = soils();

struct Cell {
  int x, z, k;
  double d;       // regions: distance to edge; routes: radius minus distance to the line
  double base;    // height before the operation
  double weight;  // regions: smooth weight from rim to centre
  double t;       // routes: arc-length progress 0..1
  double grade;   // routes: height interpolated along the line
};

double relief(double x, double z, double r) {
  double u = x * 3 / r, v = z * 3 / r;
  return .46 * std::sin(u + .63 * std::cos(v)) * std::cos(v * .9) + .32 * std::sin(v * 1.7 - u * .74) + .22 * std::cos(u * 2.4 + v * 1.9);
}

class Terrain : public Engine {
 public:
  std::string name() const override { return "terrain"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "terrain";
    d["version"] = kVersion;
    d["summary"] = "Height field and surface cover: brushes, regions, routes, generation and import.";
    d["reads"] = Json::list(std::vector<std::string>{"people.steps", "physics.poses", "physics.bodies", "fauna.animals", "flora.instances (snow about trunks)", "weather.state", "weather.snow (snow surface and prints)", "weather.wet (display only)", "hydro.shore (display only)", "settlement.edge (display only)", "settlement.spill (display only)", "sand.depth (display only)", "sand.moisture (display only)", "stone.face (display only)", "flora.turf (display only)", "hydro.depth (paint and display only)", "hydro.wetness (paint only)", "planet.state (paint only)", "planet.land (generate preset planet)"});
    declare(d, R"J({
      "terrain.height":{"kind":"channel","for":"engines","holds":["height of the ground, m"],"when":"every operation that shapes the land, at once"},
      "terrain.cover":{"kind":"channel","for":"engines","holds":["red","green","blue","strength of the coat over the base ground"],"range":[0,1],
        "when":"painting, paths and terrain.paint"},
      "terrain.drainage":{"kind":"channel","for":"engines","holds":["land that drains through the cell, m2, with what lies beyond the map"],"range":[0,null],
        "when":"terrain.drainage; removed when the land is made anew"},
      "terrain.inflow":{"kind":"channel","for":"engines","holds":["land beyond the map that drains in here, m2; 0 away from the border"],"range":[0,null],
        "when":"terrain.generate"},
      "terrain.region":{"kind":"channel","for":"host","holds":["number of the watershed, 1 for the largest"],"range":[1,null],"when":"terrain.drainage"},
      "terrain.firm":{"kind":"channel","for":"engines","holds":["height at which snow on open ground bears a load, m; terrain.height elsewhere"],"when":"while snow lies; else absent"},
      "terrain.drifts":{"kind":"rows","for":"engines","holds":["way the wind blew that made the drifts, radians in map axes","how far they have grown, 0..1"],"when":"while snow lies in drifts; else absent"},
      "terrain.rivers":{"kind":"rows","for":"engines","holds":["number of the river, from 0","x of a point in the middle","z","height of the water, m","width, m","0 river, 1 old loop cut off from it"],"when":"terrain.river; removed when the land is made anew"},
      "terrain.sediment":{"kind":"channel","for":"internal","holds":["earth laid down less earth worn off, not below 0, m"],"range":[0,null],"when":"terrain.erode"}})J");
    d["presents"] = true;
    Json& o = d["ops"];
    o["reset"] = op_spec("Flat terrain.", Json::parse(R"({"size":"samples per side, 17..8193","height":"metres, default 0","min":"lowest height, default -28","max":"highest height, default 28"})"));
    o["brush"] = op_spec("One soft dab.", Json::parse(R"({"x":"metres","z":"metres","radius":"default 4","soft":"edge softness 0.05..1, default 0.7","amount":"strength, default 0.5","tool":"raise|lower|smooth|level|rough|reset|grass|dirt|sand|rock|snow","target":"height for level"})"));
    o["stroke"] = op_spec("Dabs along a path, spaced by arc length.", Json::parse(R"({"path":"[[x,z],...]","spacing":"default radius*0.3","...":"same as brush"})"));
    o["region"] = op_spec("Shape a closed area once.", Json::parse(R"({"tool":"area|mesa|hills|terrace|level|reset|smooth|grass|dirt|sand|rock|snow","path":"closed [[x,z],...]","circle":"or {x,z,r}","amount":"metres, positive raises, negative lowers","radius":"edge falloff and relief scale, default 6","soft":"default 0.7","target":"height for level"})"));
    o["route"] = op_spec("Shape along a line once.", Json::parse(R"({"tool":"ridge|valley|channel|ramp|grass|dirt|sand|rock|snow","path":"[[x,z],...]","radius":"half width, default 4","soft":"default 0.7","amount":"metres"})"));
    o["generate"] = op_spec("Procedural relief added to the current heights. A preset is a landscape cut by rivers that drain off the map, with its surface painted and terrain.drainage filled, rivers from beyond the map included; without one the relief is plain noise.",
                            Json::parse(R"({"preset":"plains|hills|mountains|coast; optional; planet: the land of a real planet under the map, see planet.configure, which takes only erode, seed and paint","side":"coast: north|south|east|west where the sea is, default east","amplitude":"metres above and below the middle, default 12 or by preset","scale":"feature size in metres, default 64","octaves":"default 5","seed":"default world seed","island":"sea all around, default false","ridged":"default false","erode":"droplets afterwards for fine gullies, default 0","ribs":"0..1, sharp ribs cut into the steep faces, default 0; needs a preset","gullies":"0..1, branching gullies down the slopes, default 0; needs a preset","paint":"paint the surface afterwards, default true with a preset"})"));
    o["erode"] = op_spec("Droplet erosion: rain carves gullies and lays sediment in the valleys.", Json::parse(R"({"droplets":"default size*size/2, at most 2000000","strength":"0..1, default 0.5","seed":"default world seed"})"));
    o["gully"] = op_spec("Cut branching gullies down the slopes of the land as it stands. Each point is found by itself, so an area can be cut on its own and two maps meet without a seam.",
                         Json::parse(R"({"size":"metres from one great gully to the next, 6..400, default 24","depth":"0..1 of the full depth, default 0.6","sets":"1..8 sizes of gully, each half the last, default 5","steep":"slope from which they are at full depth, default 0.6","gentle":"slope below which there are none, default 0","round":"0 sharp .. 1 worn, default 1","path":"closed [[x,z],...] to cut inside; default everywhere","circle":"or {x,z,r}","radius":"edge falloff of the area, default 6","seed":"default world seed"})"));
    o["river"] = op_spec("Lay a river along a valley and let it wander: bends grow and travel downstream on level ground and stay small between hills, loops are cut off and left as old arms. Cuts the bed, deep under outer banks, and a flood plain, with water that never rises downstream. A river whose path ends at an earlier one joins it at its water. Fill it with hydro.",
                         Json::parse(R"({"path":"[[x,z],...] downstream; default the largest river of the land as it drains","from":"or [x,z]: follow the drainage from here","width":"metres, 1..200, default 6","depth":"metres, default 0.18 of the width, at least 0.6","wander":"0..2000 steps of growing bends, default 400","sinuosity":"stops at this many times the length of the valley, 1..4, default 1.8","plain":"metres of flood plain beyond each bank, default 2.5 widths","seed":"default world seed"})"));
    o["paint"] = op_spec("Surface cover from the shape of the land: rock on steep ground, sand at the shore, dirt on scree, snow above the snow line, grass elsewhere.",
                         Json::parse(R"({"snowline":"altitude in metres; default from planet.state latitude","shore":"sand band height above water, default 1.2","rock_slope":"rise per metre for rock, default 0.9","keep":"keep existing cover where it is stronger, default false"})"));
    o["set"] = op_spec("Replace heights from data or a file.", Json::parse(R"({"heights":"size*size numbers","path":"or a .r16 / .f32 file","min":"r16 low","max":"r16 high"})"));
    o["sample"] = op_spec("Heights at points.", Json::parse(R"({"points":"[[x,z],...]"})"));
    o["drainage"] = op_spec("Where water runs on the land as it stands: writes the area drained by every cell, with that of rivers from beyond the map (terrain.inflow), to terrain.drainage and watershed IDs (1 = largest) to terrain.region, and reports hollows, the share of land draining into them, and how fast rivers flatten downstream (concavity, about 0.45 in nature).", Json());
    o["press"] = op_spec("Press a sole into the snow, for feet that the host moves itself; people of the people engine do so as they go. Returns how deep it went, 0 where no snow lies on open ground, and how many prints there are, 12000 at most.",
                         Json::parse(R"({"x":"metres, the middle of the sole","z":"metres","yaw":"degrees the toes point, 0 along +z","side":"left | right, default left","length":"m, 0.05..1, default 0.27","width":"m, 0.02..0.5, default 0.38 of the length"})"));
    o["stats"] = op_spec("Size, height range, covered cells and prints in the snow.", Json());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    if (op == "reset") return reset(ctx, a);
    prepare(ctx);
    if (op == "brush") {
      dab(ctx, a.num("x", ctx.n / 2.0), a.num("z", ctx.n / 2.0), a);
      return done(ctx, 1);
    }
    if (op == "stroke") {
      auto path = read_path(a.get("path"));
      double r = radius(a, 4), step = std::max(.25, a.num("spacing", r * .3)), left = 0;
      int count = 0;
      if (path.size() == 1) dab(ctx, path[0].x, path[0].z, a), ++count;
      for (size_t i = 1; i < path.size(); ++i) {
        double dx = path[i].x - path[i - 1].x, dz = path[i].z - path[i - 1].z, len = std::hypot(dx, dz);
        while (left <= len && len > 0) {
          dab(ctx, path[i - 1].x + dx * left / len, path[i - 1].z + dz * left / len, a), ++count;
          left += step;
        }
        left -= len;
      }
      return done(ctx, count);
    }
    if (op == "region") {
      std::vector<Vec2> path;
      if (a.has("circle")) {
        const Json& c = a.get("circle");
        path = circle_path(c.num("x", ctx.n / 2.0), c.num("z", ctx.n / 2.0), std::max(1.0, c.num("r", 10)));
      } else path = read_path(a.get("path"));
      if (path.size() < 3) throw Error("region needs at least 3 points or a circle");
      std::string tool = a.text("tool", "area");
      static const char* ok[] = {"area", "mesa", "hills", "terrace", "level", "reset", "smooth"};
      if (!kSoils.count(tool) && std::none_of(std::begin(ok), std::end(ok), [&](const char* t) { return tool == t; }))
        throw Error("unknown region tool '" + tool + "'");
      auto patch = mask(ctx, path);
      return done(ctx, shape(ctx, tool, patch, path, a, radius(a, 6)));
    }
    if (op == "route") {
      auto path = read_path(a.get("path"));
      std::string tool = a.text("tool", "");
      static const char* ok[] = {"ridge", "valley", "channel", "ramp"};
      if (!kSoils.count(tool) && std::none_of(std::begin(ok), std::end(ok), [&](const char* t) { return tool == t; }))
        throw Error("unknown route tool '" + tool + "'");
      double r = radius(a, 4);
      auto patch = corridor(ctx, path, r);
      return done(ctx, patch.empty() ? 0 : shape(ctx, tool, patch, path, a, r));
    }
    if (op == "generate") {
      Json r = generate(ctx, a);
      tracks_.clear();
      ctx.touch("terrain.height");
      return r;
    }
    if (op == "erode") return done(ctx, erode(ctx, a));
    if (op == "gully") return done(ctx, gully(ctx, a));
    if (op == "river") return river(ctx, a);
    if (op == "paint") return paint(ctx, a);
    if (op == "set") {
      const int cells = set(ctx, a);
      forget_flow(ctx), tracks_.clear(), ctx.records.erase("terrain.rivers");
      return done(ctx, cells);
    }
    if (op == "sample") {
      Json out = Json::array();
      for (const auto& p : read_path(a.get("points"))) out.push(ctx.height(p.x, p.z));
      Json r = Json::object();
      r["heights"] = out;
      return r;
    }
    if (op == "stats") return stats(ctx);
    if (op == "press") {
      Tracks::Print p;
      const double x = a.num("x", -1), z = a.num("z", -1);
      if (!(x >= 0 && z >= 0 && x <= ctx.n - 1 && z <= ctx.n - 1)) throw Error("press needs x and z on the map");
      const std::string side = a.text("side", "left");
      if (side != "left" && side != "right") throw Error("side must be left or right");
      p.x = float(x), p.z = float(z), p.yaw = float(a.num("yaw", 0) * M_PI / 180), p.right = side == "right";
      p.length = float(clamp(a.num("length", .27), .05, 1)), p.width = float(clamp(a.num("width", p.length * .38), .02, .5));
      Json r = Json::object();
      r["depth"] = tracks_.press(ctx, p), r["prints"] = tracks_.size();
      return r;
    }
    if (op == "drainage") return drainage(ctx);
    throw Error("terrain has no op '" + op + "'");
  }

  bool tick(Context& ctx, double dt) override {
    tracks_.tick(ctx, dt);
    return false;
  }

  void present(Context& ctx, Scene& scene) override {
    const Channel* hc = ctx.find("terrain.height");
    if (!hc) return;
    const auto& h = hc->data;
    Mesh m = ground_mesh(ctx);
    std::vector<uint8_t> cut(h.size(), 0);
    Mesh trodden = tracks_.draw(ctx, m, scene, cut);
    trodden.material = {.92f, 0, .1f, .15f};
    m.material = {.92f, 0, .1f, .15f};
    lay_blocks(m, h, ctx.find("settlement.edge"), ctx.find("hydro.depth"), face_relief(ctx), cut);
    scene.add(std::move(m));
    if (!trodden.indices.empty()) scene.add(std::move(trodden));
  }

  // Draws even ground with larger triangles and leaves out the ground that
  // roads, rock faces and prints in snow replace and buildings hide. Cells that hold a road are divided the
  // way the road is, so that both are cut along the same line.
  static void lay_blocks(Mesh& m, const std::vector<float>& h, const Channel* roads, const Channel* depth, const std::vector<float>& relief, const std::vector<uint8_t>& cut) {
    const int n = int(std::lround(std::sqrt(double(h.size()))));
    std::vector<float> edge(h.size(), -1);
    Blocks beds(n);
    if (roads)
      for (size_t k = 0; k < h.size(); ++k) edge[k] = roads->data[k * 2], beds.size[k] = uint8_t(roads->data[k * 2 + 1]);
    Blocks ground(n);
    for (size_t k = 0; k < h.size(); ++k)
      if (beds.size[k]) ground.size[k] = Blocks::kInner;
    Blocks faces(n);
    for (int z = 0; z + 1 < n; ++z)
      for (int x = 0; x + 1 < n; ++x)
        if (cut[size_t(z) * n + x] || is_face(relief, n, x, z)) faces.size[size_t(z) * n + x] = 1, ground.size[size_t(z) * n + x] = Blocks::kInner;
    ground.fill(8, [&](int x, int z, int s) {
      if (s == 1) return true;
      int buried = 0;
      for (int j = 0; j <= s; ++j)
        for (int i = 0; i <= s; ++i) buried += edge[size_t(z + j) * n + x + i] >= kBuried;
      if (buried) return buried == (s + 1) * (s + 1);
      if (!ground.straight(x, z, s, [&](size_t k) { return double(h[k]); }, .012)) return false;
      for (size_t c = 0; c < 3; ++c)
        if (!ground.straight(x, z, s, [&](size_t k) { return double(m.colors[k * 3 + c]); }, .035)) return false;
      if (!m.film.empty() && !ground.straight(x, z, s, [&](size_t k) { return double(m.film[k]); }, .1)) return false;
      return true;
    });
    auto bed_corner = beds.corners(true), corner = ground.corners(false);
    beds.each([&](int x, int z, int s) {  // sides shared with a road's cells
      for (int j = 0; j <= s; ++j)
        for (int i = 0; i <= s; ++i)
          if (i % s == 0 || j % s == 0) corner[size_t(z + j) * n + x + i] |= bed_corner[size_t(z + j) * n + x + i];
    });
    const auto face_corner = faces.corners(false);
    for (size_t k = 0; k < corner.size(); ++k) corner[k] |= face_corner[k], bed_corner[k] |= face_corner[k];
    m.indices.clear();
    auto add = [&](int a, int b, int c) { m.indices.insert(m.indices.end(), {uint32_t(a), uint32_t(b), uint32_t(c)}); };
    ground.triangles(corner, add);
    beds.triangles(bed_corner, add);
    std::vector<uint32_t> kept;
    kept.reserve(m.indices.size());
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> cuts;  // points shared by neighbouring triangles
    for (size_t t = 0; t < m.indices.size(); t += 3) {
      const uint32_t* v = &m.indices[t];
      double f[3];
      int buried = 0, in = 0;
      bool deck = false;
      for (int i = 0; i < 3; ++i) buried += edge[v[i]] >= kBuried, deck |= depth && depth->data[v[i]] > kWet;
      if (buried == 3) continue;
      for (int i = 0; i < 3; ++i) f[i] = edge[v[i]] >= kBuried ? -1 : edge[v[i]], in += f[i] > 0;
      if (in == 3 && !deck) continue;
      if (!in || deck) {
        kept.insert(kept.end(), v, v + 3);
        continue;
      }
      Piece p = Piece::whole().keep(f, -1);
      uint32_t ids[16];
      for (int i = 0; i < p.count; ++i) {
        const auto& w = p.at[size_t(i)];
        int a = -1, b = -1;
        for (int k = 0; k < 3; ++k)
          if (w[size_t(k)] > 0) (a < 0 ? a : b) = k;
        if (b < 0) {
          ids[i] = v[a];
          continue;
        }
        auto [it, added] = cuts.emplace(std::minmax(v[a], v[b]), uint32_t(m.positions.size() / 3));
        ids[i] = it->second;
        if (!added) continue;
        for (auto* list : {&m.positions, &m.normals, &m.colors})
          for (int k = 0; k < 3; ++k) list->push_back(float((*list)[v[a] * 3 + size_t(k)] * w[size_t(a)] + (*list)[v[b] * 3 + size_t(k)] * w[size_t(b)]));
        if (!m.film.empty()) m.film.push_back(float(m.film[v[a]] * w[size_t(a)] + m.film[v[b]] * w[size_t(b)]));
      }
      for (int i = 1; i + 1 < p.count; ++i) kept.insert(kept.end(), {ids[0], ids[i], ids[i + 1]});
    }
    // Drop the points no triangle uses any more.
    std::vector<uint32_t> id(m.positions.size() / 3, UINT32_MAX);
    uint32_t count = 0;
    for (uint32_t i : kept) id[i] = 0;
    for (size_t i = 0; i < id.size(); ++i) {
      if (id[i]) continue;
      id[i] = count++;
      for (auto* list : {&m.positions, &m.normals, &m.colors}) std::copy_n(list->begin() + long(i * 3), 3, list->begin() + long(id[i]) * 3);
      if (!m.film.empty()) m.film[id[i]] = m.film[i];
    }
    if (!m.film.empty()) m.film.resize(count);
    for (auto* list : {&m.positions, &m.normals, &m.colors}) list->resize(size_t(count) * 3);
    for (uint32_t& i : kept) i = id[i];
    m.indices = std::move(kept);
  }

  Json save(const Context&) const override {
    Json s = Json::object();
    s["min"] = lo_, s["max"] = hi_;
    if (tracks_.size() || tracks_.ploughed() || tracks_.worn() > 0) s["tracks"] = tracks_.save();
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    lo_ = s.num("min", -28), hi_ = s.num("max", 28);
    tracks_.load(ctx, s.get("tracks"));
  }

 private:
  double lo_ = -28, hi_ = 28;
  Tracks tracks_;

  static double radius(const Json& a, double fallback) {
    double r = a.num("radius", fallback);
    if (r < .5 || r > 4096) throw Error("radius must be between 0.5 and 4096");
    return r;
  }
  void prepare(Context& ctx) {
    ctx.ensure_size();
    if (!ctx.find("terrain.height")) ctx.channel("terrain.height");
    if (!ctx.find("terrain.cover")) ctx.channel("terrain.cover", 4);
  }
  Json reset(Context& ctx, const Json& a) {
    if (a.has("size")) {
      int n = a.integer("size", 193);
      if (n < 17 || n > 8193) throw Error("size must be between 17 and 8193");
      ctx.n = n;
    }
    tracks_.clear();
    lo_ = a.num("min", lo_), hi_ = a.num("max", hi_);
    if (lo_ >= hi_) throw Error("min must be below max");
    ctx.ensure_size();
    ctx.channels.erase("terrain.inflow"), ctx.channels.erase("terrain.drainage"), ctx.channels.erase("terrain.region"), ctx.channels.erase("terrain.sediment"), ctx.records.erase("terrain.rivers");
    auto& h = ctx.channel("terrain.height");
    std::fill(h.data.begin(), h.data.end(), float(clamp(a.num("height", 0), lo_, hi_)));
    auto& c = ctx.channel("terrain.cover", 4);
    std::fill(c.data.begin(), c.data.end(), 0.f);
    return done(ctx, ctx.n * ctx.n);
  }
  // What water did to the land before says nothing about new land.
  static void forget_flow(Context& ctx) {
    for (const char* c : {"terrain.drainage", "terrain.region", "terrain.sediment"})
      if (ctx.channels.erase(c)) ctx.touch(c);
  }
  Json done(Context& ctx, int cells) {
    ctx.touch("terrain.height");
    Json r = Json::object();
    r["cells"] = cells;
    return r;
  }
  float clip(double y) const { return float(clamp(y, lo_, hi_)); }

  // RGBA cover is renderer-neutral. Zero alpha restores the base ground.
  static void coat(Channel& cover, int k, const std::string& id, double weight) {
    float* c = cover.cell(k);
    double old = c[3], a = id == "grass" ? old * (1 - weight) : old + (1 - old) * weight;
    if (a < .002) {
      c[0] = c[1] = c[2] = c[3] = 0;
      return;
    }
    if (id != "grass") {
      uint32_t rgb = kSoils.at(id);
      for (int j = 0; j < 3; ++j) {
        double v = ((rgb >> (16 - j * 8)) & 255) / 255.0;
        c[j] = float((c[j] * old * (1 - weight) + v * weight) / a);
      }
    }
    c[3] = float(a);
  }
  static double average(const std::vector<float>& h, int n, int i) {
    return (h[i - 1] + h[i + 1] + h[i - n] + h[i + n] + .5 * (h[i - n - 1] + h[i - n + 1] + h[i + n - 1] + h[i + n + 1])) / 6;
  }

  void dab(Context& ctx, double px, double pz, const Json& a) {
    const int n = ctx.n;
    std::string id = a.text("tool", "raise");
    static const char* ok[] = {"raise", "lower", "smooth", "level", "rough", "reset"};
    bool soil = kSoils.count(id);
    if (!soil && std::none_of(std::begin(ok), std::end(ok), [&](const char* t) { return id == t; }))
      throw Error("unknown brush tool '" + id + "'");
    double r = radius(a, 4), soft = clamp(a.num("soft", .7), .05, 1), amount = a.num("amount", .5);
    double target = a.num("target", ctx.height(px, pz));
    auto& h = ctx.channel("terrain.height").data;
    auto& cover = ctx.channel("terrain.cover", 4);
    std::vector<float> src;
    if (id == "smooth") src = h;
    for (int z = std::max(0, int(std::floor(pz - r))); z <= std::min(n - 1, int(pz + r)); ++z)
      for (int x = std::max(0, int(std::floor(px - r))); x <= std::min(n - 1, int(px + r)); ++x) {
        int k = z * n + x;
        double fall = eased((1 - std::hypot(x - px, z - pz) / r) / soft);
        if (!fall) continue;
        double w = std::min(1.0, amount * fall), y = h[k];
        if (soil) coat(cover, k, id, w);
        else if (id == "smooth") h[k] = clip(y + (average(src, n, k) - y) * w);
        else if (id == "level" || id == "reset") h[k] = clip(y + ((id == "level" ? target : 0) - y) * w);
        else h[k] = clip(y + amount * fall * (id == "rough" ? relief(x, z, r) : id == "raise" ? 1 : -1));
      }
  }

  // Smoothstep on the distance to the rim keeps the gradient flat on both the
  // rim and the highest point of a freehand patch.
  std::vector<Cell> mask(Context& ctx, const std::vector<Vec2>& path) {
    const auto& h = ctx.channel("terrain.height").data;
    std::vector<Cell> patch;
    double max = 0;
    for (const Area& c : fill_polygon(ctx.n, path)) {
      max = std::max(max, c.d);
      patch.push_back({c.x, c.z, c.k, c.d, h[c.k], 0, 0, 0});
    }
    for (auto& p : patch) p.weight = eased(p.d / (max ? max : 1));
    return patch;
  }

  // Rasterise the closest segment once, so overlapping turns do not stack.
  std::vector<Cell> corridor(Context& ctx, const std::vector<Vec2>& path, double r) {
    const int n = ctx.n;
    const auto& h = ctx.channel("terrain.height").data;
    std::unordered_map<int, Cell> cells;
    double length = 0;
    for (size_t j = 1; j < path.size(); ++j) {
      const Vec2 &a = path[j - 1], &b = path[j];
      double dx = b.x - a.x, dz = b.z - a.z, len = std::hypot(dx, dz);
      if (!len) continue;
      double ha = h[ctx.index(a.x, a.z)], hb = h[ctx.index(b.x, b.z)];
      int z0 = std::max(0, int(std::floor(std::min(a.z, b.z) - r))), z1 = std::min(n - 1, int(std::ceil(std::max(a.z, b.z) + r)));
      int x0 = std::max(0, int(std::floor(std::min(a.x, b.x) - r))), x1 = std::min(n - 1, int(std::ceil(std::max(a.x, b.x) + r)));
      for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
          double t = clamp(((x - a.x) * dx + (z - a.z) * dz) / (len * len), 0, 1);
          double d = std::hypot(x - a.x - t * dx, z - a.z - t * dz);
          int k = z * n + x;
          auto it = cells.find(k);
          if (d >= r || (it != cells.end() && r - it->second.d <= d)) continue;
          cells[k] = {x, z, k, r - d, h[k], 0, length + t * len, ha + (hb - ha) * t};
        }
      length += len;
    }
    std::vector<Cell> out;
    if (length < 1) return out;
    for (auto& [k, c] : cells) c.t /= length, out.push_back(c);
    std::sort(out.begin(), out.end(), [](const Cell& a, const Cell& b) { return a.k < b.k; });
    return out;
  }

  int shape(Context& ctx, const std::string& id, const std::vector<Cell>& patch, const std::vector<Vec2>& path, const Json& a, double r) {
    const int n = ctx.n;
    auto& h = ctx.channel("terrain.height").data;
    auto& cover = ctx.channel("terrain.cover", 4);
    const std::vector<float> before = h;
    double delta = a.num("amount", id == "terrace" ? 0 : 4);
    double soft = clamp(a.num("soft", .7), .05, 1), target = a.num("target", 0);
    double first = before[ctx.index(path.front().x, path.front().z)], last = before[ctx.index(path.back().x, path.back().z)];
    double amount = id == "ridge" ? std::max(0.0, delta) : (id == "channel" || id == "valley") ? std::min(0.0, delta) : delta;
    double step = clamp(std::fabs(delta), .5, 8);
    for (const Cell& p : patch) {
      double fade = eased(p.d / std::max(.5, r * soft)), y = p.base;
      if (id == "area") y += amount * p.weight;
      else if (id == "mesa") y += (first + amount - p.base) * fade;
      else if (id == "hills") y += amount * (.53 + .65 * relief(p.x, p.z, r)) * fade;
      else if (id == "terrace") y += (std::round(p.base / step) * step - p.base) * fade;
      else if (id == "ridge") y += amount * eased(p.d / r) * (.88 + .19 * relief(p.x, p.z, r)) * fade;
      else if (id == "valley") y += amount * fade;
      else if (id == "channel") y += (std::min(p.grade, p.base) + amount - p.base) * fade;
      else if (id == "ramp") y += (first + (last + amount - first) * p.t - p.base) * fade;
      else if (id == "level") y += (target - p.base) * fade;
      else if (id == "reset") y *= 1 - fade;
      else if (id == "smooth") y += (average(before, n, p.k) - p.base) * fade;
      else if (kSoils.count(id)) coat(cover, p.k, id, fade);
      h[p.k] = clip(y);
    }
    return int(patch.size());
  }

  Json generate(Context& ctx, const Json& a) {
    const int n = ctx.n;
    Json r = Json::object();
    r["cells"] = n * n, r["preset"] = a.text("preset", "none");
    const terrain::Landform* pre = nullptr;
    if (a.text("preset", "") == "planet") {
      const Channel* land = ctx.find("planet.land");
      if (!land || land->n != n) throw Error("there is no planet with land; set planet.configure mode real");
      const int droplets = a.integer("erode", 0);
      if (droplets < 0 || droplets > 2000000) throw Error("erode must be 0..2000000 droplets");
      forget_flow(ctx), ctx.records.erase("terrain.rivers");
      auto& h = ctx.channel("terrain.height").data;
      for (size_t k = 0; k < h.size(); ++k) h[k] = clip(land->data[k]);
      ctx.touch("terrain.height");
      finish(ctx, a, droplets, true);
      return r;
    }
    if (a.has("preset")) {
      pre = terrain::landform(a.text("preset", ""));
      if (!pre) throw Error("unknown preset '" + a.text("preset", "") + "' (plains, hills, mountains, coast)");
    }
    std::string side = a.text("side", "east");
    if (side != "north" && side != "south" && side != "east" && side != "west") throw Error("side must be north, south, east or west");
    double amp = a.num("amplitude", pre ? pre->amplitude : 12), scale = std::max(2.0, a.num("scale", pre ? pre->scale : 64));
    int octaves = std::clamp(a.integer("octaves", pre ? pre->octaves : 5), 1, 10);
    bool island = a.flag("island", false), ridged = a.flag("ridged", pre ? pre->ridged : false);
    int droplets = a.integer("erode", 0);
    if (droplets < 0 || droplets > 2000000) throw Error("erode must be 0..2000000 droplets");
    const double ribs = a.num("ribs", 0);
    if (!(ribs >= 0 && ribs <= 1)) throw Error("ribs must be 0..1");
    if (ribs > 0 && !pre) throw Error("ribs need a preset");
    const double gullies = a.num("gullies", 0);
    if (!(gullies >= 0 && gullies <= 1)) throw Error("gullies must be 0..1");
    if (gullies > 0 && !pre) throw Error("gullies need a preset; terrain.gully cuts them into any land");
    if (pre && amp <= 0) throw Error("a preset needs an amplitude above 0");
    forget_flow(ctx), ctx.records.erase("terrain.rivers");
    if (pre) {
      terrain::ReliefOptions opt;
      opt.seed = uint32_t(a.num("seed", ctx.seed)), opt.amplitude = amp, opt.scale = scale, opt.octaves = octaves, opt.ridged = ridged, opt.ribs = ribs, opt.gullies = gullies;
      opt.sea = island ? 'i' : std::string(pre->name) == "coast" ? side[0] : 0;
      std::vector<float> inflow;
      auto relief = terrain::river_relief(n, *pre, opt, inflow);
      auto& h = ctx.channel("terrain.height").data;
      for (size_t k = 0; k < h.size(); ++k) h[k] = clip(h[k] + relief[k]);
      finish(ctx, a, droplets, true);
      ctx.channel("terrain.inflow").data = inflow, ctx.touch("terrain.inflow");
      r["drainage"] = drainage(ctx);
      return r;
    }
    Rng rng(uint32_t(a.num("seed", ctx.seed)));
    std::vector<float> field(256 * 256);
    for (auto& f : field) f = float(rng() * 2 - 1);
    auto noise = [&](double x, double z) {
      int i = int(std::floor(x)), j = int(std::floor(z));
      double u = eased(x - i), v = eased(z - j);
      auto at = [&](int p, int q) { return field[(p & 255) + 256 * (q & 255)]; };
      return (at(i, j) * (1 - u) + at(i + 1, j) * u) * (1 - v) + (at(i, j + 1) * (1 - u) + at(i + 1, j + 1) * u) * v;
    };
    auto& h = ctx.channel("terrain.height").data;
    double norm = 0;
    for (int o = 0; o < octaves; ++o) norm += std::pow(.5, o);
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        double v = 0, f = 1 / scale, w = 1;
        for (int o = 0; o < octaves; ++o, f *= 2, w *= .5) {
          double s = noise(x * f + o * 17.3, z * f - o * 9.1);
          v += w * (ridged ? 1 - 2 * std::fabs(s) : s);
        }
        v /= norm;
        if (island) {
          double dx = 2.0 * x / (n - 1) - 1, dz = 2.0 * z / (n - 1) - 1;
          v = v * .6 + .55 - std::pow(std::hypot(dx, dz), 2.2) * 1.1;
        }
        int k = z * n + x;
        h[k] = clip(h[k] + amp * v);
      }
    finish(ctx, a, droplets, false);
    return r;
  }
  void finish(Context& ctx, const Json& a, int droplets, bool painted) {
    if (droplets) {
      Json e = Json::object();
      e["droplets"] = droplets, e["seed"] = a.num("seed", ctx.seed) + 1;
      erode(ctx, e);
    }
    if (a.flag("paint", painted)) paint(ctx, Json::object());
  }

  // Flow of water over the land as it stands.
  Json drainage(Context& ctx) {
    const int n = ctx.n;
    auto& h = ctx.channel("terrain.height").data;
    const Channel* inflow = ctx.find("terrain.inflow");
    auto flow = terrain::route_flow(n, 1, h, terrain::rim(n, inflow ? &inflow->data : nullptr), inflow ? &inflow->data : nullptr);
    ctx.channel("terrain.drainage").data = flow.area;
    ctx.touch("terrain.drainage");
    // Watershed IDs: each cell takes the basin of its outlet, ranked 1..M by area.
    std::vector<int> raw_basin(h.size(), 0);
    std::vector<int> counts(1, 0);
    for (int k : flow.order) {
      int r = flow.receiver[size_t(k)];
      int id = r == k ? (counts.push_back(0), int(counts.size()) - 1) : raw_basin[size_t(r)];
      raw_basin[size_t(k)] = id;
      ++counts[size_t(id)];
    }
    std::vector<int> order_id(counts.size() - 1);
    for (size_t i = 0; i < order_id.size(); ++i) order_id[i] = int(i + 1);
    std::sort(order_id.begin(), order_id.end(), [&](int a, int b) { return counts[size_t(a)] != counts[size_t(b)] ? counts[size_t(a)] > counts[size_t(b)] : a < b; });
    std::vector<int> rank(counts.size(), 0);
    for (size_t i = 0; i < order_id.size(); ++i) rank[size_t(order_id[i])] = int(i + 1);
    auto& region = ctx.channel("terrain.region").data;
    region.resize(h.size());
    for (size_t i = 0; i < h.size(); ++i) region[i] = float(rank[size_t(raw_basin[i])]);
    ctx.touch("terrain.region");
    // Cells under the rim of a hollow, and what drains into them.
    std::vector<float> level = h;
    std::vector<uint8_t> caught(h.size(), 0);
    int pits = 0, hollow = 0, trapped = 0;
    for (int k : flow.order) {
      int r = flow.receiver[size_t(k)];
      if (r != k && level[size_t(r)] > level[size_t(k)]) level[size_t(k)] = level[size_t(r)];
      bool under = level[size_t(k)] > h[size_t(k)] + 1e-4f;
      hollow += under, caught[size_t(k)] = under || (r != k && caught[size_t(r)]), trapped += caught[size_t(k)];
    }
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    int m = 0;
    for (int z = 1; z + 1 < n; ++z)
      for (int x = 1; x + 1 < n; ++x) {
        size_t k = size_t(z) * n + x;
        bool low = true;
        for (int j = -1; j <= 1; ++j)
          for (int i = -1; i <= 1; ++i)
            if (i || j) low &= h[k + size_t(i + j * n)] > h[k];
        pits += low;
        size_t r = size_t(flow.receiver[k]);
        double d = std::hypot(double(r % size_t(n)) - x, double(r / size_t(n)) - z), slope = (h[k] - h[r]) / d;
        if (flow.area[k] < 500 || slope < 1e-4) continue;
        double lx = std::log(double(flow.area[k])), ly = std::log(slope);
        sx += lx, sy += ly, sxx += lx * lx, sxy += lx * ly, ++m;
      }
    Json r = Json::object();
    r["pits"] = pits, r["hollow_cells"] = hollow, r["trapped_share"] = double(trapped) / double(h.size());
    double den = m * sxx - sx * sx;
    r["concavity"] = den > 0 ? -(m * sxy - sx * sy) / den : 0.0;
    r["largest"] = double(*std::max_element(flow.area.begin(), flow.area.end()));
    r["regions"] = int(order_id.size());
    return r;
  }

  Json river(Context& ctx, const Json& a) {
    const int n = ctx.n;
    auto& h = ctx.channel("terrain.height").data;
    const double width = a.num("width", 6), depth = a.num("depth", std::max(.6, .18 * width)), plain = a.num("plain", 2.5 * width);
    terrain::Wander w;
    w.width = width, w.steps = a.integer("wander", 400), w.sinuosity = a.num("sinuosity", 1.8), w.seed = uint32_t(a.num("seed", ctx.seed));
    if (!(width >= 1 && width <= 200)) throw Error("width must be 1..200 metres");
    if (!(depth > 0 && depth <= 50)) throw Error("depth must be above 0 and at most 50 metres");
    if (w.steps < 0 || w.steps > 2000) throw Error("wander must be 0..2000");
    if (!(w.sinuosity >= 1 && w.sinuosity <= 4)) throw Error("sinuosity must be 1..4");
    if (!(plain >= 0 && plain <= 1000)) throw Error("plain must be 0..1000 metres");
    std::vector<Vec2> valley;
    if (a.has("path")) valley = read_path(a.get("path"));
    else {
      const Channel* inflow = ctx.find("terrain.inflow");
      const auto flow = terrain::route_flow(n, 1, h, terrain::rim(n, inflow ? &inflow->data : nullptr), inflow ? &inflow->data : nullptr);
      const auto point = [&](int k) { return Vec2{double(k % n), double(k / n)}; };
      std::vector<int> cells;
      if (a.has("from")) {
        Json one = Json::array();
        one.push(a.get("from"));
        const auto from = read_path(one);
        for (int k = ctx.index(from.at(0).x, from.at(0).z);; k = flow.receiver[size_t(k)]) {
          cells.push_back(k);
          if (flow.receiver[size_t(k)] == k) break;
        }
      } else {  // up from the largest mouth, along the largest branch
        std::vector<int> above(h.size(), -1);
        int mouth = 0;
        for (int k : flow.order) {
          const int r = flow.receiver[size_t(k)];
          if (r == k) mouth = flow.area[size_t(k)] > flow.area[size_t(mouth)] ? k : mouth;
          else if (above[size_t(r)] < 0 || flow.area[size_t(k)] > flow.area[size_t(above[size_t(r)])]) above[size_t(r)] = k;
        }
        for (int k = mouth; k >= 0 && flow.area[size_t(k)] > .02 * flow.area[size_t(mouth)]; k = above[size_t(k)]) cells.push_back(k);
        std::reverse(cells.begin(), cells.end());
      }
      for (int k : cells) valley.push_back(point(k));
      if (valley.size() > 1) valley = terrain::smoothed(terrain::spaced(valley, 3 * width), 3);
    }
    if (valley.size() < 2 || terrain::length_of(valley) < 4 * width) throw Error("a river needs a path at least 4 widths long");
    // Bends grow on level ground; hills and the rim of the map hold them.
    const double span = std::max(3., 2 * width);
    const auto freedom = [&](double x, double z) {
      const double gap = std::min({x, z, n - 1 - x, n - 1 - z}), r = span;
      const auto at = [&](double px, double pz) { return ctx.height(clamp(px, 0, n - 1), clamp(pz, 0, n - 1)); };
      const double steep = std::hypot(at(x + r, z) - at(x - r, z), at(x, z + r) - at(x, z - r)) / (2 * r);
      return eased((gap - width) / (3 * width)) * (1 - eased((steep - .06) / .24));
    };
    // An earlier river at the end of the path takes this one in.
    Json& rows = ctx.record("terrain.rivers");
    double mouth = -1e30, close = 1e30;
    int number = 0;
    std::vector<uint8_t> kept(h.size(), 0);
    const Vec2 end = valley.back();
    for (const Json& row : rows.items()) {
      const double px = row[1].number(), pz = row[2].number(), half = .5 * row[4].number();
      number = std::max(number, int(row[0].number()) + 1);
      for (int z = std::max(0, int(pz - half)); z <= std::min(n - 1, int(pz + half) + 1); ++z)
        for (int x = std::max(0, int(px - half)); x <= std::min(n - 1, int(px + half) + 1); ++x)
          if (std::hypot(x - px, z - pz) <= half) kept[size_t(z) * n + x] = 1;
      const double d = std::hypot(px - end.x, pz - end.z);
      if (row[5].number() == 0 && d < half + 3 * width && d < close) close = d, mouth = row[3].number(), valley.back() = {px, pz};
    }
    std::vector<terrain::Loop> loops;
    const terrain::Course course = terrain::wander(valley, w, freedom, loops);
    // Water: the ground along the river, and at the end what it runs into.
    const auto& line = course.line;
    std::vector<double> ground;
    for (const Vec2& p : line) ground.push_back(ctx.height(clamp(p.x, 0, n - 1), clamp(p.z, 0, n - 1)) - .15 * depth);
    std::vector<double> level = terrain::water_levels(ground, mouth);
    if (mouth > -1e29)  // comes down to the water it joins
      for (size_t i = 0, last = level.size() - 1; i <= last; ++i) level[i] += (mouth - level[last]) * eased(1 - double(last - i) / std::max(1., 6 * width / terrain::length_of(line) * double(last)));
    for (size_t i = 1; i < level.size(); ++i) level[i] = std::min(level[i], level[i - 1]);
    terrain::Bed bed;
    bed.line = line, bed.level = level, bed.depth = depth, bed.flood = plain;
    // Wider at the apex of a bend, narrower between.
    for (size_t i = 0; i < line.size(); ++i) {
      const size_t j = std::clamp<size_t>(i, 2, line.size() - 3);
      const double ax = line[j].x - line[j - 2].x, az = line[j].z - line[j - 2].z, bx = line[j + 2].x - line[j].x, bz = line[j + 2].z - line[j].z;
      const double turn = std::fabs(std::atan2(ax * bz - az * bx, ax * bx + az * bz));
      bed.wide.push_back(width * (.94 + .3 * std::min(1., turn / .8) + .1 * swells(double(i) * .13, number + .5)));
    }
    std::vector<terrain::Bed> beds;
    const auto note = [&](const terrain::Bed& b, int kind) {
      for (size_t i = 0; i < b.line.size(); ++i)
        rows.push(Json::list(std::vector<double>{double(number), b.line[i].x, b.line[i].z, b.level[i], b.wide[i], double(kind)}));
    };
    for (const terrain::Loop& loop : loops) {
      terrain::Bed old;
      old.line = loop.line, old.depth = depth * (.75 - .5 * loop.age);
      size_t best = 0;
      for (size_t i = 0; i < line.size(); ++i)
        if (std::hypot(line[i].x - loop.line.front().x, line[i].z - loop.line.front().z) < std::hypot(line[best].x - loop.line.front().x, line[best].z - loop.line.front().z)) best = i;
      old.level.assign(old.line.size(), level[best]);
      // Silt leaves a few pools along the old bed, the fewer the older it is.
      const double pools = 2 + std::floor(2 * (1 - loop.age));
      for (size_t i = 0; i < old.line.size(); ++i) {
        const double t = double(i) / double(old.line.size() - 1), pool = std::pow(std::sin(M_PI * pools * t), 2);
        old.wide.push_back(width * (.75 - .3 * loop.age) * (.45 + .55 * pool) * std::sqrt(std::max(.08, std::sin(M_PI * clamp(t, .02, .98)))));
      }
      beds.push_back(old), note(old, 1);
    }
    beds.push_back(bed), note(bed, 0);
    const int cells = terrain::cut_channels(h, n, beds, kept);
    for (float& v : h) v = clip(v);
    forget_flow(ctx);
    ctx.touch("terrain.height"), ctx.touch("terrain.rivers");
    Json r = Json::object();
    r["cells"] = cells, r["river"] = number, r["length"] = terrain::length_of(line), r["sinuosity"] = terrain::length_of(line) / terrain::length_of(valley);
    r["old_loops"] = int(loops.size()), r["source"] = level.front(), r["mouth"] = level.back();
    return r;
  }

  int gully(Context& ctx, const Json& a) {
    const int n = ctx.n;
    GullyForm f;
    f.size = a.num("size", f.size), f.sets = a.integer("sets", f.sets), f.steep = a.num("steep", f.steep), f.gentle = a.num("gentle", f.gentle);
    f.round = a.num("round", f.round), f.seed = uint32_t(a.num("seed", ctx.seed));
    const double depth = a.num("depth", .6);
    if (!(f.size >= 6 && f.size <= 400)) throw Error("size must be 6..400 metres");
    if (f.sets < 1 || f.sets > 8) throw Error("sets must be 1..8");
    if (!(depth >= 0 && depth <= 1) || !(f.round >= 0 && f.round <= 1)) throw Error("depth and round must be 0..1");
    if (!(f.gentle >= 0 && f.steep > f.gentle && f.steep <= 10)) throw Error("steep must be above gentle, both 0..10");
    auto& h = ctx.channel("terrain.height").data;
    int cells = n * n;
    if (a.has("path") || a.has("circle")) {
      const Json& c = a.get("circle");
      const auto path = a.has("circle") ? circle_path(c.num("x", n / 2.0), c.num("z", n / 2.0), std::max(1.0, c.num("r", 10))) : read_path(a.get("path"));
      if (path.size() < 3) throw Error("gully needs at least 3 points or a circle");
      const double edge = radius(a, 6);
      std::vector<float> where(h.size(), 0);
      cells = 0;
      for (const Area& p : fill_polygon(n, path)) where[size_t(p.k)] = float(eased(p.d / edge)), ++cells;
      terrain::cut_gullies(h, n, f, depth, &where);
    } else terrain::cut_gullies(h, n, f, depth);
    for (float& v : h) v = clip(v);
    forget_flow(ctx);
    return cells;
  }

  // Droplets run downhill with inertia, pick up soil where they speed up and
  // drop it where they slow down or overflow.
  int erode(Context& ctx, const Json& a) {
    const int n = ctx.n;
    int count = a.integer("droplets", n * n / 2);
    if (count < 0 || count > 2000000) throw Error("droplets must be 0..2000000");
    double strength = a.num("strength", .5);
    if (strength < 0 || strength > 1) throw Error("strength must be 0..1");
    auto& h = ctx.channel("terrain.height").data;
    auto& sed = ctx.channel("terrain.sediment").data;
    if (sed.size() != h.size()) sed.assign(h.size(), 0.f);
    Rng r(uint32_t(a.num("seed", ctx.seed)) * 2654435761u + 3);
    const double inertia = .05, capacity = 2, minimum = .01, deposit = .3, erosion = .12 * strength / .5, evaporate = .02, gravity = 4;
    auto sample = [&](double x, double z, double& gx, double& gz) {
      int i = std::min(n - 2, int(x)), j = std::min(n - 2, int(z));
      double u = x - i, v = z - j;
      double a00 = h[j * n + i], a10 = h[j * n + i + 1], a01 = h[(j + 1) * n + i], a11 = h[(j + 1) * n + i + 1];
      gx = (a10 - a00) * (1 - v) + (a11 - a01) * v;
      gz = (a01 - a00) * (1 - u) + (a11 - a10) * u;
      return a00 * (1 - u) * (1 - v) + a10 * u * (1 - v) + a01 * (1 - u) * v + a11 * u * v;
    };
    auto spread = [&](double x, double z, double amount) {
      int i = std::min(n - 2, int(x)), j = std::min(n - 2, int(z));
      double u = x - i, v = z - j;
      const double w00 = (1 - u) * (1 - v), w10 = u * (1 - v), w01 = (1 - u) * v, w11 = u * v;
      h[j * n + i] = clip(h[j * n + i] + amount * w00);
      h[j * n + i + 1] = clip(h[j * n + i + 1] + amount * w10);
      h[(j + 1) * n + i] = clip(h[(j + 1) * n + i] + amount * w01);
      h[(j + 1) * n + i + 1] = clip(h[(j + 1) * n + i + 1] + amount * w11);
      sed[j * n + i] = std::max(0.f, sed[j * n + i] + float(amount * w00));
      sed[j * n + i + 1] = std::max(0.f, sed[j * n + i + 1] + float(amount * w10));
      sed[(j + 1) * n + i] = std::max(0.f, sed[(j + 1) * n + i] + float(amount * w01));
      sed[(j + 1) * n + i + 1] = std::max(0.f, sed[(j + 1) * n + i + 1] + float(amount * w11));
    };
    for (int d = 0; d < count; ++d) {
      double x = r() * (n - 1), z = r() * (n - 1), dx = 0, dz = 0, speed = 1, water = 1, load = 0;
      bool gone = false;
      for (int life = 0; life < 48; ++life) {
        double gx, gz, here = sample(x, z, gx, gz);
        dx = dx * inertia - gx * (1 - inertia), dz = dz * inertia - gz * (1 - inertia);
        double len = std::hypot(dx, dz);
        if (len < 1e-9) break;
        dx /= len, dz /= len;
        double nx = x + dx, nz = z + dz;
        if (nx < 0 || nz < 0 || nx >= n - 1 || nz >= n - 1) {
          gone = true;
          break;
        }
        double g2, g3, drop = sample(nx, nz, g2, g3) - here;
        double cap = std::max(-drop * speed * water * capacity, minimum);
        if (load > cap || drop > 0) {
          double put = drop > 0 ? std::min(drop, load) : (load - cap) * deposit;
          load -= put, spread(x, z, put);
        } else {
          double take = std::min((cap - load) * erosion, -drop);
          load += take, spread(x, z, -take);
        }
        speed = std::sqrt(std::max(0.0, speed * speed - drop * gravity));
        water *= 1 - evaporate;
        x = nx, z = nz;
      }
      // A droplet that dries up or stops leaves its load; one that runs off
      // the map carries it away.
      if (!gone) spread(x, z, load);
    }
    ctx.touch("terrain.sediment");
    return n * n;
  }

  // Snow line falls from about 4800 m in the tropics to sea level near the poles.
  static double snowline(const Context& ctx) {
    auto it = ctx.records.find("planet.state");
    double lat = it == ctx.records.end() ? 45 : std::fabs(it->second.num("latitude", 45));
    return std::max(0.0, 4800 - 75 * std::max(0.0, lat - 25));
  }

  Json paint(Context& ctx, const Json& a) {
    const int n = ctx.n;
    const auto& h = ctx.channel("terrain.height").data;
    auto& cover = ctx.channel("terrain.cover", 4);
    double line = a.num("snowline", snowline(ctx)), shore = a.num("shore", 1.2), steep = a.num("rock_slope", .9);
    if (shore < 0 || shore > 50) throw Error("shore must be 0..50 metres");
    if (steep <= 0 || steep > 10) throw Error("rock_slope must be in (0, 10]");
    bool keep = a.flag("keep", false);
    double elevation = 0, sea = -1e9;
    auto it = ctx.records.find("planet.state");
    if (it != ctx.records.end()) elevation = it->second.num("elevation", 0);
    // Water surface nearby: standing water within 3 m.
    const Channel *depth = ctx.find("hydro.depth"), *wet = ctx.find("hydro.wetness"), *sed = ctx.find("terrain.sediment"), *drain = ctx.find("terrain.drainage");
    std::vector<float> water(size_t(n) * n, float(sea));
    if (depth)
      for (int k = 0; k < n * n; ++k)
        if (depth->data[k] > .05f) {
          int x = k % n, z = k / n;
          float top = h[k] + depth->data[k];
          for (int dz = -3; dz <= 3; ++dz)
            for (int dx = -3; dx <= 3; ++dx) {
              int jx = x + dx, jz = z + dz;
              if (jx >= 0 && jz >= 0 && jx < n && jz < n) water[size_t(jz) * n + jx] = std::max(water[size_t(jz) * n + jx], top);
            }
        }
    // Steepness over a few metres, so that crests share the cover of their flanks.
    std::vector<float> tilt(h.size());
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        int x0 = std::max(0, x - 1), x1 = std::min(n - 1, x + 1), z0 = std::max(0, z - 1), z1 = std::min(n - 1, z + 1);
        tilt[size_t(z) * n + x] = float(std::hypot((h[z * n + x1] - h[z * n + x0]) / (x1 - x0), (h[z1 * n + x] - h[z0 * n + x]) / (z1 - z0)));
      }
    int counts[5] = {0, 0, 0, 0, 0};  // grass dirt sand rock snow
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        int k = z * n + x;
        double slope = 0;
        int near = 0;
        for (int j = std::max(0, z - 2); j <= std::min(n - 1, z + 2); ++j)
          for (int i = std::max(0, x - 2); i <= std::min(n - 1, x + 2); ++i) slope += tilt[size_t(j) * n + i], ++near;
        slope /= near;
        double above = h[k] - water[k], altitude = elevation + h[k];
        double w_rock = clamp((slope - steep * .7) / (steep * .6), 0, 1);
        double alluvial = sed ? clamp(double(sed->data[k]) / .25, 0.0, 1.0) : 0.0;
        double damp = wet ? double(wet->data[k]) : 0.0;
        double valley = drain ? clamp((std::log(std::max(1.0, double(drain->data[k]))) - 4.0) / 4.0, 0.0, 1.0) : 0.0;
        double w_dirt = clamp((slope - steep * .4) / (steep * .4), 0, 1) * (1 - w_rock) * .7 + alluvial * .35 * (1 - w_rock) * (1 - damp);
        double w_sand = (above < shore ? clamp(1 - above / std::max(shore, 1e-6), 0, 1) : damp * .55) * (1 - w_rock);
        double w_snow = clamp((altitude - line) / 60 + .5, 0, 1) * (1 - .6 * w_rock);
        if (valley > .2 && w_rock < .4) w_dirt *= (1 - .5 * valley);
        float* c = cover.cell(k);
        if (!keep) c[0] = c[1] = c[2] = c[3] = 0;
        coat(cover, k, "dirt", w_dirt);
        coat(cover, k, "sand", w_sand);
        coat(cover, k, "rock", w_rock);
        coat(cover, k, "snow", w_snow);
        double ws[5] = {1 - std::max({w_dirt, w_sand, w_rock, w_snow}), w_dirt, w_sand, w_rock, w_snow};
        ++counts[std::max_element(ws, ws + 5) - ws];
      }
    ctx.touch("terrain.cover");
    Json r = Json::object(), by = Json::object();
    const char* names[5] = {"grass", "dirt", "sand", "rock", "snow"};
    for (int i = 0; i < 5; ++i) by[names[i]] = counts[i];
    r["cells"] = by, r["snowline"] = line;
    return r;
  }

  int set(Context& ctx, const Json& a) {
    const int n = ctx.n;
    auto& h = ctx.channel("terrain.height").data;
    if (a.has("heights")) {
      const auto& v = a.get("heights").items();
      if (v.size() != h.size()) throw Error("heights must have size*size values (" + std::to_string(h.size()) + ")");
      for (size_t i = 0; i < v.size(); ++i) h[i] = clip(v[i].number());
      return n * n;
    }
    std::string path = a.text("path", "");
    auto bytes = io::read_file(path);
    bool f32 = path.size() > 4 && path.substr(path.size() - 4) == ".f32";
    size_t need = h.size() * (f32 ? 4 : 2);
    if (bytes.size() != need) throw Error(path + " must hold exactly " + std::to_string(need) + " bytes for size " + std::to_string(n));
    double lo = a.num("min", lo_), hi = a.num("max", hi_);
    for (size_t i = 0; i < h.size(); ++i) {
      if (f32) {
        float f;
        std::memcpy(&f, &bytes[i * 4], 4);
        h[i] = clip(f);
      } else h[i] = clip(lo + (bytes[i * 2] | bytes[i * 2 + 1] << 8) / 65535.0 * (hi - lo));
    }
    return n * n;
  }

  Json stats(Context& ctx) {
    const auto& h = ctx.channel("terrain.height").data;
    const auto& c = ctx.channel("terrain.cover", 4);
    double lo = 1e30, hi = -1e30, sum = 0;
    for (float v : h) lo = std::min<double>(lo, v), hi = std::max<double>(hi, v), sum += v;
    int covered = 0;
    for (size_t k = 0; k < h.size(); ++k) covered += c.cell(int(k))[3] > .3f;
    Json r = Json::object();
    r["size"] = ctx.n, r["min"] = lo, r["max"] = hi, r["mean"] = sum / h.size(), r["covered_cells"] = covered;
    r["prints"] = tracks_.size(), r["ploughed"] = tracks_.ploughed(), r["drifted"] = tracks_.worn();
    r["limits"] = Json::list(std::vector<double>{lo_, hi_});
    return r;
  }
};

}  // namespace
TESSERA_ENGINE(Terrain, "terrain")
}  // namespace tessera
