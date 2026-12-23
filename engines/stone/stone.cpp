// Stone engine: loose stones lying on the ground. Scree falls from steep
// faces and stops where the slope no longer carries it, streams sort and
// round what they move, boulders stand about in the open. Every stone rests
// on the ground or on others. Cliffs and other steep ground are bare rock
// with beds, cracks and overhangs, drawn in place of the height field there.
// Reads terrain.height, terrain.drainage, hydro.depth, settlement.sites,
// settlement.roads and weather.snow.
// Writes record stone.instances: [[form, x, z, size, yaw, rock, wear,
// variant, stands], ...] in the order they were laid; channel stone.face
// (metres the rock departs from the ground, kind of rock); terrain.height
// where cliffs are raised.
#include "stone.hpp"
#include "tessera/plant/climber.hpp"
#include "tessera/plant/moss.hpp"
#include "tessera/rock/face.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace tessera {
namespace {
using namespace stone;

constexpr size_t kLimit = 8000;

template <size_t N>
int index_of(const char* const (&ids)[N], const std::string& id, const char* what) {
  std::string all;
  for (size_t i = 0; i < N; ++i) {
    if (id == ids[i]) return int(i);
    all += (all.empty() ? "" : ", ") + std::string(ids[i]);
  }
  throw Error(std::string("unknown ") + what + " '" + id + "' (" + all + ")");
}

struct Options {
  int rock = 0, form = -1;
  double least = .3, most = 1.6, friction = .65, amount = 1;
  int wear = -1, count = 0;
  uint32_t seed = 1;
};

double in_range(const Json& a, const char* key, double fallback, double lo, double hi) {
  double v = a.num(key, fallback);
  if (!std::isfinite(v) || v < lo || v > hi) {
    char buf[96];
    std::snprintf(buf, sizeof buf, "%s must be within %g..%g", key, lo, hi);
    throw Error(buf);
  }
  return v;
}

Options read_options(const Json& a, uint32_t seed, double least, double most) {
  Options o;
  o.least = least, o.most = most;
  if (a.has("rock")) o.rock = index_of(kRocks, a.text("rock", ""), "rock");
  if (a.has("form")) o.form = index_of(kForms, a.text("form", ""), "form");
  if (a.has("size")) {
    const Json& s = a.get("size");
    if (s.is_number()) o.least = o.most = s.number();
    else if (s.is_array() && s.size() == 2) o.least = s[0].number(), o.most = s[1].number();
    else throw Error("size must be metres or [least, most]");
    if (!(o.least >= .05 && o.most >= o.least && o.most <= 8)) throw Error("size must be within 0.05..8 metres, least first");
  }
  if (a.has("wear")) o.wear = int(std::lround(in_range(a, "wear", 0, 0, 1) * (kWears - 1)));
  o.count = int(in_range(a, "count", 0, 0, double(kLimit)));
  o.friction = in_range(a, "friction", o.friction, .2, 1.5);
  o.amount = in_range(a, "amount", 1, 0, 5);
  o.seed = uint32_t(a.num("seed", seed));
  return o;
}

class StoneEngine : public Engine {
 public:
  std::string name() const override { return "stone"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "stone";
    d["version"] = kVersion;
    d["summary"] = "Loose stones: boulders, scree below steep faces and rounded stones in streams, each resting on the ground or on others; cliffs of bedded and jointed rock.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "terrain.drainage", "hydro.depth", "hydro.current", "settlement.sites", "settlement.roads", "settlement.edge", "weather.temperature", "weather.snow", "weather.wet", "terrain.cover (display only)", "flora.turf (display only)", "flora.moss (display only)", "flora.climbers (display only)", "weather.state (display only)", "settlement.spill (display only)", "sand.depth (display only)", "sand.moisture (display only)", "hydro.shore (display only)"});
    declare(d, R"J({
      "stone.instances":{"kind":"rows","for":"engines","holds":["form, index into forms","x, m","z, m","length, m","yaw, radians","rock, index into rocks",
        "wear, 0 freshly broken .. 3 rounded","variant of the mesh","metres it stands above the ground around it"],
        "when":"every operation that lays, moves or wears stones"},
      "stone.face":{"kind":"channel","for":"engines","holds":["relief of bare rock standing out of the ground, m; 0 where there is none","rock, index into rocks"],
        "range":[0,null],"when":"stone.cliff, stone.outcrop, stone.hogback and stone.expose"},
      "stone.bedding":{"kind":"object","for":"internal","holds":{"dip":"degrees the beds are tilted from level","toward":"degrees in map axes, the way their upper side is tilted"},
        "when":"stone.bedding"}})J", {"terrain.height (cliffs, outcrops and ridges)"});
    d["presents"] = true;
    d["forms"] = Json::list(std::vector<std::string>(std::begin(kForms), std::end(kForms)));
    d["rocks"] = Json::list(std::vector<std::string>(std::begin(kRocks), std::end(kRocks)));
    const std::string common = R"("rock":"granite|sandstone|limestone, default granite","size":"metres or [least, most], 0.05..8","wear":"0..1, how far water has rounded them","seed":"variation")";
    const std::string form = R"("form":"boulder|block|slab|shard|pebble, default a mix",)";
    Json& o = d["ops"];
    o["reset"] = op_spec("Remove all stones and bare rock. The ground keeps its height.", Json());
    const std::string face = R"("rock":"granite|sandstone|limestone, default granite","relief":"metres the rock departs from the ground, 0.1..0.9, default by height")";
    o["cliff"] = op_spec("Raise the ground on one side of a line into a rock face. It runs out towards both ends and slopes away behind.",
                         Json::parse(R"({"path":"[[x,z],...]","height":"metres, 1..24, default 6","side":"high side seen along the path, left|right, default left","back":"metres over which the ground behind slopes away, default 4 x height","seed":"variation",)" + face + "}"));
    o["outcrop"] = op_spec("Raise an area into a block of rock with faces all around.", Json::parse(R"({"path":"closed [[x,z],...]","circle":"or {x,z,r}","height":"metres, 1..24, default 4","seed":"variation",)" + face + "}"));
    o["expose"] = op_spec("Lay bare the rock of ground that is already steep.", Json::parse(R"({"path":"closed [[x,z],...]","circle":"or {x,z,r}; default the whole map","steep":"rise per metre from which rock shows, 0.5..5, default 1",)" + face + "}"));
    o["hogback"] = op_spec("Raise a ridge of tilted beds along a line: hard beds stand up as slabs, soft ones lie back, all bare rock. The tilt is that of stone.bedding.",
                           Json::parse(R"({"path":"[[x,z],...], the crest","height":"metres, 2..60, default 14","width":"half width of the foot, 4..80 m, default 1.6 x height","teeth":"metres the hard beds stand out, 0..8, default a fifth of the height","bed":"thickness of a bed in metres, 2..20, default 5","rock":"granite|sandstone|limestone, default limestone","seed":"default world seed"})"));
    o["bedding"] = op_spec("Tilt the layers of rock of the whole region; bare rock shows them so.", Json::parse(R"({"dip":"degrees from level, 0..80, default 0","toward":"degrees in map axes, the way the upper side is tilted, default 0"})"));
    o["place"] = op_spec("Lay stones at given points, one after another; later ones can lie on earlier ones.", Json::parse(R"({"points":"[[x,z],...]","yaw":"degrees, optional",)" + form + common + "}"));
    o["scatter"] = op_spec("Strew an area with stones that keep clear of each other, roads, buildings and deep water.",
                           Json::parse(R"({"path":"closed [[x,z],...]","circle":"or {x,z,r}","radius":"band along path instead of a closed area","count":"default by area",)" + form + common + "}"));
    o["talus"] = op_spec("Let stones go over an area, usually a steep face. They roll down until the slope no longer carries them and pile up.",
                         Json::parse(R"({"path":"closed [[x,z],...]","circle":"or {x,z,r}","radius":"band along path, e.g. the foot of a cliff","count":"default 120","friction":"slope that just carries a stone, 0.2..1.5, default 0.65",)" + form + common + "}"));
    o["natural"] = op_spec("Stones where nature leaves them: scree below steep ground, rounded stones along streams sized by what the water can move, boulders in the open, bare rock on the steepest slopes.",
                           Json::parse(R"({"path":"closed [[x,z],...]","circle":"or {x,z,r}; default the whole map","amount":"0..5, default 1","friction":"as for talus","rock":"as for scatter","seed":"variation"})"));
    o["erase"] = op_spec("Remove stones and bare rock in an area. The ground keeps its height.", Json::parse(R"({"circle":"{x,z,r}","path":"area"})"));
    o["weather"] = op_spec("Age and round stones over years by stream current abrasion and freeze-thaw spalling.", Json::parse(R"({"years":"0..500, default 10"})"));
    o["list"] = op_spec("How stones lie: position, lean, top and bottom, what carries them.", Json::parse(R"({"circle":"{x,z,r}, optional","limit":"default 200"})"));
    o["look"] = op_spec("Read or change how a form of stone is made. Returns every form and the archetype catalogue.",
                        Json::parse(R"J({"form":"form to change, optional","stone":"{archetype, params, colors}","reset":"bool: back to the default"})J"));
    o["stats"] = op_spec("Counts per form.", Json());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    if (op == "reset") {
      write(ctx, {});
      ctx.channels.erase("stone.face"), ctx.touch("stone.face");
      ctx.records.erase("stone.bedding");
      return stats(ctx);
    }
    if (op == "stats") return stats(ctx);
    if (op == "look") return look(a);
    if (op == "cliff" || op == "outcrop" || op == "expose") return cliff(ctx, op, a);
    if (op == "hogback") return hogback(ctx, a);
    if (op == "bedding") {
      const double dip = in_range(a, "dip", 0, 0, 80), toward = in_range(a, "toward", 0, -360, 360);
      Json j = Json::object();
      j["dip"] = dip, j["toward"] = toward;
      ctx.records["stone.bedding"] = j;
      ctx.touch("stone.face");
      return j;
    }
    std::vector<Stone> stones = read(ctx);
    if (op == "list") return list(ctx, stones, a);
    if (op == "weather") {
      const double years = a.num("years", 10);
      if (!(years >= 0 && years <= 500)) throw Error("years must be 0..500");
      const Channel *dep = ctx.find("hydro.depth"), *cur = ctx.find("hydro.current"), *temp = ctx.find("weather.temperature");
      if (cur && cur->comps != 2) cur = nullptr;
      int changed = 0;
      for (Stone& s : stones) {
        const size_t k = size_t(ctx.index(s.x, s.z));
        const double d = dep ? dep->data[k] : 0;
        const double v = cur ? std::hypot(cur->data[k * 2], cur->data[k * 2 + 1]) : 0;
        const double tc = temp ? temp->data[k] : 10.0;
        // Stream abrasion rounds stones; freeze-thaw near or below 0 C spalls them slightly.
        const double river_wear = d > .03 ? (.02 + .06 * std::min(v, 3.0)) : 0.0;
        const double frost = tc < 2.0 ? .004 : .001;
        const double dw = (river_wear + frost) * years;
        if (dw > 1e-4) {
          const double next_wear = clamp(s.wear + (1.0 - s.wear) * (1.0 - std::exp(-dw)), 0.0, 1.0);
          const double shrink = std::max(.5, 1.0 - .04 * (next_wear - s.wear));
          s.wear = next_wear, s.size = std::max(.05, s.size * shrink);
          ++changed;
        }
      }
      if (changed) write(ctx, stones);
      Json r = stats(ctx);
      r["changed"] = changed;
      return r;
    }
    if (op == "erase") {
      std::vector<uint8_t> chosen(size_t(ctx.n) * ctx.n, 0);
      for (const Area& c : read_area(ctx.n, a, 4)) chosen[size_t(c.k)] = 1;
      const size_t before = stones.size();
      stones.erase(std::remove_if(stones.begin(), stones.end(), [&](const Stone& s) { return chosen[size_t(ctx.index(s.x, s.z))] != 0; }), stones.end());
      write(ctx, stones);
      if (Channel* face = ctx.find("stone.face")) {
        for (size_t k = 0; k < chosen.size(); ++k)
          if (chosen[k]) face->data[k * 2] = 0;
        ctx.touch("stone.face");
      }
      Json r = stats(ctx);
      r["changed"] = int(before - stones.size());
      return r;
    }
    Work w(ctx, looks_, stones);
    if (op == "place") {
      const Options o = read_options(a, ctx.seed, 1, 1);
      Rng r(o.seed);
      for (const Vec2& p : read_path(a.get("points"))) {
        Stone s = draw(o, r, p.x, p.z);
        if (a.has("yaw")) s.yaw = a.num("yaw", 0) * M_PI / 180;
        w.put(s, true);
      }
    } else if (op == "scatter") {
      scatter(w, read_area(ctx.n, a, 4), read_options(a, ctx.seed, .25, 1.4));
    } else if (op == "talus") {
      Options o = read_options(a, ctx.seed, .25, 1.8);
      if (!a.has("count")) o.count = 120;
      std::vector<Area> from = read_area(ctx.n, a, 2);
      if (from.empty()) throw Error("no ground in the area");
      Rng r(o.seed);
      std::vector<Stone> falls;
      for (int i = 0; i < o.count; ++i) {
        const Area& c = from[size_t(r() * double(from.size()))];
        falls.push_back(draw(o, r, c.x + r() - .5, c.z + r() - .5));
      }
      std::stable_sort(falls.begin(), falls.end(), [](const Stone& p, const Stone& q) { return p.size > q.size; });
      for (const Stone& s : falls) w.drop(s, o.friction, r);
    } else if (op == "natural") {
      const bool part = a.has("circle") || a.has("path");
      natural(w, part ? read_area(ctx.n, a, 4) : fill_polygon(ctx.n, {{0, 0}, {double(ctx.n), 0}, {double(ctx.n), double(ctx.n)}, {0, double(ctx.n)}}), read_options(a, ctx.seed, .25, 2.4));
    } else throw Error("stone has no op '" + op + "'");
    if (stones.size() >= kLimit) ctx.notes.push_back("stone limit reached (" + std::to_string(kLimit) + ")");
    write(ctx, stones);
    Json r = stats(ctx);
    r["changed"] = w.added, r["refused"] = w.refused;
    return r;
  }

  void present(Context& ctx, Scene& scene) override {
    present_rock(ctx, scene);
    climbers_.sweep();
    moss_.sweep();
  }

 private:
  void present_rock(Context& ctx, Scene& scene) {
    const std::vector<plant::Climber> climbers = plant::read_climbers(ctx);
    const int season = plant::climber_season(ctx);
    auto climb = [&](const Mesh& host, int on) {
      uint64_t mark = 0;
      for (size_t i = 0; i < climbers.size(); ++i) {
        if (climbers[i].on != on) continue;
        if (!mark) mark = mark_of(host.positions.data(), host.positions.size() * 4);
        climbers_.add(ctx, scene, int(i), climbers[i], season, mark, [&] { return host; }, [](V3, V3 n) { return n.y > -.2 ? 9. : 0.; });
      }
    };
    if (ctx.find("stone.face") && ctx.find("terrain.height")) {
      Mesh face = faces_.mesh(ctx);
      face.material = {.82f, 0, 0, .28f};
      climb(face, plant::kOnRock);
      const Channel* moss = ctx.find("flora.moss");
      if (!face.indices.empty() && moss && moss->n == ctx.n && plant::mossy(moss, ctx.n / 2., ctx.n / 2., ctx.n)) {
        const std::vector<float> relief = face_relief(ctx);
        const uint32_t seed = ctx.seed;
        const V3 up = bed_up(ctx);
        // None where the rock runs out into the ground; most in its cracks.
        moss_.add(scene, face, *moss, seed, {
          [&](size_t, V3 p, V3 n) { return eased(relief[size_t(ctx.index(p.x, p.z))] / .15) * (1 - snow_at(ctx, p, n)); },
          [&](V3 p, V3) {
            const int rock = int(clamp(ctx.find("stone.face")->cell(ctx.index(p.x, p.z))[1], 0, 2));
            return plant::MossPlace{clamp(-rock::recess(rock, seed, p, up), 0, 1) * .8, 1};
          }});
      } else if (!face.indices.empty()) scene.add(std::move(face));
    }
    const std::vector<Stone> stones = read(ctx);
    if (stones.empty()) return;
    Bed bed(ctx, looks_);
    const Channel *snow = ctx.find("weather.snow"), *wet = ctx.find("weather.wet");
    std::map<int, std::string> drawn;
    const Channel* moss = ctx.find("flora.moss");
    Mesh large;
    std::map<int, Mesh> grown;  // by squares of 16 m, so that few are made anew as the eye moves
    large.name = "stone.large";
    large.material = {.78f, 0, 0, .32f};
    for (const Stone& s : stones) {
      const Rest r = bed.rest(s);
      const auto mesh = mesh_of(s, looks_);
      const float white = snow && snow->n == ctx.n ? float(clamp(snow->data[size_t(ctx.index(s.x, s.z))] * 20, 0, .8)) : 0;
      // Wet stone is darker.
      const float damp = ctx.depth(s.x, s.z) > .01 ? .72f : wet ? 1 - .28f * wet->data[size_t(ctx.index(s.x, s.z))] : 1;
      if (s.size >= kLarge) {
        bed.lay(s, r);
        Mesh* into = &large;
        if (plant::mossy(moss, s.x, s.z, s.size * .5)) {
          const int square = int(s.z / 16) * 4096 + int(s.x / 16);
          into = &grown[square];
          into->name = "stone.mossy." + std::to_string(square), into->material = large.material;
        }
        add(ctx, *into, *mesh, s, r, white, damp);
        continue;
      }
      std::string& name = drawn[((s.form * 8 + s.rock) * kWears + s.wear) * int(kVariants) + s.variant];
      if (name.empty()) {
        Mesh m = *mesh;
        m.name = name = std::string("stone.") + kForms[s.form] + "." + kRocks[s.rock] + "." + std::to_string(s.wear) + "." + std::to_string(s.variant);
        m.material = {.78f, 0, 0, .32f};
        scene.add(std::move(m));
      }
      Instance in;
      in.x = float(r.at.x), in.y = float(r.at.y), in.z = float(r.at.z), in.yaw = float(s.yaw);
      in.sx = in.sy = in.sz = float(s.size);
      const float t = damp * float(.9 + .2 * noise3({s.x * 3, 7, s.z * 3}));
      in.r = in.g = in.b = t + (1.5f - t) * white, in.film = (1 - damp) * 2 * (1 - white);
      scene.instances[name].push_back(in);
    }
    if (std::any_of(climbers.begin(), climbers.end(), [](const plant::Climber& c) { return c.on == plant::kOnStone; })) {
      Mesh all = large;
      for (const auto& [square, stand] : grown) {
        const uint32_t first = uint32_t(all.positions.size() / 3);
        all.positions.insert(all.positions.end(), stand.positions.begin(), stand.positions.end());
        all.normals.insert(all.normals.end(), stand.normals.begin(), stand.normals.end());
        for (uint32_t i : stand.indices) all.indices.push_back(first + i);
      }
      climb(all, plant::kOnStone);
    }
    if (!large.indices.empty()) scene.add(std::move(large));
    for (const auto& [square, stand] : grown)  // thickest at the foot, where it stays damp
      if (!stand.indices.empty()) moss_.add(scene, stand, *moss, ctx.seed, {
        [&](size_t, V3 p, V3 n) { return 1 - snow_at(ctx, p, n); },
        [&](V3 p, V3) { return plant::MossPlace{.7 * (1 - eased((p.y - ctx.height(p.x, p.z)) / .35)), 1}; }});
  }

 public:

  Json save(const Context&) const override {
    Json s = Json::object(), looks = Json::object();
    for (int f = 0; f < kForms_; ++f)
      if (looks_[size_t(f)].key() != rock::preset(kForms[f]).key()) looks[kForms[f]] = looks_[size_t(f)].describe();
    s["looks"] = looks;
    return s;
  }
  void load(Context&, const Json& s) override {
    for (int f = 0; f < kForms_; ++f) {
      const Json& l = s.get("looks").get(kForms[f]);
      looks_[size_t(f)] = l.is_object() ? rock::read(l) : rock::preset(kForms[f]);
    }
  }

 private:
  static double snow_at(const Context& ctx, V3 p, V3 n) {
    const Channel* snow = ctx.find("weather.snow");
    return snow && snow->n == ctx.n ? clamp(snow->data[size_t(ctx.index(p.x, p.z))] * 25, 0, 1) * eased((n.y - .1) / .4) : 0;
  }

  plant::Moss moss_;
  plant::Climbers climbers_;
  Faces faces_;
  std::vector<Design> looks_ = [] {
    std::vector<Design> v;
    for (const char* f : kForms) v.push_back(rock::preset(f));
    return v;
  }();

  // One call that adds stones: where they may lie, and the bed so far.
  struct Work {
    Context& ctx;
    std::vector<Stone>& stones;
    Bed bed;
    std::vector<uint8_t> taken;  // roads and buildings
    int added = 0, refused = 0;

    Work(Context& c, const std::vector<Design>& looks, std::vector<Stone>& s) : ctx(c), stones(s), bed(c, looks), taken(size_t(c.n) * c.n, 0) {
      for (const Stone& old : stones)
        if (old.size >= kLarge) bed.lay(old, bed.rest(old));
      auto roads = ctx.records.find("settlement.roads");
      if (roads != ctx.records.end())
        for (const auto& r : roads->second.items())
          for (const Area& a : fill_band(ctx.n, read_path(r.get("path")), r.num("width", 4) / 2 + 1)) taken[size_t(a.k)] = 1;
      auto sites = ctx.records.find("settlement.sites");
      if (sites != ctx.records.end())
        for (const auto& b : sites->second.items()) {
          const double x = b.num("x", 0), z = b.num("z", 0), yaw = b.num("yaw", 0), co = std::cos(yaw), si = std::sin(yaw), w = b.num("w", 1) / 2 + 1, dd = b.num("d", 1) / 2 + 1;
          std::vector<Vec2> lot;
          for (auto [u, v] : {std::pair{-w, -dd}, {w, -dd}, {w, dd}, {-w, dd}}) lot.push_back({x + co * u + si * v, z - si * u + co * v});
          for (const Area& a : fill_polygon(ctx.n, lot)) taken[size_t(a.k)] = 1;
        }
    }
    bool open(double x, double z, double deepest = .6) const {
      return x >= 1 && z >= 1 && x <= ctx.n - 2 && z <= ctx.n - 2 && !taken[size_t(ctx.index(x, z))] && ctx.depth(x, z) <= deepest;
    }
    bool put(Stone s, bool anywhere = false) {
      const bool inside = s.x >= 0 && s.z >= 0 && s.x <= ctx.n - 1 && s.z <= ctx.n - 1;
      // Positions are kept as recorded, so that stones lie the same when read back.
      s.x = std::round(s.x * 1000) / 1000, s.z = std::round(s.z * 1000) / 1000, s.size = std::round(s.size * 1000) / 1000, s.yaw = std::round(s.yaw * 1000) / 1000;
      if (stones.size() >= kLimit || !inside || (!anywhere && !open(s.x, s.z))) return ++refused, false;
      if (!anywhere && s.size < kLarge && !bed.clear(s.x, s.z, s.size * .3)) return ++refused, false;
      const Rest r = bed.rest(s);
      if (!anywhere && !r.firm) return ++refused, false;
      s.stands = std::max(0.0, r.top - ctx.height(s.x, s.z));
      bed.lay(s, r);
      stones.push_back(s);
      return ++added, true;
    }
    void drop(Stone s, double friction, Rng& random) {
      // A stone that cannot stay where it stops topples on a little.
      for (int i = 0; i < 4; ++i) {
        const Roll to = roll(ctx, s.x, s.z, s.size, friction, random);
        Stone t = s;
        t.x = to.x, t.z = to.z, t.yaw = to.yaw + (random() - .5);
        if (stones.size() >= kLimit || !open(t.x, t.z, 2)) break;
        const int before = refused;
        if (put(t)) return;
        refused = before;
      }
      ++refused;
    }
  };

  static double pick_size(const Options& o, double u) {
    // Many small stones, few large ones.
    const double e = 2.2, lo = std::pow(o.least, -e), hi = std::pow(o.most, -e);
    return o.most > o.least ? std::pow(lo + u * (hi - lo), -1 / e) : o.least;
  }
  static Stone draw(const Options& o, Rng& r, double x, double z) {
    Stone s;
    const double u = r();
    s.form = o.form >= 0 ? o.form : u < .3 ? kBlock : u < .65 ? kShard : u < (o.rock ? .85 : .72) ? kSlab : kBoulder;  // bedded rock parts in slabs
    s.rock = o.rock, s.x = x, s.z = z;
    s.size = pick_size(o, r());
    s.yaw = r() * 2 * M_PI;
    s.wear = o.wear >= 0 ? o.wear : s.form == kPebble ? kWears - 1 : 0;
    s.variant = int(r() * kVariants) % int(kVariants);
    return s;
  }

  // A hogback: what is left where tilted beds of unlike hardness wear away.
  // Across the crest the ground falls to both sides; along it the hard beds
  // stand out with a steep edge on one side and the tilt of the bed on the other.
  Json hogback(Context& ctx, const Json& a) {
    const int n = ctx.n;
    const int rock = a.has("rock") ? index_of(kRocks, a.text("rock", ""), "rock") : 2;
    const std::vector<Vec2> path = read_path(a.get("path"));
    if (path.size() < 2) throw Error("a ridge needs a path of at least two points");
    const double height = in_range(a, "height", 14, 2, 60), width = in_range(a, "width", std::max(4.0, 1.6 * height), 4, 80);
    const double teeth = in_range(a, "teeth", height / 5, 0, 8), bed = in_range(a, "bed", 5, 2, 20);
    const uint32_t seed = uint32_t(a.num("seed", ctx.seed));
    const V3 up = bed_up(ctx);
    std::vector<double> along{0};
    for (size_t i = 1; i < path.size(); ++i) along.push_back(along.back() + std::hypot(path[i].x - path[i - 1].x, path[i].z - path[i - 1].z));
    if (along.back() < 4) throw Error("the crest is shorter than 4 m");
    std::vector<float> rise(size_t(n) * n, 0);
    const double shift = (seed % 997) * 1.7;
    int raised = 0;
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        double near = 1e18, s = 0;
        for (size_t i = 1; i < path.size(); ++i) {
          const double dx = path[i].x - path[i - 1].x, dz = path[i].z - path[i - 1].z, l = dx * dx + dz * dz;
          const double t = l > 0 ? clamp(((x - path[i - 1].x) * dx + (z - path[i - 1].z) * dz) / l, 0, 1) : 0;
          const double d = std::hypot(x - path[i - 1].x - t * dx, z - path[i - 1].z - t * dz);
          if (d < near) near = d, s = along[i - 1] + t * std::sqrt(l);
        }
        const double c = near / (width * (.75 + .5 * noise3({x * .045 + shift, 3, z * .045})));
        if (c >= 1) continue;
        // The crest climbs and sags, and dies away at its ends.
        const double ends = eased(std::min(s, along.back() - s) / (width * .8) + .25);
        const double crest = height * ends * (.55 + .9 * noise3({s / 19 + shift, 7, 1}));
        const double body = crest * std::pow(1 - c, .8);
        // Which bed comes to the surface here, and how far into it.
        const double wander = 1.4 * noise3({x * .11, z * .11, shift}) + .5 * noise3({x * .31, 5, z * .31 + shift});
        const double depth = (dot({double(x), body, double(z)}, up) + wander * bed * .5) / bed;
        const double k = std::floor(depth), f = depth - k;
        const double hard = noise3({k * 7.31 + shift, 11, 2});
        const double slab = eased(f / .72) * (1 - eased((f - .8) / .2));
        const double h = body + teeth * (slab - .4) * (.3 + 1.4 * hard) * eased((1 - c) * 2.5);
        if (h > .05) rise[size_t(z) * n + x] = float(h), ++raised;
      }
    if (!raised) throw Error("the ridge is too small or off the map");
    {
      std::vector<Stone> none;
      const Work w(ctx, looks_, none);
      for (size_t k = 0; k < rise.size(); ++k)
        if (rise[k] > .05f && w.taken[k]) throw Error("a road or building stands in the way");
    }
    std::vector<float>& h = ctx.channel("terrain.height").data;
    double highest = 0;
    std::vector<uint8_t> where(size_t(n) * n, 0);
    for (size_t k = 0; k < rise.size(); ++k) {
      h[k] += rise[k], highest = std::max(highest, double(rise[k]));
      if (rise[k] > .6f) where[k] = 1;
    }
    ctx.touch("terrain.height");
    Json r = Json::object();
    r["rock_cells"] = bare(ctx, where, .25, clamp(.3 + height * .03, .3, .9), rock), r["raised"] = highest;
    return r;
  }

  Json cliff(Context& ctx, const std::string& op, const Json& a) {
    const int n = ctx.n;
    const int rock = a.has("rock") ? index_of(kRocks, a.text("rock", ""), "rock") : 0;
    const double height = in_range(a, "height", op == "outcrop" ? 4 : 6, 1, 24);
    const double relief = in_range(a, "relief", clamp(.22 + height * .06, .2, .75), .1, .9);
    const double steep = in_range(a, "steep", 1, .5, 5);
    const uint32_t seed = uint32_t(a.num("seed", ctx.seed));
    std::vector<uint8_t> where(size_t(n) * n, 0);
    double highest = 0;
    if (op == "expose") {
      const bool part = a.has("circle") || a.has("path");
      if (!part) std::fill(where.begin(), where.end(), uint8_t(1));
      else
        for (const Area& c : read_area(n, a, 4)) where[size_t(c.k)] = 1;
    } else {
      std::vector<float> rise;
      if (op == "cliff") {
        const std::string side = a.text("side", "left");
        if (side != "left" && side != "right") throw Error("side must be left or right");
        const std::vector<Vec2> path = read_path(a.get("path"));
        if (path.size() < 2) throw Error("a cliff needs a path of at least two points");
        rise = step_up(n, path, height, in_range(a, "back", height * 4, 2, 200), side == "left", seed);
      } else rise = step_around(n, read_area(n, a, 4), height, seed);
      std::vector<Stone> none;
      const Work w(ctx, looks_, none);
      int raised = 0;
      for (size_t k = 0; k < rise.size(); ++k)
        if (rise[k] > .01f) {
          ++raised;
          if (w.taken[k]) throw Error("a road or building stands in the way");
        }
      if (!raised) throw Error("the area is too small or off the map");
      std::vector<float>& h = ctx.channel("terrain.height").data;
      for (size_t k = 0; k < rise.size(); ++k) h[k] += rise[k], highest = std::max(highest, double(rise[k]));
      for (int z = 0; z < n; ++z)
        for (int x = 0; x < n; ++x)
          for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i)
              if (x + i >= 0 && z + j >= 0 && x + i < n && z + j < n && rise[size_t(z + j) * n + x + i] > .01f) where[size_t(z) * n + x] = 1;
      ctx.touch("terrain.height");
    }
    const int cells = bare(ctx, where, steep, relief, rock);
    if (!cells) ctx.notes.push_back("no ground steep enough to show rock");
    Json r = Json::object();
    r["rock_cells"] = cells, r["raised"] = highest;
    return r;
  }

  static void scatter(Work& w, const std::vector<Area>& cells, const Options& o) {
    if (cells.empty()) return;
    Rng r(o.seed);
    const double middle = (o.least + o.most) / 2;
    const int count = o.count ? o.count : std::min(int(kLimit), int(double(cells.size()) / std::max(1.0, 12 * middle * middle)) + 1);
    for (int i = 0; i < count; ++i) {
      const Stone s = draw(o, r, 0, 0);
      bool done = false;
      for (int t = 0; t < 28 && !done; ++t) {
        const Area& c = cells[size_t(r() * double(cells.size()))];
        Stone q = s;
        q.x = c.x + r() - .5, q.z = c.z + r() - .5;
        if (!w.open(q.x, q.z) || !w.bed.clear(q.x, q.z, q.size * .5)) continue;
        const int before = w.refused;
        done = w.put(q);
        w.refused = before;
      }
      if (!done) ++w.refused;
    }
  }

  static void natural(Work& w, const std::vector<Area>& cells, const Options& o) {
    Context& ctx = w.ctx;
    const int n = ctx.n;
    const Channel* drain = ctx.find("terrain.drainage");
    auto stream = [&](const Area& c, uint32_t salt) {
      Rng r((uint32_t(c.k + 1) * 0x9e3779b1u) ^ (o.seed * 16777619u) ^ (salt * 0x85ebca6bu));
      for (int i = 0; i < 3; ++i) r();
      return r;
    };
    auto slope = [&](int x, int z) {
      return std::hypot(ctx.height(std::min(n - 1, x + 1), z) - ctx.height(std::max(0, x - 1), z), ctx.height(x, std::min(n - 1, z + 1)) - ctx.height(x, std::max(0, z - 1))) / 2;
    };
    std::vector<uint8_t> where(size_t(n) * n, 0);
    for (const Area& c : cells) where[size_t(c.k)] = 1;
    if (o.amount > 0) bare(ctx, where, .85, .5, o.rock);
    // Boulders that came long ago, in loose groups.
    for (const Area& c : cells) {
      Rng r = stream(c, 1);
      const double group = noise3({c.x / 17.0 + o.seed * .37, 3, c.z / 17.0}), chance = r();
      if (chance > .02 * o.amount * std::max(0.0, group - .52) * 4) continue;
      Options q = o;
      q.form = r() < .7 ? kBoulder : kBlock, q.wear = 1, q.least = .4;
      const Stone s = draw(q, r, c.x + r() - .5, c.z + r() - .5);
      if (w.open(s.x, s.z) && w.bed.clear(s.x, s.z, s.size * .5)) w.put(s);
    }
    // Scree: ground too steep to hold it sheds stones. The largest go first,
    // so that none lands on gravel.
    std::vector<std::pair<Stone, Rng>> scree;
    for (const Area& c : cells) {
      Rng r = stream(c, 2);
      const double over = slope(c.x, c.z) - o.friction;
      if (over <= 0 || r() > .16 * o.amount * std::min(1.0, over * 2.5)) continue;
      const Stone s = draw(o, r, c.x + r() - .5, c.z + r() - .5);
      scree.push_back({s, r});
    }
    std::stable_sort(scree.begin(), scree.end(), [](const auto& p, const auto& q) { return p.first.size > q.first.size; });
    for (auto& [s, r] : scree) w.drop(s, o.friction, r);
    // Streams carry what their depth and fall can move and leave the rest.
    if (!drain || drain->n != n) return;
    for (const Area& c : cells) {
      Rng r = stream(c, 3);
      double area = 0;
      for (int j = -2; j <= 2; ++j)
        for (int i = -2; i <= 2; ++i) {
          const int x = c.x + i, z = c.z + j;
          if (x < 0 || z < 0 || x >= n || z >= n) continue;
          const double q = drain->data[size_t(z) * n + x];
          if (std::hypot(i, j) <= .5 + .012 * std::sqrt(q)) area = std::max(area, q);
        }
      if (area < 1500) continue;
      const double patch = noise3({c.x / 5.0, 9 + o.seed * .37, c.z / 5.0}), chance = r();
      if (chance > .9 * o.amount * std::max(0.0, patch - .35)) continue;
      const double depth = .04 * std::pow(area, .35), fall = clamp(slope(c.x, c.z), .004, .12);
      Options q = o;
      q.most = clamp(12 * depth * fall, .12, 1.1), q.least = std::max(.08, q.most * .3);
      q.form = r() < .8 || q.most < .3 ? kPebble : kBoulder, q.wear = r() < .6 ? kWears - 1 : kWears - 2;
      const Stone s = draw(q, r, c.x + r() - .5, c.z + r() - .5);
      if (w.open(s.x, s.z, 3) && (s.size < kLarge || w.bed.clear(s.x, s.z, s.size * .5))) w.put(s);
    }
  }

  // A large stone in the world. Faces wholly in the ground are left out.
  static void add(const Context& ctx, Mesh& out, const Mesh& m, const Stone& s, const Rest& r, float white, float damp) {
    const size_t count = m.positions.size() / 3;
    std::vector<V3> p(count);
    std::vector<uint8_t> hidden(count);
    for (size_t i = 0; i < count; ++i) {
      p[i] = r.place(&m.positions[i * 3], s.size);
      hidden[i] = p[i].y < ctx.height(p[i].x, p[i].z) - .03;
    }
    std::vector<int> id(count, -1);
    for (size_t f = 0; f < m.indices.size(); f += 3) {
      const uint32_t* t = &m.indices[f];
      const V3 c = (p[t[0]] + p[t[1]] + p[t[2]]) * (1.0 / 3);
      if (hidden[t[0]] && hidden[t[1]] && hidden[t[2]] && c.y < ctx.height(c.x, c.z) - .03) continue;
      for (int i = 0; i < 3; ++i) {
        const size_t v = t[i];
        if (id[v] < 0) {
          id[v] = int(out.positions.size() / 3);
          const float* q = &m.normals[v * 3];
          const V3 nn = r.axes[0] * q[0] + r.axes[1] * q[1] + r.axes[2] * q[2];
          out.film.push_back((1 - damp) * 2 * (1 - white));
          out.positions.insert(out.positions.end(), {float(p[v].x), float(p[v].y), float(p[v].z)});
          out.normals.insert(out.normals.end(), {float(nn.x), float(nn.y), float(nn.z)});
          const float cap = white * float(clamp(nn.y * 2 - .4, 0, 1));
          for (size_t k = 0; k < 3; ++k) out.colors.push_back(m.colors[v * 3 + k] * damp * (1 - cap) + .86f * cap);
        }
        out.indices.push_back(uint32_t(id[v]));
      }
    }
  }

  Json look(const Json& a) {
    if (a.has("form")) {
      const int f = index_of(kForms, a.text("form", ""), "form");
      if (a.has("stone")) looks_[size_t(f)] = rock::read(a.get("stone"));
      else if (a.flag("reset", false)) looks_[size_t(f)] = rock::preset(kForms[f]);
    }
    Json r = Json::object(), looks = Json::object();
    for (int f = 0; f < kForms_; ++f) looks[kForms[f]] = looks_[size_t(f)].describe();
    r["looks"] = looks, r["archetypes"] = rock::describe_archetypes();
    return r;
  }

  Json list(Context& ctx, const std::vector<Stone>& stones, const Json& a) const {
    std::vector<uint8_t> chosen(size_t(ctx.n) * ctx.n, a.has("circle") ? 0 : 1);
    if (a.has("circle"))
      for (const Area& c : read_area(ctx.n, a, 4)) chosen[size_t(c.k)] = 1;
    const size_t limit = size_t(in_range(a, "limit", 200, 1, double(kLimit)));
    Bed bed(ctx, looks_);
    Json out = Json::object(), all = Json::array();
    for (const Stone& s : stones) {
      const Rest r = bed.rest(s);
      bed.lay(s, r);
      if (!chosen[size_t(ctx.index(s.x, s.z))] || all.size() >= limit) continue;
      Json e = Json::object();
      e["form"] = kForms[s.form], e["rock"] = kRocks[s.rock], e["size"] = s.size;
      e["x"] = s.x, e["y"] = r.at.y, e["z"] = s.z, e["yaw"] = s.yaw * 180 / M_PI;
      e["lean"] = std::acos(clamp(r.axes[1].y, -1, 1)) * 180 / M_PI;
      e["bottom"] = r.bottom, e["top"] = r.top, e["ground"] = ctx.height(s.x, s.z);
      e["on"] = r.on, e["firm"] = r.firm;
      all.push(e);
    }
    out["stones"] = all;
    return out;
  }

  static std::vector<Stone> read(Context& ctx) {
    std::vector<Stone> out;
    for (const auto& e : ctx.record("stone.instances").items()) {
      Stone s;
      s.form = std::clamp(int(e[0].number()), 0, kForms_ - 1), s.x = e[1].number(), s.z = e[2].number(), s.size = e[3].number(), s.yaw = e[4].number();
      s.rock = std::clamp(int(e[5].number()), 0, int(std::size(kRocks)) - 1), s.wear = std::clamp(int(e[6].number()), 0, kWears - 1);
      s.variant = std::clamp(int(e[7].number()), 0, int(kVariants) - 1), s.stands = e[8].number();
      out.push_back(s);
    }
    return out;
  }
  static void write(Context& ctx, const std::vector<Stone>& stones) {
    Json list = Json::array();
    for (const Stone& s : stones) {
      Json e = Json::array();
      e.push(s.form), e.push(s.x), e.push(s.z), e.push(s.size), e.push(s.yaw), e.push(s.rock), e.push(s.wear), e.push(s.variant), e.push(std::round(s.stands * 100) / 100);
      list.push(e);
    }
    ctx.records["stone.instances"] = list;
    ctx.touch("stone.instances");
  }
  static Json stats(Context& ctx) {
    int counts[kForms_] = {};
    double largest = 0;
    const std::vector<Stone> all = read(ctx);
    for (const Stone& s : all) ++counts[s.form], largest = std::max(largest, s.size);
    Json r = Json::object(), forms = Json::object();
    for (int f = 0; f < kForms_; ++f) forms[kForms[f]] = counts[f];
    r["total"] = int(all.size()), r["forms"] = forms, r["largest"] = largest;
    return r;
  }
};

}  // namespace
TESSERA_ENGINE(StoneEngine, "stone")
}  // namespace tessera
