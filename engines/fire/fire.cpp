// Fire engine: flames and smoke, each fire in a box of air of its own.
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "fire.hpp"

namespace tessera::fire {
namespace {

constexpr int kHearths = 1000000;  // ids of hearth fires begin here
constexpr double kCatches = 3, kClears = 30;  // seconds until a fire burns in full; until its smoke has gone

double share_of(const Json& o, const char* key, double fallback, double lo, double hi) {
  const double v = o.num(key, fallback);
  if (!(v >= lo && v <= hi)) throw Error(std::string(key) + " is out of range");
  return v;
}
double rounded(double v, double by) { return std::round(v / by) * by; }

struct Blaze {
  int id = 0;
  const Kind* kind = nullptr;
  double x = 0, y = 0, z = 0, kw = 0, radius = 0, smoke = 1, detail = 1;
  double lasts = 0;  // seconds, 0 for ever
  double age = 0, out = -1;  // seconds since it caught, and since it went out
  Points points;  // empty: a disc

  static Blaze from(const Json& o) {
    Blaze b;
    b.id = o.integer("id", 0), b.kind = &kind_of(o.text("kind", "campfire"));
    b.x = o.num("x", 0), b.y = o.num("y", 0), b.z = o.num("z", 0), b.kw = o.num("kw", b.kind->kw), b.radius = o.num("radius", b.kind->radius);
    b.smoke = o.num("smoke", 1), b.detail = o.num("detail", 1), b.lasts = o.num("seconds", 0), b.age = o.num("age", 0), b.out = o.num("out", -1);
    for (const Json& p : o.get("points").items()) b.points.push_back({p[0].number(), p[1].number(), p[2].number()});
    return b;
  }
  Json json() const {
    Json o = Json::object();
    o["id"] = id, o["kind"] = kind->id, o["x"] = x, o["y"] = y, o["z"] = z, o["kw"] = kw, o["radius"] = radius, o["smoke"] = smoke, o["detail"] = detail;
    o["seconds"] = lasts, o["age"] = age, o["out"] = out;
    if (!points.empty()) {
      o["points"] = Json::array();
      for (const auto& p : points) o["points"].push(Json::list(std::vector<double>{rounded(p[0], .01), rounded(p[1], .01), rounded(p[2], .01)}));
    }
    return o;
  }
  Points where() const { return points.empty() ? disc(x, y, z, radius, kind->flames ? radius : 0, 160, uint32_t(id)) : points; }
  Feed feed() const {
    Feed f;
    const double strong = out >= 0 ? 0 : eased((age + .6) / kCatches), each = kind->smoke * smoke / kWood;
    if (kind->flames) f.kw = kw * strong, f.burn_smoke = each;
    else f.warm = kw * strong * kRises, f.smoke = kw * strong * each, f.draught = kind->draught * strong;
    return f;
  }
};

// The box for a fire: high enough for its flames and the smoke over them,
// and drawn out to where the wind takes the smoke.
Plume::Plan plan_for(const Context& ctx, const Blaze& b, Wind wind) {
  Plume::Plan plan;
  double reach = b.radius;
  for (const auto& p : b.points) reach = std::max({reach, std::fabs(p[0] - b.x), std::fabs(p[2] - b.z)});
  const bool flue = std::string(b.kind->id) == "hearth";
  plan.cell = std::clamp((b.kind->flames ? breadth(b.kw) / b.kind->fine : b.kind->cell) / b.detail, .02, 2.0);
  const int high = int(8 * std::lround((flue ? 48 : 64) * b.detail / 8)), wide = int(8 * std::ceil((24 * b.detail + 2 * reach / plan.cell) / 8));
  plan.n[1] = std::max(16, high);
  const double tall = plan.n[1] * plan.cell;
  // How far the wind carries the gas on its way up, at the speeds measured
  // over fires: rising with the height in the flames, then even, then falling.
  const double wide_kw = std::max(1.0, b.kw), five = std::pow(wide_kw, .2);
  double far = 0;
  for (int i = 0; i < 32; ++i) {
    const double h = (i + .5) / 32 * tall, at = h / (five * five), up = five * (at < .08 ? 6.8 * std::sqrt(at) : at < .2 ? 1.9 : 1.1 / std::cbrt(at));
    far += std::log((h + .3) / .3) / std::log(10.3 / .3) / up * tall / 32;
  }
  const double drift[3] = {wind.x * far, 0, wind.z * far};
  for (int i : {0, 2}) {
    const int more = int(8 * std::lround(std::min(std::fabs(drift[i]) / plan.cell, 56 * b.detail) / 8));
    plan.n[i] = wide + more;
    const double centre = i ? b.z : b.x;
    // On a lattice of its own, so that a box can be moved without blurring.
    plan.at[i] = std::floor((centre - wide * plan.cell / 2) / plan.cell) * plan.cell - (drift[i] < 0 ? more * plan.cell : 0);
  }
  double low = b.y;
  for (int z = 0; z <= 8; ++z)
    for (int x = 0; x <= 8; ++x) low = std::min(low, ctx.height(plan.at[0] + x * plan.n[0] * plan.cell / 8, plan.at[2] + z * plan.n[2] * plan.cell / 8));
  low = flue ? b.y - 7 : std::max(low - plan.cell, b.y - .25 * tall);
  plan.at[1] = std::floor(low / plan.cell) * plan.cell;
  plan.floor = plan.at[1] - ctx.height(b.x, b.z);
  return plan;
}

// Share of the homes with a fire on the hearth: for meals, and against cold.
double lit_by(double hour, double warmth) {
  auto meal = [&](double at, double wide, double most) { return most * std::exp(-std::pow((hour - at) / wide, 2)); };
  const double cooks = std::max({meal(7, 1, .45), meal(12, 1, .5), meal(18.3, 1.4, .7)}), cold = clamp((14 - warmth) / 16, 0, 1);
  return std::max(cooks, cold * (hour > 6 && hour < 23 ? .85 : .4));
}
double draw(int a, int b) {
  uint32_t h = uint32_t(a) * 73856093u ^ uint32_t(b) * 19349663u;
  h ^= h >> 13, h *= 0x5bd1e995u, h ^= h >> 15, h *= 0x27d4eb2du, h ^= h >> 16;
  return (h & 0xffffff) / 16777215.0;
}

// A log from one point to another, six-sided, thinner towards the far end.
void log_between(MeshBuilder& b, const double p[3], const double q[3], double r, uint32_t bark, uint32_t end) {
  double d[3], l = 0, u[3], v[3];
  for (int i = 0; i < 3; ++i) d[i] = q[i] - p[i], l += d[i] * d[i];
  l = std::sqrt(l);
  for (double& k : d) k /= l;
  const double across = std::max(1e-6, std::hypot(d[0], d[2]));
  u[0] = d[2] / across, u[1] = 0, u[2] = -d[0] / across;
  v[0] = d[1] * u[2] - d[2] * u[1], v[1] = d[2] * u[0] - d[0] * u[2], v[2] = d[0] * u[1] - d[1] * u[0];
  constexpr int kSides = 7;
  double dark[3], pale[3];
  for (int part = 0; part < 4; ++part) {  // three lengths, then both ends
    const uint32_t first = uint32_t(b.m.positions.size() / 3);
    if (part < 3) {
      for (int e = 0; e < 2; ++e)
        for (int s = 0; s < kSides; ++s) {
          const double t = (part + e) / 3.0, a = s * 2 * M_PI / kSides, w = r * (1 - .25 * t) * (1 + .12 * std::sin(s * 2.4 + part + e));
          MeshBuilder::rgb(bark, 1.25 - .85 * t, dark);  // charred where they meet
          b.vertex(p[0] + d[0] * l * t + (u[0] * std::cos(a) + v[0] * std::sin(a)) * w, p[1] + d[1] * l * t + (u[1] * std::cos(a) + v[1] * std::sin(a)) * w,
                   p[2] + d[2] * l * t + (u[2] * std::cos(a) + v[2] * std::sin(a)) * w, dark);
        }
      for (uint32_t s = 0; s < kSides; ++s) {
        const uint32_t i = first + s, j = first + (s + 1) % kSides;
        b.m.indices.insert(b.m.indices.end(), {i, i + kSides, j, j, i + kSides, j + kSides});
      }
    } else {
      MeshBuilder::rgb(end, 1, pale);
      for (int s = 0; s < kSides; ++s) {
        const double a = s * 2 * M_PI / kSides, w = r * (1 + .12 * std::sin(s * 2.4));
        b.vertex(p[0] + (u[0] * std::cos(a) + v[0] * std::sin(a)) * w, p[1] + (u[1] * std::cos(a) + v[1] * std::sin(a)) * w, p[2] + (u[2] * std::cos(a) + v[2] * std::sin(a)) * w, pale);
      }
      for (uint32_t s = 1; s + 1 < kSides; ++s) b.m.indices.insert(b.m.indices.end(), {first, first + s, first + s + 1});
    }
  }
}

// Wood stood up against itself, for a fire of radius 1.
Mesh wood() {
  MeshBuilder b;
  for (int i = 0; i < 9; ++i) {
    const double turn = i * 2 * M_PI / 9 + .35 * draw(i, 1), far = 1.05 + .3 * draw(i, 2), r = .11 + .05 * draw(i, 3);
    const double p[3] = {far * std::cos(turn), r * .7, far * std::sin(turn)}, over = .16 + .12 * draw(i, 4);
    const double q[3] = {-over * std::cos(turn + .5), .95 + .3 * draw(i, 5), -over * std::sin(turn + .5)};
    log_between(b, p, q, r, 0x4a3626, 0xb08a5c);
  }
  return b.done("fire.wood");
}
Mesh embers() {
  MeshBuilder b;
  constexpr int kRound = 14, kRings = 4;
  const double none[3] = {0, 0, 0};
  for (int j = 0; j <= kRings; ++j)
    for (int i = 0; i < kRound; ++i) {
      const double far = .95 * j / kRings, turn = i * 2 * M_PI / kRound, up = .16 * (1 - far * far) + .05 * draw(i * 7 + j, 8);
      b.vertex(far * std::cos(turn), up, far * std::sin(turn), none);
      const double hot = std::pow(draw(i * 5 + j, 9), 2) * (1 - .9 * far);
      for (size_t k = 0; k < 3; ++k) b.m.colors[b.m.colors.size() - 3 + k] = float(hot * (k == 0 ? 2.2 : k == 1 ? .42 : .05) + .015);
    }
  for (uint32_t j = 0; j < kRings; ++j)
    for (uint32_t i = 0; i < kRound; ++i) {
      const uint32_t p = j * kRound + i, q = j * kRound + (i + 1) % kRound;
      if (j) b.m.indices.insert(b.m.indices.end(), {p, q, p + kRound});
      b.m.indices.insert(b.m.indices.end(), {q, q + kRound, p + kRound});
    }
  Mesh m = b.done("fire.embers");
  m.glows = true, m.casts_shadow = false;
  return m;
}

class Fire : public Engine {
 public:
  std::string name() const override { return "fire"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "fire";
    d["version"] = kVersion;
    d["summary"] = "Flames and smoke as a flow of hot gas: campfires, bonfires, burning houses, smouldering heaps and the smoke of chimneys, blown by the wind and turned aside by land and roofs.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "hydro.depth", "settlement.roof", "settlement.flues", "settlement.sites", "weather.state"});
    declare(d, R"J({
      "fire.fires":{"kind":"list","for":"engines","holds":{"id":"number","kind":"id from kinds","x":"m","y":"foot of the fire, m","z":"m","kw":"heat given off",
        "radius":"m","smoke":"times that of its kind","detail":"fineness of the flow","seconds":"how long it burns, 0 for good","age":"s since it caught",
        "out":"s since it went out, -1 while it burns","points?":"[[x,y,z],...] where it burns, for fires of many places"},
        "when":"every operation, and each tick while one burns"},
      "fire.puffs":{"kind":"table","for":"host","holds":["x, m","y, m","z, m","edge of the cube of air, m","smoke, g/m3","glow of flame, 0 for none","kelvin above the air"],
        "when":"each tick while a fire or its smoke is there; for hosts that draw them on their own"},
      "fire.hearths":{"kind":"object","for":"internal","holds":{"most":"chimneys that smoke at most",
        "share?":"share of the houses with a fire lit; without it by the cold and the hour"},"when":"fire.hearths"}})J");
    d["presents"] = true;
    d["gpu"] = "Metal or Vulkan compute, same laws as the CPU";
    std::vector<std::string> kinds;
    for (const Kind& k : kKinds) kinds.push_back(k.id);
    d["kinds"] = Json::list(kinds);
    Json& o = d["ops"];
    o["reset"] = op_spec("Put out every fire and clear its smoke.", Json());
    o["light"] = op_spec("Light a fire. It stands on the ground at x, z, covers the roof of a building, or burns evenly over the surface of a mesh.", Json::parse(R"J({
      "kind":"campfire (default) | bonfire | blaze | smoulder | hearth","x":"metres","z":"metres","y":"default the ground",
      "site":"or the zero-based settlement.sites index of a building to set on fire","mesh":"or {positions[], indices[]} in world metres",
      "kw":"rate of heat, 0.5..50000; default by kind, for a building 250 for each square metre of floor","radius":"metres, 0.05..20, default by kind",
      "smoke":"times the usual smoke of its kind, 0..20, default 1","seconds":"how long it burns, default 0 for ever",
      "detail":"finer cells, 0.25..2, default 1; twice the detail costs about sixteen times as much, a quarter suits many fires or a weak processor"})J"));
    o["hearths"] = op_spec("Keep fires on the hearths of homes: smoke rises from settlement.flues. Which homes have one follows the hour and the cold, or a fixed share.",
                           Json::parse(R"J({"on":"default true","share":"of the homes, 0..1, or auto (default)","most":"fires at a time, 1..64, default 10; each costs as much as a campfire"})J"));
    o["out"] = op_spec("Put fires out. Their smoke drifts off within half a minute.", Json::parse(R"J({"id":"one fire; default all but the hearths"})J"));
    o["simulate"] = op_spec("Let the fires burn for a while.", Json::parse(R"J({"seconds":"0..600, default 8"})J"));
    o["measure"] = op_spec("Let one fire burn and average what instruments in its air would read: flow in m/s, kelvin above the air, g/m3 of smoke; and the fire itself: kW, and the height of its flames.",
                           Json::parse(R"J({"id":"default the first fire","points":"[[x,y,z],...]","seconds":"0..120, default 5"})J"));
    o["state"] = op_spec("Every fire as it is now.", Json());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    if (op == "reset") {
      live_.clear(), ctx.tables.erase("fire.puffs"), ctx.records.erase("fire.fires"), ctx.records.erase("fire.hearths");
      return state(ctx);
    }
    if (op == "state") return state(ctx);
    if (op == "light") return light(ctx, a);
    if (op == "hearths") {
      if (!a.flag("on", true)) {
        ctx.records.erase("fire.hearths");
        auto fires = read(ctx);
        for (Blaze& b : fires)
          if (b.id >= kHearths && b.out < 0) b.out = 0;
        write(ctx, fires);
        return state(ctx);
      }
      Json o = Json::object();
      if (a.has("share") && a.get("share").is_number()) o["share"] = share_of(a, "share", 0, 0, 1);
      else if (a.text("share", "auto") != "auto") throw Error("share must be 0..1 or auto");
      const int most = a.integer("most", 10);
      if (most < 1 || most > 64) throw Error("most must be 1..64");
      o["most"] = most;
      ctx.records["fire.hearths"] = o, ctx.touch("fire.hearths");
      auto fires = read(ctx);
      tend(ctx, fires);
      write(ctx, fires);
      return state(ctx);
    }
    if (op == "out") {
      auto fires = read(ctx);
      bool any = false;
      for (Blaze& b : fires)
        if ((a.has("id") ? b.id == a.integer("id", 0) : b.id < kHearths) && b.out < 0) b.out = 0, any = true;
      if (a.has("id") && !any) throw Error("no burning fire has that id");
      write(ctx, fires);
      return state(ctx);
    }
    if (op == "simulate") {
      // Baking asks for rest, which a fire never finds.
      const double seconds = a.has("until") ? a.num("seconds", 8) : share_of(a, "seconds", 8, 0, 600);
      for (double left = seconds; left > 1e-9; left -= .25) advance(ctx, std::min(left, .25));
      return state(ctx);
    }
    if (op == "measure") return measure(ctx, a);
    throw Error("fire has no op '" + op + "'");
  }

  bool tick(Context& ctx, double dt) override {
    advance(ctx, dt);
    return false;
  }

  void present(Context& ctx, Scene& scene) override {
    const auto fires = read(ctx);
    // By day the eye hardly sees the light of a fire on what is about it.
    const double dark = darkness(ctx);
    for (const Blaze& b : fires) {
      if (b.kind->flames && b.points.empty()) {
        if (!scene.find("fire.wood")) scene.add(wood()), scene.add(embers());
        Instance in;
        in.x = float(b.x), in.y = float(b.y), in.z = float(b.z), in.sx = in.sz = float(b.radius), in.sy = float(b.radius), in.yaw = float(6.28 * draw(b.id, 6));
        scene.instances["fire.wood"].push_back(in);
        const float glow = b.out < 0 ? 1.f : float(std::exp(-b.out / 8));
        in.r = in.g = in.b = glow;
        scene.instances["fire.embers"].push_back(in);
      }
      auto it = live_.find(b.id);
      if (it == live_.end()) continue;
      const Plume& plume = *it->second.plume;
      const auto& plan = plume.plan();
      Volume v;
      v.name = "fire." + std::to_string(b.id);
      for (int i = 0; i < 3; ++i) v.n[i] = plan.n[i], v.at[i] = float(plan.at[i]);
      v.cell = float(plan.cell), v.albedo = float(b.kind->albedo);
      v.risen = float(std::fmod(b.age * 1.4 * std::pow(std::max(1.0, b.kw), .2), 4000));
      v.cells.resize(plume.cells() * 3);
      const float* a = plume.state();
      for (size_t k = 0; k < plume.cells(); ++k) {
        const float heat = std::clamp(a[k * 8 + 5], 0.f, .95f);
        v.cells[k * 3] = float(kDims) * std::max(0.f, a[k * 8 + 4]), v.cells[k * 3 + 1] = std::max(0.f, a[k * 8 + 7]), v.cells[k * 3 + 2] = float(kAir) * heat / (1 - heat);
      }
      const auto now = plume.summary();
      if (now.kw > 0) {
        Lamp l;
        for (int i = 0; i < 3; ++i) l.at[i] = float(now.at[i]);
        l.color[0] = 1, l.color[1] = .46f, l.color[2] = .14f;
        l.half_w = l.half_h = 0;  // the flames themselves are in the volume
        l.cast = float(6 * std::pow(now.kw / 60, .6) * (.012 + dark)), l.reach = float(std::min(160.0, std::sqrt(l.cast / .02)));
        if (l.reach > .5) scene.shine(l);
      }
      scene.volumes.push_back(std::move(v));
    }
  }

  Json save(const Context&) const override {
    Json s = Json::array();
    for (const auto& [id, l] : live_) {
      if (id >= kHearths) continue;  // there are many, and their smoke is soon there again
      Json o = l.plume->save();
      o["id"] = id, o["wind"] = Json::list(std::vector<double>{l.planned.x, l.planned.z});
      s.push(o);
    }
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    live_.clear();
    if (!s.is_array()) return;
    const auto fires = read(ctx);
    for (const Json& o : s.items())
      for (const Blaze& b : fires) {
        if (b.id != o.integer("id", -1)) continue;
        Plume::Plan plan;
        for (size_t i = 0; i < 3; ++i) plan.n[i] = int(o.get("cells")[i].number()), plan.at[i] = o.get("at")[i].number();
        plan.cell = o.num("cell", .1), plan.floor = o.num("floor", 0);
        Live& l = live_[b.id];
        l.plume = std::make_unique<Plume>(ctx, plan, b.where(), b.kw);
        l.plume->load(o);
        l.planned = {o.get("wind")[0].number(), o.get("wind")[1].number()};
      }
  }

 private:
  struct Live {
    std::unique_ptr<Plume> plume;
    Wind planned;
  };
  std::map<int, Live> live_;

  static std::vector<Blaze> read(const Context& ctx) {
    std::vector<Blaze> out;
    if (auto it = ctx.records.find("fire.fires"); it != ctx.records.end())
      for (const Json& o : it->second.items()) out.push_back(Blaze::from(o));
    return out;
  }
  void write(Context& ctx, const std::vector<Blaze>& fires) {
    Json list = Json::array();
    for (const Blaze& b : fires) list.push(b.json());
    ctx.records["fire.fires"] = list, ctx.touch("fire.fires");
  }

  Json light(Context& ctx, const Json& a) {
    const int ways = int(a.has("site")) + int(a.has("mesh")) + int(a.has("x") || a.has("z"));
    if (ways != 1) throw Error("a fire needs x and z, or a site, or a mesh");
    Blaze b;
    b.kind = &kind_of(a.text("kind", a.has("site") ? "blaze" : "campfire"));
    b.kw = b.kind->kw, b.radius = share_of(a, "radius", b.kind->radius, .05, 20);
    auto fires = read(ctx);
    b.id = 1;
    for (const Blaze& f : fires)
      if (f.id < kHearths) b.id = std::max(b.id, f.id + 1);
    std::vector<std::array<double, 9>> surface;
    if (a.has("site")) {
      auto it = ctx.records.find("settlement.sites");
      const int index = a.integer("site", -1);
      if (it == ctx.records.end() || index < 0 || size_t(index) >= it->second.size()) throw Error("no building with that index");
      const Json& s = it->second[size_t(index)];
      const Channel* roof = ctx.find("settlement.roof");
      if (!roof) throw Error("buildings have no roofs to burn");
      b.x = s.num("x", 0), b.z = s.num("z", 0);
      // The roof by the metre, as triangles over the corners under it.
      const double w = s.num("w", 8) / 2 + .5, d = s.num("d", 8) / 2 + .5, c = std::cos(s.num("yaw", 0)), n = std::sin(s.num("yaw", 0)), r = std::hypot(w, d);
      auto top = [&](int x, int z, double p[3]) {
        const double dx = x - b.x, dz = z - b.z;
        const float up = roof->data[size_t(z) * size_t(ctx.n) + size_t(x)];
        p[0] = x, p[2] = z, p[1] = ctx.height(x, z) + up;
        return up > 0 && std::fabs(c * dx - n * dz) <= w && std::fabs(n * dx + c * dz) <= d;
      };
      for (int z = std::max(0, int(b.z - r)); z < std::min(ctx.n - 1, int(b.z + r) + 1); ++z)
        for (int x = std::max(0, int(b.x - r)); x < std::min(ctx.n - 1, int(b.x + r) + 1); ++x) {
          double p[4][3];
          if (!(top(x, z, p[0]) & top(x + 1, z, p[1]) & top(x, z + 1, p[2]) & top(x + 1, z + 1, p[3]))) continue;
          for (int half = 0; half < 2; ++half) {
            const int e[3] = {half ? 3 : 0, half ? 2 : 1, half ? 1 : 2};
            std::array<double, 9> t{};
            for (size_t i = 0; i < 9; ++i) t[i] = p[e[i / 3]][i % 3];
            surface.push_back(t);
          }
        }
      b.kw = std::min(30000.0, 250 * s.num("w", 8) * s.num("d", 8) * std::max(1, s.integer("floors", 1)));
    } else if (a.has("mesh")) {
      const auto &at = a.get("mesh").get("positions").items(), &index = a.get("mesh").get("indices").items();
      if (at.size() % 3 || index.size() % 3 || index.empty()) throw Error("positions and indices must come in threes");
      for (size_t f = 0; f < index.size(); f += 3) {
        std::array<double, 9> t{};
        for (size_t i = 0; i < 9; ++i) {
          const double v = index[f + i / 3].number();
          if (!(v >= 0 && v < double(at.size() / 3))) throw Error("index out of range");
          t[i] = at[size_t(v) * 3 + i % 3].number();
        }
        surface.push_back(t);
      }
    } else {
      b.x = a.num("x", 0), b.z = a.num("z", 0);
    }
    if (a.has("site") || a.has("mesh")) {
      b.points = over_surface(surface, 240, uint32_t(b.id));
      if (b.points.empty()) throw Error("there is no surface to burn");
      double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
      for (const auto& p : b.points)
        for (size_t i = 0; i < 3; ++i) lo[i] = std::min(lo[i], p[i]), hi[i] = std::max(hi[i], p[i]);
      b.x = (lo[0] + hi[0]) / 2, b.y = lo[1], b.z = (lo[2] + hi[2]) / 2, b.radius = std::max(hi[0] - lo[0], hi[2] - lo[2]) / 2;
      if (b.radius > 20) throw Error("the burning surface is wider than 40 metres");
    }
    if (!(b.x >= 0 && b.z >= 0 && b.x <= ctx.n - 1 && b.z <= ctx.n - 1)) throw Error("a fire must lie on the map");
    if (b.points.empty()) {
      b.y = a.num("y", ctx.height(b.x, b.z));
      if (!a.has("y") && ctx.depth(b.x, b.z) > .05) throw Error("there is water where the fire should be");
    }
    b.kw = share_of(a, "kw", b.kw, .5, 50000), b.smoke = share_of(a, "smoke", 1, 0, 20), b.detail = share_of(a, "detail", 1, .25, 2), b.lasts = share_of(a, "seconds", 0, 0, 1e6);
    fires.push_back(b);
    write(ctx, fires);
    Json r = Json::object();
    r["id"] = b.id, r["kw"] = b.kw;
    const auto plan = plan_for(ctx, b, wind_at(ctx, b));
    r["cell"] = plan.cell, r["cells"] = Json::list(std::vector<double>{double(plan.n[0]), double(plan.n[1]), double(plan.n[2])});
    return r;
  }

  // Lights the hearths that should burn at this hour and lets the others go out.
  static void tend(const Context& ctx, std::vector<Blaze>& fires) {
    auto how = ctx.records.find("fire.hearths");
    if (how == ctx.records.end()) return;
    auto flues = ctx.records.find("settlement.flues");
    std::set<int> wanted;
    if (flues != ctx.records.end()) {
      double warmth = 12;
      if (auto ws = ctx.records.find("weather.state"); ws != ctx.records.end()) warmth = ws->second.num("temperature", warmth);
      const double share = how->second.num("share", lit_by(world_hour(ctx), warmth));
      std::vector<std::pair<double, int>> order;
      for (size_t i = 0; i < flues->second.size(); ++i) order.push_back({draw(int(i), 77), int(i)});
      std::sort(order.begin(), order.end());
      for (const auto& [luck, i] : order)
        if (luck < share && int(wanted.size()) < how->second.integer("most", 10)) wanted.insert(i);
    }
    for (Blaze& b : fires) {
      if (b.id < kHearths || b.out >= 0) continue;
      if (!wanted.count(b.id - kHearths)) b.out = 0;
      wanted.erase(b.id - kHearths);
    }
    for (const int i : wanted) {
      const Json& f = flues->second[size_t(i)];
      fires.erase(std::remove_if(fires.begin(), fires.end(), [&](const Blaze& b) { return b.id == kHearths + i; }), fires.end());
      Blaze b;
      b.id = kHearths + i, b.kind = &kind_of("hearth"), b.x = f[0].number(), b.y = f[1].number(), b.z = f[2].number(), b.radius = b.kind->radius;
      b.kw = b.kind->kw * (.7 + .6 * draw(i, 78)), b.smoke = .6 + .9 * draw(i, 79);
      fires.push_back(b);
    }
  }

  static Wind wind_at(const Context& ctx, const Blaze& b) {
    auto ws = ctx.records.find("weather.state");
    if (ws == ctx.records.end() || ws->second.get("wind").size() != 2) return {};
    const double now = Gusts(ws->second).wind(b.x, b.z);
    return {ws->second.get("wind")[0].number() * now, ws->second.get("wind")[1].number() * now};
  }

  void burn(const Context& ctx, Blaze& b, double dt) {
    const Wind wind = wind_at(ctx, b);
    Live& l = live_[b.id];
    if (!l.plume) l.planned = wind, l.plume = std::make_unique<Plume>(ctx, plan_for(ctx, b, wind), b.where(), b.kw);
    else if (std::hypot(wind.x - l.planned.x, wind.z - l.planned.z) > 1 + .5 * std::hypot(l.planned.x, l.planned.z)) {
      const auto plan = plan_for(ctx, b, wind);
      l.planned = wind, l.plume->shift(ctx, plan, b.where());
    }
    l.plume->run(ctx, dt, b.feed(), wind);
    b.age += dt;
    if (b.out >= 0) b.out += dt;
    else if (b.lasts > 0 && b.age >= b.lasts) b.out = 0;
  }

  void advance(Context& ctx, double dt) {
    auto fires = read(ctx);
    const bool tended = ctx.records.count("fire.hearths");
    if (fires.empty() && !tended) {
      live_.clear(), ctx.tables.erase("fire.puffs");
      return;
    }
    tend(ctx, fires);
    for (Blaze& b : fires) burn(ctx, b, std::min(dt, 2.0));
    fires.erase(std::remove_if(fires.begin(), fires.end(), [](const Blaze& b) { return b.out > kClears; }), fires.end());
    std::set<int> ids;
    for (const Blaze& b : fires) ids.insert(b.id);
    std::erase_if(live_, [&](const auto& l) { return !ids.count(l.first); });
    puffs(ctx);
    write(ctx, fires);
  }

  // The air that shows, in cubes of two cells a side.
  void puffs(Context& ctx) const {
    Table& t = ctx.tables["fire.puffs"];
    t.comps = 7, t.data.clear();
    for (const auto& [id, l] : live_) {
      const Plume& plume = *l.plume;
      const auto& plan = plume.plan();
      const float* a = plume.state();
      for (int z = 0; z + 1 < plan.n[2]; z += 2)
        for (int y = 0; y + 1 < plan.n[1]; y += 2)
          for (int x = 0; x + 1 < plan.n[0]; x += 2) {
            double smoke = 0, flame = 0, warm = 0;
            for (int e = 0; e < 8; ++e) {
              const float* c = a + (size_t((z + (e >> 2)) * plan.n[1] + y + (e >> 1 & 1)) * plan.n[0] + size_t(x + (e & 1))) * 8;
              const double heat = std::clamp<double>(c[5], 0, .95);
              smoke += std::max(0.f, c[4]) / 8, flame += std::max(0.f, c[7]) / 8, warm += kAir * heat / (1 - heat) / 8;
            }
            if (smoke < .02 && warm < 40) continue;
            for (double v : {plan.at[0] + (x + 1) * plan.cell, plan.at[1] + (y + 1) * plan.cell, plan.at[2] + (z + 1) * plan.cell, 2 * plan.cell, smoke, flame, warm}) t.data.push_back(float(v));
          }
    }
  }

  Json measure(Context& ctx, const Json& a) {
    auto fires = read(ctx);
    if (fires.empty()) throw Error("nothing burns");
    Blaze* b = nullptr;
    const int id = a.integer("id", fires[0].id);
    for (Blaze& f : fires)
      if (f.id == id) b = &f;
    if (!b) throw Error("no fire with that id");
    const double seconds = share_of(a, "seconds", 5, 0, 120);
    std::vector<std::array<double, 3>> at;
    for (const Json& p : a.get("points").items()) {
      if (p.size() != 3) throw Error("points are [x, y, z]");
      at.push_back({p[0].number(), p[1].number(), p[2].number()});
    }
    std::vector<std::array<double, 5>> sum(at.size(), {0, 0, 0, 0, 0});
    double kw = 0, top = 0;
    const int rounds = std::max(1, int(std::lround(seconds / .05)));
    for (int i = 0; i < rounds; ++i) {
      burn(ctx, *b, seconds / rounds);
      const Plume& plume = *live_[b->id].plume;
      for (size_t k = 0; k < at.size(); ++k) {
        const auto r = plume.read(at[k][0], at[k][1], at[k][2]);
        for (size_t j = 0; j < 3; ++j) sum[k][j] += r.speed[j];
        sum[k][3] += r.rise, sum[k][4] += r.smoke;
      }
      const auto s = plume.summary();
      kw += s.kw, top += s.top;
    }
    write(ctx, fires);
    Json r = Json::object();
    r["id"] = id, r["kw"] = kw / rounds, r["flame_height"] = top / rounds, r["points"] = Json::array();
    for (const auto& s : sum) {
      Json o = Json::object();
      o["flow"] = Json::list(std::vector<double>{s[0] / rounds, s[1] / rounds, s[2] / rounds}), o["rise"] = s[3] / rounds, o["smoke"] = s[4] / rounds;
      r["points"].push(o);
    }
    return r;
  }

  Json state(const Context& ctx) const {
    Json r = Json::object();
    r["fires"] = Json::array();
    for (const Blaze& b : read(ctx)) {
      Json o = b.json();
      if (o.has("points")) o["points"] = b.points.size();
      if (auto it = live_.find(b.id); it != live_.end()) {
        const auto s = it->second.plume->summary();
        const auto& plan = it->second.plume->plan();
        o["burning_kw"] = s.kw, o["flame_height"] = s.top, o["smoke_in_air"] = s.smoke, o["heat_in_air"] = s.heat, o["fastest"] = s.fastest, o["leak"] = s.leak, o["steps"] = s.steps, o["device"] = s.device;
        o["cell"] = plan.cell, o["cells"] = Json::list(std::vector<double>{double(plan.n[0]), double(plan.n[1]), double(plan.n[2])});
        o["box"] = Json::list(std::vector<double>{plan.at[0], plan.at[1], plan.at[2]});
      }
      r["fires"].push(o);
    }
    return r;
  }
};

}  // namespace
}  // namespace tessera::fire

namespace tessera {
using fire::Fire;
TESSERA_ENGINE(Fire, "fire")
}  // namespace tessera
