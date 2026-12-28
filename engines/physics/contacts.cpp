#include "physics.hpp"

// Who meets whom, and what the water gets of it.
namespace tessera::physics {
namespace {

constexpr double kParted = .1;  // seconds apart after which a pair has parted
const char* const kWith[] = {"body", "ground", "building", "stone", "water", "person", "animal", "aircraft"};

double level_at(const Context& ctx, const WaterSurface& top, double x, double z) {
  const auto here = top.past(x, z);
  return here.sheets && here.y > ctx.height(x, z) + .02 ? here.y : -INFINITY;
}

}  // namespace

void Meetings::meet(const Body& a, const Body& b, const Blow& blow) {
  if (!a.id) {
    if (b.id) meet(b, a, {blow.point, blow.normal * -1, blow.impulse, blow.speed});
    return;
  }
  // The lower number comes first, whichever way they were found.
  if (b.id && b.id < a.id) return meet(b, a, {blow.point, blow.normal * -1, blow.impulse, blow.speed});
  meet(a.id, b.kind, b.id ? b.id : b.of, blow);
}

void Meetings::meet(int body, With with, int id, const Blow& blow, double into) {
  const auto [it, first] = touching_.try_emplace(Pair{body, int(with), id}, 0.);
  it->second = 0;
  if (first) {
    Fresh f;
    static_cast<Blow&>(f) = blow;
    f.body = body, f.with = with, f.id = id, f.after = now_ + into_ + into;
    fresh_.push_back(f);
    return;
  }
  for (Fresh& f : fresh_)
    if (f.body == body && f.with == with && f.id == id && f.after >= now_) f.impulse += blow.impulse, f.speed = std::max(f.speed, blow.speed);
}

void Meetings::step(const Bodies& bodies, double dt) {
  now_ += dt;
  if (touching_.empty()) return;
  std::map<int, bool> awake;
  for (const Body& b : bodies) awake[b.id] = !b.sleeping();
  for (auto it = touching_.begin(); it != touching_.end();) {
    const auto& [body, with, id] = it->first;
    const auto a = awake.find(body), b = with == int(With::Body) ? awake.find(id) : awake.end();
    const bool gone = a == awake.end() || (with == int(With::Body) && b == awake.end());
    if (!gone && (a->second || (b != awake.end() && b->second))) it->second += dt;
    if (gone || it->second > kParted + dt) it = touching_.erase(it);
    else ++it;
  }
}

void Meetings::forget(int body) {
  std::erase_if(touching_, [&](const auto& t) { return std::get<0>(t.first) == body || (std::get<1>(t.first) == int(With::Body) && std::get<2>(t.first) == body); });
}

Json Meetings::told() {
  std::stable_sort(fresh_.begin(), fresh_.end(), [](const Fresh& a, const Fresh& b) { return std::tuple(a.body, int(a.with), a.id) < std::tuple(b.body, int(b.with), b.id); });
  Json out = Json::array();
  for (const Fresh& f : fresh_) {
    Json c = Json::object();
    c["body"] = f.body, c["with"] = kWith[int(f.with)], c["id"] = f.id;
    c["point"] = Json::list<double>({f.point.x, f.point.y, f.point.z}), c["normal"] = Json::list<double>({f.normal.x, f.normal.y, f.normal.z});
    c["impulse"] = f.impulse, c["speed"] = f.speed, c["after"] = f.after;
    out.push(std::move(c));
  }
  return out;
}

Json Meetings::held() const {
  Json out = Json::array();
  for (const auto& [pair, since] : touching_) {
    const auto& [body, with, id] = pair;
    if (since > .02) continue;  // ages by a step after each, until met again
    Json c = Json::object();
    c["body"] = body, c["with"] = kWith[with], c["id"] = id;
    out.push(std::move(c));
  }
  return out;
}

Json Meetings::save() const {
  Json out = Json::array();
  for (const auto& [pair, since] : touching_) out.push(Json::list<double>({double(std::get<0>(pair)), double(std::get<1>(pair)), double(std::get<2>(pair)), since}));
  return out;
}

void Meetings::load(const Json& j) {
  clear();
  for (const Json& t : j.items()) touching_[{int(t[0].number()), int(t[1].number()), int(t[2].number())}] = t[3].number();
}

Bodies bystanders(const Context& ctx, const Bodies& bodies, double dt) {
  Bodies out;
  auto add = [&](std::vector<Living> all, With kind) {
    for (Living& a : all) {
      const double r = a.solid.boundRadius();
      bool near = false;
      for (const Body& b : bodies) near = near || length(b.p - a.solid.p) < r + b.boundRadius() + (length(b.velocity) + 10) * dt + .5;
      if (!near) continue;
      Body b;
      static_cast<Solid&>(b) = std::move(a.solid);
      b.kind = kind, b.of = a.id, b.mat = {"living", 1000, .6, .05, 0};
      out.push_back(std::move(b));
    }
  };
  add(persons(ctx), With::Person), add(animals(ctx), With::Animal), add(aircraft(ctx), With::Aircraft);
  return out;
}

void wade(const Context& ctx, const WaterSurface& top, const Body& b, const Body& was, double dt, Meetings& meetings, Splashes& splashes) {
  const double far = length(b.p - was.p);
  if (far < 4 && clear_of(top, b) && clear_of(top, was)) return;
	const double up = b.extent({0, -1, 0}), tall = b.most().y - b.least().y;
  double level = level_at(ctx, top, b.p.x, b.p.z), into = 0;
  V n{0, 1, 0};
  V at{b.p.x, level, b.p.z};
  bool in = b.p.y - up < level;
  // What is fast may be past the surface, or through a crest, within one step.
  if (far > .5 * up) {
    const V way = (b.p - was.p) * (1 / far);
    const Ray r(was.p, way);
    if (const double t = top.ray(r, far + up, &n); t <= far + up && was.least().y > level_at(ctx, top, was.p.x, was.p.z)) {
      in = true, at = was.p + way * t, level = at.y, into = dt * clamp((t - up) / far, 0, 1);
      if (n.y < 0) n = n * -1;
    }
  }
  const double closing = -dot(was.velocity, n), entered = clamp((level - b.p.y + up) / tall, 0, 1), before = clamp((level - was.p.y + up) / tall, 0, 1);
  if (in) {
    // The water in the way has to take up the speed at once: half the volume of the body of it.
    const double mass = 1 / b.inverseMass, moved = 500 * b.volume;
    meetings.meet(b.id, With::Water, -1, {at, n, std::max(0., closing) * mass * moved / (mass + moved), std::max(0., closing)}, into);
  }
  // Slow heaving gives nothing; a hull presses the water of the grid by itself.
  const double loud = clamp(std::abs(closing) - .75, 0, 1), alone = 1 - hull_share(b) * b.afloat;
  const double volume = std::abs(entered - before) * b.volume * loud * alone;
  if (volume <= 0 || !std::isfinite(level)) return;
  Splash& s = splashes[b.id];
  const double whole = s.volume + volume;
  s.body = b.id, s.x += (at.x - s.x) * volume / whole, s.z += (at.z - s.z) * volume / whole;
  s.radius = std::sqrt(b.extent({1, 0, 0}) * b.extent({0, 0, 1})), s.volume = whole, s.momentum += 1000 * volume * std::abs(closing);
}

}  // namespace tessera::physics
