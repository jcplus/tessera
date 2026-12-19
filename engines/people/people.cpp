// People engine: villagers who live in the settlement and keep a day plan.
//
// Each person has a home (a building from settlement.sites) and a workplace.
// By the hour of the shared game clock: sleep at home, walk to work,
// gather at the village centre in the evening, walk home. Walks follow A*
// paths over the shared walkable grid.
// Reads terrain.height, hydro.depth, settlement.sites and the game clock.
// Writes record people.agents: [[x, y, z, yaw, activity, home], ...].
#include <algorithm>
#include <cmath>
#include <map>

#include "tessera/body/body.hpp"
#include "tessera/body/joints.hpp"
#include "tessera/kernel.hpp"

namespace tessera {
namespace {

constexpr size_t kMax = 2000;
const char* kHomes[] = {"house", "farmhouse", "terrace", "shop", "inn", "apartment"};
const char* kWork[] = {"farmhouse", "barn", "shop", "inn", "chapel", "office", "keep", "well", "tower", "gate"};
constexpr int kLooks = 16;
bool in(const char* const* list, size_t n, const std::string& s) {
  for (size_t i = 0; i < n; ++i)
    if (s == list[i]) return true;
  return false;
}

struct Person {
  int home = -1;  // index into settlement.sites, -1 for a visitor
  double x = 0, z = 0, y = 0, yaw = 0;
  double hx = 0, hz = 0;  // home door
  double wx = 0, wz = 0;  // workplace
  double shift = 0;       // personal offset to the day plan, hours
  int look = 0;  // index into the look pool
  std::string activity = "home";
  std::string goal;  // where the current walk leads: work | centre | home | wander
  std::vector<int> path;
  size_t next = 0;
  double wait = 0;
};

// A pool of looks: men, women, the old and children, each a biped body with
// its own proportions and clothes.
std::vector<Design> make_looks(uint32_t seed) {
  static const char* kinds[kLooks] = {"man", "man", "man", "strong_man", "heavy_man", "woman", "woman", "woman",
                                      "woman", "old_man", "old_man", "old_woman", "old_woman", "child", "child", "child"};
  static const uint32_t shirts[] = {0x8a3b2e, 0x2f5d8a, 0x6b7f3a, 0xb08a3c, 0x5a4a7a, 0x9a9488, 0x3d6b66, 0xc2b49a, 0x7a2f45};
  static const uint32_t trousers[] = {0x3b3a40, 0x4a3b2c, 0x2e3a4f, 0x55504a, 0x5c4a36};
  static const uint32_t skins[] = {0xe8c2a0, 0xd5a27c, 0xc08a62, 0x9a6a48, 0x6e4a32};
  static const uint32_t hairs[] = {0x1e1a17, 0x3b2a1e, 0x6b4a2a, 0xa07a48, 0x2a2420};
  Rng r(seed * 31 + 7);
  std::vector<Design> out;
  for (int i = 0; i < kLooks; ++i) {
    Design d = body::preset(kinds[i]);
    auto jitter = [&](const char* name, double amount, double lo, double hi) { d.values[name] = clamp(d.get(name) + (r() - .5) * 2 * amount, lo, hi); };
    jitter("height", .06 * d.get("height") / 1.75, .9, 2.2);
    jitter("build", .15, 0, 1), jitter("weight", .15, 0, 1), jitter("hair", .2, 0, 1);
    d.values["sleeves"] = r() < .7 ? 1 : 0;
    d.colors["shirt"] = shirts[size_t(r() * std::size(shirts)) % std::size(shirts)];
    d.colors["trousers"] = trousers[size_t(r() * std::size(trousers)) % std::size(trousers)];
    d.colors["skin"] = skins[size_t(r() * std::size(skins)) % std::size(skins)];
    if (!d.colors.count("hair")) d.colors["hair"] = hairs[size_t(r() * std::size(hairs)) % std::size(hairs)];
    out.push_back(d);
  }
  return out;
}

// Motion clip for an activity.
const char* clip_of(const std::string& activity, double t) {
  if (activity == "walk") return "walk";
  if (activity == "work") return "work";
  if (activity == "leisure") return std::fmod(t, 23) < 2.4 ? "wave" : "idle";
  return "idle";
}

class People : public Engine {
 public:
  std::string name() const override { return "people"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "people";
    d["version"] = kVersion;
    d["summary"] = "Villagers living in the settlement: sleep, work, evening gathering and walks on paths.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "hydro.depth", "settlement.sites", "stone.instances", "game clock"});
    d["writes"] = Json::list(std::vector<std::string>{"people.agents"});
    d["presents"] = true;
    Json& o = d["ops"];
    o["reset"] = op_spec("Remove everyone.", Json::object());
    o["populate"] = op_spec("Give every home its residents.", Json::parse(R"({"per_home":"people per home, default 2","max":"cap, default 400","seed":"default world seed"})"));
    o["spawn"] = op_spec("Add visitors without a home who wander around a point.", Json::parse(R"({"x":"metres","z":"metres","count":"default 1"})"));
    o["stats"] = op_spec("Counts by activity.", Json::object());
    o["looks"] = op_spec("Read or replace the pool of looks people are drawn from (biped bodies). Returns the pool and the biped catalogue.",
                         Json::parse(R"J({"bodies":"list of preset names or {preset|archetype:\"biped\", params, colors}","reset":"bool: back to the pool made from the world seed"})J"));
    o["schedule"] = op_spec("The day plan in hours.", Json::object());
    o["joints"] = op_spec("The biped joint table: every joint's degrees of freedom about anatomical axes in degrees from the default pose, with range, comfort angle and stiffness (null where not yet set), the couplings between them and the counts still unset.",
                          Json::object());
    o["passive"] = op_spec("Passive mechanics of the biped at a pose: each degree of freedom's stiffness (N*m/rad, changing with the pose where the table has passive terms), the passive torque (N*m) where defined, coupled stiffness between degrees of freedom that share a two-joint term, and those still unset.",
                           Json::parse(R"({"pose":"object: degree of freedom (as in people.joints, e.g. \"knee_r.flexion\") -> degrees from the default pose; missing ones are 0"})"));
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    sync(ctx);
    if (op == "reset") {
      people_.clear();
      publish(ctx);
      return stats();
    }
    if (op == "populate") {
      auto it = ctx.records.find("settlement.sites");
      if (it == ctx.records.end() || !it->second.size()) throw Error("no settlement: place buildings before people.populate");
      const auto& sites = it->second.items();
      int per = std::clamp(a.integer("per_home", 2), 1, 12);
      size_t cap = size_t(std::clamp(a.integer("max", 400), 1, int(kMax)));
      Rng r(uint32_t(a.num("seed", ctx.seed * 17 + 3)));
      std::vector<int> works;
      for (size_t i = 0; i < sites.size(); ++i)
        if (in(kWork, std::size(kWork), sites[i].text("type", ""))) works.push_back(int(i));
      mask(ctx, true);
      int made = 0;
      for (size_t i = 0; i < sites.size() && people_.size() < cap; ++i) {
        if (!in(kHomes, std::size(kHomes), sites[i].text("type", ""))) continue;
        for (int p = 0; p < per && people_.size() < cap; ++p) {
          Person e;
          e.home = int(i);
          door(ctx, sites[i], e.hx, e.hz);
          if (!works.empty()) {
            const Json& w = sites[size_t(works[size_t(r() * works.size()) % works.size()])];
            door(ctx, w, e.wx, e.wz);
          } else free_spot(ctx, e.hx + (r() - .5) * 40, e.hz + (r() - .5) * 40, e.wx, e.wz);
          e.x = e.hx, e.z = e.hz, e.y = ctx.height(e.x, e.z);
          e.shift = (r() - .5) * 1.6, e.look = int(r() * kLooks) % kLooks;
          people_.push_back(e);
          ++made;
        }
      }
      publish(ctx);
      Json out = stats();
      out["placed"] = made;
      return out;
    }
    if (op == "spawn") {
      double x = a.num("x", ctx.n / 2.0), z = a.num("z", ctx.n / 2.0);
      if (x < 0 || z < 0 || x > ctx.n - 1 || z > ctx.n - 1) throw Error("spawn point is outside the world");
      int count = std::clamp(a.integer("count", 1), 1, 200);
      mask(ctx, true);
      Rng r(uint32_t(ctx.seed * 5 + people_.size() * 11 + 1));
      int made = 0;
      for (int i = 0; i < count && people_.size() < kMax; ++i) {
        Person e;
        if (!free_spot(ctx, x + (r() - .5) * 6, z + (r() - .5) * 6, e.x, e.z)) break;
        e.hx = e.wx = e.x, e.hz = e.wz = e.z, e.y = ctx.height(e.x, e.z);
        e.activity = "idle", e.shift = (r() - .5) * 1.6, e.look = int(r() * kLooks) % kLooks;
        people_.push_back(e);
        ++made;
      }
      if (!made) throw Error("no walkable ground near the spawn point");
      publish(ctx);
      Json out = stats();
      out["spawned"] = made;
      return out;
    }
    if (op == "stats") return stats();
    if (op == "joints") return body::joint_table("biped");
    if (op == "passive") return body::passive_state("biped", a.get("pose"));
    if (op == "looks") {
      if (a.has("bodies")) {
        if (!a.get("bodies").is_array() || !a.get("bodies").size()) throw Error("bodies must be a non-empty list");
        std::vector<Design> pool;
        for (const auto& b : a.get("bodies").items()) {
          Design d = body::read(b);
          if (d.type != "biped") throw Error("people need biped bodies");
          pool.push_back(d);
        }
        looks_ = pool, custom_ = true;
      } else if (a.flag("reset", false)) looks_.clear(), custom_ = false;
      if (looks_.empty()) looks_ = make_looks(uint32_t(ctx.seed));
      Json r = Json::object(), list = Json::array();
      for (const auto& d : looks_) list.push(d.describe());
      r["looks"] = list;
      r["biped"] = body::describe_archetypes().get("biped");
      return r;
    }
    if (op == "schedule") {
      Json r = Json::object();
      r["sleep"] = "22:00-06:00 at home", r["work"] = "07:00-17:00 at the workplace";
      r["evening"] = "17:00-20:00 at the village centre", r["home"] = "20:00-22:00 walking home";
      r["note"] = "each person shifts the plan by up to 0.8 h; visitors wander all day";
      return r;
    }
    throw Error("people has no op '" + op + "'");
  }

  bool tick(Context& ctx, double dt) override {
    sync(ctx);
    if (people_.empty()) return false;
    dt = std::min(dt, .25);
    clock_ += dt;
    double hour = ctx.clock.hour(), scale = ctx.clock.scale;
    if (clock_ - built_ > 10) mask(ctx, true);
    Rng r(uint32_t(clock_ * 977) + 13);
    for (auto& e : people_) step(ctx, e, hour, scale, dt, r);
    if (clock_ - published_ >= .2) publish(ctx);
    return false;  // people never settle; they do not hold bake open
  }

  void present(Context& ctx, Scene& scene) override {
    sync(ctx);
    bool any = std::any_of(people_.begin(), people_.end(), [](const Person& e) { return e.activity != "home"; });
    if (!any) return;
    if (looks_.empty()) looks_ = make_looks(uint32_t(ctx.seed));
    std::vector<bool> used(looks_.size());
    for (const auto& e : people_)
      if (e.activity != "home") used[size_t(e.look) % looks_.size()] = true;
    for (size_t k = 0; k < looks_.size(); ++k) {
      if (!used[k]) continue;
      Mesh m = *body::cached(looks_[k]);
      m.name = "person_" + std::to_string(k);
      auto& list = scene.instances[m.name];
      for (size_t i = 0; i < people_.size(); ++i) {
        const Person& e = people_[i];
        if (e.activity == "home" || size_t(e.look) % looks_.size() != k) continue;
        Instance in;
        in.x = float(e.x), in.y = float(e.y), in.z = float(e.z), in.yaw = float(e.yaw);
        double t = clock_ + i * 1.37;
        in.clip = m.skin->clip(clip_of(e.activity, t));
        in.time = float(t);
        list.push_back(in);
      }
      scene.add(std::move(m));
    }
  }

  Json save(const Context&) const override {
    Json s = Json::object(), list = Json::array();
    for (const auto& e : people_) {
      Json o = Json::list(std::vector<double>{double(e.home), e.x, e.z, e.yaw, e.hx, e.hz, e.wx, e.wz, e.shift, double(e.look), e.wait});
      o.push(e.activity), o.push(e.goal);
      list.push(o);
    }
    s["people"] = list, s["clock"] = clock_;
    if (custom_) {
      Json looks = Json::array();
      for (const auto& d : looks_) looks.push(d.describe());
      s["looks"] = looks;
    }
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    people_.clear();
    for (const auto& o : s.get("people").items()) {
      if (o.size() < 13) continue;
      Person e;
      e.home = int(o[0].number()), e.x = o[1].number(), e.z = o[2].number(), e.yaw = o[3].number();
      e.hx = o[4].number(), e.hz = o[5].number(), e.wx = o[6].number(), e.wz = o[7].number();
      e.shift = o[8].number(), e.look = std::max(0, int(o[9].number())), e.wait = o[10].number();
      e.activity = o[11].string(), e.goal = o[12].string();
      e.y = ctx.height(e.x, e.z);
      people_.push_back(e);
    }
    clock_ = s.num("clock", 0);
    looks_.clear(), custom_ = false;
    for (const auto& l : s.get("looks").items()) looks_.push_back(body::read(l)), custom_ = true;
    publish(ctx);
  }

 private:
  std::vector<Person> people_;
  std::vector<Design> looks_;  // empty: made from the world seed
  bool custom_ = false;
  std::vector<uint8_t> blocked_;
  double clock_ = 0, built_ = -1e9, published_ = -1;

  void sync(Context& ctx) {
    auto it = ctx.records.find("people.agents");
    size_t have = it == ctx.records.end() ? 0 : it->second.size();
    if (have == people_.size()) return;
    people_.clear();
    if (!have) return;
    for (const auto& o : it->second.items()) {
      Person e;
      e.x = o[0].number(), e.y = o[1].number(), e.z = o[2].number(), e.yaw = o[3].number();
      e.activity = o.size() > 4 ? o[4].string() : "idle";
      e.home = o.size() > 5 ? int(o[5].number()) : -1;
      e.hx = e.wx = e.x, e.hz = e.wz = e.z;
      people_.push_back(e);
    }
  }

  void publish(Context& ctx) {
    Json list = Json::array();
    for (const auto& e : people_) {
      Json o = Json::list(std::vector<double>{e.x, e.y, e.z, e.yaw});
      o.push(e.activity), o.push(e.home);
      list.push(o);
    }
    ctx.records["people.agents"] = list;
    published_ = clock_;
  }

  Json stats() const {
    Json r = Json::object(), by = Json::object();
    std::map<std::string, int> c;
    for (const auto& e : people_) ++c[e.activity];
    for (const auto& [k, v] : c) by[k] = v;
    r["total"] = int(people_.size()), r["activities"] = by;
    return r;
  }

  void mask(Context& ctx, bool force) {
    if (!force && !blocked_.empty()) return;
    blocked_ = walk_mask(ctx, .12);
    built_ = clock_;
  }
  bool walkable(const Context& ctx, double x, double z) const {
    if (x < 0 || z < 0 || x > ctx.n - 1 || z > ctx.n - 1) return false;
    return !blocked_[size_t(ctx.index(x, z))];
  }
  // Nearest walkable cell to a point, searching outwards.
  bool free_spot(const Context& ctx, double x, double z, double& ox, double& oz) const {
    x = clamp(x, 0, ctx.n - 1), z = clamp(z, 0, ctx.n - 1);
    for (int r = 0; r < 24; ++r)
      for (int dz = -r; dz <= r; ++dz)
        for (int dx = -r; dx <= r; ++dx) {
          if (std::max(std::abs(dx), std::abs(dz)) != r) continue;
          double px = std::round(x) + dx, pz = std::round(z) + dz;
          if (walkable(ctx, px, pz)) {
            ox = px, oz = pz;
            return true;
          }
        }
    ox = x, oz = z;
    return false;
  }
  // A point just outside the front of a building.
  void door(const Context& ctx, const Json& b, double& x, double& z) const {
    double yaw = b.num("yaw", 0), reach = b.num("d", 4) / 2 + 1.2;
    double px = b.num("x", 0) + std::sin(yaw) * reach, pz = b.num("z", 0) + std::cos(yaw) * reach;
    if (b.has("door")) px = b.get("door")[0].number() + std::sin(yaw) * 1.2, pz = b.get("door")[1].number() + std::cos(yaw) * 1.2;
    free_spot(ctx, px, pz, x, z);
  }
  void centre(const Context& ctx, double& x, double& z) const {
    auto it = ctx.records.find("settlement.sites");
    double sx = 0, sz = 0;
    int n = 0;
    if (it != ctx.records.end())
      for (const auto& b : it->second.items())
        sx += b.num("x", 0), sz += b.num("z", 0), ++n;
    if (!n) sx = sz = ctx.n / 2.0, n = 1;
    free_spot(ctx, sx / n, sz / n, x, z);
  }

  void walk_to(Context& ctx, Person& e, double tx, double tz, const std::string& goal) {
    e.goal = goal, e.activity = "walk", e.next = 0, e.path.clear();
    int from = ctx.index(e.x, e.z), to = ctx.index(tx, tz);
    if (blocked_[size_t(from)]) {  // stepped onto a blocked cell: hop off it
      double fx, fz;
      if (free_spot(ctx, e.x, e.z, fx, fz)) e.x = fx, e.z = fz, from = ctx.index(fx, fz);
    }
    auto prev = grid_search(ctx, blocked_, from, to, 1.65, true, .5);
    e.path = trace_path(prev, from, to);
    if (e.path.empty()) e.path = {to};  // unreachable: walk straight, it is v1
  }

  void step(Context& ctx, Person& e, double hour, double scale, double dt, Rng& r) {
    double h = std::fmod(hour - e.shift + 24, 24);
    std::string want;
    double tx = e.hx, tz = e.hz;
    if (e.home < 0) {
      want = "wander";
    } else if (h >= 22 || h < 6) {
      want = "home";
    } else if (h < 7) {
      want = e.activity == "home" ? "stay" : "home";
    } else if (h < 17) {
      want = "work", tx = e.wx, tz = e.wz;
    } else if (h < 20) {
      want = "centre";
      centre(ctx, tx, tz);
    } else {
      want = "home";
    }
    if (want == "stay") return;
    bool arrived = e.activity != "walk";
    if (e.activity == "walk") {
      // Follow the path at walking pace.
      double speed = 1.35, left = speed * dt;
      while (left > 0 && e.next < e.path.size()) {
        int k = e.path[e.next];
        double px = k % ctx.n, pz = k / ctx.n, dx = px - e.x, dz = pz - e.z, d = std::hypot(dx, dz);
        if (d <= left) {
          e.x = px, e.z = pz, left -= d, ++e.next;
        } else {
          e.x += dx / d * left, e.z += dz / d * left, left = 0;
        }
        if (d > 1e-6) e.yaw = std::atan2(dx, dz);
      }
      if (e.next >= e.path.size()) {
        arrived = true;
        e.activity = e.goal == "home" ? "home" : e.goal == "work" ? "work" : e.goal == "centre" ? "leisure" : "idle";
        e.wait = 3 + r() * 9;
      }
    }
    if (!arrived) {
      // A new plan interrupts a walk only when it changes the goal.
      if (want != e.goal && want != "wander") walk_to(ctx, e, tx, tz, want);
      e.y = ctx.height(e.x, e.z);
      return;
    }
    std::string at = e.activity == "home" ? "home" : e.activity == "work" ? "work" : e.activity == "leisure" ? "centre" : "wander";
    if (want != at && want != "wander") {
      walk_to(ctx, e, tx, tz, want);
    } else if (want == "centre" || want == "wander") {
      // Mill about: short strolls around the spot.
      e.wait -= dt * std::max(1.0, scale / 60);
      if (e.wait <= 0) {
        double ox = want == "wander" ? e.hx : tx, oz = want == "wander" ? e.hz : tz, fx, fz;
        if (free_spot(ctx, ox + (r() - .5) * 14, oz + (r() - .5) * 14, fx, fz)) walk_to(ctx, e, fx, fz, want);
        e.wait = 4 + r() * 10;
      }
    }
    e.y = ctx.height(e.x, e.z);
  }
};

}  // namespace
TESSERA_ENGINE(People, "people")
}  // namespace tessera
