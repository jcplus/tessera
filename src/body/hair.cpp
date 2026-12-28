#include "tessera/body/hair.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "shell.hpp"
#include "tessera/body/body.hpp"
#include "tessera/body/locks.hpp"

namespace tessera::body {
namespace {

constexpr int kPoints = 18;  // of a guide
constexpr double kTurn = 6.283185307179586;
const V3 kCrown{.012, 1.700, -.030};  // the whorl, on the standard body

V3 turned(const float* m, V3 v) { return {m[0] * v.x + m[4] * v.y + m[8] * v.z, m[1] * v.x + m[5] * v.y + m[9] * v.z, m[2] * v.x + m[6] * v.y + m[10] * v.z}; }
V3 spun(double yaw, V3 v) { const double c = std::cos(yaw), s = std::sin(yaw); return {c * v.x + s * v.z, v.y, c * v.z - s * v.x}; }
// Turns v as the shortest turn takes a to b, both of length one.
V3 swung(V3 a, V3 b, V3 v) {
  const V3 k = cross(a, b);
  const double c = dot(a, b);
  if (c < -.9999) return v * -1;
  return v * c + cross(k, v) + k * (dot(k, v) / (1 + c));
}

struct Dice {
  uint32_t s;
  double operator()() { return s = s * 1664525u + 1013904223u, double(s >> 8) / double(1 << 24); }
};

// How far a place is outside a part of the body, in its own axes, and which way is out.
struct Field {
  V3 from;
  double cell = .012;
  int n[3] = {0, 0, 0};
  std::vector<float> far;
  double least = -1e9, most = 1e9;  // the heights between which it is closed
  // `whole`: places on the closed body with the way out there, as long as the
  // patch of skin about each is wide.
  void fill(const std::vector<std::pair<V3, V3>>& skin, const std::vector<std::pair<V3, V3>>& whole, V3 lo, V3 hi, double size) {
    cell = size, from = lo;
    const double span[] = {hi.x - lo.x, hi.y - lo.y, hi.z - lo.z};
    for (int k = 0; k < 3; ++k) n[k] = std::max(2, int(std::ceil(span[k] / cell)) + 1);
    far.resize(size_t(n[0]) * n[1] * n[2]);
    size_t o = 0;
    for (int z = 0; z < n[2]; ++z)
      for (int y = 0; y < n[1]; ++y)
        for (int x = 0; x < n[0]; ++x) {
          const V3 q = lo + V3{x * cell, y * cell, z * cell};
          double best = 1e9, off = 1;
          for (const auto& [p, out] : skin) {
            const V3 d = q - p;
            if (const double l = dot(d, d); l < best) best = l, off = dot(d, out) < 0 ? -1 : 1;
          }
          if (best > 2.2 * cell * cell) {
            // Farther off the nearest place does not tell: how much of all round it is skin seen from within.
            double seen = 0;
            for (const auto& [p, out] : whole) {
              const V3 d = p - q;
              const double l = dot(d, d) + 1e-9;
              seen += dot(d, out) / (l * std::sqrt(l));
            }
            off = seen > kTurn ? -1 : 1;
          }
          far[o++] = float(off * std::sqrt(best));
        }
  }
  double at(V3 p, V3* out) const {
    if (p.y < least || p.y > most) return 1;
    double u[3] = {(p.x - from.x) / cell, (p.y - from.y) / cell, (p.z - from.z) / cell};
    int i[3];
    for (int k = 0; k < 3; ++k) {
      if (!(u[k] >= 0) || u[k] >= n[k] - 1) return 1;
      i[k] = int(u[k]), u[k] -= i[k];
    }
    double c[2][2][2];
    for (int z = 0; z < 2; ++z)
      for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x) c[z][y][x] = far[(size_t(i[2] + z) * n[1] + size_t(i[1] + y)) * n[0] + size_t(i[0] + x)];
    const auto mix = [](double a, double b, double t) { return a + (b - a) * t; };
    const double y0 = mix(mix(c[0][0][0], c[0][0][1], u[0]), mix(c[0][1][0], c[0][1][1], u[0]), u[1]), y1 = mix(mix(c[1][0][0], c[1][0][1], u[0]), mix(c[1][1][0], c[1][1][1], u[0]), u[1]);
    if (out) {
      const auto slope = [&](int k) {
        double s = 0;
        for (int a = 0; a < 2; ++a)
          for (int b = 0; b < 2; ++b) {
            const int p1 = (k + 1) % 3, p2 = (k + 2) % 3;
            int lo[3], hi[3];
            lo[k] = 0, hi[k] = 1, lo[p1] = hi[p1] = a, lo[p2] = hi[p2] = b;
            s += (c[hi[2]][hi[1]][hi[0]] - c[lo[2]][lo[1]][lo[0]]) * (a ? u[p1] : 1 - u[p1]) * (b ? u[p2] : 1 - u[p2]);
          }
        return s;
      };
      *out = unit(V3{slope(0), slope(1), slope(2)});
    }
    return mix(y0, y1, u[2]);
  }
};

}  // namespace

HairCut read_hair(const Json& j) {
  if (!j.is_object()) throw Error("hair is an object with a style");
  HairCut c;
  c.style = j.text("style", c.style), c.tie = j.text("tie", c.tie);
  if (c.style != "strands" && c.style != "cards" && c.style != "tufts") throw Error("style must be strands, cards or tufts");
  if (c.tie != "none" && c.tie != "tail" && c.tie != "twin") throw Error("tie must be none, tail or twin");
  c.look = j.text("look", c.look);
  if (c.look != "" && c.look != "natural" && c.look != "drawn") throw Error("look must be natural or drawn");
  c.length = j.num("length", c.length), c.part = j.num("part", c.part);
  if (!(c.length >= .02 && c.length <= 1)) throw Error("length must be 0.02..1 metres");
  if (!(c.part >= -1 && c.part <= 1)) throw Error("part must be -1..1");
  for (auto [name, to] : {std::pair<const char*, double*>{"density", &c.density}, {"volume", &c.volume}, {"wave", &c.wave}, {"curl", &c.curl}, {"fringe", &c.fringe}, {"stiff", &c.stiff}, {"clump", &c.clump}}) {
    *to = j.num(name, *to);
    if (!(*to >= 0 && *to <= 1)) throw Error(std::string(name) + " must be 0..1");
  }
  if (j.has("color")) c.color = int(j.num("color", 0)) & 0xffffff;
  return c;
}

Json describe(const HairCut& c) {
  Json o = Json::object();
  o["style"] = c.style, o["look"] = c.drawn() ? "drawn" : "natural", o["tie"] = c.tie, o["length"] = c.length, o["density"] = c.density, o["volume"] = c.volume, o["wave"] = c.wave, o["curl"] = c.curl, o["fringe"] = c.fringe, o["stiff"] = c.stiff,
  o["clump"] = c.clump, o["part"] = c.part;
  if (c.color >= 0) o["color"] = c.color;
  return o;
}

Json describe_hair() {
  return Json::parse(R"({"style":{"strands":"single hairs, a few thousand, each a ribbon turned to the eye","cards":"broader bands, a few hundred","tufts":"the scalp in regions, each one closed pointed tuft with a ridge, as in drawn figures"},
    "look":{"natural":"lit as fibres; the default of strands and cards","drawn":"lit in two tones, as in drawn figures, with one bright ring about the head; the default of tufts"},
    "tie":{"none":"loose","tail":"drawn back to one tail","twin":"to two, one on each side"},"length":"metres on someone 1.75 m tall, 0.02..1","density":"0..1","volume":"0..1, how far it stands off the head","wave":"0..1","curl":"0..1",
    "fringe":"0 swept aside .. 1 down to the eyes","stiff":"0 falls freely .. 1 keeps its set","clump":"0 each for itself .. 1 the ends run together","part":"-1..1, from the right side to the left","color":"sRGB, default that of the body"})");
}

struct Hair::Impl {
  struct Root {
    V3 at, n, rest;  // on the standing body; rest: on the standard one
    int by[3] = {0, 0, 0};
    float w[3] = {1, 0, 0};
    float tone = 1, turn = 0, reach = 1;
    int lock = 0;  // the root whose end its own runs to
  };
  HairCut cut;
  double s = 1, lift = .01;
  Field head, trunk;
	double browScale = 0;
  int on_head = 0, on_chest = 0;
  V3 head_bind, chest_bind;
  std::vector<V3> set;            // guides on the standing body
  std::vector<V3> x, v;           // now, in the world
  std::vector<V3> drawn_in;       // how far each was drawn to its length, for the last step
  std::vector<V3> root_n;
  std::vector<double> step_of;    // metres between two points of a guide
  std::vector<int> tied;          // the first point of a guide that is free
  std::vector<float> hangs;       // 0 lies on the head .. 1 hangs by its weight
  std::vector<std::array<int, 4>> near;
  std::vector<Root> roots;
  Shell cap;                      // the skin hair grows on
  std::vector<std::vector<int>> tufts;
  double color[3] = {.1, .08, .06};
  bool settled = false;
  Pose posed;
  Stance stood;

  double cheek = 0;  // half the width of the face
  V3 flung{0, 0, 0};  // how fast the head went last
  size_t count() const { return step_of.size(); }
  // How far a place takes part in the way of its root: the ends less, and what lies on the shoulders not at all.
  double hold(size_t g, int i) const { return (1 - .6 * double(i) / (kPoints - 1)) * (1 - smooth(ramp(head_bind.y + .02 * s - set[g * kPoints + size_t(i)].y, 0, .13 * s))); }

  V3 crown_flow(const V3& r, const V3& n) const {
    // Round the whorl first, then away from it.
    V3 way = r - kCrown;
    way.y -= .02;
    const double far = len(way);
    way = unit(way - n * dot(way, n));
    const double a = .9 * std::exp(-far / .035);
    return unit(way * std::cos(a) + cross(n, way) * std::sin(a));
  }

  void grow(const Design& d, const Human& h) {
    Shell all{h.points[1], h.tris[1]};
	if (d.get("sex") == 1 && d.get("female_base") >= .5)
		fit_scalp(all,h);
    s = h.scale;
    const bool hat = d.get("clothes") > .5 && d.get("hat") >= .5;
    lift = (.004 + .022 * cut.volume) * s * (hat ? .35 : 1);
    on_head = h.rig.find("head"), on_chest = h.rig.find("chest");
    head_bind = h.rig.bones[size_t(on_head)].head, chest_bind = h.rig.bones[size_t(on_chest)].head;
	if (d.get("sex") == 1 && d.get("female_base") >= .5 && cut.style == "tufts" && cut.fringe > .25) {
		double crown = head_bind.y;
		for (const Point& p : h.points[0])
			crown = std::max(crown,p.p.y);
		browScale = (crown-head_bind.y)/.19;
	}
    std::vector<std::pair<V3, V3>> skull, torso;
    V3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9}, middle{};
    double about = 0;
    for (const Point& p : all.p) {
      if (p.eye > .5) continue;
      if (p.rest.y > 1.47 && p.ear < .6) skull.push_back({p.p, p.n}), lo = {std::min(lo.x, p.p.x), std::min(lo.y, p.p.y), std::min(lo.z, p.p.z)}, hi = {std::max(hi.x, p.p.x), std::max(hi.y, p.p.y), std::max(hi.z, p.p.z)};
      if (p.rest.y > 1.59 && p.rest.y < 1.64 && p.ear < .1) middle = middle + p.p, about += 1;
      if (p.rest.y < 1.53 && p.rest.y > 1.0 && p.arm < 1) torso.push_back({d.get("clothes") > .5 && p.rest.y < 1.43 ? p.p + p.n * (.012 * s) : p.p, p.n});
    }
    middle = middle * (1 / std::max(1., about)), cheek = std::max(.07 * s, 1.02 * (hi.x - lo.x) / 2);
    std::vector<std::pair<V3, V3>> whole;
	Shell closed{h.points[2],{}};
	if (d.get("sex") == 1 && d.get("female_base") >= .5)
		fit_scalp(closed,h);
    for (const Point& p : closed.p) whole.push_back({p.p, V3{0, 0, 0}});
    for (const Tri& t : h.tris[2]) {
      if (h.points[2][t[0]].eye > .5) continue;
      const V3 wide = cross(whole[t[1]].first - whole[t[0]].first, whole[t[2]].first - whole[t[0]].first) * (1. / 6);
      for (uint32_t k : t) whole[k].second = whole[k].second + wide;
    }
    const V3 air{.05 * s, .05 * s, .05 * s};
    head.fill(skull, whole, lo - air, hi + air, .011 * s);
    V3 a{1e9, 1e9, 1e9}, b{-1e9, -1e9, -1e9};
    for (const auto& [p, n] : torso) a = {std::min(a.x, p.x), std::min(a.y, p.y), std::min(a.z, p.z)}, b = {std::max(b.x, p.x), std::max(b.y, p.y), std::max(b.z, p.z)};
    trunk.fill(torso, whole, a - air, b + air, .016 * s);
    head.least = lo.y + .012 * s, trunk.most = b.y - .012 * s;

    // Places on the scalp with hair, by how thick it grows there: thin at the
    // line of the brow and the temples.
    const auto rim = [&](V3 p) {
      if (!hat) return true;
      const V3 o = p - middle;
      const double off = std::fabs(std::atan2(o.x, o.z)) * 57.29578, up = std::atan2(o.y, std::hypot(o.x, o.z)) * 57.29578;
      return up < 22 - 54 * smooth(ramp(off, 38, 84)) + 3 * smooth(ramp(off, 120, 180)) + 20;
    };
    cap = body::cut(all, [&](const Point& p) { return p.ear > .2 ? -.001 : hairline(p.rest, d.get("bald")); });
    std::vector<double> sum;
    double total = 0;
    for (const Tri& t : cap.t) sum.push_back(total += len(cross(cap.p[t[1]].p - cap.p[t[0]].p, cap.p[t[2]].p - cap.p[t[0]].p)) / 2);
    if (total <= 0) return;
    Dice dice{20261u};
    const auto pick = [&](Root& r) {
      const Tri& t = cap.t[size_t(std::lower_bound(sum.begin(), sum.end(), dice() * total) - sum.begin()) % cap.t.size()];
      double u = dice(), w = dice();
      if (u + w > 1) u = 1 - u, w = 1 - w;
      const Point p = between_points(between_points(cap.p[t[0]], cap.p[t[1]], u / std::max(1e-6, 1 - w)), cap.p[t[2]], w);
      r.at = p.p, r.n = p.n, r.rest = p.rest;
      return rim(p.p) && dice() < .25 + .75 * smooth(ramp(hairline(p.rest, d.get("bald")), 0, .012));
    };
    // Evenly: of a few places drawn, the one farthest from all others.
    const auto spread = [&](size_t many, int tries, std::vector<Root>& to) {
      const double wide = std::sqrt(total / double(many)) * 1.2;
      std::map<std::tuple<int, int, int>, std::vector<V3>> grid;
      const auto key = [&](V3 p) { return std::tuple<int, int, int>{int(std::floor(p.x / wide)), int(std::floor(p.y / wide)), int(std::floor(p.z / wide))}; };
      while (to.size() < many) {
        Root best;
        double most = -1;
        for (int k = 0; k < tries; ++k) {
          Root r;
          int guard = 0;
          while (!pick(r) && ++guard < 400) {}
          double least = wide * wide;
          const auto [i, j, l] = key(r.at);
          for (int dx = -1; dx <= 1; ++dx)
            for (int dy = -1; dy <= 1; ++dy)
              for (int dz = -1; dz <= 1; ++dz)
                if (const auto f = grid.find({i + dx, j + dy, l + dz}); f != grid.end())
                  for (const V3& q : f->second) least = std::min(least, dot(q - r.at, q - r.at));
          if (least > most) most = least, best = r;
        }
        grid[key(best.at)].push_back(best.at), to.push_back(best);
      }
    };
    std::vector<Root> lead;
    spread(cut.style == "tufts" ? 110 : 150, 10, lead);
    for (const Root& r : lead) comb(r, middle, hat);
    const auto apart = [&](const Root& a, const Root& b) { return low(a) != low(b) || temple(a) != temple(b) || (!low(a) && (cut.tie == "twin" || (a.rest.z > kCrown.z + .02 && b.rest.z > kCrown.z + .02)) && (a.rest.x > part_line()) != (b.rest.x > part_line())); };
    const auto neighbours = [&] {
      near.clear();
      for (size_t g = 0; g < lead.size(); ++g) {
        std::vector<std::pair<double, int>> by;
        for (size_t o = 0; o < lead.size(); ++o)
          if (o != g) by.push_back({dot(lead[g].at - lead[o].at, lead[g].at - lead[o].at) * (apart(lead[g], lead[o]) ? 1e3 : 1), int(o)});
        std::partial_sort(by.begin(), by.begin() + 4, by.end());
        near.push_back({by[0].second, by[1].second, by[2].second, by[3].second});
      }
    };
    neighbours();
    brush(middle, hat);
    // One that could not be laid clear of the body is left out.
    for (size_t g = lead.size(); g-- > 0;) {
      double deep = 0;
      for (int i = 2; i < kPoints; ++i) deep = std::min({deep, head.at(set[g * kPoints + size_t(i)], nullptr), trunk.at(set[g * kPoints + size_t(i)], nullptr)});
      if (deep > -.004 * s || lead.size() < 40) continue;
      const long f = long(g) * kPoints;
      set.erase(set.begin() + f, set.begin() + f + kPoints), hangs.erase(hangs.begin() + f, hangs.begin() + f + kPoints);
      lead.erase(lead.begin() + long(g)), root_n.erase(root_n.begin() + long(g)), step_of.erase(step_of.begin() + long(g)), tied.erase(tied.begin() + long(g));
    }
    neighbours();

    const size_t many = cut.style == "strands" ? size_t(1200 + 4200 * cut.density) : cut.style == "cards" ? size_t(220 + 560 * cut.density) : 900;
    spread(many, 4, roots);
    const double line = part_line();
    for (Root& r : roots) {
      // It goes with the three guides about it, on its own side of the parting.
      std::vector<std::pair<double, int>> by;
      for (size_t g = 0; g < lead.size(); ++g) {
        const double other = apart(r, lead[g]) ? 1e3 : 1;
        by.push_back({dot(lead[g].at - r.at, lead[g].at - r.at) * other, int(g)});
      }
      std::partial_sort(by.begin(), by.begin() + 3, by.end());
      double w = 0;
      for (int k = 0; k < 3; ++k) r.by[k] = by[size_t(k)].second, r.w[k] = float(1 / (by[size_t(k)].first + 1e-7 * s)), w += r.w[k];
      for (float& q : r.w) q = float(q / w);
      r.tone = float(.72 + .56 * dice()), r.turn = float(dice() * kTurn), r.reach = float(1 - .22 * dice() * dice());
    }
    // One that would hang down the middle of the face, not being of the fringe, is left out.
    if (cut.style != "tufts")
      std::erase_if(roots, [&](const Root& r) {
        if (low(r) || r.rest.z < 0) return false;
        for (int i = 2; i < kPoints; ++i) {
          V3 p{0, 0, 0};
          for (int k = 0; k < 3; ++k) {
            const size_t o = size_t(r.by[k]) * kPoints;
            p = p + (set[o + size_t(i)] + (r.at - set[o]) * (cut.tie == "none" ? close_in(double(i) / (kPoints - 1)) : .3)) * r.w[k];
          }
          p = p - middle;
          if (p.z > .045 * s && std::fabs(p.x) < .74 * cheek && p.y < .035 * s && p.y > -.13 * s) return true;
        }
        return false;
      });
    // Ends run together by locks of about a dozen.
    const size_t locks = std::max<size_t>(1, roots.size() / 14);
    for (size_t i = 0; i < roots.size(); ++i) {
      double least = 1e9;
      for (size_t k = 0; k < locks; ++k)
        if (const double l = dot(roots[k].at - roots[i].at, roots[k].at - roots[i].at); l < least) least = l, roots[i].lock = int(k);
    }
    if (cut.style == "tufts") regions(line);
  }

  // The way on where the shoulders are under it: along them, not into them.
  V3 slide(V3 p, V3 go, double each) const {
    V3 n;
    if (trunk.at(p + go * each, &n) > .008 * s) return go;
    const V3 on = go - n * std::min(0., dot(go, n) - .08);
    return len(on) > .05 ? unit(on) : unit(V3{n.x, 0, n.z} + go * .1);
  }

  // Each guide runs more like those beside it, and more evenly along its own way.
  void brush(V3 middle, bool hat) {
    (void)middle;
    for (int round = 0; round < 6; ++round) {
      const std::vector<V3> was = set;
      for (size_t g = 0; g < count(); ++g) {
        V3 p = was[g * kPoints];
        for (int i = 1; i < kPoints; ++i) {
          const auto run = [&](size_t k, int at) { return unit(was[k * kPoints + size_t(at)] - was[k * kPoints + size_t(at) - 1]); };
          V3 way = run(g, i) * 2;
          if (i > 1) way = way + run(g, i - 1);
          if (i + 1 < kPoints) way = way + run(g, i + 1);
          for (int m : near[g]) way = way + run(size_t(m), i) * .75;
          V3 q = p + slide(p, unit(way), step_of[g]) * step_of[g], n;
          for (int k = 0; k < 4; ++k) {
            if (const double o = head.at(q, &n), least = lift * (hat ? .8 : .7); o < least) q = q + n * (least - o);
            if (const double o = trunk.at(q, &n); o < .006 * s) q = q + n * (.007 * s - o);
            q = p + unit(q - p) * step_of[g];
          }
          p = q;
          set[g * kPoints + size_t(i)] = p;
        }
      }
    }
  }

  double part_line() const { return cut.tie == "twin" ? 0 : .055 * cut.part; }

  // Hair that falls over the brow: it knows no parting, and stays out of a tie.
  static double over_brow(const Root& r) { return smooth(ramp(r.rest.z, .035, .075)) * smooth(ramp(r.rest.y, 1.655, 1.672)); }
  bool low(const Root& r) const { return cut.fringe > .25 && over_brow(r) > .4; }
  // Beside the face a lock stays out of a tie too.
  bool temple(const Root& r) const { return cut.tie != "none" && cut.fringe > .25 && !low(r) && r.rest.z > .022 && std::fabs(r.rest.x) > .042; }
  bool bang(const Root& r) const { return cut.tie != "none" && (low(r) || temple(r)); }

  // One guide from its root: along the head as it is combed, then down.
  void comb(const Root& r, V3 middle, bool hat) {
    const double front = over_brow(r), down = std::min(1., cut.fringe * 2.2), side = r.rest.x > part_line() ? 1 : -1;
    const bool tie = cut.tie != "none" && !bang(r);
    const double wob = .5 + .5 * std::sin(r.rest.x * 311 + r.rest.z * 177 + r.rest.y * 93);
    double l = cut.length * (.9 + .16 * wob);
    if (!tie && cut.length > .1) l = mix_(l, std::min(l, (cut.style == "tufts" ? .095 : .055) + .06 * cut.fringe + .012 * wob), smooth(ramp(front, .2, .5)) * std::min(1., cut.fringe * 2.5));
    if (temple(r)) l = std::min(l, .17 + .05 * wob);
    V3 knot{0, 0, 0};
    double way_there = 0;
    if (tie) {
      const double x = cut.tie == "twin" ? (r.rest.x > 0 ? 1 : -1) * (cheek / s + .020) : 0;
      knot = middle + V3{x, cut.tie == "twin" ? .015 : .045, cut.tie == "twin" ? -.05 : -.108} * s;
      way_there = len(knot - r.at) * 1.15;
      l += way_there / s;
    }
    l *= s;
    const double each = l / (kPoints - 1);
    V3 p = r.at, go = crown_flow(r.rest, r.n);
    if (r.rest.z > kCrown.z) go = go + V3{side * .55 * ramp(r.rest.z, kCrown.z, .05) * (1 - down * front), 0, 0};
    // Without a fringe the hair over the brow is swept aside and back.
    const double brow = smooth(ramp(r.rest.z, .02, .07)) * smooth(ramp(r.rest.y, 1.640, 1.668));
    go = go * (1 - brow) + (go * .25 + V3{side * .85, .1, -.35} * (1 - down) + V3{2.2 * r.rest.x + .12 * (wob - .5), -.75, .4} * down) * brow;
    go = unit(go - r.n * (dot(go, r.n) - .16));
    int free = 2;
    double gone = 0;
    bool past = !tie;
    for (int i = 0; i < kPoints; ++i) {
      set.push_back(p);
      V3 n;
      const double off = head.at(p, &n);
      const bool on = off < lift * 2.2 && p.y > head_bind.y + .02 * s;
      hangs.push_back(float(past && !on ? smooth(ramp(gone, .02 * s, .12 * s)) : 0));
      if (tie && !past) {
        // Over the head to the knot.
        V3 to = knot - p;
        const double far = len(to);
        if (far < each * 1.1 || gone > way_there * 1.4) past = true, free = i + 1, go = unit(V3{(knot.x - middle.x) * (cut.tie == "twin" ? .8 : .7), (cut.tie == "twin" ? -.07 : -.03) * s, (knot.z - middle.z) * .8} * (1 / (.1 * s)));
        else {
          if (off < .06 * s) to = to - n * std::min(0., dot(to, n));
          go = unit(go * .25 + unit(to));
          if (cut.tie == "twin") go = unit(go - n * (.7 * clamp(off / lift - 1, 0, 1) * clamp(far / (.05 * s) - 1, 0, 1)));  // close to the head all the way
        }
      } else if (tie) {
        // One tail from there on: they draw together under the knot.
        go = unit(go + V3{0, -1, 0} * (each / s * 26 * (1 - .28 * cut.stiff)) + V3{knot.x + (knot.x - middle.x) * .25 - p.x, 0, knot.z - p.z} * (7 / s * (on ? .3 : 1)));
      } else if (!tie && !low(r) && p.z > middle.z + .030 * s && std::fabs(p.x - middle.x) < .92 * cheek && p.y > middle.y + .01 * s) {
        // Over the face it first goes round to the side.
        go = unit(go + V3{(std::fabs(r.rest.x) < .02 ? side : r.rest.x > 0 ? 1. : -1.) * .8, -.12, -.35});
      } else go = unit(go + V3{0, -1, 0} * (each / s * (on ? 9 : 26) * (1 - .55 * (low(r) ? 0 : cut.stiff) * (on ? 1 : .5))));
      if (on && i > 0 && !(tie && past)) go = unit(go - n * (std::max(0., dot(go, n)) + .3 * clamp(off / lift - 1, 0, 1)));  // it lies along the head
      go = slide(p, go, each);
      V3 q = p + go * each;
      const double thick = lift * (.75 + .5 * wob) * (hat ? 1 : 1 - .25 * double(i) / kPoints);
      for (int k = 0; k < 3; ++k) {
        if (const double o = head.at(q, &n); o < thick) q = q + n * (thick - o);
        if (const double o = trunk.at(q, &n); o < .006 * s) q = q + n * (.006 * s - o);
      }
      // Beside the face, not over it, save the fringe.
      if (!tie && !low(r) && q.z > middle.z + .030 * s && q.y < middle.y + .055 * s) {
        const double out = std::fabs(r.rest.x) < .02 ? side : r.rest.x > 0 ? 1 : -1;
        q.x = middle.x + out * std::max(out * (q.x - middle.x), cheek), q.z = std::min(q.z, middle.z + .046 * s);
      }
      go = unit(q - p), p = p + go * each, gone += each;
    }
    root_n.push_back(r.n), step_of.push_back(each), tied.push_back(tie ? std::max(2, std::min(free, kPoints - 2)) : 2);
  }
  static double mix_(double a, double b, double t) { return a + (b - a) * t; }

  // The scalp in regions of about one size, none across the parting, and a
  // few wide ones over the brow.
  void regions(double line) {
    const int many = int(16 + 26 * cut.density);
    const auto place = [&](const Root& r) {
      const bool front = r.rest.z > .035 || cut.tie == "twin";
      return V3{r.at.x + (front ? (r.rest.x > line ? .03 : -.03) * s : 0), r.at.y * .8, r.at.z + (low(r) ? .08 * s : r.rest.z > .06 && r.rest.y > 1.66 ? .035 * s : 0)};
    };
    std::vector<V3> middle;
    for (int k = 0; k < many; ++k) middle.push_back(place(roots[size_t(k)]));
    std::vector<int> of(roots.size());
    for (int round = 0; round < 12; ++round) {
      std::vector<V3> sum(size_t(many), V3{0, 0, 0});
      std::vector<int> n(size_t(many), 0);
      for (size_t i = 0; i < roots.size(); ++i) {
        const V3 p = place(roots[i]);
        double least = 1e9;
        for (int k = 0; k < many; ++k)
          if (const double l = dot(p - middle[size_t(k)], p - middle[size_t(k)]); l < least) least = l, of[i] = k;
        sum[size_t(of[i])] = sum[size_t(of[i])] + p, ++n[size_t(of[i])];
      }
      for (int k = 0; k < many; ++k)
        if (n[size_t(k)]) middle[size_t(k)] = sum[size_t(k)] * (1. / n[size_t(k)]);
    }
    tufts.assign(size_t(many), {});
    for (size_t i = 0; i < roots.size(); ++i) tufts[size_t(of[i])].push_back(int(i));
    std::erase_if(tufts, [](const auto& t) { return t.size() < 4; });
  }

  struct Frame {
    const float* m;
    V3 bind;
    Stance at;
    V3 out(V3 rest) const { return at.point(turned(m, rest - bind) + V3{m[12], m[13], m[14]}); }
    V3 way(V3 v) const { return spun(at.yaw, turned(m, v)); }
    V3 in(V3 world) const {
      const V3 o = spun(-at.yaw, world - V3{at.x, at.y, at.z}) - V3{m[12], m[13], m[14]};
      return V3{m[0] * o.x + m[1] * o.y + m[2] * o.z, m[4] * o.x + m[5] * o.y + m[6] * o.z, m[8] * o.x + m[9] * o.y + m[10] * o.z} + bind;
    }
  };
  Frame frame(int joint, V3 bind, const Pose& pose, const Stance& at) const { return {&pose.world[size_t(joint) * 16], bind, at}; }

  void run(double dt, const Pose& pose, const Stance& to, const Air& air, bool calm) {
    const int steps = std::clamp(int(std::ceil(dt * 120 - 1e-9)), 1, 12);
    const double h = dt / steps;
    const Frame was = frame(on_head, head_bind, posed, stood), now = frame(on_head, head_bind, pose, to), chest0 = frame(on_chest, chest_bind, posed, stood), chest = frame(on_chest, chest_bind, pose, to);
    std::vector<V3> before(x.size()), goal(x.size());
    const double set_in = cut.stiff;
    // The jerk of the head runs down the hair: all of it goes with its root by
    // some share of the way, and wholly so when the head is flung about.
    const V3 spot = head_bind + V3{0, .1 * s, .1 * s}, went = (now.out(spot) - was.out(spot)) * (1 / dt);
    const double jerk = calm ? 0 : len(went - flung) / dt, share = calm ? 0 : 1 - std::pow(1 - (.10 + .75 * smooth(ramp(jerk, 25, 120))), 1. / steps);
    flung = calm ? V3{0, 0, 0} : went;
    const auto carried = [&](V3 p) { return (now.out(was.in(p)) - p) * (1. / steps); };
    for (int k = 1; k <= steps; ++k) {
      const double u = double(k) / steps;
      if (share > 0)
        for (size_t g = 0; g < count(); ++g)
          for (int i = tied[g]; i < kPoints; ++i) {
            V3& p = x[g * kPoints + size_t(i)];
            p = p + carried(p) * (share * hold(g, i));
          }
      for (size_t i = 0; i < x.size(); ++i) {
        // What lies on the shoulders goes with them, the rest with the head.
        const double low = smooth(ramp(head_bind.y + .02 * s - set[i].y, 0, .13 * s));
        goal[i] = (was.out(set[i]) * (1 - u) + now.out(set[i]) * u) * (1 - low);
        if (low > 0) goal[i] = goal[i] + (chest0.out(set[i]) * (1 - u) + chest.out(set[i]) * u) * low;
      }
      const V3 down = now.way({0, -9.81, 0});  // what it is set against
      before = x;
      for (size_t g = 0; g < count(); ++g) {
        const size_t o = g * kPoints;
        const V3 breeze = air(x[o + kPoints / 2]);
        for (int i = 0; i < kPoints; ++i) {
          V3& p = x[o + size_t(i)];
          if (i < tied[g]) { v[o + size_t(i)] = (goal[o + size_t(i)] - p) * (1 / h), p = goal[o + size_t(i)]; continue; }
          V3& w = v[o + size_t(i)];
          const double t = double(i) / (kPoints - 1), loose = hangs[o + size_t(i)];
          // Hair shields hair: the air reaches the ends more than what lies close.
          const V3 rel = breeze - w - (share > 0 ? carried(p) * (share * hold(g, i) / h) : V3{0, 0, 0});
          const double pull = (1.2 + 1.1 * len(rel)) * (.25 + .75 * t) * (.35 + .65 * loose);
          const V3 a = V3{0, -9.81, 0} - down * (1 - loose) + rel * std::min(pull, .5 / h);
          w = (w + a * h) * std::exp(-(calm ? 8 : 1.6) * h);
          p = p + w * h;
        }
      }
      for (int round = 0; round < 3; ++round)
        for (size_t g = 0; g < count(); ++g) {
          const size_t o = g * kPoints;
          const double each = step_of[g];
          for (int i = tied[g]; i < kPoints; ++i) {
            V3 &p = x[o + size_t(i)], &q = x[o + size_t(i) - 1];
            const double t = double(i - tied[g] + 1) / (kPoints - tied[g]), loose = hangs[o + size_t(i)];
            // Back to where it was set, less so towards the end and where it hangs.
            const double back = (.01 + .16 * set_in * set_in) * (1 - t) * (1 - .92 * loose) + .10 * (1 - loose) * (1 - t);
            p = p + (goal[o + size_t(i)] - p) * back;
            if (i > 1) {
              // Along the stretch before it, bent as it was set.
              const V3 a = unit(goal[o + size_t(i) - 1] - goal[o + size_t(i) - 2]), b = unit(q - x[o + size_t(i) - 2]);
              const V3 want = q + swung(a, b, goal[o + size_t(i)] - goal[o + size_t(i) - 1]);
              p = p + (want - p) * ((.02 + .3 * set_in * set_in) * (1 - .6 * loose));
            }
            // It goes with the hair next to it.
            V3 with{0, 0, 0};
            for (int m : near[g]) {
              const V3 d = x[size_t(m) * kPoints + size_t(i)] - p;
              const double l = len(d), l0 = len(set[size_t(m) * kPoints + size_t(i)] - set[o + size_t(i)]);
              if (l > 1e-9 && l0 < .06 * s) with = with + d * ((l - l0) / l * (l > l0 ? .03 : .05));
            }
            p = p + with;
            const V3 d = p - q;
            const double l = len(d);
            if (l > 1e-9) {
              const V3 fix = d * ((l - each) / l);
              if (i - 1 < tied[g]) p = p - fix;
              else p = p - fix * .6, q = q + fix * .4;
            }
          }
        }
      // Off the skin, and slowed where it rubs; then to length from the root on.
      drawn_in.assign(x.size(), V3{0, 0, 0});
      for (size_t g = 0; g < count(); ++g) {
        const size_t o = g * kPoints;
        for (int i = tied[g]; i < kPoints; ++i) {
          V3 &p = x[o + size_t(i)], &q = x[o + size_t(i) - 1];
          const V3 d = p - q;
          const double l = len(d);
          if (l > 1e-9) drawn_in[o + size_t(i)] = d * (step_of[g] / l - 1), p = p + drawn_in[o + size_t(i)];
          for (int part = 0; part < 4; ++part) {
            const Frame& f = part & 1 ? chest : now;
            const Frame& f0 = part & 1 ? chest0 : was;
            V3 n;
            const V3 in = f.in(p);
            const double off = (part & 1 ? trunk : head).at(in, &n), least = part & 1 ? .005 * s : lift * .45;
            if (off >= least) continue;
			if (off < -.012 * s && part < 2) {
				// Reset only the unsolved tail. Replacing the root side would
				// undo all length and contact constraints already satisfied.
				for (int k2 = i; k2 < kPoints; ++k2)
					x[o + size_t(k2)] = before[o + size_t(k2)] = goal[o + size_t(k2)];
			} else {
              const V3 out = f.way(n), carried = (f.out(in) - f0.out(in)) * (1. / steps);
              p = p + out * (least - off);
              const V3 slid = (p - before[o + size_t(i)]) - carried, along = slid - out * dot(slid, out);
              if (part < 2) p = p - along * .35;
            }
            const V3 e = p - q;
            if (const double m = len(e); m > 1e-9) p = q + e * (step_of[g] / m);
          }
          // Its length has the last word, save where that would draw it into the skin.
          for (int part = 0; part < 2; ++part) {
            const Frame& f = part ? chest : now;
            V3 n;
            if (const double off = (part ? trunk : head).at(f.in(p), &n); off < 0) p = p + f.way(n) * std::min(-off, .1 * step_of[g]);
          }
        }
      }
      for (size_t g = 0; g < count(); ++g)
        for (int i = tied[g]; i < kPoints; ++i) {
          const size_t o = g * kPoints + size_t(i);
          v[o] = (x[o] - before[o]) * (1 / h);
          // Whoever draws the next one in is drawn towards it as much; left out, the ends would stir by themselves.
          if (i + 1 < kPoints) v[o] = v[o] - drawn_in[o + 1] * (.92 / h);
          if (const double fast = len(v[o]); fast > 12) v[o] = v[o] * (12 / fast);
        }
    }
    posed = pose, stood = to;
  }

  // Hairs draw nearer to the guides they go with on their way down.
  static double close_in(double t) { return 1 - .5 * smooth(std::min(1., t * 1.6)); }

  // A hair of its own at a share t of its way, among the guides that lead it.
  V3 along(const Root& r, double t, const Frame& f, V3* run) const {
    const double at = std::clamp(t, 0., 1.) * (kPoints - 1);
    const int i = std::clamp(int(at), 0, kPoints - 2);
    const double u = at - i;
    V3 sum{0, 0, 0}, way{0, 0, 0};
    for (int k = 0; k < 3; ++k) {
      const size_t o = size_t(r.by[k]) * kPoints;
      const V3 p1 = x[o + size_t(i)], p2 = x[o + size_t(i) + 1], p0 = i ? x[o + size_t(i) - 1] : p1 * 2 - p2, p3 = i + 2 < kPoints ? x[o + size_t(i) + 2] : p2 * 2 - p1;
      const V3 a = p2 - p0, b = p0 * 2 - p1 * 5 + p2 * 4 - p3, c = p1 * 3 - p0 - p2 * 3 + p3;
      const double keep = i < tied[size_t(r.by[k])] && cut.tie != "none" ? 1 - .85 * at / tied[size_t(r.by[k])] : cut.tie != "none" ? .15 + .35 * t : close_in(t);
      sum = sum + (p1 + (a * u + b * (u * u) + c * (u * u * u)) * .5 + f.way(r.at - set[o]) * keep) * r.w[k];
      way = way + (a + b * (2 * u) + c * (3 * u * u)) * r.w[k];
    }
    if (run) *run = unit(way);
    return sum;
  }

  // The guides looked up closely once, for the thousands of hairs that lie among them.
  struct Laid { V3 at, way; };
  static constexpr int kFine = 36;
  std::vector<Laid> laid() const {
    std::vector<Laid> out(count() * (kFine + 1));
    for (size_t g = 0; g < count(); ++g)
      for (int j = 0; j <= kFine; ++j) {
        const double at = double(j) / kFine * (kPoints - 1);
        const int i = std::min(int(at), kPoints - 2);
        const double u = at - i;
        const size_t o = g * kPoints;
        const V3 p1 = x[o + size_t(i)], p2 = x[o + size_t(i) + 1], p0 = i ? x[o + size_t(i) - 1] : p1 * 2 - p2, p3 = i + 2 < kPoints ? x[o + size_t(i) + 2] : p2 * 2 - p1;
        const V3 a = p2 - p0, b = p0 * 2 - p1 * 5 + p2 * 4 - p3, c = p1 * 3 - p0 - p2 * 3 + p3;
        out[g * (kFine + 1) + size_t(j)] = {p1 + (a * u + b * (u * u) + c * (u * u * u)) * .5, a + b * (2 * u) + c * (3 * u * u)};
      }
    return out;
  }
  // As along(), out of what laid() gave; off is where the root lies from each of its guides.
  V3 among(const std::vector<Laid>& fine, const Root& r, const V3 (&off)[3], double t, V3* run) const {
    t = std::clamp(t, 0., 1.);
    const double at = t * (kPoints - 1), f = t * kFine;
    const int i = std::min(int(at), kPoints - 2), j = std::min(int(f), kFine - 1);
    const double u = f - j;
    V3 sum{0, 0, 0}, way{0, 0, 0};
    for (int k = 0; k < 3; ++k) {
      const Laid *l = &fine[size_t(r.by[k]) * (kFine + 1) + size_t(j)];
      const double tie = tied[size_t(r.by[k])], keep = cut.tie == "none" ? close_in(t) : i < tie ? 1 - .85 * at / tie : .15 + .35 * t;
      sum = sum + (l[0].at * (1 - u) + l[1].at * u + off[k] * keep) * r.w[k];
      if (run) way = way + (l[0].way * (1 - u) + l[1].way * u) * r.w[k];
    }
    if (run) *run = unit(way);
    return sum;
  }
};

Hair::Hair(const Design& wearer, const HairCut& cut) : it_(std::make_unique<Impl>()) {
  if (wearer.type != "biped") throw Error("hair needs a biped body");
  it_->cut = cut;
  it_->grow(wearer, *human_of(wearer));
  const uint32_t c = cut.color >= 0 ? uint32_t(cut.color) : wearer.color("hair");
  MeshBuilder::rgb(c, 1, it_->color);
}
Hair::~Hair() = default;
Hair::Hair(Hair&&) noexcept = default;

void Hair::step(double dt, const Pose& pose, const Stance& at, const Air& air) {
  Impl& h = *it_;
  if (!h.count() || !(dt > 0)) return;
  if (!h.settled) {
    h.posed = pose, h.stood = at;
    const Impl::Frame f = h.frame(h.on_head, h.head_bind, pose, at);
    h.x.clear(), h.v.assign(h.set.size(), V3{0, 0, 0});
    for (const V3& p : h.set) h.x.push_back(f.out(p));
    for (int i = 0; i < 30; ++i) h.run(1. / 30, pose, at, [](V3) { return V3{0, 0, 0}; }, true);
    h.settled = true;
  }
  h.run(dt, pose, at, air, false);
}

void Hair::carry(const Stance& to) {
  Impl& h = *it_;
  if (!h.settled) return;
  for (V3& p : h.x) p = to.point(spun(-h.stood.yaw, p - V3{h.stood.x, h.stood.y, h.stood.z}));
  for (V3& w : h.v) w = spun(to.yaw - h.stood.yaw, w);
  h.stood = to;
}

void Hair::draw(MeshBuilder& to, int level, const V3* eye) const {
  const Impl& h = *it_;
  if (!h.settled) return;
  const HairCut& cut = h.cut;
  const Impl::Frame f = h.frame(h.on_head, h.head_bind, h.posed, h.stood);
  const V3 middle = f.out(h.head_bind + V3{0, .1 * h.s, .02 * h.s});
  Mesh& m = to.m;
  m.double_sided = true;
  const auto put = [&](V3 p, V3 n, V3 run, double shade, const Material& a) {
    const double c[3] = {h.color[0] * shade, h.color[1] * shade, h.color[2] * shade};
    to.vertex(p.x, p.y, p.z, c);
    m.normals.insert(m.normals.end(), {float(n.x), float(n.y), float(n.z)});
    m.tangents.insert(m.tangents.end(), {float(run.x), float(run.y), float(run.z)});
    m.materials.insert(m.materials.end(), {a.roughness, a.metal, a.sheen, a.specular});
  };
  // What is seen between the hairs is more hair, not skin: a thin coat over
  // the scalp, combed as they are and darker.
  if (level < 2) {
    const uint32_t base = uint32_t(m.positions.size() / 3);
    const Material under{cut.drawn() ? .5f : .6f, 0, .3f, cut.drawn() ? .25f : 0.f};
    for (const Point& p : h.cap.p) {
      const double thin = smooth(ramp(hairline(p.rest, 0), 0, .010)), bright = cut.drawn() ? .96 : .42;
      const V3 n = f.way(p.n), flow = f.way(h.crown_flow(p.rest, p.n));
      const V3 at = f.out(p.p + p.n * ((.0020 * thin - .0014) * h.s));
      put(at, cut.drawn() ? unit(n * .2 + unit(at - middle) * .8) : n, unit(flow), bright, under);
    }
    for (const Tri& t : h.cap.t) m.indices.insert(m.indices.end(), {base + t[0], base + t[1], base + t[2]});
  }
  if (cut.style == "tufts") {
    // Drawn hair is shaded as one smooth form, the head and what hangs from it,
    // not lock by lock: so its shade has one edge and its shine is one ring.
    const V3 foot = f.out(h.head_bind + V3{0, -.4 * h.s, .02 * h.s}), axis = unit(foot - middle);
    const auto whole = [&](V3 p) { return unit(p - middle - axis * std::max(0., dot(p - middle, axis))); };
    const bool drawn = cut.drawn();
    const int rows = level == 0 ? 15 : level == 1 ? 9 : 6;
    size_t which = 0;
    for (const auto& tuft : h.tufts) {
      const double tone = .93 + .14 * std::fmod(double(++which) * .618, 1.);
      std::vector<const Impl::Root*> of;
      for (size_t i = 0; i < tuft.size(); i += std::max<size_t>(1, tuft.size() / 9)) of.push_back(&h.roots[size_t(tuft[i])]);
      const auto spine = [&](double t, V3* run) {
        V3 sum{0, 0, 0}, way{0, 0, 0}, r;
        for (const Impl::Root* o : of) sum = sum + h.along(*o, t, f, &r), way = way + r;
        *run = unit(way);
        return sum * (1. / double(of.size()));
      };
      V3 run;
      const V3 first = spine(0, &run);
      V3 n = unit(first - middle), side = unit(cross(run, n));
      double broad = 0;
      for (const Impl::Root* o : of) broad = std::max(broad, std::fabs(dot(h.along(*o, 0, f, nullptr) - first, side)));
      broad = std::clamp(broad * 1.6, .01 * h.s, .036 * h.s);
		// Only bend locks falling over the brow. Use the posed head frame so
		// the tip clearance follows turns without pinning the rest of the cut.
		const double size = h.browScale;
		const V3 brow = h.head_bind + V3{0,.056,.021}*size;
		const bool fringe = size > 0 && (f.in(first)-brow).z > .038*size && (f.in(first)-brow).y > .064*size;
		const auto fit = [&](V3 point, double t) {
			if (!fringe)
				return point;
			const V3 q = (f.in(point)-brow)*(1./size);
			const double weight = smooth(ramp(t,.17,.82))*smooth(ramp(q.z,.06,.09));
			const double high = std::max(0.,q.y-.055);
			const double low = std::max(0.,.03-q.y);
			const double surface = .110-4.4*q.x*q.x-9*high*high-9*low*low;
			const double clearance = .004+.012*(1-t);
			const double gap = q.z-surface-clearance;
			const double shift = std::max(-.009,gap)*.94;
			return point+f.way(V3{0,-.22*shift,-shift}*(size*weight));
		};
      const double phase = std::fmod(double(which) * 2.4, kTurn), tied_at = h.tied[size_t(of[0]->by[0])];
      const V3 back = n;
      // It begins where its region does, not in the middle of it: so none of the head shows between two.
      double up = 0;
      for (int i : tuft) up = std::max(up, dot(first - f.out(h.roots[size_t(i)].at), run));
      up = std::min(up, .05 * h.s);
      const V3 begin = run;
      constexpr int kLead = 3;
      // One lock over a wider and darker one that fills what is between it and
      // the next, and beside it finer ones that part from it on the way down.
      const auto lock = [&](Layer layer, double aside, double share, double reach, double lift) {
        struct Row { V3 at, n, side; double wide; };
        const int lead = layer == Layer::loose || layer == Layer::middle ? 0 : kLead;
        const double tie_at = cut.tie == "none" || h.bang(*of[0]) ? 0 : tied_at;
        std::vector<Row> way;
        n = back;
        for (int i = -lead; i < rows; ++i) {
          const double t = std::max(0., double(i) / (rows - 1)), far = std::min(1., t * reach), early = i < 0 ? -double(i) / kLead : 0;
          V3 p = spine(far, &run);
          if (early > 0) {
            const V3 q = p - begin * (up * early) - middle;
            p = middle + q * ((len(p - middle) - .0025 * h.s * early) / std::max(1e-6, len(q))), run = begin;
          }
          if (t * reach > 1) p = p + run * ((t * reach - 1) * cut.length * h.s);
          n = n + unit(p - middle) * .6;  // its back stays turned from the head
          n = unit(n - run * dot(n, run));
          side = cross(run, n);
          const double sway = (cut.wave * .012 * std::sin(t * 9 + phase) + cut.curl * .02 * std::sin(t * 16 + phase)) * h.s * t;
          p = p + side * (sway + aside * broad * (.45 + .75 * t * t)) + n * (cut.curl * .012 * h.s * std::cos(t * 16 + phase) * t + lift * h.s * (layer == Layer::under ? 1 : std::sin(std::min(1., t * 1.4) * 3.14159)));
          const double at = t * (kPoints - 1), tie = tie_at <= 0 ? 1 : 1 - .6 * smooth(std::min(1., at / tie_at)) - .22 * std::exp(-(at - tie_at) * (at - tie_at));
          // Broad in the middle, to a point at the end; those beneath narrow later.
          const double w = share * broad * tie * (lead ? 1 - .55 * early * early : .22 + .78 * smooth(ramp(t, 0, .16))) * (.8 + .5 * std::sin(std::min(1., t * 1.6) * 3.14159 * .62)) * std::pow(1 - (layer == Layer::under ? std::pow(t, 2.4) : t), .7);
          way.push_back({p, n, side, i + 1 == rows ? .0004 * h.s : w});
        }
        const int last = int(way.size()) - 1;
        const auto row = [&](double v) {
          const double x = std::clamp(v, 0., 1.) * last, u = x - std::min(int(x), last - 1);
          const Row &a = way[size_t(std::min(int(x), last - 1))], &b = way[size_t(std::min(int(x), last - 1)) + 1];
          return Row{a.at + (b.at - a.at) * u, a.n + (b.n - a.n) * u, a.side + (b.side - a.side) * u, a.wide + (b.wide - a.wide) * u};
        };
        const auto down = [&](double v) { return std::max(0., (v * last - lead) / (rows - 1)); };
        const auto face = [&](double u, double v) {
          const Row r = row(v);
          const double t = down(v), round = r.wide * r.wide * u * u / (.13 * h.s) * std::pow(1 - t, .5);  // about the head
          return LockPoint{fit(r.at + r.side * (r.wide * u) + r.n * (.002 * h.s * (1 - t) - round), t), unit(r.n)};
        };
        // The ring and the pen are the renderer's, so that they follow the eye.
        LockPaint paint;
        const Tint own{h.color[0] * tone, h.color[1] * tone, h.color[2] * tone};
        paint.top = {own.r * 1.06, own.g * 1.06, own.b * 1.06}, paint.middle = own, paint.tip = {own.r * .86, own.g * .83, own.b * .90};
        paint.ink = {own.r * .30, own.g * .24, own.b * .30};
        paint.up = axis * -1, paint.from = dot(way.front().at, paint.up), paint.to = dot(way.back().at, paint.up), paint.half = paint.from + (paint.to - paint.from) * .55;
        if (paint.from - paint.to < .02 * h.s) paint.from = paint.half + .01 * h.s, paint.to = paint.half - .01 * h.s;
        paint.seed = double(which) * 1.37 + aside, paint.line = layer == Layer::loose ? .2 : .45, paint.deep = .35;
        if (layer == Layer::under) paint.dim = .84;
        const LockMesh made = sweep(face, [&](double v) { const double t = down(v); return (row(v).wide * .24 + .0015 * h.s * (1 - t)) * (layer == Layer::under ? .35 : 1); }, last, level == 0 ? 9 : level == 1 ? 7 : 5, paint);
        const uint32_t base = uint32_t(m.positions.size() / 3);
        for (const LockVertex& q : made.points) {
          // Its shine is broken from lock to lock, and hangs lower at their edges.
          const Material a_{drawn ? float(.40 + .14 * std::fmod(double(which) * .381 + aside * .27 + 1, 1.) + .16 * std::fabs(q.u)) : .55f, 0, .1f, q.over && layer != Layer::under ? .25f : 0.f};
          const double c[3] = {q.color.r, q.color.g, q.color.b};
          const V3 n1 = drawn && q.over ? unit(whole(q.at) * .8 + q.out * .2) : q.out;
          to.vertex(q.at.x, q.at.y, q.at.z, c);
          m.normals.insert(m.normals.end(), {float(n1.x), float(n1.y), float(n1.z)}), m.tangents.insert(m.tangents.end(), {float(q.run.x), float(q.run.y), float(q.run.z)});
          m.materials.insert(m.materials.end(), {a_.roughness, a_.metal, a_.sheen, a_.specular});
        }
        for (uint32_t i : made.tris) m.indices.push_back(base + i);
      };
      const double odd = std::fmod(double(which) * .754, 1.);
      if (level < 2 && !fringe && !h.low(*of[0]) && !h.temple(*of[0])) lock(Layer::under, odd < .5 ? .3 : -.3, 1.05, .93 + .05 * odd, -.0085);
      lock(Layer::outer, 0, 1, 1, 0);
      if (drawn && level < 2) {
        lock(Layer::middle, odd < .5 ? .8 : -.8, .34, .86 + .2 * odd, .0035);
        if (level == 0) lock(Layer::loose, odd < .5 ? -.62 : .62, .22, 1.06 - .24 * odd, .0045);
      }
    }
    return;
  }
  const bool cards = cut.style == "cards";
  const Material strand{.34f, 0, .3f, .5f};
  const size_t skip = level == 0 ? 1 : level == 1 ? 3 : 9;
  const int rows = cards ? (level == 0 ? 11 : 7) : std::clamp(int(cut.length / .022) + 5, 7, level == 0 ? 13 : level == 1 ? 9 : 6), across = cards ? 3 : 2;
  const double width = (cards ? .0075 : .00095) * h.s * std::sqrt(double(skip)) * (cards ? 1.3 - .5 * cut.density : 1);
  const auto fine = h.laid();
  // Room for all of them at once, then each point straight into its place.
  const size_t many = (h.roots.size() + skip - 1) / skip, old = m.positions.size() / 3, all = old + many * size_t(rows * across);
  m.positions.resize(all * 3), m.normals.resize(all * 3), m.tangents.resize(all * 3), m.colors.resize(all * 3), m.materials.resize(all * 4);
  m.indices.reserve(m.indices.size() + many * size_t((rows - 1) * (across - 1)) * 6);
  size_t next = old;
  // Locks lead many hairs each: their way is worked out once.
  constexpr int kWay = 32;
  size_t locks = 1;
  for (const Impl::Root& r : h.roots) locks = std::max(locks, size_t(r.lock) + 1);
  const bool runs = cut.clump > 0;
  std::vector<V3> led(runs ? locks * (kWay + 2) : 0);
  const double linear[3] = {std::pow(h.color[0], 2.2), std::pow(h.color[1], 2.2), std::pow(h.color[2], 2.2)};
  const auto from = [&](const Impl::Root& r, V3 (&off)[3]) { for (int k = 0; k < 3; ++k) off[k] = f.way(r.at - h.set[size_t(r.by[k]) * kPoints]); };
  for (size_t k = 0; k < (runs ? locks : 0); ++k) {
    V3 off[3];
    from(h.roots[k], off);
    for (int j = 0; j < kWay + 2; ++j) led[k * (kWay + 2) + size_t(j)] = h.among(fine, h.roots[k], off, double(j) / kWay, nullptr);
  }
  for (size_t i = 0; i < h.roots.size(); i += skip) {
    const Impl::Root &r = h.roots[i], &lock = h.roots[size_t(r.lock)];
    V3 off[3];
    from(r, off);
    const uint32_t base = uint32_t(next);
    const double tc = std::cos(r.turn), ts = std::sin(r.turn);
    const double curl = cut.curl * .011 * h.s, wave = cut.wave * .010 * h.s, turns = h.step_of[size_t(r.by[0])] * (kPoints - 1) / h.s;
    for (int k = 0; k < rows; ++k) {
      const double t = double(k) / (rows - 1) * r.reach;
      V3 run;
      V3 p = h.among(fine, r, off, t, &run);
      if (runs && &lock != &r) {
        const double w = t * kWay;
        const V3* to = &led[size_t(r.lock) * (kWay + 2) + size_t(w)];
        p = p + (to[0] + (to[1] - to[0]) * (w - std::floor(w)) - p) * (cut.clump * .85 * t * t);
      }
      V3 n = p - middle;
      n = unit(n - run * dot(n, run));
      V3 side = cross(run, n);
      // Waves of one lock swing together; curls wind about their middle.
      const double grown = std::min(1., t * 2.2), a = lock.turn + t * turns * 52, b = lock.turn * 1.7 + t * turns * 160 + r.turn * .12;
      if (wave > 0) p = p + side * (wave * grown * std::sin(a));
      if (curl > 0) p = p + (side * std::cos(b) + n * std::sin(b)) * (curl * grown);
      p = p + (side * tc + n * ts) * (.0009 * h.s * t) + n * (.0020 * h.s * (1 - t));  // no two lie quite together
      if (eye) {
        const V3 look = unit(*eye - p);
        side = cards ? unit(side + cross(run, look) * .8) : unit(cross(run, look));
      } else if (!cards) side = unit(side * tc + n * ts);
      const double w = width * (cards ? std::min(1., .55 + 2 * t) * std::pow(std::max(0., 1 - t / r.reach), .5) + .03 : 1 - .75 * (t / r.reach) * (t / r.reach) * (t / r.reach)) * .5;
      const double light = std::pow(r.tone * (.78 + .32 * t), 2.2);
      for (int e = 0; e < across; ++e) {
        const double c = across == 2 ? e * 2 - 1 : e - 1;
        const V3 q = p + side * (w * c) - n * (cards ? w * .5 * c * c : 0), out = unit(n + side * (.6 * c));
        float *at = &m.positions[next * 3], *up = &m.normals[next * 3], *along = &m.tangents[next * 3], *tint = &m.colors[next * 3], *made = &m.materials[next * 4];
        at[0] = float(q.x), at[1] = float(q.y), at[2] = float(q.z), up[0] = float(out.x), up[1] = float(out.y), up[2] = float(out.z), along[0] = float(run.x), along[1] = float(run.y), along[2] = float(run.z);
        for (int j = 0; j < 3; ++j) tint[j] = float(linear[j] * light);
        made[0] = strand.roughness, made[1] = strand.metal, made[2] = cards ? strand.sheen : float(std::min(.29, .29 * w / .000475)), made[3] = strand.specular;
        ++next;
      }
    }
    for (uint32_t k = 0; k + 1 < uint32_t(rows); ++k)
      for (uint32_t e = 0; e + 1 < uint32_t(across); ++e) {
        const uint32_t a = base + k * uint32_t(across) + e, b = a + uint32_t(across);
        m.indices.insert(m.indices.end(), {a, a + 1, b + 1, a, b + 1, b});
      }
  }
}

bool Hair::settled() const { return it_->settled; }
const std::vector<V3>& Hair::guides() const { return it_->x; }
int Hair::points() const { return kPoints; }
double Hair::pitch(int g) const { return it_->step_of[size_t(g)]; }
std::vector<V3> Hair::roots() const {
  std::vector<V3> out;
  for (const auto& r : it_->roots) out.push_back(r.at);
  return out;
}
double Hair::sunk() const {
  const Impl& h = *it_;
  double worst = 0;
  const Impl::Frame a = h.frame(h.on_head, h.head_bind, h.posed, h.stood), b = h.frame(h.on_chest, h.chest_bind, h.posed, h.stood);
  for (size_t g = 0; g < h.count(); ++g)
    for (int i = h.tied[g]; i < kPoints; ++i) {
      const V3 p = h.x[g * kPoints + size_t(i)];
      worst = std::max({worst, -h.head.at(a.in(p), nullptr), -h.trunk.at(b.in(p), nullptr)});
    }
  return worst;
}

}  // namespace tessera::body
