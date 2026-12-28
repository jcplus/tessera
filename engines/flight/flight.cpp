// Flight engine: aircraft that take off, climb, turn by banking and hold their
// course in the wind.
//
// Reads terrain.height, hydro.depth, settlement.sites, weather.state,
// weather.wind and planet.state. Writes record flight.aircraft.
#include "flight.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace tessera {
namespace {

using namespace flight;
constexpr double kDeg = M_PI / 180;
constexpr size_t kMost = 256, kPoints = 1000;

const char* const kOrders = R"("path":"[[x,z] or [x,y,z],...], points to fly over in turn, also off the map; y is the height, without it that of the point before is kept","loop":"bool: start again at the end, default it circles about the last point",
  "heading":"degrees, held when there is no path; 0 looks along +z, 90 along +x","height":"m on the map's scale","speed":"m/s through the air, never below 1.2 times the stall","bank":"steepest bank, degrees, 5..80","clearance":"m kept over land, water and buildings ahead, default 60")";

double within(const Json& a, const char* key, double fallback, double lo, double hi) {
  const double v = a.num(key, fallback);
  if (a.has(key) && !(v >= lo && v <= hi)) throw Error(std::string(key) + " is out of range");
  return v;
}

// What `a` says of the order is changed, the rest stays.
void read_order(const Json& a, Order& o) {
  if (a.has("path")) {
    const Json& path = a.get("path");
    if (!path.is_array() || path.size() > kPoints) throw Error("path must be a list of at most " + std::to_string(kPoints) + " points");
    o.path.clear();
    for (const Json& p : path.items()) {
      if (!p.is_array() || p.size() < 2 || p.size() > 3) throw Error("a point of the path is [x,z] or [x,y,z]");
      for (const Json& v : p.items())
        if (!v.is_number() || !(std::fabs(v.number()) <= 1e6)) throw Error("points must be numbers within 1e6");
      o.path.push_back(p.size() == 2 ? V3{p[0].number(), NAN, p[1].number()} : V3{p[0].number(), p[1].number(), p[2].number()});
    }
  }
  o.loop = a.flag("loop", o.loop);
  if (o.loop && o.path.size() == 1) throw Error("a loop needs two points at least");
  if (a.has("heading")) o.heading = within(a, "heading", 0, -360, 360) * kDeg;
  if (a.has("heading") && !a.has("path")) o.path.clear();
  o.height = within(a, "height", o.height, -1e4, 3e4);
  o.speed = within(a, "speed", o.speed, 1, 300);
  o.bank = within(a, "bank", o.bank / kDeg, 5, 80) * kDeg;
  o.clearance = within(a, "clearance", o.clearance, 0, 5000);
}

Json number(double v) { return std::isnan(v) ? Json() : Json(v); }
double number(const Json& v) { return v.is_number() ? v.number() : NAN; }
Json list(V3 v) { return Json::list<double>({v.x, v.y, v.z}); }
V3 vec(const Json& j) { return j.size() == 3 ? V3{j[0].number(), number(j[1]), j[2].number()} : V3{}; }

class Flight : public Engine {
 public:
  std::string name() const override { return "flight"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "flight";
    d["version"] = kVersion;
    d["summary"] = "Aircraft: take-off from a run, climb by the thrust to spare, turns by banking, a course held in wind and gusts, a pilot that follows points and keeps clear of the land.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "hydro.depth", "settlement.sites","settlement.rooms", "weather.state", "weather.wind", "planet.state"});
    declare(d, R"J({
      "flight.aircraft":{"kind":"list","for":"engines","holds":{"id":"from flight.add","craft":"archetype","state":"rolling (on the runway) | leaving (climbing out, straight on) | flying | down (it hit something)",
        "position":"[x,y,z] m","velocity":"over the ground, [x,y,z] m/s","yaw":"of the nose, radians","pitch":"nose up, radians","roll":"right side down, radians","airspeed":"m/s","load":"lift over weight",
        "incidence":"of the wings to the air, radians","throttle":"of the thrust without the afterburner; above 1 that is lit","gear":"1 wheels and flaps out .. 0 in","leg":"index of the point of the path it makes for","holding":"it circles about the last point",
        "outline":"[[x,y,z],...] m in its own axes, points of the convex hull about it without the wheels"},
        "when":"each tick and after every op"}})J");
    d["presents"] = true;
    Json& o = d["ops"];
    o["add"] = op_spec("Add an aircraft, in the air at `y` or, without it, standing on the ground ready to take off along `yaw`.",
                       Json::parse(std::string(R"J({"craft":"fighter | flying_wing, or {preset|archetype, params, colors} as in render.crafts, default fighter","x":"m, default the middle of the map","z":"m","y":"m on the map's scale","yaw":"degrees, default 0",
      "airframe":"{mass kg, wing_area m2, thrust N, burner N, drag, efficiency, lift, load, roll_rate deg/s, climb deg}: what to change of the usual; the answer lists all",)J") + kOrders + "}"));
    o["steer"] = op_spec("Give an aircraft new orders; what is left out stays. A heading without a path ends the path.", Json::parse(std::string(R"J({"id":"from flight.add",)J") + kOrders + "}"));
    o["remove"] = op_spec("Take an aircraft away.", Json::parse(R"({"id":"from flight.add"})"));
    o["reset"] = op_spec("Remove every aircraft.", Json::object());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    Json r = Json::object();
    if (op == "add") r = add(ctx, a);
    else if (op == "steer") {
      Craft& c = of(a);
      Order o = c.order;
      read_order(a, o);
      c.order = o;
      if (a.has("path") || a.has("heading")) c.leg = 0, c.from = c.p, c.holding = false;
      r["id"] = c.id;
    } else if (op == "remove") {
      const int id = of(a).id;
      crafts_.erase(std::find_if(crafts_.begin(), crafts_.end(), [&](const Craft& c) { return c.id == id; }));
      r["count"] = crafts_.size();
    } else if (op == "reset") crafts_.clear(), next_ = 1, r["count"] = 0;
    else throw Error("flight has no op '" + op + "'");
    publish(ctx);
    return r;
  }

  bool tick(Context& ctx, double dt) override {
    if (crafts_.empty()) return false;
    const Air air(ctx);
    for (Craft& c : crafts_) step(c, air, std::min(dt, .25));
    publish(ctx);
    return false;  // they never settle; they do not hold bake open
  }

  void present(Context& ctx, Scene& scene) override {
    const double dark = darkness(ctx);
    std::map<std::string, std::string> names;  // by design
    std::map<std::string, int> kinds;
    for (const Craft& c : crafts_) {
      auto [it, fresh] = names.try_emplace(c.design.key());
      if (fresh) {
        const int n = ++kinds[c.design.type];
        it->second = "aircraft_" + c.design.type + (n > 1 ? "_" + std::to_string(n) : "");
      }
      const auto model = c.model();
      const std::string name = it->second + (c.gear > .5 ? "_wheels" : "");
      if (!scene.instances.count(name)) {
        Mesh m = model->mesh;
        m.name = name;
        scene.add(std::move(m));
      }
      Instance in;
      in.x = float(c.p.x), in.y = float(c.p.y), in.z = float(c.p.z), in.yaw = float(c.yaw), in.pitch = float(c.pitch), in.roll = float(c.roll);
      scene.instances[name].push_back(in);
      if (c.state != Craft::Down) shine(c, *model, dark, scene);
    }
  }

  Json save(const Context&) const override {
    Json s = Json::object(), all = Json::array();
    for (const Craft& c : crafts_) {
      Json o = Json::object(), path = Json::array();
      for (const V3& p : c.order.path) {
        Json at = Json::array();
        at.push(p.x), at.push(number(p.y)), at.push(p.z);
        path.push(at);
      }
      o["id"] = c.id, o["design"] = c.design.describe(), o["airframe"] = told(c.frame), o["state"] = int(c.state);
      o["p"] = list(c.p), o["v"] = list(c.v), o["from"] = list(c.from), o["path"] = path, o["loop"] = c.order.loop, o["holding"] = c.holding, o["leg"] = c.leg;
      o["heading"] = number(c.order.heading), o["height"] = number(c.order.height);
      o["rest"] = Json::list<double>({c.yaw, c.pitch, c.roll, c.bank, c.bank_rate, c.load, c.incidence, c.gear, c.throttle, c.airspeed, c.runway, c.order.speed, c.order.bank, c.order.clearance, c.circle});
      all.push(o);
    }
    s["aircraft"] = all, s["next"] = next_;
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    crafts_.clear();
    for (const Json& o : s.get("aircraft").items()) {
      Craft c;
      c.id = o.integer("id", 0), c.design = craft::read(o.get("design")), c.frame = airframe_of(c.design, o.get("airframe")), c.outline = outline_of(c.design);
      c.state = Craft::State(std::clamp(o.integer("state", 2), 0, 3)), c.p = vec(o.get("p")), c.v = vec(o.get("v")), c.from = vec(o.get("from"));
      for (const Json& p : o.get("path").items()) c.order.path.push_back(vec(p));
      c.order.loop = o.flag("loop", false), c.holding = o.flag("holding", false);
      c.leg = size_t(std::clamp(o.integer("leg", 0), 0, std::max(0, int(c.order.path.size()) - 1)));
      c.order.heading = number(o.get("heading")), c.order.height = number(o.get("height"));
      const Json& rest = o.get("rest");
      double* to[] = {&c.yaw, &c.pitch, &c.roll, &c.bank, &c.bank_rate, &c.load, &c.incidence, &c.gear, &c.throttle, &c.airspeed, &c.runway, &c.order.speed, &c.order.bank, &c.order.clearance, &c.circle};
      for (size_t i = 0; i < std::size(to) && i < rest.size(); ++i) *to[i] = rest[i].number();
      crafts_.push_back(std::move(c));
    }
    next_ = s.integer("next", 1);
    publish(ctx);
  }

 private:
  std::vector<Craft> crafts_;
  int next_ = 1;

  Craft& of(const Json& a) {
    const int id = a.integer("id", 0);
    for (Craft& c : crafts_)
      if (c.id == id) return c;
    throw Error("no aircraft " + std::to_string(id));
  }

  Json add(Context& ctx, const Json& a) {
    if (crafts_.size() >= kMost) throw Error("at most " + std::to_string(kMost) + " aircraft");
    Craft c;
    c.design = a.has("craft") ? craft::read(a.get("craft")) : craft::preset("fighter");
    c.frame = airframe_of(c.design, a.get("airframe")), c.outline = outline_of(c.design);
    const double mid = (ctx.n - 1) / 2.;
    c.p = {within(a, "x", mid, -1e6, 1e6), 0, within(a, "z", mid, -1e6, 1e6)};
    c.yaw = wrapped_degrees(within(a, "yaw", 0, -360, 360));
    c.order.speed = c.frame.cruise, c.order.bank = c.frame.bank, c.order.heading = c.yaw;
    const bool flying = a.has("y");
    const Air air(ctx);
    c.p.y = within(a, "y", 0, -1e4, 3e4);
    c.order.height = flying ? c.p.y : air.ground(c.p.x, c.p.z) + 300;
    read_order(a, c.order);
    if (flying && c.p.y < air.top(c.p.x, c.p.z) + 5) throw Error("y must be 5 m above the ground and what stands on it");
    c.id = next_;
    place(c, air, !flying);
    if (touches(c, *c.model(), air)) throw Error("a building stands there");
    c.from = c.p;
    crafts_.push_back(c);
    ++next_;
    const double rho = air.rho(c.p.y);
    Json r = Json::object();
    r["id"] = c.id, r["position"] = list(c.p), r["airframe"] = told(c.frame);
    r["stall"] = stall(c.frame, air.gravity, rho, 0), r["stall_flaps"] = stall(c.frame, air.gravity, rho, 1);
    return r;
  }
  static double wrapped_degrees(double d) { return std::remainder(d, 360) * kDeg; }

  void publish(Context& ctx) const {
    Json& all = ctx.record("flight.aircraft");
    all = Json::array();
    all.reserve(crafts_.size());
    for (const Craft& c : crafts_) {
      Json o = Json::object();
      o["id"] = c.id, o["craft"] = c.design.type, o["state"] = name_of(c.state);
      o["position"] = list(c.p), o["velocity"] = list(c.v), o["yaw"] = c.yaw, o["pitch"] = c.pitch, o["roll"] = c.roll;
      o["airspeed"] = c.airspeed, o["load"] = c.load, o["incidence"] = c.incidence, o["throttle"] = c.throttle, o["gear"] = c.gear;
      o["leg"] = c.leg, o["holding"] = c.holding, o["outline"] = c.outline;
      all.push(std::move(o));
    }
  }

  // Red at the left wing tip, green at the right, once it gets dark; the
  // nozzles while the afterburner is lit, at any hour.
  static void shine(const Craft& c, const craft::Model& model, double dark, Scene& scene) {
    const Rotation q = turned(c.yaw, c.pitch, c.roll);
    for (const craft::Mount& m : model.mounts) {
      const bool tip = m.name == "wingtip", fire = m.name == "nozzle" && c.throttle > 1.02;
      if (!fire && !(tip && dark > .3)) continue;
      const V3 at = c.p + q.rotate(m.at + m.way * .05), way = q.rotate(m.way);
      Lamp l;
      const float glow[3][3] = {{6, 3, 1.4f}, {5, .15f, .1f}, {.1f, 4, .8f}};
      const float* color = glow[fire ? 0 : m.at.x > 0 ? 1 : 2];
      for (int i = 0; i < 3; ++i) l.color[i] = color[i];
      l.at[0] = float(at.x), l.at[1] = float(at.y), l.at[2] = float(at.z);
      if (fire) l.face[0] = float(way.x), l.face[2] = float(way.z);
      l.half_w = l.half_h = fire ? float(m.radius * .8) : .08f;
      l.cast = fire ? 4 : .12f, l.reach = fire ? 30 : 6;
      scene.shine(l);
    }
  }
};

}  // namespace
TESSERA_ENGINE(Flight, "flight")
}  // namespace tessera
