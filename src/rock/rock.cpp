// Stone archetypes: cutting, weathering and colour.
#include "tessera/rock/rock.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <mutex>
#include <vector>

#include "tessera/kernel/shape.hpp"

namespace tessera::rock {
namespace {

// How a kind of rock parts and weathers.
struct Kind {
  const char* id;
  uint32_t color;
  double round;    // how readily edges turn round
  double bedding;  // depth of the soft beds between hard ones
  double pits;     // hollows dissolved out of the surface
  double grain;    // speckle
};
const Kind kKinds[] = {{"granite", 0x8d8a84, .14, 0, 0, .10}, {"sandstone", 0xa98a68, .04, .06, 0, .05}, {"limestone", 0xb0aa99, .06, .025, .10, .04}};

const Kind& kind_of(const Design& d) {
  for (const Kind& k : kKinds)
    if (d.pattern == k.id) return k;
  return kKinds[0];
}

double fbm(V3 p, int octaves) {  // about -0.5..0.5
  double sum = 0, gain = .6;
  for (int i = 0; i < octaves; ++i) sum += gain * (noise3(p) - .5), p = p * 2.03 + V3{7.1, 3.7, 5.3}, gain *= .5;
  return sum;
}
// Greater of two, with the corner between them rounded over k.
double smax(double a, double b, double k) {
  double h = std::max(0.0, k - std::fabs(a - b));
  return std::max(a, b) + h * h / (4 * k);
}

// The surface of a stone as a distance along rays from its middle, so that it
// can neither open nor cross itself.
class Cut {
 public:
  Cut(const Design& d, double wear, uint32_t variant) : kind_(kind_of(d)), wear_(wear) {
    uint32_t salt = variant * 0x9e3779b1u + 77;
    for (char c : d.type) salt = (salt ^ uint32_t(uint8_t(c))) * 16777619u;
    Rng r(salt);
    for (int i = 0; i < 4; ++i) r();
    const bool slab = d.type == "slab", shard = d.type == "shard", boulder = d.type == "boulder";
    flat_ = slab;
    weather_ = d.get("weathering");
    const double age = d.get("age");
    soft_ = clamp(.05 + weather_ * .3 + age * .14 + wear * .44 + kind_.round, .04, .98);
    bevel_ = shard || slab ? .012 + soft_ * .05 : .03 + soft_ * .16;
    round_ = clamp(wear * .85 + soft_ * (boulder ? .62 : shard ? .04 : .2) + kind_.round * .6, 0, .93);
    const double yaw = (r() - .5) * (slab ? .4 : 1.0);
    cos_ = std::cos(yaw), sin_ = std::sin(yaw);
    // Two leaning joint sets, the bedding, and cuts across the corners.
    const double lean = (r() - .5) * .5, taper = (r() - .5) * .28, roll = (r() - .5) * .26, pitch = (r() - .5) * .24;
    for (int a = -1; a <= 1; a += 2) {
      planes_.push_back({double(a), taper + (r() - .5) * .13, a * lean});
      planes_.push_back({(r() - .5) * .37, taper * .77 + (r() - .5) * .21, double(a)});
      planes_.push_back(slab ? V3{0, double(a), 0} : V3{a * roll, double(a), a * pitch});
      for (int b = -1; b <= 1; b += 2) {
        const double k = .48 + r() * .29, c = slab ? .52 + r() * .1 : .58 + r() * .16, w = slab ? .3 : 1;
        planes_.push_back({a * k, (r() - .5) * (slab ? .08 : .24), b * ((slab ? 1.09 : 1.18) + r() * .3 - k)});
        planes_.push_back({a * c, b * (1 + (.12 + r() * .24) * w - c), w * .35 * (r() - .5)});
        planes_.push_back({w * .33 * (r() - .5), b * (1 + (.11 + r() * .18) * w - c), a * c});
      }
    }
    // One end is lost, which breaks up the parallel faces.
    const double side = r() < .5 ? -1 : 1;
    planes_.push_back({side * (.57 + r() * .32), .17 + r() * .48, (r() - .5) * 1.1});
    if (shard) {
      planes_.push_back({side * (.7 + .25 * r()), .82, .39});
      planes_.push_back({-side * (.75 + .25 * r()), -.44, -.85});
      planes_.push_back({.12, .8 + r() * .25, -.77});
    } else if (boulder) planes_.push_back({side * .48, .86, .37});
    for (int i = 0; i < (slab ? 5 : shard ? 3 : 2); ++i)  // flakes off the edges
      scars_.push_back({r() < .48, r() < .5 ? -1.0 : 1.0, r() * 1.7 - .85, (i % 2 ? 1 : -1) * (.5 + r() * .4), .22 + .5 * r(), (slab ? .32 : .23) + .4 * r(), (r() - .5) * .8, .06 + .17 * r()});
    phase_ = r() * 6.28;
    shift_ = {r() * 90, r() * 90, r() * 90};
    size_ = {1, d.get("height"), d.get("depth")};
  }

  V3 size() const { return size_; }

  // Point of the surface on the ray, in a box of half size 1.
  V3 at(V3 ray) const {
    const double u = cos_ * ray.x + sin_ * ray.z, w = -sin_ * ray.x + cos_ * ray.z;
    double m = -4;
    for (const V3& p : planes_) m = smax(m, p.x * u + p.y * ray.y + p.z * w, bevel_);
    m += (len(ray) - m) * round_;
    const V3 p = ray * (1 / m), q = p + shift_;
    const double sides = flat_ ? clamp((std::max(std::fabs(p.x), std::fabs(p.z)) - .38) * 2, 0, 1) : 1;
    const double rough = fbm(q * 1.35, 3), fine = fbm(q * 3.4, 2);
    double retreat = (rough * .16 + fine * .07) * (.2 + .8 * sides);
    const double h = p.y + .12 * p.x - .08 * p.z + rough * .12;
    if (kind_.bedding > 0) {
      double groove = std::max(0.0, 1 - std::fabs(std::sin((flat_ ? 2.4 : 5.2) * h + phase_)) * 2.8);
      retreat += sides * groove * kind_.bedding * (.5 + soft_ * 1.6);
    }
    if (kind_.pits > 0) retreat += std::max(0.0, noise3(q * 2.1) - .62) * kind_.pits * 5 * (.4 + weather_);
    for (const Scar& s : scars_) {
      const double along = (s.x ? p.x : p.z) - s.centre, across = (s.x ? p.z : p.x) * s.side;
      if (across < .34 || std::fabs(along) > s.width) continue;
      const double t = p.y - s.level + s.slope * along + .11 * rough;
      const double amount = 1 - std::fabs(t) / s.height - along * along / (s.width * s.width);
      if (amount > 0) retreat += s.depth * amount * clamp((across - .34) * 2.65, 0, 1) * (1 - .55 * soft_);
    }
    return p * clamp(1 - retreat * (1 - .8 * wear_), .6, 1.3);
  }

  // Light and dark of the rock itself, around 1.
  double shade(V3 p) const {
    const V3 q = p + shift_;
    double v = 1 + .3 * fbm(q * 1.1, 2) + kind_.grain * 2 * (noise3(q * 9) - .5);
    if (kind_.bedding > 0) v += kind_.bedding * 2 * std::sin(7 * (p.y + .1 * p.x + .1 * fbm(q, 2)) + phase_);
    return v;
  }
  const Kind& kind() const { return kind_; }

 private:
  struct Scar {
    bool x;
    double side, centre, level, width, height, slope, depth;
  };
  const Kind& kind_;
  double wear_, weather_, soft_, bevel_, round_, cos_, sin_, phase_;
  bool flat_;
  std::vector<V3> planes_;
  std::vector<Scar> scars_;
  V3 shift_, size_;
};

// A cube of n x n squares per side around the middle, its sides joined.
Surface cube(int n) {
  Surface s;
  std::map<int, uint32_t> ids;
  for (int axis = 0; axis < 3; ++axis)
    for (int side = 0; side < 2; ++side) {
      std::vector<uint32_t> grid;
      for (int j = 0; j <= n; ++j)
        for (int i = 0; i <= n; ++i) {
          int q[3];
          q[axis] = side * n, q[(axis + 1) % 3] = i, q[(axis + 2) % 3] = j;
          auto [it, fresh] = ids.emplace(q[0] + (n + 1) * (q[1] + (n + 1) * q[2]), uint32_t(s.verts.size()));
          if (fresh) s.verts.push_back({2.0 * q[0] / n - 1, 2.0 * q[1] / n - 1, 2.0 * q[2] / n - 1});
          grid.push_back(it->second);
        }
      for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
          uint32_t a = grid[size_t(j * (n + 1) + i)], b = grid[size_t(j * (n + 1) + i + 1)], d = grid[size_t((j + 1) * (n + 1) + i)], c = grid[size_t((j + 1) * (n + 1) + i + 1)];
          if (!side) std::swap(b, d);
          if ((i + j) % 2) s.tris.insert(s.tris.end(), {a, b, d, b, c, d});
          else s.tris.insert(s.tris.end(), {a, b, c, a, c, d});
        }
    }
  return s;
}

Catalogue make_catalogue() {
  Catalogue c;
  c.family = "stone";
  c.patterns = {"granite", "sandstone", "limestone"};
  auto add = [&](const char* id, double height, double depth, double weathering, double age) {
    c.types.push_back({id,
                       {{"height", height, .1, 1.6, "height as a share of the length"},
                        {"depth", depth, .3, 1, "depth as a share of the length"},
                        {"weathering", weathering, 0, 1, "how far frost and rain have worked on edges and soft beds"},
                        {"age", age, 0, 1, "how long the broken faces have been open"}},
                       {"tint"},
                       {{"tint", 0xffffff}}});
    Preset p;
    p.id = p.type = id, p.pattern = "granite";
    c.presets.push_back(p);
  };
  add("boulder", .72, .84, .6, .7);
  add("block", .62, .72, .3, .4);
  add("slab", .2, .7, .3, .4);
  add("shard", .5, .66, .1, .1);
  add("pebble", .5, .76, .4, .6);
  return c;
}

}  // namespace

const Catalogue& catalogue() {
  static const Catalogue c = make_catalogue();
  return c;
}

Json describe_archetypes() { return catalogue().describe(); }

Mesh build(const Design& d, double wear, uint32_t variant, int triangles, const std::string& name) {
  if (d.type == "pebble") wear = std::max(wear, .75);
  const Cut cut(d, clamp(wear, 0, 1), variant);
  // Sampled finer than needed, so that the triangles left follow the edges.
  Surface s = cube(std::clamp(int(std::sqrt(triangles / 3.0)) + 2, 6, 24));
  V3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
  for (V3& v : s.verts) {
    v = cut.at(v);
    lo = {std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z)};
    hi = {std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z)};
  }
  const V3 size = cut.size(), mid = (lo + hi) * .5;
  auto scaled = [&](V3 v) { return V3{(v.x - mid.x) / (hi.x - lo.x) * size.x, (v.y - mid.y) / (hi.y - lo.y) * size.y, (v.z - mid.z) / (hi.z - lo.z) * size.z}; };
  for (V3& v : s.verts) v = scaled(v);
  reduce(s, size_t(triangles));

  // Faces that meet at a sharp edge keep their own normals there.
  const double crease = std::cos((32 + 70 * wear) * M_PI / 180);
  const size_t count = s.tris.size() / 3;
  std::vector<V3> normal(count);
  std::vector<std::vector<uint32_t>> around(s.verts.size());
  for (size_t f = 0; f < count; ++f) {
    const uint32_t* t = &s.tris[f * 3];
    normal[f] = cross(s.verts[t[1]] - s.verts[t[0]], s.verts[t[2]] - s.verts[t[0]]);
    for (int i = 0; i < 3; ++i) around[t[i]].push_back(uint32_t(f));
  }
  double base[3];
  MeshBuilder::rgb(cut.kind().color, 1, base);
  double tint[3];
  MeshBuilder::rgb(d.color("tint"), 1, tint);
  for (int i = 0; i < 3; ++i) base[i] *= tint[i];
  Mesh m;
  m.name = name;
  std::map<std::array<int, 4>, uint32_t> made;
  for (size_t f = 0; f < count; ++f)
    for (int i = 0; i < 3; ++i) {
      const uint32_t v = s.tris[f * 3 + size_t(i)];
      V3 sum;
      for (uint32_t g : around[v])
        if (dot(normal[f], normal[g]) >= crease * len(normal[f]) * len(normal[g])) sum = sum + normal[g];
      sum = unit(sum);
      auto [it, fresh] = made.emplace(std::array<int, 4>{int(v), int(std::lround(sum.x * 500)), int(std::lround(sum.y * 500)), int(std::lround(sum.z * 500))}, uint32_t(m.positions.size() / 3));
      m.indices.push_back(it->second);
      if (!fresh) continue;
      const V3 p = s.verts[v];
      const double shade = cut.shade({p.x * 2 / size.x, p.y * 2 / size.y, p.z * 2 / size.z});
      m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)});
      m.normals.insert(m.normals.end(), {float(sum.x), float(sum.y), float(sum.z)});
      for (double c : base) m.colors.push_back(float(std::pow(clamp(c * shade, 0, 1), 2.2)));
    }
  return m;
}

std::shared_ptr<const Mesh> cached(const Design& d, double wear, uint32_t variant, int triangles) {
  static std::mutex lock;
  static std::map<std::string, std::shared_ptr<const Mesh>> made;
  const std::string key = d.key() + "#" + std::to_string(int(std::lround(wear * 100))) + "#" + std::to_string(variant) + "#" + std::to_string(triangles);
  {
    std::lock_guard<std::mutex> g(lock);
    auto it = made.find(key);
    if (it != made.end()) return it->second;
  }
  auto m = std::make_shared<const Mesh>(build(d, wear, variant, triangles, "stone"));
  std::lock_guard<std::mutex> g(lock);
  return made.emplace(key, m).first->second;
}

}  // namespace tessera::rock
