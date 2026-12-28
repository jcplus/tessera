// Internal: machinery inside living bodies. Tubes, turned parts and rings that
// ride on the joints of the body, some of which carry light from where it is
// made to where it is spent.
#pragma once

#include <functional>

#include "rig.hpp"

namespace tessera::body {

// What gives off light: how strongly, and how far it is from the source at the
// beginning and at the end of a part, 0..1 of the whole way.
struct Glow { double much = 0, from = 0, to = 0; };
struct Hold { std::array<uint16_t, 4> joint{}; std::array<float, 4> weight{1, 0, 0, 0}; };

struct Works {
  Mesh m;
  std::shared_ptr<Skin> skin = std::make_shared<Skin>();
  std::function<Hold(V3)> hold;  // what moves a place

  uint32_t put(V3 p, V3 n, V3 c, const Material& mat, double much, double far) {
    m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)});
    m.normals.insert(m.normals.end(), {float(n.x), float(n.y), float(n.z)});
    m.colors.insert(m.colors.end(), {float(c.x), float(c.y), float(c.z)});
    m.materials.insert(m.materials.end(), {mat.roughness, mat.metal, mat.sheen, mat.specular});
    m.charge.insert(m.charge.end(), {float(much), float(far)});
    const Hold h = hold(p);
    skin->joint_ids.insert(skin->joint_ids.end(), h.joint.begin(), h.joint.end()), skin->weights.insert(skin->weights.end(), h.weight.begin(), h.weight.end());
    return uint32_t(m.positions.size() / 3 - 1);
  }
  // Rings of places joined to a surface; closed: the last ring meets the first.
  // Ends that nothing covers are shut.
  void rings(const std::vector<std::vector<V3>>& at, V3 color, const Material& mat, Glow g, bool closed, bool shut) {
    const size_t R = at.size(), N = at[0].size(), first = m.positions.size() / 3;
    for (size_t r = 0; r < R; ++r) {
      V3 mid{};
      for (const V3& p : at[r]) mid = mid + p * (1. / double(N));
      for (size_t k = 0; k < N; ++k) {
        const size_t a = closed ? (r + R - 1) % R : r ? r - 1 : 0, b = closed ? (r + 1) % R : std::min(r + 1, R - 1);
        V3 n = cross(at[r][(k + 1) % N] - at[r][(k + N - 1) % N], at[b][k] - at[a][k]);
        if (len(n) < 1e-12) n = at[r][k] - mid;
        if (dot(n, at[r][k] - mid) < 0) n = n * -1.;
        put(at[r][k], unit(n), color, mat, g.much, g.from + (g.to - g.from) * double(r) / double(R - 1));
      }
    }
    const auto face = [&](uint32_t a, uint32_t b, uint32_t c) {
      const auto at_ = [&](uint32_t i, const std::vector<float>& v) { return V3{v[i * 3], v[i * 3 + 1], v[i * 3 + 2]}; };
      const V3 f = cross(at_(b, m.positions) - at_(a, m.positions), at_(c, m.positions) - at_(a, m.positions));
      if (dot(f, at_(a, m.normals) + at_(b, m.normals) + at_(c, m.normals)) < 0) std::swap(b, c);
      m.indices.insert(m.indices.end(), {a, b, c});
    };
    const auto id = [&](size_t r, size_t k) { return uint32_t(first + (r % R) * N + k % N); };
    for (size_t r = 0; r + (closed ? 0 : 1) < R; ++r)
      for (size_t k = 0; k < N; ++k) face(id(r, k), id(r, k + 1), id(r + 1, k + 1)), face(id(r, k), id(r + 1, k + 1), id(r + 1, k));
    if (!closed && shut)
      for (const size_t r : {size_t(0), R - 1}) {
        V3 mid{};
        for (const V3& p : at[r]) mid = mid + p * (1. / double(N));
        const V3 n = unit(mid - [&] { V3 o{}; for (const V3& p : at[r ? r - 1 : 1]) o = o + p * (1. / double(N)); return o; }());
        const double far = r ? g.to : g.from;
        const uint32_t c = put(mid, n, color, mat, g.much, far);
        for (size_t k = 0; k < N; ++k) put(at[r][k], n, color, mat, g.much, far);
        for (uint32_t k = 0; k < N; ++k) face(c, c + 1 + k, c + 1 + uint32_t((k + 1) % N));
      }
  }
  // A tube along a way; `thick` gives its radius at a share 0..1 of its places.
  void tube(const std::vector<V3>& way, const std::function<double(double)>& thick, int sides, V3 color, const Material& mat, Glow g = {}, bool closed = false, bool shut = true) {
    std::vector<std::vector<V3>> all;
    const size_t n = way.size();
    V3 side{};
    for (size_t i = 0; i < n; ++i) {
      const V3 run = unit(closed ? way[(i + 1) % n] - way[(i + n - 1) % n] : way[std::min(i + 1, n - 1)] - way[i ? i - 1 : 0]);
      if (len(side) < .5) side = unit(cross(run, std::fabs(run.y) < .9 ? V3{0, 1, 0} : V3{1, 0, 0}));
      side = unit(side - run * dot(side, run));
      const V3 up = cross(run, side);
      const double r = thick(double(i) / double(n - 1));
      std::vector<V3> ring;
      for (int k = 0; k < sides; ++k) ring.push_back(way[i] + side * (r * std::cos(k * kTau / sides)) + up * (r * std::sin(k * kTau / sides)));
      all.push_back(std::move(ring));
    }
    rings(all, color, mat, g, closed, shut);
  }
  // A turned part: radii and places along an axis.
  void turned(V3 at, V3 axis, const std::vector<std::array<double, 2>>& line, int sides, V3 color, const Material& mat, Glow g = {}, bool shut = true) {
    axis = unit(axis);
    const V3 side = unit(cross(axis, std::fabs(axis.y) < .9 ? V3{0, 1, 0} : V3{1, 0, 0})), up = cross(axis, side);
    std::vector<std::vector<V3>> all;
    for (const auto& [r, h] : line) {
      std::vector<V3> ring;
      for (int k = 0; k < sides; ++k) ring.push_back(at + axis * h + side * (r * std::cos(k * kTau / sides)) + up * (r * std::sin(k * kTau / sides)));
      all.push_back(std::move(ring));
    }
    rings(all, color, mat, g, false, shut);
  }
  void ball(V3 at, V3 axis, double r, double high, int sides, V3 color, const Material& mat, Glow g = {}) {
    std::vector<std::array<double, 2>> line;
    for (int i = 1; i < sides / 2 + 1; ++i) { const double a = i * kTau / 2 / (sides / 2 + 1); line.push_back({r * std::sin(a), -high * std::cos(a)}); }
    turned(at, axis, line, sides, color, mat, g);
  }
  // Of the joints of that rig.
  Mesh done(const Rig& rig) {
    skin->joints = joints_of(rig), m.skin = skin;
    return std::move(m);
  }
};
inline V3 colour(const Design& d, const char* region) {
  const uint32_t x = d.color(region);
  const auto one = [&](int shift) { return std::pow(((x >> shift) & 255) / 255., 2.2); };
  return {one(16), one(8), one(0)};
}

}  // namespace tessera::body
