// One craft: how it is steered, how it moves through the air and how it
// leaves the ground.
#include <algorithm>
#include <cmath>

#include "flight.hpp"

namespace tessera::flight {
namespace {

constexpr double kStep = 1. / 120;
constexpr double kTurn = .35, kClimb = .3, kNose = 1.2;  // how fast errors of course, height and path are taken out, 1/s
constexpr double kRotate = 5 * M_PI / 180, kLift = 10 * M_PI / 180;  // rad/s and rad to which the nose comes up on the runway
constexpr double kEase = 3;                              // m/s2 up or down with which it comes to its height
constexpr double kSpool = .8;                            // s in which the engines follow the throttle
constexpr double kDraw = 5;                              // s for the wheels to go in

double wrapped(double a) { return std::remainder(a, 2 * M_PI); }
double heading_of(V3 v) { return std::atan2(v.x, v.z); }

// The angles of an Instance whose nose and top point these ways.
void face(Craft& c, V3 nose, V3 top) {
  const V3 right = cross(nose, top);
  c.pitch = std::asin(clamp(nose.y, -1, 1)), c.roll = std::atan2(-right.y, top.y);
  if (std::hypot(nose.x, nose.z) > 1e-6) c.yaw = heading_of(nose);
}

// How high the origin stands above the ground with every wheel on or over it.
double standing(const Craft& c, const craft::Model& model, const Air& air) {
  const Rotation q = turned(c.yaw, c.pitch, c.roll);
  double y = -1e9;
  for (const craft::Mount& m : model.mounts)
    if (m.name == "wheel") {
      const V3 r = q.rotate(m.at);
      y = std::max(y, air.ground(c.p.x + r.x, c.p.z + r.z) - r.y);
    }
  return y;
}

void crash(Craft& c) {
  c.state = Craft::Down, c.v = {}, c.airspeed = c.throttle = c.load = c.bank_rate = 0;
}

// The most lift the wings give at this speed, over the weight.
double carried(const Craft& c, double q, double weight) { return q * c.frame.area * (c.frame.lift + kFlapMost * c.gear) / weight; }

double drag(const Craft& c, double q, double lift) {
  const double cl = lift / std::max(1., q * c.frame.area);
  return q * c.frame.area * (c.frame.drag + kGearDrag * c.gear + c.frame.induced() * cl * cl);
}

// Rate of turn over the ground that is wanted, rad/s, positive to the left.
// `limit` is the push to the side it may use, m/s2, `wind` how hard it blows, m/s.
double course(Craft& c, double limit, double wind) {
  Order& o = c.order;
  const double over = std::hypot(c.v.x, c.v.z), way = heading_of(c.v);
  if (o.path.empty()) return std::isnan(o.heading) ? 0 : kTurn * wrapped(o.heading - way);
  const double tight = over * over / limit;  // radius of its closest turn
  if (!c.holding) {
    const V3 to = o.path[c.leg];
    const double dx = to.x - c.p.x, dz = to.z - c.p.z, off = std::hypot(dx, dz), ahead = dx * c.v.x + dz * c.v.z;
    const bool last = c.leg + 1 == o.path.size() && !o.loop;
    // Wide enough to be flown with the wind behind it.
    const double calm = std::max(c.order.speed, c.airspeed) + wind, circle = 1.3 * calm * calm / limit;
    double lead = circle;
    if (!last) {
      // Turn early enough to come out on the next leg, but fly half of this one.
      const V3 next = o.path[(c.leg + 1) % o.path.size()];
      const double bend = std::fabs(wrapped(std::atan2(next.x - to.x, next.z - to.z) - std::atan2(dx, dz)));
      lead = std::min(std::max(over, 1.1 * tight * std::tan(std::min(bend, 2.2) / 2)), std::hypot(to.x - c.from.x, to.z - c.from.z) / 2);
      // A point within its turn that is already behind it cannot be hit.
      if (ahead < 0 && off < 2 * tight) lead = off + 1;
    }
    if (off > lead) return kTurn * wrapped(std::atan2(dx, dz) - way);
    if (!last) {
      if (!std::isnan(to.y)) o.height = to.y;
      c.from = to, c.leg = (c.leg + 1) % o.path.size();
      return kTurn * wrapped(std::atan2(o.path[c.leg].x - c.p.x, o.path[c.leg].z - c.p.z) - way);
    }
    c.holding = true, c.circle = circle;
  }
  // Round the last point, to whichever side it lies.
  const V3 mid = o.path.back();
  const double dx = mid.x - c.p.x, dz = mid.z - c.p.z, off = std::max(1., std::hypot(dx, dz)), wide = std::max(1., c.circle);
  const double side = c.v.z * dx - c.v.x * dz >= 0 ? 1 : -1;  // 1: it lies to the left
  const double want = std::atan2(dx, dz) - side * (M_PI / 2 - std::atan(1.5 * (off - wide) / wide));
  return side * over / wide + kTurn * wrapped(want - way);
}

double height_wanted(const Craft& c) {
  double y = c.order.height;
  if (!c.order.path.empty() && !std::isnan(c.order.path[c.leg].y)) y = c.order.path[c.leg].y;
  return std::max(y, c.floor);
}

// The least height that clears what lies within 15 s ahead.
double floor_ahead(const Craft& c, const Air& air) {
  const double far = 15 * std::hypot(c.v.x, c.v.z);
  const int n = std::max(1, int(far / 20));
  double y = -1e9;
  for (int i = 0; i <= n; ++i) y = std::max(y, air.top(c.p.x + c.v.x * 15 * i / n, c.p.z + c.v.z * 15 * i / n));
  return y + c.order.clearance;
}

void roll_out(Craft& c, const craft::Model& model, const Air& air, double dt) {
  const Airframe& f = c.frame;
  const V3 ahead{std::sin(c.runway), 0, std::cos(c.runway)}, wind = air.wind(c.p.x, c.p.y, c.p.z);
  const double weight = f.mass * air.gravity, rho = air.rho(c.p.y), over = dot(c.v, ahead);
  c.airspeed = std::max(0., over - dot(wind, ahead));
  const double q = .5 * rho * c.airspeed * c.airspeed;
  // Flat on its wheels until it is fast enough, then the nose comes up.
  if (c.airspeed > 1.1 * stall(f, air.gravity, rho, 1)) c.incidence = std::min(kLift, c.incidence + kRotate * dt);
  const double lift = std::min(carried(c, q, weight), q * f.area * (kFlapLift + f.slope() * c.incidence) / weight) * weight;
  c.throttle = f.thrust > 0 ? f.burner / f.thrust : 0;
  const double rise = (air.ground(c.p.x + ahead.x, c.p.z + ahead.z) - air.ground(c.p.x - ahead.x, c.p.z - ahead.z)) / 2;
  const double push = thinned(f.burner, rho) - drag(c, q, lift) - kRolling * std::max(0., weight - lift) - weight * rise / std::hypot(1, rise);
  const double now = std::max(0., over + push / f.mass * dt);
  c.v = ahead * now, c.p = c.p + c.v * dt;
  c.yaw = c.runway, c.pitch = c.incidence, c.roll = c.bank = c.bank_rate = 0, c.load = lift / weight;
  c.p.y = standing(c, model, air);
  if (touches(c, model, air)) crash(c);
  else if (lift >= weight) c.state = Craft::Leaving;
}

void fly(Craft& c, const craft::Model& model, const Air& air, double dt) {
  const Airframe& f = c.frame;
  const V3 wind = air.wind(c.p.x, c.p.y, c.p.z);
  V3 through = c.v - wind;
  const double fast = std::max(1., len(through));
  c.airspeed = fast;
  const V3 way = through * (1 / fast);
  const double weight = f.mass * air.gravity, rho = air.rho(c.p.y), q = .5 * rho * fast * fast;
  const double most = std::min(f.load, .95 * carried(c, q, weight)), slowest = 1.2 * stall(f, air.gravity, rho, c.gear);
  const double want = std::max(c.order.speed, slowest);

  // Bank: as steep as the turn needs, and no steeper than the wings can carry.
  double steep = c.order.bank;
  if (most < 1.1) steep = 0;
  else steep = std::min(steep, std::acos(clamp(1 / (.9 * most), 0, 1)));
  double tilt = 0;
  if (c.state == Craft::Flying) {
    const double limit = air.gravity * std::tan(.9 * c.order.bank), over = std::hypot(c.v.x, c.v.z);
    tilt = clamp(-std::atan(over * course(c, limit, len(wind)) / air.gravity), -steep, steep);
  }
  const double rate = clamp(2.5 * (tilt - c.bank), -f.roll_rate, f.roll_rate);
  c.bank_rate += (rate - c.bank_rate) * std::min(1., 6 * dt), c.bank += c.bank_rate * dt;

  // Path: towards the height wanted, no steeper than the thrust can hold.
  const bool lit = c.state == Craft::Leaving || fast < .8 * want;
  const double pull = thinned(lit ? f.burner : f.thrust, rho), held = drag(c, q, c.load * weight);
  const double reserve = (.95 * pull - held) / weight, slow = clamp((fast - slowest) / (.1 * slowest), 0, 1);
  const double off = height_wanted(c) - c.p.y;
  double up = std::copysign(std::min(kClimb * std::fabs(off), std::sqrt(2 * kEase * std::fabs(off))), off);
  if (c.state == Craft::Leaving) up = 1e3;
  const double steepest = std::min(std::sin(f.climb), std::max(0., reserve)) * (.3 + .7 * slow);
  const double path = std::asin(clamp(up / fast, -std::sin(f.climb), steepest)), now = std::asin(clamp(way.y, -1, 1));
  const double load = clamp((std::cos(now) + clamp(fast * kNose * (path - now) / air.gravity, -.6, .6)) / std::max(.2, std::cos(c.bank)), -.5, most);
  c.load += (load - c.load) * std::min(1., 4 * dt);
  c.load = std::min(c.load, carried(c, q, weight));

  const double gain = clamp(.4 * (want - fast), -4, 6);
  const double full = std::max(1., thinned(f.thrust, rho)), asked = clamp(held + weight * way.y + f.mass * gain, 0, pull) / full;
  c.throttle += (asked - c.throttle) * std::min(1., dt / kSpool);
  const double thrust = c.throttle * full;

  V3 right = cross(way, {0, 1, 0});
  right = right * (1 / std::max(1e-6, len(right)));
  const V3 above = cross(right, way), lifted = above * std::cos(c.bank) + right * std::sin(c.bank);
  const V3 force = way * (thrust - held) + lifted * (c.load * weight) + V3{0, -weight, 0};
  c.v = c.v + force * (dt / f.mass), c.p = c.p + c.v * dt;

  c.incidence = (c.load * weight / (q * f.area) - kFlapLift * c.gear) / f.slope();
  const double ci = std::cos(c.incidence), si = std::sin(c.incidence);
  face(c, way * ci + lifted * si, lifted * ci - way * si);

  const double clear = c.p.y - air.ground(c.p.x, c.p.z);
  if (c.state == Craft::Leaving && clear > 30 && fast > slowest) c.state = Craft::Flying;
  if (c.gear > 0 && clear > 10) c.gear = std::max(0., c.gear - dt / kDraw);
  if (clear > 50 && c.p.y > air.all.hi.y + 50) return;
  if (touches(c, model, air)) return crash(c);
  const double foot = c.gear > .5 ? standing(c, model, air) : air.top(c.p.x, c.p.z) - model.lo.y;
  if (c.p.y >= foot) return;
  c.p.y = foot;
  if (c.state != Craft::Leaving || air.top(c.p.x, c.p.z) > foot) {
    crash(c);
  } else if (c.v.y < 0) c.v.y = 0;
}

}  // namespace

bool touches(const Craft& c, const craft::Model& model, const Air& air) {
  if (air.walls.empty()) return false;
  const Rotation q = turned(c.yaw, c.pitch, c.roll);
  for (V3 at : {V3{}, V3{0, 0, model.hi.z}, V3{0, 0, model.lo.z}, V3{model.lo.x, 0, 0}, V3{model.hi.x, 0, 0}}) {
    const V3 p = c.p + q.rotate(at);
    const double top = air.top(p.x, p.z);
    if (top > air.ground(p.x, p.z) && p.y < top) return true;
  }
  return false;
}

// Its furthest points to all sides, wheels in.
Json outline_of(const Design& d) {
  Design bare = d;
  bare.values["gear"] = 0;
  const auto model = craft::cached(bare);
  const auto& p = model->mesh.positions;
  std::vector<size_t> far;
  for (int i = 0; i < 27; ++i) {
    if (i == 13) continue;
    const V3 way{i % 3 - 1., i / 3 % 3 - 1., i / 9 - 1.};
    size_t best = 0;
    double most = -1e9;
    for (size_t k = 0; k + 2 < p.size(); k += 3)
      if (const double at = dot(way, {p[k], p[k + 1], p[k + 2]}); at > most) most = at, best = k;
    if (std::find(far.begin(), far.end(), best) == far.end()) far.push_back(best);
  }
  Json out = Json::array();
  for (size_t k : far) out.push(Json::list<double>({p[k], p[k + 1], p[k + 2]}));
  return out;
}

const char* name_of(Craft::State s) {
  const char* const names[] = {"rolling", "leaving", "flying", "down"};
  return names[s];
}

std::shared_ptr<const craft::Model> Craft::model() const {
  Design d = design;
  d.values["gear"] = gear > .5 ? 1 : 0;
  return craft::cached(d);
}

void place(Craft& c, const Air& air, bool on_ground) {
  if (on_ground) {
    c.state = Craft::Rolling, c.gear = 1, c.runway = c.yaw, c.load = 0;
    c.p.y = standing(c, *c.model(), air);
    return;
  }
  const double rho = air.rho(c.p.y), speed = std::max(c.order.speed, 1.2 * stall(c.frame, air.gravity, rho, 0));
  c.airspeed = speed;
  c.v = V3{std::sin(c.yaw), 0, std::cos(c.yaw)} * speed + air.wind(c.p.x, c.p.y, c.p.z);
  c.throttle = drag(c, .5 * rho * speed * speed, c.frame.mass * air.gravity) / std::max(1., thinned(c.frame.thrust, rho));
  c.incidence = c.pitch = c.frame.mass * air.gravity / (.5 * rho * speed * speed * c.frame.area) / c.frame.slope();
}

void step(Craft& c, const Air& air, double dt) {
  if (c.state == Craft::Flying) c.floor = floor_ahead(c, air);
  const auto model = c.model();
  const int parts = std::max(1, int(std::ceil(dt / kStep - 1e-9)));
  for (int i = 0; i < parts && c.state != Craft::Down; ++i) c.state == Craft::Rolling ? roll_out(c, *model, air, dt / parts) : fly(c, *model, air, dt / parts);
}

}  // namespace tessera::flight
