// What pushes a body besides what it touches: water, wind, its sail and
// rudder, and forces that last.
#include "physics.hpp"

namespace tessera::physics {

V wind_at(const Air& air, V p, double ground) {
  // Slower near the ground than at the 10 m for which weather gives it.
  const double share = std::pow(clamp(p.y - ground, .5, 60) / 10, .14);
  if (air.wind) {
    const auto cell = [&](double v) { return size_t(clamp(std::round(v), 0, air.n - 1)); };
    const float* w = air.wind->cell(int(cell(p.z) * size_t(air.n) + cell(p.x)));
    return V{w[0], 0, w[1]} * share;
  }
  return {air.x * share, 0, air.z * share};
}

namespace {

constexpr double kAir = 1.2, kSea = 1000;  // kg/m3
constexpr double kStall = .25;             // sine of the angle at which a sail or a rudder stalls

// Along `way` with `drag` N at a speed of `speed` through what flows: as much
// as slows it over the step without turning it back.
void give(Body& b, V arm, V way, double force, double speed, double dt) {
  const V turn = cross(arm, way);
  const double gives = b.inverseMass + dot(turn, b.inertiaResponse(turn));
  b.kick(way * (force * dt / (1 + 2 * std::abs(force) / std::max(std::abs(speed), 1e-6) * dt * gives)), arm);
}

// Share of the greatest force across a thin blade that meets the flow at an angle with this sine.
double grip(double sine) { return 1.2 * clamp(sine / kStall, -1, 1); }

// The wind on the sides of the part `out` of a body, about its middle `at`.
V drag(const Body& b, V through, double out) {
  if (b.shape == Shape::Sphere) return through * (.5 * kAir * .47 * std::numbers::pi * b.half.x * b.half.x * out * length(through));
  const V h = b.shape == Shape::Capsule ? V{b.half.x, b.half.y + b.half.x, b.half.x} : b.half;
  const double area[] = {4 * h.y * h.z, 4 * h.x * h.z, 4 * h.x * h.y}, round = b.shape == Shape::Capsule ? .7 : 1.1;
  V f;
  for (int i = 0; i < 3; ++i) {
    const V axis = b.q.rotate(basis[i]);
    const double v = dot(through, axis);
    f = f + axis * (.5 * kAir * round * area[i] * out * v * std::abs(v));
  }
  return f;
}

void sail(Body& b, const Air& air, double ground, double light, double dt) {
  const int bow = b.half.x > b.half.z ? 0 : 2, port = bow ? 1 : -1;  // which way of `side` port lies
  const V arm = b.q.rotate(b.sail.at), fore = b.q.rotate(basis[bow]), side = b.q.rotate(basis[2 - bow]);
  // It meets the wind in the plane of the deck; what blows along the mast slips off, so that a ship that leans spills it.
  const V over = wind_at(air, b.p + arm, ground) - b.velocity - cross(b.spin, arm);
  const double ahead = dot(over, fore), across = dot(over, side), v = std::hypot(ahead, across);
  if (v < 1e-3) return;
  const double from = std::atan2(std::abs(across), -ahead);  // the angle off the bow the wind comes from
  // Set for the most drive: at the edge of the stall, or square before the wind.
  const double boom = b.sail.trim >= 0 ? b.sail.trim : clamp(std::max(from - std::asin(kStall), from / 2), 0, std::numbers::pi / 2);
  b.sail.boom = std::copysign(boom, across * port);
  const double met = std::sin(from - boom), q = .5 * kAir * b.sail.area * v * v * light;
  if (met > 0) {  // else it flaps
    const V way = fore * std::sin(boom) + side * (std::copysign(std::cos(boom), across));
    give(b, arm, way, q * grip(met), v, dt);
  }
  give(b, arm, (fore * ahead + side * across) * (1 / v), q * .15, v, dt);
}

void rudder(Body& b, V flow, double wet, double light, double dt) {
  const int bow = b.half.x > b.half.z ? 0 : 2;
  const V arm = b.q.rotate(b.rudder.at), fore = b.q.rotate(basis[bow]), up = b.q.rotate(basis[1]), left = cross(up, fore);
  const V over = b.velocity + cross(b.spin, arm) - flow;
  const double c = std::cos(b.rudder.angle), s = std::sin(b.rudder.angle);
  const V blade = fore * c - left * s, face = left * c + fore * s;  // turned to port it swings its front edge to starboard
  const double along = dot(over, blade), across = dot(over, face), v = std::hypot(along, across);
  if (v < 1e-3) return;
  give(b, arm, face * -std::copysign(1., across), .5 * kSea * b.rudder.area * wet * light * v * v * std::abs(grip(across / v)), v, dt);
}

}  // namespace

Air air_of(const Context& ctx) {
  Air air;
  const Channel* c = ctx.find("weather.wind");
  if (c && c->comps == 2) air.wind = c, air.n = ctx.n;
  auto it = ctx.records.find("weather.state");
  if (it == ctx.records.end()) return air;
  const double speed = it->second.num("wind_speed", 0), to = it->second.num("wind_dir", 0);
  air.x = speed * std::cos(to), air.z = speed * std::sin(to);
  return air;
}

void strive(Body& b, double dt) {
  if (std::abs(b.velocity.y) > 1.5) return;  // it falls
  const double x = b.go.x-b.velocity.x, z = b.go.z-b.velocity.z, more = std::hypot(x,z), share = more > 1e-9 ? std::min(1.,5*dt/more) : 0;
  b.velocity.x += x*share, b.velocity.z += z*share;
  b.spin = b.spin+(b.turn-b.spin)*(1-std::exp(-12*dt));
}

bool push(const Context& ctx, const WaterSurface& top, const Air& air, Body& b, double gravity, double dt) {
  const bool at_rest = b.sleeping();
  const Afloat in = water(ctx, top, b, gravity, dt);
  const double ground = ctx.height(b.p.x, b.p.z), out = 1 - in.wet;
  V dry = b.p, blow;
  if (out > 1e-3) {
    if (in.wet > 0) dry = b.p + (b.p - in.middle) * (in.wet / out);
    blow = wind_at(air, dry, ground) - b.velocity - cross(b.spin, dry - b.p);
  }
  if (at_rest && in.wet <= 0) {
    // What lies still on the ground stays until the push nears what holds it.
    const double weight = gravity / b.inverseMass;
    V sum = drag(b, blow, out);
    for (const Force& f : b.forces) sum = sum + (f.turns ? b.q.rotate(f.newton) : f.newton);
    if (b.sail.area > 0) sum = sum + (blow * (.6 * kAir * b.sail.area * length(blow)));
    const bool rolls = b.shape == Shape::Sphere || b.shape == Shape::Capsule;
    const double tall = std::max(b.extent({0, 1, 0}), b.sail.area > 0 ? b.sail.at.y : 0.), wide = std::min({b.half.x, b.half.y, b.half.z});
    const double level = std::hypot(sum.x, sum.z), holds = .5 * std::min(rolls ? .04 : b.mat.friction, rolls ? 1. : wide / tall) * std::max(0., weight - sum.y);
    if (level < holds) return false;
  }
  const V was = b.velocity, spun = b.spin;
  // Afloat, a push has to move the water about the body too.
  const double light = 1 / (1 + .5 * kSea * in.wet * b.volume * b.inverseMass);
  if (out > 1e-3)
    if (const V f = drag(b, blow, out); length(f) > 0) give(b, dry - b.p, f * (1 / length(f)), length(f) * light, length(blow), dt);
  if (b.aboard > 0) b.kick({0, -kSea * gravity * b.aboard * dt, 0}, b.q.rotate(b.pool));
  if (b.sail.area > 0) sail(b, air, ground, light, dt);
  for (const Force& f : b.forces) b.kick((f.turns ? b.q.rotate(f.newton) : f.newton) * (light * dt), f.turns ? b.q.rotate(f.at) : f.at);
  b.urge = std::hypot(b.velocity.x - was.x, b.velocity.z - was.z) / dt;
  if (b.rudder.area > 0 && in.wet > 0) rudder(b, in.flow, in.wet, light, dt);
  return in.wet > 0 || length(b.velocity - was) + length(b.spin - spun) > 1e-7 * dt;
}

}  // namespace tessera::physics
