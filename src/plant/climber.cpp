// Runners grow in order of the way they have come, so that a plant only ever
// adds to what it was. Each draws its own random numbers.
#include "tessera/plant/climber.hpp"

#include <algorithm>
#include <cmath>
#include <queue>
#include <unordered_map>

#include "tessera/kernel/rays.hpp"
#include "tessera/kernel/stage.hpp"

namespace tessera::plant {
namespace {

struct Habit {
  double leaf, girth;           // m: length of a blade, half the width of an old stem
  double side, twig;            // chance of a side shoot at each joint of a lead, of a shoot
  uint32_t low, high, young;    // blades from old and shaded to lit, and new ones
  uint32_t fall_low, fall_high;  // in autumn; 0 for an evergreen
};
const Habit kHabits[] = {{.11, .013, .68, .5, 0x16300f, 0x35601f, 0x6d9438, 0, 0},
                         {.15, .015, .64, .5, 0x204718, 0x4f7d2a, 0x86a644, 0x8c1f14, 0xd9682a},
                         {.18, .012, .6, .5, 0x1f431a, 0x4b782c, 0x7f9f40, 0x8a1814, 0xcc4a20}};
constexpr double kStep = .1;           // m between joints
constexpr size_t kMostNodes = 9000;    // of one plant
constexpr double kFine = 5, kMiddle = 24;  // metres from the eye: lobes drawn, every blade drawn

uint32_t mix(uint32_t a, uint32_t b) {
  uint32_t h = a ^ (b * 0x9e3779b9u);
  h = (h ^ (h >> 16)) * 0x85ebca6bu;
  h = (h ^ (h >> 13)) * 0xc2b2ae35u;
  return h ^ (h >> 16);
}
double part(uint32_t key, uint32_t salt) { return mix(key, salt) / 4294967296.0; }

V3 along(V3 v, V3 n) { return v - n * dot(v, n); }
V3 turned(V3 v, V3 about, double angle) { return v * std::cos(angle) + cross(about, v) * std::sin(angle) + about * (dot(about, v) * (1 - std::cos(angle))); }

V3 nearest(V3 p, V3 a, V3 b, V3 c) {
  const V3 ab = b - a, ac = c - a, ap = p - a;
  const double d1 = dot(ab, ap), d2 = dot(ac, ap);
  if (d1 <= 0 && d2 <= 0) return a;
  const V3 bp = p - b;
  const double d3 = dot(ab, bp), d4 = dot(ac, bp);
  if (d3 >= 0 && d4 <= d3) return b;
  const double vc = d1 * d4 - d3 * d2;
  if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
  const V3 cp = p - c;
  const double d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0 && d5 <= d6) return c;
  const double vb = d5 * d2 - d1 * d6;
  if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
  const double va = d3 * d6 - d5 * d4;
  if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
  const double sum = va + vb + vc;
  return std::fabs(sum) < 1e-18 ? a : a + ab * (vb / sum) + ac * (vc / sum);
}

// What the runners feel: the triangles within reach.
class Skin {
 public:
  Skin(const Mesh& m, V3 root, double reach) {
    std::vector<Bounds> boxes;
    auto at = [&](uint32_t i) { return V3{m.positions[i * 3], m.positions[i * 3 + 1], m.positions[i * 3 + 2]}; };
    for (size_t f = 0; f + 2 < m.indices.size(); f += 3) {
      const V3 a = at(m.indices[f]), b = at(m.indices[f + 1]), c = at(m.indices[f + 2]);
      if (len(nearest(root, a, b, c) - root) > reach) continue;
      V3 n = cross(b - a, c - a);
      if (len(n) < 1e-12) continue;
      const float* q = &m.normals[size_t(m.indices[f]) * 3];
      n = unit(n);
      if (dot(n, {q[0], q[1], q[2]}) < 0) n = n * -1;
      Bounds box;
      box.add(a), box.add(b), box.add(c);
      tris_.push_back({a, b, c, n}), boxes.push_back(box);
    }
    if (!tris_.empty()) tree_.build(boxes);
  }
  bool empty() const { return tris_.empty(); }
  // Distance along a unit vector to what it meets; its normal faces the origin.
  double ray(V3 from, V3 way, double far, V3& normal) const {
    const Ray r(from, way);
    int which = -1;
    const double t = tree_.ray(r, far, which, [&](int i) { return r.triangle(tris_[size_t(i)].a, tris_[size_t(i)].b, tris_[size_t(i)].c); });
    if (which < 0 || t > far) return 1e18;
    normal = tris_[size_t(which)].n;
    if (dot(normal, way) > 0) normal = normal * -1;
    return t;
  }
  bool foot(V3 p, double reach, const ClimbRoom& room, V3& at, V3& out) const {
    double best = reach;
    for (const Tri& t : tris_) {
      if (std::fabs(t.n.y) > .9) continue;
      const V3 q = nearest(p, t.a, t.b, t.c);
      const double d = len(q - p);
      if (d < best && room(q, t.n) > .05) best = d, at = q, out = t.n;
    }
    return best < reach;
  }

 private:
  struct Tri {
    V3 a, b, c, n;
  };
  std::vector<Tri> tris_;
  Tree tree_;
};

struct Stance {
  V3 at, out, way;
};

// One step over the surface: across small ledges and hollows, round outer
// corners, up what stands in the way. False where there is no hold.
bool step(const Skin& skin, const Stance& s, V3 way, double length, Stance& to) {
  constexpr double kUnder = -.3;  // no hold on undersides
  V3 n, wall;
  double met = 1e18;
  for (double lift : {.03, .13, .3}) {
    const V3 from = s.at + s.out * lift;
    const double ahead = skin.ray(from, way, length + .03, n);
    if (ahead < length + .03) {
      if (lift < .1) met = ahead, wall = n;
      continue;
    }
    const V3 over = from + way * length;
    const double down = skin.ray(over, s.out * -1, lift + .2, n);
    if (down < 1e17) {
      if (n.y < kUnder || dot(n, s.out) < -.2) continue;
      to.at = over - s.out * down, to.out = n;
    } else {
      if (lift > .1) continue;
      const double back = skin.ray(over - s.out * (lift + .05), way * -1, length + .12, n);
      if (back > 1e17 || n.y < kUnder) continue;
      to.at = over - s.out * (lift + .05) - way * back, to.out = n;
    }
    V3 next = along(way, to.out);
    if (len(next) < .35) next = along(s.out * -1, to.out);
    to.way = unit(next);
    return len(to.at - s.at) > .01 && len(next) > 1e-6;
  }
  if (met > 1e17 || wall.y < kUnder) return false;
  to.at = s.at + s.out * .03 + way * std::max(0.0, met - .001), to.out = wall;
  const V3 next = along(way + s.out * 1.2, wall);
  to.way = unit(next);
  return len(to.at - s.at) > .01 && len(next) > .1;
}

struct Tip {
  double s;
  uint32_t key;
  int node;
  V3 way;
  int rank;
  double left, bend, side;
  bool operator<(const Tip& o) const { return s != o.s ? s > o.s : key > o.key; }
};

struct Cells {  // points by cubes
  double size;
  std::unordered_map<uint64_t, std::vector<int>> at;
  static uint64_t key(int x, int y, int z) { return uint64_t(uint32_t(x * 73856093)) << 32 ^ uint64_t(uint32_t(y * 19349663)) << 16 ^ uint64_t(uint32_t(z * 83492791)); }
  int of(double v) const { return int(std::floor(v / size)); }
  void put(V3 p, int i) { at[key(of(p.x), of(p.y), of(p.z))].push_back(i); }
  template <class F>
  bool any(V3 p, F&& f) const {
    for (int a = -1; a <= 1; ++a)
      for (int b = -1; b <= 1; ++b)
        for (int c = -1; c <= 1; ++c) {
          const auto it = at.find(key(of(p.x) + a, of(p.y) + b, of(p.z) + c));
          if (it == at.end()) continue;
          for (int i : it->second)
            if (f(i)) return true;
        }
    return false;
  }
};

}  // namespace

std::vector<Climber> read_climbers(const Context& ctx) {
  std::vector<Climber> out;
  const auto it = ctx.records.find("flora.climbers");
  if (it == ctx.records.end()) return out;
  for (const Json& e : it->second.items()) {
    Climber c;
    c.kind = std::clamp(int(e[0].number()), 0, kClimberKinds - 1), c.x = e[1].number(), c.z = e[2].number(), c.length = clamp(e[3].number(), 0, kLongest);
    c.density = clamp(e[4].number(), 0, 2), c.seed = uint32_t(e[5].number()), c.on = std::clamp(int(e[6].number()), 0, 2);
    out.push_back(c);
  }
  return out;
}

int climber_season(const Context& ctx) {
  const auto weather = ctx.records.find("weather.state");
  if (weather == ctx.records.end() || !weather->second.is_object()) return kGreen;
  const std::string text = weather->second.text("season", "");
  return text == "autumn" ? kAutumn : text == "winter" ? kBare : kGreen;
}

void Climbers::grow(const Context& ctx, Kept& k, const Climber& c, const Mesh& host, const ClimbRoom& room) {
  k.nodes.clear(), k.leaves.clear();
  const Habit& habit = kHabits[c.kind];
  // Bare rock leans over the ground it stands in place of.
  auto buried = [&](V3 p, double by) { return c.on != kOnRock && p.y < ctx.height(p.x, p.z) + by; };
  const V3 root{c.x, ctx.height(c.x, c.z) + .1, c.z};
  const Skin skin(host, root, kRootReach + c.length + .5);
  Node first;
  if (skin.empty() || !skin.foot(root, kRootReach, room, first.at, first.out)) return;
  first.way = unit(along({0, 1, 0}, first.out)), first.key = mix(c.seed, 7);
  k.nodes.push_back(first);
  Cells taken{.12, {}};
  taken.put(first.at, 0);
  std::priority_queue<Tip> tips;
  for (int i = 0; i < 3; ++i) {
    const uint32_t key = mix(first.key, uint32_t(i + 1));
    tips.push({i * .35, key, 0, unit(turned(first.way, first.out, (i == 0 ? 0 : i == 1 ? .75 : -.75) + .5 * (part(key, 1) - .5))), 0, 1e9, 0, i == 1 ? 1. : -1.});
  }
  while (!tips.empty() && k.nodes.size() < kMostNodes) {
    Tip t = tips.top();
    tips.pop();
    if (t.s > c.length) break;
    const Node from = k.nodes[size_t(t.node)];
    const uint32_t key = mix(t.key, 101);
    // It wanders, and is drawn up to the light.
    t.bend = t.bend * .6 + (part(key, 2) - .5) * .7;
    V3 way = unit(along(turned(t.way, from.out, clamp(t.bend, -.6, .6)) + V3{0, t.rank == 0 ? .14 : .06, 0}, from.out));
    Stance to;
    bool found = false;
    for (double angle : {0., .54, -.54, .99, -.99, 1.45, -1.45}) {
      const V3 d = turned(way, from.out, angle * t.side);
      if (!step(skin, {from.at, from.out, way}, d, kStep, to)) continue;
      if (buried(to.at, .02) || room(to.at, to.out) < .05) continue;
      if (taken.any(to.at, [&](int i) {  // others stand there already
            const Node& q = k.nodes[size_t(i)];
            return i != t.node && i != from.parent && len(q.at - to.at) < (t.rank == 0 ? .055 : .08);
          })) continue;
      found = true;
      if (std::fabs(angle) > .1) t.side = angle * t.side > 0 ? 1 : -1;
      break;
    }
    if (!found) continue;
    Node node;
    const double went = std::max(kStep * .5, len(to.at - from.at));
    node.at = to.at, node.out = to.out, node.way = to.way, node.s = t.s + went, node.parent = t.node, node.rank = t.rank, node.key = key;
    const int here = int(k.nodes.size());
    k.nodes.push_back(node), taken.put(node.at, here);
    if (t.rank < 2 && part(key, 3) < (t.rank == 0 ? habit.side : habit.twig) * std::min(1.4, .3 + .7 * c.density)) {
      const uint32_t own = mix(key, 11);
      const double side = part(key, 4) < .5 ? 1 : -1;
      const bool lead = t.rank == 0 && part(key, 5) < .09;
      const V3 off = unit(cross(node.out, node.way) * side + node.way * (.2 + .9 * part(key, 6)));
      tips.push({node.s + .1 + .5 * part(key, 7), own, here, off, lead ? 0 : t.rank + 1, lead ? 1e9 : t.rank == 0 ? .5 + 1.6 * part(key, 8) : .2 + .6 * part(key, 8), 0, side});
    }
    t.left -= went;
    if (t.left > 0) tips.push({node.s, key, here, node.way, t.rank, t.left, t.bend, t.side});
  }

  // Blades, thinned where they would lie on each other.
  Cells grid{habit.leaf * .8, {}};
  std::vector<V3> middle;
  for (size_t i = 1; i < k.nodes.size(); ++i) {
    const Node& p = k.nodes[i];
    for (uint32_t b = 0; b < 5; ++b) {
      const uint32_t key = mix(p.key, 31 + b);
      if (part(key, 1) > c.density * (.95 - .13 * b)) continue;
      const double side = (i + b) % 2 ? 1 : -1, size = habit.leaf * (.7 + .55 * part(key, 2)) * (1 - .25 * p.rank / 2.);
      V3 aim = along(cross(p.out, p.way) * (side * (.5 + .6 * part(key, 3))) + p.way * (.7 * part(key, 4) - .2) + V3{0, -.35 - .45 * part(key, 5), 0}, p.out);
      if (len(aim) < .1) continue;
      Leaf l;
      l.aim = unit(aim), l.out = p.out;
      l.foot = p.at + l.aim * (size * .3) + p.out * (.018 + .045 * part(key, 6));
      l.size = size, l.tone = part(key, 7), l.turn = part(key, 8) - .5, l.s = p.s, l.key = key;
      const V3 mid = l.foot + l.aim * (size * .45);
      if (room(mid - p.out * .03, p.out) < size * .35) continue;
      if (buried(mid, size * .4)) continue;
      if (grid.any(mid, [&](int q) { return len(middle[size_t(q)] - mid) < size * .4; })) continue;
      grid.put(mid, int(middle.size())), middle.push_back(mid), k.leaves.push_back(l);
    }
  }
}

void Climbers::draw(Kept& k, const Climber& c, const double* eye, int season) {
  const Habit& habit = kHabits[c.kind];
  auto away = [&](V3 p) { return eye ? len(p - V3{eye[0], eye[1], eye[2]}) : kMiddle * .5; };
  auto put = [](Mesh& m, V3 p, V3 n, const double* color, double bright) {
    m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)});
    m.normals.insert(m.normals.end(), {float(n.x), float(n.y), float(n.z)});
    for (int q = 0; q < 3; ++q) m.colors.push_back(float(color[q] * bright));
    return uint32_t(m.positions.size() / 3 - 1);
  };
  double bark[3], green[3];
  MeshBuilder::rgb(0x6a5340, 1, bark), MeshBuilder::rgb(0x6f8a45, 1, green);

  // Stems lie on the wall: two sides that meet in a ridge, nothing beneath.
  Mesh& stems = k.stems;
  stems = Mesh();
  stems.material = {.85f, 0, 0, .2f};
  for (size_t i = 1; i < k.nodes.size(); ++i) {
    const Node &b = k.nodes[i], &a = k.nodes[size_t(b.parent)];
    const double far = away(b.at);
    if (far > (b.rank == 0 ? 40 : b.rank == 1 ? 14 : 6)) continue;
    auto ring = [&](const Node& p, V3 way, uint32_t out[3]) {
      const double age = 1 - std::exp(-std::max(0.0, c.length - p.s) / 3);
      const double r = habit.girth * (b.rank == 0 ? 1 : b.rank == 1 ? .42 : .2) * (.25 + .75 * age) * (1 + .06 * c.length);
      const V3 side = unit(cross(p.out, way));
      double color[3];
      for (int q = 0; q < 3; ++q) color[q] = green[q] + (bark[q] - green[q]) * eased(age * 2.5);
      const double tone = .8 + .4 * part(p.key, 21);
      out[0] = put(stems, p.at - side * r, unit(side * -1 + p.out * .4), color, tone * .8);
      out[1] = put(stems, p.at + p.out * (r * 1.7), p.out, color, tone);
      out[2] = put(stems, p.at + side * r, unit(side + p.out * .4), color, tone * .8);
    };
    uint32_t u[3], v[3];
    ring(a, a.rank == b.rank && b.parent ? a.way : unit(along(b.at - a.at, a.out)), u), ring(b, b.way, v);
    for (int q = 0; q < 2; ++q) stems.indices.insert(stems.indices.end(), {u[q], u[q + 1], v[q + 1], u[q], v[q + 1], v[q]});
  }

  Mesh& blades = k.blades;
  blades = Mesh();
  blades.material = {.55f, 0, .12f, .35f};
  blades.double_sided = blades.thin = true;
  if (season == kBare && habit.fall_low) return;  // bare in winter
  double low[3], high[3], young[3], red[3], gold[3];
  MeshBuilder::rgb(habit.low, 1, low), MeshBuilder::rgb(habit.high, 1, high), MeshBuilder::rgb(habit.young, 1, young);
  MeshBuilder::rgb(habit.fall_low, 1, red), MeshBuilder::rgb(habit.fall_high, 1, gold);
  // Half of each outline from the foot to the tip: across, along.
  static const std::vector<std::pair<double, double>> kIvy{{.3, -.1}, {.42, .1}, {.38, .24}, {.54, .5}, {.25, .6}}, kThree{{.3, .02}, {.46, .45}, {.4, .8}, {.16, .68}}, kPlain{{.47, .4}};
  for (const Leaf& l : k.leaves) {
    const double far = away(l.foot), share = clamp(kMiddle / far, .15, 1);
    if (part(l.key, 41) > share) continue;
    const double size = l.size / std::sqrt(share) * (.3 + .7 * eased((c.length - l.s) / .8));
    double color[3];
    const double fresh = 1 - eased((c.length - l.s) / .7);
    for (int q = 0; q < 3; ++q) {
      color[q] = low[q] + (high[q] - low[q]) * l.tone;
      if (season == kAutumn && habit.fall_low) color[q] += (red[q] + (gold[q] - red[q]) * l.tone * l.tone - color[q]) * (l.turn > .38 ? .35 : 1);
      else color[q] += (young[q] - color[q]) * .8 * fresh;
    }
    const V3 aim = unit(turned(l.aim, l.out, l.turn * .8) + l.out * (.12 + .2 * l.tone)), side = unit(cross(aim, l.out)), face = cross(side, aim);
    const V3 light = unit(face + V3{0, .35, 0});
    // Each half falls away from the rib, and the tip bends back to the wall.
    auto at = [&](double u, double v, double s) { return l.foot + (side * u + aim * v) * s + face * (s * (.05 - .22 * std::fabs(u) - .12 * v * v)); };
    auto blade = [&](const std::vector<std::pair<double, double>>& half, double s, bool ribs, double turn) {
      const double co = std::cos(turn), si = std::sin(turn);
      auto place = [&](double u, double v) { return at(u * co + v * si, v * co - u * si, s); };
      const uint32_t foot = put(blades, place(0, ribs ? .04 : -.04), light, color, .8), tip = put(blades, place(0, 1), light, color, 1.1);
      const uint32_t rib = ribs ? put(blades, place(0, .42), light, color, 1.35) : 0;
      for (double hand : {-1., 1.}) {
        uint32_t last = foot;
        const V3 lit = unit(light + side * (hand * .35));
        for (const auto& [u, v] : half) {
          const uint32_t next = put(blades, place(u * hand, v), lit, color, .95);
          if (ribs) blades.indices.insert(blades.indices.end(), {rib, last, next});
          else if (last == foot) blades.indices.insert(blades.indices.end(), {foot, next, tip});
          last = next;
        }
        if (ribs) blades.indices.insert(blades.indices.end(), {rib, last, tip});
      }
    };
    if (c.kind == 2 && far < kMiddle)  // five leaflets from one point, fewer farther off
      for (int j = far < kFine ? -2 : -1; j <= (far < kFine ? 2 : 1); ++j) {
        static const std::vector<std::pair<double, double>> kSlim{{.19, .55}}, kWide{{.3, .5}};
        blade(far < kFine ? kSlim : kWide, size * (1 - .13 * std::abs(j)), false, j * (far < kFine ? .62 : .9));
      }
    else if (far < kFine) blade(c.kind == 0 ? kIvy : kThree, size, true, 0);
    else blade(kPlain, size, false, 0);
  }
}

void Climbers::add(const Context& ctx, Scene& scene, int number, const Climber& c, int season, uint64_t mark, const std::function<Mesh()>& host, const ClimbRoom& room) {
  const std::string name = scene.from + ".climber." + std::to_string(number);
  const float ground = float(ctx.height(c.x, c.z));
  const double own[] = {double(c.kind), c.x, c.z, c.length, c.density, double(c.seed), double(c.on), ground};
  const uint64_t parts[] = {mark, mark_of(own, sizeof own)};
  const uint64_t now = mark_of(parts, sizeof parts);
  Kept& k = kept_[name];
  k.used = true;
  const bool anew = k.mark != now;
  if (anew) k.mark = now, grow(ctx, k, c, host(), room);
  if (k.nodes.size() < 2) return;
  double from[4] = {0, 0, 0, double(season)};
  if (scene.has_eye) {  // the farther off, the less a step of the eye changes
    double near = 1e18;
    for (const Node& p : k.nodes) near = std::min(near, len(p.at - V3{scene.eye[0], scene.eye[1], scene.eye[2]}));
    const double pace = .5 * std::exp2(std::floor(std::log2(std::max(1.0, near * .4))));
    for (int q = 0; q < 3; ++q) from[q] = std::round(scene.eye[q] / pace) * pace;
  }
  const uint64_t drawn = mark_of(from, sizeof from) ^ uint64_t(scene.has_eye);
  if (anew || k.drawn != drawn) k.drawn = drawn, draw(k, c, scene.has_eye ? from : nullptr, season), k.stems.name = name + ".stems", k.blades.name = name + ".leaves";
  if (!k.stems.indices.empty()) scene.add(k.stems);
  if (!k.blades.indices.empty()) scene.add(k.blades);
}

void Climbers::sweep() {
  for (auto it = kept_.begin(); it != kept_.end();)
    if (it->second.used) it->second.used = false, ++it;
    else it = kept_.erase(it);
}

}  // namespace tessera::plant
