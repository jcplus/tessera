// What ties bodies to each other or to the world in the built-in solver.
#include "physics.hpp"

#ifndef TESSERA_WITH_JOLT
namespace tessera::physics {
namespace {

// A symmetric 3x3 matrix, enough to turn a wanted motion into the push that gives it.
struct Square {
  V x, y, z;  // rows
  V solve(V r) const {
    const V a = cross(y, z), b = cross(z, x), c = cross(x, y);
    const double det = dot(x, a);
    if (std::abs(det) < 1e-30) return {};
    return (a * r.x + b * r.y + c * r.z) * (1 / det);
  }
};

// How two bodies give way at a place to a unit push along each axis, or to a unit turn.
Square gives_at(const Body& a, V ra, const Body& b, V rb) {
  const auto along = [&](V n) {
    return n * (a.inverseMass + b.inverseMass) + cross(a.inertiaResponse(cross(ra, n)), ra) + cross(b.inertiaResponse(cross(rb, n)), rb);
  };
  return {along(basis[0]), along(basis[1]), along(basis[2])};
}

void shift(Body& b, V push, V arm) {
  if (b.pinned || !b.id) return;
  b.p = b.p + push * b.inverseMass;
  b.q.advance(b.inertiaResponse(cross(arm, push)), 1);
}
void twist(Body& b, V turn, double way) {
  if (!b.pinned && b.id) b.q.advance(b.inertiaResponse(turn) * way, 1);
}

}  // namespace

std::vector<Joint> joints_of(const Context& ctx, const Bodies& bodies) {
  std::vector<Joint> out;
  std::map<int, int> at;
  for (size_t i = 0; i < bodies.size(); ++i) at[bodies[i].id] = int(i);
  for (const Json& j : ctx.record(joints).items()) {
    const std::string type = j.text("type", "");
    Joint o;
    o.kind = type == "fixed" ? Joint::Fixed : type == "hinge" ? Joint::Hinge : type == "distance" ? Joint::Distance : type == "rope" ? Joint::Rope : Joint::Point;
    const auto a = at.find(j.integer("a", 0)), b = at.find(j.integer("b", 0));
    if (a == at.end() || (j.integer("b", 0) && b == at.end())) throw Error("invalid constraint bodies");
    o.a = a->second, o.b = j.integer("b", 0) ? b->second : -1;
    o.pa = vectorArg(j.get("pa")), o.pb = vectorArg(j.get("pb")), o.length = j.num("length", 0);
    if (j.has("xa")) o.xa = vectorArg(j.get("xa")), o.xb = vectorArg(j.get("xb")), o.ya = vectorArg(j.get("ya")), o.yb = vectorArg(j.get("yb"));
    out.push_back(o);
  }
  return out;
}

void hold(const Joint& j, Body& a, Body& b) {
  if (j.kind == Joint::Fixed || j.kind == Joint::Hinge) {
    // First the way they are turned, as it moves the anchors.
    const V xa = a.q.rotate(j.xa), xb = b.q.rotate(j.xb);
    const V wrong = j.kind == Joint::Hinge ? cross(xa, xb) : (cross(xa, xb) + cross(a.q.rotate(j.ya), b.q.rotate(j.yb)) + cross(a.q.rotate(cross(j.xa, j.ya)), b.q.rotate(cross(j.xb, j.yb)))) * .5;
    if (j.kind == Joint::Fixed) {
      const auto along = [&](V n) { return a.inertiaResponse(n) + b.inertiaResponse(n); };
      const Square gives{along(basis[0]), along(basis[1]), along(basis[2])};
      const V turn = gives.solve(wrong), stop = gives.solve(b.spin - a.spin);
      twist(a, turn, 1), twist(b, turn, -1);
      a.spin = a.spin + a.inertiaResponse(stop), b.spin = b.spin - b.inertiaResponse(stop);
    } else {
      const V u = unit(cross(xa, std::abs(xa.y) < .9 ? basis[1] : basis[0]));
      for (V t : {u, cross(xa, u)}) {
        const double gives = dot(t, a.inertiaResponse(t) + b.inertiaResponse(t));
        if (gives < 1e-30) continue;
        const V turn = t * (dot(wrong, t) / gives), stop = t * (dot(b.spin - a.spin, t) / gives);
        twist(a, turn, 1), twist(b, turn, -1);
        a.spin = a.spin + a.inertiaResponse(stop), b.spin = b.spin - b.inertiaResponse(stop);
      }
    }
  }
  const V ra = a.q.rotate(j.pa), rb = b.q.rotate(j.pb), apart = b.p + rb - a.p - ra;
  const V closing = b.velocity + cross(b.spin, rb) - a.velocity - cross(a.spin, ra);
  if (j.kind == Joint::Distance || j.kind == Joint::Rope) {
    const double far = length(apart), over = far - j.length;
    if (far < 1e-9 || (j.kind == Joint::Rope && over <= 0)) return;
    const V n = apart * (1 / far), ta = cross(ra, n), tb = cross(rb, n);
    const double gives = a.inverseMass + b.inverseMass + dot(ta, a.inertiaResponse(ta)) + dot(tb, b.inertiaResponse(tb));
    if (gives < 1e-30) return;
    const double speed = dot(closing, n);
    // A rope pulls and never pushes.
    if (j.kind == Joint::Distance || speed > 0) a.kick(n * (speed / gives), ra), b.kick(n * (-speed / gives), rb);
    shift(a, n * (over / gives), ra), shift(b, n * (-over / gives), rb);
    return;
  }
  const Square gives = gives_at(a, ra, b, rb);
  const V stop = gives.solve(closing), push = gives.solve(apart);
  a.kick(stop, ra), b.kick(stop * -1, rb);
  shift(a, push, ra), shift(b, push * -1, rb);
}

}  // namespace tessera::physics
#endif
