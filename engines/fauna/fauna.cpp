// Fauna engine: herds, flocks and schools driven by a data species table,
// Froude-number gait selection, distance-driven animation and needs.
//
// Reads terrain.height, hydro.depth, hydro.sea, hydro.current,
// flora.instances, settlement.sites, people.agents, planet.state and the
// game clock. Writes record fauna.animals:
// [[kind, x, y, z, yaw, state], ...].
#include <algorithm>
#include <array>
#include <cmath>
#include <map>

#include "fauna.hpp"
#include "species_table.inc"
#include "tessera/body/body.hpp"
#include "tessera/kernel.hpp"

namespace tessera {
namespace {

enum Habitat { Land, Water, Air };

struct Species {
  std::string name, mover, body, diet, prefers;
  Habitat habitat = Land;
  bool avoid_settlement = false;
  double walk = 1, run = 4, leg_length = .6, fear = 10;
  int herd_min = 1, herd_max = 4;
  double roam = 12, personal = 1.2, cohesion = .25, align = 0;
  double active_from = 5, active_to = 21;
  double hunger_rate = .0004, thirst_rate = .0003, fatigue_rate = .0002;

  bool is_sea() const { return habitat == Water && prefers == "sea"; }
  bool active_at(double hour) const {
    if (active_from <= 0 && active_to >= 24) return true;
    if (active_from <= active_to) return hour >= active_from && hour <= active_to;
    return hour >= active_from || hour <= active_to;
  }
};

Habitat parse_habitat(const std::string& s) {
  if (s == "land") return Land;
  if (s == "water") return Water;
  if (s == "air") return Air;
  throw Error("habitat must be land, water or air");
}

const char* habitat_name(Habitat h) { return h == Water ? "water" : h == Air ? "air" : "land"; }

Species species_from(const Json& o) {
  if (!o.is_object()) throw Error("species entry must be an object");
  Species s;
  s.name = o.text("name", "");
  if (s.name.empty()) throw Error("species needs a non-empty name");
  s.habitat = parse_habitat(o.text("habitat", "land"));
  s.mover = o.text("mover", s.habitat == Water ? "wader" : "hoof");
  s.body = o.text("body", s.habitat == Air ? "bird" : s.habitat == Water ? "fish" : "deer");
  s.diet = o.text("diet", "herbivore");
  s.prefers = o.text("prefers", s.habitat == Water ? "water" : "any");
  s.avoid_settlement = o.flag("avoid_settlement", false);
  s.walk = clamp(o.num("walk", 1.0), .05, 30.0);
  s.run = clamp(o.num("run", std::max(s.walk, 3.0)), s.walk, 40.0);
  s.leg_length = clamp(o.num("leg_length", .6), .05, 4.0);
  s.fear = clamp(o.num("fear", 0.0), 0.0, 100.0);
  s.herd_min = std::clamp(o.integer("herd_min", 1), 1, 100);
  s.herd_max = std::clamp(o.integer("herd_max", s.herd_min), s.herd_min, 100);
  s.roam = clamp(o.num("roam", 12.0), 2.0, 200.0);
  s.personal = clamp(o.num("personal", 1.2), .2, 10.0);
  s.cohesion = clamp(o.num("cohesion", .25), 0.0, 5.0);
  s.align = clamp(o.num("align", 0.0), 0.0, 5.0);
  if (o.has("active_hours") && o.get("active_hours").is_array() && o.get("active_hours").size() >= 2) {
    s.active_from = clamp(o.get("active_hours")[0].number(), 0.0, 24.0);
    s.active_to = clamp(o.get("active_hours")[1].number(), 0.0, 24.0);
  }
  s.hunger_rate = clamp(o.num("hunger_rate", .0004), 0.0, .1);
  s.thirst_rate = clamp(o.num("thirst_rate", .0003), 0.0, .1);
  s.fatigue_rate = clamp(o.num("fatigue_rate", .0002), 0.0, .1);
  return s;
}

Json species_to_json(const Species& s) {
  Json o = Json::object();
  o["name"] = s.name, o["habitat"] = habitat_name(s.habitat), o["mover"] = s.mover, o["body"] = s.body;
  o["diet"] = s.diet, o["prefers"] = s.prefers, o["avoid_settlement"] = s.avoid_settlement;
  o["walk"] = s.walk, o["run"] = s.run, o["leg_length"] = s.leg_length, o["fear"] = s.fear;
  o["herd_min"] = s.herd_min, o["herd_max"] = s.herd_max, o["roam"] = s.roam;
  o["personal"] = s.personal, o["cohesion"] = s.cohesion, o["align"] = s.align;
  o["active_hours"] = Json::list(std::vector<double>{s.active_from, s.active_to});
  o["hunger_rate"] = s.hunger_rate, o["thirst_rate"] = s.thirst_rate, o["fatigue_rate"] = s.fatigue_rate;
  return o;
}

constexpr size_t kMax = 3000;

struct Animal {
  int kind = 0, group = 0;
  double x = 0, z = 0, y = 0, yaw = 0, vx = 0, vz = 0;
  double tx = 0, tz = 0, timer = 0, phase = 0;
  double dist_phase = 0;  // locomotion cycles accumulated from distance travelled
  double hunger = .2, thirst = .2, fatigue = .1, fear = 0;
  double bolts = 0, from_x = 0, from_z = 0;  // seconds to run yet, and from where
  double dry = 0;    // seconds before it looks for water again, having found none
  double life = -1;  // seconds a sea fish stays before heading out; < 0 resident
  std::string state = "idle";
};

// Dimensionless Froude number Fr = v^2 / (g * L) chooses walk, trot or run,
// and gives the stride matching quadruped_motion's hip swing angle A.
struct Gait {
  std::string clip;
  double stride;  // metres travelled per full animation cycle
};

Gait gait_for(double speed, double leg_length) {
  const double L = std::max(.1, leg_length);
  const double fr = speed * speed / (9.81 * L);
  // Larger ungulates transition slightly earlier (~0.45 / 2.2) than small quadrupeds (~0.58 / 2.5).
  const double walk_trot = L >= .7 ? .45 : L <= .4 ? .58 : .58 - .13 * (L - .4) / .3;
  const double trot_run = L >= .7 ? 2.2 : L <= .4 ? 2.5 : 2.5 - .3 * (L - .4) / .3;
  if (fr < walk_trot) return {"walk", 4.0 * L * std::sin(.32)};
  if (fr < trot_run) return {"trot", 4.0 * L * std::sin(.45)};
  return {"run", 4.0 * L * std::sin(.70)};
}

class Fauna : public Engine {
 public:
  Fauna() { load_default_species(); }

  std::string name() const override { return "fauna"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "fauna";
    d["version"] = kVersion;
    d["summary"] = "Animals: herds, flocks and schools driven by a species table, Froude-number gaits, distance-driven animation and needs (hunger, thirst, fatigue, fear).";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "terrain.drifts", "terrain.cover", "flora.turf", "weather.snow", "sand.depth", "stone.instances", "stone.face", "settlement.edge", "settlement.bridges", "hydro.depth", "hydro.sea", "hydro.current", "flora.instances", "settlement.sites", "people.agents", "fire.fires", "grime.film", "physics.bodies", "physics.contacts", "planet.state", "weather.state", "game clock"});
    declare(d, R"J({
      "fauna.animals":{"kind":"rows","for":"engines","holds":["species, id from kinds","x, m","y, m","z, m","yaw, radians","what it does","length, m","width without wings, m","height, m","middle of that above y, m","speed ahead, m/s"],
        "when":"every 0.2 s while they move, each tick while there are bodies"},
      "fauna.riders":{"kind":"rows","for":"engines","holds":{"id":"from fauna.ride","x":"m","y":"m","z":"m","yaw":"radians","speed":"m/s","clip":"the gait","along":"m of its path gone","length":"of the mount, m","width":"m"},
        "when":"each tick while there is a mount"},
      "fauna.forms":{"kind":"list","for":"host","holds":{"id":"from fauna.embody","of":"the body in physics.bodies that carries it, 0 for none","body":"its archetype","position":"[x,y,z] m","ahead":"unit vector","up":"unit vector",
        "clip":"its motion","phase":"0..1 of the clip","effort":"speed of its motion against the usual","strain?":"of a larva: [drawn together, mouth open at the head, at the other end], each 0..1","mood?":"of a larva: rests | roused | spits | spent","breath?":"s from one breath of the machinery in it to the next, for one that is part machine","beat?":"0..1 of that breath now. A place whose charge is [much, far] shines much times (0.1 + 0.9 w), w = 0.5 + 0.5 cos(2 pi (beat - 0.6 far)) squared: the light sets out from its source and arrives at far = 1 later"},"when":"each tick while there is one"},
      "fauna.spits":{"kind":"list","for":"engines","holds":{"form":"id of the form that spits","body":"the body that carries it","at":"[x,y,z] m, its mouth","velocity":"[x,y,z] m/s","volume":"m3 of acid that left it in this tick"},"when":"in ticks in which a larva spits, else absent"},
      "fauna.moves":{"kind":"rows","for":"engines","holds":["the body in physics.bodies","velocity it makes for along x, m/s","y","z","spin about x, rad/s","y","z"],
        "when":"each tick while a form crawls or rolls; absent when none does"},
      "fauna.joints":{"kind":"table","for":"engines","holds":["the body in physics.bodies that carries the form, 0 for none","where the joint is along it at rest, m from its middle","x, m","y, m","z, m","the way ahead there, x","y","z","the way up there, x","y","z","half the thickness of the form, m"],
        "when":"each tick; the joints of every larva, from the middle one"},
      "fauna.dust":{"kind":"table","for":"host","holds":["x, m","y, m","z, m","radius, m","thickness 0..0.5"],
        "when":"each tick while dust hangs in the air"}})J");
    d["presents"] = true;
    std::vector<std::string> kinds;
    for (const auto& s : species_) kinds.push_back(s.name);
    d["species"] = Json::list(kinds);
    Json& o = d["ops"];
    o["reset"] = op_spec("Remove every animal.", Json::object());
    o["species"] = op_spec("Read the species table or add a new species without changing code.",
                           Json::parse(R"J({"add":"optional species object {name, habitat, body, walk, run, leg_length, fear, herd_min, herd_max, prefers, diet, active_hours, ...}","reset":"bool: restore the built-in species table"})J"));
    o["populate"] = op_spec("Place herds where each species likes to live.",
                            Json::parse(R"({"density":"herds per hectare of suitable ground, default 0.4","species":"list, default all","seed":"default world seed"})"));
    o["spawn"] = op_spec("Place one group near a point.", Json::parse(R"({"kind":"species name from fauna.species","count":"default herd size","x":"metres","z":"metres","radius":"default 8"})"));
    o["remove"] = op_spec("Remove animals by species and/or area.", Json::parse(R"({"kind":"species, default all","circle":"{x,z,r}"})"));
    o["ride"] = op_spec("Set a mount, with or without a rider, going along a route: it walks, trots or gallops by its speed, its hair and the rider's hair and cloth stream in the air that passes them, and its feet raise dust on dry ground.",
                        Json::parse(R"J({"path":"[[x,z],...], at least two points","speed":"m/s, 0..20, default 9","loop":"bool: start again at the end, default it stops there","at":"metres of the path already gone","running":"bool: start at speed, default true","horse":"equine preset (horse, pony, draft_horse, foal, donkey, zebra) or {preset|archetype, params, colors}, default horse","rider":"biped preset or design, default man; false for none","cloth":"what the rider has on that hangs loose: a list as in people.wear, or an sRGB colour for a cape, scarf and sash, false for none","mane":"bool, default true"})J"));
    o["pace"] = op_spec("Change the speed of a mount; it walks, trots or gallops as that speed asks.", Json::parse(R"({"id":"from fauna.ride, default the first","speed":"m/s, 0..20"})"));
    o["dismiss"] = op_spec("Take a mount away.", Json::parse(R"({"id":"from fauna.ride, default all"})"));
    o["embody"] = op_spec("Set a living form at a place or on a physics body that carries it, change one or take it away. It stays there and goes through its motion: a larva writhes in bouts, with cramps, while swellings run along it and lumps push out here and there, a medusa closes and opens its bell, a whale swims on the spot, a bunch of eggs swings from the place it is put at. What is part machine (bio_jellyfish, bio_whale, silk_egg) is shown as two meshes, the second named as the first with _works, whose light goes out from its source with every breath.",
                         Json::parse(R"J({"id":"form to change or remove; omit for a new one","of":"id of the physics body that carries it, its middle in the middle of that","position":"[x,y,z] of its middle, when nothing carries it","up":"[x,y,z] the way its back points, in the axes of what carries it, default [0,1,0]","ahead":"[x,y,z] the way its head points, default [0,0,1]","body":"preset (grub, giant_grub, jellyfish, giant_jellyfish, bio_jellyfish, bio_whale, bio_whale_young, bio_whale_calf, silk_egg or any other) or {preset|archetype, params, colors}, default grub","clip":"default writhe for a larva, stroke for a medusa, swim for a cetacean, else idle","vigor":"0..1 how much it stirs, default 0.6","pace":"0.02..10 times the speed that its size gives it, default 1; less looks larger","hold":"what of a larva stays where it is put as it bends: middle, head (one that hangs by a rope) or tail, default middle","phase":"0..1 of the clip to begin at","strain":"[drawn together, mouth open at the head, mouth open at the other end] of a larva, each 0..1, as fauna.forms has it","slime":"0..1: slime that runs down over a larva as a sheet with fingers at its end, default 0","down":"[x,y,z] the way it runs, in the axes of the form; default down as the form lies","film":"{full: m, deep: [m, ...]}: how thick slime lies in 24 by 24 cells of the skin, as grime.film has it; default what grime says of the body that carries it, else sheets of its own","firm":"Pa: how firm the flesh of a larva is. It gives under its own weight, the more the bigger and the softer it is: it spreads flat on a floor, hangs through between two ends, and is heavier below where it hangs by one. Default 0, it keeps its shape","rest":"how its weight bears on it: floor, ends or hangs; default as it lies on what carries it","floor":"m from its middle down to what it lies on, default found","roam":"0..1: how often a larva on a loose body crawls a few strides or rolls over, default 0","range":"m from where it was put within which it stays, default 3","way":"[[x,y,z],...]: 3..200 places of a closed way it goes round by itself, its nose along it, leaning into the turns; [] to stay","speed":"m/s along that way, 0..100, default 0","along":"0..1 of the way to begin at, default 0","remove":"bool; without an id all of them"})J"));
    o["provoke"] = op_spec("Let larvae defend themselves against a body: when it comes near, one draws itself together and lets go a few times, turns its mouth to it if it gets about by itself, and spits acid at where it will be; a great one lets it fall from its lower end. As much as its size gives: 3.5 litres at 1.2 m, near the square of the length. What the acid does is up to grime. Returns {roused}, how many.",
                            Json::parse(R"J({"at":"id of a physics body","ids":"forms that do so, default all larvae","reach":"times the usual distance, that is 2.2 m and half its length from its skin, for those longer than 8 m 2.5 m and a sixth of its length to the side; default 1","rest":"s until one can do it again, two and a half times that for the great ones, which take turns; default 7","remove":"true to leave off"})J"));
    o["ocean"] = op_spec("Exchange of sea fish schools with the virtual ocean through the sea edges.",
                         Json::parse(R"J({"schools":"schools to keep in the map, or \"auto\" (sea area x density x planet.state ocean.fish)","stay":"mean seconds a school stays, 10..36000, default 120","exchange":"bool, default true"})J"));
    o["stats"] = op_spec("Counts by species, state, gait and average needs, plus ocean exchange.", Json::object());
    o["look"] = op_spec("Read or change how a species looks: a body of its archetype (quadruped, equine or hexapod on land, winged in the air, finned in water). Returns every look and the archetype catalogue.",
                        Json::parse(R"J({"kind":"species to change, optional","body":"preset name or {preset|archetype, params, colors, pattern}","reset":"bool: back to the default look"})J"));
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    sync(ctx);
    if (op == "reset") {
      animals_.clear(), riding_.clear(), forms_.clear();
      next_group_ = 0;
      publish(ctx), riding_.publish(ctx), forms_.publish(ctx);
      return stats();
    }
    if (op == "species") {
      if (a.flag("reset", false)) {
        load_default_species();
        animals_.clear();
        publish(ctx);
      }
      if (a.has("add")) {
        Species sp = species_from(a.get("add"));
        // Verify the body preset exists and matches the habitat archetype.
        Design look = body::preset(sp.body);
        if (!suits(sp, look)) throw Error("species '" + sp.name + "' needs a " + wanted(sp) + " body");
        int existing = find_species(sp.name);
        if (existing >= 0) species_[size_t(existing)] = sp, looks_[size_t(existing)] = look;
        else species_.push_back(sp), looks_.push_back(look);
      }
      Json list = Json::array();
      for (const auto& s : species_) list.push(species_to_json(s));
      Json r = Json::object();
      r["species"] = list;
      r["count"] = int(species_.size());
      return r;
    }
    if (op == "populate") {
      Rng r(uint32_t(a.num("seed", ctx.seed * 31 + 5)));
      double density = clamp(a.num("density", .4), 0, 5);
      density_ = density;
      std::vector<int> kinds;
      if (a.get("species").is_array())
        for (const auto& k : a.get("species").items()) kinds.push_back(kind_of(k.string()));
      else
        for (int i = 0; i < int(species_.size()); ++i) kinds.push_back(i);
      Json placed = Json::object();
      for (int k : kinds) {
        const Species& sp = species_[size_t(k)];
        auto spots = habitat(ctx, k);
        int herds = int(std::lround(spots.size() * 4 / 10000.0 * density * (sp.habitat == Air ? .5 : 1) * (sp.is_sea() ? abundance(ctx) : 1)));
        if (!spots.empty()) herds = std::max(herds, 1);
        int count = 0;
        for (int h = 0; h < herds && animals_.size() < kMax; ++h) {
          int cell = spots[size_t(r() * spots.size()) % spots.size()];
          count += group(ctx, k, cell % ctx.n, cell / ctx.n, -1, 6, r);
          if (sp.is_sea()) settle_in(r, "walk");
        }
        placed[sp.name] = count;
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
      if (species_[size_t(k)].is_sea() && made) settle_in(r, "walk");
      if (!made) throw Error(std::string("no ") + (species_[size_t(k)].habitat == Water ? "water" : "suitable ground") + " near the spawn point");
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
    if (op == "provoke") {
      Json out = forms_.provoke(ctx, a);
      forms_.publish(ctx);
      return out;
    }
    if (op == "embody") {
      Json out = forms_.set(ctx, a);
      forms_.publish(ctx);
      return out;
    }
    if (op == "ride" || op == "pace" || op == "dismiss") {
      Json out = op == "ride" ? riding_.add(ctx, a) : op == "pace" ? riding_.pace(a) : riding_.dismiss(a);
      riding_.publish(ctx);
      return out;
    }
    if (op == "look") {
      Json out = Json::object();
      if (a.has("kind")) {
        int k = kind_of(a.text("kind", ""));
        if (a.has("body")) {
          Design d = body::read(a.get("body"));
          const Species& sp = species_[size_t(k)];
          if (!suits(sp, d)) throw Error(sp.name + " needs a " + wanted(sp) + " body");
          looks_[size_t(k)] = d;
        } else if (a.flag("reset", false)) looks_[size_t(k)] = body::preset(species_[size_t(k)].body);
      }
      for (size_t k = 0; k < species_.size(); ++k) out[species_[k].name] = looks_[k].describe();
      Json r = Json::object();
      r["looks"] = out;
      r["archetypes"] = body::describe_archetypes();
      return r;
    }
    throw Error("fauna has no op '" + op + "'");
  }

  bool tick(Context& ctx, double dt) override {
    sync(ctx);
    dt = std::min(dt, .25);
    if (!riding_.empty()) riding_.step(ctx, dt), riding_.publish(ctx);
    if (!forms_.empty()) forms_.step(ctx, dt), forms_.publish(ctx);
    if (animals_.empty() && !sea_open(ctx)) return false;
    exchange(ctx, dt);
    if (animals_.empty()) return false;
    step(ctx, dt);
    clock_ += dt;
    if (clock_ - published_ >= .2 || published_count_ != animals_.size() || ctx.records.count("physics.bodies")) publish(ctx);
    return false;  // animals never settle; they do not hold bake open
  }

  void present(Context& ctx, Scene& scene) override {
    sync(ctx);
    riding_.present(scene), forms_.present(ctx, scene);
    // As fine as it is seen, for bodies that come in several levels.
    const auto level_of = [&](const Animal& e) {
      if (!paced(looks_[size_t(e.kind)])) return 0;
      if (!scene.has_eye) return 1;
      const double d = std::hypot(e.x - scene.eye[0], e.y + 1 - scene.eye[1], e.z - scene.eye[2]);
      // An insect a metre long is seen as well as a horse at twice the distance.
      const double size = looks_[size_t(e.kind)].type == "hexapod" ? looks_[size_t(e.kind)].get("length") / 2 : 1;
      return d < 10 * size ? 0 : d < 35 * size ? 1 : 2;
    };
    std::map<std::pair<size_t, int>, std::vector<const Animal*>> seen;
    for (const auto& e : animals_)
      if (e.kind >= 0 && size_t(e.kind) < species_.size()) seen[{size_t(e.kind), level_of(e)}].push_back(&e);
    for (const auto& [which, herd] : seen) {
      const size_t k = which.first;
      const bool levels = paced(looks_[k]);
      Mesh m = *body::cached(looks_[k], which.second);
      m.name = "animal_" + species_[k].name + (!levels || which.second == 1 ? "" : which.second == 0 ? "_near" : "_far");
      if (!levels)
        m.material = species_[k].habitat == Water ? Material{.28f, .25f, 0, .85f}
                   : species_[k].habitat == Air   ? Material{.72f, 0, .45f, .25f}
                                                  : Material{.88f, 0, .65f, .12f};
      const Skin& skin = *m.skin;
      auto& list = scene.instances[m.name];
      for (const Animal* one : herd) {
        const Animal& e = *one;
        std::string clip = clip_of(e);
        int ci = skin.clip(clip);
        Instance in;
        in.x = float(e.x), in.y = float(e.y), in.z = float(e.z), in.yaw = float(e.yaw);
        in.clip = ci;
        if (species_[k].habitat == Land && clip != "idle" && clip != "graze") {
          double dur = (ci >= 0 && size_t(ci) < skin.clips.size()) ? double(skin.clips[size_t(ci)].duration) : 1.0;
          in.time = float(e.dist_phase * dur);
        } else {
          in.time = float(clock_ + e.phase);
        }
        list.push_back(in);
      }
      scene.add(std::move(m));
    }
  }

  static const char* wanted(const Species& sp) { return sp.habitat == Air ? "winged" : sp.habitat == Water ? "finned" : "quadruped, equine or hexapod"; }
  static bool paced(const Design& d) { return d.type == "equine" || d.type == "hexapod"; }  // it has paces and levels of detail
  static bool suits(const Species& sp, const Design& d) {
    if (sp.habitat == Land) return d.type == "quadruped" || paced(d);
    return d.type == wanted(sp);
  }
  Gait gait_of(const Animal& e, double v) const {
    if (paced(looks_[size_t(e.kind)])) {
      const body::Pace p = body::pace_of(looks_[size_t(e.kind)], std::max(v, .1));
      return {p.clip, p.stride};
    }
    return gait_for(v, species_[size_t(e.kind)].leg_length);
  }

  // Motion clip from what the animal is doing and its Froude-number gait.
  std::string clip_of(const Animal& e) const {
    const Species& sp = species_[size_t(e.kind)];
    double v = std::hypot(e.vx, e.vz);
    if (sp.habitat == Air) return v > sp.walk * .6 ? (std::sin(e.phase * .2) > -.3 ? "fly" : "glide") : "idle";
    if (sp.habitat == Water) return v > sp.walk * 1.6 ? "dart" : v > .05 ? "swim" : "idle";
    const Design& look = looks_[size_t(e.kind)];
    if (v < (look.type == "hexapod" ? .02 * std::sqrt(look.get("length")) : .08)) return (e.state == "graze" || e.state == "drink") ? "graze" : "idle";
    return gait_of(e, v).clip;
  }

  Json save(const Context&) const override {
    Json s = Json::object(), list = Json::array();
    for (const auto& e : animals_) {
      Json o = Json::list(std::vector<double>{double(e.kind), double(e.group), e.x, e.z, e.y, e.yaw, e.vx, e.vz, e.tx, e.tz, e.timer, e.phase});
      o.push(e.state), o.push(e.life), o.push(e.dist_phase), o.push(e.hunger), o.push(e.thirst), o.push(e.fatigue);
      o.push(e.bolts), o.push(e.from_x), o.push(e.from_z);
      list.push(o);
    }
    s["animals"] = list, s["next_group"] = next_group_, s["clock"] = clock_;
    s["density"] = density_, s["schools"] = schools_, s["stay"] = stay_, s["exchange"] = exchange_;
    s["arrived"] = arrived_, s["left"] = left_, s["spawn_wait"] = spawn_wait_;
    Json sp_list = Json::array(), looks = Json::object();
    for (size_t k = 0; k < species_.size(); ++k) {
      sp_list.push(species_to_json(species_[k]));
      looks[species_[k].name] = looks_[k].describe();
    }
    s["species"] = sp_list, s["looks"] = looks;
    if (!riding_.empty()) s["rides"] = riding_.save();
    if (!forms_.empty()) s["forms"] = forms_.save();
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    load_default_species();
    if (s.has("species") && s.get("species").is_array() && s.get("species").size() > 0) {
      species_.clear(), looks_.clear();
      for (const auto& row : s.get("species").items()) {
        Species sp = species_from(row);
        species_.push_back(sp);
        looks_.push_back(body::preset(sp.body));
      }
    }
    animals_.clear();
    for (const auto& o : s.get("animals").items()) {
      if (o.size() < 13) continue;
      Animal e;
      e.kind = std::clamp(int(o[0].number()), 0, int(species_.size()) - 1), e.group = int(o[1].number());
      e.x = o[2].number(), e.z = o[3].number(), e.y = o[4].number(), e.yaw = o[5].number();
      e.vx = o[6].number(), e.vz = o[7].number(), e.tx = o[8].number(), e.tz = o[9].number();
      e.timer = o[10].number(), e.phase = o[11].number(), e.state = o[12].string();
      e.life = o.size() > 13 ? o[13].number() : -1;
      if (o.size() > 20) e.bolts = o[18].number(), e.from_x = o[19].number(), e.from_z = o[20].number();
      if (o.size() > 17) e.dist_phase = o[14].number(), e.hunger = o[15].number(), e.thirst = o[16].number(), e.fatigue = o[17].number();
      animals_.push_back(e);
    }
    next_group_ = s.integer("next_group", 0), clock_ = s.num("clock", 0);
    density_ = s.num("density", .4), schools_ = s.num("schools", -1), stay_ = s.num("stay", 120), exchange_ = s.flag("exchange", true);
    arrived_ = s.integer("arrived", 0), left_ = s.integer("left", 0), spawn_wait_ = s.num("spawn_wait", 0);
    for (size_t k = 0; k < species_.size(); ++k) {
      const Json& l = s.get("looks").get(species_[k].name);
      looks_[k] = l.is_object() ? body::read(l) : body::preset(species_[k].body);
    }
    publish(ctx);
    riding_.load(ctx, s.has("rides") ? s.get("rides") : Json::array());
    riding_.publish(ctx);
    forms_.load(s.get("forms")), forms_.publish(ctx);
  }

 private:
  fauna::Riding riding_;
  fauna::Forms forms_;
  std::vector<Species> species_;
  std::vector<Design> looks_;
  std::vector<Animal> animals_;
  nav::CostField land_field_;
  double field_built_ = -1e9;
  uint64_t lying_ = 0;  // bodies that lay about when the field was built
  int next_group_ = 0;
  double clock_ = 0, published_ = -1;
  size_t published_count_ = 0;
  // Ocean exchange.
  double density_ = .4, schools_ = -1, stay_ = 120, spawn_wait_ = 0;
  bool exchange_ = true;
  int arrived_ = 0, left_ = 0;

  void load_default_species() {
    species_.clear(), looks_.clear();
    Json table = Json::parse(reinterpret_cast<const char*>(kSpeciesJson));
    for (const auto& row : table.items()) {
      Species sp = species_from(row);
      species_.push_back(sp);
      looks_.push_back(body::preset(sp.body));
    }
  }
  int find_species(const std::string& name) const {
    for (size_t i = 0; i < species_.size(); ++i)
      if (species_[i].name == name) return int(i);
    return -1;
  }
  int kind_of(const std::string& name) const {
    int k = find_species(name);
    if (k >= 0) return k;
    throw Error("unknown species '" + name + "'");
  }
  int sea_fish_kind() const {
    for (size_t i = 0; i < species_.size(); ++i)
      if (species_[i].is_sea()) return int(i);
    return -1;
  }

  void sync(Context& ctx) {
    auto it = ctx.records.find("fauna.animals");
    size_t have = it == ctx.records.end() ? 0 : it->second.size();
    if (have == published_count_ || have == animals_.size()) return;
    animals_.clear();
    if (!have) return;
    int g = 0;
    for (const auto& o : it->second.items()) {
      int k = find_species(o[0].string());
      if (k < 0) continue;
      Animal e;
      e.kind = k, e.x = o[1].number(), e.y = o[2].number(), e.z = o[3].number(), e.yaw = o[4].number();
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
      o.push(species_[size_t(e.kind)].name), o.push(e.x), o.push(e.y), o.push(e.z), o.push(e.yaw), o.push(e.state);
      for (double v : fauna::room_of(looks_[size_t(e.kind)])) o.push(v);
      o.push(std::hypot(e.vx, e.vz));
      list.push(o);
    }
    ctx.records["fauna.animals"] = list;
    published_ = clock_, published_count_ = animals_.size();
  }

  Json stats() const {
    Json r = Json::object();
    r["total"] = int(animals_.size());
    Json by = Json::object(), states = Json::object(), gaits = Json::object();
    std::map<std::string, int> s, g;
    for (const auto& sp : species_) by[sp.name] = 0;
    double sh = 0, st = 0, sf = 0;
    int land_n = 0;
    for (const auto& e : animals_) {
      const Species& sp = species_[size_t(e.kind)];
      by[sp.name] = by.get(sp.name).number() + 1;
      ++s[e.state];
      ++g[clip_of(e)];
      if (sp.habitat == Land) sh += e.hunger, st += e.thirst, sf += e.fatigue, ++land_n;
    }
    for (const auto& [k, v] : s) states[k] = v;
    for (const auto& [k, v] : g) gaits[k] = v;
    r["species"] = by, r["states"] = states, r["gaits"] = gaits;
    if (land_n > 0) {
      Json needs = Json::object();
      needs["hunger"] = std::round(sh / land_n * 1000) / 1000;
      needs["thirst"] = std::round(st / land_n * 1000) / 1000;
      needs["fatigue"] = std::round(sf / land_n * 1000) / 1000;
      r["needs"] = needs;
    }
    Json o = Json::object();
    std::map<int, int> schools;
    for (const auto& e : animals_)
      if (species_[size_t(e.kind)].is_sea()) schools[e.group] = 1;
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
  bool fits(const Context& ctx, int kind, double x, double z) const {
    if (x < 1 || z < 1 || x > ctx.n - 2 || z > ctx.n - 2) return false;
    const Species& sp = species_[size_t(kind)];
    double d = ctx.depth(x, z);
    switch (sp.habitat) {
      case Water: {
        if (!sp.is_sea()) return d > .45;
        const Channel* sea = ctx.find("hydro.sea");
        return d > .6 && sea && sea->data[size_t(ctx.index(x, z))] > 0;
      }
      case Air: return true;
      default: return d < .12 && slope(ctx, int(x), int(z)) < 1.1;
    }
  }
  std::vector<int> habitat(Context& ctx, int kind) const {
    const int n = ctx.n;
    const Species& sp = species_[size_t(kind)];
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
    for (int z = 2; z < n - 2; z += 2)
      for (int x = 2; x < n - 2; x += 2) {
        if (!fits(ctx, kind, x, z)) continue;
        size_t k = size_t(z) * n + x;
        if (sp.prefers == "forest" && trees != ctx.records.end() && trees->second.size() && !near_tree[k]) continue;
        if (sp.prefers == "meadow" && (near_tree[k] || slope(ctx, x, z) > .35)) continue;
        if (sp.avoid_settlement && sp.habitat == Land && near_house[k]) continue;
        spots.push_back(int(k));
      }
    return spots;
  }

  int group(Context& ctx, int kind, double x, double z, int count, double radius, Rng& r) {
    const Species& sp = species_[size_t(kind)];
    if (count < 0) count = sp.herd_min + int(r() * (sp.herd_max - sp.herd_min + 1));
    int g = next_group_++, made = 0;
    for (int i = 0; i < count && animals_.size() < kMax; ++i)
      for (int tries = 0; tries < 30; ++tries) {
        double a = r() * 2 * M_PI, d = std::sqrt(r()) * radius, px = x + std::cos(a) * d, pz = z + std::sin(a) * d;
        if (!fits(ctx, kind, px, pz)) continue;
        Animal e;
        e.kind = kind, e.group = g, e.x = px, e.z = pz, e.tx = px, e.tz = pz;
        e.yaw = r() * 2 * M_PI, e.timer = r() * 6, e.phase = r() * 6.28;
        e.hunger = .15 + r() * .35, e.thirst = .15 + r() * .35, e.fatigue = .05 + r() * .2;
        e.y = altitude(ctx, e);
        animals_.push_back(e);
        ++made;
        break;
      }
    return made;
  }

  double altitude(const Context& ctx, const Animal& e) const {
    double ground = ctx.height(e.x, e.z);
    switch (species_[size_t(e.kind)].habitat) {
      case Water: return ground + ctx.depth(e.x, e.z) * .45;
      case Air: return std::max(ground, ground + ctx.depth(e.x, e.z)) + 11 + 3 * std::sin(e.phase * .3);
      default: return tread_height(ctx, e.x, e.z);
    }
  }

  // Whether a cell is a walkable shoreline spot: dry, with water beside it.
  static bool shore(const Context& ctx, int x, int z) {
    const Channel* dep = ctx.find("hydro.depth");
    const int n = ctx.n;
    if (!dep || x < 2 || z < 2 || x > n - 3 || z > n - 3) return false;
    const float* d = &dep->data[size_t(z) * n + x];
    return *d < .1f && (d[1] > .08f || d[-1] > .08f || d[n] > .08f || d[-n] > .08f);
  }
  static bool nearest_shore(const Context& ctx, double x, double z, double reach, double& wx, double& wz) {
    if (!ctx.find("hydro.depth")) return false;
    double best = reach * reach;
    bool found = false;
    for (int gz = int(z - reach); gz <= int(z + reach) + 1; ++gz)
      for (int gx = int(x - reach); gx <= int(x + reach) + 1; ++gx) {
        const double d2 = (gx - x) * (gx - x) + (gz - z) * (gz - z);
        if (d2 < best && shore(ctx, gx, gz)) best = d2, wx = gx, wz = gz, found = true;
      }
    return found;
  }

  // Heads a thirsty animal for the nearest water; false when there is none about.
  static bool to_water(const Context& ctx, Animal& e) {
    if (e.dry > 0) return false;
    if (e.state == "drink" && shore(ctx, int(std::lround(e.tx)), int(std::lround(e.tz)))) return true;  // stays while the water lasts
    if (e.state == "drink") e.state = "idle", e.timer = 0;
    if (nearest_shore(ctx, e.x, e.z, 45, e.tx, e.tz)) return true;
    e.dry = 3;
    return false;
  }

  // ---------------------------------------------------------------- ocean
  static double abundance(const Context& ctx) {
    auto it = ctx.records.find("planet.state");
    return it == ctx.records.end() ? 1 : it->second.get("ocean").num("fish", 1);
  }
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
  bool sea_open(const Context& ctx) const { return exchange_ && sea_fish_kind() >= 0 && !gates(ctx).empty(); }
  void settle_in(Rng& r, const char* state) {
    int g = next_group_ - 1;
    double life = stay_ * (.5 + r());
    for (auto& e : animals_)
      if (e.group == g && species_[size_t(e.kind)].is_sea()) e.life = life, e.state = state;
  }
  void exchange(Context& ctx, double dt) {
    int sf = sea_fish_kind();
    if (!exchange_ || sf < 0) return;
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
      if (species_[size_t(e.kind)].is_sea()) schools[e.group] = 1;
    spawn_wait_ -= dt;
    if (double(schools.size()) >= target || spawn_wait_ > 0 || animals_.size() >= kMax) return;
    Rng r(uint32_t(clock_ * 7919) + uint32_t(arrived_) * 31 + 11);
    int k = in[size_t(r() * in.size()) % in.size()];
    double x = clamp(k % n, 2.5, n - 3.5), z = clamp(k / n, 2.5, n - 3.5);
    int made = group(ctx, sf, x, z, -1, 4, r);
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
    // People, active fires and land predators to flee from; herbivores for carnivores to hunt.
    std::vector<Vec2> people, fires, predators, prey;
    auto pa = ctx.records.find("people.agents");
    if (pa != ctx.records.end())
      for (const auto& p : pa->second.items())
        if (p.size() >= 5 && p[4].string() != "home") people.push_back({p[0].number(), p[2].number()});
    if (auto fi = ctx.records.find("fire.fires"); fi != ctx.records.end())
      for (const auto& f : fi->second.items())
        if (f.num("out", -1) < 0 && f.num("kw", 0) >= 20) fires.push_back({f.num("x", 0), f.num("z", 0)});
    for (const auto& a : animals_) {
      const Species& asp = species_[size_t(a.kind)];
      if (asp.habitat != Land) continue;
      if (asp.diet == "carnivore" && asp.active_at(hour) && a.state != "rest") predators.push_back({a.x, a.z});
      else if (asp.diet == "herbivore") prey.push_back({a.x, a.z});
    }
    // Woodland trees for cover and herbivore foraging.
    std::vector<Vec2> flora;
    auto fl = ctx.records.find("flora.instances");
    if (fl != ctx.records.end())
      for (const auto& t : fl->second.items())
        if (t.size() >= 3) flora.push_back({t[1].number(), t[2].number()});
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
    if (clock_ - field_built_ > 10 || land_field_.n != ctx.n || (clock_ - field_built_ > .5 && nav::lying(ctx) != lying_)) {
      lying_ = nav::lying(ctx);
      land_field_ = nav::build_cost(ctx, *nav::mover_of("hoof"));
      field_built_ = clock_;
    }
    // Whoever was struck runs from where the blow came from.
    std::map<int, V3> blows;
    if (auto it = ctx.records.find("physics.contacts"); it != ctx.records.end())
      for (const Json& c : it->second.items())
        if (c.text("with", "") == "animal") blows[c.integer("id", -1)] = {c.get("normal")[0].number(), 0, c.get("normal")[2].number()};
    Rng r(uint32_t(clock_ * 1000) * 2654435761u + 7);
    std::vector<nav::Agent> land_agents;
    std::vector<size_t> land_idx;
    for (size_t i = 0; i < animals_.size(); ++i) {
      Animal& e = animals_[i];
      const Species& sp = species_[size_t(e.kind)];
      const G& g = groups[e.group];
      e.phase += dt * (sp.habitat == Air ? 14 : 3);
      double ax = 0, az = 0, speed = sp.walk;

      // Update physiological needs (scaled by game clock pace when accelerated).
      double need_dt = dt * std::max(1.0, ctx.clock.scale / 60.0);
      e.hunger = clamp(e.hunger + sp.hunger_rate * need_dt, 0, 1);
      e.thirst = clamp(e.thirst + sp.thirst_rate * need_dt, 0, 1);
      e.dry = std::max(0.0, e.dry - dt);
      double move_effort = std::hypot(e.vx, e.vz) > sp.walk * 1.4 ? 4.0 : std::hypot(e.vx, e.vz) > .1 ? 1.5 : .5;
      e.fatigue = clamp(e.fatigue + sp.fatigue_rate * move_effort * need_dt, 0, 1);

      // Sea fish whose stay is over head for the nearest opening to the sea.
      if (sp.is_sea() && e.life >= 0) {
        e.life -= dt;
        if (e.life <= 0 && e.state != "leave") {
          if (!exits_ready) exits = gates(ctx), exits_ready = true;
          double best = 1e18;
          for (int k : exits) {
            double d = std::hypot(k % ctx.n - e.x, k / ctx.n - e.z);
            if (d < best) best = d, e.tx = k % ctx.n, e.tz = k / ctx.n;
          }
          if (best < 1e18) e.state = "leave";
          else e.life = stay_;
        }
      }

      // Flee from the nearest person, active fire, or (for herbivores) predator inside fear radius.
      double fx = 0, fz = 0, fd = 1e9;
      auto threat = [&](const std::vector<Vec2>& list) {
        for (const auto& p : list) {
          double d = std::hypot(e.x - p.x, e.z - p.z);
          if (d < fd) fd = d, fx = e.x - p.x, fz = e.z - p.z;
        }
      };
      threat(people);
      threat(fires);
      if (sp.diet == "herbivore") threat(predators);
      // Hungry carnivores track nearby herbivores within 35 m.
      double hx = 0, hz = 0, hd = 1e9;
      if (sp.habitat == Land && sp.diet == "carnivore" && sp.active_at(hour) && e.hunger > .35) {
        for (const auto& p : prey) {
          double d = std::hypot(p.x - e.x, p.z - e.z);
          if (d < hd) hd = d, hx = p.x - e.x, hz = p.z - e.z;
        }
      }
      if (auto hit = blows.find(int(i)); hit != blows.end()) e.bolts = 3, e.from_x = e.x + hit->second.x, e.from_z = e.z + hit->second.z;
      if (sp.habitat == Land && e.bolts > 0) {
        e.bolts -= dt, e.fear = 1, e.state = "flee", speed = sp.run;
        ax = e.x - e.from_x, az = e.z - e.from_z;
        e.tx = e.x + ax * 4, e.tz = e.z + az * 4;
      } else if (sp.habitat == Land && sp.fear > 0 && fd < sp.fear) {
        e.fear = clamp(1.0 - fd / sp.fear, .3, 1.0);
        e.state = "flee", speed = sp.run;
        ax = fx / std::max(fd, .1), az = fz / std::max(fd, .1);
        if (!flora.empty()) {  // bias away-vector towards nearby trees
          double best = 1e18, cx = 0, cz = 0;
          for (size_t t = 0; t < flora.size(); t += std::max<size_t>(1, flora.size() / 64)) {
            double dx = flora[t].x - e.x, dz = flora[t].z - e.z;
            if (dx * ax + dz * az <= 0) continue;
            double d2 = dx * dx + dz * dz;
            if (d2 < best && d2 > 4) best = d2, cx = dx, cz = dz;
          }
          if (best < 1600) {
            double cl = std::sqrt(best);
            ax += cx / cl * .35, az += cz / cl * .35;
          }
        }
        e.tx = e.x + ax * sp.fear, e.tz = e.z + az * sp.fear;
      } else if (hd < 35.0) {
        e.fear = std::max(0.0, e.fear - dt * .2);
        e.state = "hunt", speed = hd < 14.0 ? sp.run : sp.walk * 1.5;
        ax = hx / std::max(hd, .1), az = hz / std::max(hd, .1);
        e.tx = e.x + hx, e.tz = e.z + hz;
        if (hd < 2.2) e.hunger = std::max(0.0, e.hunger - .55);
      } else if (sp.habitat == Land && (!sp.active_at(hour) || e.fatigue > .85 || (e.state == "rest" && e.fatigue > .25))) {
        e.fear = std::max(0.0, e.fear - dt * .2);
        e.state = "rest", speed = 0;
        e.fatigue = std::max(0.0, e.fatigue - .04 * need_dt);
      } else if (sp.habitat == Land && (e.thirst > .68 || (e.state == "drink" && e.thirst > .15)) && to_water(ctx, e)) {
        e.fear = std::max(0.0, e.fear - dt * .2);
        double d = std::hypot(e.tx - e.x, e.tz - e.z);
        if (d < 2.6) {
          e.state = "drink", speed = 0;
          e.thirst = std::max(0.0, e.thirst - .15 * need_dt);
        } else {
          e.state = "walk", speed = sp.walk * 1.15;
          ax = (e.tx - e.x) / d, az = (e.tz - e.z) / d;
        }
      } else if (sp.habitat == Land && (e.hunger > .58 || (e.state == "graze" && e.hunger > .18))) {
        e.fear = std::max(0.0, e.fear - dt * .2);
        e.state = "graze", speed = 0;
        e.hunger = std::max(0.0, e.hunger - .06 * need_dt);
      } else {
        e.fear = std::max(0.0, e.fear - dt * .2);
        e.timer -= dt;
        if (e.state != "leave" && (e.timer <= 0 || std::hypot(e.tx - e.x, e.tz - e.z) < .8)) {
          for (int t = 0; t < 8; ++t) {
            double a = r() * 2 * M_PI, d = r() * sp.roam, tx = g.x + std::cos(a) * d, tz = g.z + std::sin(a) * d;
            if (sp.habitat == Air) tx = clamp(tx, 4, ctx.n - 5), tz = clamp(tz, 4, ctx.n - 5);
            if (fits(ctx, e.kind, tx, tz)) {
              e.tx = tx, e.tz = tz;
              break;
            }
          }
          e.timer = 4 + r() * 10;
          bool graze = sp.habitat == Land && sp.diet == "herbivore" && r() < .4;
          e.state = graze ? "graze" : "walk";
        }
        if (e.state == "graze") {
          speed = 0;
          e.hunger = std::max(0.0, e.hunger - .06 * need_dt);
        }
        double dx = e.tx - e.x, dz = e.tz - e.z, d = std::hypot(dx, dz);
        if (d > 1e-6) ax = dx / d, az = dz / d;
        double cx = g.x - e.x, cz = g.z - e.z, cd = std::hypot(cx, cz);
        if (cd > 3) ax += cx / cd * sp.cohesion, az += cz / cd * sp.cohesion;
        if (sp.align > 0) {
          double vl = std::hypot(g.vx, g.vz);
          if (vl > .1) ax += g.vx / vl * sp.align, az += g.vz / vl * sp.align;
        }
      }

      if (sp.habitat == Land) {
        double al = std::hypot(ax, az);
        nav::Agent ag;
        ag.x = e.x, ag.z = e.z, ag.vx = e.vx, ag.vz = e.vz;
        ag.pref_x = al > 1e-6 ? ax / al * speed : 0;
        ag.pref_z = al > 1e-6 ? az / al * speed : 0;
        const nav::Mover* mv = nav::mover_of(sp.mover);
        ag.radius = mv ? mv->radius : .45;
        ag.max_speed = std::max(speed, sp.walk);
        ag.y = e.y, ag.dash = sp.run;
        ag.active = true;
        land_agents.push_back(ag);
        land_idx.push_back(i);
        continue;
      }
      // Separation from close neighbours of the same group (air and water).
      for (size_t j = 0; j < animals_.size(); ++j) {
        const Animal& o = animals_[j];
        if (j == i || o.group != e.group) continue;
        double dx = e.x - o.x, dz = e.z - o.z, d = std::hypot(dx, dz);
        if (d < sp.personal && d > 1e-6) ax += dx / d * (sp.personal - d) * 1.5, az += dz / d * (sp.personal - d) * 1.5;
      }
      double al = std::hypot(ax, az);
      double tvx = al > 1e-6 ? ax / al * speed : 0, tvz = al > 1e-6 ? az / al * speed : 0;
      double blend = 1 - std::exp(-dt * (sp.habitat == Air ? 1.5 : 4));
      e.vx += (tvx - e.vx) * blend, e.vz += (tvz - e.vz) * blend;
      double cu = 0, cv = 0;
      if (current && sp.habitat == Water) {
        size_t k = size_t(ctx.index(e.x, e.z)) * 2;
        cu = current->data[k] * .8, cv = current->data[k + 1] * .8;
      }
      double nx = e.x + (e.vx + cu) * dt, nz = e.z + (e.vz + cv) * dt;
      if (e.state == "leave" && (nx < 1.5 || nz < 1.5 || nx > ctx.n - 2.5 || nz > ctx.n - 2.5)) {
        gone.push_back(i);
        continue;
      }
      if (fits(ctx, e.kind, nx, nz)) e.x = nx, e.z = nz;
      else {
        e.vx = e.vz = 0;
        e.timer = 0;
      }
      if (std::hypot(e.vx, e.vz) > .05) e.yaw = std::atan2(e.vx, e.vz);
      e.y = altitude(ctx, e);
    }
    if (!land_agents.empty()) {
      nav::avoid(land_agents, dt, &land_field_, 2.0, nav::rovers(ctx, false));
      for (size_t k = 0; k < land_idx.size(); ++k) {
        Animal& e = animals_[land_idx[k]];
        const Species& sp = species_[size_t(e.kind)];
        const nav::Agent& ag = land_agents[k];
        if (fits(ctx, e.kind, ag.x, ag.z)) {
          double ds = std::hypot(ag.x - e.x, ag.z - e.z);
          e.x = ag.x, e.z = ag.z, e.vx = ag.vx, e.vz = ag.vz;
          if (ds > 1e-5) {
            double v = ds / std::max(1e-4, dt);
            e.dist_phase += ds / gait_of(e, v).stride;
          }
        } else {
          e.vx = e.vz = 0, e.timer = 0;
        }
        if (std::hypot(e.vx, e.vz) > .05) e.yaw = std::atan2(e.vx, e.vz);
        e.y = altitude(ctx, e);
      }
    }
    for (auto it = gone.rbegin(); it != gone.rend(); ++it) animals_.erase(animals_.begin() + long(*it));
    left_ += int(gone.size());
  }
};

}  // namespace
TESSERA_ENGINE(Fauna, "fauna")
}  // namespace tessera
