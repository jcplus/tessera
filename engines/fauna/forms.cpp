// Living forms: a body that goes through its motion where it is put, or on a
// physics body that carries it. A larva stirs in bouts and rests between them.
#include <algorithm>
#include <cmath>
#include <map>

#include "fauna.hpp"
#include "tessera/body/drape.hpp"
#include "tessera/kernel.hpp"

namespace tessera::fauna {
namespace {

V3 triple(const Json& j, const char* what) {
  if (!j.is_array() || j.size() != 3) throw Error(std::string(what) + " must be [x,y,z]");
  double v[3];
  for (size_t i = 0; i < 3; ++i) {
    if (!j[i].is_number() || !(std::fabs(j[i].number()) <= 1e6)) throw Error(std::string(what) + " must be [x,y,z]");
    v[i] = j[i].number();
  }
  return {v[0], v[1], v[2]};
}
Json list_of(V3 v) { return Json::list<double>({v.x, v.y, v.z}); }

// Ahead at right angles to up; any way when none is given or they are in line.
void square(V3& nose, V3& top) {
  top = unit(top);
  V3 n = nose - top * dot(nose, top);
  if (len(n) < 1e-6) n = cross(std::fabs(top.x) < .9 ? V3{1, 0, 0} : V3{0, 0, 1}, top);
  nose = unit(n);
}

V3 turned(const Json& q, V3 v) {
  const V3 u{q[0].number(), q[1].number(), q[2].number()}, t = cross(u, v) * 2;
  return v + t * q[3].number() + cross(u, t);
}

const Json* carrier(const Context& ctx, int id) {
  const auto it = ctx.records.find("physics.bodies");
  if (it == ctx.records.end()) return nullptr;
  for (const Json& b : it->second.items())
    if (b.integer("id", 0) == id) return &b;
  return nullptr;
}

double seconds_of(const Design& d, const std::string& clip) {
  const auto mesh = body::cached(d, 2);
  const int c = mesh->skin->clip(clip);
  return c < 0 ? 0 : double(mesh->skin->clips[size_t(c)].duration);
}

// Metres that its size is told by.
double size_of(const Design& d) { return d.type == "medusa" ? d.get("width") : d.type == "larva" || d.type == "cetacean" || d.type == "roe" || d.type == "hexapod" ? d.get("length") : 1.7; }
// Seconds from one breath of the machinery in it to the next.
double breath_of(const Design& d) { return 1.6 * std::sqrt(std::max(4., size_of(d))); }

}  // namespace

bool Forms::follow(const Context& ctx, Form& f) const {
  if (!f.of) return true;
  const Json* b = carrier(ctx, f.of);
  if (!b) return false;
  const Json &p = b->get("position"), &q = b->get("rotation");
  f.at = {p[0].number(), p[1].number(), p[2].number()};
  f.nose = turned(q, f.ahead), f.top = turned(q, f.up);
  return true;
}

Json Forms::set(Context& ctx, const Json& a) {
  auto it = forms_.end();
  if (a.has("id")) {
    it = std::find_if(forms_.begin(), forms_.end(), [&](const Form& f) { return f.id == a.integer("id", 0); });
    if (it == forms_.end()) throw Error("no form " + std::to_string(a.integer("id", 0)));
  }
  Json r = Json::object();
  if (a.flag("remove", false)) {
    const size_t had = forms_.size();
    if (it != forms_.end()) forms_.erase(it);
    else forms_.clear();
    r["removed"] = int(had - forms_.size());
    return r;
  }
  Form f;
  if (it != forms_.end()) f = *it;
  else {
    if (forms_.size() >= 500) throw Error("500 forms at most");
    f.design = body::preset("grub");
  }
  if (a.has("body")) f.design = body::read(a.get("body")), f.clip.clear();
  if (a.has("clip")) f.clip = a.text("clip", "");
  if (f.clip.empty()) f.clip = f.design.type == "larva" ? "writhe" : f.design.type == "medusa" ? "stroke" : f.design.type == "cetacean" ? "swim" : "idle";
  if (!(seconds_of(f.design, f.clip) > 0)) throw Error("a " + f.design.type + " has no clip '" + f.clip + "'");
  if (a.has("hold")) {
    const std::string h = a.text("hold", "");
    if (h != "middle" && h != "head" && h != "tail") throw Error("hold must be middle, head or tail");
    f.hold = h == "head" ? 1 : h == "tail" ? -1 : 0;
  }
  if (f.hold && f.design.type != "larva") throw Error("only a larva is held by an end");
  f.vigor = a.num("vigor", f.vigor);
  if (!(f.vigor >= 0 && f.vigor <= 1)) throw Error("vigor must be 0..1");
  f.pace = a.num("pace", f.pace);
  if (!(f.pace >= .02 && f.pace <= 10)) throw Error("pace must be 0.02..10");
  if (a.has("phase")) {
    f.phase = a.num("phase", 0);
    if (!(f.phase >= 0 && f.phase <= 1)) throw Error("phase must be 0..1");
  }
  if (a.has("slime")) f.slime = a.num("slime", 0);
  if (!(f.slime >= 0 && f.slime <= 1)) throw Error("slime must be 0..1");
  if (f.slime > 0 && f.design.type != "larva") throw Error("only a larva is slimy");
  if (f.slime > 0 && !f.coat) f.coat = std::make_shared<body::Slime>();
  if (a.has("firm")) f.firm = a.num("firm", 0);
  if (!(f.firm >= 0 && f.firm <= 1e9)) throw Error("firm must be 0..1e9 Pa");
  if (f.firm > 0 && f.design.type != "larva") throw Error("only a larva gives under its weight");
  if (a.has("rest")) {
    const std::string h = a.text("rest", "");
    f.rest = h == "" ? 0 : h == "floor" ? 1 : h == "ends" ? 2 : h == "hangs" ? 3 : -1;
    if (f.rest < 0) throw Error("rest must be floor, ends or hangs");
  }
  if (a.has("floor")) f.floor = a.num("floor", -1);
  if (!(f.floor >= -1 && f.floor <= 1e4)) throw Error("floor must be 0..10000 m");
  if (a.has("film")) {
    const Json& j = a.get("film");
    const auto& cells = j.get("deep").items();
    auto film = std::make_shared<body::Film>();
    film->round = j.integer("round", 24), film->along = j.integer("along", 24), film->full = j.num("full", 1);
    if (film->round < 3 || film->along < 2 || film->round > 256 || film->along > 256 || cells.size() != size_t(film->round) * size_t(film->along) || !(film->full > 0)) throw Error("film needs round times along numbers in deep, and full above 0");
    for (const Json& c : cells) film->deep.push_back(float(c.number()));
    f.film = film;
  }
  if (a.has("strain")) f.strain = triple(a.get("strain"), "strain");
  if (a.has("down")) f.down = triple(a.get("down"), "down");
  if (a.has("roam")) f.roam = a.num("roam", 0);
  if (a.has("range")) f.range = a.num("range", 3);
  if (!(f.roam >= 0 && f.roam <= 1)) throw Error("roam must be 0..1");
  if (!(f.range > 0 && f.range <= 1000)) throw Error("range must be up to 1000 m");
  if (f.roam > 0 && (f.design.type != "larva" || f.hold)) throw Error("only a larva that nothing holds gets about");
  if (a.has("up")) f.up = triple(a.get("up"), "up");
  if (a.has("ahead")) f.ahead = triple(a.get("ahead"), "ahead");
  if (len(f.up) < 1e-6 || len(f.ahead) < 1e-6) throw Error("up and ahead must have a length");
  square(f.ahead, f.up);
  if (a.has("of")) {
    f.of = a.integer("of", 0);
    if (!carrier(ctx, f.of)) throw Error("no body " + std::to_string(f.of));
  } else if (a.has("position")) f.of = 0, f.at = triple(a.get("position"), "position");
  else if (it == forms_.end() && !a.has("way")) throw Error("a form needs a position, a way, or the body that carries it as `of`");
  if (a.has("way")) {
    f.way.clear();
    for (const Json& p : a.get("way").items()) f.way.push_back(triple(p, "way"));
    if (f.way.size() > 200 || (!f.way.empty() && f.way.size() < 3)) throw Error("way takes 3..200 places, or none to stay");
    for (size_t i = 0; i < f.way.size(); ++i)
      if (len(f.way[i] - f.way[(i + 1) % f.way.size()]) < 1e-3) throw Error("two places of a way are the same");
    f.along = 0;
  }
  if (a.has("speed")) f.speed = a.num("speed", 0);
  if (!(f.speed >= 0 && f.speed <= 100)) throw Error("speed must be 0..100 m/s");
  if (a.has("along")) f.along = a.num("along", 0) * double(f.way.size());
  if (!(f.along >= 0 && f.along <= double(f.way.size()))) throw Error("along must be 0..1");
  if (!f.way.empty() && f.of) throw Error("what a body carries goes no way of its own");
  if (f.roam > 0 && !f.of) throw Error("one that gets about needs a body that carries it");
  if (!f.of) f.nose = f.ahead, f.top = f.up, swim(f, 0);
  else follow(ctx, f);
  if (a.has("roam")) f.home = f.at, f.wait = 0;
  if (it != forms_.end()) *it = f;
  else {
    f.id = next_++, f.dice = uint32_t(f.id) * 7919u + 11u;
    if (!a.has("phase")) f.phase = std::fmod(f.id * .618034, 1);
    forms_.push_back(f);
  }
  r["id"] = f.id, r["seconds"] = seconds_of(f.design, f.clip) / f.pace;
  return r;
}

namespace {
// A smooth closed line through places; whole numbers are the places.
V3 on_way(const std::vector<V3>& w, double u, int order) {
  const size_t n = w.size(), i = size_t(std::floor(u)) % n;
  const double t = u - std::floor(u);
  const V3 a = w[(i + n - 1) % n], b = w[i], c = w[(i + 1) % n], d = w[(i + 2) % n];
  const V3 k1 = (c - a) * .5, k2 = a - b * 2.5 + c * 2 - d * .5, k3 = (b - c) * 1.5 + (d - a) * .5;
  return order == 0 ? b + (k1 + (k2 + k3 * t) * t) * t : order == 1 ? k1 + (k2 * 2 + k3 * (3 * t)) * t : k2 * 2 + k3 * (6 * t);
}
}  // namespace

// Goes on along its way at its speed, its nose where it is going, its back
// leant into the turn.
void Forms::swim(Form& f, double dt) {
  if (f.way.empty()) return;
  const size_t n = f.way.size();
  f.along = std::fmod(f.along + f.speed * dt / std::max(1e-6, len(on_way(f.way, f.along, 1))), double(n));
  const V3 go = on_way(f.way, f.along, 1), bend = on_way(f.way, f.along, 2);
  f.at = on_way(f.way, f.along, 0), f.nose = unit(go);
  // A long body bends less than its way: it looks along the chord under it.
  const double part = size_of(f.design) * .3 / std::max(1e-6, len(go));
  f.nose = unit(on_way(f.way, std::fmod(f.along + part, double(n)), 0) - on_way(f.way, std::fmod(f.along - part + double(n), double(n)), 0));
  const V3 left = unit(cross({0, 1, 0}, f.nose));
  const double turn = dot(bend, left) / std::max(1e-6, dot(go, go));  // 1/m, above 0 to its left
  f.top = unit(cross(f.nose, left) + left * clamp(turn * size_of(f.design) * .35, -.45, .45));
  f.ahead = f.nose, f.up = f.top;
}

Json Forms::provoke(const Context& ctx, const Json& a) {
  Json r = Json::object();
  if (a.flag("remove", false)) {
    foe_ = 0;
    for (Form& f : forms_) f.roused = false, f.mood = 0, f.strain = {};
    r["roused"] = 0;
    return r;
  }
  const int at = a.integer("at", 0);
  if (!carrier(ctx, at)) throw Error("no body " + std::to_string(at));
  const double near = a.num("reach", 1), rest = a.num("rest", 7);
  if (!(near > 0 && near <= 20)) throw Error("reach must be above 0, 20 at most");
  if (!(rest >= .5 && rest <= 1000)) throw Error("rest must be 0.5..1000 s");
  std::vector<int> ids;
  for (const Json& i : a.get("ids").items()) {
    const int id = int(i.number());
    const auto it = std::find_if(forms_.begin(), forms_.end(), [&](const Form& f) { return f.id == id; });
    if (it == forms_.end()) throw Error("no form " + std::to_string(id));
    if (it->design.type != "larva") throw Error("only a larva spits");
    ids.push_back(id);
  }
  foe_ = at, near_ = near, rest_ = rest;
  int count = 0;
  for (Form& f : forms_) f.roused = f.design.type == "larva" && (ids.empty() || std::count(ids.begin(), ids.end(), f.id)), count += f.roused;
  r["roused"] = count;
  return r;
}

// Where one end of it is now.
V3 Forms::mouth(const Context& ctx, const Form& f, int end) const {
  const Skin& skin = *body::cached(f.design, 2)->skin;
  const int clip = skin.clip(f.clip);
  const Pose pose = pose_of(skin, clip, f.phase * skin.clips[size_t(clip)].duration);
  const double half = f.design.get("length") / 2;
  const auto tip = [&](int e) { return body::carried(skin, pose, body::joint_of(skin, e > 0 ? "fore4" : "hind4"), V3{0, 0, e * half}); };
  V3 p = tip(end);
  if (f.hold) p = p + V3{0, 0, f.hold * half} - tip(f.hold);
  V3 at = f.at + cross(f.top, f.nose) * p.x + f.top * p.y + f.nose * p.z;
  // What lies on the ground lifts it clear of that.
  if (at.x >= 0 && at.z >= 0 && at.x <= ctx.n - 1 && at.z <= ctx.n - 1) {
    const double clear = ctx.height(at.x, at.z) + f.design.get("length") * f.design.get("girth") * .4;
    if (at.y < clear && clear - at.y < 2 * half) at.y = clear;
  }
  return at;
}

// Someone is near: it draws itself together and lets go a few times, then its
// mouth opens and all goes out at once, at whoever it is; a great one that is
// above them lets it down on them.
void Forms::rouse(const Context& ctx, Form& f, double dt) {
  const double L = f.design.get("length"), thick = L * f.design.get("girth") / 2, works = clamp(.75 + .5 * std::sqrt(L), 1.2, 3.4), lasts = clamp(.16 * std::sqrt(L), .2, 1.1);
  const bool great = L > 8;
  const auto eases = [&](double& v, double to, double fast) { v += (to - v) * (1 - std::exp(-fast * dt)); };
  f.felt += dt;
  if (f.mood == 0 || f.mood == 3) {
    eases(f.strain.x, 0, 4), eases(f.strain.y, 0, 3), eases(f.strain.z, 0, 3);
    if (f.mood == 3 && f.felt < rest_ * (great ? 2.5 : 1) * (.8 + .4 * std::fmod(f.id * .618, 1))) return;
    f.mood = 0;
    const Json* b = foe_ ? carrier(ctx, foe_) : nullptr;
    if (!b) return;
    const Json& at = b->get("position");
    const V3 p{at[0].number(), at[1].number(), at[2].number()}, along = f.nose * (L / 2);
    const V3 o = p - f.at, off = o - along * clamp(dot(o, along) / dot(along, along), -1, 1);
    const double level = std::hypot(off.x, off.z) - thick;
    if (great ? level > near_ * (2.5 + .16 * L) || p.y > f.at.y + thick || f.at.y - p.y > 40 + L / 2 : level > near_ * (2.2 + .5 * L) || std::fabs(off.y) > 3) return;
    // The great ones take turns: what one lets down does for all of them.
    if (great && std::any_of(forms_.begin(), forms_.end(), [](const Form& o) { return (o.mood == 1 || o.mood == 2) && o.design.get("length") > 8; })) return;
    const V3 head = mouth(ctx, f, 1), hind = mouth(ctx, f, -1);
    // Its lower end, or the nearer one where both are as high.
    f.end = std::fabs(head.y - hind.y) > .3 * L ? (head.y < hind.y ? 1 : -1) : len(head - p) < len(hind - p) ? 1 : -1;
    if (f.hold == f.end) f.end = -f.end;
    f.mood = 1, f.felt = 0;
    return;
  }
  double& gape = f.end > 0 ? f.strain.y : f.strain.z;
  if (f.mood == 1) {
    const double u = f.felt / works;
    // Three times, each stronger, then it holds.
    f.strain.x = clamp((.45 + .55 * u) * (.5 - .5 * std::cos(2 * M_PI * 3.5 * u)), 0, 1);
    eases(gape, u > .82 ? 1 : .18 * f.strain.x, u > .82 ? 9 : 6);
    if (u < 1) return;
    const Json* b = carrier(ctx, foe_);
    f.mood = b ? 2 : 3, f.felt = 0;
    if (!b) return;
    const Json &at = b->get("position"), &go = b->get("velocity");
    const V3 from = mouth(ctx, f, f.end), p{at[0].number(), at[1].number(), at[2].number()}, v = go.size() == 3 ? V3{go[0].number(), 0, go[2].number()} : V3{};
    V3 to = p - from;
    if (great) {
      // Down, and to them as far as its throat bends.
      const double high = std::max(1., from.y - p.y), fall = (std::sqrt(9 + 2 * 9.81 * high) - 3) / 9.81;
      V3 level = V3{to.x, 0, to.z} * (1 / std::max(.2, fall));
      if (const double l = len(level), most = 2 + .06 * L; l > most) level = level * (most / l);
      f.aim = level + V3{0, -3, 0};
    } else {
      const double t = clamp(std::hypot(to.x, to.z) / 6.5, .42, 1.1);
      to = to + v * (t * .7);
      f.aim = to * (1 / t) + V3{0, 9.81 * t / 2, 0};
    }
    return;
  }
  // It goes out while the body lets go; what comes last has less behind it.
  f.strain.x = clamp(1 - f.felt / (lasts * .7), 0, 1), gape = 1;
  const double part = std::min(dt, lasts - (f.felt - dt)) / lasts, volume = std::min(8., .0035 * std::pow(L / 1.2, 2.35));
  if (part > 0) spits_.push_back({f.of, f.id, mouth(ctx, f, f.end), f.aim * (1 - .18 * f.felt / lasts), volume * part});
  if (f.felt >= lasts) f.mood = 3, f.felt = 0;
}

void Forms::step(Context& ctx, double dt) {
  clock_ += dt, spits_.clear();
  std::erase_if(forms_, [&](Form& f) { return !follow(ctx, f); });
  for (Form& f : forms_) {
    const double whole = seconds_of(f.design, f.clip) / f.pace;
    f.effort = 1;
    if (f.design.type == "larva") {
      // Bouts about as long as one round of its motion, each at its own time.
      const double b = noise3({clock_ / whole * 1.7 + f.id * 17.3, f.id * 3.1, .5});
      f.effort = .12 + 1.5 * f.vigor * clamp((b - .28) * 2.4, 0, 1);
      if (f.clip == "crawl" || f.clip == "roll") f.effort = 1;
      else if (f.mood == 1) f.effort = std::max(f.effort, 1.6);
    } else f.effort = .3 + .7 * f.vigor / .6;
    swim(f, dt);
    const double was = f.phase;
    f.phase = std::fmod(f.phase + dt / whole * f.effort, 1);
    if (f.roused || f.mood) rouse(ctx, f, dt);
    if (f.roam > 0) f.wait -= dt, f.mood == 1 || f.mood == 2 ? turn_to(ctx, f) : wander(f, was);
  }
}

// Rests, and once in a while crawls a few strides or rolls over and crawls off.
// It changes from one to the other only where a round ends: there all are bent alike.
void Forms::wander(Form& f, double was) {
  if (f.phase >= was) return;
  Rng r(f.dice);
  if (f.clip == "roll") f.again = true;
  if (f.wait > 0 && !f.again) {
    if (f.clip != "writhe") f.clip = "writhe", f.phase = 0;
  } else {
    const V3 to = f.home - f.at;
    const double now = std::atan2(f.nose.x, f.nose.z);
    const bool far = std::hypot(to.x, to.z) > f.range;
    f.turn = far ? std::atan2(to.x, to.z) + (r() - .5) * .8 : now + (r() - .5) * 1.6;
    const bool rolls = !f.again && !far && r() < .4;
    f.clip = rolls ? "roll" : "crawl", f.phase = 0, f.side = r() < .5 ? -1 : 1, f.again = false;
    if (!rolls) f.wait = (6 + 26 * r()) * (1.15 - f.roam);
  }
  f.dice = r.s;
}

// It leaves off whatever it did and brings its mouth round.
void Forms::turn_to(const Context& ctx, Form& f) const {
  if (f.clip != "writhe") f.clip = "writhe", f.phase = 0;
  const Json* b = carrier(ctx, foe_);
  if (!b) return;
  const Json& at = b->get("position");
  f.turn = std::atan2((at[0].number() - f.at.x) * f.end, (at[2].number() - f.at.z) * f.end);
}

void Forms::publish(Context& ctx) const {
  if (spits_.empty()) ctx.records.erase("fauna.spits");
  else {
    Json all = Json::array();
    for (const Spit& s : spits_) {
      Json j = Json::object();
      j["form"] = s.form, j["body"] = s.of, j["at"] = list_of(s.at), j["velocity"] = list_of(s.v), j["volume"] = s.volume;
      all.push(std::move(j));
    }
    ctx.records["fauna.spits"] = std::move(all);
  }
  // What bodies are asked to do by those that live in them.
  Json moves = Json::array();
  for (const Form& f : forms_) {
    if (f.roam > 0 && f.mood == 1) {
      const double by = std::remainder(f.turn - std::atan2(f.nose.x, f.nose.z), 2 * M_PI);
      moves.push(Json::list<double>({double(f.of), 0, 0, 0, 0, clamp(by * 2.5, -1.3, 1.3), 0}));
      continue;
    }
    if (!(f.roam > 0) || (f.clip != "crawl" && f.clip != "roll")) continue;
    const body::Travel t = body::travel(f.design, f.clip, f.phase);
    const V3 nose = unit(V3{f.nose.x, 0, f.nose.z});
    V3 v = nose * (t.ahead * f.pace), spin;
    if (f.clip == "roll") spin = nose * (t.over * f.pace * f.side), v = cross(spin, {0, f.design.get("girth") * f.design.get("length") * .43, 0});
    else {
      double by = std::remainder(f.turn - std::atan2(f.nose.x, f.nose.z), 2 * M_PI);
      // Back up again, if it came to lie on its side.
      const double over = std::atan2(dot(cross(f.top, {0, 1, 0}), f.nose), f.top.y);
      spin = V3{0, clamp(by, -.35, .35) * f.pace, 0} + nose * clamp(over * 1.5, -.8, .8);
    }
    moves.push(Json::list<double>({double(f.of), v.x, v.y, v.z, spin.x, spin.y, spin.z}));
  }
  if (moves.size()) ctx.records["fauna.moves"] = std::move(moves);
  else ctx.records.erase("fauna.moves");
  if (forms_.empty()) {
    if (auto t = ctx.tables.find("fauna.joints"); t != ctx.tables.end()) t->second.data.clear();
  } else {
    Table& joints = ctx.tables["fauna.joints"];
    joints.comps = 12, joints.data.clear();
    for (const Form& f : forms_) {
      if (f.design.type != "larva") continue;
      const Skin& skin = *body::cached(f.design, 2)->skin;
      const int clip = skin.clip(f.clip);
      const Pose pose = pose_of(skin, clip, f.phase * skin.clips[size_t(clip)].duration);
      const std::vector<V3> rest = body::rest_joints(skin);
      const V3 left = cross(f.top, f.nose);
      const auto out = [&](V3 p) { return left * p.x + f.top * p.y + f.nose * p.z; };
      V3 set;
      if (f.hold) {
        const V3 end{0, 0, f.hold * f.design.get("length") / 2};
        set = end - body::carried(skin, pose, body::joint_of(skin, f.hold > 0 ? "fore4" : "hind4"), end);
      }
      for (size_t j = 0; j < rest.size(); ++j) {
        // Where it is, and where the ways ahead and up of its rest have gone.
        const V3 p = body::carried(skin, pose, int(j), rest[j]), z = body::carried(skin, pose, int(j), rest[j] + V3{0, 0, 1}) - p, y = body::carried(skin, pose, int(j), rest[j] + V3{0, 1, 0}) - p;
        const V3 at = f.at + out(p + set), nose = out(z), top = out(y);
        for (double v : {double(f.of), rest[j].z, at.x, at.y, at.z, nose.x, nose.y, nose.z, top.x, top.y, top.z, f.design.get("girth") * f.design.get("length") / 2}) joints.data.push_back(float(v));
      }
    }
  }
  if (forms_.empty() && !ctx.records.count("fauna.forms")) return;
  Json all = Json::array();
  for (const Form& f : forms_) {
    Json j = Json::object();
    j["id"] = f.id, j["of"] = f.of, j["body"] = f.design.type, j["position"] = list_of(f.at), j["ahead"] = list_of(f.nose), j["up"] = list_of(f.top);
    j["clip"] = f.clip, j["phase"] = f.phase, j["effort"] = f.effort;
    if (f.design.type == "larva") j["strain"] = list_of(f.strain), j["mood"] = f.mood == 1 ? "roused" : f.mood == 2 ? "spits" : f.mood == 3 ? "spent" : "rests";
    if (body::works(f.design, 2)) j["breath"] = breath_of(f.design), j["beat"] = std::fmod(clock_ / breath_of(f.design) + f.id * .618034, 1);
    all.push(std::move(j));
  }
  ctx.records["fauna.forms"] = std::move(all);
}

// How its own weight bends and flattens it, as it lies or hangs now.
Slump Forms::given(const Context& ctx, const Form& f) const {
  Slump s;
  if (!(f.firm > 0)) return s;
  const V3 left = cross(f.top, f.nose);
  s.down = len(f.down) > 1e-6 ? unit(f.down) : V3{-left.y, -f.top.y, -f.nose.y};
  const double thick = f.design.get("girth") * f.design.get("length"), steep = std::fabs(s.down.z);
  double floor = f.floor;
  if (floor < 0 && (f.rest == 0 || f.rest == 1)) {
    // What is under its middle: the ground, or a body, building or stone.
    floor = f.at.y - ctx.height(f.at.x, f.at.z);
    for (const Json& b : ctx.record("physics.bodies").items()) {
      const Json& p = b.get("position");
      if (b.integer("id", 0) == f.of || !b.flag("pinned", false) || std::fabs(p[1].number() - f.at.y) > 600) continue;
      const Solid o = solid_of(b);
      const V3 lo = o.least(), hi = o.most();
      if (f.at.x < lo.x || f.at.x > hi.x || f.at.z < lo.z || f.at.z > hi.z || lo.y > f.at.y) continue;
      if (const double d = ray(o, f.at, {0, -1, 0}); std::isfinite(d)) floor = std::min(floor, std::max(d, thick * .3));
    }
  }
  const bool lies = f.rest == 1 || (f.rest == 0 && steep < .5 && floor < thick * .75);
  s.how = lies ? Slump::How::Lies : f.rest == 2 ? Slump::How::Ends : Slump::How::Hangs;
  if (s.how == Slump::How::Hangs && steep < .5 && f.rest != 3) return s;  // carried through the air
  s.floor = std::max(floor, thick * .3), s.share = slump_share(1000, thick, f.firm);
  return s;
}

std::shared_ptr<const body::Film> Forms::film_of(const Context& ctx, const Form& f) const {
  if (f.film) return f.film;
  const auto it = ctx.tables.find("grime.film");
  if (!f.of || it == ctx.tables.end()) return nullptr;
  const Table& t = it->second;
  constexpr int kSide = 24;
  constexpr size_t kRows = kSide * kSide * 3;
  if (t.comps != 3) return nullptr;
  for (size_t i = 0; i + kRows <= t.data.size(); i += kRows) {
    if (int(t.data[i]) != f.of || !(t.data[i + 1] > 0)) continue;
    auto film = std::make_shared<body::Film>();
    film->round = film->along = kSide, film->full = t.data[i + 1];
    for (size_t k = 2; k < kRows; k += 3) film->deep.push_back(t.data[i + k]);
    return film;
  }
  return nullptr;
}

void Forms::present(const Context& ctx, Scene& scene) {
  for (Form& f : forms_) follow(ctx, f);
  // One mesh for all of a kind that are seen as finely.
  std::map<std::string, std::string> named;
  for (Form& f : forms_) {
    int level = 1;
    if (scene.has_eye) {
      const double far = len(f.at - V3{scene.eye[0], scene.eye[1], scene.eye[2]}) / size_of(f.design);
      level = far < 3 ? 0 : far < 12 ? 1 : 2;
    }
    // One with slime on it is like no other.
    const Slump soft = given(ctx, f);
    const std::string key = f.design.key() + "/" + std::to_string(level) + (f.slime > 0 || soft.share > 0 ? "/" + std::to_string(f.id) : "");
    auto [it, fresh] = named.emplace(key, "form_" + std::to_string(f.id) + (level == 0 ? "_near" : level == 1 ? "" : "_far"));
    const auto shape = body::cached(f.design, level);
    if (fresh) {
      Mesh m = *shape;
      m.name = it->second;
      if (soft.share > 0 && scene.wants(m.name)) slump(m.positions, soft), m.compute_normals();
      if (f.slime > 0 && scene.wants(m.name)) {
        const V3 left = cross(f.top, f.nose), fall{-left.y, -f.top.y, -f.nose.y};
        f.coat->run(m, f.design, level, len(f.down) > 1e-6 ? f.down : fall, f.slime, clock_, film_of(ctx, f).get());
      }
      scene.add(std::move(m));
      if (const auto inner = body::works(f.design, level)) {
        Mesh w = *inner;
        w.name = it->second + "_works";
        scene.add(std::move(w));
      }
    }
    Instance in;
    in.x = float(f.at.x), in.y = float(f.at.y), in.z = float(f.at.z);
    if (std::fabs(f.nose.y) > .99999) {
      // On end: its back tells which way it is turned.
      const V3 way = f.nose.y > 0 ? f.top * -1 : f.top;
      in.pitch = float(std::copysign(M_PI / 2, f.nose.y)), in.yaw = float(std::atan2(way.x, way.z));
    } else {
      const V3 right = cross(f.nose, f.top);
      in.yaw = float(std::atan2(f.nose.x, f.nose.z)), in.pitch = float(std::asin(clamp(f.nose.y, -1, 1))), in.roll = float(std::atan2(-right.y, f.top.y));
    }
    in.clip = shape->skin->clip(f.clip);
    in.time = float(f.phase * shape->skin->clips[size_t(in.clip)].duration);
    if (auto mix = body::swell(f.design, f.phase, clock_ + f.id * 37., f.strain); !mix.empty()) in.mix = std::make_shared<const std::vector<float>>(std::move(mix));
    if (f.hold) {
      // The end that is held stays; the rest of the body goes about it.
      const Skin& skin = *shape->skin;
      const V3 end{0, 0, f.hold * f.design.get("length") / 2};
      const V3 off = end - body::carried(skin, pose_of(skin, in.clip, in.time), body::joint_of(skin, f.hold > 0 ? "fore4" : "hind4"), end);
      const V3 left = cross(f.top, f.nose), by = left * off.x + f.top * off.y + f.nose * off.z;
      in.x += float(by.x), in.y += float(by.y), in.z += float(by.z);
    }
    if (body::works(f.design, level)) scene.instances[it->second + "_works"].push_back(in);
    scene.instances[it->second].push_back(in);
  }
}

Json Forms::save() const {
  Json s = Json::object(), all = Json::array();
  for (const Form& f : forms_) {
    Json j = Json::object();
    j["id"] = f.id, j["of"] = f.of, j["body"] = f.design.describe(), j["clip"] = f.clip, j["vigor"] = f.vigor, j["phase"] = f.phase, j["effort"] = f.effort, j["pace"] = f.pace, j["hold"] = f.hold;
    if (f.slime > 0) j["slime"] = f.slime, j["down"] = list_of(f.down);
    if (f.firm > 0) j["firm"] = f.firm, j["rest"] = f.rest, j["floor"] = f.floor;
    if (!f.way.empty()) {
      Json way = Json::array();
      for (const V3& p : f.way) way.push(list_of(p));
      j["way"] = std::move(way), j["speed"] = f.speed, j["along"] = f.along;
    }
    if (f.film) j["film"] = Json::list(f.film->deep), j["film_as"] = Json::list<double>({double(f.film->round), double(f.film->along), f.film->full});
    if (f.roused || f.mood) j["roused"] = f.roused, j["mood"] = f.mood, j["end"] = f.end, j["felt"] = f.felt, j["aim"] = list_of(f.aim);
    if (len(f.strain) > 0) j["strain"] = list_of(f.strain);
    if (f.roam > 0) j["roam"] = f.roam, j["range"] = f.range, j["wait"] = f.wait, j["turn"] = f.turn, j["side"] = f.side, j["again"] = f.again, j["home"] = list_of(f.home), j["dice"] = double(f.dice);
    j["position"] = list_of(f.at), j["ahead"] = list_of(f.ahead), j["up"] = list_of(f.up), j["nose"] = list_of(f.nose), j["top"] = list_of(f.top);
    all.push(std::move(j));
  }
  s["forms"] = std::move(all), s["next"] = next_, s["clock"] = clock_, s["foe"] = Json::list<double>({double(foe_), near_, rest_});
  return s;
}

void Forms::load(const Json& s) {
  forms_.clear();
  next_ = s.integer("next", 1), clock_ = s.num("clock", 0), foe_ = 0, spits_.clear();
  if (const Json& foe = s.get("foe"); foe.size() == 3) foe_ = int(foe[0].number()), near_ = foe[1].number(), rest_ = foe[2].number();
  for (const Json& j : s.get("forms").items()) {
    Form f;
    f.id = j.integer("id", 0), f.of = j.integer("of", 0), f.design = body::read(j.get("body")), f.clip = j.text("clip", "idle");
    f.vigor = j.num("vigor", .6), f.phase = j.num("phase", 0), f.effort = j.num("effort", 1), f.pace = j.num("pace", 1), f.hold = j.integer("hold", 0);
    f.at = triple(j.get("position"), "position"), f.ahead = triple(j.get("ahead"), "ahead"), f.up = triple(j.get("up"), "up");
    f.nose = triple(j.get("nose"), "nose"), f.top = triple(j.get("top"), "top");
    if ((f.slime = j.num("slime", 0)) > 0) f.down = triple(j.get("down"), "down"), f.coat = std::make_shared<body::Slime>();
    if (j.has("mood")) f.roused = j.flag("roused", false), f.mood = j.integer("mood", 0), f.end = j.integer("end", 1), f.felt = j.num("felt", 0), f.aim = triple(j.get("aim"), "aim");
    if (j.has("strain")) f.strain = triple(j.get("strain"), "strain");
    f.firm = j.num("firm", 0), f.rest = j.integer("rest", 0), f.floor = j.num("floor", -1);
    for (const Json& p : j.get("way").items()) f.way.push_back(triple(p, "way"));
    f.speed = j.num("speed", 0), f.along = j.num("along", 0);
    if (const Json& as = j.get("film_as"); as.size() == 3) {
      f.film = std::make_shared<body::Film>();
      f.film->round = int(as[0].number()), f.film->along = int(as[1].number()), f.film->full = as[2].number();
      for (const Json& c : j.get("film").items()) f.film->deep.push_back(float(c.number()));
      if (f.film->round < 3 || f.film->along < 2 || f.film->deep.size() != size_t(f.film->round) * size_t(f.film->along)) throw Error("a film in the snapshot is broken");
    }
    if ((f.roam = j.num("roam", 0)) > 0) f.range = j.num("range", 3), f.wait = j.num("wait", 0), f.turn = j.num("turn", 0), f.side = j.num("side", 1), f.again = j.flag("again", false), f.home = triple(j.get("home"), "home"), f.dice = uint32_t(j.num("dice", 1));
    forms_.push_back(std::move(f));
  }
}

}  // namespace tessera::fauna
