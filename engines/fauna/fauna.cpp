// Fauna engine: herds, flocks and schools that live on the terrain.
//
// Species keep to a habitat: land animals stay on dry, gentle ground; fish
// stay in water; birds fly over everything. Herds keep together, wander,
// rest at night and flee from people. Birds flock (separation, alignment,
// cohesion) around a drifting anchor. Sea fish live in water joined to the
// open sea: schools arrive from the virtual ocean through the sea edges,
// drift with the current, stay a while and swim out again.
// Reads terrain.height, hydro.depth, hydro.sea, hydro.current,
// flora.instances, settlement.sites, people.agents, planet.state and the
// game clock. Writes record fauna.animals:
// [[kind, x, y, z, yaw, state], ...].
#include <algorithm>
#include <cmath>
#include <map>

#include "tessera/body/body.hpp"
#include "tessera/kernel.hpp"

namespace tessera {
namespace {

enum Habitat { Land, Water, Air };

struct Species {
  const char* name;
  Habitat habitat;
  double walk, run, fear;  // m/s, m/s, flee radius in metres
  int herd_min, herd_max;
  const char* prefers;  // forest | meadow | any | water
};

const Species kSpecies[] = {
    {"deer", Land, 1.1, 7.5, 22, 3, 6, "forest"},
    {"sheep", Land, .55, 2.8, 7, 5, 10, "meadow"},
    {"fox", Land, 1.4, 6.5, 14, 1, 1, "any"},
    {"bird", Air, 7, 11, 0, 8, 18, "any"},
    {"fish", Water, .9, 2.5, 0, 4, 9, "water"},
    {"sea_fish", Water, 1.3, 3.5, 0, 10, 24, "sea"},
};
constexpr int kSeaFish = 5;
constexpr int kKinds = int(std::size(kSpecies));
constexpr size_t kMax = 3000;

int kind_of(const std::string& s) {
  for (int i = 0; i < kKinds; ++i)
    if (s == kSpecies[i].name) return i;
  throw Error("unknown species '" + s + "' (deer, sheep, fox, bird, fish, sea_fish)");
}

struct Animal {
  int kind = 0, group = 0;
  double x = 0, z = 0, y = 0, yaw = 0, vx = 0, vz = 0;
  double tx = 0, tz = 0, timer = 0, phase = 0;
  double life = -1;  // seconds a sea fish stays before heading out; < 0 resident
  std::string state = "idle";
};

// Every species is a body preset of the same name until fauna.look changes it.
Design default_look(int kind) { return body::preset(kSpecies[kind].name); }

class Fauna : public Engine {
 public:
  std::string name() const override { return "fauna"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "fauna";
    d["version"] = kVersion;
    d["summary"] = "Animals: herds, flocks and schools that graze, wander, rest at night and flee from people.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "hydro.depth", "hydro.sea", "hydro.current", "flora.instances", "settlement.sites", "people.agents", "planet.state", "game clock"});
    d["writes"] = Json::list(std::vector<std::string>{"fauna.animals"});
    d["presents"] = true;
    std::vector<std::string> kinds;
    for (const auto& s : kSpecies) kinds.push_back(s.name);
    d["species"] = Json::list(kinds);
    Json& o = d["ops"];
    o["reset"] = op_spec("Remove every animal.", Json::object());
    o["populate"] = op_spec("Place herds where each species likes to live.",
                            Json::parse(R"({"density":"herds per hectare of suitable ground, default 0.4","species":"list, default all","seed":"default world seed"})"));
    o["spawn"] = op_spec("Place one group near a point.", Json::parse(R"({"kind":"deer|sheep|fox|bird|fish|sea_fish","count":"default herd size","x":"metres","z":"metres","radius":"default 8"})"));
    o["remove"] = op_spec("Remove animals by species and/or area.", Json::parse(R"({"kind":"species, default all","circle":"{x,z,r}"})"));
    o["ocean"] = op_spec("Exchange of sea fish schools with the virtual ocean through the sea edges.",
                         Json::parse(R"J({"schools":"schools to keep in the map, or \"auto\" (sea area x density x planet.state ocean.fish)","stay":"mean seconds a school stays, 10..36000, default 120","exchange":"bool, default true"})J"));
    o["stats"] = op_spec("Counts by species and state, and the ocean exchange.", Json::object());
    o["look"] = op_spec("Read or change how a species looks: a body of its archetype (quadruped on land, winged in the air, finned in water). Returns every look and the archetype catalogue.",
                        Json::parse(R"J({"kind":"species to change, optional","body":"preset name or {preset|archetype, params, colors, pattern}","reset":"bool: back to the default look"})J"));
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    sync(ctx);
    if (op == "reset") {
      animals_.clear();
      next_group_ = 0;
      publish(ctx);
      return stats();
    }
    if (op == "populate") {
      Rng r(uint32_t(a.num("seed", ctx.seed * 31 + 5)));
      double density = clamp(a.num("density", .4), 0, 5);
      density_ = density;
      std::vector<int> kinds;
      if (a.get("species").is_array())
        for (const auto& k : a.get("species").items()) kinds.push_back(kind_of(k.string()));
      else
        for (int i = 0; i < kKinds; ++i) kinds.push_back(i);
      Json placed = Json::object();
      for (int k : kinds) {
        auto spots = habitat(ctx, k);
        int herds = int(std::lround(spots.size() * 4 / 10000.0 * density * (k == 3 ? .5 : 1) * (k == kSeaFish ? abundance(ctx) : 1)));
        if (!spots.empty()) herds = std::max(herds, 1);
        int count = 0;
        for (int h = 0; h < herds && animals_.size() < kMax; ++h) {
          int cell = spots[size_t(r() * spots.size()) % spots.size()];
          count += group(ctx, k, cell % ctx.n, cell / ctx.n, -1, 6, r);
          if (k == kSeaFish) settle_in(r, "walk");
        }
        placed[kSpecies[k].name] = count;
      }
      publish(ctx);
      Json out = stats();
      out["placed"] = placed;
      return out;
    }
    if (op == "spawn") {
      int k = kind_of(a.text("kind", "deer"));
      double x = a.num("x", ctx.n / 2.0), z = a.num("z", ctx.n / 2.0);
      if (x < 0 || z < 0 || x > ctx.n - 1 || z > ctx.n - 1) throw Error("spawn point is outside the world");
      int count = a.has("count") ? std::clamp(a.integer("count", 1), 1, 200) : -1;
      Rng r(uint32_t(ctx.seed * 13 + animals_.size() * 7 + 1));
      int made = group(ctx, k, x, z, count, clamp(a.num("radius", 8), 1, 100), r);
      if (k == kSeaFish && made) settle_in(r, "walk");
      if (!made) throw Error(std::string("no ") + (kSpecies[k].habitat == Water ? "water" : "suitable ground") + " near the spawn point");
      publish(ctx);
      Json out = stats();
      out["spawned"] = made;
      return out;
    }
    if (op == "remove") {
      int k = a.has("kind") ? kind_of(a.text("kind", "")) : -1;
      const Json& c = a.get("circle");
      size_t before = animals_.size();
      animals_.erase(std::remove_if(animals_.begin(), animals_.end(), [&](const Animal& e) {
                       if (k >= 0 && e.kind != k) return false;
                       if (c.is_object() && std::hypot(e.x - c.num("x", 0), e.z - c.num("z", 0)) > c.num("r", 0)) return false;
                       return true;
                     }), animals_.end());
      publish(ctx);
      Json out = stats();
      out["removed"] = int(before - animals_.size());
      return out;
    }
    if (op == "ocean") {
      double target = schools_, stay = clamp(a.num("stay", stay_), 0, 1e9);
      if (a.has("schools")) {
        const Json& v = a.get("schools");
        if (v.is_string() && v.string() == "auto") target = -1;
        else if (v.is_number() && v.number() >= 0 && v.number() <= 200) target = std::floor(v.number());
        else throw Error("schools must be 0..200 or \"auto\"");
      }
      if (stay < 10 || stay > 36000) throw Error("stay must be 10..36000 seconds");
      schools_ = target, stay_ = stay, exchange_ = a.flag("exchange", exchange_);
      return stats();
    }
    if (op == "stats") return stats();
    if (op == "look") {
      Json out = Json::object();
      if (a.has("kind")) {
        int k = kind_of(a.text("kind", ""));
        if (a.has("body")) {
          Design d = body::read(a.get("body"));
          std::string want = kSpecies[k].habitat == Air ? "winged" : kSpecies[k].habitat == Water ? "finned" : "quadruped";
          if (d.type != want) throw Error(std::string(kSpecies[k].name) + " needs a " + want + " body");
          looks_[size_t(k)] = d;
        } else if (a.flag("reset", false)) looks_[size_t(k)] = default_look(k);
      }
      for (int k = 0; k < kKinds; ++k) out[kSpecies[k].name] = looks_[size_t(k)].describe();
      Json r = Json::object();
      r["looks"] = out;
      r["archetypes"] = body::describe_archetypes();
      return r;
    }
    throw Error("fauna has no op '" + op + "'");
  }

  bool tick(Context& ctx, double dt) override {
    sync(ctx);
    if (animals_.empty() && !sea_open(ctx)) return false;
    dt = std::min(dt, .25);
    exchange(ctx, dt);
    if (animals_.empty()) return false;
    step(ctx, dt);
    clock_ += dt;
    if (clock_ - published_ >= .2) publish(ctx);
    return false;  // animals never settle; they do not hold bake open
  }

  void present(Context& ctx, Scene& scene) override {
    sync(ctx);
    std::vector<bool> used(kKinds);
    for (const auto& e : animals_) used[e.kind] = true;
    for (int k = 0; k < kKinds; ++k) {
      if (!used[k]) continue;
      Mesh m = *body::cached(looks_[size_t(k)]);
      m.name = std::string("animal_") + kSpecies[k].name;
      const Skin& skin = *m.skin;
      auto& list = scene.instances[m.name];
      for (const auto& e : animals_) {
        if (e.kind != k) continue;
        Instance in;
        in.x = float(e.x), in.y = float(e.y), in.z = float(e.z), in.yaw = float(e.yaw);
        in.clip = skin.clip(clip_of(e));
        in.time = float(clock_ + e.phase);
        list.push_back(in);
      }
      scene.add(std::move(m));
    }
  }

  // Motion clip from what the animal is doing and how fast it moves.
  static std::string clip_of(const Animal& e) {
    const Species& sp = kSpecies[e.kind];
    double v = std::hypot(e.vx, e.vz);
    if (sp.habitat == Air) return v > sp.walk * .6 ? (std::sin(e.phase * .2) > -.3 ? "fly" : "glide") : "idle";
    if (sp.habitat == Water) return v > sp.walk * 1.6 ? "dart" : v > .05 ? "swim" : "idle";
    if (v < .08) return e.state == "rest" || sp.fear > 15 ? "idle" : "graze";
    if (v < sp.walk * 1.5) return "walk";
    return v < sp.run * .6 ? "trot" : "run";
  }

  Json save(const Context&) const override {
    Json s = Json::object(), list = Json::array();
    for (const auto& e : animals_) {
      Json o = Json::list(std::vector<double>{double(e.kind), double(e.group), e.x, e.z, e.y, e.yaw, e.vx, e.vz, e.tx, e.tz, e.timer, e.phase});
      o.push(e.state), o.push(e.life);
      list.push(o);
    }
    s["animals"] = list, s["next_group"] = next_group_, s["clock"] = clock_;
    s["density"] = density_, s["schools"] = schools_, s["stay"] = stay_, s["exchange"] = exchange_;
    s["arrived"] = arrived_, s["left"] = left_, s["spawn_wait"] = spawn_wait_;
    Json looks = Json::object();
    for (int k = 0; k < kKinds; ++k) looks[kSpecies[k].name] = looks_[size_t(k)].describe();
    s["looks"] = looks;
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    animals_.clear();
    for (const auto& o : s.get("animals").items()) {
      if (o.size() < 13) continue;
      Animal e;
      e.kind = std::clamp(int(o[0].number()), 0, kKinds - 1), e.group = int(o[1].number());
      e.x = o[2].number(), e.z = o[3].number(), e.y = o[4].number(), e.yaw = o[5].number();
      e.vx = o[6].number(), e.vz = o[7].number(), e.tx = o[8].number(), e.tz = o[9].number();
      e.timer = o[10].number(), e.phase = o[11].number(), e.state = o[12].string();
      e.life = o.size() > 13 ? o[13].number() : -1;
      animals_.push_back(e);
    }
    next_group_ = s.integer("next_group", 0), clock_ = s.num("clock", 0);
    density_ = s.num("density", .4), schools_ = s.num("schools", -1), stay_ = s.num("stay", 120), exchange_ = s.flag("exchange", true);
    arrived_ = s.integer("arrived", 0), left_ = s.integer("left", 0), spawn_wait_ = s.num("spawn_wait", 0);
    for (int k = 0; k < kKinds; ++k) {
      const Json& l = s.get("looks").get(kSpecies[k].name);
      looks_[size_t(k)] = l.is_object() ? body::read(l) : default_look(k);
    }
    publish(ctx);
  }

 private:
  std::vector<Animal> animals_;
  int next_group_ = 0;
  double clock_ = 0, published_ = -1;
  size_t published_count_ = 0;
  // Ocean exchange.
  double density_ = .4, schools_ = -1, stay_ = 120, spawn_wait_ = 0;
  std::vector<Design> looks_ = [] {
    std::vector<Design> v;
    for (int k = 0; k < kKinds; ++k) v.push_back(default_look(k));
    return v;
  }();
  bool exchange_ = true;
  int arrived_ = 0, left_ = 0;

  // Rebuild from the record when it was written by someone else (a load
  // from data, or a reset of the record).
  void sync(Context& ctx) {
    auto it = ctx.records.find("fauna.animals");
    size_t have = it == ctx.records.end() ? 0 : it->second.size();
    // Only a record changed from outside since our last publish counts.
    if (have == published_count_ || have == animals_.size()) return;
    animals_.clear();
    if (!have) return;
    int g = 0;
    for (const auto& o : it->second.items()) {
      Animal e;
      try {
        e.kind = kind_of(o[0].string());
      } catch (const Error&) {
        continue;
      }
      e.x = o[1].number(), e.y = o[2].number(), e.z = o[3].number(), e.yaw = o[4].number();
      e.state = o.size() > 5 ? o[5].string() : "idle";
      e.group = g++ / 6, e.tx = e.x, e.tz = e.z;
      animals_.push_back(e);
    }
    next_group_ = g;
  }

  void publish(Context& ctx) {
    Json list = Json::array();
    for (const auto& e : animals_) {
      Json o = Json::array();
      o.push(kSpecies[e.kind].name), o.push(e.x), o.push(e.y), o.push(e.z), o.push(e.yaw), o.push(e.state);
      list.push(o);
    }
    ctx.records["fauna.animals"] = list;
    published_ = clock_, published_count_ = animals_.size();
  }

  Json stats() const {
    Json r = Json::object();
    r["total"] = int(animals_.size());
    Json by = Json::object(), states = Json::object();
    std::map<std::string, int> s;
    for (const auto& sp : kSpecies) by[sp.name] = 0;
    for (const auto& e : animals_) by[kSpecies[e.kind].name] = by.get(kSpecies[e.kind].name).number() + 1, ++s[e.state];
    for (const auto& [k, v] : s) states[k] = v;
    r["species"] = by, r["states"] = states;
    Json o = Json::object();
    std::map<int, int> schools;
    for (const auto& e : animals_)
      if (e.kind == kSeaFish) schools[e.group] = 1;
    o["schools"] = int(schools.size()), o["arrived"] = arrived_, o["left"] = left_;
    o["target"] = schools_ < 0 ? Json("auto") : Json(schools_);
    o["stay"] = stay_, o["exchange"] = exchange_;
    r["ocean"] = o;
    return r;
  }

  // ---------------------------------------------------------------- habitat
  static double slope(const Context& ctx, int x, int z) {
    const int n = ctx.n;
    int x0 = std::max(0, x - 1), x1 = std::min(n - 1, x + 1), z0 = std::max(0, z - 1), z1 = std::min(n - 1, z + 1);
    return std::max(std::fabs(ctx.height(x1, z) - ctx.height(x0, z)) / std::max(1, x1 - x0),
                    std::fabs(ctx.height(x, z1) - ctx.height(x, z0)) / std::max(1, z1 - z0));
  }
  static bool fits(const Context& ctx, int kind, double x, double z) {
    if (x < 1 || z < 1 || x > ctx.n - 2 || z > ctx.n - 2) return false;
    double d = ctx.depth(x, z);
    switch (kSpecies[kind].habitat) {
      case Water: {
        if (kind != kSeaFish) return d > .45;
        const Channel* sea = ctx.find("hydro.sea");
        return d > .6 && sea && sea->data[size_t(ctx.index(x, z))] > 0;
      }
      case Air: return true;
      default: return d < .12 && slope(ctx, int(x), int(z)) < 1.1;
    }
  }
  std::vector<int> habitat(Context& ctx, int kind) {
    const int n = ctx.n;
    std::vector<float> near_tree(size_t(n) * n, 0), near_house(size_t(n) * n, 0);
    auto mark = [&](std::vector<float>& g, double x, double z, int r) {
      for (int dz = -r; dz <= r; ++dz)
        for (int dx = -r; dx <= r; ++dx) {
          int jx = int(x) + dx, jz = int(z) + dz;
          if (jx >= 0 && jz >= 0 && jx < n && jz < n) g[size_t(jz) * n + jx] = 1;
        }
    };
    auto trees = ctx.records.find("flora.instances");
    if (trees != ctx.records.end())
      for (const auto& t : trees->second.items())
        if (t.size() >= 3) mark(near_tree, t[1].number(), t[2].number(), 6);
    auto sites = ctx.records.find("settlement.sites");
    if (sites != ctx.records.end())
      for (const auto& s : sites->second.items()) mark(near_house, s.num("x", 0), s.num("z", 0), 26);
    std::vector<int> spots;
    std::string prefers = kSpecies[kind].prefers;
    for (int z = 2; z < n - 2; z += 2)
      for (int x = 2; x < n - 2; x += 2) {
        if (!fits(ctx, kind, x, z)) continue;
        size_t k = size_t(z) * n + x;
        if (prefers == "forest" && trees != ctx.records.end() && trees->second.size() && !near_tree[k]) continue;
        if (prefers == "meadow" && (near_tree[k] || slope(ctx, x, z) > .35)) continue;
        if (kind != 1 && kSpecies[kind].habitat == Land && near_house[k] && prefers != "meadow") continue;  // wild animals keep away
        spots.push_back(int(k));
      }
    return spots;  // sampled every 2 m: each spot stands for 4 cells
  }

  int group(Context& ctx, int kind, double x, double z, int count, double radius, Rng& r) {
    const Species& sp = kSpecies[kind];
    if (count < 0) count = sp.herd_min + int(r() * (sp.herd_max - sp.herd_min + 1));
    int g = next_group_++, made = 0;
    for (int i = 0; i < count && animals_.size() < kMax; ++i)
      for (int tries = 0; tries < 30; ++tries) {
        double a = r() * 2 * M_PI, d = std::sqrt(r()) * radius, px = x + std::cos(a) * d, pz = z + std::sin(a) * d;
        if (!fits(ctx, kind, px, pz)) continue;
        Animal e;
        e.kind = kind, e.group = g, e.x = px, e.z = pz, e.tx = px, e.tz = pz;
        e.yaw = r() * 2 * M_PI, e.timer = r() * 6, e.phase = r() * 6.28;
        e.y = altitude(ctx, e);
        animals_.push_back(e);
        ++made;
        break;
      }
    return made;
  }

  static double altitude(const Context& ctx, const Animal& e) {
    double ground = ctx.height(e.x, e.z);
    switch (kSpecies[e.kind].habitat) {
      case Water: return ground + ctx.depth(e.x, e.z) * .45;
      case Air: return std::max(ground, ground + ctx.depth(e.x, e.z)) + 11 + 3 * std::sin(e.phase * .3);
      default: return ground;
    }
  }

  // ---------------------------------------------------------------- ocean
  static double abundance(const Context& ctx) {
    auto it = ctx.records.find("planet.state");
    return it == ctx.records.end() ? 1 : it->second.get("ocean").num("fish", 1);
  }
  // Border cells of the map where deep sea water opens to the ocean.
  static std::vector<int> gates(const Context& ctx) {
    std::vector<int> out;
    const Channel* sea = ctx.find("hydro.sea");
    if (!sea || sea->n != ctx.n) return out;
    const int n = ctx.n;
    for (int t = 0; t < n; ++t)
      for (int k : {t, (n - 1) * n + t, t * n, t * n + n - 1})
        if (sea->data[size_t(k)] > 0 && ctx.depth(k % n, k / n) > .6) out.push_back(k);
    return out;
  }
  bool sea_open(const Context& ctx) const { return exchange_ && !gates(ctx).empty(); }
  // Give the newest group of sea fish its stay.
  void settle_in(Rng& r, const char* state) {
    int g = next_group_ - 1;
    double life = stay_ * (.5 + r());
    for (auto& e : animals_)
      if (e.group == g && e.kind == kSeaFish) e.life = life, e.state = state;
  }
  // Keep the number of schools near the target: new ones swim in through a
  // sea edge; the ones that stayed long enough swim out in step().
  void exchange(Context& ctx, double dt) {
    if (!exchange_) return;
    auto in = gates(ctx);
    if (in.empty()) return;
    const int n = ctx.n;
    double target = schools_;
    if (target < 0) {
      int cells = 0;
      for (float v : ctx.find("hydro.sea")->data) cells += v > 0;
      target = std::max(1.0, std::round(cells / 10000.0 * density_ * 4 * abundance(ctx)));
    }
    std::map<int, int> schools;
    for (const auto& e : animals_)
      if (e.kind == kSeaFish) schools[e.group] = 1;
    spawn_wait_ -= dt;
    if (double(schools.size()) >= target || spawn_wait_ > 0 || animals_.size() >= kMax) return;
    Rng r(uint32_t(clock_ * 7919) + uint32_t(arrived_) * 31 + 11);
    int k = in[size_t(r() * in.size()) % in.size()];
    double x = clamp(k % n, 2.5, n - 3.5), z = clamp(k / n, 2.5, n - 3.5);
    int made = group(ctx, kSeaFish, x, z, -1, 4, r);
    if (made) settle_in(r, "arrive"), arrived_ += made;
    spawn_wait_ = 3 + r() * 5;
  }

  // ---------------------------------------------------------------- behaviour
  void step(Context& ctx, double dt) {
    const Channel* current = ctx.find("hydro.current");
    if (current && (current->n != ctx.n || current->comps != 2)) current = nullptr;
    std::vector<int> exits;
    bool exits_ready = false;
    std::vector<size_t> gone;
    double hour = world_hour(ctx, 12);
    bool night = hour < 5 || hour > 21;
    // People to flee from.
    std::vector<Vec2> people;
    auto pa = ctx.records.find("people.agents");
    if (pa != ctx.records.end())
      for (const auto& p : pa->second.items())
        if (p.size() >= 5 && p[4].string() != "home") people.push_back({p[0].number(), p[2].number()});
    // Group centroids and headings.
    struct G {
      double x = 0, z = 0, vx = 0, vz = 0;
      int n = 0;
    };
    std::map<int, G> groups;
    for (const auto& e : animals_) {
      G& g = groups[e.group];
      g.x += e.x, g.z += e.z, g.vx += e.vx, g.vz += e.vz, ++g.n;
    }
    for (auto& [k, g] : groups) g.x /= g.n, g.z /= g.n, g.vx /= g.n, g.vz /= g.n;
    Rng r(uint32_t(clock_ * 1000) * 2654435761u + 7);
    for (size_t i = 0; i < animals_.size(); ++i) {
      Animal& e = animals_[i];
      const Species& sp = kSpecies[e.kind];
      const G& g = groups[e.group];
      e.phase += dt * (e.kind == 3 ? 14 : 3);
      double ax = 0, az = 0, speed = sp.walk;
      // Sea fish whose stay is over head for the nearest opening to the sea.
      if (e.kind == kSeaFish && e.life >= 0) {
        e.life -= dt;
        if (e.life <= 0 && e.state != "leave") {
          if (!exits_ready) exits = gates(ctx), exits_ready = true;
          double best = 1e18;
          for (int k : exits) {
            double d = std::hypot(k % ctx.n - e.x, k / ctx.n - e.z);
            if (d < best) best = d, e.tx = k % ctx.n, e.tz = k / ctx.n;
          }
          if (best < 1e18) e.state = "leave";
          else e.life = stay_;  // no way out right now; stay on
        }
      }
      // Flee from the nearest person inside the fear radius.
      double fx = 0, fz = 0, fd = 1e9;
      for (const auto& p : people) {
        double d = std::hypot(e.x - p.x, e.z - p.z);
        if (d < fd) fd = d, fx = e.x - p.x, fz = e.z - p.z;
      }
      if (sp.habitat == Land && fd < sp.fear) {
        e.state = "flee", speed = sp.run;
        ax = fx / std::max(fd, .1), az = fz / std::max(fd, .1);
        e.tx = e.x + ax * sp.fear, e.tz = e.z + az * sp.fear;
      } else if (sp.habitat == Land && night) {
        e.state = "rest", speed = 0;
      } else {
        e.timer -= dt;
        if (e.state != "leave" && (e.timer <= 0 || std::hypot(e.tx - e.x, e.tz - e.z) < .8)) {
          // New wander goal near the group (birds roam further).
          double reach = e.kind == 3 ? 45 : e.kind == 2 || e.kind == kSeaFish ? 25 : 12;
          for (int t = 0; t < 8; ++t) {
            double a = r() * 2 * M_PI, d = r() * reach, tx = g.x + std::cos(a) * d, tz = g.z + std::sin(a) * d;
            if (e.kind == 3) tx = clamp(tx, 4, ctx.n - 5), tz = clamp(tz, 4, ctx.n - 5);
            if (fits(ctx, e.kind, tx, tz)) {
              e.tx = tx, e.tz = tz;
              break;
            }
          }
          e.timer = 4 + r() * 10;
          bool graze = sp.habitat == Land && r() < .45;
          e.state = graze ? "graze" : "walk";
        }
        if (e.state == "graze") speed = 0;
        double dx = e.tx - e.x, dz = e.tz - e.z, d = std::hypot(dx, dz);
        if (d > 1e-6) ax = dx / d, az = dz / d;
        // Keep the group together.
        double cx = g.x - e.x, cz = g.z - e.z, cd = std::hypot(cx, cz);
        double pull = e.kind == 3 ? .5 : .25;
        if (cd > 3) ax += cx / cd * pull, az += cz / cd * pull;
        if (e.kind == 3 || e.kind == 4 || e.kind == kSeaFish) {  // align with the flock or school
          double vl = std::hypot(g.vx, g.vz);
          if (vl > .1) ax += g.vx / vl * .6, az += g.vz / vl * .6;
        }
      }
      // Separation from close neighbours of the same group.
      double personal = e.kind == 3 ? 1.6 : e.kind == 1 ? .9 : 1.3;
      for (size_t j = 0; j < animals_.size(); ++j) {
        const Animal& o = animals_[j];
        if (j == i || o.group != e.group) continue;
        double dx = e.x - o.x, dz = e.z - o.z, d = std::hypot(dx, dz);
        if (d < personal && d > 1e-6) ax += dx / d * (personal - d) * 1.5, az += dz / d * (personal - d) * 1.5;
      }
      double al = std::hypot(ax, az);
      double tvx = al > 1e-6 ? ax / al * speed : 0, tvz = al > 1e-6 ? az / al * speed : 0;
      double blend = 1 - std::exp(-dt * (e.kind == 3 ? 1.5 : 4));
      e.vx += (tvx - e.vx) * blend, e.vz += (tvz - e.vz) * blend;
      double cu = 0, cv = 0;
      if (current && sp.habitat == Water) {
        size_t k = size_t(ctx.index(e.x, e.z)) * 2;
        cu = current->data[k] * .8, cv = current->data[k + 1] * .8;  // carried by the current
      }
      double nx = e.x + (e.vx + cu) * dt, nz = e.z + (e.vz + cv) * dt;
      if (e.state == "leave" && (nx < 1.5 || nz < 1.5 || nx > ctx.n - 2.5 || nz > ctx.n - 2.5)) {
        gone.push_back(i);  // out to the open sea
        continue;
      }
      if (fits(ctx, e.kind, nx, nz)) e.x = nx, e.z = nz;
      else {  // blocked: stop and pick another goal
        e.vx = e.vz = 0;
        e.timer = 0;
      }
      if (std::hypot(e.vx, e.vz) > .05) e.yaw = std::atan2(e.vx, e.vz);
      e.y = altitude(ctx, e);
    }
    for (auto it = gone.rbegin(); it != gone.rend(); ++it) animals_.erase(animals_.begin() + long(*it));
    left_ += int(gone.size());
  }
};

}  // namespace
TESSERA_ENGINE(Fauna, "fauna")
}  // namespace tessera
