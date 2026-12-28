#include "events.hpp"

#include <algorithm>
#include <cmath>

namespace tessera {
namespace {

constexpr size_t kMost = 20000;  // kept for a host that does not ask; the oldest go first
constexpr double kCrest = 4;     // m within which breaking lips are one breaker

V3 point(const Json& p) { return {p[0].number(), p[1].number(), p[2].number()}; }

}  // namespace

void Events::add(double time, const char* kind, V3 at, double strength, Json more) {
  Json e = Json::object();
  e["time"] = time, e["kind"] = kind, e["at"] = Json::list<double>({at.x, at.y, at.z}), e["strength"] = strength;
  for (const auto& [k, v] : more.members()) e[k] = v;
  all_.push_back({time, std::move(e)});
}

void Events::start(const Context& ctx) {
  all_.clear(), lost_ = 0;
  look(ctx, 0, 0, false);
}

void Events::gather(const Context& ctx, double at, double dt) {
  const size_t before = all_.size();
  for (const Json& c : ctx.record("physics.contacts").items()) {
    const std::string with = c.text("with", "");
    Json more = Json::object();
    more["body"] = c.get("body");
    if (with != "water") more["with"] = with, more["id"] = c.get("id");
    more["normal"] = c.get("normal"), more["speed"] = c.get("speed");
    add(at + c.num("after", 0), with == "water" ? "splash" : with == "person" || with == "animal" || with == "aircraft" ? "struck" : "contact", point(c.get("point")), c.num("impulse", 0), std::move(more));
  }
  look(ctx, at + dt, dt, true);
  std::stable_sort(all_.begin() + long(before), all_.end(), [](const Event& a, const Event& b) { return a.time < b.time; });
  if (all_.size() > kMost) lost_ += all_.size() - kMost, all_.erase(all_.begin(), all_.end() - long(kMost));
}

void Events::look(const Context& ctx, double time, double dt, bool tell) {
  std::set<int> fires;
  for (const Json& f : ctx.record("fire.fires").items()) {
    if (f.num("out", -1) >= 0) continue;
    const int id = f.integer("id", 0);
    fires.insert(id);
    if (!tell || fires_.count(id)) continue;
    Json more = Json::object();
    more["id"] = id, more["fire"] = f.get("kind");
    add(time, "fire", {f.num("x", 0), f.num("y", 0), f.num("z", 0)}, f.num("kw", 0), std::move(more));
  }
  fires_ = std::move(fires);

  const auto& people = ctx.record("people.agents").items();
  std::vector<char> home(people.size());
  for (size_t i = 0; i < people.size(); ++i) {
    home[i] = people[i].size() > 5 && (people[i][4].string() == "home" || people[i][4].string() == "indoors");
    if (!tell || home_.size() != people.size() || home[i] == home_[i]) continue;
    Json more = Json::object();
    more["id"] = int(i), more["way"] = home[i] ? "in" : "out", more["site"] = people[i][5];
    add(time, "door", point(people[i]), 1, std::move(more));
  }
  home_ = std::move(home);

  const Json& flash = ctx.record("weather.state").get("flash");
  const double age = flash.is_object() ? flash.num("age", 0) : -1;
  if (tell && age >= 0 && (flash_ < 0 || age < flash_)) {
    const V3 foot = point(flash.get("foot")), top = point(flash.get("top"));
    Json more = Json::object();
    more["ground"] = flash.get("ground"), more["top"] = flash.get("top");
    add(std::max(0., time - age), "lightning", flash.flag("ground", false) ? foot : top, 1, std::move(more));
  }
  flash_ = age;

  // A lip that was breaking a moment ago, or beside one that is told of, is no
  // new breaker.
  std::vector<Lip> lips;
  struct Breaker {
    V3 at, way;
    double water;
  };
  std::vector<Breaker> fresh;
  for (const Json& b : ctx.record("hydro.breakers").items()) {
    const V3 at = point(b), way{b[3].number(), b[4].number(), b[5].number()};
    lips.push_back({at.x, at.z, way.x, way.z});
    if (!tell) continue;
    if (std::any_of(lips_.begin(), lips_.end(), [&](const Lip& l) { return std::hypot(at.x - l.x - l.vx * dt, at.z - l.z - l.vz * dt) < kCrest; })) continue;
    auto near = std::find_if(fresh.begin(), fresh.end(), [&](const Breaker& f) { return std::hypot(at.x - f.at.x, at.z - f.at.z) < kCrest; });
    if (near == fresh.end()) fresh.push_back({at, way, b[6].number()});
    else near->water += b[6].number();
  }
  for (const Breaker& f : fresh) {
    Json more = Json::object();
    more["velocity"] = Json::list<double>({f.way.x, f.way.y, f.way.z});
    add(time, "breaker", f.at, f.water, std::move(more));
  }
  lips_ = std::move(lips);
}

Json Events::take() {
  Json out = Json::object(), list = Json::array();
  list.reserve(all_.size());
  for (Event& e : all_) list.push(std::move(e.what));
  out["events"] = std::move(list), out["lost"] = lost_;
  all_.clear(), lost_ = 0;
  return out;
}

}  // namespace tessera
