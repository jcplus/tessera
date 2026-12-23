// Ropes, cables and trailing threads: rows of points that keep their distance,
// hang by their weight, stream in the wind and lie on what is in their way.
#include "physics.hpp"

namespace tessera::physics {
namespace {

constexpr double kAir = 1.2, kSea = 1000;  // kg/m3
constexpr int kMost = 4096;                // points of all ropes together

Json xyz(V v) { return Json::list<double>({v.x, v.y, v.z}); }

const Body* named(const Bodies& bodies, int id) {
  for (const Body& b : bodies)
    if (b.id == id) return &b;
  return nullptr;
}

// Where an end is tied; false for one that hangs free.
bool tied(const Rope::End& e, const Bodies& bodies, V& at) {
  if (!e.held) return false;
  if (!e.body) return at = e.at, true;
  const Body* b = named(bodies, e.body);
  if (!b) return false;
  return at = b->p + b->q.rotate(e.at), true;
}

// Moves a point out of a solid by the shortest way.
void leave(const Solid& s, V& p, double r) {
  const V o = p - s.p;
  if (len(o) > s.boundRadius() + r) return;
  if (s.shape == Shape::Sphere || s.shape == Shape::Capsule) {
    const V axis = s.shape == Shape::Capsule ? s.q.rotate({0, 1, 0}) : V{}, on = axis * clamp(dot(o, axis), -s.half.y, s.half.y);
    const V out = s.shape == Shape::Capsule ? o - on : o;
    const double far = len(out), need = s.half.x + r;
    if (far < need && far > 1e-9) p = p + out * ((need - far) / far);
    return;
  }
  const V l = s.q.inv_rotate(o);
  double best = -INFINITY;
  V n;
  if (s.shape == Shape::Convex) {
    for (const HullFace& f : s.faces)
      if (const double d = dot(f.n, l - s.hull[f.a]) - r; d > best) best = d, n = f.n;
  } else {
    const double v[] = {l.x, l.y, l.z}, h[] = {s.half.x, s.half.y, s.half.z};
    for (int k = 0; k < 3; ++k)
      if (const double d = std::abs(v[k]) - h[k] - r; d > best) best = d, n = basis[k] * (v[k] < 0 ? -1. : 1.);
  }
  if (best < 0) p = p - s.q.rotate(n) * best;
}

// Brings every length back to its own, all at once: a chain is a tridiagonal system.
void draw_in(std::vector<V>& p, const std::vector<double>& gives, double each) {
  const size_t n = p.size() - 1;
  static thread_local std::vector<V> way;
  static thread_local std::vector<double> diagonal, beside, wanted;
  way.resize(n), diagonal.resize(n), beside.resize(n), wanted.resize(n);
  for (int round = 0; round < 2; ++round) {
    for (size_t i = 0; i < n; ++i) {
      const V d = p[i + 1] - p[i];
      const double l = std::max(1e-9, len(d));
      way[i] = d * (1 / l), wanted[i] = l - each;
      diagonal[i] = (gives[i] + gives[i + 1]) * 1.0005;  // a little slack where both ends pull harder than it is long
      if (i) beside[i] = -gives[i] * dot(way[i], way[i - 1]);
    }
    for (size_t i = 1; i < n; ++i) {
      const double k = beside[i] / diagonal[i - 1];
      diagonal[i] -= k * beside[i], wanted[i] -= k * wanted[i - 1];
    }
    for (size_t i = n; i-- > 0;) {
      if (i + 1 < n) wanted[i] -= beside[i + 1] * wanted[i + 1];
      wanted[i] /= std::max(1e-9, diagonal[i]);
    }
    for (double& w : wanted) w = clamp(w, -each, each);
    for (size_t i = 0; i < n; ++i) p[i] = p[i] + way[i] * (wanted[i] * gives[i]), p[i + 1] = p[i + 1] - way[i] * (wanted[i] * gives[i + 1]);
  }
  // Drawn almost straight that goes too far; pair by pair the rest comes right.
  const auto pair = [&](size_t i) {
    const V d = p[i + 1] - p[i];
    const double l = std::max(1e-9, len(d)), both = gives[i] + gives[i + 1];
    if (both <= 0) return;
    const V to = d * ((l - each) / (l * both));
    p[i] = p[i] + to * gives[i], p[i + 1] = p[i + 1] - to * gives[i + 1];
  };
  for (int round = 0; round < 6; ++round) {
    for (size_t i = 0; i < n; ++i) pair(i);
    for (size_t i = n; i-- > 0;) pair(i);
  }
}

}  // namespace

Json Rope::told() const {
  Json j = Json::object();
  j["id"] = id, j["a"] = a.held ? a.body : -1, j["b"] = b.held ? b.body : -1;
  j["length"] = length, j["radius"] = radius, j["weight"] = weight, j["color"] = int(color), j["points"] = int(p.size());
  if (joint) j["joint"] = joint;
  return j;
}

Rope make_rope(const Bodies& bodies, const std::vector<Rope>& others, const Json& args) {
  const auto within = [&](const char* what, double fallback, double least, double most) {
    const double v = args.num(what, fallback);
    if (!(v >= least && v <= most)) throw Error(std::string(what) + " of a rope is out of range");
    return v;
  };
  Rope r;
  // An end is tied to a body, to a place in the world, or to nothing.
  const auto end = [&](Rope::End& e, const char* body, const char* anchor) {
    const int id = args.integer(body, 0);
    const Body* on = id ? named(bodies, id) : nullptr;
    if (id && !on) throw Error("a rope is tied to an unknown body");
    e.held = on || args.has(anchor), e.body = id;
    const V at = args.has(anchor) ? vectorArg(args.get(anchor)) : on ? on->p : V{};
    e.at = on ? on->q.inv_rotate(at - on->p) : at;
    return at;
  };
  const V from = end(r.a, "a", "anchor"), to = end(r.b, "b", "anchor_b");
  if (!r.a.held) throw Error("a rope needs a or anchor");
  if (r.a.body && r.a.body == r.b.body) throw Error("a rope needs two different bodies");
  const double apart = r.b.held ? len(to - from) : 0;
  if (!r.b.held && !args.has("length")) throw Error("a rope with a free end needs length");
  r.length = within("length", apart, .05, 1000);
  if (apart > r.length * 1.0001) throw Error("a rope must reach from end to end");
  r.radius = within("radius", .02, .001, 1), r.weight = within("weight", 500 * std::numbers::pi * r.radius * r.radius, 1e-5, 1e4);
  const double color = within("color", 0x4a4238, 0, 0xffffff);
  r.color = uint32_t(color);
  const int parts = int(within("segments", clamp(std::ceil(r.length / std::max(.1, 6 * r.radius)), 4, 24), 1, 128));
  size_t all = size_t(parts) + 1;
  for (const Rope& o : others) all += o.p.size();
  if (all > size_t(kMost)) throw Error("too many points in ropes: at most 4096");
  V way = args.has("way") ? vectorArg(args.get("way")) : V{0, -1, 0};
  if (!(len(way) > 1e-9)) throw Error("way of a rope must not be zero");
  way = unit(way);
  // Laid out as a bow that has about its length; the first steps let it hang.
  const double sag = std::sqrt(std::max(0., r.length * r.length - apart * apart)) * .5;
  for (int i = 0; i <= parts; ++i) {
    const double t = double(i) / parts;
    r.p.push_back(r.b.held ? from + (to - from) * t + V{0, -sag * 4 * t * (1 - t), 0} : from + way * (r.length * t));
  }
  r.v.assign(r.p.size(), V{});
  return r;
}

bool swing(const Context& ctx, const WaterSurface& top, const Air& air, const Bodies& was, const Bodies& now, std::vector<Rope>& ropes, double dt) {
  if (ropes.empty()) return false;
  const double g = ctx.record("planet.state").num("gravity", 9.81);
  const Bodies walls = [&] {
    Bodies w = standing(buildings(ctx));
    for (Body& b : standing(boulders(ctx))) w.push_back(std::move(b));
    return w;
  }();
  const int steps = std::clamp(int(std::ceil(dt * 90)), 1, 1600);
  const double h = dt / steps;
  const bool land = ctx.find("terrain.height") != nullptr;
  bool moved = false;
  for (Rope& r : ropes) {
    const size_t n = r.p.size();
    const double each = r.length / double(n - 1);
    V a0, a1, b0, b1;
    const bool a = tied(r.a, now, a1), b = tied(r.b, now, b1);
    if (!tied(r.a, was, a0)) a0 = a1;
    if (!tied(r.b, was, b0)) b0 = b1;
    r.a.held = a, r.b.held = b;
    std::vector<double> gives(n, 1);
    if (a) gives[0] = 0;
    if (b) gives[n - 1] = 0;
    // What is near enough to be met; what it is tied to does not stop it.
    std::vector<const Solid*> near;
    V middle;
    for (V p : r.p) middle = middle + p * (1. / double(n));
    const auto gather = [&](const Bodies& all) {
      for (const Body& s : all)
        if ((!s.id || (s.id != r.a.body && s.id != r.b.body)) && len(s.p - middle) < s.boundRadius() + r.length + 1) near.push_back(&s);
    };
    gather(now), gather(walls);
    const double bulk = std::numbers::pi * r.radius * r.radius, lift = kSea * bulk / r.weight;
    std::vector<V> old(n);
    // What streams past each point; it changes little within a twentieth of a second.
    struct Around { bool wet; V flow; };
    std::vector<Around> around(n);
    for (int step = 1; step <= steps; ++step) {
      const double t = double(step) / steps;
      old = r.p;
      for (size_t i = 0; i < n; ++i) {
        V& p = r.p[i];
        V& v = r.v[i];
        if (gives[i] == 0) {
          p = i ? b0 + (b1 - b0) * t : a0 + (a1 - a0) * t;
          continue;
        }
        const V run = unit(r.p[std::min(i + 1, n - 1)] - old[i ? i - 1 : 0]);
        if (step % 4 == 1) {
          const auto sea = top.past(p.x, p.z);
          const double ground = ctx.height(p.x, p.z);
          const bool wet = sea.sheets && p.y < sea.y && sea.y > ground + .02;
          around[i] = {wet, wet ? V{} : wind_at(air, p, ground)};
        }
        const auto [wet, flow] = around[i];
        v = v + V{0, -g * (wet ? 1 - lift : 1) * h, 0};
        // What flows across it takes it along, and along it hardly.
        const V past = flow - v, across = past - run * dot(past, run);
        const double k = .5 * (wet ? kSea : kAir) * 1.1 * 2 * r.radius / r.weight * h;
        v = v + across * (k * len(across) / (1 + k * len(across))) + (past - across) * (k * .02 * len(past) / (1 + k * .02 * len(past)));
        v = v * std::exp(-.12 * h);
        p = p + v * h;
      }
      draw_in(r.p, gives, each);
      for (size_t i = 0; i < n; ++i) {
        if (gives[i] == 0) continue;
        V& p = r.p[i];
        const V free = p;
        for (const Solid* s : near) leave(*s, p, r.radius);
        if (land)
          if (const double ground = ctx.height(p.x, p.z); p.y < ground + r.radius) {
            // Out of the slope the short way: a steep wall holds it off, it does not lift it.
            const double e = .25;
            const V up = unit(V{ctx.height(p.x - e, p.z) - ctx.height(p.x + e, p.z), 2 * e, ctx.height(p.x, p.z - e) - ctx.height(p.x, p.z + e)});
            p = p + up * ((ground - p.y) * up.y + r.radius);
          }
        r.v[i] = (p - old[i]) * (1 / h);
        if (const V off = p - free; len(off) > 1e-9) {
          // It rubs on what it lies on.
          const V up = unit(off), slip = r.v[i] - up * dot(r.v[i], up);
          r.v[i] = slip * std::exp(-12 * h) + up * std::max(0., std::min(dot(r.v[i], up), 0.));
        }
        moved = moved || len(r.v[i]) > .002;
      }
    }
  }
  return moved;
}

void presentRopes(const std::vector<Rope>& ropes, Scene& scene) {
  if (ropes.empty()) return;
  MeshBuilder mesh;
  for (const Rope& r : ropes) {
    const int sides = r.radius > .05 ? 10 : 6, n = int(r.p.size());
    const uint32_t first = uint32_t(mesh.m.positions.size() / 3);
    double color[3];
    MeshBuilder::rgb(r.color, 1, color);
    V side = unit(cross(r.p[1] - r.p[0], std::abs(unit(r.p[1] - r.p[0]).y) < .9 ? basis[1] : basis[0]));
    for (int i = 0; i < n; ++i) {
      const V run = unit(r.p[size_t(std::min(i + 1, n - 1))] - r.p[size_t(std::max(i - 1, 0))]);
      side = unit(side - run * dot(side, run));  // carried along, so that it does not twist
      const V other = cross(run, side);
      for (int k = 0; k < sides; ++k) {
        const double a = k * 2 * std::numbers::pi / sides;
        const V p = r.p[size_t(i)] + (side * std::cos(a) + other * std::sin(a)) * r.radius;
        mesh.vertex(p.x, p.y, p.z, color);
        mesh.m.materials.insert(mesh.m.materials.end(), {.85f, 0, .1f, .2f});
        if (i + 1 == n) continue;
        const uint32_t u = first + uint32_t(i * sides + k), w = first + uint32_t(i * sides + (k + 1) % sides), s = uint32_t(sides);
        mesh.m.indices.insert(mesh.m.indices.end(), {u, w, w + s, u, w + s, u + s});
      }
    }
    for (int k = 1; k + 1 < sides; ++k) {
      const uint32_t last = first + uint32_t((n - 1) * sides);
      mesh.m.indices.insert(mesh.m.indices.end(), {first, first + uint32_t(k) + 1, first + uint32_t(k), last, last + uint32_t(k), last + uint32_t(k) + 1});
    }
  }
  scene.add(mesh.done("physics.ropes"));
}

Json save_ropes(const std::vector<Rope>& ropes) {
  Json all = Json::array();
  for (const Rope& r : ropes) {
    Json j = r.told();
    j["pa"] = xyz(r.a.at), j["pb"] = xyz(r.b.at);
    std::vector<double> rows;
    for (size_t i = 0; i < r.p.size(); ++i) rows.insert(rows.end(), {r.p[i].x, r.p[i].y, r.p[i].z, r.v[i].x, r.v[i].y, r.v[i].z});
    j["at"] = Json::list(rows);
    all.push(std::move(j));
  }
  return all;
}

std::vector<Rope> load_ropes(const Json& all) {
  std::vector<Rope> out;
  for (const Json& j : all.items()) {
    Rope r;
    r.id = j.integer("id", 0), r.joint = j.integer("joint", 0);
    const auto end = [&](Rope::End& e, const char* body, const char* at) { e.body = std::max(0, j.integer(body, -1)), e.held = j.integer(body, -1) >= 0, e.at = vectorArg(j.get(at)); };
    end(r.a, "a", "pa"), end(r.b, "b", "pb");
    r.length = j.num("length", 1), r.radius = j.num("radius", .02), r.weight = j.num("weight", 1), r.color = uint32_t(j.num("color", 0));
    const Json& rows = j.get("at");
    for (size_t i = 0; i + 5 < rows.size(); i += 6) {
      const auto v = [&](size_t k) { return rows[i + k].number(); };
      r.p.push_back({v(0), v(1), v(2)}), r.v.push_back({v(3), v(4), v(5)});
    }
    if (r.p.size() < 2) throw Error("a saved rope has no points");
    out.push_back(std::move(r));
  }
  return out;
}

}  // namespace tessera::physics
