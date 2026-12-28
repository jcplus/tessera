// People engine: households living in the settlement with age-based schedules,
// occupations from settlement buildings, and weather/season adaptation.
//
// Reads terrain.height, hydro.depth, sand.depth, settlement.sites,
// settlement.edge, settlement.bridges, stone.instances, weather.state and
// the game clock. Writes record people.agents: [[x, y, z, yaw, activity, home], ...].
#include <algorithm>
#include <cmath>
#include <map>
#include <queue>
#include <set>

#include "people_schedules.inc"
#include "tessera/body/body.hpp"
#include "tessera/body/garment.hpp"
#include "tessera/body/hair.hpp"
#include "tessera/body/joints.hpp"
#include "tessera/body/motion.hpp"
#include "tessera/kernel.hpp"

namespace tessera {
namespace {

constexpr size_t kMax = 2000, kLoose = 16, kGroomed = 8;  // people; those with loose clothes on; those with hair that swings
const char* kHomes[] = {"house", "farmhouse", "terrace", "shop", "inn", "apartment"};
constexpr int kLooks = 16;

bool in(const char* const* list, size_t n, const std::string& s) {
  for (size_t i = 0; i < n; ++i)
    if (s == list[i]) return true;
  return false;
}

enum class Posture { kStand, kWalk, kWork, kGreet, kShelter, kLie, kSit };

// Behaviour output: target, desired speed and posture (mapped to clips in present()).
struct Intent {
  double gx = 0, gz = 0, speed = 0;
  Posture posture = Posture::kStand;
};

struct ScheduleSlot {
  double from = 0, to = 24;
  std::string goal;
};

struct WeatherRules {
  double rain_mm_shelter = 1.0, rain_shelter = .15;
  double heavy_rain_mm = 5.0, heavy_rain = .5;
  double cold_temp_c = 2.0, winter_curfew = 1.5;
};

struct WeatherCond {
  bool raining = false, heavy_rain = false, cold = false;
  double rain_mm = 0, temp = 15;
  std::string season = "summer";
};

// A building with rooms: where one can be in it, and the way there from its
// door, in metres on the map.
struct House {
  struct Spot {
    Posture posture = Posture::kStand;
    V3 at;
    double yaw = 0;
    std::vector<V3> path;
  };
  std::vector<Spot> spots;
};

struct Person {
  int home = -1;       // index into settlement.sites, -1 for a visitor
  int household = -1;  // household id (matches home site index)
  int workplace = -1;  // index into settlement.sites, -1 when none
  std::string age = "adult";         // adult | child | elder
  std::string occupation = "worker"; // derived from workplace building type
  double x = 0, z = 0, y = 0, yaw = 0, vx = 0, vz = 0;
  double hx = 0, hz = 0;  // home door
  double wx = 0, wz = 0;  // workplace door
  double gx = 0, gz = 0;  // current walk target
  double shift = 0;       // personal offset to the day plan, hours
  double rain_tol = .5;   // 0..1 personal willingness to stay out in heavy rain
  int look = 0;           // index into the look pool
  std::string activity = "home";
  std::string goal;       // where the current walk leads: work | centre | home | wander
  Intent intent;
  std::vector<int> path;
  size_t next = 0;
  bool use_flow = false;
  double wait = 0;
  int inside = -1;        // the building it is in, when that has rooms: index into settlement.sites
  int spot = -1;          // which of its places it has or goes to
  bool at_work = false, leaving = false, arrived = false;
  std::vector<V3> route;  // through the rooms, and how far it has come
  size_t leg = 0;
  double down = 0;        // seconds to lie yet
  double retry = -1e9;    // when to look again for a way that was not there
  std::string held;       // clip it stays in, where it is; empty: goes about its day
  double began = -1;      // when it began that, if it goes through it once and stays at its end; below 0 round and round
  Json pose;              // what its pose was asked for, when it is held in one
  Clip posed;
  std::map<int, std::shared_ptr<const Skin>> posed_skin;  // for each level of detail
  double step = 0;        // how far it is through its stride, 0..1
  double pace = 0;        // strides a second
  bool strode = false;    // has set a foot down since it last stood
  std::string gait = "idle";
  std::vector<body::Garment> worn;  // loose clothes
  std::shared_ptr<body::Outfit> outfit;
  std::map<std::string, double> face;  // movements of the face and how far, 0..1
  body::Stance stood;     // where the outfit saw it last
  std::shared_ptr<const body::HairCut> cut;  // hair that swings; none: the locks of its look
  std::shared_ptr<body::Hair> hair;
  body::Stance combed;    // where the hair saw it last
};

// A pool of looks: 0..8 adults, 9..12 elders, 13..15 children.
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
    d.values["height"] = body::stature(d) * (1 + (r() - .5) * .08);
    jitter("muscle", .15, 0, 1), jitter("weight", .15, 0, 1), jitter("hair", .2, 0, 1);
    for (int k = 1; k <= 6; ++k) jitter(("face" + std::to_string(k)).c_str(), 1.5, -4, 4);
    d.values["sleeves"] = r() < .7 ? 1 : 0;
    d.colors["shirt"] = shirts[size_t(r() * std::size(shirts)) % std::size(shirts)];
    d.colors["trousers"] = trousers[size_t(r() * std::size(trousers)) % std::size(trousers)];
    d.colors["skin"] = skins[size_t(r() * std::size(skins)) % std::size(skins)];
    if (!d.colors.count("hair")) d.colors["hair"] = hairs[size_t(r() * std::size(hairs)) % std::size(hairs)];
    out.push_back(d);
  }
  return out;
}

int look_for_age(const std::string& age, Rng& r) {
  if (age == "child") return 13 + int(r() * 3) % 3;
  if (age == "elder") return 9 + int(r() * 4) % 4;
  return int(r() * 9) % 9;
}

// Present-time mapping from behaviour Intent to skeletal clip.
const char* clip_of(const Intent& in, double t) {
  switch (in.posture) {
    case Posture::kWork: return "work";
    case Posture::kLie: return "lie";
    case Posture::kSit: return "sit";
    case Posture::kGreet: return std::fmod(t, 23) < 2.4 ? "wave" : "idle";
    default: return "idle";
  }
}

class People : public Engine {
 public:
  People() { load_schedules(); }

  std::string name() const override { return "people"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "people";
    d["version"] = kVersion;
    d["summary"] = "Households living in the settlement: age-based schedules, occupations from settlement buildings, weather-adapted outdoor activity and shared local avoidance.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "terrain.drifts", "terrain.cover", "hydro.depth", "sand.depth", "flora.turf", "weather.snow", "settlement.sites","settlement.rooms", "settlement.edge", "settlement.bridges", "stone.instances", "stone.face", "weather.state", "fire.fires", "physics.bodies", "physics.contacts", "fauna.animals", "game clock"});
    declare(d, R"J({
      "people.steps":{"kind":"rows","for":"engines","holds":["number of the step, one more each time","person, index into people.agents","0 the left foot, 1 the right","x of the middle of the sole, m","y, m","z, m",
        "yaw of the foot, radians","speed over the ground, m/s; 0 for a foot set down to stand","length of the sole, m","width, m","what it comes down on: water | wood | paved | snow | rock | sand | grass | earth"],
        "when":"in the tick in which feet come down; empty after"},
      "people.agents":{"kind":"rows","for":"engines","holds":["x, m","y, m","z, m","yaw, radians","what the person does; home means at home and out of sight, indoors at home in a building with rooms, fallen lying on the back",
        "index of the home in settlement.sites, -1 without one","height, m"],"when":"every 0.2 s while they move, each tick while there are bodies"}})J");
    d["presents"] = true;
    Json& o = d["ops"];
    o["reset"] = op_spec("Remove everyone.", Json::object());
    o["populate"] = op_spec("Give every home its household: adults with reachable workplaces and occupations, plus children and elders in larger homes.", Json::parse(R"({"per_home":"people per home, default 2","max":"cap, default 400","seed":"default world seed"})"));
    o["spawn"] = op_spec("Add visitors without a home who wander around a point.", Json::parse(R"({"x":"metres","z":"metres","count":"default 1"})"));
    o["wear"] = op_spec("Dress a person in clothes that hang loose: they lie on the body and on each other, swing as it moves and stream in the wind. At most 16 people at a time.",
                        Json::parse(R"J({"person":"index into people.agents, default 0","garments":"list of at most 4 {kind: cape|scarf|skirt|sash, fabric: from people.fabrics, default cotton, color: sRGB, length: 0.4..1.6 of the usual, width: 0.5..1.6 of the usual, pleated: bool for skirts, default false, patches: 0..1 how much is mended, soiled: 0..1 how dirty}; empty takes them off"})J"));
    o["hold"] = op_spec("Keep a person in place in one clip, or let them go about their day again.",
                        Json::parse(R"J({"person":"index into people.agents, default 0","clip":"idle|walk|run|work|wave|sit|lie|ride|roll_left|roll_right|roll_ahead|backstep, or false to let go","once":"true to begin it now, go through it once and stay at its end; default false","yaw":"degrees to turn to, optional"})J"));
    o["pose"] = op_spec("Put a person into a pose and keep them there: angles that are given are kept, hands and feet go where they are told, fingers close until they touch, limbs keep out of each other and of the trunk. What is not given stays as near to standing at ease as the rest allows. Balance is not looked after. Returns every angle, how far each part missed (metres; degrees for a palm), how far limbs are still within each other, how many fingers of a hand touch, and the ends of what is held.",
                        Json::parse(R"J({"person":"index into people.agents, default 0","pose":"{angles: {degree of freedom as in people.joints: degrees}, reach: {hand_l|hand_r|foot_l|foot_r: [x,y,z] metres from the ground between the feet, +x to their left, +z ahead}, palm: {hand_l|hand_r: [x,y,z] the way it faces}, grip: {hand_l|hand_r: 0..1}, held: {hand_l|hand_r: radius of a bar across the palm, 0.003..0.06 m}, pelvis: [x,y,z] metres from standing}, all optional; false to let go","yaw":"degrees to turn to, optional"})J"));
    o["face"] = op_spec("Move a person's face: each movement by its weight, together. What is not named goes back to rest. The eyes blink by themselves.",
                        Json::parse(R"J({"person":"index into people.agents, default 0","face":"{movement: 0..1}, movements as people.looks lists them for the biped; {} for a face at rest"})J"));
    o["groom"] = op_spec("Give a person hair that hangs and swings: roots spread evenly over the scalp and thinner at its line, combed from the whorl and the parting; guide hairs that keep their set, stream in the wind, rub and lie on head, neck and shoulders. Drawn as single strands, as cards or as the pointed tufts of drawn figures, on the same guides. At most 8 people at a time.",
                          Json::parse(R"J({"person":"index into people.agents, default 0","style":"strands | cards | tufts, default strands","look":"natural | drawn, default drawn for tufts and natural for the others","tie":"none | tail | twin, default none","length":"metres on someone 1.75 m tall, 0.02..1, default 0.3","density":"0..1, default 0.6","volume":"0..1, default 0.4","wave":"0..1, default 0.15","curl":"0..1, default 0","fringe":"0 swept aside .. 1 down to the eyes, default 0.5","stiff":"0..1 how well it keeps its set, default 0.4","clump":"0..1 how the ends run together, default 0.45","part":"-1..1 where it parts, default 0.3","color":"sRGB, default the hair of the look","remove":"true for the locks of the look again","report":"true to change nothing and tell how many guides and hairs there are, how deep the worst is in the skin, metres, and how far off its length, a share"})J"));
    o["fabrics"] = op_spec("Kinds of loose clothes and the fabrics they are cut from: weight, thickness, give under 100 N/m along and across, resistance to shear and bending, friction. With a wind, also how far from upright a strip of each leans that hangs by its end in even air, and its longest thread.",
                           Json::parse(R"J({"wind":"m/s, 0..20, optional","length":"of the strip, 0.2..2 m, default 0.8","fabric":"only this one"})J"));
    o["stats"] = op_spec("Counts by activity, household, age group, occupation and outdoor share.", Json::object());
    o["looks"] = op_spec("Read or replace the pool of looks people are drawn from (biped bodies). Returns the pool and the biped catalogue.",
                         Json::parse(R"J({"bodies":"list of preset names or {preset|archetype:\"biped\", params, colors}","reset":"bool: back to the pool made from the world seed"})J"));
    o["measure"] = op_spec("Girths and lengths of a biped in metres, standing straight and undressed: what its parameters ask for and what the body has.",
                           Json::parse(R"J({"body":"preset name or {preset|archetype:\"biped\", params}"})J"));
    o["motion"] = op_spec("What a clip does to a body, measured on its skin: which clip goes with a speed and how many metres one loop takes it, how far a sole slides while it bears, how deep the lowest place lies under the ground and how high above it, and how far a limb goes into another or into the trunk, all at worst, in metres.",
                         Json::parse(R"J({"body":"preset name or {preset|archetype:\"biped\", params}, default man","speed":"m/s, 0..8: the clip people go in at it","clip":"or this clip, on the spot"})J"));
    o["schedule"] = op_spec("The data-driven day plan by age group, occupation map and current weather/season adjustments.", Json::object());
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
      mask(ctx, true);
      // Label walkable connected components so every assigned workplace is guaranteed reachable.
      std::vector<int> comp = components();
      struct WorkSpot {
        int site;
        double x, z;
        int cid;
        std::string occ;
      };
      std::vector<WorkSpot> works;
      for (size_t i = 0; i < sites.size(); ++i) {
        std::string t = sites[i].text("type", "");
        auto oit = occupations_.find(t);
        if (oit == occupations_.end()) continue;  // nobody works there
        double wx = 0, wz = 0;
        door(ctx, sites[i], wx, wz);
        int cid = comp[size_t(ctx.index(wx, wz))];
        works.push_back({int(i), wx, wz, cid, oit->second});
      }
      int made = 0;
      for (size_t i = 0; i < sites.size() && people_.size() < cap; ++i) {
        if (!in(kHomes, std::size(kHomes), sites[i].text("type", ""))) continue;
        double hx = 0, hz = 0;
        door(ctx, sites[i], hx, hz);
        int hcid = comp[size_t(ctx.index(hx, hz))];
        // Reachable workplaces for this household.
        std::vector<size_t> reach;
        for (size_t w = 0; w < works.size(); ++w)
          if (works[w].cid >= 0 && works[w].cid == hcid) reach.push_back(w);
        for (int p = 0; p < per && people_.size() < cap; ++p) {
          Person e;
          e.home = int(i), e.household = int(i);
          e.hx = hx, e.hz = hz;
          // Household age composition: first two residents are working adults, additional members are children/elders.
          if (p < 2) e.age = "adult";
          else if (p == 2) e.age = r() < .7 ? "child" : "elder";
          else e.age = r() < .6 ? "child" : (r() < .5 ? "elder" : "adult");
          if (e.age == "adult") {
            if (!reach.empty()) {
              const WorkSpot& ws = works[reach[size_t(r() * reach.size()) % reach.size()]];
              e.workplace = ws.site, e.wx = ws.x, e.wz = ws.z, e.occupation = ws.occ;
            } else {
              // Nothing within reach: work on the land around the home.
              e.wx = e.hx, e.wz = e.hz, e.occupation = "laborer";
              for (int t = 0; t < 8; ++t) {
                double x = 0, z = 0;
                if (!free_spot(ctx, e.hx + (r() - .5) * 40, e.hz + (r() - .5) * 40, x, z)) continue;
                if (hcid < 0 || comp[size_t(ctx.index(x, z))] != hcid) continue;
                e.wx = x, e.wz = z;
                break;
              }
            }
          } else {
            e.wx = cx_, e.wz = cz_;
            e.occupation = e.age == "child" ? "child" : "retired";
          }
          e.x = e.hx, e.z = e.hz, e.y = ground_at(ctx, e.x, e.z);
          e.shift = (r() - .5) * 1.4, e.rain_tol = r();
          e.look = look_for_age(e.age, r);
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
        e.hx = e.wx = e.x, e.hz = e.wz = e.z, e.y = ground_at(ctx, e.x, e.z);
        e.activity = "idle", e.age = "adult", e.occupation = "visitor";
        e.shift = (r() - .5) * 1.4, e.rain_tol = r(), e.look = look_for_age(e.age, r);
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
    if (op == "measure") {
      if (!a.has("body")) throw Error("measure needs a body");
      return body::measures(body::read(a.get("body")));
    }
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
      for (Person& e : people_) e.outfit.reset(), e.hair.reset();  // it was cut for the body they had
      if (looks_.empty()) looks_ = make_looks(uint32_t(ctx.seed));
      for (Person& e : people_)
        if (e.held == "pose") take_pose(ctx, e, Json(e.pose));  // as this body takes it
      Json r = Json::object(), list = Json::array();
      for (const auto& d : looks_) list.push(d.describe());
      r["looks"] = list;
      r["biped"] = body::describe_archetypes().get("biped");
      return r;
    }
    if (op == "wear") {
      Person& e = person_of(a);
      std::vector<body::Garment> worn = body::read_garments(a.get("garments"));
      const auto dressed = std::count_if(people_.begin(), people_.end(), [&](const Person& p) { return &p != &e && !p.worn.empty(); });
      if (!worn.empty() && size_t(dressed) >= kLoose) throw Error("at most 16 people with loose clothes on");
      e.worn = std::move(worn), e.outfit.reset();
      Json out = Json::object(), list = Json::array();
      for (const auto& g : e.worn) list.push(body::describe(g));
      out["person"] = int(&e - people_.data()), out["garments"] = list;
      return out;
    }
    if (op == "groom") {
      Person& e = person_of(a);
      Json out = Json::object();
      out["person"] = int(&e - people_.data());
      if (a.flag("remove", false)) {
        e.cut.reset(), e.hair.reset();
        return out;
      }
      if (a.flag("report", false)) {
        if (!e.hair || !e.hair->settled()) throw Error("no hair that swings on them yet");
        const auto& g = e.hair->guides();
        const int n = e.hair->points();
        double worst = 0;
        for (size_t i = 1; i < g.size(); ++i)
          if (i % size_t(n)) worst = std::max(worst, std::fabs(len(g[i] - g[i - 1]) / e.hair->pitch(int(i / size_t(n))) - 1));
        out["guides"] = int(g.size()) / n, out["hairs"] = int(e.hair->roots().size()), out["sunk"] = e.hair->sunk(), out["stretch"] = worst;
        return out;
      }
      const auto cut = std::make_shared<const body::HairCut>(body::read_hair(a));
      if (size_t(std::count_if(people_.begin(), people_.end(), [&](const Person& p) { return &p != &e && p.cut; })) >= kGroomed) throw Error("at most 8 people with hair that swings");
      e.cut = cut, e.hair.reset();
      out["hair"] = body::describe(*cut);
      return out;
    }
    if (op == "hold") {
      Person& e = person_of(a);
      const Json& c = a.get("clip");
      std::string clip;
      if (!(c.is_bool() && !c.boolean())) {
        clip = c.is_string() ? c.string() : "";
        if (clip.empty() || body::cached(body::preset("man"), 2)->skin->clip(clip) < 0) throw Error("unknown clip '" + clip + "'");
      }
      if (a.has("yaw")) e.yaw = a.num("yaw", 0) * M_PI / 180;
      e.held = clip, e.vx = e.vz = 0, e.began = !clip.empty() && a.flag("once", false) ? clock_ : -1;
      e.pose = Json(), e.posed_skin.clear();
      if (!clip.empty()) e.activity = "idle", e.path.clear(), e.use_flow = false, e.intent = {e.x, e.z, 0, Posture::kStand};
      publish(ctx);
      Json out = Json::object();
      out["person"] = int(&e - people_.data()), out["clip"] = clip.empty() ? Json(false) : Json(clip);
      return out;
    }
    if (op == "pose") {
      Person& e = person_of(a);
      const Json& ask = a.get("pose");
      const bool off = ask.is_bool() && !ask.boolean();
      Json out = off ? Json::object() : take_pose(ctx, e, ask);
      if (off) e.held.clear(), e.pose = Json(), e.posed_skin.clear();
      if (a.has("yaw")) e.yaw = a.num("yaw", 0) * M_PI / 180;
      e.vx = e.vz = 0;
      if (!off) e.activity = "idle", e.path.clear(), e.use_flow = false, e.intent = {e.x, e.z, 0, Posture::kStand};
      publish(ctx);
      out["person"] = int(&e - people_.data());
      return out;
    }
    if (op == "face") {
      Person& e = person_of(a);
      body::cached(body::preset("man"))->skin->mix(a.get("face"));  // refuses what no face does
      e.face.clear();
      Json out = Json::object(), face = Json::object();
      for (const auto& [name, w] : a.get("face").members())
        if (w.number() > 0) e.face[name] = w.number(), face[name] = w;
      out["person"] = int(&e - people_.data()), out["face"] = face;
      return out;
    }
    if (op == "fabrics") return fabrics(a);
    if (op == "motion") {
      const Design d = a.has("body") ? body::read(a.get("body")) : body::preset("man");
      if (d.type != "biped") throw Error("people need biped bodies");
      if (a.has("speed") == a.has("clip")) throw Error("give a speed or a clip");
      const double speed = a.num("speed", 0);
      if (!(speed >= 0 && speed <= 8)) throw Error("speed must be 0..8 m/s");
      const body::Going go = a.has("clip") ? body::Going{a.text("clip", ""), 0} : body::going_of(d, speed);
      const auto mesh = body::cached(d, 2);
      const int clip = mesh->skin->clip(go.clip);
      if (clip < 0) throw Error("unknown clip '" + go.clip + "'");
      Json out = body::check(d, *mesh->skin, clip, go.stride);
      out["clip"] = go.clip, out["stride"] = go.stride, out["seconds"] = double(mesh->skin->clips[size_t(clip)].duration);
      return out;
    }
    if (op == "schedule") {
      Json r = schedule_json_;
      WeatherCond wc = read_weather(ctx);
      Json active = Json::object();
      active["raining"] = wc.raining, active["heavy_rain"] = wc.heavy_rain, active["cold"] = wc.cold;
      active["season"] = wc.season, active["rain_mm_per_hour"] = wc.rain_mm, active["temperature"] = wc.temp;
      r["active_weather"] = active;
      return r;
    }
    throw Error("people has no op '" + op + "'");
  }

  bool tick(Context& ctx, double dt) override {
    sync(ctx);
    if (people_.empty()) return false;
    dt = std::min(dt, .25);
    clock_ += dt;
    if (looks_.empty()) looks_ = make_looks(uint32_t(ctx.seed));
    double hour = ctx.clock.hour(), scale = ctx.clock.scale;
    if (clock_ - built_ > 10) mask(ctx, true);
    else if (clock_ - built_ > .5 && nav::lying(ctx) != lying_) {
      mask(ctx, true);
      for (Person& e : people_) {  // whoever has something in the way now looks for another
        if (e.activity != "walk" || e.use_flow) continue;
        if (std::any_of(e.path.begin() + long(std::min(e.next, e.path.size())), e.path.end(), [&](int k) { return field_.blocked[size_t(k)]; })) walk_to(ctx, e, e.gx, e.gz, std::string(e.goal));
      }
    }
    learn_houses(ctx);
    struck(ctx);
    const std::vector<nav::Rover> rovers = nav::rovers(ctx, true);
    WeatherCond wc = read_weather(ctx);
    Rng r(uint32_t(clock_ * 977) + 13);
    std::vector<nav::Agent> agents(people_.size());
    Json steps = Json::array();
    const double radius = nav::mover_of("foot")->radius;
    std::vector<std::array<double, 3>> fires;
    if (auto fi = ctx.records.find("fire.fires"); fi != ctx.records.end())
      for (const auto& f : fi->second.items())
        if (f.num("out", -1) < 0 && f.num("kw", 0) >= 20)
          fires.push_back({f.num("x", 0), f.num("z", 0), f.num("radius", 0.5) + 8.0});
    for (size_t i = 0; i < people_.size(); ++i) {
      Person& e = people_[i];
      double px = 0, pz = 0;
      nav::Agent& ag = agents[i];
      if (e.down > 0) {
        e.down -= dt, e.vx = e.vz = 0;
        if (e.down <= 0) e.down = 0, e.activity = "idle";
        else {
          ag.active = false;
          continue;
        }
      }
      if (!e.held.empty()) {
        ag.active = false;
        continue;
      }
      if (e.inside < 0) plan_step(ctx, e, hour, scale, dt, wc, r, px, pz);
      if (e.inside < 0) step_in(e, i, hour);
      if (e.inside >= 0) {
        ag.active = false;
        continue;
      }
      bool fleeing = false;
      for (const auto& fl : fires) {
        const double dx = e.x - fl[0], dz = e.z - fl[1], d = std::hypot(dx, dz);
        if (d < fl[2]) {
          const double inv = 1.0 / std::max(d, 0.1);
          px = dx * inv * 2.2, pz = dz * inv * 2.2;
          e.activity = "flee";
          fleeing = true;
          break;
        }
      }
      ag.y = e.y, ag.dash = e.age == "elder" ? 2 : 3.2;
      ag.x = e.x, ag.z = e.z, ag.vx = e.vx, ag.vz = e.vz;
      ag.pref_x = px, ag.pref_z = pz;
      ag.radius = radius, ag.max_speed = fleeing ? 2.2 : 1.35;
      ag.active = e.activity != "home";
    }
    nav::avoid(agents, dt, &field_, 2.5, rovers);
    for (size_t i = 0; i < people_.size(); ++i) {
      Person& e = people_[i];
      if (e.inside >= 0) {
        e.vx = e.vz = 0;
        if (e.down > 0) e.intent = {e.x, e.z, 0, Posture::kLie};
        else if (e.held.empty()) live(ctx, e, i, hour, scale, dt, wc, r, steps);
        continue;
      }
      if (!agents[i].active) {
        e.vx = e.vz = 0;
        e.y = ground_at(ctx, e.x, e.z);
        e.intent = {e.hx, e.hz, 0, e.down > 0 ? Posture::kLie : Posture::kShelter};
        continue;
      }
      e.x = agents[i].x, e.z = agents[i].z, e.vx = agents[i].vx, e.vz = agents[i].vz;
      e.y = ground_at(ctx, e.x, e.z);
      double spd = std::hypot(e.vx, e.vz);
      if (spd > .15) e.yaw = std::atan2(e.vx, e.vz);
      else if (e.activity == "leisure") {
        // Face nearest outdoor neighbour within 5 m when socializing.
        double best = 25.0;
        for (size_t j = 0; j < people_.size(); ++j) {
          if (j == i || people_[j].activity == "home") continue;
          const double dx = people_[j].x - e.x, dz = people_[j].z - e.z, d2 = dx * dx + dz * dz;
          if (d2 > .04 && d2 < best) best = d2, e.yaw = std::atan2(dx, dz);
        }
      }
      Posture pos = spd > .12 ? Posture::kWalk
                  : e.activity == "work" ? Posture::kWork
                  : e.activity == "leisure" ? Posture::kGreet
                  : Posture::kStand;
      e.intent = {e.gx, e.gz, spd, pos};
      stride(ctx, e, i, spd, dt, steps);
    }
    if (Json& was = ctx.record("people.steps"); steps.size() || was.size()) was = std::move(steps);
    clothe(ctx, dt);
    comb(ctx, dt);
    if (clock_ - published_ >= .2 || ctx.records.count("physics.bodies")) publish(ctx);
    return false;
  }

  void present(Context& ctx, Scene& scene) override {
    sync(ctx);
    bool any = std::any_of(people_.begin(), people_.end(), [](const Person& e) { return e.activity != "home"; });
    if (!any) return;
    if (looks_.empty()) looks_ = make_looks(uint32_t(ctx.seed));
    // As fine as it is seen: the nearest few whole, a crowd coarse.
    const auto level_of = [&](const Person& e) {
      if (!scene.has_eye) return 1;
      const double d = std::hypot(e.x - scene.eye[0], e.y + 1 - scene.eye[1], e.z - scene.eye[2]);
      return d < 4 ? 0 : d < 13 ? 1 : 2;
    };
    std::map<std::pair<size_t, int>, std::vector<size_t>> seen;
    for (size_t i = 0; i < people_.size(); ++i)
      if (people_[i].activity != "home") seen[{people_[i].cut ? looks_.size() + i : size_t(people_[i].look) % looks_.size(), level_of(people_[i])}].push_back(i);
    for (const auto& [which, who] : seen) {
      Mesh m = *body::cached(which.first < looks_.size() ? looks_[which.first] : shorn(people_[who.front()]), which.second);
      m.name = "person_" + std::to_string(which.first) + (which.second == 1 ? "" : which.second == 0 ? "_near" : "_far");
      auto& list = scene.instances[m.name];
      int ankle[2] = {-1, -1};
      for (size_t j = 0; j < m.skin->joints.size(); ++j)
        if (m.skin->joints[j].name == "foot_l") ankle[0] = int(j);
        else if (m.skin->joints[j].name == "foot_r") ankle[1] = int(j);
      for (size_t i : who) {
        Person& e = people_[i];
        if (e.held == "pose" && e.down <= 0) continue;
        Instance in;
        in.x = float(e.x), in.y = float(e.y), in.z = float(e.z), in.yaw = float(e.yaw);
        const auto [clip, t] = moment(e, i, *m.skin, 0);
        in.clip = clip, in.time = float(t);
        if (e.down <= 0 && e.inside < 0) {
          // The ground under each foot, where the clip has it.
          const Pose now = pose_of(*m.skin, clip, t);
          for (int side = 0; side < 2; ++side) {
            if (ankle[side] < 0) continue;
            const double fx = now.world[size_t(ankle[side]) * 16 + 12], fz = now.world[size_t(ankle[side]) * 16 + 14], c = std::cos(e.yaw), s = std::sin(e.yaw);
            (side ? in.foot_r : in.foot_l) = float(clamp(ground_at(ctx, e.x + c * fx + s * fz, e.z - s * fx + c * fz) - e.y, -.45, .45));
          }
        }
        if (which.second < 2) in.mix = face_of(e, *m.skin, i);
        list.push_back(in);
      }
      if (list.empty()) scene.instances.erase(m.name);
      else scene.add(Mesh(m));
      // Whoever is held in a pose has a body to themselves.
      for (size_t i : who) {
        Person& e = people_[i];
        if (e.held != "pose" || e.down > 0) continue;
        Mesh own = m;
        own.skin = skin_in_pose(e, which.second);
        own.name = m.name + "_posed_" + std::to_string(i);
        Instance in;
        in.x = float(e.x), in.y = float(e.y), in.z = float(e.z), in.yaw = float(e.yaw), in.clip = 0;
        if (which.second < 2) in.mix = face_of(e, *own.skin, i);
        scene.instances[own.name].push_back(in);
        scene.add(std::move(own));
      }
    }
    MeshBuilder sewn;
    for (const Person& e : people_)
      if (e.activity != "home" && e.outfit && e.outfit->dressed()) e.outfit->draw(sewn);
    if (!sewn.m.indices.empty()) scene.add(sewn.done("people.cloth"));
    MeshBuilder locks[2];  // lit as fibres; lit as drawn
    for (const Person& e : people_) {
      if (e.activity == "home" || !e.hair || !e.hair->settled()) continue;
      const V3 eye{scene.eye[0], scene.eye[1], scene.eye[2]};
      e.hair->draw(locks[e.cut->drawn()], level_of(e), scene.has_eye ? &eye : nullptr);
    }
    for (int k = 0; k < 2; ++k)
      if (!locks[k].m.indices.empty()) locks[k].m.name = k ? "people.hair_drawn" : "people.hair", scene.add(std::move(locks[k].m));
  }

  Json save(const Context&) const override {
    Json s = Json::object(), list = Json::array();
    for (const auto& e : people_) {
      Json o = Json::list(std::vector<double>{double(e.home), e.x, e.z, e.yaw, e.hx, e.hz, e.wx, e.wz, e.shift, double(e.look), e.wait});
      o.push(e.activity), o.push(e.goal), o.push(double(e.household)), o.push(double(e.workplace));
      o.push(e.age), o.push(e.occupation), o.push(e.rain_tol), o.push(e.down);
      for (double v : {e.vx, e.vz, e.gx, e.gz, std::max(-1.0, e.retry), double(e.next)}) o.push(v);
      o.push(e.use_flow), o.push(Json::list(e.path)), o.push(e.held);
      Json worn = Json::array();
      for (const auto& g : e.worn) worn.push(body::describe(g));
      o.push(worn);
      Json face = Json::object();
      for (const auto& [name, w] : e.face) face[name] = w;
      o.push(face), o.push(e.step), o.push(e.pose), o.push(e.cut ? body::describe(*e.cut) : Json()), o.push(e.began);
      Json way = Json::array();
      if (e.inside >= 0) {
        way = Json::list<double>({double(e.inside), double(e.spot), double(e.at_work), double(e.leaving), double(e.leg), e.y});
        for (const V3& p : e.route) way.push(p.x), way.push(p.y), way.push(p.z);
      }
      o.push(way);
      list.push(o);
    }
    s["people"] = list, s["clock"] = clock_, s["steps"] = double(steps_);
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
      if (o.size() >= 18) {
        e.household = int(o[13].number()), e.workplace = int(o[14].number());
        e.age = o[15].string(), e.occupation = o[16].string(), e.rain_tol = o[17].number();
        if (o.size() >= 27) {
          e.down = o[18].number(), e.vx = o[19].number(), e.vz = o[20].number(), e.gx = o[21].number(), e.gz = o[22].number(), e.retry = o[23].number();
          for (const Json& k : o[26].items()) e.path.push_back(std::clamp(int(k.number()), 0, ctx.n * ctx.n - 1));
          e.next = std::min(size_t(std::max(0., o[24].number())), e.path.size()), e.use_flow = o[25].boolean();
          if (o.size() >= 29) e.held = o[27].string(), e.worn = body::read_garments(o[28]);
          if (o.size() >= 30 && o[29].is_object())
            for (const auto& [name, w] : o[29].members()) e.face[name] = clamp(w.number(), 0, 1);
          if (o.size() >= 32) e.step = clamp(o[30].number(), 0, 1), e.pose = o[31];
          if (o.size() >= 33 && o[32].is_object()) e.cut = std::make_shared<const body::HairCut>(body::read_hair(o[32]));
          if (o.size() >= 34) e.began = o[33].number();
        }
      } else {
        e.household = e.home;
      }
      e.y = ground_at(ctx, e.x, e.z);
      if (o.size() >= 35 && o[34].size() >= 6) {
        const Json& way = o[34];
        e.inside = int(way[0].number()), e.spot = int(way[1].number()), e.at_work = way[2].number() > 0, e.leaving = way[3].number() > 0, e.leg = size_t(std::max(0., way[4].number())), e.y = way[5].number();
        for (size_t k = 6; k + 2 < way.size(); k += 3) e.route.push_back({way[k].number(), way[k + 1].number(), way[k + 2].number()});
      }
      people_.push_back(e);
    }
    clock_ = s.num("clock", 0), steps_ = int64_t(std::max(0., s.num("steps", 0)));
    looks_.clear(), custom_ = false;
    for (const auto& l : s.get("looks").items()) looks_.push_back(body::read(l)), custom_ = true;
    for (Person& e : people_)
      if (e.held == "pose") take_pose(ctx, e, Json(e.pose));
    publish(ctx);
  }

 private:
  // Where feet stand: down in the snow where it lies on open ground.
  static double ground_at(const Context& ctx, double x, double z) {
    const double y = nav::walk_height(ctx, x, z);
    return y > ctx.height(x, z) + .1 ? y : y - ctx.height(x, z) + tread_height(ctx, x, z);
  }
  // Adds a row of people.steps: a foot that came down `ago` seconds back.
  void set_foot(const Context& ctx, Json& steps, size_t who, int side, double ago, double speed) {
    const Person& e = people_[who];
    const body::Soles soles = body::soles_of(looks_[size_t(e.look) % looks_.size()], speed > 0 ? e.gait : "idle");
    const double c = std::cos(e.yaw), s = std::sin(e.yaw), out = side ? -soles.apart : soles.apart;
    const double x = clamp(e.x - e.vx * ago + c * out + s * soles.ahead, 0, ctx.n - 1), z = clamp(e.z - e.vz * ago - s * out + c * soles.ahead, 0, ctx.n - 1);
    const double y = e.inside >= 0 ? e.y : ground_at(ctx, x, z);
    Json row = Json::list<double>({double(++steps_), double(who), double(side), x, y, z, e.yaw, speed, soles.length, soles.width});
    row.push(underfoot(ctx, x, y, z));
    steps.push(row);
  }
  // The feet as it goes, from how fast it is.
  void stride(const Context& ctx, Person& e, size_t i, double speed, double dt, Json& steps) {
    const bool walks = e.intent.posture == Posture::kWalk;
    const body::Going go = walks ? body::going_of(looks_[size_t(e.look) % looks_.size()], speed) : body::Going{};
    e.gait = go.clip, e.pace = go.stride > 0 ? speed / go.stride : 0;
    // The left foot comes down as the stride begins, the right one half way through.
    const double from = e.step, to = from + e.pace * dt;
    for (int half = int(std::floor(from * 2)) + 1; half <= int(std::floor(to * 2)); ++half) set_foot(ctx, steps, i, half % 2, (to - half * .5) / e.pace, speed);
    if (!walks && e.strode) set_foot(ctx, steps, i, 0, 0, 0), set_foot(ctx, steps, i, 1, 0, 0);
    e.strode = walks && (e.strode || std::floor(to * 2) > std::floor(from * 2));
    e.step = std::fmod(to, 1.);
  }

  // -------------------------------------------------------------- indoors
  void learn_houses(const Context& ctx) {
    const auto it = ctx.records.find("settlement.rooms");
    std::string mark;
    const Json* sites = nullptr;
    if (it != ctx.records.end() && ctx.records.count("settlement.sites")) {
      sites = &ctx.records.at("settlement.sites");
      for (const Json& r : it->second.items()) {
        const Json& b = (*sites)[size_t(r.integer("site", 0))];
        char at[96];
        std::snprintf(at, sizeof at, ";%d,%.2f,%.2f,%.3f,%.2f,", r.integer("site", 0), b.num("x", 0), b.num("z", 0), b.num("yaw", 0), ctx.height(b.num("x", 0), b.num("z", 0)));
        mark += at + r.text("plan", "");
      }
    }
    if (mark == houses_mark_) return;
    houses_mark_ = std::move(mark), houses_.clear();
    if (sites)
      for (const Json& r : it->second.items()) {
        const int site = r.integer("site", 0);
        const Json& b = (*sites)[size_t(site)];
        const double x = b.num("x", 0), z = b.num("z", 0), c = std::cos(b.num("yaw", 0)), s = std::sin(b.num("yaw", 0)), y = ctx.height(x, z);
        const auto put = [&](const Json& p) { return V3{x + c * p[0].number() + s * p[2].number(), y + p[1].number(), z - s * p[0].number() + c * p[2].number()}; };
        House& h = houses_[site];
        for (const Json& p : r.get("spots").items()) {
          House::Spot spot;
          const std::string what = p.text("for", "");
          spot.posture = what == "sit" ? Posture::kSit : what == "lie" ? Posture::kLie : what == "work" ? Posture::kWork : Posture::kStand;
          spot.at = put(p.get("at")), spot.yaw = p.num("yaw", 0) + b.num("yaw", 0);
          for (const Json& q : p.get("path").items()) spot.path.push_back(put(q));
          if (spot.path.size() > 1) h.spots.push_back(std::move(spot));
        }
      }
    for (Person& e : people_)  // whose building is gone or changed stands where it is
      if (e.inside >= 0 && (!houses_.count(e.inside) || size_t(std::max(0, e.spot)) >= houses_[e.inside].spots.size())) {
        e.inside = e.spot = -1, e.route.clear(), e.leaving = false, e.activity = "idle";
        double fx, fz;
        if (free_spot(ctx, e.x, e.z, fx, fz)) e.x = fx, e.z = fz;
      }
  }
  // A place nobody else has: a bed by night, else a seat, or something to do.
  int find_spot(const Person& e, size_t who, int site, bool work, bool night) const {
    const auto& spots = houses_.at(site).spots;
    std::vector<char> taken(spots.size(), 0);
    for (const Person& q : people_)
      if (&q != &e && q.inside == site && q.spot >= 0 && !q.leaving) taken[size_t(q.spot)] = 1;
    int best = -1;
    double least = 1e9;
    for (size_t i = 0; i < spots.size(); ++i) {
      if (taken[i]) continue;
      const Posture p = spots[i].posture;
      double cost = Rng(uint32_t(i * 7919 + who * 104729 + size_t(clock_ * (night ? 0 : 1)) * 31 + 5))();
      if (night) cost += p == Posture::kLie ? 0 : p == Posture::kSit ? 2 : 4;
      else if (work) cost += p == Posture::kWork ? 0 : p == Posture::kSit ? 2 : p == Posture::kStand ? 3 : 9;
      else cost += p == Posture::kLie ? 9 : p == Posture::kSit ? 0 : .4;
      if (int(i) == e.spot && !night) cost += 1;
      if (cost < least) least = cost, best = int(i);
    }
    return best;
  }
  static bool is_night(const Person& e, double hour) {
    const double h = std::fmod(hour - e.shift + 24, 24);
    return h >= 21.5 || h < 6.5;
  }
  // Whoever has come to a building with rooms goes in; whoever was at home all along is there already.
  void step_in(Person& e, size_t who, double hour) {
    const bool work = e.activity == "work";
    if (!work && e.activity != "home") return;
    const int site = work ? e.workplace : e.home;
    if (!houses_.count(site)) return;
    const int spot = find_spot(e, who, site, work, !work && is_night(e, hour));
    if (spot < 0) return;  // full: as if it had no rooms
    const House::Spot& s = houses_.at(site).spots[size_t(spot)];
    e.inside = site, e.spot = spot, e.at_work = work, e.leaving = false, e.leg = 0, e.route.clear(), e.path.clear(), e.use_flow = false;
    if (work || e.arrived) e.route = s.path, e.route.push_back(s.at);
    else e.x = s.at.x, e.y = s.at.y, e.z = s.at.z, e.yaw = s.yaw;
    e.arrived = false, e.activity = work ? "work" : "indoors", e.wait = 20 + 40 * Rng(uint32_t(who) * 31 + 7)();
  }
  // From where it is to another place, or out, back along the way it came as far as both go the same.
  void go_on(Person& e, int spot) {
    const auto& spots = houses_.at(e.inside).spots;
    const std::vector<V3>& was = spots[size_t(e.spot)].path;
    size_t same = 0;
    if (spot >= 0) {
      const std::vector<V3>& to = spots[size_t(spot)].path;
      while (same < was.size() && same < to.size() && len(was[same] - to[same]) < 1e-3) ++same;
    }
    e.route.clear(), e.leg = 0;
    for (size_t k = was.size(); k-- > (same ? same - 1 : 0);) e.route.push_back(was[k]);
    e.leaving = spot < 0;
    if (spot < 0) return;
    const House::Spot& s = spots[size_t(spot)];
    for (size_t k = same; k < s.path.size(); ++k) e.route.push_back(s.path[k]);
    e.route.push_back(s.at), e.spot = spot;
  }
  // Life within doors: on the way through the rooms, or at a place in them.
  void live(Context& ctx, Person& e, size_t who, double hour, double scale, double dt, const WeatherCond& wc, Rng& r, Json& steps) {
    constexpr double kSpeed = 1.1;
    if (e.activity == "idle" || e.activity == "home") e.activity = e.at_work ? "work" : "indoors";
    if (e.leg < e.route.size()) {
      double left = kSpeed * dt;
      const V3 from{e.x, e.y, e.z};
      V3 at = from;
      while (left > 0 && e.leg < e.route.size()) {
        const V3 to = e.route[e.leg] - at;
        const double d = len(to);
        if (d <= left) at = e.route[e.leg++], left -= d;
        else at = at + to * (left / d), left = 0;
      }
      const V3 gone = at - from;
      e.x = at.x, e.y = at.y, e.z = at.z;
      const double speed = std::hypot(gone.x, gone.z) / dt;
      if (speed > .2) {
        const double turn = std::remainder(std::atan2(gone.x, gone.z) - e.yaw, 2 * M_PI);
        e.yaw += clamp(turn, -7 * dt, 7 * dt);
      }
      e.vx = gone.x / dt, e.vz = gone.z / dt;
      if (e.leg < e.route.size()) {
        e.intent = {e.route.back().x, e.route.back().z, speed, Posture::kWalk};
        stride(ctx, e, who, std::max(speed, .3), dt, steps);
        return;
      }
      e.route.clear(), e.leg = 0, e.vx = e.vz = 0;
      if (e.leaving) {
        e.inside = e.spot = -1, e.leaving = false, e.activity = "idle", e.retry = -1e9;
        e.intent = {e.x, e.z, 0, Posture::kStand};
        stride(ctx, e, who, 0, dt, steps);
        return;
      }
    }
    const House::Spot& s = houses_.at(e.inside).spots[size_t(e.spot)];
    e.x = s.at.x, e.y = s.at.y, e.z = s.at.z, e.yaw = s.yaw;
    e.intent = {e.x, e.z, 0, s.posture};
    stride(ctx, e, who, 0, dt, steps);
    const std::string want = scheduled_goal(e, std::fmod(hour - e.shift + 24, 24), wc);
    e.wait -= dt * std::max(1.0, scale / 60);
    if (want != "stay" && want != (e.at_work ? "work" : "home") && (want != "wander" || e.wait <= 0)) {
      go_on(e, -1);
      return;
    }
    const bool night = !e.at_work && is_night(e, hour), lies = s.posture == Posture::kLie;
    if (night ? lies || e.wait > 0 : !lies && e.wait > 0) return;
    const int spot = find_spot(e, who, e.inside, e.at_work, night);
    e.wait = 30 + 60 * r();
    if (spot >= 0 && spot != e.spot) go_on(e, spot);
  }

  Person& person_of(const Json& a) {
    const int i = a.integer("person", 0);
    if (i < 0 || size_t(i) >= people_.size()) throw Error("no person of that number");
    return people_[size_t(i)];
  }
  // How far the lids are down: once in every few seconds, each person at
  // times of their own; down in a tenth of a second, up in two.
  double blink(size_t who) const {
    constexpr double kEvery = 4;
    const double t = clock_ + double(who) * 1.37, slot = std::floor(t / kEvery);
    const double at = Rng(uint32_t(slot) * 2654435761u + uint32_t(who) * 40503u + 7)() * (kEvery - .35), u = t - slot * kEvery - at;
    return u < 0 || u > .35 ? 0 : u < .1 ? eased(u / .1) : u < .15 ? 1 : 1 - eased((u - .15) / .2);
  }
  std::shared_ptr<const std::vector<float>> face_of(const Person& e, const Skin& skin, size_t who) const {
    const double shut = blink(who);
    if (shut <= 0 && e.face.empty()) return nullptr;
    auto mix = std::make_shared<std::vector<float>>(skin.morphs.size(), 0.f);
    for (size_t k = 0; k < mix->size(); ++k) {
      const std::string& name = skin.morphs[k].name;
      const auto it = e.face.find(name);
      double w = it == e.face.end() ? 0 : it->second;
      if (name.rfind("lid_close", 0) == 0) w = std::max(w, shut);
      else if (name.rfind("lid_open", 0) == 0 || name.rfind("squint", 0) == 0) w *= 1 - shut;  // the lids go one way at a time
      (*mix)[k] = float(w);
    }
    return mix;
  }
  // The clip someone is in and how far into it, `ago` seconds back. Who goes
  // is as far through the stride as the ground they covered; the rest have
  // times of their own.
  std::pair<int, double> moment(const Person& e, size_t who, const Skin& skin, double ago) const {
    const double t = clock_ - ago + double(who) * 1.37;
    if (e.held.empty() && e.down <= 0 && e.intent.posture == Posture::kWalk) {
      const int clip = skin.clip(e.gait);
      if (clip >= 0) return {clip, (e.step - ago * e.pace + 1) * skin.clips[size_t(clip)].duration};
    }
    if (e.began >= 0 && !e.held.empty() && e.down <= 0) {
      const int clip = skin.clip(e.held);
      const double whole = skin.clips[size_t(clip)].duration;
      return {clip, clamp(clock_ - ago - e.began, 0, whole * (1 - 1. / std::max(2, skin.clips[size_t(clip)].frames)))};
    }
    return {skin.clip(e.held.empty() || e.down > 0 ? clip_of(e.intent, t) : e.held), t};
  }
  Json take_pose(Context& ctx, Person& e, const Json& ask) {
    if (looks_.empty()) looks_ = make_looks(uint32_t(ctx.seed));
    body::Posed made = body::pose(looks_[size_t(e.look) % looks_.size()], ask);
    e.held = "pose", e.pose = ask, e.posed = std::move(made.clip), e.posed_skin.clear();
    return made.report;
  }
  std::shared_ptr<const Skin> skin_in_pose(Person& e, int level) {
    auto& kept = e.posed_skin[level];
    if (!kept) {
      auto skin = std::make_shared<Skin>(*body::cached(e.cut ? shorn(e) : looks_[size_t(e.look) % looks_.size()], level)->skin);
      skin->clips = {e.posed};
      kept = skin;
    }
    return kept;
  }

  Design shorn(const Person& e) const {
    Design d = looks_[size_t(e.look) % looks_.size()];
    d.values["groomed"] = 1, d.values["hair"] = std::max(d.get("hair"), .3);
    if (e.cut->color >= 0) d.colors["hair"] = uint32_t(e.cut->color);
    return d;
  }

  // Air that people and animals stir as they go; a person by its place in the list, from 1.
  void stirred(const Context& ctx, Draught& air) const {
    for (const Living& l : persons(ctx)) air.add(l.solid.p, l.velocity, l.solid.half.x, l.solid.half.y + l.solid.half.x, l.id + 1);
    for (const Living& l : animals(ctx)) air.add(l.solid.p, l.velocity, std::min(l.solid.half.x, l.solid.half.z), l.solid.half.y);
  }

  // Hair goes with the head and the air.
  void comb(Context& ctx, double dt) {
    if (std::none_of(people_.begin(), people_.end(), [](const Person& e) { return bool(e.cut); })) return;
    if (looks_.empty()) looks_ = make_looks(uint32_t(ctx.seed));
    const auto it = ctx.records.find("weather.state");
    const Json weather = it == ctx.records.end() ? Json() : it->second;
    const Gusts gusts(weather);
    const double to = weather.is_object() ? weather.num("wind_dir", 0) : 0, blow = weather.is_object() ? weather.num("wind_speed", 0) : 0;
    Draught draught(ctx);  // others go by
    stirred(ctx, draught);
    for (size_t i = 0; i < people_.size(); ++i) {
      Person& e = people_[i];
      if (!e.cut) continue;
      if (e.activity == "home") {
        e.hair.reset();
        continue;
      }
      const Design d = shorn(e);
      const body::Stance now{e.x, e.y, e.z, e.yaw};
      if (!e.hair) e.hair = std::make_shared<body::Hair>(d, *e.cut), e.combed = now;
      if (std::hypot(now.x - e.combed.x, now.y - e.combed.y, now.z - e.combed.z) > 1 + 10 * dt) e.hair->carry(now);
      e.combed = now;
      const V3 air = V3{std::cos(to), 0, std::sin(to)} * (blow * gusts.wind(e.x, e.z));
      const V3 stood{e.x, e.y + .8, e.z};
      const Draught stir = draught.about(stood - V3{1, 1, 1}, stood + V3{1, 1, 1}, int(i) + 1);
      const bool still = e.held == "pose" && e.down <= 0;
      const auto skin = still ? skin_in_pose(e, 2) : body::cached(d, 2)->skin;
      const auto [clip, t] = still ? std::pair<int, double>{0, 0.} : moment(e, i, *skin, 0);
      e.hair->step(dt, pose_of(*skin, clip, t), now, [&](V3 p) { return air + stir.wakes(p); });
    }
  }

  // Loose clothes go with the body and the air.
  void clothe(Context& ctx, double dt) {
    if (std::none_of(people_.begin(), people_.end(), [](const Person& e) { return !e.worn.empty(); })) return;
    if (looks_.empty()) looks_ = make_looks(uint32_t(ctx.seed));
    const auto it = ctx.records.find("weather.state");
    const Json weather = it == ctx.records.end() ? Json() : it->second;
    const Gusts gusts(weather);
    const double to = weather.is_object() ? weather.num("wind_dir", 0) : 0, blow = weather.is_object() ? weather.num("wind_speed", 0) : 0;
    Draught draught(ctx);  // others go by
    stirred(ctx, draught);
    const int parts = std::max(1, int(std::ceil(dt / .02 - 1e-9)));
    for (size_t i = 0; i < people_.size(); ++i) {
      Person& e = people_[i];
      if (e.worn.empty()) continue;
      if (e.activity == "home") {
        e.outfit.reset();
        continue;
      }
      const Design& d = looks_[size_t(e.look) % looks_.size()];
      const auto mesh = body::cached(d, 2);
      const body::Stance now{e.x, e.y, e.z, e.yaw};
      if (!e.outfit) e.outfit = std::make_shared<body::Outfit>(d, e.worn), e.stood = now;
      const double far = std::hypot(now.x - e.stood.x, now.y - e.stood.y, now.z - e.stood.z);
      if (far > 1 + 10 * dt) e.outfit->carry(now), e.stood = now;  // set down elsewhere
      const V3 air = V3{std::cos(to), 0, std::sin(to)} * (blow * gusts.wind(e.x, e.z));
      const V3 stood{e.x, e.y + .8, e.z};
      const Draught stir = draught.about(stood - V3{1, 1, 1}, stood + V3{1, 1, 1}, int(i) + 1);
      const double turn = std::remainder(now.yaw - e.stood.yaw, 2 * M_PI);
      for (int p = 1; p <= parts; ++p) {
        const double u = double(p) / parts;
        const bool still = e.held == "pose" && e.down <= 0;
        const auto skin = still ? skin_in_pose(e, 2) : mesh->skin;
        const auto [clip, t] = still ? std::pair<int, double>{0, 0.} : moment(e, i, *skin, dt * (1 - u));
        const body::Stance at{e.stood.x + (now.x - e.stood.x) * u, e.stood.y + (now.y - e.stood.y) * u, e.stood.z + (now.z - e.stood.z) * u, e.stood.yaw + turn * u};
        e.outfit->step(dt / parts, pose_of(*skin, clip, t), at, [&](V3 p) { return air + stir.wakes(p); });
      }
      e.stood = now;
    }
  }

  // The fabrics; with a wind, how far a strip of each that hangs by its end
  // leans in it: so far that its weight and the push of the air are even.
  static Json fabrics(const Json& a) {
    Json out = body::describe_garments();
    if (!a.has("wind")) return out;
    const double wind = a.num("wind", 0), length = a.num("length", .8);
    if (!(wind >= 0 && wind <= 20) || !(length >= .2 && length <= 2)) throw Error("wind must be 0..20 m/s and length 0.2..2 m");
    const std::string only = a.text("fabric", "");
    if (!only.empty() && !body::fabric(only)) throw Error("unknown fabric '" + only + "'");
    Json lean = Json::object();
    for (const body::Fabric& f : body::fabrics()) {
      if (!only.empty() && f.id != only) continue;
      body::Garment g;
      g.fabric = f.id;
      body::Flag strip(g, {0, 0, 0}, length, length / 4, true, 0);
      const body::Air air = [wind](V3) { return V3{wind, 0, 0}; };
      V3 end{0, 0, 0};
      double worst = 0;
      constexpr int kSettle = 180, kSeen = 240;
      for (int k = 0; k < kSettle + kSeen; ++k) {
        strip.step(1 / 60., air);
        if (k < kSettle) continue;
        const body::Cloth::Grid grid = strip.cloth().grids()[0];
        V3 sum{0, 0, 0};
        for (int c = 0; c < grid.cols; ++c) sum = sum + strip.cloth().at()[size_t(grid.first + (grid.rows - 1) * grid.cols + c)];
        end = end + sum * (1. / grid.cols / kSeen);
        worst = std::max(worst, strip.cloth().stretch());
      }
      Json o = Json::object();
      o["degrees"] = std::atan2(end.x, -end.y) * 180 / M_PI, o["stretch"] = worst;
      lean[f.id] = o;
    }
    out["lean"] = lean;
    return out;
  }

  Json schedule_json_;
  std::map<std::string, std::string> occupations_;
  std::map<std::string, std::vector<ScheduleSlot>> schedules_;
  WeatherRules wrule_;
  std::vector<Person> people_;
  std::vector<Design> looks_;
  bool custom_ = false;
  nav::CostField field_;
  nav::FlowField centre_flow_;
  double cx_ = 0, cz_ = 0;
  int64_t steps_ = 0;  // set down since the start
  double clock_ = 0, built_ = -1e9, published_ = -1;
  std::map<int, House> houses_;  // those with rooms, by their index in settlement.sites
  std::string houses_mark_ = "-";
  uint64_t lying_ = 0;  // bodies that lay about when the field was built

  void load_schedules() {
    schedule_json_ = Json::parse(reinterpret_cast<const char*>(kPeopleSchedulesJson));
    occupations_.clear(), schedules_.clear();
    if (schedule_json_.has("occupations"))
      for (const auto& [k, v] : schedule_json_.get("occupations").members()) occupations_[k] = v.string();
    if (schedule_json_.has("weather")) {
      const Json& w = schedule_json_.get("weather");
      wrule_.rain_mm_shelter = w.num("rain_mm_shelter", 1.0);
      wrule_.rain_shelter = w.num("rain_shelter", .15);
      wrule_.heavy_rain_mm = w.num("heavy_rain_mm", 5.0);
      wrule_.heavy_rain = w.num("heavy_rain", .5);
      wrule_.cold_temp_c = w.num("cold_temp_c", 2.0);
      wrule_.winter_curfew = w.num("winter_curfew_hours", 1.5);
    }
    if (schedule_json_.has("schedules"))
      for (const auto& [age, list] : schedule_json_.get("schedules").members()) {
        std::vector<ScheduleSlot> slots;
        for (const auto& row : list.items())
          slots.push_back({row.num("from", 0), row.num("to", 24), row.text("goal", "home")});
        schedules_[age] = std::move(slots);
      }
  }

  WeatherCond read_weather(const Context& ctx) const {
    WeatherCond c;
    auto it = ctx.records.find("weather.state");
    if (it == ctx.records.end() || !it->second.is_object()) return c;
    const Json& ws = it->second;
    double rain = ws.num("rain", 0);
    double mm = std::max(ws.num("rain_mm_per_hour", 0), ws.num("mm_per_hour", 0));
    bool snow = ws.flag("snowing", false);
    c.rain_mm = mm, c.temp = ws.num("temperature", 15), c.season = ws.text("season", "summer");
    c.raining = rain >= wrule_.rain_shelter || mm >= wrule_.rain_mm_shelter || snow;
    c.heavy_rain = rain >= wrule_.heavy_rain || mm >= wrule_.heavy_rain_mm;
    c.cold = c.season == "winter" || c.temp <= wrule_.cold_temp_c;
    return c;
  }

  std::string scheduled_goal(const Person& e, double h, const WeatherCond& wc) const {
    if (e.home < 0) return "wander";
    auto it = schedules_.find(e.age);
    if (it == schedules_.end()) it = schedules_.find("adult");
    std::string goal = "home";
    if (it != schedules_.end()) {
      for (const ScheduleSlot& s : it->second) {
        double to = s.to;
        if (wc.cold && s.goal == "centre" && to > 17.5) to = std::max(s.from + .5, to - wrule_.winter_curfew);
        if (h >= s.from && h < to) {
          goal = s.goal;
          break;
        }
      }
    }
    // Weather shelter: in rain/snow, leisure and children/elders stay indoors; in heavy rain some workers shelter too.
    if (wc.raining) {
      if (goal == "centre" || e.age == "child" || e.age == "elder") return "home";
      if (wc.heavy_rain && goal == "work" && e.rain_tol < .55) return "home";
    }
    return goal;
  }

  std::vector<int> components() const {
    const int n = field_.n;
    std::vector<int> comp(size_t(n) * n, -1);
    const int mv[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    std::queue<int> q;
    int next_id = 0;
    for (int k = 0; k < n * n; ++k) {
      if (field_.blocked[size_t(k)] || comp[size_t(k)] >= 0) continue;
      int id = next_id++;
      comp[size_t(k)] = id;
      q.push(k);
      while (!q.empty()) {
        int u = q.front();
        q.pop();
        int x = u % n, z = u / n;
        for (auto& d : mv) {
          int jx = x + d[0], jz = z + d[1];
          if (jx < 0 || jz < 0 || jx >= n || jz >= n) continue;
          int v = jz * n + jx;
          if (field_.blocked[size_t(v)] || comp[size_t(v)] >= 0) continue;
          if (!field_.climbable(size_t(u), size_t(v), field_.max_step)) continue;
          comp[size_t(v)] = id;
          q.push(v);
        }
      }
    }
    return comp;
  }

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
      e.household = e.home, e.hx = e.wx = e.x, e.hz = e.wz = e.z;
      people_.push_back(e);
    }
  }

  void publish(Context& ctx) {
    Json list = Json::array();
    if (looks_.empty()) looks_ = make_looks(uint32_t(ctx.seed));
    for (const auto& e : people_) {
      Json o = Json::list(std::vector<double>{e.x, e.y, e.z, e.yaw});
      o.push(e.activity), o.push(e.home), o.push(looks_[size_t(e.look) % looks_.size()].get("height"));
      list.push(o);
    }
    ctx.records["people.agents"] = list;
    published_ = clock_;
  }

  Json stats() const {
    Json r = Json::object(), by = Json::object(), ages = Json::object(), occs = Json::object();
    std::map<std::string, int> c, ag, oc;
    std::set<int> homes, works;
    int outdoors = 0;
    for (const auto& e : people_) {
      ++c[e.activity], ++ag[e.age], ++oc[e.occupation];
      if (e.household >= 0) homes.insert(e.household);
      if (e.workplace >= 0) works.insert(e.workplace);
      if (e.activity != "home" && e.inside < 0) ++outdoors;
    }
    for (const auto& [k, v] : c) by[k] = v;
    for (const auto& [k, v] : ag) ages[k] = v;
    for (const auto& [k, v] : oc) occs[k] = v;
    r["total"] = int(people_.size()), r["outdoors"] = outdoors;
    r["households"] = int(homes.size()), r["workplaces"] = int(works.size());
    r["activities"] = by, r["ages"] = ages, r["occupations"] = occs;
    return r;
  }

  // Whoever is hit hard enough falls: from the push, in m/s for a grown person.
  void struck(const Context& ctx) {
    auto it = ctx.records.find("physics.contacts");
    if (it == ctx.records.end()) return;
    for (const Json& c : it->second.items()) {
      const int id = c.integer("id", -1);
      if (c.text("with", "") != "person" || id < 0 || size_t(id) >= people_.size()) continue;
      Person& e = people_[size_t(id)];
      if (e.activity == "home" || c.num("impulse", 0) < 70 * .8) continue;
      e.activity = "fallen", e.goal.clear(), e.path.clear(), e.use_flow = false;
      e.down = std::max(e.down, clamp(2 + c.num("impulse", 0) / 70 * .5, 2, 8));
      const Json& n = c.get("normal");  // from the person towards what struck
      if (std::hypot(n[0].number(), n[2].number()) > .3) e.yaw = std::atan2(n[0].number(), n[2].number());
    }
  }

  void mask(Context& ctx, bool force) {
    if (!force && field_.n == ctx.n && !field_.blocked.empty()) return;
    const nav::Mover& m = *nav::mover_of("foot");
    field_ = nav::build_cost(ctx, m);
    centre(ctx, cx_, cz_);
    centre_flow_ = nav::build_flow(field_, ctx.index(cx_, cz_), m.max_step, m.slope_cost);
    built_ = clock_, lying_ = nav::lying(ctx);
  }
  bool walkable(const Context&, double x, double z) const { return field_.passable_at(x, z); }
  bool free_spot(const Context&, double x, double z, double& ox, double& oz) const {
    return nav::nearest_free(field_, x, z, ox, oz);
  }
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
    int from = ctx.index(e.x, e.z), to = ctx.index(tx, tz);
    if (field_.blocked[size_t(from)]) {
      double fx, fz;
      if (free_spot(ctx, e.x, e.z, fx, fz)) e.x = fx, e.z = fz, from = ctx.index(fx, fz);
    }
    if (field_.blocked[size_t(to)] && free_spot(ctx, tx, tz, tx, tz)) to = ctx.index(tx, tz);
    auto set_out = [&](double x, double z) {
      e.goal = goal, e.activity = "walk", e.next = 0, e.path.clear();
      e.gx = x, e.gz = z, e.use_flow = false;
    };
    // Everyone heading for the middle shares one field; a stroll about it has its own way.
    if (goal == "centre" && tx == cx_ && tz == cz_ && centre_flow_.valid() && centre_flow_.dist[size_t(from)] < 1e20f) {
      set_out(cx_, cz_);
      e.use_flow = true;
      return;
    }
    const nav::Mover& m = *nav::mover_of("foot");
    auto prev = nav::search_cost(field_, from, to, m.max_step, true, m.slope_cost);
    auto path = trace_path(prev, from, to);
    if (path.empty()) {  // no way there: stay, and look again in a while
      e.retry = clock_ + 5;
      if (e.activity == "walk" || e.activity == "flee") e.activity = "idle";
      return;
    }
    set_out(tx, tz);
    e.path = std::move(path);
  }

  void plan_step(Context& ctx, Person& e, double hour, double scale, double dt, const WeatherCond& wc, Rng& r, double& pref_x, double& pref_z) {
    pref_x = pref_z = 0;
    double h = std::fmod(hour - e.shift + 24, 24);
    std::string want = scheduled_goal(e, h, wc);
    if (want == "stay") {
      if (e.activity == "home") return;
      want = "home";
    }
    double tx = want == "work" ? e.wx : want == "centre" ? cx_ : e.hx;
    double tz = want == "work" ? e.wz : want == "centre" ? cz_ : e.hz;
    bool arrived = e.activity != "walk";
    if (e.activity == "walk") {
      constexpr double speed = 1.35;
      double dist_goal = std::hypot(e.gx - e.x, e.gz - e.z);
      double arrive_r = e.goal == "centre" ? (std::hypot(e.gx - cx_, e.gz - cz_) < .1 ? 4.5 : 1.2) : e.goal == "work" ? 2.0 : .9;
      if (dist_goal <= arrive_r) {
        arrived = true;
        e.activity = e.goal == "home" ? "home" : e.goal == "work" ? "work" : e.goal == "centre" ? "leisure" : "idle"; e.arrived = true;
        e.wait = 3 + r() * 9;
      } else if (e.use_flow && centre_flow_.valid()) {
        double dx = 0, dz = 0;
        if (nav::sample_flow(centre_flow_, e.x, e.z, dx, dz)) {
          pref_x = dx * speed, pref_z = dz * speed;
        } else {
          pref_x = (e.gx - e.x) / dist_goal * speed, pref_z = (e.gz - e.z) / dist_goal * speed;
        }
      } else {
        while (e.next + 1 < e.path.size()) {
          int k = e.path[e.next];
          if (std::hypot(k % ctx.n - e.x, k / ctx.n - e.z) < .85) ++e.next;
          else break;
        }
        if (e.next >= e.path.size()) {
          arrived = true;
          e.activity = e.goal == "home" ? "home" : e.goal == "work" ? "work" : e.goal == "centre" ? "leisure" : "idle"; e.arrived = true;
          e.wait = 3 + r() * 9;
        } else {
          int k = e.path[e.next];
          double dx = k % ctx.n - e.x, dz = k / ctx.n - e.z, d = std::hypot(dx, dz);
          if (d > 1e-6) pref_x = dx / d * speed, pref_z = dz / d * speed;
        }
      }
    }
    if (!arrived) {
      if (want != e.goal && want != "wander") walk_to(ctx, e, tx, tz, want);
      return;
    }
    std::string at = e.activity == "home" ? "home" : e.activity == "work" ? "work" : e.activity == "leisure" ? "centre" : "wander";
    if (want != at && want != "wander") {
      if (clock_ >= e.retry) walk_to(ctx, e, tx, tz, want);
    } else if (want == "centre" || want == "wander") {
      e.wait -= dt * std::max(1.0, scale / 60);
      if (e.wait <= 0) {
        double ox = want == "wander" ? e.hx : tx, oz = want == "wander" ? e.hz : tz, fx, fz;
        if (free_spot(ctx, ox + (r() - .5) * 14, oz + (r() - .5) * 14, fx, fz)) walk_to(ctx, e, fx, fz, want);
        e.wait = 4 + r() * 10;
      }
    }
  }
};

}  // namespace
TESSERA_ENGINE(People, "people")
}  // namespace tessera
