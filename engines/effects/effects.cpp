// Effects engine: pictures of light, fire and smoke for a game. A burst is a
// flash, a ball of fire that turns to smoke, and sparks; a shot is a model
// that runs along a line it is given, with a jet and a trail of smoke. All of
// it is drawn from the age alone: nothing here pushes, breaks or steers.
//
// Snow that bodies, feet and boughs throw up is told from what they did.
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "powder.hpp"
#include "tessera/craft/craft.hpp"
#include "tessera/kernel.hpp"

namespace tessera {
namespace {

constexpr size_t kMost = 64, kPoints = 200;
constexpr double kPuff = 5;     // s until the smoke of a trail is gone
constexpr double kStart = .35;  // s in which a shot gets up to its speed

double within(const Json& a, const char* key, double fallback, double lo, double hi) {
  const double v = a.num(key, fallback);
  if (!(v >= lo && v <= hi)) throw Error(std::string(key) + " is out of range");
  return v;
}
Json list(V3 v) { return Json::list<double>({v.x, v.y, v.z}); }
V3 vec(const Json& p) {
  if (!p.is_array() || p.size() != 3) throw Error("a point is [x,y,z]");
  for (const Json& v : p.items())
    if (!v.is_number() || !(std::fabs(v.number()) <= 1e6)) throw Error("points must be numbers within 1e6");
  return {p[0].number(), p[1].number(), p[2].number()};
}

// A smooth line through points, by metres along it.
class Line {
 public:
  explicit Line(const std::vector<V3>& p) {
    for (size_t i = 0; i + 1 < p.size(); ++i) {
      const V3 a = i ? p[i - 1] : p[0] * 2 - p[1], b = p[i], c = p[i + 1], d = i + 2 < p.size() ? p[i + 2] : c * 2 - b;
      for (int k = i ? 1 : 0; k <= 24; ++k) {
        const double t = k / 24., u = t * t, w = u * t;
        const V3 at = (b * 2 + (c - a) * t + (a * 2 - b * 5 + c * 4 - d) * u + (b * 3 - a - c * 3 + d) * w) * .5;
        far_.push_back(at_.empty() ? 0 : far_.back() + len(at - at_.back())), at_.push_back(at);
      }
    }
  }
  double length() const { return far_.back(); }
  V3 at(double s) const {
    const size_t i = piece(s);
    const double t = clamp((s - far_[i]) / std::max(1e-9, far_[i + 1] - far_[i]), 0, 1);
    return at_[i] * (1 - t) + at_[i + 1] * t;
  }
  V3 way(double s) const {
    const V3 d = at(std::min(length(), s + .5)) - at(std::max(0., s - .5));
    return d * (1 / std::max(1e-9, len(d)));
  }

 private:
  std::vector<V3> at_;
  std::vector<double> far_;
  size_t piece(double s) const {
    const size_t i = size_t(std::upper_bound(far_.begin(), far_.end(), s) - far_.begin());
    return std::min(i ? i - 1 : 0, far_.size() - 2);
  }
};

struct Effect {
  int id = 0;
  double age = 0;
  V3 at;                        // of the burst
  double size = 0, smoke = 1;   // m, how far the fire reaches; share of the usual smoke
  bool shot = false;
  std::vector<V3> path;
  double speed = 0;
  bool trail = true;
  Design design;
  std::shared_ptr<const Line> line;

  double gone(double t) const { return t <= 0 ? 0 : speed * (t - kStart * (1 - std::exp(-t / kStart))); }  // m after t seconds
  double when(double s) const {  // the other way round
    double t = s / speed + kStart;
    for (int i = 0; i < 8; ++i) t = std::max(1e-6, t - (gone(t) - s) / (speed * std::max(.02, 1 - std::exp(-t / kStart))));
    return t;
  }
  double arrives() const { return shot ? when(line->length()) : 0; }
  double lasts() const { return 3 + 1.2 * std::sqrt(size); }  // of the smoke of a burst
  double ends() const { return std::max(shot && trail ? arrives() + kPuff : arrives(), size > 0 ? arrives() + lasts() : 0); }
};

// Smoke and glow over the place of a cell.
struct Dose {
  float smoke = 0, burns = 0, warm = 0;
};

template <class F>
void box(Scene& scene, const std::string& name, V3 lo, V3 hi, double cell, double risen, F&& fill) {
  Volume v;
  v.name = name, v.cell = float(cell), v.albedo = .62f, v.risen = float(risen);
  const double at[3] = {lo.x, lo.y, lo.z}, to[3] = {hi.x, hi.y, hi.z};
  for (int i = 0; i < 3; ++i) v.at[i] = float(at[i]), v.n[i] = std::clamp(int(std::ceil((to[i] - at[i]) / cell)), 2, 72);
  v.cells.reserve(size_t(v.n[0]) * size_t(v.n[1]) * size_t(v.n[2]) * 3);
  for (int z = 0; z < v.n[2]; ++z)
    for (int y = 0; y < v.n[1]; ++y)
      for (int x = 0; x < v.n[0]; ++x) {
        const Dose d = fill(V3{at[0] + (x + .5) * cell, at[1] + (y + .5) * cell, at[2] + (z + .5) * cell});
        v.cells.insert(v.cells.end(), {d.smoke, d.burns, d.warm});
      }
  scene.volumes.push_back(std::move(v));
}

double rough(V3 p) { return noise3(p) * .6 + noise3(p * 2.1 + V3{7, 3, 1}) * .28 + noise3(p * 4.3 + V3{2, 9, 5}) * .12; }

// How a burst looks `t` seconds after it began.
struct Ball {
  V3 mid;
  double r, fire, smoke;  // m; 1 at the start .. 0; share of the smoke still there
  Ball(const Effect& e, V3 at, double t) {
    const double slow = std::sqrt(e.size);
    r = e.size * (.25 + .75 * (1 - std::exp(-t / (.07 * slow)))) * (1 + .16 * t / slow);
    fire = std::exp(-std::pow(t / (.24 * slow), 1.3));
    smoke = e.smoke * eased(t / (.12 * slow)) * (1 - eased((t - .3 * e.lasts()) / (.7 * e.lasts())));
    mid = at + V3{0, e.size * (.25 + .55 * (1 - std::exp(-t / (1.3 * slow)))) + .25 * t, 0};
  }
};

void burst(const Context& ctx, const Effect& e, V3 at, double t, double dark, Scene& scene) {
  if (t >= e.lasts()) return;
  const Ball b(e, at, t);
  const double wide = b.r * 1.45, low = std::max(b.mid.y - wide, ctx.height(at.x, at.z) - e.size);
  const double neck = eased(t / (.8 * std::sqrt(e.size)));
  const V3 seed{e.id * 3.7, e.id * 1.3 - .35 * t / std::sqrt(e.size), e.id * 2.9};
  box(scene, "effects.burst." + std::to_string(e.id), {b.mid.x - wide, low, b.mid.z - wide}, {b.mid.x + wide, b.mid.y + wide, b.mid.z + wide}, 2 * wide / 44, 2 * t, [&](V3 p) {
    Dose d;
    if (p.y < ctx.height(p.x, p.z)) return d;
    V3 q = (p - b.mid) * (1 / b.r);
    const double foot = 1 + .7 * neck * clamp(-q.y, 0, 1);  // it draws in below as it rises
    q.x *= foot, q.z *= foot;
    const double lumps = rough(q * 2.2 + seed), edge = .62 + .75 * lumps - len(q);  // cauliflower rather than ball
    if (edge <= 0) return d;
    const double deep = eased(edge / .22), hot = b.fire * eased((lumps - .62 + .75 * b.fire) / .3);
    d.smoke = float(deep * b.smoke * 5.5 / b.r), d.burns = float((420 + 2600 * std::exp(-t / .06)) * hot * deep / e.size), d.warm = float(250 + 750 * hot);
    return d;
  });
  const double flash = std::exp(-t / .05), glow = flash + .5 * b.fire;
  if (glow < .01) return;
  Lamp l;
  const V3 from = b.mid;
  l.at[0] = float(from.x), l.at[1] = float(from.y), l.at[2] = float(from.z);
  l.color[0] = 1, l.color[1] = float(.5 + .35 * flash), l.color[2] = float(.18 + .55 * flash);
  l.half_w = l.half_h = 0;
  l.cast = float(e.size * e.size * glow * (.35 + 5 * dark)), l.reach = float(std::min(200., 9 * e.size));
  scene.shine(l);
}

// Bright streaks thrown out and pulled down again.
void sparks(const Context& ctx, const Effect& e, V3 at, double t, MeshBuilder& out) {
  const double lives = .5 + .25 * std::sqrt(e.size);
  if (t > lives) return;
  Rng rng(uint32_t(e.id) * 7919u + 13u);
  for (int i = 0; i < 46; ++i) {
    const double turn = 2 * M_PI * rng(), up = rng() * 1.2 - .1, fast = e.size * (2.2 + 3.2 * rng()), life = lives * (.45 + .55 * rng()), wide = .005 * e.size * (.6 + rng());
    const V3 v = V3{std::cos(turn) * std::cos(up), std::sin(up), std::sin(turn) * std::cos(up)} * fast;
    if (t >= life) continue;
    auto where = [&](double s) { return at + v * ((1 - std::exp(-1.6 * s)) / 1.6) + V3{0, e.size * .15 - 4.9 * s * s, 0}; };
    const V3 head = where(t), tail = where(std::max(0., t - .07)), along = head - tail;
    if (head.y < ctx.height(head.x, head.z) || len(along) < 1e-6) continue;
    const double left = 1 - t / life, c[3] = {1.2 + 3.5 * left, .35 + 2.2 * left, .06 + .7 * left * left};
    V3 side = cross(along, std::fabs(along.y) > .9 * len(along) ? V3{1, 0, 0} : V3{0, 1, 0});
    side = side * (wide / len(side));
    const V3 other = cross(side, along) * (1 / len(along));
    for (V3 s : {side, other}) {
      const uint32_t n = uint32_t(out.m.positions.size() / 3);
      for (V3 p : {tail, head + s, head - s}) out.vertex(p.x, p.y, p.z, c);
      out.m.indices.insert(out.m.indices.end(), {n, n + 1, n + 2});
    }
  }
}

double puff_wide(double age) { return .22 + .75 * (1 - std::exp(-age / 1.1)) + .12 * age; }
double puff_left(double age) { return eased(age / .06) * (1 - eased(age / kPuff)); }

void trail(const Effect& e, Scene& scene) {
  const double back = e.age < e.arrives() ? 1.2 - craft::cached(e.design)->lo.z : 0;  // behind the jet
  const double head = std::min(e.gone(e.age), e.line->length()) - back, tail = e.age > kPuff ? e.gone(e.age - kPuff) : 0;
  if (head - tail < .5) return;
  // Short boxes near the head, where the smoke is thin and needs fine cells.
  int k = 0;
  for (double s = head; s > tail && k < 90; ++k) {
    const double age = std::max(0., e.age - e.when(s)), wide = puff_wide(age), cell = std::max(.16, wide / 2.6), from = std::max(tail, s - std::max(26 * cell, (head - tail) / 80));
    const double older = std::max(0., e.age - e.when(std::max(from, 1e-3))), reach = puff_wide(older) * 1.5;
    struct Bead {
      V3 at;
      double r, left;
    };
    std::vector<Bead> beads;
    Bounds b;
    for (double u = s; ; u -= .5 * wide) {
      u = std::max(u, from);
      const double a = std::max(0., e.age - e.when(std::max(u, 1e-3)));
      beads.push_back({e.line->at(u) + V3{0, .12 * a, 0}, puff_wide(a), puff_left(a)});
      b.add(beads.back().at - V3{reach, reach, reach}), b.add(beads.back().at + V3{reach, reach, reach});
      if (u <= from) break;
    }
    // One box fades out over the end of the next, so that the smoke adds up to one trail.
    const V3 p1 = e.line->at(s), n1 = e.line->way(s), p0 = e.line->at(from), n0 = e.line->way(from);
    const double left = std::max(beads.front().left, beads.back().left);
    const double grain = std::max(cell, std::max({b.hi.x - b.lo.x, b.hi.y - b.lo.y, b.hi.z - b.lo.z}) / 72);
    if (left > .01)
      box(scene, "effects.trail." + std::to_string(e.id) + "." + std::to_string(k), b.lo, b.hi, grain, 0, [&](V3 p) {
        Dose d;
        double share = 1;
        if (s < head) share *= clamp(.5 - dot(p - p1, n1) / (2 * grain), 0, 1);
        if (from > tail) share *= clamp(.5 + dot(p - p0, n0) / (2 * grain), 0, 1);
        if (share <= 0) return d;
        double most = 0;
        for (const Bead& at : beads) {
          const double far = len(p - at.at) / at.r;
          if (far < 1.5) most = std::max(most, at.left / at.r * eased((1.15 - far + .7 * (rough(p * (.9 / at.r) + V3{double(e.id), 0, 0}) - .5)) / .7));
        }
        d.smoke = float(1.5 * most * share);
        return d;
      });
    s = from;
  }
}

class Effects : public Engine {
 public:
  std::string name() const override { return "effects"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "effects";
    d["version"] = kVersion;
    d["summary"] = "Light, fire and smoke to look at: bursts with a flash, a ball of fire, smoke and sparks; shots that run along a given line with a jet and a trail; snow thrown up by what lands in it, ploughs through it or falls off trees. Pictures only: what they do to others is the game's to say.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "terrain.drifts", "hydro.depth", "settlement.edge", "stone.face", "weather.state", "weather.snow", "physics.poses", "physics.bodies", "physics.contacts", "people.steps", "flora.shed"});
    declare(d, R"J({
      "effects.active":{"kind":"list","for":"host","holds":{"id":"from the op that began it","kind":"burst | shot","age":"s","position":"[x,y,z] m, of the burst or of the model","arrived":"a shot is at the end of its line; always so for a burst","seconds":"at which it is over"},
        "when":"each tick and after every op"},
      "effects.puffs":{"kind":"table","for":"host","holds":["x, m","y, m","z, m","radius, m","smoke 0..1","glow of fire 0..1"],"when":"with effects.active; for hosts that draw smoke on their own"},
      "effects.snow":{"kind":"object","for":"host","holds":{"flying":"grains and clods about","dust":"fine snow in the air, m3 of the thickest"},"when":"each tick while snow is in the air"}})J");
    d["presents"] = true;
    Json& o = d["ops"];
    o["burst"] = op_spec("A flash, a ball of fire that turns to smoke, and sparks.", Json::parse(R"J({"x":"m","z":"m","y":"m, default on the ground","size":"m, how far the fire reaches, .3..60, default 6","smoke":"share of the usual, 0..2, default 1"})J"));
    o["shot"] = op_spec("Run a model along a smooth line through points; at the end it is gone, with a burst if asked for. The game chooses the line.", Json::parse(R"J({
      "path":"[[x,y,z],...], 2..200 points","speed":"m/s, 1..1000, default 120","craft":"as in render.crafts, default missile","trail":"smoke behind it, default true","burst":"size of the burst at the end, m, default 6; 0 for none","smoke":"of the burst, 0..2, default 1"})J"));
    o["snow"] = op_spec("Throw snow up as if something landed in it: a crown of tongues, clods and a cloud of dust that sinks and rolls. Once this engine is in use, as after effects.reset, bodies, feet and boughs do so by themselves where snow lies.", Json::parse(R"J({"x":"m","z":"m","y":"m, default on the ground","size":"m, radius of what lands, .05..2, default .3","power":"how hard, .1..2, default 1","amount":"share of the usual snow, 0..1, default 1"})J"));
    o["remove"] = op_spec("End an effect at once.", Json::parse(R"({"id":"number"})"));
    o["reset"] = op_spec("End all effects.", Json::object());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    Json r = Json::object();
    if (op == "burst" || op == "shot") {
      if (all_.size() >= kMost) throw Error("at most " + std::to_string(kMost) + " effects at a time");
      Effect e;
      e.smoke = within(a, "smoke", 1, 0, 2);
      if (op == "burst") {
        e.at = {within(a, "x", (ctx.n - 1) / 2., -1e6, 1e6), 0, within(a, "z", (ctx.n - 1) / 2., -1e6, 1e6)};
        e.at.y = within(a, "y", ctx.height(e.at.x, e.at.z), -1e6, 1e6), e.size = within(a, "size", 6, .3, 60);
      } else {
        const Json& path = a.get("path");
        if (!path.is_array() || path.size() < 2 || path.size() > kPoints) throw Error("path must be a list of 2.." + std::to_string(kPoints) + " points");
        for (const Json& p : path.items()) e.path.push_back(vec(p));
        for (size_t i = 1; i < e.path.size(); ++i)
          if (len(e.path[i] - e.path[i - 1]) < .01) throw Error("points of the path must lie apart");
        e.shot = true, e.speed = within(a, "speed", 120, 1, 1000), e.trail = a.flag("trail", true), e.size = within(a, "burst", 6, 0, 60);
        if (e.size > 0 && e.size < .3) throw Error("burst is out of range");
        e.design = a.has("craft") ? craft::read(a.get("craft")) : craft::preset("missile");
        finish(e);
      }
      e.id = next_++;
      all_.push_back(e);
      r["id"] = e.id, r["arrives"] = e.arrives(), r["seconds"] = e.ends();
    } else if (op == "snow") {
      V3 at{within(a, "x", (ctx.n - 1) / 2., -1e6, 1e6), 0, within(a, "z", (ctx.n - 1) / 2., -1e6, 1e6)};
      at.y = within(a, "y", ctx.height(at.x, at.z), -1e6, 1e6);
      const double size = within(a, "size", .3, .05, 2), power = within(a, "power", 1, .1, 2), amount = within(a, "amount", 1, 0, 1);
      powder_.splash(at, size, power, amount);
      r["flying"] = powder_.flying();
    } else if (op == "remove") {
      const int id = a.integer("id", 0);
      if (!std::erase_if(all_, [&](const Effect& e) { return e.id == id; })) throw Error("no effect " + std::to_string(id));
      r["count"] = all_.size();
    } else if (op == "reset") all_.clear(), powder_.clear(), next_ = 1, r["count"] = 0;
    else throw Error("effects has no op '" + op + "'");
    publish(ctx), tell(ctx);
    return r;
  }

  bool tick(Context& ctx, double dt) override {
    powder_.tick(ctx, dt);
    tell(ctx);
    if (all_.empty()) return false;
    for (Effect& e : all_) e.age += dt;
    std::erase_if(all_, [](const Effect& e) { return e.age >= e.ends(); });
    publish(ctx);
    return false;
  }

  void present(Context& ctx, Scene& scene) override {
    powder_.present(ctx, scene);
    if (all_.empty()) return;
    const double dark = darkness(ctx);
    MeshBuilder streaks;
    for (const Effect& e : all_) {
      const double t = e.age - e.arrives();
      if (t >= 0 && e.size > 0) burst(ctx, e, end_of(e), t, dark, scene), sparks(ctx, e, end_of(e), t, streaks);
      if (!e.shot) continue;
      if (e.trail) trail(e, scene);
      if (t < 0) model(e, dark, scene);
    }
    if (streaks.m.indices.empty()) return;
    Mesh m = streaks.done("effects.sparks");
    m.glows = m.double_sided = true, m.casts_shadow = false;
    scene.add(std::move(m));
  }

  Json save(const Context&) const override {
    Json s = Json::object(), all = Json::array();
    for (const Effect& e : all_) {
      Json o = Json::object();
      o["id"] = e.id, o["age"] = e.age, o["at"] = list(e.at), o["size"] = e.size, o["smoke"] = e.smoke;
      if (e.shot) {
        o["path"] = Json::array(), o["speed"] = e.speed, o["trail"] = e.trail, o["craft"] = e.design.describe();
        for (V3 p : e.path) o["path"].push(list(p));
      }
      all.push(o);
    }
    s["all"] = all, s["next"] = next_, s["snow"] = powder_.save();
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    all_.clear();
    for (const Json& o : s.get("all").items()) {
      Effect e;
      e.id = o.integer("id", 0), e.age = o.num("age", 0), e.at = vec(o.get("at")), e.size = o.num("size", 6), e.smoke = o.num("smoke", 1);
      if ((e.shot = o.has("path"))) {
        for (const Json& p : o.get("path").items()) e.path.push_back(vec(p));
        e.speed = o.num("speed", 120), e.trail = o.flag("trail", true), e.design = craft::read(o.get("craft"));
        finish(e);
      }
      all_.push_back(e);
    }
    next_ = s.integer("next", 1), powder_.load(s.get("snow"));
    publish(ctx), tell(ctx);
  }

 private:
  std::vector<Effect> all_;
  int next_ = 1;
  effects::Powder powder_;

  void tell(Context& ctx) const {
    if (!powder_.busy()) {
      ctx.records.erase("effects.snow");
      return;
    }
    Json o = Json::object();
    o["flying"] = powder_.flying(), o["dust"] = powder_.dust().total();
    ctx.records["effects.snow"] = o;
  }

  static void finish(Effect& e) { e.line = std::make_shared<Line>(e.path); }
  static V3 end_of(const Effect& e) { return e.shot ? e.path.back() : e.at; }

  static void model(const Effect& e, double dark, Scene& scene) {
    const auto made = craft::cached(e.design);
    const std::string name = "effects." + e.design.type;
    if (!scene.instances.count(name)) {
      Mesh m = made->mesh;
      m.name = name;
      scene.add(std::move(m));
    }
    const double s = e.gone(e.age);
    const V3 p = e.line->at(s), w = e.line->way(s);
    Instance in;
    in.x = float(p.x), in.y = float(p.y), in.z = float(p.z), in.yaw = float(std::atan2(w.x, w.z)), in.pitch = float(std::asin(clamp(w.y, -1, 1)));
    scene.instances[name].push_back(in);
    const Rotation q = turned(in.yaw, in.pitch, 0);
    int k = 0;
    for (const craft::Mount& m : made->mounts) {
      if (m.name != "nozzle") continue;
      const V3 from = p + q.rotate(m.at), way = q.rotate(m.way);
      const double r = m.radius * 1.1, far = 15 * r * (.9 + .2 * noise3({e.age * 23, double(e.id), 0}));
      Bounds b;
      b.add(from - V3{r, r, r} * 1.5), b.add(from + V3{r, r, r} * 1.5), b.add(from + way * far - V3{r, r, r} * 1.5), b.add(from + way * far + V3{r, r, r} * 1.5);
      box(scene, "effects.jet." + std::to_string(e.id) + "." + std::to_string(k++), b.lo, b.hi, std::max(r / 3, far / 60), 0, [&](V3 c) {
        const double along = dot(c - from, way), t = along / far, out = len(c - from - way * along) / (r * (1 - .75 * t));
        Dose d;
        if (t < 0 || t > 1 || out > 1.2) return d;
        const double hot = eased((1.2 - out) / .6) * (1 - t);
        d.burns = float(1100 * hot / r), d.warm = float(50 + 650 * hot);
        return d;
      });
      Lamp l;
      const V3 at = from + way * (2 * r);
      l.at[0] = float(at.x), l.at[1] = float(at.y), l.at[2] = float(at.z);
      l.color[0] = 1, l.color[1] = .6f, l.color[2] = .3f, l.half_w = l.half_h = 0;
      l.cast = float(1 + 5 * dark), l.reach = 14;
      scene.shine(l);
    }
  }

  void publish(Context& ctx) const {
    Json out = Json::array();
    Table table;
    table.comps = 6;
    auto puff = [&](V3 p, double r, double smoke, double glow) { table.data.insert(table.data.end(), {float(p.x), float(p.y), float(p.z), float(r), float(clamp(smoke, 0, 1)), float(clamp(glow, 0, 1))}); };
    for (const Effect& e : all_) {
      const double t = e.age - e.arrives();
      Json o = Json::object();
      o["id"] = e.id, o["kind"] = e.shot ? "shot" : "burst", o["age"] = e.age, o["arrived"] = t >= 0, o["seconds"] = e.ends();
      o["position"] = list(e.shot ? e.line->at(e.gone(e.age)) : e.at);
      out.push(o);
      if (t >= 0 && e.size > 0 && t < e.lasts()) {
        const Ball b(e, end_of(e), t);
        puff(b.mid, b.r, b.smoke, b.fire);
      }
      if (!e.shot || !e.trail) continue;
      const double head = std::min(e.gone(e.age), e.line->length()), tail = e.age > kPuff ? e.gone(e.age - kPuff) : 0, apart = std::max(1., (head - tail) / 200);
      for (double s = head; s > tail; s -= apart) {
        const double a = std::max(0., e.age - e.when(s));
        puff(e.line->at(s) + V3{0, .12 * a, 0}, puff_wide(a), puff_left(a), 0);
      }
    }
    ctx.records["effects.active"] = out;
    if (table.data.empty()) ctx.tables.erase("effects.puffs");
    else ctx.tables["effects.puffs"] = std::move(table);
  }
};

}  // namespace
TESSERA_ENGINE(Effects, "effects")
}  // namespace tessera
