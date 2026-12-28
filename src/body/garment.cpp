#include "tessera/body/garment.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

#include "tessera/body/body.hpp"

namespace tessera::body {
namespace {

constexpr double kPi = 3.14159265358979;

struct Cut {
  const char* id;
  double length, width;  // metres: from the edge that is held; across, at the hem
  const char* what;
};
constexpr Cut kCuts[] = {
    {"cape", 1.05, 1.25, "from the collar down the back"},
    {"scarf", 1.6, .16, "once round the neck, both ends loose"},
    {"skirt", .6, 1.2, "round the waist"},
    {"sash", .55, .11, "two loose ends at the waist"},
};
const Cut& cut_of(const std::string& kind) {
  for (const Cut& c : kCuts)
    if (kind == c.id) return c;
  throw Error("unknown garment '" + kind + "'");
}

// A line of `count` points as far from each other along the way of `p`; one
// that closes comes back to its first point, which is not repeated.
// With `most`, one that is longer is left out at both ends.
std::vector<V3> evenly(std::vector<V3> p, int count, bool closes, double& length, double most = 1e30) {
  if (closes) p.push_back(p.front());
  std::vector<double> along{0};
  for (size_t i = 1; i < p.size(); ++i) along.push_back(along.back() + len(p[i] - p[i - 1]));
  length = along.back();
  std::vector<V3> out;
  const double part = closes ? length : std::min(length, most), left = (length - part) / 2;
  size_t k = 1;
  for (int i = 0; i < count; ++i) {
    const double s = left + part * i / (closes ? count : count - 1);
    while (k + 1 < p.size() && along[k] < s) ++k;
    out.push_back(p[k - 1] + (p[k] - p[k - 1]) * ((s - along[k - 1]) / std::max(1e-9, along[k] - along[k - 1])));
  }
  return out;
}

// The body without its hair, which cloth would catch in.
// Without what stands off the skin.
Design bald(Design d) {
	// Collision uses the compact closed fitting shell, never the portrait.
	if (d.type == "biped") d.values["female_base"] = 0;
  for (const char* n : {"hair", "beard", "mane", "tail", "hat", "hat_ears", "pack", "torch", "sleeve_width"})
    if (d.values.count(n) || d.get(n) > 0) d.values[n] = 0;
  return d;
}

}  // namespace

Garment read_garment(const Json& j) {
  if (!j.is_object()) throw Error("a garment is an object with a kind");
  Garment g;
  if (j.has("kind")) g.kind = j.get("kind").string();
  if (j.has("fabric")) g.fabric = j.get("fabric").string();
  cut_of(g.kind);
  if (!fabric(g.fabric)) throw Error("unknown fabric '" + g.fabric + "'");
  g.color = uint32_t(j.num("color", g.color)) & 0xffffff;
  g.length = j.num("length", 1), g.width = j.num("width", 1);
  if (!(g.length >= .4 && g.length <= 1.6) || !(g.width >= .5 && g.width <= 1.6)) throw Error("a garment's length must be 0.4..1.6 and its width 0.5..1.6 of the usual");
	g.pleated = j.flag("pleated", false);
	if (g.pleated && g.kind != "skirt")
		throw Error("only a skirt can be pleated");
  g.patches = j.num("patches", 0), g.soiled = j.num("soiled", 0);
  if (!(g.patches >= 0 && g.patches <= 1) || !(g.soiled >= 0 && g.soiled <= 1)) throw Error("patches and soiled must be 0..1");
  return g;
}

std::vector<Garment> read_garments(const Json& list) {
  if (!list.is_array()) throw Error("garments must be a list");
  if (list.size() > 4) throw Error("at most 4 garments on one body");
  std::vector<Garment> out;
  for (const Json& j : list.items()) out.push_back(read_garment(j));
  return out;
}

Json describe(const Garment& g) {
  Json o = Json::object();
  o["kind"] = g.kind, o["fabric"] = g.fabric, o["color"] = double(g.color), o["length"] = g.length, o["width"] = g.width, o["patches"] = g.patches, o["soiled"] = g.soiled;
	if (g.pleated)
		o["pleated"] = true;
  return o;
}

Json describe_garments() {
  Json out = Json::object(), kinds = Json::object(), all = Json::object();
  for (const Cut& c : kCuts) {
    Json k = Json::object();
    k["length_m"] = c.length, k["width_m"] = c.width, k["worn"] = std::string(c.what);
    kinds[c.id] = k;
  }
  for (const Fabric& f : fabrics()) {
    Json k = Json::object();
    k["g_per_m2"] = f.mass * 1000, k["thickness_mm"] = f.thickness * 1000;
    k["give_percent"] = Json::list(std::vector<double>{f.give_warp, f.give_weft});
    k["shear_n_per_m"] = f.shear, k["bend_n_m"] = Json::list(std::vector<double>{f.bend_warp, f.bend_weft}), k["friction"] = f.friction;
    all[f.id] = k;
  }
  out["kinds"] = kinds, out["fabrics"] = all;
  return out;
}

Material sheen_of(const std::string& id) {
  if (id == "silk") return {.36f, 0, .35f, .55f};
  if (id == "leather") return {.45f, 0, 0, .6f};
  if (id == "nylon" || id == "stretch") return {.45f, 0, .3f, .5f};
  if (id == "wool") return {.95f, 0, .35f, .1f};
  return {.85f, 0, .12f, .2f};
}

void sew(const Cloth& cloth, const std::vector<Garment>& worn, MeshBuilder& to) {
  const std::vector<Cloth::Grid> grids = cloth.grids();
  size_t which = 0, left = 0;
  for (const Cloth::Grid& g : grids) {
    // A sash is two sheets, the others are one.
    if (!left) left = worn[which].kind == "sash" ? 2 : 1;
    const Garment& w = worn[which];
    if (!--left) ++which;
    double c[3];
    MeshBuilder::rgb(w.color, 1, c);
    const Material m = sheen_of(w.fabric);
    // Half way between two points on the curve through four.
    const int R = g.rows * 2 - 1, C = g.closed ? g.cols * 2 : g.cols * 2 - 1;
    std::vector<V3> p(size_t(R) * size_t(C));
    auto at = [&](int r, int k) -> V3& { return p[size_t(r * C + k)]; };
    for (int r = 0; r < g.rows; ++r)
      for (int k = 0; k < g.cols; ++k) at(r * 2, k * 2) = cloth.at()[size_t(g.first + r * g.cols + k)];
    auto between = [](V3 a, V3 b, V3 d, V3 e) { return (b + d) * .5625 - (a + e) * .0625; };
    for (int r = 0; r < R; r += 2)
      for (int k = 1; k < C; k += 2) {
        if (g.closed) at(r, k) = between(at(r, (k + C - 3) % C), at(r, k - 1), at(r, (k + 1) % C), at(r, (k + 3) % C));
        else {
          const V3 b = at(r, k - 1), d = at(r, k + 1);
          at(r, k) = between(k >= 3 ? at(r, k - 3) : b * 2 - d, b, d, k + 3 < C ? at(r, k + 3) : d * 2 - b);
        }
      }
    for (int r = 1; r < R; r += 2)
      for (int k = 0; k < C; ++k) {
        const V3 b = at(r - 1, k), d = at(r + 1, k);
        at(r, k) = between(r >= 3 ? at(r - 3, k) : b * 2 - d, b, d, r + 3 < R ? at(r + 3, k) : d * 2 - b);
      }
    const uint32_t first = uint32_t(to.m.positions.size() / 3);
    // Dirt: blots all over, thicker towards the hem.
    const auto soil = [&](double r, double k, const double* from, double* out) {
      const double t = kPi * 2 * k / C, u = r / (R - 1);
      const V3 q{std::cos(t) * 5, std::sin(t) * 5, u * 6};
      const double blot = eased((noise3(q * .8 + V3{3, 9, 1}) * .6 + noise3(q * 2.7) * .4 - .42) / .24), hem = eased((u - .45) / .55 + .5 * (noise3(q * 1.6) - .5));
      const double much = clamp(w.soiled * (.12 + .45 * blot + .62 * hem) * (.75 + .5 * noise3(q * 9)), 0, .72), grey = (from[0] + from[1] + from[2]) / 3;
      const double mud[3] = {.062, .053, .041};
      for (int i = 0; i < 3; ++i) out[i] = (from[i] + (grey - from[i]) * .25 * w.soiled) * (1 - much) + mud[i] * much;
    };
    for (size_t i = 0; i < p.size(); ++i) {
      const V3& q = p[i];
      double tint[3] = {c[0], c[1], c[2]};
      if (w.soiled > 0) soil(double(int(i) / C), double(int(i) % C), c, tint);
      to.vertex(q.x, q.y, q.z, tint);
      to.m.materials.insert(to.m.materials.end(), {m.roughness, m.metal, m.sheen, m.specular});
    }
    for (int r = 0; r + 1 < R; ++r)
      for (int k = 0; k + (g.closed ? 0 : 1) < C; ++k) {
        const uint32_t a = first + uint32_t(r * C + k), b = first + uint32_t(r * C + (k + 1) % C), d = a + uint32_t(C), e = b + uint32_t(C);
        if ((r + k) & 1) to.m.indices.insert(to.m.indices.end(), {a, d, b, b, d, e});
        else to.m.indices.insert(to.m.indices.end(), {a, d, e, a, e, b});
      }
    // Patches lie on it with their stitches, in cells of the sheet.
    const auto on = [&](double r, double k) {
      const double y = clamp(r, 0, R - 1.001), x = g.closed ? k - C * std::floor(k / C) : clamp(k, 0, C - 1.001);
      const int i = int(y), j = int(x) % C, j1 = g.closed ? (j + 1) % C : std::min(j + 1, C - 1);
      const double a = y - i, b = x - std::floor(x);
      return (at(i, j) * (1 - b) + at(i, j1) * b) * (1 - a) + (at(i + 1, j) * (1 - b) + at(i + 1, j1) * b) * a;
    };
    const int many = R > 12 && C > 12 ? int(std::lround(w.patches * 7)) : 0;
    const auto dice = [](int i, int k) { const double v = std::sin((i * 11 + k) * 12.9898 + 2.7) * 43758.5453; return v - std::floor(v); };
    static const double tones[4][3] = {{.190, .210, .160}, {.300, .210, .125}, {.150, .175, .225}, {.290, .270, .230}};
    V3 centre{};
    for (const V3& q : p) centre = centre + q * (1. / double(p.size()));
    for (int i = 0; i < many; ++i) {
      const double r0 = R * (.34 + .46 * dice(i, 1)), k0 = C * ((i + .6 * dice(i, 2)) / many), high = 2.3 + 1.9 * dice(i, 3), wide = 2.1 + 1.8 * dice(i, 4), lean = (dice(i, 5) - .5) * .7;
      const auto spot = [&](double x, double y) { return Vec2{k0 + x * std::cos(lean) - y * std::sin(lean), r0 + x * std::sin(lean) + y * std::cos(lean)}; };
      const auto lifted = [&](double x, double y, double by) {
        const Vec2 q = spot(x, y);
        const V3 o = on(q.z, q.x);
        V3 n = unit(cross(on(q.z + .6, q.x) - on(q.z - .6, q.x), on(q.z, q.x + .6) - on(q.z, q.x - .6)));
        if (g.closed && dot(n, V3{o.x - centre.x, 0, o.z - centre.z}) < 0) n = n * -1;
        return o + n * by;
      };
      constexpr int kSide = 7;
      const uint32_t start = uint32_t(to.m.positions.size() / 3);
      const auto dot4 = [&](V3 q, const double* tint, float sheen) { to.vertex(q.x, q.y, q.z, tint), to.m.materials.insert(to.m.materials.end(), {.92f, 0.f, sheen, .15f}); };
      for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
          const double u = 2. * x / (kSide - 1) - 1, v = 2. * y / (kSide - 1) - 1, ragged = 1 + .05 * std::sin(7 * u + 5 * v + i);
          const bool rim = !x || !y || x == kSide - 1 || y == kSide - 1;
          double tint[3];
          soil(spot(u * wide, v * high).z, spot(u * wide, v * high).x, tones[(i + 1) % 4], tint);
          for (double& t : tint) t *= rim ? .7 : 1;
          dot4(lifted(u * wide * ragged, v * high * ragged, rim ? .0012 : .0032), tint, .30f);
        }
      for (int y = 0; y + 1 < kSide; ++y)
        for (int x = 0; x + 1 < kSide; ++x) {
          const uint32_t a = start + uint32_t(y * kSide + x), b = a + 1, d = a + kSide, e = d + 1;
          to.m.indices.insert(to.m.indices.end(), {a, d, e, a, e, b});
        }
      const double thread[3] = {.42, .38, .30}, round = 4 * (wide + high);
      const int stitches = int(round / .62);
      for (int k = 0; k < stitches; ++k) {
        double t = (k + .3 * dice(k, i)) / stitches * round;
        Vec2 e{}, go{};
        if (t < 2 * wide) e = {t - wide, high}, go = {0, 1};
        else if ((t -= 2 * wide) < 2 * high) e = {wide, high - t}, go = {1, 0};
        else if ((t -= 2 * high) < 2 * wide) e = {wide - t, -high}, go = {0, -1};
        else t -= 2 * wide, e = {-wide, t - high}, go = {-1, 0};
        const double in = .34 + .1 * dice(k, 1), off = .22 + .12 * dice(k, 2), half = .055, askew = .16 * (dice(k, 3) - .4);
        const uint32_t s0 = uint32_t(to.m.positions.size() / 3);
        for (const auto& [far, lift_] : {std::pair{-in, .0044}, std::pair{0., .0052}, std::pair{off, .0020}})
          for (const double side : {-half, half}) dot4(lifted(e.x + go.x * far + go.z * (side + askew * far), e.z + go.z * far - go.x * (side + askew * far), lift_), thread, .30f);
        for (uint32_t q : {0u, 2u}) to.m.indices.insert(to.m.indices.end(), {s0 + q, s0 + q + 2, s0 + q + 3, s0 + q, s0 + q + 3, s0 + q + 1});
      }
    }
  }
  to.m.double_sided = true;
}

Figurine::Figurine(const Design& d) : mesh_(cached(bald(d), 2)) {
  std::vector<uint8_t> arm;  // joints from the shoulder out
  for (const Joint& j : mesh_->skin->joints) arm.push_back(j.name.starts_with("upperarm") || (j.parent >= 0 && arm[size_t(j.parent)]));
  // Paint splits the mesh at its seams; the skin itself is whole.
  bind_ = rest_joints(*mesh_->skin);
  std::map<std::tuple<long, long, long>, uint32_t> seen;
  std::vector<uint32_t> to(mesh_->positions.size() / 3);
  for (size_t i = 0; i < to.size(); ++i) {
    const float* p = &mesh_->positions[i * 3];
    auto [it, fresh] = seen.try_emplace({std::lround(p[0] * 2e4), std::lround(p[1] * 2e4), std::lround(p[2] * 2e4)}, uint32_t(rest_.size()));
    if (fresh) rest_.push_back({p[0], p[1], p[2]}), from_.push_back(uint32_t(i));
    to[i] = it->second;
  }
  for (size_t t = 0; t + 2 < mesh_->indices.size(); t += 3) {
    const uint32_t a = to[mesh_->indices[t]], b = to[mesh_->indices[t + 1]], c = to[mesh_->indices[t + 2]];
    if (a == b || b == c || c == a) continue;
    tris_.insert(tris_.end(), {a, b, c});
    double on = 0;
    for (uint32_t v : {a, b, c})
      for (size_t k = 0; k < 4; ++k) on += arm[mesh_->skin->joint_ids[size_t(from_[v]) * 4 + k]] * mesh_->skin->weights[size_t(from_[v]) * 4 + k] / 3;
    limb_.push_back(on > .5);
  }
  // Drawn, the body is finer and rounder: each corner goes out as far as the
  // fine skin stands before the faces about it.
  const Mesh& fine = *cached(bald(d), 1);
  constexpr double kCell = .06, kMost = .03;
  const auto cell = [](V3 p) { return std::tuple<int, int, int>{int(std::floor(p.x / kCell)), int(std::floor(p.y / kCell)), int(std::floor(p.z / kCell))}; };
  std::map<std::tuple<int, int, int>, std::vector<int>> near;
  for (size_t t = 0; t < tris_.size(); t += 3) {
    const V3 a = rest_[tris_[t]], b = rest_[tris_[t + 1]], c = rest_[tris_[t + 2]];
    const auto [x0, y0, z0] = cell({std::min({a.x, b.x, c.x}), std::min({a.y, b.y, c.y}), std::min({a.z, b.z, c.z})});
    const auto [x1, y1, z1] = cell({std::max({a.x, b.x, c.x}), std::max({a.y, b.y, c.y}), std::max({a.z, b.z, c.z})});
    for (int x = x0; x <= x1; ++x)
      for (int y = y0; y <= y1; ++y)
        for (int z = z0; z <= z1; ++z) near[{x, y, z}].push_back(int(t));
  }
  std::vector<double> proud(rest_.size(), 0);
  std::vector<V3> out(rest_.size(), V3{0, 0, 0});
  for (size_t t = 0; t < tris_.size(); t += 3) {
    const V3 a = rest_[tris_[t]], n = cross(rest_[tris_[t + 1]] - a, rest_[tris_[t + 2]] - a);
    for (size_t k = 0; k < 3; ++k) out[tris_[t + k]] = out[tris_[t + k]] + n;
  }
  for (size_t i = 0; i + 2 < fine.positions.size(); i += 3) {
    const V3 p{fine.positions[i], fine.positions[i + 1], fine.positions[i + 2]};
    const auto it = near.find(cell(p));
    if (it == near.end()) continue;
    double best = kMost * kMost, off = 0;
    int which = -1;
    for (int t : it->second) {
      const V3 a = rest_[tris_[size_t(t)]], b = rest_[tris_[size_t(t) + 1]], c = rest_[tris_[size_t(t) + 2]];
      double w[3];
      nearest_on(p, a, b, c, w);
      const V3 way = p - (a * w[0] + b * w[1] + c * w[2]);
      if (dot(way, way) < best) best = dot(way, way), which = t, off = dot(way, unit(cross(b - a, c - a)));
    }
    if (which >= 0)
      for (size_t k = 0; k < 3; ++k) proud[tris_[size_t(which) + k]] = std::max(proud[tris_[size_t(which) + k]], off);
  }
  for (size_t i = 0; i < rest_.size(); ++i) rest_[i] = rest_[i] + unit(out[i]) * proud[i];
}

std::vector<V3> Figurine::posed(const Pose& pose, const Stance& at) const {
  const Skin& s = *mesh_->skin;
  std::vector<V3> out(rest_.size());
  for (size_t i = 0; i < out.size(); ++i) {
    const size_t v = from_[i];
    V3 p{0, 0, 0};
    for (size_t k = 0; k < 4; ++k) {
      const double w = s.weights[v * 4 + k];
      if (w <= 0) continue;
      const size_t j = s.joint_ids[v * 4 + k];
      const float* m = &pose.world[j * 16];
      const V3 q = rest_[i] - bind_[j];
      p = p + V3{m[0] * q.x + m[4] * q.y + m[8] * q.z + m[12], m[1] * q.x + m[5] * q.y + m[9] * q.z + m[13], m[2] * q.x + m[6] * q.y + m[10] * q.z + m[14]} * w;
    }
    out[i] = at.point(p);
  }
  return out;
}

Pose Figurine::upright() const { return pose_of(*mesh_->skin, -1, 0); }

std::vector<V3> Figurine::along(const std::vector<V3>& places, const Pose& was, const Pose& now) const {
  const Skin& s = *mesh_->skin;
  const std::vector<V3> skin = posed(was, Stance{});
  std::vector<uint8_t> arm(skin.size(), 0);
  for (size_t t = 0; t < limb_.size(); ++t)
    if (limb_[t])
      for (size_t k = 0; k < 3; ++k) arm[tris_[t * 3 + k]] = 1;
  const auto axis = [](const float* m, int k) { return V3{m[k * 4], m[k * 4 + 1], m[k * 4 + 2]}; };
  std::vector<V3> out;
  std::vector<double> far(skin.size()), share(s.joints.size());
  for (const V3& p : places) {
    double least = 1e30;
    for (size_t i = 0; i < skin.size(); ++i)
      if (!arm[i]) far[i] = dot(skin[i] - p, skin[i] - p), least = std::min(least, far[i]);
    // Much of the skin near by has a say, so that a sheet bends and does not tear.
    const double wide = .003 + .25 * least;
    std::fill(share.begin(), share.end(), 0.);
    double sum = 0;
    for (size_t i = 0; i < skin.size(); ++i) {
      if (arm[i] || far[i] > least + 5 * wide) continue;
      const double w = std::exp((least - far[i]) / wide);
      sum += w;
      for (size_t k = 0; k < 4; ++k) share[s.joint_ids[size_t(from_[i]) * 4 + k]] += w * s.weights[size_t(from_[i]) * 4 + k];
    }
    V3 q{0, 0, 0};
    for (size_t j = 0; j < share.size(); ++j) {
      if (share[j] <= 0) continue;
      const float *a = &was.world[j * 16], *b = &now.world[j * 16];
      const V3 d = p - axis(a, 3);
      q = q + (axis(b, 3) + axis(b, 0) * dot(d, axis(a, 0)) + axis(b, 1) * dot(d, axis(a, 1)) + axis(b, 2) * dot(d, axis(a, 2))) * (share[j] / sum);
    }
    out.push_back(q);
  }
  return out;
}

Outfit::Outfit(const Design& wearer, std::vector<Garment> worn, const Design* mount) : self_(wearer), worn_(std::move(worn)) {
  if (wearer.type != "biped") throw Error("clothes need a biped body");
  if (mount) mount_ = std::make_unique<Figurine>(*mount);
  size_ = stature(wearer) / 1.75;
  const Mesh& m = *cached(wearer, 2);
  const std::vector<V3> all = rest_joints(*m.skin);
  for (const char* n : {"neck", "pelvis", "spine"}) joints_.push_back(all[size_t(joint_of(*m.skin, n))]);
  int k = 0;
  for (const char* n : {"neck", "pelvis", "thigh_l", "thigh_r", "shin_l", "shin_r"}) limbs_[k++] = joint_of(*m.skin, n);
}

V3 Outfit::skin(V3 from, V3 dir, double reach, bool arms) const {
  reach *= size_;
  // The farthest crossing within reach, past any folds.
  const std::vector<V3>& p = self_.rest();
  const std::vector<uint32_t>& t = self_.tris();
  double best = 0;
  for (size_t i = 0; i + 2 < t.size(); i += 3) {
    if (!arms && self_.limb()[i / 3]) continue;
    const V3 a = p[t[i]], e = p[t[i + 1]] - a, f = p[t[i + 2]] - a, h = cross(dir, f);
    const double det = dot(e, h);
    if (std::fabs(det) < 1e-12) continue;
    const V3 s = from - a, q = cross(s, e);
    const double u = dot(s, h) / det, v = dot(dir, q) / det, d = dot(f, q) / det;
    if (u >= 0 && v >= 0 && u + v <= 1 && d > best && d < reach) best = d;
  }
  return from + dir * (best > 0 ? best : arms ? .1 * size_ : 0);
}

Outfit::Tie Outfit::tie(V3 at) const {
  const std::vector<V3>& p = self_.rest();
  const std::vector<uint32_t>& t = self_.tris();
  Tie out{0, {1, 0, 0}, {0, .01, 0}};
  double best = 1e30;
  for (size_t i = 0; i + 2 < t.size(); i += 3) {
    double w[3];
    const V3 a = p[t[i]], b = p[t[i + 1]], c = p[t[i + 2]];
    nearest_on(at, a, b, c, w);
    const V3 d = at - (a * w[0] + b * w[1] + c * w[2]);
    if (dot(d, d) >= best) continue;
    best = dot(d, d);
    const V3 side = unit(b - a), face = unit(cross(b - a, c - a));
    out = {int(i), {w[0], w[1], w[2]}, {dot(d, side), dot(d, face), dot(d, cross(side, face))}};
  }
  return out;
}

V3 Outfit::held(const Tie& t, const std::vector<V3>& s) const {
  const uint32_t* v = &self_.tris()[size_t(t.tri)];
  const V3 a = s[v[0]], b = s[v[1]], c = s[v[2]];
  const V3 side = unit(b - a), face = unit(cross(b - a, c - a));
  return a * t.w[0] + b * t.w[1] + c * t.w[2] + side * t.off.x + face * t.off.y + cross(side, face) * t.off.z;
}

// Skin gives as the body moves; the edge of a garment slides on it and stays as
// even as it was cut.
std::vector<V3> Outfit::edges(const std::vector<V3>& s) const {
  std::vector<V3> out;
  for (const Edge& e : edges_) {
    std::vector<V3> line;
    for (int i = 0; i < e.count; ++i) line.push_back(held(ties_[size_t(e.first + i)], s));
    double length;
    line = evenly(line, e.count, e.closed, length, e.length);
    out.insert(out.end(), line.begin(), line.end());
  }
  return out;
}

void Outfit::hang(const Garment& g) {
  const Cut& cut = cut_of(g.kind);
  const Fabric& f = *fabric(g.fabric);
  const double L = cut.length * g.length * size_, W = cut.width * g.width * size_;
  const V3 neck = joints_[0], hips = joints_[1], spine = joints_[2];
  // Round an upright axis: 0 is behind, a quarter turn is the left side.
  auto out = [](double a) { return V3{std::sin(a), 0, -std::cos(a)}; };
  // A piece cut as part of a ring, so that it widens from `top` to the hem.
  auto ring = [&](double top, int rows, int cols) {
    const double turn = (W - top) / L, r0 = turn > 1e-6 ? top / turn : 0;
    return [=](int r, int c) {
      const double s = L * r / (rows - 1), x = double(c) / cols;
      if (turn <= 1e-6) return Vec2{top * x, s};
      const double a = turn * (x - .5);
      return Vec2{(r0 + s) * std::sin(a), (r0 + s) * std::cos(a) - r0};
    };
  };
  const auto edge = [&](int count, bool closed, double length) { edges_.push_back({int(ties_.size()), count, closed, length}); };
  auto hold = [&](int point, V3 at) {
    cloth_.hold(point);
    ties_.push_back(tie(at));
  };
  if (g.kind == "cape") {
    const int rows = 30, cols = 20;
    // From shoulder to shoulder over the back of the neck.
    std::vector<V3> line;
    for (int k = 0; k <= 60; ++k) {
      const V3 dir = unit({0, .8, -.6}), in = neck + V3{(k / 60. - .5) * .3, -.07, 0} * size_;
      line.push_back(skin(in, dir, .2) + dir * kSkin);
    }
    double top;
    const std::vector<V3> collar = evenly(line, cols, false, top);
    const auto flat = ring(top, rows, cols - 1);
    // Held out flat behind, as it was cut; then its edge goes to the collar and
    // it falls onto the back.
    const V3 mid = collar[size_t(cols / 2)] + V3{0, .03, -.02};
    const int first = cloth_.lay(rows, cols, flat, [&](int r, int c) {
      const Vec2 at = flat(r, c);
      return V3{at.x, mid.y - .1 * at.z, mid.z - .995 * at.z};
    }, f);
    edge(cols, false, top);
    for (int c = 0; c < cols; ++c) hold(first + c, collar[size_t(c)]);
  } else if (g.kind == "scarf") {
    const int cols = 5, rows = std::max(24, int(L / (W / (cols - 1)))) + 1;
    // Round the neck from the front left by the back to the front left again,
    // and outside the collar of a cape.
    std::vector<V3> line, way;
    for (int k = 0; k <= 90; ++k) {
      const double u = k / 90.;
      const V3 dir = out(2.5 - 2 * kPi * .97 * u);
      line.push_back(skin(neck + V3{0, .05 * size_, 0}, dir, .13) + dir * (.014 + .016 * u) + V3{0, .03 * size_, 0});
    }
    double about;
    evenly(line, 2, false, about);
    const int round = std::clamp(int(std::lround(about / (L / (rows - 1)))) + 1, 4, rows - 2), before = (rows - round) * 2 / 5;
    const std::vector<V3> loop = evenly(line, round, false, about);
    const double step = about / (round - 1);
    for (const V3& p : loop) way.push_back(unit({p.x - neck.x, 0, p.z - neck.z}));
    const int first = cloth_.lay(rows, cols, [&](int r, int c) { return Vec2{W * c / (cols - 1), step * r}; }, [&](int r, int c) {
      const int k = std::clamp(r - before, 0, round - 1);
      const double beyond = std::abs(r - before - k) * step, drop = W * c / (cols - 1);
      const V3 lean = r < before ? V3{.25, -.2, .95} : V3{.9, -.05, -.4};
      return loop[size_t(k)] + V3{0, -drop, 0} + way[size_t(k)] * (drop * .35) + lean * beyond;
    }, f);
    edge(round, false, about);
    for (int r = before; r < before + round; ++r) hold(first + r * cols, cloth_.at()[size_t(first + r * cols)]);
  } else if (g.kind == "skirt") {
    const int rows = 16, cols = g.pleated ? 48 : 32;
    // Its band lies on the skin.
    const auto off = [](int r) { return std::min(kSkin, .003 + .003 * r); };
    std::vector<V3> line;
    for (int k = 0; k < 90; ++k) {
      const V3 dir = out(2 * kPi * k / 90);
      line.push_back(skin({0, spine.y - .01 * size_, spine.z}, dir, .3) + dir * off(0));
    }
    double top;
    const std::vector<V3> waist = evenly(line, cols, true, top);
    // Cut to the body. Each thread hangs from the farthest the body stands out
    // above it, by its own length, and the cloth widens between two of them as
    // they part and nowhere else: over the hips, not in front. What it is
    // wider below is in folds that go in behind: nothing holds it out.
    const double step = L / (rows - 1);
    std::vector<V3> hung(size_t(rows * cols));
    for (int c = 0; c < cols; ++c) {
      constexpr int parts = 4;
      const V3 from = waist[size_t(c)], way = unit(V3{from.x, 0, from.z - spine.z});
      double y = from.y, far = std::hypot(from.x, from.z - spine.z);
      for (int k = 0; k <= parts * (rows - 1); ++k) {
        if (k % parts == 0) hung[size_t(k / parts * cols + c)] = V3{0, y, spine.z} + way * far;
        const V3 at = skin({0, y - step / parts, spine.z}, way, .4, false) + way * off((k + parts) / parts);
        const double more = std::clamp(std::hypot(at.x, at.z - spine.z) - far, 0., step / parts * .95);
        far += more, y -= std::sqrt(step * step / (parts * parts) - more * more);
      }
    }
    std::vector<double> about{top}, upright{top};
    constexpr int kFolds = 8;
    int hip = 0;
    for (int r = 1; r < rows; ++r) {
      double wide = 0;
      for (int c = 0; c < cols; ++c) wide += len(hung[size_t(r * cols + (c + 1) % cols)] - hung[size_t(r * cols + c)]);
      if (wide > upright.back() + 1e-3) hip = r;
      upright.push_back(wide);
    }
    const std::vector<V3> plain = hung;
    for (int r = 1; r < rows; ++r) {
      const double flare = r > hip ? std::max(0., W - upright[size_t(hip)]) * (r - hip) / (rows - 1 - hip) : 0;
      about.push_back(std::max(about.back(), upright[size_t(std::min(r, hip))] + flare));
		// Eight repeats with six samples each. Ease the ridges away from
		// the waist, fitting their depth to the available length of cloth.
		constexpr double ridge[] = {1, .72, -.7, -1, -.72, .7};
		const double u = std::clamp((double(r) / (rows - 1) - .16) / .25, 0., 1.);
		const double amplitude = .045 * size_ * u * u * (3 - 2 * u);
      const auto fold = [&](double deep) {
        double sum = 0;
        for (int c = 0; c < cols; ++c) {
          const V3 p = plain[size_t(r * cols + c)];
          const double turn = 2 * kPi * c / cols, behind = std::max(0., std::cos(turn));
					const double offset = g.pleated ? ridge[c % 6] : -behind * (1 + std::cos(kFolds * turn)) / 2;
					hung[size_t(r * cols + c)] = p + unit(V3{p.x, 0, p.z - spine.z}) * (deep * offset);
        }
        for (int c = 0; c < cols; ++c) sum += len(hung[size_t(r * cols + (c + 1) % cols)] - hung[size_t(r * cols + c)]);
        return sum;
      };
      double lo = 0, hi = g.pleated ? amplitude : .15;
      for (int k = 0; k < 20; ++k) (fold((lo + hi) / 2) < about.back() ? lo : hi) = (lo + hi) / 2;
      fold(lo);
      for (int c = 0; c < cols; ++c) {
        V3& q = hung[size_t(r * cols + c)];
        const V3 above = hung[size_t((r - 1) * cols + c)];
        const double x = q.x - above.x, z = q.z - above.z;
        q.y = above.y - std::sqrt(std::max(step * step * .1, step * step - x * x - z * z));
      }
    }
    const int first = cloth_.lay(rows, cols, [&](int r, int c) {
      return Vec2{len(hung[size_t(r * cols + (c + 1) % cols)] - hung[size_t(r * cols + c)]), step * r};
    }, [&](int r, int c) {
      return hung[size_t(r * cols + c)];
    }, f, true, false, g.pleated ? 6 : 0);
    for (int r = 0; r < rows; ++r)
      for (int c = 0; c < cols; ++c) cloth_.near(first + r * cols + c, off(r));
    edge(cols, true, top);
    for (int c = 0; c < cols; ++c) hold(first + c, waist[size_t(c)]);
  } else {
    const int cols = 4, rows = std::max(8, int(L / (W / (cols - 1)))) + 1;
    for (double side : {1., -1.}) {
      const V3 dir = out(side * .8);
      const V3 at = skin({0, hips.y + .1 * size_, spine.z}, dir, .3) + dir * kSkin;
      const V3 along = unit(V3{std::cos(side * .8), 0, std::sin(side * .8)});
      const int first = cloth_.lay(rows, cols, [&](int r, int c) { return Vec2{W * c / (cols - 1), L * r / (rows - 1)}; }, [&](int r, int c) {
        const double s = L * r / (rows - 1);
        return at + along * (W * (double(c) / (cols - 1) - .5)) + dir * (s * .8) + V3{0, -s * .6, 0};
      }, f);
      edge(cols, false, W);
      for (int c = 0; c < cols; ++c) hold(first + c, cloth_.at()[size_t(first + c)]);
    }
  }
}

// A body upright on level thighs sits on something, and so does the back of a
// skirt: a block under the thighs, or one out of the way.
constexpr V3 kNowhere{0, -1e4, 0};
constexpr uint32_t kBlock[36] = {0, 3, 2, 0, 1, 3, 4, 7, 5, 4, 6, 7, 0, 5, 1, 0, 4, 5, 2, 7, 6, 2, 3, 7, 0, 6, 4, 0, 2, 6, 1, 7, 3, 1, 5, 7};

std::vector<V3> Outfit::seat(const Pose& pose, const std::vector<V3>& skin, const Stance& at) const {
  std::vector<V3> out(8, kNowhere);
  if (mount_) return out;
  const auto joint = [&](int k) { return V3{pose.world[size_t(limbs_[k]) * 16 + 12], pose.world[size_t(limbs_[k]) * 16 + 13], pose.world[size_t(limbs_[k]) * 16 + 14]}; };
  if (unit(joint(0) - joint(1)).y < .7) return out;
  for (int k : {2, 3})
    if (std::fabs(unit(joint(k + 2) - joint(k)).y) > .35) return out;
  const V3 hip = (joint(2) + joint(3)) * .5, knee = (joint(4) + joint(5)) * .5, along = unit(V3{knee.x - hip.x, 0, knee.z - hip.z}), side{along.z, 0, -along.x};
  const double reach = dot(knee - hip, along) - .09 * size_, wide = std::fabs(dot(joint(2) - joint(3), side)) / 2 + .05 * size_;
  const Stance back{0, 0, 0, -at.yaw};
  double top = 1e30;
  for (size_t i = 0; i < self_.rest().size(); ++i) {
    const V3 p = back.point(skin[i] - V3{at.x, at.y, at.z}), d = p - hip;
    if (dot(d, along) > 0 && dot(d, along) < reach && std::fabs(dot(d, side)) < wide && d.y > -.16 * size_) top = std::min(top, p.y);
  }
  if (top > hip.y) return out;
  top -= .02;
  for (int k = 0; k < 8; ++k)
    out[size_t(k)] = at.point(V3{hip.x, k & 4 ? top : top - .3 * size_, hip.z} + side * (k & 1 ? wide : -wide) + along * (k & 2 ? reach : -.1 * size_));
  return out;
}

void Outfit::step(double dt, const Pose& pose, const Stance& at, const Air& air, const Pose* mount_pose, const Stance* mount_at) {
  if (worn_.empty() || dt <= 0) return;
  std::vector<V3> skin = self_.posed(pose, at);
  const size_t own = skin.size();
  if (mount_ && mount_pose && mount_at) {
    const std::vector<V3> under = mount_->posed(*mount_pose, *mount_at);
    skin.insert(skin.end(), under.begin(), under.end());
  }
  const size_t rest = skin.size();
  const std::vector<V3> block = seat(pose, skin, at);
  skin.insert(skin.end(), block.begin(), block.end());
  if (!dressed_) {
    // Put on as it was cut, on the body as it was made, which then takes up its
    // pose. A skirt that would be tossed up by the knees goes along with them at
    // once. What the body sits on comes up from below.
    cloth_ = Cloth(), ties_.clear(), edges_.clear();
    for (const Garment& g : worn_) hang(g);
    shell_.tris = self_.tris(), shell_.limb = self_.limb();
    if (rest > own)
      for (uint32_t v : mount_->tris()) shell_.tris.push_back(v + uint32_t(own));
    for (uint32_t v : kBlock) shell_.tris.push_back(v + uint32_t(rest));
    shell_.limb.resize(shell_.tris.size() / 3, 0);
    shell_.seat = int((shell_.tris.size() - std::size(kBlock)) / 3);
    std::vector<V3> start(skin.size());
    for (size_t i = 0; i < skin.size(); ++i) start[i] = i < own ? at.point(self_.rest()[i]) : i < rest ? skin[i] - V3{0, 1.3, 0} : kNowhere;
    cloth_.place([&](V3 p) { return at.point(p); });
    constexpr int kFit = 45, kRise = 30;
    bool wrapped = false;
    for (const Garment& g : worn_) wrapped |= g.kind == "skirt";
    const bool along = wrapped && leap(self_.upright(), pose) > .2 * size_;
    const int last = kFit + (along ? 60 : 75);
    shell_.now = start;
    std::vector<V3> to(ties_.size()), from;
    for (size_t i = 0; i < to.size(); ++i) from.push_back(cloth_.at()[size_t(cloth_.holds()[i])]);
    for (int k = 1; k <= last; ++k) {
      shell_.was = shell_.now;
      if (k == kFit + 1 && along) {
        for (size_t i = 0; i < skin.size(); ++i)
          if (i < own || i >= rest) shell_.now[i] = skin[i];
        follow(self_.upright(), pose, at);
      }
      const double u = along ? eased(clamp(double(k - kFit) / kRise, 0, 1)) : eased(std::min(1., double(k) / kFit));
      for (size_t i = along ? own : 0; i < rest; ++i) shell_.now[i] = start[i] + (skin[i] - start[i]) * u;
      const double pull = eased(std::min(1., k / 20.));
      const std::vector<V3> there = edges(shell_.now);
      for (size_t i = 0; i < to.size(); ++i) to[i] = from[i] + (there[i] - from[i]) * pull;
      cloth_.step(1 / 60., to, shell_, [](V3) { return V3{0, 0, 0}; });
    }
    dressed_ = still_ = true, stood_ = at, posed_ = pose;
    return;
  }
  if (still_) cloth_.go(V3{at.x - stood_.x, at.y - stood_.y, at.z - stood_.z} * (1 / dt)), still_ = false;
  stood_ = at;
  // A body that is in another pose all at once takes its clothes along.
  shell_.was = std::move(shell_.now), shell_.now = std::move(skin);
  if (std::fabs(shell_.was[rest].y - shell_.now[rest].y) > 1) std::copy(shell_.now.begin() + long(rest), shell_.now.end(), shell_.was.begin() + long(rest));
  if (leap(posed_, pose) > std::max(.2 * size_, 15 * dt)) follow(posed_, pose, at);
  posed_ = pose;
  cloth_.step(dt, edges(shell_.now), shell_, air);
}

double Outfit::leap(const Pose& was, const Pose& now) const {
  double far = 0;
  for (int j : limbs_) {
    const float *a = &was.world[size_t(j) * 16 + 12], *b = &now.world[size_t(j) * 16 + 12];
    far = std::max(far, std::hypot(double(b[0] - a[0]), double(b[1] - a[1]), double(b[2] - a[2])));
  }
  return far;
}

void Outfit::follow(const Pose& was, const Pose& now, const Stance& at) {
  const Stance back{0, 0, 0, -at.yaw};
  std::vector<V3> p;
  for (const V3& q : cloth_.at()) p.push_back(back.point(q - V3{at.x, at.y, at.z}));
  std::vector<V3> q = self_.along(p, was, now);
  // On the inside of a bend that leaves too little room: what hangs from its
  // edge is drawn out from there to its own length again.
  for (const Cloth::Grid& g : cloth_.grids()) {
    const auto held = [&](int k) { return std::find(cloth_.holds().begin(), cloth_.holds().end(), k) != cloth_.holds().end(); };
    if (!held(g.first) || held(g.first + g.cols)) continue;
    for (int c = 0; c < g.cols; ++c) {
      const auto at = [&](int r) { return size_t(g.first + r * g.cols + c); };
      std::vector<V3> way;
      double was_long = 0, is_long = 0;
      for (int r = 0; r < g.rows; ++r) {
        way.push_back(q[at(r)]);
        if (r) was_long += len(p[at(r)] - p[at(r - 1)]), is_long += len(q[at(r)] - q[at(r - 1)]);
      }
      const double much = g.closed ? 1 : eased(clamp((1 - is_long / was_long) / .06, 0, 1));
      if (much <= 0) continue;
      for (int pass = 0; pass < 6; ++pass) {
        std::vector<V3> soft = way;
        for (size_t r = 1; r + 1 < way.size(); ++r) soft[r] = (way[r - 1] + way[r] * 2 + way[r + 1]) * .25;
        way.swap(soft);
      }
      way.push_back(way.back() + unit(way.back() - way[way.size() - 4]) * 10);
      size_t k = 1;
      V3 last = way[0];
      double left = len(way[1] - way[0]);  // of the way before way[k]
      for (int r = 1; r < g.rows; ++r) {
        double go = len(p[at(r)] - p[at(r - 1)]);
        while (go > left && k + 1 < way.size()) go -= left, last = way[k], ++k, left = len(way[k] - last);
        last = last + unit(way[k] - last) * go, left -= go;
        q[at(r)] = q[at(r)] + (last - q[at(r)]) * much;
      }
    }
  }
  p.swap(q);
  size_t i = 0;
  cloth_.place([&](V3) { return at.point(p[i++]); });
  // What it is in now lets go of it without a push.
  shell_.was = shell_.now;
  const std::vector<V3> to = edges(shell_.now);
  for (int k = 0; k < 15; ++k) {
    cloth_.step(1 / 60., to, shell_, [](V3) { return V3{0, 0, 0}; });
    cloth_.go({0, 0, 0});
  }
}

void Outfit::carry(const Stance& to) {
  if (!dressed_) return;
  const Stance turn{0, 0, 0, to.yaw - stood_.yaw}, from = stood_;
  const auto move = [&](V3 p) { return turn.point(p - V3{from.x, from.y, from.z}) + V3{to.x, to.y, to.z}; };
  cloth_.carry(move, [&](V3 v) { return turn.point(v); });
  for (V3& p : shell_.now) p = move(p);
  stood_ = to;
}

Flag::Flag(const Garment& cut, V3 top, double length, double width, bool hangs, double arm) : cut_(cut) {
  const Fabric* f = fabric(cut.fabric);
  if (!f) throw Error("unknown fabric '" + cut.fabric + "'");
  const double grain = std::max(.04, std::max(length / 28, width / 18));
  const int rows = std::max(4, int(std::lround(length / grain)) + 1), cols = std::max(3, int(std::lround(width / grain)) + 1);
  const V3 out{std::sin(arm), 0, std::cos(arm)}, down{0, -1, 0};
  if (!hangs) breeze_ = out * 6;
  cloth_.lay(rows, cols, [&](int r, int c) { return Vec2{width * c / (cols - 1), length * r / (rows - 1)}; }, [&](int r, int c) {
    const double x = length * r / (rows - 1), y = width * c / (cols - 1);
    // Never quite flat: a flat sheet on edge would stand by itself.
    const V3 wave = cross(out, down) * (hangs ? 0 : .02 * std::sin(5 * x + 2 * y) * std::min(1., 4 * x));
    return top + (hangs ? down : out) * x + (hangs ? out : down) * y + wave;
  }, *f);
  for (int c = 0; c < cols; ++c) cloth_.hold(c), held_.push_back(cloth_.at()[size_t(c)]);
  // A narrow strip turns over at the least error, and costs little to do well.
  if (rows * cols <= 220) cloth_.parts = 8, cloth_.sweeps = 8;
}

void Flag::step(double dt, const Air& air) {
  static const Shell kNone;
  // Let go in a breeze that turns into the air there is: dropped at once, it
  // would fall in a heap.
  constexpr int kSettle = 180;
  for (int k = settled_ ? kSettle : 0; k < kSettle; ++k) {
    const double u = eased(std::min(1., k / (kSettle * .6)));
    cloth_.step(1 / 60., held_, kNone, [&](V3 p) { return breeze_ * (1 - u) + air(p) * u; });
  }
  settled_ = true;
  if (dt > 0) cloth_.step(dt, held_, kNone, air);
}

}  // namespace tessera::body
