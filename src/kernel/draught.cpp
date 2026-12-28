#include "tessera/kernel/draught.hpp"

#include <algorithm>
#include <cmath>

#include "tessera/kernel/solid.hpp"

namespace tessera {
namespace {
const Json& state_of(const Context& ctx) {
  static const Json none;
  const auto it = ctx.records.find("weather.state");
  return it == ctx.records.end() ? none : it->second;
}
}  // namespace

Draught::Draught(const Context& ctx) : gusts_(state_of(ctx)) {
  const Json& w = state_of(ctx);
  if (!w.is_object()) return;
  const double speed = w.num("wind_speed", 0), to = w.num("wind_dir", 0);
  mean_ = {speed * std::cos(to), 0, speed * std::sin(to)};
}

void Draught::add(V3 p, V3 v, double r, double tall, int id) {
  const double speed = len(v);
  if (speed < .05 || !(r > 0)) return;
  movers_.push_back({p, v, v * (1 / speed), speed, r, std::max(0., tall - r), id});
}

Draught Draught::about(V3 lo, V3 hi, int but, int nor) const {
  Draught out = *this;
  std::erase_if(out.movers_, [&](const Mover& m) {
    if (m.id && (m.id == but || m.id == nor)) return true;
    const double far = reach_of(m);
    return m.p.x + far < lo.x || m.p.x - far > hi.x || m.p.y + m.tall + far < lo.y || m.p.y - m.tall - far > hi.y || m.p.z + far < lo.z || m.p.z - far > hi.z;
  });
  return out;
}

void Draught::people(const Context& ctx) {
  for (const Living& l : persons(ctx)) add(l.solid.p, l.velocity, l.solid.half.x, l.solid.half.y + l.solid.half.x);
  for (const Living& l : animals(ctx)) add(l.solid.p, l.velocity, std::min(l.solid.half.x, l.solid.half.z), l.solid.half.y);
}

V3 Draught::wind(V3 p) const {
  if (dot(mean_, mean_) <= 0) return {};
  return mean_ * gusts_.wind(p.x, p.z);
}

// What stands much taller than it is wide stirs the air as an upright post
// does: farther to the sides than a ball, and behind it longer.
bool Draught::post(const Mover& m) { return m.tall > 1.5 * m.r; }
double Draught::reach_of(const Mover& m) { return (post(m) ? 22 : 14) * m.r; }

V3 Draught::wakes(V3 p) const {
  V3 sum;
  for (const Mover& m : movers_) {
    V3 o = p - m.p;
    o.y -= std::clamp(o.y, -m.tall, m.tall);  // as from the nearest part of its height
    const double along = dot(o, m.way);
    const V3 side = o - m.way * along;
    const double off = len(side), far = len(o), reach = reach_of(m);
    if (far > reach) continue;
    if (post(m)) {
      // Round it, as round a cylinder.
      const V3 out = far > 1e-9 ? o * (1 / far) : m.way;
      const double d = std::max(far, m.r), fades = 1 - far / reach;
      sum = sum + (out * (2 * dot(m.way, out)) - m.way) * (m.speed * m.r * m.r / (d * d) * fades);
      if (along >= 0) continue;
      const double back = -along, wide = m.r * (1 + .5 * std::sqrt(back / m.r)), core = std::exp(-off * off / (wide * wide));
      const double left = .8 * std::sqrt(m.r / wide) * (1 - std::exp(-back / m.r * 2)) * fades * core;
      // Whirls come off its sides by turns, one pair for every ten of its radii.
      const V3 across = unit(cross(m.way, {0, 1, 0}) + V3{1e-9, 0, 0});
      sum = sum + m.way * (m.speed * left) + across * (.45 * m.speed * left * std::sin(2 * M_PI * back / (10 * m.r)));
      continue;
    }
    // Round it, as round a ball: ahead away from it, at its sides back past it.
    const double d = std::max(far, m.r), third = m.r * m.r * m.r / (2 * d * d * d);
    const V3 out = far > 1e-9 ? o * (1 / far) : m.way;
    sum = sum + (out * (3 * dot(m.way, out)) - m.way) * (m.speed * third);
    if (along < 0) {
      // Behind it the air follows, slower the farther it is left behind.
      const double back = -along, wide = m.r * (1 + .22 * back / m.r), core = std::exp(-off * off / (wide * wide));
      const double left = .8 * m.r * m.r / (wide * wide) * (1 - std::exp(-back / m.r * 2)) * (1 - back / reach);
      sum = sum + m.way * (m.speed * left * core);
    }
  }
  return sum;
}

}  // namespace tessera
