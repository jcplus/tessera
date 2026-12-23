// Air, wings and engines: what carries a craft and what holds it back.
#include <algorithm>
#include <cmath>

#include "flight.hpp"

namespace tessera::flight {

double Airframe::slope() const {
  const double a = aspect();
  return 2 * M_PI * a / (2 + std::sqrt(4 + a * a));
}

Airframe airframe_of(const Design& d, const Json& changes) {
  constexpr double kDeg = M_PI / 180;
  Airframe a;
  double length, span;  // of the craft the numbers belong to
  if (d.type == "fighter") a = {16770, 37.16, 0, 98000, 158000, .022, .75, 1.3, 7.5, 120 * kDeg, 180, 60 * kDeg, 25 * kDeg}, length = 17.6, span = 12.8;
  else if (d.type == "flying_wing") a = {20000, 100, 0, 79000, 79000, .012, .85, 1, 3, 40 * kDeg, 140, 40 * kDeg, 12 * kDeg}, length = 17.9, span = 24.2;
  else throw Error("a " + d.type + " does not fly by itself (fighter, flying_wing)");
  a.span = d.get("span");
  // Another size keeps the weight on each square metre and the thrust for each kilogram.
  const double share = d.get("length") * a.span / (length * span);
  a.area *= share, a.mass *= share, a.thrust *= share, a.burner *= share;
  if (changes.is_null()) return a;
  if (!changes.is_object()) throw Error("airframe must be an object");
  struct Entry {
    const char* name;
    double* to;
    double lo, hi, unit;
  };
  for (const Entry& e : {Entry{"mass", &a.mass, 1, 1e6, 1}, {"wing_area", &a.area, .1, 1e4, 1}, {"thrust", &a.thrust, 0, 1e7, 1}, {"burner", &a.burner, 0, 1e7, 1}, {"drag", &a.drag, .002, .5, 1},
                         {"efficiency", &a.efficiency, .2, 1, 1}, {"lift", &a.lift, .2, 4, 1}, {"load", &a.load, 1.2, 12, 1}, {"roll_rate", &a.roll_rate, 1, 720, kDeg}, {"climb", &a.climb, 1, 60, kDeg}}) {
    if (!changes.has(e.name)) continue;
    const double v = changes.num(e.name, 0);
    if (!(v >= e.lo && v <= e.hi)) throw Error(std::string(e.name) + " is out of range");
    *e.to = v * e.unit;
  }
  a.burner = std::max(a.burner, a.thrust);
  return a;
}

Json told(const Airframe& a) {
  constexpr double kDeg = M_PI / 180;
  Json o = Json::object();
  o["mass"] = a.mass, o["wing_area"] = a.area, o["span"] = a.span, o["thrust"] = a.thrust, o["burner"] = a.burner, o["drag"] = a.drag;
  o["efficiency"] = a.efficiency, o["lift"] = a.lift, o["load"] = a.load, o["roll_rate"] = a.roll_rate / kDeg, o["climb"] = a.climb / kDeg;
  return o;
}

double density(double h) {
  h = clamp(h, -5000, 80000);
  if (h <= 11000) return 1.225 * std::pow(1 - 2.25577e-5 * h, 4.2559);
  return .36391 * std::exp(-(h - 11000) / 6341.6);
}
double thinned(double thrust, double rho) { return thrust * std::pow(rho / 1.225, .8); }

double stall(const Airframe& a, double gravity, double rho, double flaps) {
  return std::sqrt(2 * a.mass * gravity / (rho * a.area * (a.lift + kFlapMost * flaps)));
}

Air::Air(const Context& c) : ctx(c), gusts(c.records.count("weather.state") ? c.records.at("weather.state") : Json()) {
  for (const Obstacle& o : buildings(c)) {
    const Bounds b{o.solid.least(), o.solid.most()};
    all.add(b);
    walls.push_back(b);
  }
  if (auto it = c.records.find("weather.state"); it != c.records.end() && it->second.get("wind").size() == 2)
    for (size_t i = 0; i < 2; ++i) even[i] = it->second.get("wind")[i].number();
  if (auto it = c.records.find("planet.state"); it != c.records.end()) gravity = it->second.num("gravity", 9.81), sea = it->second.num("elevation", 0);
}

// Near the ground the wind goes round hills and houses; higher up it is even
// and stronger, up to where the ground is no longer felt, and gusts fade.
V3 Air::wind(double x, double y, double z) const {
  const double up = std::max(0., y - ctx.height(x, z)), free = eased(up / 100);
  double w[2] = {even[0], even[1]};
  const Channel* near = ctx.find("weather.wind");
  if (near && near->comps == 2 && x >= 0 && z >= 0 && x <= ctx.n - 1 && z <= ctx.n - 1)
    for (int i = 0; i < 2; ++i) w[i] = near->cell(ctx.index(x, z))[i] * (1 - free) + even[i] * free;
  const double by = std::pow(clamp(up, 1, 600) / 10, 1. / 7) * (1 + (gusts.wind(x, z) - 1) * (1 - .85 * free));
  return {w[0] * by, 0, w[1] * by};
}

double Air::ground(double x, double z) const { return ctx.height(x, z) + std::max(0., ctx.depth(x, z)); }

double Air::top(double x, double z) const {
  double y = ground(x, z);
  if (x < all.lo.x || x > all.hi.x || z < all.lo.z || z > all.hi.z || y >= all.hi.y) return y;
  for (const Bounds& b : walls)
    if (x > b.lo.x && x < b.hi.x && z > b.lo.z && z < b.hi.z) y = std::max(y, b.hi.y);
  return y;
}

}  // namespace tessera::flight
