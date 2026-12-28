// Fittings engine: what a works is fitted out with. Flanged pipes that turn
// corners, gratings with rails, stairs, ladders, trusses and walls covered in
// plant, each told by a few numbers and set where it is asked for. Nothing here
// moves; what stands in the way of others is given back as boxes, which the
// host can hand to physics.add as pinned bodies.
// Writes record fittings.parts.
#include <algorithm>
#include <cmath>
#include <map>

#include "tessera/kernel.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera {
namespace {

constexpr double kPi = 3.14159265358979;
const char* const kKinds[] = {"pipe", "walkway", "stairs", "ladder", "truss", "wall"};
const char* const kFinishes[] = {"steel", "rust", "paint"};

struct Frame3 { V3 at, right, up, ahead; V3 operator()(double x, double y, double z) const { return at + right * x + up * y + ahead * z; } };
struct Build {
  std::map<std::string, Mesh> meshes;
  Json boxes = Json::array();
  std::string finish = "steel";
  V3 tint{1, 1, 1};

  uint32_t put(V3 p, V3 n) {
    Mesh& m = meshes[finish];
    m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)}), m.normals.insert(m.normals.end(), {float(n.x), float(n.y), float(n.z)});
    m.colors.insert(m.colors.end(), {float(tint.x), float(tint.y), float(tint.z)});
    return uint32_t(m.positions.size() / 3 - 1);
  }
  void quad(V3 a, V3 b, V3 c, V3 d) {  // seen from where it runs anticlockwise
    const V3 n = unit(cross(b - a, c - a));
    const uint32_t i = put(a, n);
    put(b, n), put(c, n), put(d, n);
    auto& t = meshes[finish].indices;
    t.insert(t.end(), {i, i + 1, i + 2, i, i + 2, i + 3});
  }
  // A block by its middle; `open` leaves out faces that lie on something: bits for -x, +x, -y, +y, -z, +z.
  void block(const Frame3& f, V3 c, V3 s, int open = 0) {
    const auto p = [&](int x, int y, int z) { return f(c.x + s.x / 2 * x, c.y + s.y / 2 * y, c.z + s.z / 2 * z); };
    // right x up x ahead is a left-handed set when right is on the right of who looks ahead.
    const auto face = [&](V3 a, V3 b, V3 e, V3 d, V3 out) { dot(cross(b - a, e - a), out) > 0 ? quad(a, b, e, d) : quad(a, d, e, b); };
    if (!(open & 1)) face(p(-1, -1, -1), p(-1, 1, -1), p(-1, 1, 1), p(-1, -1, 1), f.right * -1.);
    if (!(open & 2)) face(p(1, -1, -1), p(1, 1, -1), p(1, 1, 1), p(1, -1, 1), f.right);
    if (!(open & 4)) face(p(-1, -1, -1), p(1, -1, -1), p(1, -1, 1), p(-1, -1, 1), f.up * -1.);
    if (!(open & 8)) face(p(-1, 1, -1), p(1, 1, -1), p(1, 1, 1), p(-1, 1, 1), f.up);
    if (!(open & 16)) face(p(-1, -1, -1), p(1, -1, -1), p(1, 1, -1), p(-1, 1, -1), f.ahead * -1.);
    if (!(open & 32)) face(p(-1, -1, 1), p(1, -1, 1), p(1, 1, 1), p(-1, 1, 1), f.ahead);
  }
  // A bar from place to place, square, its ends left out: they stand in what they join.
  void bar(V3 a, V3 b, double wide, double high = 0, bool ends = false) {
    const V3 go = b - a, ahead = unit(go), right = unit(cross(ahead, std::fabs(ahead.y) < .98 ? V3{0, 1, 0} : V3{1, 0, 0})), up = cross(right, ahead);
    block({(a + b) * .5, right, up, ahead}, {}, {wide, high > 0 ? high : wide, len(go)}, ends ? 0 : 48);
  }
  // Rings of one surface along a line; radius and place are given for each, so
  // that flanges and collars are steps of the same skin.
  struct Ring { V3 at, side, up; double r; };
  void sweep(const std::vector<Ring>& rings, int sides, bool shut) {
    Mesh& m = meshes[finish];
    // Each length between two rings has its own normals: steps stay sharp, and a straight or a bend is smooth.
    std::vector<V3> slope(rings.size());
    for (size_t j = 0; j + 1 < rings.size(); ++j) {
      const Ring &a = rings[j], &b = rings[j + 1];
      const double run = len(b.at - a.at), rise = b.r - a.r;
      const V3 go = run > 1e-9 ? (b.at - a.at) * (1 / run) : cross(a.side, a.up);
      const double l = std::hypot(run, rise);
      if (l < 1e-9) continue;
      uint32_t first = 0;
      for (const Ring* g : {&a, &b})
        for (int k = 0; k <= sides; ++k) {
          const double q = 2 * kPi * k / sides;
          const V3 out = g->side * std::cos(q) + g->up * std::sin(q);
          const uint32_t i = put(g->at + out * g->r, unit(out * (run / l) - go * (rise / l)));
          if (g == &a && k == 0) first = i;
        }
      for (int k = 0; k < sides; ++k) {
        const uint32_t p = first + uint32_t(k), q = p + uint32_t(sides) + 1;
        const auto at = [&](uint32_t i) { return V3{m.positions[i * 3], m.positions[i * 3 + 1], m.positions[i * 3 + 2]}; };
        const V3 n = cross(at(p + 1) - at(p), at(q + 1) - at(p)), want{m.normals[p * 3], m.normals[p * 3 + 1], m.normals[p * 3 + 2]};
        if (dot(n, want) > 0) m.indices.insert(m.indices.end(), {p, p + 1, q + 1, p, q + 1, q});
        else m.indices.insert(m.indices.end(), {p, q + 1, p + 1, p, q, q + 1});
      }
    }
    if (!shut) return;
    for (const bool end : {false, true}) {
      const Ring &g = end ? rings.back() : rings.front(), &o = end ? rings[rings.size() - 2] : rings[1];
      const V3 n = unit(g.at - o.at);
      const uint32_t c = put(g.at, n);
      for (int k = 0; k < sides; ++k) put(g.at + g.side * (g.r * std::cos(2 * kPi * k / sides)) + g.up * (g.r * std::sin(2 * kPi * k / sides)), n);
      const bool turn = dot(cross(g.side, g.up), n) > 0;
      for (uint32_t k = 0; k < uint32_t(sides); ++k) {
        const uint32_t a = c + 1 + k, b = c + 1 + (k + 1) % uint32_t(sides);
        turn ? m.indices.insert(m.indices.end(), {c, a, b}) : m.indices.insert(m.indices.end(), {c, b, a});
      }
    }
  }
  void solid(V3 at, V3 size, double yaw) {
    Json b = Json::object();
    b["size"] = Json::list<double>({size.x, size.y, size.z}), b["position"] = Json::list<double>({at.x, at.y, at.z});
    b["rotation"] = Json::list<double>({0, std::sin(yaw / 2), 0, std::cos(yaw / 2)}), b["pinned"] = true;
    boxes.push(std::move(b));
  }
};

double within(const Json& a, const char* key, double fallback, double lo, double hi) {
  const double v = a.num(key, fallback);
  if (!(v >= lo && v <= hi)) {
    char buf[96];
    std::snprintf(buf, sizeof buf, "%s must be within %g..%g", key, lo, hi);
    throw Error(buf);
  }
  return v;
}
V3 place(const Json& p, const char* what) {
  bool good = p.is_array() && p.size() == 3;
  for (size_t i = 0; good && i < 3; ++i) good = p[i].is_number() && std::fabs(p[i].number()) <= 1e5;
  if (!good) throw Error(std::string(what) + " takes [x,y,z] in metres");
  return {p[0].number(), p[1].number(), p[2].number()};
}
std::vector<V3> places(const Json& a, size_t least) {
  std::vector<V3> v;
  for (const Json& p : a.get("path").items()) {
    const V3 q = place(p, "path");
    if (!v.empty() && len(q - v.back()) < 1e-3) throw Error("two places of a path are the same");
    v.push_back(q);
  }
  if (v.size() < least || v.size() > 64) throw Error("path takes " + std::to_string(least) + "..64 places");
  return v;
}

// ------------------------------------------------ pipes
// Straights and round bends in one skin. At every joint a pair of flanges with
// a gap and bolts through both; wide bends are laid up of mitred lengths.
void pipe(Build& b, const std::vector<V3>& way, double r, const Json& a) {
  const double bend = within(a, "bend", 1.5, .6, 8) * r, joint = within(a, "joint", std::max(3., r * 7), .2, 500);
  const bool flanged = a.flag("flanges", true), shut = a.flag("shut", false);
  const int sides = std::clamp(int(within(a, "sides", 12 + std::min(24., r * 14), 6, 64)), 6, 64);
  std::vector<Build::Ring> rings;
  std::vector<std::pair<V3, V3>> flanges;
  V3 side = unit(cross(way[1] - way[0], std::fabs(unit(way[1] - way[0]).y) < .9 ? V3{0, 1, 0} : V3{1, 0, 0}));
  const auto ring = [&](V3 at, V3 go, double by) {
    side = unit(side - go * dot(side, go));
    rings.push_back({at, side, cross(go, side), r * by});
  };
  const auto flange = [&](V3 at, V3 go) {
    // Collar, plate, gap, plate, collar.
    const double t = std::max(.05 * r, .012), g = t * .35;
    for (const auto& [z, by] : std::initializer_list<std::pair<double, double>>{{-t * 2.2 - g, 1}, {-t * 1.2 - g, 1.10}, {-t - g, 1.10}, {-t - g, 1.30}, {-g, 1.30}, {-g, 1.17}, {g, 1.17}, {g, 1.30}, {t + g, 1.30}, {t + g, 1.10}, {t * 1.2 + g, 1.10}, {t * 2.2 + g, 1}}) ring(at + go * z, go, by);
    flanges.push_back({at, go});
  };
  V3 from = way[0];
  double since = joint * .5;
  for (size_t i = 0; i + 1 < way.size(); ++i) {
    const V3 go = unit(way[i + 1] - way[i]);
    V3 to = way[i + 1], next = go;
    double cut = 0, angle = 0;
    if (i + 2 < way.size()) {
      next = unit(way[i + 2] - way[i + 1]);
      angle = std::acos(clamp(dot(go, next), -1, 1));
      if (angle > 2.9) throw Error("a pipe cannot turn back on itself");
      cut = std::min({bend * std::tan(angle / 2), len(way[i + 1] - way[i]) * .48, len(way[i + 2] - way[i + 1]) * .48});
      to = to - go * cut;
    }
    if (rings.empty()) ring(from, go, 1);
    // Joints along the straight, and one at each end of a bend.
    const double whole = len(to - from), clear = r * .5;
    if (flanged)
      for (double s = joint - since; s < whole - clear; s += joint)
        if (s > clear) flange(from + go * s, go), since = 0;
    since = std::fmod(since + whole, joint);
    if (angle > .02) {
      if (flanged && whole > r) flange(to - go * std::min(r * .35, whole * .4), go);
      else ring(to, go, 1);
      const double radius = cut / std::tan(angle / 2);
      const V3 axis = unit(cross(go, next)), in = cross(axis, go), centre = to + in * radius;
      const int parts = std::max(3, int(angle / .16));
      for (int k = 0; k <= parts; ++k) {
        const double q = angle * k / parts;
        ring(centre - in * (radius * std::cos(q)) + go * (radius * std::sin(q)), unit(go * std::cos(q) + in * std::sin(q)), 1);
      }
      from = way[i + 1] + next * cut;
      if (flanged && len(way[i + 2] - from) > r) flange(from + next * (r * .35), next), since = 0;
    } else from = to;
    if (i + 2 == way.size()) ring(to, go, 1);
  }
  b.sweep(rings, sides, shut);
  // Bolts: heads on the outer faces, the pipe shows between them.
  const int bolts = int(within(a, "bolts", std::clamp(int(8 + r * 6), 6, 24), 0, 64));
  const double t = std::max(.05 * r, .012), g = t * .35, h = std::max(.035 * r, .008);
  for (const auto& [at, go] : flanges) {
    const V3 s = unit(cross(go, std::fabs(go.y) < .9 ? V3{0, 1, 0} : V3{1, 0, 0})), u = cross(go, s);
    for (int k = 0; k < bolts; ++k) {
      const double q = 2 * kPi * (k + .5) / bolts;
      const V3 out = s * std::cos(q) + u * std::sin(q), on = at + out * (r * 1.21);
      b.block({on, cross(out, go), out, go}, {0, 0, t + g + h / 2}, {h * 1.8, h * 1.8, h}, 16), b.block({on, cross(out, go), out, go}, {0, 0, -t - g - h / 2}, {h * 1.8, h * 1.8, h}, 32);
    }
  }
}

// ------------------------------------------------ ways for people
// Rails: posts, a hand rail, a middle one and a board at the foot.
void rails(Build& b, V3 a, V3 e, double high) {
  const double l = len(e - a);
  const int n = std::max(1, int(std::lround(l / 1.4)));
  const V3 up{0, 1, 0};
  for (int i = 0; i <= n; ++i) b.bar(a + (e - a) * (double(i) / n), a + (e - a) * (double(i) / n) + up * high, .045);
  for (const auto& [y, w] : std::initializer_list<std::pair<double, double>>{{high, .055}, {high * .55, .035}}) b.bar(a + up * y, e + up * y, w, 0, true);
  b.bar(a + up * .06, e + up * .06, .012, .12, true);
}
void walkway(Build& b, const std::vector<V3>& way, const Json& a) {
  const double wide = within(a, "width", 1.1, .3, 20), high = within(a, "rail", 1.05, 0, 3), hang = within(a, "hang", 0, 0, 200);
  const std::string on = a.text("rails", "both");
  if (on != "both" && on != "left" && on != "right" && on != "none") throw Error("rails must be both, left, right or none");
  for (size_t i = 0; i + 1 < way.size(); ++i) {
    const V3 p = way[i], q = way[i + 1], go{q.x - p.x, 0, q.z - p.z};
    const double l = len(q - p);
    if (len(go) < 1e-6) throw Error("a walkway does not go straight up");
    const V3 ahead = unit(q - p), right = unit(cross(ahead, {0, 1, 0})), up = cross(right, ahead);
    const Frame3 f{(p + q) * .5, right, up, ahead};
    // Grating: flats that stand on edge, held by cross bars; channels at the sides.
    const double gap = std::max(.05, wide / 26);
    const int along = int(wide / gap), over = int(l / .45);
    for (int k = 1; k < along; ++k) b.block(f, {-wide / 2 + wide * k / along, -.018, 0}, {.007, .034, l}, 48);
    for (int k = 0; k <= over; ++k) b.block(f, {0, -.012, -l / 2 + l * k / std::max(1, over)}, {wide, .012, .012}, 3);
    for (const double s : {-1., 1.}) b.block(f, {s * (wide / 2 + .02), -.07, 0}, {.04, .16, l});
    for (int k = 0, n = std::max(1, int(l / 2.2)); k <= n; ++k) b.block(f, {0, -.11, -l / 2 + l * k / n}, {wide, .07, .06}, 3);
    if (high > 0 && on != "none") {
      const V3 off = right * (wide / 2 + .02);
      if (on != "left") rails(b, p + off, q + off, high);
      if (on != "right") rails(b, p - off, q - off, high);
    }
    // Rods to what is over it.
    if (hang > 0)
      for (int k = 0, n = std::max(1, int(l / 4)); k <= n; ++k)
        for (const double s : {-1., 1.}) { const V3 at = f(s * (wide / 2 + .05), 0, -l / 2 + l * k / n); b.bar(at, at + V3{0, hang, 0}, .03); }
    if (std::fabs(q.y - p.y) < .05) b.solid((p + q) * .5 - V3{0, .075, 0}, {wide + .08, .15, l}, std::atan2(go.x, go.z));
  }
}
// A flight from its foot to its head.
void stairs(Build& b, const std::vector<V3>& way, const Json& a) {
  const double wide = within(a, "width", .9, .3, 20), high = within(a, "rail", 1, 0, 3);
  const V3 p = way[0], q = way[1];
  const double rise = q.y - p.y, run = std::hypot(q.x - p.x, q.z - p.z);
  if (!(rise > .1 && run > .1)) throw Error("stairs go up from the first place to the second");
  const int n = std::max(1, int(std::lround(rise / within(a, "step", .19, .05, 2))));
  const V3 level = unit(V3{q.x - p.x, 0, q.z - p.z}), right = unit(cross(level, {0, 1, 0}));
  for (int i = 1; i <= n; ++i) {
    const Frame3 f{{p.x + level.x * run * (i - .5) / n, p.y + rise * i / n, p.z + level.z * run * (i - .5) / n}, right, {0, 1, 0}, level};
    b.block(f, {0, -.015, 0}, {wide, .03, run / n * 1.02}, 3), b.block(f, {0, -.045, -run / n * .49}, {wide, .03, .012}, 3 | 8);
    b.solid(f.at - V3{0, rise / n / 2, 0}, {wide, rise / n, run / n * 1.02}, std::atan2(level.x, level.z));
  }
  for (const double s : {-1., 1.}) {
    const V3 off = right * (s * (wide / 2 + .02));
    b.bar(p + off + V3{0, .02, 0}, q + off - V3{0, .10, 0}, .04, .24, true);
    if (high > 0) rails(b, p + off, q + off, high);
  }
}
void ladder(Build& b, const std::vector<V3>& way, double yaw, const Json& a) {
  const double wide = within(a, "width", .45, .2, 10), step = within(a, "step", .28, .1, 5);
  const V3 p = way[0], q = way[1], right{std::cos(yaw), 0, -std::sin(yaw)}, ahead{std::sin(yaw), 0, std::cos(yaw)};
  const double l = len(q - p);
  const bool cage = a.flag("cage", false);
  for (const double s : {-1., 1.}) b.bar(p + right * (s * wide / 2), q + right * (s * wide / 2), .05 * wide / .45, .02 * wide / .45, true);
  for (double t = step * .6; t < l; t += step) { const V3 at = p + (q - p) * (t / l); b.bar(at - right * (wide / 2), at + right * (wide / 2), .025 * wide / .45); }
  // Brackets to the wall behind it, and hoops about whoever climbs.
  for (double t = .4; t < l; t += 2.4)
    for (const double s : {-1., 1.}) { const V3 at = p + (q - p) * (t / l) + right * (s * wide / 2); b.bar(at, at - ahead * (.18 * wide / .45), .03 * wide / .45); }
  if (!cage) return;
  const double r = wide * .78;
  const auto hoop = [&](V3 at, int k) { const double t = kPi * (k / 8. * 1.24 - .12); return at + right * (r * std::cos(t)) + ahead * (r * .9 * std::sin(t) + r * .25); };
  for (double t = 2.2; t < l; t += 1.1) {
    const V3 at = p + (q - p) * (t / l);
    for (int k = 0; k < 8; ++k) b.bar(hoop(at, k), hoop(at, k + 1), .008, .05, true);
  }
  if (l > 3.4)
    for (int k = 1; k < 8; ++k) b.bar(hoop(p + (q - p) * (2.2 / l), k), hoop(q, k), .008, .04, true);
}
// A lattice beam of four chords.
void truss(Build& b, const std::vector<V3>& way, const Json& a) {
  const V3 p = way[0], q = way[1], go = unit(q - p);
  const double l = len(q - p), high = within(a, "height", 1.2, .05, 60), wide = within(a, "width", high, .05, 60), thick = within(a, "thick", high * .07, .005, 5), tip = within(a, "tip", 1, .05, 1);
  const V3 right = unit(cross(go, std::fabs(go.y) < .95 ? V3{0, 1, 0} : V3{1, 0, 0})), up = cross(right, go);
  const int n = std::max(1, int(std::lround(l / (high * 1.05))));
  const auto corner = [&](int i, int c) { const double t = double(i) / n, s = 1 + (tip - 1) * t; return p + go * (l * t) + right * (wide / 2 * s * (c == 0 || c == 3 ? -1 : 1)) + up * (high / 2 * s * (c < 2 ? -1 : 1)); };
  for (int c = 0; c < 4; ++c) {
    b.bar(corner(0, c), corner(n, c), thick, 0, true);
    for (int i = 0; i <= n; ++i) {
      b.bar(corner(i, c), corner(i, (c + 1) % 4), thick * .6);
      if (i < n) i + c & 1 ? b.bar(corner(i, c), corner(i + 1, (c + 1) % 4), thick * .5) : b.bar(corner(i, (c + 1) % 4), corner(i + 1, c), thick * .5);
    }
  }
}
// ------------------------------------------------ a wall covered in plant
// Bands of plates at different depths, and between them runs of pipes, trays
// of cables, boxes and vents. It stands at `position` and looks along its yaw.
void wall(Build& b, V3 at, double yaw, const Json& a) {
  const double wide = within(a, "width", 40, 1, 1000), high = within(a, "height", 30, 1, 1000), scale = within(a, "scale", 1, .05, 40), full = within(a, "dense", .6, 0, 1);
  Rng r(uint32_t(within(a, "seed", 1, 0, 4e9)) * 2654435761u + 17u);
  const V3 out{std::sin(yaw), 0, std::cos(yaw)}, right{std::cos(yaw), 0, -std::sin(yaw)};
  const Frame3 f{at, right, {0, 1, 0}, out};
  const Json plain = Json::parse(R"({"flanges":true,"bolts":0,"sides":10})");
  const auto shade = [&] { const double v = .62 + .5 * r(); b.tint = {v, v * (.97 + .05 * r()), v * (.94 + .08 * r())}; };
  double y = 0;
  while (y < high) {
    // A band of plates.
    const double tall = std::min(high - y, scale * (3 + 6 * r()));
    for (double x = -wide / 2; x < wide / 2;) {
      const double w = std::min(wide / 2 - x, scale * (3 + 9 * r())), deep = scale * (.25 + 1.1 * r() * r());
      b.finish = r() < .3 ? "rust" : "paint", shade();
      b.block(f, {x + w / 2, y + tall / 2, deep / 2}, {w * .985, tall * .98, deep}, 16);
      // A smaller plate or a vent with slats on it, now and then a box that sticks far out.
      if (r() < full && w > scale * 2) {
        const double u = w * (.25 + .4 * r()), v = tall * (.2 + .4 * r()), cx = x + w * (.3 + .4 * r()), cy = y + tall * (.35 + .3 * r()), more = scale * (r() < .12 ? 1.4 : .12 + .2 * r());
        shade(), b.finish = "steel";
        if (r() < .5) for (int k = 0; k < 6; ++k) b.block(f, {cx, cy - v / 2 + v * (k + .5) / 6, deep + more * .3}, {u, v / 13, more * .6}, 16);
        else b.block(f, {cx, cy, deep + more / 2}, {u, v, more}, 16);
      }
      x += w;
    }
    y += tall;
    if (y >= high) break;
    // A gap with runs in it: thick and thin pipes one over the other, that jump up and down.
    const double room = std::min(high - y, scale * (1.2 + 3.2 * r()));
    b.finish = "paint", b.tint = {.22, .22, .22}, b.block(f, {0, y + room / 2, .02 * scale}, {wide, room, .04 * scale}, 16 | 12);
    for (double q = .1 * scale; q < room;) {
      const double thick = scale * (.06 + .30 * r() * r()), z = scale * (.25 + .7 * r());
      if (q + thick * 2 > room) break;
      b.finish = r() < .55 ? "rust" : "steel", shade();
      std::vector<V3> run;
      double level = y + q + thick;
      for (double x = -wide / 2; x < wide / 2;) {
        const double end = std::min(wide / 2, x + scale * (5 + 22 * r()));
        run.push_back(f(x, level, z)), run.push_back(f(end - (end < wide / 2 ? thick * 3 : 0), level, z));
        level = y + thick * 1.2 + (room - thick * 2.4) * (r() < .6 ? (q + thick) / room : r()), x = end + thick * 3;
      }
      // Short jogs would fold it: only places far enough apart are kept.
      std::vector<V3> good{run[0]};
      for (const V3& p : run) if (len(p - good.back()) > thick * 2.5) good.push_back(p);
      if (good.size() > 1) pipe(b, good, thick, plain);
      q += thick * (2.3 + 2 * r() + 5 * (1 - full));
    }
    // Brackets that hold them.
    b.finish = "steel", b.tint = {.7, .7, .7};
    for (double x = -wide / 2 + scale; x < wide / 2; x += scale * 4.5) b.block(f, {x, y + room / 2, scale * .10}, {.12 * scale, room, .16 * scale}, 16 | 12);
    y += room;
  }
  // Risers in front of all, and trays of cables that hang between them.
  const int n = int(wide / (scale * 11) * full + .5);
  for (int i = 0; i < n; ++i) {
    const double x = -wide / 2 + wide * (i + .2 + .6 * r()) / n, thick = scale * (.3 + .55 * r()), z = scale * 1.6 + thick, from = r() < .6 ? 0 : high * .5 * r(), to = r() < .5 ? high : high * (.55 + .4 * r());
    b.finish = r() < .6 ? "rust" : "steel", shade();
    const double jog = scale * (r() < .5 ? -2.5 : 2.5), mid = from + (to - from) * (.35 + .3 * r());
    std::vector<V3> run{f(x, from, z)};
    if (to - from > scale * 14 && std::fabs(x + jog) < wide / 2) run.insert(run.end(), {f(x, mid, z), f(x + jog, mid + std::fabs(jog), z)}), run.push_back(f(x + jog, to, z));
    else run.push_back(f(x, to, z));
    if (to < high) run.push_back(f(run.size() > 2 ? x + jog : x, to, scale * .3));  // turns into the wall
    pipe(b, run, thick, plain);
  }
}

class Fittings : public Engine {
  struct Part {
    int id = 0;
    Json as;
    Build built;
  };
  std::vector<Part> parts_;
  int next_ = 1;

  static Build make(const Json& a) {
    const std::string kind = a.text("kind", "");
    if (std::find(std::begin(kKinds), std::end(kKinds), kind) == std::end(kKinds)) throw Error("kind must be pipe, walkway, stairs, ladder, truss or wall");
    Build b;
    b.finish = a.text("finish", kind == "pipe" ? "rust" : "steel");
    if (std::find(std::begin(kFinishes), std::end(kFinishes), b.finish) == std::end(kFinishes)) throw Error("finish must be steel, rust or paint");
    if (a.has("color")) {
      const Json& c = a.get("color");
      if (!c.is_number() || !(c.number() >= 0 && c.number() <= 0xffffff)) throw Error("color must be 0xrrggbb");
      double t[3];
      MeshBuilder::rgb(uint32_t(c.number()), 1, t), b.tint = {t[0], t[1], t[2]};
    }
    const double yaw = within(a, "yaw", 0, -7, 7);
    if (kind == "wall") {
      wall(b, place(a.get("position"), "position"), yaw, a);
      return b;
    }
    const std::vector<V3> way = places(a, 2);
    if (kind != "pipe" && kind != "walkway" && way.size() != 2) throw Error("a " + kind + " goes from one place to another");
    if (kind == "pipe") pipe(b, way, within(a, "radius", .3, .005, 60), a);
    else if (kind == "walkway") walkway(b, way, a);
    else if (kind == "stairs") stairs(b, way, a);
    else if (kind == "ladder") ladder(b, way, yaw, a);
    else truss(b, way, a);
    return b;
  }
  void tell(Context& ctx) const {
    Json all = Json::array();
    for (const Part& p : parts_) {
      Json j = Json::object();
      size_t n = 0;
      for (const auto& [name, m] : p.built.meshes) n += m.indices.size() / 3;
      j["id"] = p.id, j["kind"] = p.as.text("kind", ""), j["triangles"] = double(n);
      all.push(std::move(j));
    }
    ctx.records["fittings.parts"] = std::move(all);
  }

 public:
  std::string name() const override { return "fittings"; }
  Json describe() const override {
    Json d = Json::object();
    d["name"] = name(), d["version"] = kVersion;
    d["summary"] = "What a works is fitted out with: flanged pipes that turn corners, gratings with rails, stairs, ladders, lattice beams and walls covered in plant.";
    d["reads"] = Json::array();
    declare(d, R"J({"fittings.parts":{"kind":"list","for":"host","holds":{"id":"from fittings.set","kind":"what it is","triangles":"of its meshes"},"when":"after each operation"}})J");
    d["presents"] = true;
    Json& o = d["ops"];
    o["set"] = op_spec("Set up one part, or change it. It stays where it is put and takes no part in what moves. Returns {id, triangles, boxes}: boxes are what others would run into, ready to be given to physics.add; only walkways that lie level and stairs have any. The parts are shown as fittings.steel, fittings.rust and fittings.paint.",
      Json::parse(R"J({"kind":"pipe | walkway | stairs | ladder | truss | wall","id":"part to change; omit for a new one","path":"[[x,y,z],...] m: the corners of a pipe or walkway; foot and head of stairs and ladders; the ends of a truss","position":"[x,y,z] m, the middle of the foot of a wall","yaw":"radians, the way a wall or ladder looks, 0 to +z",
        "finish":"steel | rust | paint, default rust for a pipe, else steel; a wall has all","color":"0xrrggbb tint",
        "radius":"m of a pipe, 0.005..60, default 0.3","bend":"radius of its corners in radii of the pipe, 0.6..8, default 1.5","joint":"m from flange to flange, default 7 radii, at least 3 m","flanges":"bool, default true","bolts":"in each flange, 0..64","sides":"round a pipe, 6..64","shut":"bool: caps on the ends of a pipe, default false",
        "width":"m: walkway 1.1, stairs 0.9, ladder 0.45, truss as high, wall 40","rail":"m high, 0 for none","rails":"of a walkway: both | left | right | none","hang":"m of rods that a walkway hangs from, default 0","step":"m from step to step: stairs 0.19, ladder 0.28","cage":"bool: hoops about a ladder",
        "height":"m: truss 1.2, wall 30","thick":"m of the chords of a truss","tip":"0.05..1: how much of its size a truss has at its far end","scale":"how large the plant of a wall is, 1 for what people work on, 0.05..40","dense":"0..1 how much of it, default 0.6","seed":"variation"})J"));
    o["remove"] = op_spec("Take a part away.", Json::parse(R"({"id":"part; omit for all"})"));
    return d;
  }
  Json call(Context& ctx, const std::string& op, const Json& a) override {
    Json r = Json::object();
    if (op == "set") {
      auto it = parts_.end();
      if (a.has("id")) {
        it = std::find_if(parts_.begin(), parts_.end(), [&](const Part& p) { return p.id == a.integer("id", 0); });
        if (it == parts_.end()) throw Error("no part " + std::to_string(a.integer("id", 0)));
      } else if (parts_.size() >= 2000) throw Error("2000 parts at most");
      Build b = make(a);
      if (it == parts_.end()) parts_.push_back({next_++, {}, {}}), it = parts_.end() - 1;
      it->as = a, it->built = std::move(b);
      size_t n = 0;
      for (const auto& [name, m] : it->built.meshes) n += m.indices.size() / 3;
      r["id"] = it->id, r["triangles"] = double(n), r["boxes"] = it->built.boxes;
    } else if (op == "remove") {
      const size_t had = parts_.size();
      if (a.has("id")) std::erase_if(parts_, [&](const Part& p) { return p.id == a.integer("id", 0); });
      else parts_.clear();
      r["removed"] = double(had - parts_.size());
    } else throw Error("unknown fittings op '" + op + "'");
    tell(ctx);
    return r;
  }
  void present(Context&, Scene& scene) override {
    for (const char* finish : kFinishes) {
      Mesh all;
      for (const Part& p : parts_) {
        const auto it = p.built.meshes.find(finish);
        if (it == p.built.meshes.end()) continue;
        const Mesh& m = it->second;
        const uint32_t first = uint32_t(all.positions.size() / 3);
        all.positions.insert(all.positions.end(), m.positions.begin(), m.positions.end()), all.normals.insert(all.normals.end(), m.normals.begin(), m.normals.end());
        const std::string f = finish;
        const float own[3] = {f == "rust" ? .16f : f == "steel" ? .22f : .20f, f == "rust" ? .075f : f == "steel" ? .22f : .23f, f == "rust" ? .035f : f == "steel" ? .22f : .22f};
        for (size_t i = 0; i < m.colors.size(); ++i) all.colors.push_back(m.colors[i] * own[i % 3]);
        for (uint32_t i : m.indices) all.indices.push_back(first + i);
      }
      if (all.indices.empty()) continue;
      all.name = std::string("fittings.") + finish;
      all.material = std::string(finish) == "steel" ? Material{.45f, .8f, 0, .5f} : std::string(finish) == "rust" ? Material{.85f, .25f, 0, .4f} : Material{.7f, 0, 0, .45f};
      scene.add(std::move(all));
    }
  }
  Json save(const Context&) const override {
    Json s = Json::object(), all = Json::array();
    for (const Part& p : parts_) {
      Json j = Json::object();
      j["id"] = p.id, j["as"] = p.as;
      all.push(std::move(j));
    }
    s["parts"] = std::move(all), s["next"] = next_;
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    parts_.clear(), next_ = s.integer("next", 1);
    for (const Json& j : s.get("parts").items()) parts_.push_back({j.integer("id", 0), j.get("as"), make(j.get("as"))});
    if (!parts_.empty()) tell(ctx);
  }
};

TESSERA_ENGINE(Fittings, "fittings")

}  // namespace
}  // namespace tessera
