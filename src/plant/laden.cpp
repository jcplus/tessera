// Snow on boughs. It follows the twigs: each carries a row of clumps that grow
// together into a finger, and all fingers of a bough make one closed body.
#include "tessera/plant/laden.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <mutex>

#include "grow.hpp"
#include "tessera/kernel/noise.hpp"

namespace tessera::plant {
namespace {

constexpr double kDip = .16;  // radians by which a full load bends a bough

double smooth_max(double a, double b, double k) {
  const double h = std::max(0., k - std::fabs(a - b)) / k;
  return std::max(a, b) + h * h * k * .25;
}

struct Spot { double up, turn; };  // of a fall: share of the height, about the stem
std::array<Spot, kFalls> falls(uint32_t variant) {
  std::array<Spot, kFalls> out;
  uint32_t seed = stir(variant + 21);
  for (int i = 0; i < kFalls; ++i) out[size_t(i)].turn = kTau * draw_from(seed), out[size_t(i)].up = 1 - (i + draw_from(seed)) / kFalls;
  return out;
}
double apart(const Spot& s, double up, double turn) { return std::fabs(up - s.up) * 2.4 + std::acos(std::cos(turn - s.turn)) * .32; }

// One closed body over a bough: above it swells over the clumps, below it is
// flatter; both halves share the vertices of the rim.
struct Body {
  std::vector<V3> p, core;  // core: where it shrinks to when the snow is gone
  std::vector<uint32_t> index;
};
Body body(const Growth& g, const Bough& b, double droop, int fine, uint32_t& dice) {
  const Limb& limb = g.limbs[b.limb];
  const V3 root = limb.p.front(), tip = limb.p.back();
  const double L = std::max(1e-3, std::hypot(tip.x - root.x, tip.z - root.z)), ex = (tip.x - root.x) / L, ez = (tip.z - root.z) / L;
  auto along = [&](V3 p) { return ((p.x - root.x) * ex + (p.z - root.z) * ez) / L; };
  auto aside = [&](V3 p) { return ((p.z - root.z) * ex - (p.x - root.x) * ez) / L; };
  auto height = [&](double u, double v) {
    double y = limb.p.back().y;
    for (size_t i = 1; i < limb.p.size(); ++i) {
      const double a = along(limb.p[i - 1]), c = along(limb.p[i]);
      if (u > c && i + 1 < limb.p.size()) continue;
      y = limb.p[i - 1].y + (limb.p[i].y - limb.p[i - 1].y) * clamp((u - a) / std::max(1e-6, c - a), -.1, 1.4);
      break;
    }
    return y - (.12 + .3 * droop) * std::fabs(v) * L;
  };
  struct Clump { double x, z, c, s, wide, tall; };
  std::vector<Clump> clumps;
  double widest = .1, longest = 1;
  auto twig = [&](double x0, double z0, double x1, double z1, double load, bool main) {
    const double far = std::hypot(x1 - x0, z1 - z0);
    if (far < 1e-3) return;
    const int count = std::max(2, int(std::lround(far / (main ? .08 : .07))));
    for (int i = 0; i < count; ++i) {
      if (draw_from(dice) < .1) continue;  // here and there one has dropped out
      const double t = (main ? .04 : .12) + (main ? .96 : .88) * (i + .6 * draw_from(dice)) / count, wide = (main ? .1 : .075 * std::min(1.15, load)) * (1 - .45 * t) * (.7 + .62 * draw_from(dice));
      clumps.push_back({x0 + (x1 - x0) * t, z0 + (z1 - z0) * t, (x1 - x0) / far, (z1 - z0) / far, wide, wide * (1 + .5 * draw_from(dice))});
      widest = std::max(widest, std::fabs(clumps.back().z) + wide), longest = std::max(longest, clumps.back().x + wide);
    }
  };
  twig(.06, 0, 1, 0, 1, true);
  for (size_t i = b.first; i < b.last; ++i) {
    const Blade& q = g.blades[i];
    const V3 end = q.base + q.axis * (q.length * .85);
    const double x0 = along(q.base), z0 = aside(q.base), x1 = along(end), z1 = aside(end);
    if (q.axis.y < -.6 || std::hypot(x1 - x0, z1 - z0) < .12) continue;  // hanging ones hold none
    if (draw_from(dice) < .22) continue;
    twig(x0, z0, x1, z1, .55 + .7 * draw_from(dice), false);
  }
  const int rows = std::max(6, int(std::lround(fine * 1.4))), columns = std::max(4, fine) / 2 * 2, line = columns + 1;
  struct Cell { double x, z, raw, thick; };
  std::vector<Cell> cells;
  for (int i = 0; i <= rows; ++i)
    for (int j = 0; j <= columns; ++j) {
      const double x = -.06 + (longest + .14) * i / rows, z = (widest + .05) * (2. * j / columns - 1);
      double raw = -1;
      for (const Clump& k : clumps) {
        const double dx = x - k.x, dz = z - k.z, a = (dx * k.c + dz * k.s) / k.tall, o = (dz * k.c - dx * k.s) / k.wide;
        raw = smooth_max(raw, k.wide * (1 - a * a - o * o), .03);
      }
      raw += .018 * swells(x * 11 + double(b.limb) * 7, z * 11);
      cells.push_back({x, z, raw, raw > 0 && i && j && i < rows && j < columns ? std::sqrt(raw * .16) * (1 + .35 * swells(x * 7, z * 7 + double(b.limb) * 3)) : 0});
    }
  // Corners just outside the snow go to its edge, so that the outline runs smoothly.
  std::vector<Cell> moved = cells;
  for (int k = 0; k < int(cells.size()); ++k) {
    if (cells[size_t(k)].thick > 0) continue;
    const int i = k / line, j = k % line;
    double x = 0, z = 0;
    int near = 0;
    for (int di = -1; di <= 1; ++di)
      for (int dj = -1; dj <= 1; ++dj) {
        if (i + di < 0 || i + di > rows || j + dj < 0 || j + dj > columns) continue;
        const Cell& in = cells[size_t((i + di) * line + j + dj)];
        if (in.thick <= 0) continue;
        const Cell& c = cells[size_t(k)];
        const double t = clamp(c.raw / (c.raw - in.raw), 0, .9);
        x += c.x + (in.x - c.x) * t, z += c.z + (in.z - c.z) * t, ++near;
      }
    if (near) moved[size_t(k)].x = x / near, moved[size_t(k)].z = z / near;
  }
  Body out;
  const double scale = .45 * L + .45 * std::min(1., L);
  std::vector<int> top(cells.size(), -1), under(cells.size(), -1);
  auto put = [&](const Cell& c, double lift) {
    const double y = height(c.x, c.z) + lift;
    out.p.push_back({root.x + (ex * c.x - ez * c.z) * L, y, root.z + (ez * c.x + ex * c.z) * L});
    out.core.push_back({root.x + ex * c.x * L, height(c.x, 0) - .01 * L, root.z + ez * c.x * L});
    return int(out.p.size() - 1);
  };
  auto corner = [&](int k, bool above) {
    int& at = (above ? top : under)[size_t(k)];
    if (at >= 0) return uint32_t(at);
    const Cell& c = moved[size_t(k)];
    if (c.thick <= 0) {  // the rim belongs to both
      top[size_t(k)] = under[size_t(k)] = put(c, 0);
      return uint32_t(at);
    }
    at = put(c, (above ? 1 : -.25) * c.thick * scale);
    return uint32_t(at);
  };
  for (int i = 0; i < rows; ++i)
    for (int j = 0; j < columns; ++j) {
      const int c[4] = {i * line + j, i * line + j + 1, (i + 1) * line + j, (i + 1) * line + j + 1};
      if (std::all_of(c, c + 4, [&](int k) { return moved[size_t(k)].thick <= 0; })) continue;
      for (bool above : {true, false}) {
        uint32_t v[4];
        for (int k = 0; k < 4; ++k) v[k] = corner(c[k], above);
        auto face = [&](int a, int d, int e) {
          if (above) out.index.insert(out.index.end(), {v[a], v[d], v[e]});
          else out.index.insert(out.index.end(), {v[a], v[e], v[d]});
        };
        // A face with all corners on the rim would lie in the other half as well.
        auto flat = [&](int a, int d, int e) { return moved[size_t(c[a])].thick <= 0 && moved[size_t(c[d])].thick <= 0 && moved[size_t(c[e])].thick <= 0; };
        const bool slash = moved[size_t(c[1])].thick + moved[size_t(c[2])].thick >= moved[size_t(c[0])].thick + moved[size_t(c[3])].thick;
        const int t[2][3] = {{0, 1, 2}, {1, 3, 2}}, u[2][3] = {{0, 1, 3}, {0, 3, 2}};
        for (int k = 0; k < 2; ++k) {
          const int* q = slash ? t[k] : u[k];
          if (!flat(q[0], q[1], q[2])) face(q[0], q[1], q[2]);
        }
      }
    }
  return out;
}

}  // namespace

bool bears_snow(const Design& d) { return d.type == "conifer" && (d.get("pads") < .5 || d.get("age") <= .25); }

double fall_begins(int fall, uint32_t seed) {
  uint32_t s = stir(seed + uint32_t(fall) * 977u);
  return .04 + .2 * fall + .14 * draw_from(s);
}
// The snow is gone in a fifth of a second; the bough swings up and bounces.
double slid(double since) {
  if (since <= 0) return 0;
  return clamp(1 - std::exp(-2.6 * since) * std::cos(10 * since), 0, 1);
}

std::shared_ptr<const Laden> laden(const Design& d, uint32_t variant, Form form) {
  static std::mutex lock;
  static std::map<std::string, std::shared_ptr<const Laden>> made;
  const std::string key = d.key() + "#" + std::to_string(variant) + "#" + std::to_string(form.detail) + (form.bare ? "#bare" : form.autumn ? "#autumn" : "");
  {
    std::lock_guard<std::mutex> g(lock);
    if (const auto it = made.find(key); it != made.end()) return it->second;
  }
  auto out = std::make_shared<Laden>();
  const Growth g = grow(d, variant);
  const auto spots = falls(variant);
  Mesh plant = *cached(d, variant, form);
  double hi = 0;
  for (size_t i = 1; i < plant.positions.size(); i += 3) hi = std::max(hi, double(plant.positions[i]));
  Mesh snow;
  snow.name = "snow", snow.material = {.82f, 0, .1f, .2f};
  std::vector<float> holds;
  std::vector<int> of;  // the fall of each vertex
  std::vector<V3> core;
  uint32_t dice = stir(variant * 7919u + 5);
  const int fine = std::max(6, int(std::lround(11 * std::sqrt(clamp(form.detail, .1, 1)))));
  for (const Bough& b : g.boughs) {
    const Limb& limb = g.limbs[b.limb];
    const V3 root = limb.p.front(), tip = limb.p.back();
    const double way = std::atan2(tip.x - root.x, tip.z - root.z), length = std::hypot(tip.x - root.x, tip.z - root.z);
    if (std::fabs(tip.y - root.y) > 1.6 * length) continue;  // too steep for it to stay
    int fall = 0;
    for (int k = 1; k < kFalls; ++k)
      if (apart(spots[size_t(k)], root.y / hi, way) < apart(spots[size_t(fall)], root.y / hi, way)) fall = k;
    const double load = draw_from(dice) < .2 ? .1 + .25 * draw_from(dice) : .55 + .75 * draw_from(dice);
    out->loads.push_back({root, way, length, load, fall});
    if (load < .3) continue;
    const Body body_ = body(g, b, d.get("droop"), fine, dice);
    const uint32_t base = uint32_t(snow.positions.size() / 3);
    for (size_t i = 0; i < body_.p.size(); ++i) {
      snow.positions.insert(snow.positions.end(), {float(body_.p[i].x), float(body_.p[i].y), float(body_.p[i].z)});
      snow.colors.insert(snow.colors.end(), {.86f, .9f, .95f});
      holds.push_back(float(root.y)), of.push_back(fall), core.push_back(body_.core[i]);
    }
    for (uint32_t i : body_.index) snow.indices.push_back(base + i);
  }
  snow.compute_normals();
  // How far a full load draws a place down: boughs turn about their roots.
  auto sinks = [&](V3 p) { return kDip * std::hypot(p.x, p.z) * eased(p.y / (.12 * hi)); };
  auto rigged = [&](Mesh& m, const std::vector<float>& at) -> std::shared_ptr<Skin> {
    if (!m.skin) rig(m, g.flex, at, hi);
    if (!m.skin) return nullptr;
    auto skin = std::make_shared<Skin>(*m.skin);
    skin->morphs.assign(kFalls, {});
    for (int k = 0; k < kFalls; ++k) skin->morphs[size_t(k)].name = "fall" + std::to_string(k);
    m.skin = skin;
    return skin;
  };
  const auto white = rigged(snow, holds), green = rigged(plant, {});
  auto morph = [](Skin& skin, int k, size_t v, V3 by) {
    Morph& q = skin.morphs[size_t(k)];
    q.at.push_back(uint32_t(v)), q.move.insert(q.move.end(), {float(by.x), float(by.y), float(by.z)}), q.turn.insert(q.turn.end(), {0.f, 0.f, 0.f});
  };
  if (white)
    for (size_t v = 0; v < of.size(); ++v) {
      const V3 p{snow.positions[v * 3], snow.positions[v * 3 + 1], snow.positions[v * 3 + 2]};
      const double low = sinks(p);
      morph(*white, of[v], v, core[v] - p + V3{0, low, 0});
      snow.positions[v * 3 + 1] -= float(low);
    }
  if (green)
    for (size_t v = 0; v < plant.positions.size() / 3; ++v) {
      const V3 p{plant.positions[v * 3], plant.positions[v * 3 + 1], plant.positions[v * 3 + 2]};
      const double low = sinks(p);
      if (low < .002 * hi) continue;
      // Boughs of one fall move together; needles between two go a bit with each.
      double share[kFalls], all = 0;
      for (int k = 0; k < kFalls; ++k) all += share[k] = std::exp(-14 * apart(spots[size_t(k)], p.y / hi, std::atan2(p.x, p.z)));
      double kept = 0;
      for (int k = 0; k < kFalls; ++k) kept += share[k] = share[k] / all > .08 ? share[k] / all : 0;
      for (int k = 0; k < kFalls; ++k)
        if (share[k] > 0) morph(*green, k, v, {0, low * share[k] / kept, 0});
      plant.positions[v * 3 + 1] -= float(low);
    }
  out->plant = std::make_shared<const Mesh>(std::move(plant)), out->snow = std::make_shared<const Mesh>(std::move(snow));
  std::lock_guard<std::mutex> hold(lock);
  return made.emplace(key, out).first->second;
}

}  // namespace tessera::plant
