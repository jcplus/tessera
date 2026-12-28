// Closed shapes: hulls, rays, upright lines, and what of the world has one.
#include "tessera/kernel/solid.hpp"

#include <unordered_map>
#include <bit>
#include <limits>
#include <map>

namespace tessera {
namespace {
constexpr double kFar = std::numeric_limits<double>::infinity();
const V3 basis[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
using Shape = Solid::Shape;
}  // namespace

void Rotation::advance(V3 omega, double dt) {
  const double speed = len(omega);
  if (speed < 1e-12) return;
  const double angle = speed * dt * .5, c = std::cos(angle);
  const V3 axis = omega * (std::sin(angle) / speed), next = v * c + axis * w + cross(axis, v);
  w = w * c - dot(axis, v);
  const double norm = std::sqrt(dot(next, next) + w * w);
  v = next * (1 / norm), w /= norm;
}

Rotation turned(double yaw, double pitch, double roll) {
  const double cy = std::cos(yaw / 2), sy = std::sin(yaw / 2), cx = std::cos(pitch / 2), sx = -std::sin(pitch / 2), cz = std::cos(roll / 2), sz = std::sin(roll / 2);
  const V3 a{cy * sx, sy * cx, -sy * sx};
  const double w = cy * cx;
  return {{cz * a.x + sz * a.y, cz * a.y - sz * a.x, cz * a.z + sz * w}, cz * w - sz * a.z};
}

double Solid::extent(V3 normal) const {
  if (shape == Shape::Sphere) return half.x;
  if (shape == Shape::Capsule) return std::abs(dot(normal, q.rotate({0, 1, 0}))) * half.y + half.x;
  if (shape == Shape::Convex && !hull.empty()) {
    const V3 local = q.inv_rotate(normal);
    double best = 0;
    for (const V3& v : hull) best = std::max(best, dot(local, v));
    return best;
  }
  double r = 0;
  for (V3 e : basis) r += std::abs(dot(normal, q.rotate(e))) * dot(half, e);
  return r;
}

V3 Solid::least() const { return p - V3{extent({-1, 0, 0}), extent({0, -1, 0}), extent({0, 0, -1})}; }
V3 Solid::most() const { return p + V3{extent({1, 0, 0}), extent({0, 1, 0}), extent({0, 0, 1})}; }

double Solid::boundRadius() const {
  if (shape == Shape::Sphere) return half.x;
  if (shape == Shape::Capsule) return half.y + half.x;
  return len(half);
}

// Incremental 3D convex hull returning exact volume and recentering vertices at COM.
double build_hull(const std::vector<V3>& pts, std::vector<V3>& verts, std::vector<HullFace>& faces, V3& center, V3& half) {
  verts.clear();
  faces.clear();
  if (pts.size() < 4) return 0;
  // Find 4 non-coplanar seed points maximizing initial tetrahedron volume.
  int i0 = 0, i1 = -1, i2 = -1, i3 = -1;
  double best = 0;
  for (int i = 1; i < int(pts.size()); ++i) {
    double d = len(pts[i] - pts[i0]);
    if (d > best) best = d, i1 = i;
  }
  if (i1 < 0 || best < 1e-6) return 0;
  best = 0;
  V3 e01 = pts[i1] - pts[i0];
  for (int i = 0; i < int(pts.size()); ++i) {
    double a = len(cross(e01, pts[i] - pts[i0]));
    if (a > best) best = a, i2 = i;
  }
  if (i2 < 0 || best < 1e-6) return 0;
  best = 0;
  V3 n012 = cross(e01, pts[i2] - pts[i0]);
  double nl = len(n012);
  n012 = n012 * (1.0 / nl);
  for (int i = 0; i < int(pts.size()); ++i) {
    double d = std::abs(dot(n012, pts[i] - pts[i0]));
    if (d > best) best = d, i3 = i;
  }
  if (i3 < 0 || best < 1e-6) return 0;
  if (dot(n012, pts[i3] - pts[i0]) > 0) std::swap(i1, i2);  // ensure i3 is behind (i0,i1,i2)

  auto make_face = [&](uint16_t a, uint16_t b, uint16_t c) -> HullFace {
    V3 n = cross(pts[b] - pts[a], pts[c] - pts[a]);
    double l = len(n);
    return {a, b, c, l > 1e-12 ? n * (1.0 / l) : V3{0, 1, 0}};
  };
  faces = {
      make_face(uint16_t(i0), uint16_t(i1), uint16_t(i2)),
      make_face(uint16_t(i0), uint16_t(i3), uint16_t(i1)),
      make_face(uint16_t(i1), uint16_t(i3), uint16_t(i2)),
      make_face(uint16_t(i2), uint16_t(i3), uint16_t(i0)),
  };

  for (int p = 0; p < int(pts.size()); ++p) {
    if (p == i0 || p == i1 || p == i2 || p == i3) continue;
    std::vector<uint8_t> vis(faces.size(), 0);
    bool any = false;
    for (size_t f = 0; f < faces.size(); ++f)
      if (dot(faces[f].n, pts[p] - pts[faces[f].a]) > 1e-7) vis[f] = 1, any = true;
    if (!any) continue;
    std::map<std::pair<uint16_t, uint16_t>, int> edge_count;
    std::vector<HullFace> next;
    for (size_t f = 0; f < faces.size(); ++f) {
      if (!vis[f]) {
        next.push_back(faces[f]);
        continue;
      }
      uint16_t idx[3] = {faces[f].a, faces[f].b, faces[f].c};
      for (int k = 0; k < 3; ++k) {
        uint16_t u = idx[k], v = idx[(k + 1) % 3];
        if (edge_count.count({v, u})) edge_count.erase({v, u});
        else edge_count[{u, v}] = 1;
      }
    }
    for (const auto& [e, _] : edge_count) next.push_back(make_face(e.first, e.second, uint16_t(p)));
    faces = std::move(next);
  }

  // Keep the vertices that faces use, in the order they came in, and compute
  // exact volume & centroid. A hull built of a hull is the same one.
  std::vector<int> remap(pts.size(), -1);
  for (const HullFace& f : faces)
    for (const uint16_t id : {f.a, f.b, f.c}) remap[id] = 0;
  for (size_t i = 0; i < pts.size(); ++i)
    if (remap[i] == 0) remap[i] = int(verts.size()), verts.push_back(pts[i]);
  for (HullFace& f : faces)
    for (uint16_t* id : {&f.a, &f.b, &f.c}) *id = uint16_t(remap[*id]);
  double vol = 0;
  V3 com;
  for (const HullFace& f : faces) {
    double v6 = dot(verts[f.a], cross(verts[f.b], verts[f.c]));
    vol += v6 / 6.0;
    com = com + (verts[f.a] + verts[f.b] + verts[f.c]) * (v6 / 24.0);
  }
  if (vol <= 1e-9) return 0;
  center = com * (1.0 / vol);
  if (len(center) < 1e-9 * std::cbrt(vol)) center = {};  // about its middle already
  half = {0, 0, 0};
  for (V3& v : verts) {
    v = v - center;
    half.x = std::max(half.x, std::abs(v.x));
    half.y = std::max(half.y, std::abs(v.y));
    half.z = std::max(half.z, std::abs(v.z));
  }
  for (HullFace& f : faces) {
    f.lo = 1e30, f.hi = -1e30;
    for (const V3& v : verts) f.lo = std::min(f.lo, dot(f.n, v)), f.hi = std::max(f.hi, dot(f.n, v));
  }
  return vol;
}

// Where an upright line through (x, z) enters and leaves the body.
Columns::Columns(const Solid& s) : s_(s) {
  std::vector<std::pair<V3, double>> seen;
  auto side = [&](V3 n, double reach) {
    for (const auto& [m, r] : seen)
      if (std::fabs(r - reach) < 1e-9 && dot(m - n, m - n) < 1e-18) return;  // another triangle of the same side
    seen.push_back({n, reach});
    n = s.q.rotate(n);
    if (std::fabs(n.y) < 1e-9) walls_.push_back({reach, -n.x, -n.z, 0});
    else (n.y > 0 ? tops_ : floors_).push_back({reach / n.y, -n.x / n.y, -n.z / n.y, n.y});
  };
  if (s.shape == Solid::Shape::Convex)
    for (const HullFace& f : s.faces) side(f.n, dot(f.n, s.hull[f.a]));
  else if (s.shape == Solid::Shape::Box)
    for (V3 e : basis) side(e, dot(e, s.half)), side(e * -1, dot(e, s.half));
}

bool Columns::at(double x, double z, double& low, double& high, double* up) const {
  const V3 p{x - s_.p.x, 0, z - s_.p.z};
  if (s_.shape == Shape::Sphere) {
    const double h2 = s_.half.x * s_.half.x - p.x * p.x - p.z * p.z;
    if (h2 <= 0) return false;
    low = s_.p.y - std::sqrt(h2), high = s_.p.y + std::sqrt(h2);
    if (up) *up = std::sqrt(h2) / s_.half.x;
    return true;
  }
  if (s_.shape == Shape::Capsule) {  // beads along the axis
    const V3 axis = s_.q.rotate({0, 1, 0});
    bool any = false;
    for (int i = -4; i <= 4; ++i) {
      const V3 c = axis * (s_.half.y * i / 4);
      const double h2 = s_.half.x * s_.half.x - (p.x - c.x) * (p.x - c.x) - (p.z - c.z) * (p.z - c.z);
      if (h2 <= 0) continue;
      const double y = s_.p.y + c.y, h = std::sqrt(h2);
      if (up && (!any || y + h > high)) *up = h / s_.half.x;
      low = any ? std::min(low, y - h) : y - h, high = any ? std::max(high, y + h) : y + h, any = true;
    }
    return any;
  }
  for (const Flat& f : walls_)
    if (f.a + f.b * p.x + f.c * p.z < 0) return false;
  double from = -1e30, to = 1e30;
  for (const Flat& f : floors_) from = std::max(from, f.a + f.b * p.x + f.c * p.z);
  for (const Flat& f : tops_)
    if (const double y = f.a + f.b * p.x + f.c * p.z; y < to) {
      if (y <= from) return false;
      to = y;
      if (up) *up = f.up;
    }
  if (from >= to) return false;
  low = s_.p.y + from, high = s_.p.y + to;
  return true;
}


bool leave(const Solid& s, V3& p, double r) {
  const V3 o = p - s.p;
  if (len(o) > s.boundRadius() + r) return false;
  if (s.shape == Solid::Shape::Sphere || s.shape == Solid::Shape::Capsule) {
    const V3 axis = s.shape == Solid::Shape::Capsule ? s.q.rotate({0, 1, 0}) : V3{}, on = axis * clamp(dot(o, axis), -s.half.y, s.half.y);
    const V3 out = s.shape == Solid::Shape::Capsule ? o - on : o;
    const double far = len(out), need = s.half.x + r;
    if (!(far < need && far > 1e-9)) return false;
    return p = p + out * ((need - far) / far), true;
  }
  const V3 l = s.q.inv_rotate(o);
  double best = -INFINITY;
  V3 n;
  if (s.shape == Solid::Shape::Convex) {
    for (const HullFace& f : s.faces)
      if (const double d = dot(f.n, l - s.hull[f.a]) - r; d > best) best = d, n = f.n;
  } else {
    const double v[] = {l.x, l.y, l.z}, h[] = {s.half.x, s.half.y, s.half.z};
    const V3 ways[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int k = 0; k < 3; ++k)
      if (const double d = std::abs(v[k]) - h[k] - r; d > best) best = d, n = ways[k] * (v[k] < 0 ? -1. : 1.);
  }
  if (best >= 0) return false;
  return p = p - s.q.rotate(n) * best, true;
}

double ray(const Solid& s, V3 origin, V3 direction, V3* normal) {
  const V3 o = s.q.inv_rotate(origin - s.p), d = s.q.inv_rotate(direction);
  V3 n{0, 1, 0};
  double at = kFar;
  // The ends of a capsule and a whole sphere.
  auto ball = [&](double y) {
    const V3 r = o - V3{0, y, 0};
    const double t = -dot(r, d), c = dot(r, r) - s.half.x * s.half.x;
    if (c <= 0) {
      at = 0, n = unit(r);
      return;
    }
    if (!(t > 0 && t * t >= c)) return;
    if (const double in = t - std::sqrt(t * t - c); in < at) at = in, n = unit(r + d * in);
  };
  // Through planes that all have to be passed.
  double lo = 0, hi = kFar;
  bool out = false;
  auto cut = [&](V3 face, double reach) {
    const double along = dot(face, d), left = reach - dot(face, o);
    if (std::abs(along) < 1e-10) {
      out |= left < -1e-9;
      return;
    }
    const double t = left / along;
    if (along > 0) hi = std::min(hi, t);
    else if (t > lo) lo = t, n = face;
    out |= lo > hi;
  };
  if (s.shape == Shape::Sphere) ball(0);
  else if (s.shape == Shape::Capsule) {
    const double r = s.half.x, hh = s.half.y, a = d.x * d.x + d.z * d.z, b = o.x * d.x + o.z * d.z, c = o.x * o.x + o.z * o.z - r * r;
    if (c <= 0 && std::abs(o.y) <= hh) at = 0, n = unit({o.x, 0, o.z});
    else if (a > 1e-12 && b * b >= a * c)
      if (const double t = (-b - std::sqrt(b * b - a * c)) / a; t >= 0 && std::abs(o.y + d.y * t) <= hh) at = t, n = unit({o.x + d.x * t, 0, o.z + d.z * t});
    if (at > 0) ball(-hh);
    if (at > 0) ball(hh);
  } else if (s.shape == Shape::Convex) {
    for (const HullFace& f : s.faces)
      if (!out) cut(f.n, dot(f.n, s.hull[f.a]));
    if (!out && !s.faces.empty()) at = lo;
  } else {
    for (V3 e : basis)
      if (!out) cut(e, dot(e, s.half)), cut(e * -1, dot(e, s.half));
    if (!out) at = lo;
  }
  if (normal && at < kFar) *normal = at > 0 ? s.q.rotate(n) : direction * -1;
  return at;
}

std::vector<Side> planes(const Solid& s) {
  std::vector<Side> out;
  auto add = [&](V3 local, double reach) {
    const V3 n = s.q.rotate(local);
    out.push_back({n, reach + dot(n, s.p)});
  };
  if (s.shape == Shape::Box) {
    for (V3 e : basis) add(e, dot(e, s.half)), add(e * -1, dot(e, s.half));
    return out;
  }
  if (s.shape == Shape::Convex) {
    for (const HullFace& f : s.faces) {
      const double reach = dot(f.n, s.hull[f.a]);
      const V3 n = s.q.rotate(f.n);
      bool known = false;  // several triangles share a side
      for (const Side& p : out) known |= dot(p.n, n) > 1 - 1e-9 && std::abs(p.d - reach - dot(n, s.p)) < 1e-6;
      if (!known) add(f.n, reach);
    }
    return out;
  }
  // Rings of 16 points, as round bodies are drawn.
  const bool ball = s.shape == Shape::Sphere;
  const int rings = ball ? 8 : 9;
  Solid flat = s;
  std::vector<V3> pts;
  for (int j = 0; j <= rings; ++j) {
    const double turn = ball ? j * M_PI / 8 : (j <= 4 ? j : j - 1) * M_PI / 8, end = ball ? 0 : j <= 4 ? s.half.y : -s.half.y;
    for (int i = 0; i < 16; ++i) {
      const double a = i * M_PI / 8, r = s.half.x * std::sin(turn);
      pts.push_back({r * std::cos(a), end + s.half.x * std::cos(turn), r * std::sin(a)});
      if (r < 1e-9 * s.half.x) break;
    }
  }
  V3 middle;
  flat.shape = Shape::Convex;
  build_hull(pts, flat.hull, flat.faces, middle, flat.half);
  flat.p = s.p + s.q.rotate(middle);
  return planes(flat);
}

const Hull& hull_of(const std::vector<V3>& pts) {
  // Bodies are read anew at each step, and by several engines: the same points
  // give the same hull, so it is built once.
  static thread_local std::unordered_map<uint64_t, Hull> known;
  uint64_t key = 1469598103934665603ull;
  for (const V3& p : pts)
    for (const double c : {p.x, p.y, p.z}) key = (key ^ std::bit_cast<uint64_t>(c)) * 1099511628211ull, key ^= key >> 29;
  if (known.size() > 4096) known.clear();
  Hull& k = known[key];
  if (!std::equal(pts.begin(), pts.end(), k.of.begin(), k.of.end(), [](const V3& u, const V3& v) { return u.x == v.x && u.y == v.y && u.z == v.z; }))
    k.volume = build_hull(pts, k.verts, k.faces, k.center, k.half), k.of = pts;
  return k;
}

Solid solid_of(const Json& b) {
  auto vec = [](const Json& j) { return V3{j[0].number(), j[1].number(), j[2].number()}; };
  Solid s;
  const std::string shape = b.text("shape", "box");
  s.p = vec(b.get("position"));
  if (const Json& q = b.get("rotation"); q.size() == 4) s.q = {vec(q), q[3].number()};
  if (shape == "sphere") s.shape = Shape::Sphere, s.half.x = s.half.y = s.half.z = b.num("radius", .5);
  else if (shape == "capsule") s.shape = Shape::Capsule, s.half = {b.num("radius", .35), b.num("height", 1) * .5, b.num("radius", .35)};
  else if (shape == "convex") {
    s.shape = Shape::Convex;
    std::vector<V3> pts;
    for (const Json& p : b.get("points").items()) pts.push_back(vec(p));
    const Hull& k = hull_of(pts);
    s.hull = k.verts, s.faces = k.faces, s.half = k.half, s.p = s.p + s.q.rotate(k.center);
  } else s.half = vec(b.get("size")) * .5;
  return s;
}

namespace {

// The boxes of a building that is hollow, about its own middle. Buildings that
// are alike share a plan, so each plan is read once.
const std::vector<std::pair<V3, V3>>& boxes_of(const Json& inside) {
  static thread_local std::unordered_map<std::string, std::vector<std::pair<V3, V3>>> known;
  const Json& rows = inside.get("solid");
  auto [it, added] = known.try_emplace(inside.text("plan", ""));
  if (!added && it->second.size() == rows.size()) return it->second;
  it->second.clear();
  for (const Json& r : rows.items()) it->second.push_back({{r[0].number(), r[1].number(), r[2].number()}, {r[3].number(), r[4].number(), r[5].number()}});
  return it->second;
}

std::vector<Obstacle> masonry(const Context& ctx, bool hollow, const std::vector<std::array<double, 4>>* about = nullptr) {
  std::vector<Obstacle> out;
  auto it = ctx.records.find("settlement.sites");
  if (it == ctx.records.end()) return out;
  std::unordered_map<int, const Json*> inside;
  if (auto rooms = ctx.records.find("settlement.rooms"); hollow && rooms != ctx.records.end())
    for (const Json& r : rooms->second.items()) inside[r.integer("site", -1)] = &r;
  int id = 0;
  for (const Json& site : it->second.items()) {
    const double x = site.num("x", 0), z = site.num("z", 0), yaw = site.num("yaw", 0), ground = ctx.height(x, z);
    const double c = std::cos(yaw), s = std::sin(yaw), tall = site.get("facade").num("height", 3 * site.num("floors", 1));
    const Rotation q{{0, std::sin(yaw * .5), 0}, std::cos(yaw * .5)};
    auto open = inside.find(id);
    if (about && open != inside.end()) {
      const double r = std::hypot(site.num("w", 0), site.num("d", 0)) / 2 + 1;
      if (std::none_of(about->begin(), about->end(), [&](const auto& a) { return a[0] < x + r && a[2] > x - r && a[1] < z + r && a[3] > z - r; })) open = inside.end();
    }
    if (open != inside.end())
      for (const auto& [at, half] : boxes_of(*open->second)) {
        Obstacle o;
        o.id = id, o.solid.q = q, o.solid.half = half;
        o.solid.p = {x + c * at.x + s * at.z, ground + at.y, z - s * at.x + c * at.z};
        out.push_back(o);
      }
    auto wing = [&](double u, double v, double w, double d, double h, double ridge, bool along, bool hipped) {
      Obstacle o;
      o.id = id;
      o.solid.q = q;
      o.solid.p = {x + c * u + s * v, ground + h * .5, z - s * u + c * v};
      o.solid.half = {w * .5, h * .5, d * .5};
      if (open == inside.end()) out.push_back(o);
      if (ridge < h + .05) return;
      // The roof: four eaves and the two ends of the ridge.
      const double l = along ? w : d, a = along ? d : w, end = hipped ? std::max(.05, (l - a) / 2) : l / 2;
      std::vector<V3> pts;
      auto put = [&](double p, double y, double r) { pts.push_back(along ? V3{p, y, r} : V3{r, y, p}); };
      for (int i : {-1, 1}) {
        for (int j : {-1, 1}) put(i * l / 2, 0, j * a / 2);
        put(i * end, ridge - h, 0);
      }
      V3 middle;
      Obstacle roof = o;
      roof.solid.shape = Shape::Convex;
      build_hull(pts, roof.solid.hull, roof.solid.faces, middle, roof.solid.half);
      roof.solid.p = V3{o.solid.p.x, ground + h, o.solid.p.z} + q.rotate(middle);
      out.push_back(std::move(roof));
    };
    if (site.has("wings"))
      for (const Json& w : site.get("wings").items())
        wing(w[0].number(), w[1].number(), w[2].number(), w[3].number(), w[4].number(), w[5].number(), w[6].number() > 0, w[7].number() > 0);
    else wing(0, 0, site.num("w", 4), site.num("d", 4), tall, 0, true, false);
    ++id;
  }
  return out;
}

}  // namespace

std::vector<Obstacle> buildings(const Context& ctx) { return masonry(ctx, true); }
std::vector<Obstacle> buildings(const Context& ctx, const std::vector<std::array<double, 4>>& about) { return masonry(ctx, true, &about); }
std::vector<Obstacle> footprints(const Context& ctx) { return masonry(ctx, false); }

int indoors(const std::vector<Obstacle>& walls, double x, double z) {
  for (const Obstacle& o : walls) {
    if (o.stone || o.solid.shape != Shape::Box) continue;
    const V3 r = o.solid.q.inv_rotate({x - o.solid.p.x, 0, z - o.solid.p.z});
    if (std::fabs(r.x) < o.solid.half.x && std::fabs(r.z) < o.solid.half.z) return o.id;
  }
  return -1;
}

std::vector<Obstacle> boulders(const Context& ctx) {
  std::vector<Obstacle> out;
  if (auto it = ctx.records.find("stone.instances"); it != ctx.records.end()) {
    int id = -1;
    for (const Json& s : it->second.items()) {
      ++id;
      const double size = s.size() > 3 ? s[3].number() : 0;
      if (size < .5) continue;
      const double x = s[1].number(), z = s[2].number(), r = size * .45;
      Obstacle o;
      o.stone = true, o.id = id;
      o.solid.shape = Shape::Sphere, o.solid.half = {r, r, r}, o.solid.p = {x, ctx.height(x, z) + r * .6, z};
      out.push_back(o);
    }
  }
  if (const Channel* face = ctx.find("stone.face"); face && face->comps >= 2)
    for (int z = 0; z < ctx.n; z += 2)
      for (int x = 0; x < ctx.n; x += 2) {
        const float rel = face->cell(z * ctx.n + x)[0];
        if (rel < .35f) continue;
        Obstacle o;
        o.stone = true;
        o.solid.half = {.5 + rel * .45, rel * .5, .5 + rel * .45}, o.solid.p = {double(x), ctx.height(x, z) + rel * .35, double(z)};
        out.push_back(o);
      }
  return out;
}

std::vector<Living> persons(const Context& ctx) {
  std::vector<Living> out;
  if (auto it = ctx.records.find("people.agents"); it != ctx.records.end()) {
    int id = -1;
    for (const Json& e : it->second.items()) {
      ++id;
      if (e.size() < 7 || e[4].string() == "home") continue;
      const double tall = e[6].number(), wide = .14 * tall, yaw = e[3].number();
      Living a;
      a.id = id;
      a.solid.shape = Solid::Shape::Capsule, a.solid.half = {wide, tall / 2 - wide, wide};
      a.solid.p = {e[0].number(), e[1].number() + tall / 2, e[2].number()};
      if (e[4].string() == "fallen") {  // on the back, the head behind
        a.solid.p = {e[0].number() - std::sin(yaw) * tall * .05, e[1].number() + wide, e[2].number() - std::cos(yaw) * tall * .05};
        a.solid.q = {V3{std::cos(yaw), 0, -std::sin(yaw)} * -std::sqrt(.5), std::sqrt(.5)};
      }
      out.push_back(std::move(a));
    }
  }
  return out;
}

std::vector<Living> animals(const Context& ctx) {
  std::vector<Living> out;
  if (auto it = ctx.records.find("fauna.animals"); it != ctx.records.end()) {
    int id = -1;
    for (const Json& e : it->second.items()) {
      ++id;
      if (e.size() < 11) continue;
      const double yaw = e[4].number(), speed = e[10].number();
      Living a;
      a.animal = true, a.id = id;
      a.solid.half = {e[7].number() / 2, e[8].number() / 2, e[6].number() / 2};
      a.solid.p = {e[1].number(), e[2].number() + e[9].number(), e[3].number()};
      a.solid.q = {{0, std::sin(yaw / 2), 0}, std::cos(yaw / 2)};
      a.velocity = V3{std::sin(yaw), 0, std::cos(yaw)} * speed;
      out.push_back(std::move(a));
    }
  }
  return out;
}

std::vector<Living> aircraft(const Context& ctx) {
  std::vector<Living> out;
  if (auto it = ctx.records.find("flight.aircraft"); it != ctx.records.end()) {
    auto vec = [](const Json& j) { return V3{j[0].number(), j[1].number(), j[2].number()}; };
    for (const Json& e : it->second.items()) {
      std::vector<V3> pts;
      for (const Json& p : e.get("outline").items()) pts.push_back(vec(p));
      Living a;
      a.id = e.integer("id", 0);
      a.solid.shape = Solid::Shape::Convex;
      V3 middle;
      if (build_hull(pts, a.solid.hull, a.solid.faces, middle, a.solid.half) <= 0) continue;
      a.solid.q = turned(e.num("yaw", 0), e.num("pitch", 0), e.num("roll", 0));
      a.solid.p = vec(e.get("position")) + a.solid.q.rotate(middle);
      a.velocity = vec(e.get("velocity"));
      out.push_back(std::move(a));
    }
  }
  return out;
}

}  // namespace tessera
