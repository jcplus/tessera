// From grown parts to one low-poly mesh: skins swept along the limbs, folded
// leaves, strips, and the light that reaches each of them.
#include <algorithm>
#include <cmath>

#include "grow.hpp"

namespace tessera::plant {

namespace {

double hash01(uint32_t x) {
  x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu, x ^= x >> 16;
  return (x & 0xffffff) / double(0xffffff);
}
double fract(double v) { return v - std::floor(v); }

struct Out {
  Mesh& m;
  const Design& d;
  std::vector<float> sway;  // per vertex: the height it moves with
  void vertex(V3 p, V3 n, const float col[3], double shade, double hold) {
    m.indices.push_back(uint32_t(m.positions.size() / 3));
    m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)});
    m.normals.insert(m.normals.end(), {float(n.x), float(n.y), float(n.z)});
    for (int i = 0; i < 3; ++i) m.colors.push_back(float(col[i] * shade));
    sway.push_back(float(std::max(hold, p.y)));
  }
  void color(const std::string& region, float col[3]) const {
    uint32_t hex = d.color(region);
    for (int i = 0; i < 3; ++i) col[i] = float(std::pow(((hex >> (16 - 8 * i)) & 255) / 255.0, 2.2));
  }
  void face(V3 a, V3 b, V3 c, const std::string& region, double shade, double hold) {
    V3 n = cross(b - a, c - a);
    if (len(n) < 1e-14) return;
    n = unit(n);
    float col[3];
    color(region, col);
    for (V3 p : {a, b, c}) vertex(p, n, col, shade, hold);
  }
};

// How much sky each place in the crown sees, from the leaf area around it.
class Shade {
 public:
  explicit Shade(const std::vector<Blade>& blades) {
    if (blades.size() < 60) return;
    lo_ = {1e9, 1e9, 1e9};
    V3 hi{-1e9, -1e9, -1e9};
    for (const Blade& b : blades)
      for (V3 p : {b.base, b.base + b.axis * b.length})
        lo_ = {std::min(lo_.x, p.x), std::min(lo_.y, p.y), std::min(lo_.z, p.z)}, hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    V3 size = hi - lo_;
    cell_ = std::max({size.x, size.y, size.z, 1e-3}) / (kN - 1);
    area_.assign(size_t(kN) * kN * kN, 0.f);
    for (const Blade& b : blades) {
      int k = at(b.base + b.axis * (b.length * .5));
      if (k >= 0) area_[size_t(k)] += float(b.length * b.width * .5 / (cell_ * cell_ * cell_));
    }
  }
  double open(V3 p) const {
    if (area_.empty()) return 1;
    double sum = 0;
    for (int i = 0; i < kRays; ++i) {
      double up = std::sqrt((i + .5) / kRays), flat = std::sqrt(1 - up * up), a = i * kGolden, depth = 0;
      V3 dir{flat * std::cos(a), up, flat * std::sin(a)}, q = p + dir * (cell_ * .8);
      for (int k = 0; k < kN * 2; ++k, q = q + dir * cell_) {
        int c = at(q);
        if (c < 0) break;
        depth += area_[size_t(c)] * cell_;
      }
      sum += std::exp(-.42 * depth);
    }
    return sum / kRays;
  }

 private:
  static constexpr int kN = 18, kRays = 10;
  V3 lo_;
  double cell_ = 1;
  std::vector<float> area_;
  int at(V3 p) const {
    int x = int(std::floor((p.x - lo_.x) / cell_)), y = int(std::floor((p.y - lo_.y) / cell_)), z = int(std::floor((p.z - lo_.z) / cell_));
    return x < 0 || y < 0 || z < 0 || x >= kN || y >= kN || z >= kN ? -1 : (z * kN + y) * kN + x;
  }
};

void skin(Out& out, const Limb& l, const Shade& shade, double H, double detail, uint32_t seed) {
  std::vector<V3> p = l.p;
  std::vector<double> r = l.r;
  if (p.size() < 2) return;
  // The root flare needs short rings near the ground.
  if (l.flare > 0) {
    const double rb = r[0];
    std::vector<V3> q{p[0] - unit(p[1] - p[0]) * (rb * .35)};
    std::vector<double> s{rb * (1 + l.flare * 1.1)};
    size_t i = 0;
    double gone = 0;  // length of the curve before point i
    for (double h : {.35, .9, 1.7, 3.0}) {
      while (i + 2 < p.size() && gone + len(p[i + 1] - p[i]) < h * rb) gone += len(p[i + 1] - p[i]), ++i;
      const double u = (h * rb - gone) / std::max(1e-9, len(p[i + 1] - p[i]));
      if (u >= 1) break;
      q.push_back(lerp(p[i], p[i + 1], u)), s.push_back((r[i] + (r[i + 1] - r[i]) * u) * (1 + l.flare * std::exp(-h * 1.05)));
    }
    q.insert(q.end(), p.begin() + long(i) + 1, p.end()), s.insert(s.end(), r.begin() + long(i) + 1, r.end());
    p = q, r = s;
  }
  if (l.round_tip) {  // close the end with a dome
    V3 d = unit(p.back() - p[p.size() - 2]), e = p.back();
    const double rt = r.back();
    for (double a : {.45, .9, 1.25, 1.5}) p.push_back(e + d * (rt * std::sin(a))), r.push_back(rt * std::cos(a));
  }
  const double thick = *std::max_element(l.r.begin(), l.r.end()) / H;
  int sides = l.ribs > 0 ? int(l.ribs) * 2 : thick < .004 ? 3 : thick < .009 ? 4 : thick < .02 ? 6 : 10;
  if (detail < .5 && l.ribs <= 0) sides = std::max(3, sides * 2 / 3);
  float col[3];
  out.color(l.region, col);
  std::vector<V3> ring, rn, last, last_n;
  std::vector<double> light, last_light;
  V3 side;
  std::vector<uint8_t> band;
  if (l.marks > 0) {  // short dark bands that reach part of the way round
    std::vector<V3> q;
    std::vector<double> s;
    for (size_t i = 0; i + 1 < p.size(); ++i) {
      q.push_back(p[i]), s.push_back(r[i]), band.push_back(0);
      const double gap = len(p[i + 1] - p[i]), w = r[i] * .28;
      const int n = i > 1 && r[i] > H * .004 ? int(std::min(6.0, gap / (r[i] * 3) * l.marks)) : 0;
      for (int k = 0; k < n; ++k) {
        double u = (k + .3 + .4 * hash01(seed + uint32_t(i * 31 + size_t(k)))) / n;
        for (double v : {u, u + w / gap}) q.push_back(lerp(p[i], p[i + 1], v)), s.push_back(r[i] + (r[i + 1] - r[i]) * v), band.push_back(v == u ? 0 : 1);
      }
    }
    q.push_back(p.back()), s.push_back(r.back()), band.push_back(0);
    p = q, r = s;
  }
  for (size_t i = 0; i < p.size(); ++i) {
    V3 t = unit(p[std::min(i + 1, p.size() - 1)] - p[i ? i - 1 : 0]);
    if (!i) side = cross(t, std::fabs(t.y) > .9 ? V3{1, 0, 0} : V3{0, 1, 0});
    side = unit(side - t * dot(side, t));  // carried along, so the skin does not twist
    V3 fwd = cross(side, t);
    ring.clear(), rn.clear(), light.clear();
    const double sky = shade.open(p[i]);
    const double flute = l.flare > 0 && i < 3 ? .16 * l.flare * (3 - double(i)) / 3 * 1.6 : 0;
    for (int k = 0; k < sides; ++k) {
      double a = k * kTau / sides, rr = r[i];
      double tone = .94 + .16 * hash01(seed * 131 + uint32_t(k) * 977);
      if (flute > 0) {
        double w = std::cos(a * 5 + seed % 7);
        rr *= 1 + flute * w, tone *= 1 + .12 * w;
      }
      if (l.ribs > 0) rr *= k % 2 ? 1 - l.rib_depth : 1, tone *= k % 2 ? .62 : 1.08;
      V3 n = side * std::cos(a) + fwd * std::sin(a);
      ring.push_back(p[i] + n * rr), rn.push_back(n);
      light.push_back(tone * (.5 + .55 * sky));
    }
    for (int k = 0; i && k < sides; ++k) {
      const double mark = !band.empty() && band[i] && hash01(seed + uint32_t(i) * 7129u + uint32_t(k / 2) * 613u) < .5 ? .22 : 1;
      const size_t a = size_t(k), b = size_t((k + 1) % sides);
      auto put = [&](size_t v, bool top) {
        const auto& P = top ? ring : last;
        const auto& N = top ? rn : last_n;
        const auto& T = top ? light : last_light;
        out.vertex(P[v], N[v], col, T[v] * mark, 0);
      };
      put(a, false), put(b, false), put(b, true);
      put(a, false), put(b, true), put(a, true);
    }
    last = ring, last_n = rn, last_light = light;
  }
}

}  // namespace

// A chain of four joints up the plant, weighted by height, with looping sway
// clips for calm air, a breeze and a gale. It is as tall as `hi`, or as its
// highest vertex if that is higher. `at_height` is the height each
// vertex moves with: hanging foliage follows the twig that holds it.
void rig(Mesh& m, double flex, const std::vector<float>& at_height, double hi) {
  const size_t verts = m.positions.size() / 3;
  if (flex <= 0 || !verts) return;
  for (size_t v = 0; v < verts; ++v) hi = std::max(hi, double(m.positions[v * 3 + 1]));
  if (hi <= 0) return;
  constexpr int kJ = 4;
  const double at[kJ] = {0, .25, .55, .8}, share[kJ] = {.1, .25, .3, .35};
  const char* names[kJ] = {"base", "stem", "crown", "top"};
  auto skin = std::make_shared<Skin>();
  skin->give = float(flex);
  for (int j = 0; j < kJ; ++j) {
    Joint jt;
    jt.name = names[j], jt.parent = j - 1;
    jt.offset[1] = float((at[j] - (j ? at[j - 1] : 0)) * hi);
    skin->joints.push_back(jt);
  }
  skin->joint_ids.assign(verts * 4, 0), skin->weights.assign(verts * 4, 0.f);
  for (size_t v = 0; v < verts; ++v) {
    double u = std::clamp(at_height[v] / hi, 0.0, 1.0);
    int k = 0;
    while (k + 1 < kJ && u >= at[k + 1]) ++k;
    double w = k + 1 < kJ ? (u - at[k]) / (at[k + 1] - at[k]) : 0;
    skin->joint_ids[v * 4] = uint16_t(k), skin->weights[v * 4] = float(1 - w);
    skin->joint_ids[v * 4 + 1] = uint16_t(std::min(k + 1, kJ - 1)), skin->weights[v * 4 + 1] = float(w);
  }
  struct Air { const char* name; double bend, pace; };
  for (Air air : {Air{"calm", .025, 1}, Air{"breeze", .08, 1}, Air{"gale", .18, 1.45}}) {
    Clip c;
    c.name = air.name, c.frames = 24;
    c.duration = float((.9 + .45 * std::sqrt(hi)) / air.pace);
    const double a = air.bend * flex;
    for (int f = 0; f < c.frames; ++f) {
      double ph = kTau * f / c.frames;
      for (int j = 0; j < kJ; ++j) {
        double lag = j * .45;
        double ax = a * share[j] * (std::sin(ph - lag) + .25 * std::sin(3 * ph - 2 * lag + 1));
        double az = a * share[j] * .45 * std::sin(2 * ph - lag + .7);
        // Rotation about X, then about Z.
        double cx = std::cos(ax / 2), sx = std::sin(ax / 2), cz = std::cos(az / 2), sz = std::sin(az / 2);
        c.rotations.insert(c.rotations.end(), {float(cz * sx), float(sz * sx), float(sz * cx), float(cz * cx)});
      }
    }
    skin->clips.push_back(std::move(c));
  }
  m.skin = skin;
}

Mesh assemble(const Design& d, const Growth& g, uint32_t seed, const std::string& name, Form form) {
  Mesh m;
  m.name = name;
  m.double_sided = true;
  Out out{m, d, {}};
  uint32_t face_id = seed * 2654435761u;
  const double H = d.get("height"), detail = std::clamp(form.detail, .02, 1.0);
  const Shade shade(form.bare ? std::vector<Blade>{} : g.blades);
  // At low detail the thinnest twigs go first.
  double stout = 0;
  for (const Limb& l : g.limbs) stout = std::max(stout, l.r[0]);
  uint32_t id = seed * 97;
  for (const Limb& l : g.limbs) {
    ++id;
    if (detail < 1 && l.r[0] < stout * .3 * std::pow(1 - detail, 1.5)) continue;
    skin(out, l, shade, H, detail, id);
  }
  if (!form.bare && !g.blades.empty()) {
    const double keep = detail, grow = std::min(2.6, std::pow(keep, -.45));
    const double grain = H * .1;
    for (size_t i = 0; i < g.blades.size(); ++i) {
      if (keep < 1 && fract(double(i) * .6180339887) >= keep) continue;  // nested subsets
      const Blade& b = g.blades[i];
      const double h1 = hash01(++face_id), h2 = hash01(face_id * 7 + 3);
      std::string region = b.region;
      double length = b.length * grow, width = b.width * grow;
      if (region == "leaves" && g.flowers + g.berries > 0) {
        // Blossom and fruit come in patches, not evenly scattered.
        double pick = std::clamp((noise3(b.base * (1 / grain)) - .5) * 1.3 + .5 + (h2 - .5) * .6, 0.0, 1.0);
        if (pick < g.flowers) region = "flowers", length *= .85, width = length * .8;
        else if (pick < g.flowers + g.berries) region = "berries", length *= .5, width = length * .85;
      }
      V3 axis = unit(b.axis), side = cross(axis, b.face);
      side = len(side) < 1e-6 ? unit(cross(axis, V3{.3, .2, 1})) : unit(side);
      V3 up = cross(side, axis);
      V3 tip = b.base + axis * length, mid = b.base + axis * (length * .46);
      V3 L = mid - side * (width * .5) + up * (b.fold * width), R = mid + side * (width * .5) + up * (b.fold * width);
      const double sky = shade.open(b.base + axis * (length * .5));
      double tone = b.tone * (.42 + .72 * sky) * (.86 + .28 * h1);
      if (region == "flowers") tone = b.tone * (.72 + .38 * sky) * (.92 + .14 * h1);
      float col[3];
      out.color(region, col);
      if (region == "leaves" && form.autumn) {  // each tree turns its own way, leaf by leaf
        const double red = hash01(seed * 31 + 5) * .6 + h2 * .4, turned = .7 + .3 * h1;
        const float gold[3] = {.62f, .34f, .03f}, rust[3] = {.46f, .08f, .02f};
        for (int i = 0; i < 3; ++i) col[i] = float(col[i] * (1 - turned) + (gold[i] + (rust[i] - gold[i]) * red) * turned);
      }
      if (region == "leaves") {  // young and old leaves differ in hue
        float warm = float((h2 - .5) * .3);
        col[0] *= 1 + warm, col[2] *= 1 - warm;
      }
      for (int half = 0; half < 2; ++half) {
        V3 tri[3] = {b.base, half ? tip : L, half ? R : tip};
        V3 flat = unit(cross(tri[1] - tri[0], tri[2] - tri[0]));
        if (dot(flat, up) < 0) flat = flat * -1;
        for (int k = 0; k < 3; ++k) {
          V3 n = flat;
          if (g.soft > 0) {
            V3 near = tri[k] - b.cluster, whole = tri[k] - g.crown;
            near = len(near) > 1e-9 ? unit(near) : V3{0, 1, 0}, whole = len(whole) > 1e-9 ? unit(whole) : V3{0, 1, 0};
            if (dot(flat, whole) < 0) flat = flat * -1;
            n = unit(flat * (1 - g.soft) + (near * .45 + whole * .55 + V3{0, .35, 0}) * g.soft);
          }
          out.vertex(tri[k], n, col, tone * (k ? 1.06 : .85), b.hold);
        }
      }
    }
  }
  for (const Ribbon& r : g.ribbons) {
    const size_t n = r.spine.size();
    if (n < 2 || (form.bare && r.region == "leaves")) continue;
    std::vector<V3> L(n), M(n), R(n);
    for (size_t i = 0; i < n; ++i) {
      V3 t = unit(r.spine[std::min(i + 1, n - 1)] - r.spine[i ? i - 1 : 0]);
      V3 side = cross(t, r.up);
      if (len(side) < 1e-6) side = cross(t, V3{1, 0, 0});
      side = unit(side);
      V3 nrm = unit(cross(side, t));
      double w = r.width[std::min(i, r.width.size() - 1)] / 2;
      M[i] = r.spine[i];
      L[i] = r.spine[i] - side * w + nrm * (r.fold * w);
      R[i] = r.spine[i] + side * w + nrm * (r.fold * w);
    }
    for (size_t i = 0; i + 1 < n; ++i) {
      double tone = (.72 + .35 * double(i) / double(n - 1)) * (.92 + .16 * hash01(++face_id));
      out.face(L[i], M[i], M[i + 1], r.region, tone, g.sway_floor);
      out.face(L[i], M[i + 1], L[i + 1], r.region, tone, g.sway_floor);
      out.face(M[i], R[i], R[i + 1], r.region, tone, g.sway_floor);
      out.face(M[i], R[i + 1], M[i + 1], r.region, tone, g.sway_floor);
    }
  }
  rig(m, g.flex, out.sway, 0);
  return m;
}

void clothe(Growth& g, const Skeleton& s, double H, double least, double flare, double marks) {
  // Each limb follows its thickest continuation; the others branch off it.
  std::vector<std::vector<int>> kids(s.n.size());
  std::vector<int> start;
  for (size_t i = 0; i < s.n.size(); ++i) {
    if (s.n[i].parent >= 0) kids[size_t(s.n[i].parent)].push_back(int(i));
    else start.push_back(int(i));
  }
  for (size_t q = 0; q < start.size(); ++q) {
    int i = start[q];
    Limb l;
    l.marks = marks;
    const int from = s.n[size_t(i)].parent;
    const double r0 = s.n[size_t(i)].r;
    if (from < 0) l.flare = flare;
    else {  // a collar: the limb starts inside its parent and swells into it
      l.p.push_back(s.n[size_t(from)].p), l.r.push_back(std::min(s.n[size_t(from)].r * .92, r0 * 1.45));
    }
    std::vector<V3> p;
    std::vector<double> r;
    while (i >= 0) {
      p.push_back(s.n[size_t(i)].p), r.push_back(s.n[size_t(i)].r);
      int best = -1;
      for (int c : kids[size_t(i)])
        if (!s.n[size_t(c)].hang && (best < 0 || s.n[size_t(c)].r > s.n[size_t(best)].r)) best = c;
      for (int c : kids[size_t(i)])
        if (c != best && !s.n[size_t(c)].hang) start.push_back(c);
      i = best;
    }
    if (r0 < least) continue;
    // Straight runs need few rings; bends and changes of girth keep theirs.
    for (size_t k = 0; k < p.size(); ++k) {
      bool keep = k + 1 == p.size() || l.p.size() < 2;
      if (!keep) {
        V3 a = l.p.back(), ab = p[k + 1] - a;
        double t = dot(p[k] - a, ab) / std::max(1e-12, dot(ab, ab));
        double off = len(p[k] - (a + ab * t)), ahead = len(p[k + 1] - a);
        keep = off > std::max(r[k] * .22, H * .0022) || ahead > std::max(H * .07, r[k] * 7) || r[k + 1] < l.r.back() * .6;
      }
      if (keep) l.p.push_back(p[k]), l.r.push_back(r[k]);
    }
    if (l.p.size() > 1) l.r.back() *= .45, g.limbs.push_back(std::move(l));
  }
}

void dress(Growth& g, Skeleton& s, const Foliage& f, double H, Rng& r) {
  const std::vector<int> tip = s.to_tip();
  std::vector<int> spots;
  V3 sum;
  for (size_t i = 0; i < s.n.size(); ++i) {
    if (s.n[i].hang || s.n[i].parent < 0 || tip[i] > f.reach) continue;
    for (int k = tip[i] == 0 ? 3 : 1; k > 0; --k) spots.push_back(int(i));
    sum = sum + s.n[i].p;
  }
  if (spots.empty()) return;
  for (size_t i = spots.size(); i > 1; --i) std::swap(spots[i - 1], spots[size_t(r() * double(i))]);
  V3 centre;
  for (int i : spots) centre = centre + s.n[size_t(i)].p * (1.0 / double(spots.size()));
  g.crown = centre - V3{0, H * .04, 0};
  auto carrier = [&](int i, int up) {
    while (up-- > 0 && s.n[size_t(i)].parent >= 0) i = s.n[size_t(i)].parent;
    return s.n[size_t(i)].p;
  };
  for (int k = 0; k < f.count; ++k) {
    const int i = spots[size_t(k) % spots.size()];
    const V3 dir = s.dir(i), p = s.n[size_t(i)].p;
    V3 out = p - centre;
    out = unit(V3{out.x, std::max(0.0, out.y) + H * .02, out.z});
    Blade b;
    V3 q = random_unit(r);
    b.base = p + q * (f.size * .45 * r());
    q = random_unit(r);
    b.axis = unit(dir * .6 + out * .25 + q * f.scatter * 1.2 + V3{0, f.lift, 0});
    q = random_unit(r);
    b.face = unit(V3{0, 1, 0} + out * .75 + q * .7);
    b.length = f.size * (.75 + .5 * r()), b.width = b.length * f.aspect;
    b.cluster = carrier(i, 3), b.hold = p.y;
    g.blades.push_back(b);
  }
  if (f.strands <= 0) return;
  // Hanging strands: out over the twig's end, then straight down.
  std::vector<int> ends;
  for (int i : spots)
    if (tip[size_t(i)] == 0) ends.push_back(i);
  std::sort(ends.begin(), ends.end());
  ends.erase(std::unique(ends.begin(), ends.end()), ends.end());
  // Longer gaps and larger leaves keep dense curtains within the limit.
  const double step = f.size * .55;
  const double expect = double(ends.size()) * (.35 + .65 * f.strands) * f.strand_length * .6 / step * 2;
  const double stretch = std::max(1.0, std::sqrt(expect / f.strand_leaves));
  for (int i : ends) {
    if (r() * stretch > .35 + .65 * f.strands) continue;
    V3 p = s.n[size_t(i)].p, out = unit(V3{p.x - centre.x, 0, p.z - centre.z});
    const double hold = p.y, room = p.y - f.low - H * .05 * r();
    double length = std::min(room, f.strand_length * (.35 + .65 * r()));
    V3 dir = unit(s.dir(i) * .5 + out * .6 + V3{0, .1, 0});
    const double swing = r() * kTau;
    for (double at = 0; at < length; at += step * stretch) {
      dir = unit(dir + V3{std::sin(swing + at) * .07, -.5, std::cos(swing + at) * .07});
      p = p + dir * (step * stretch);
      if (p.y < f.low) break;
      for (int side = -1; side < 2; side += 2) {
        Blade b;
        V3 q = random_unit(r);
        b.base = p, b.axis = unit(dir + cross(dir, out) * (.42 * side) + q * .25);
        b.face = unit(out + V3{0, .3, 0} + q * .3);
        b.length = f.size * (.9 + .3 * r()) * stretch, b.width = b.length * f.aspect * .6;
        b.cluster = V3{centre.x, p.y, centre.z}, b.hold = hold;
        b.tone = .92 + .14 * (at / std::max(.01, length));
        g.blades.push_back(b);
      }
    }
  }
}

}  // namespace tessera::plant
