// Procedural mesh builder.
#include <cmath>

#include "tessera/kernel/scene.hpp"

namespace tessera {

void MeshBuilder::vertex(double x, double y, double z, const double c[3]) {
  m.positions.insert(m.positions.end(), {float(x), float(y), float(z)});
  for (int i = 0; i < 3; ++i) m.colors.push_back(float(std::pow(clamp(c[i], 0, 1), 2.2)));
}

void MeshBuilder::rgb(uint32_t hex, double f, double out[3]) {
  for (int i = 0; i < 3; ++i) out[i] = ((hex >> (16 - 8 * i)) & 255) / 255.0 * f;
}

void MeshBuilder::lobe(double cx, double cy, double cz, double rx, double ry, double rz, uint32_t low, uint32_t high, Rng& r, int seg) {
  uint32_t base = uint32_t(m.positions.size() / 3);
  const int rings = 6;
  double lo[3], hi[3];
  rgb(low, 1, lo), rgb(high, 1, hi);
  for (int j = 0; j <= rings; ++j) {
    double phi = M_PI * (double(j) / rings - .5);
    for (int i = 0; i < seg; ++i) {
      double a = 2 * M_PI * (i + .21 * j) / seg, rad = std::cos(phi) * (1 + .09 * std::sin(a * 4 + j * .5) + (r() - .5) * .11);
      double t = std::pow(.5 + .5 * std::sin(phi), 1.6), c[3];
      for (int k = 0; k < 3; ++k) c[k] = lo[k] + (hi[k] - lo[k]) * t;
      vertex(cx + rx * std::cos(a) * rad, cy + ry * (std::sin(phi) + (r() - .5) * .14 * rad), cz + rz * .91 * std::sin(a) * rad, c);
    }
  }
  for (int j = 0; j < rings; ++j)
    for (int i = 0; i < seg; ++i) {
      uint32_t a = base + j * seg + i, b = base + j * seg + (i + 1) % seg, c = a + seg, d = b + seg;
      m.indices.insert(m.indices.end(), {a, c, b, b, c, d});
    }
}

void MeshBuilder::cone(double cx, double y0, double cz, double r0, double r1, double h, uint32_t col, uint32_t tip, int seg) {
  uint32_t base = uint32_t(m.positions.size() / 3);
  double c0[3], c1[3];
  rgb(col, 1, c0), rgb(tip, 1, c1);
  for (int i = 0; i < seg; ++i) {
    double a = 2 * M_PI * i / seg;
    vertex(cx + r0 * std::cos(a), y0, cz + r0 * std::sin(a), c0);
    vertex(cx + r1 * std::cos(a), y0 + h, cz + r1 * std::sin(a), c1);
  }
  for (int i = 0; i < seg; ++i) {
    uint32_t a = base + 2 * i, b = base + 2 * ((i + 1) % seg);
    m.indices.insert(m.indices.end(), {a, a + 1, b, b, a + 1, b + 1});
  }
}

void MeshBuilder::box(double cx, double cy, double cz, double sx, double sy, double sz, uint32_t col, int open) {
  double c[3];
  rgb(col, 1, c);
  const double hx = sx / 2, hy = sy / 2, hz = sz / 2;
  // Each face: normal axis, sign; corners listed counter-clockwise from outside.
  const int faces[6][4][3] = {
      {{1, -1, -1}, {1, 1, -1}, {1, 1, 1}, {1, -1, 1}},     {{-1, -1, 1}, {-1, 1, 1}, {-1, 1, -1}, {-1, -1, -1}},
      {{-1, 1, -1}, {-1, 1, 1}, {1, 1, 1}, {1, 1, -1}},     {{-1, -1, 1}, {-1, -1, -1}, {1, -1, -1}, {1, -1, 1}},
      {{-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}},     {{1, -1, -1}, {-1, -1, -1}, {-1, 1, -1}, {1, 1, -1}}};
  for (int i = 0; i < 6; ++i) {
    if ((i == 2 && (open & kNoTop)) || (i == 3 && (open & kNoBottom))) continue;
    const auto& f = faces[i];
    uint32_t base = uint32_t(m.positions.size() / 3);
    double shade = f[0][1] == f[1][1] && f[1][1] == f[2][1] ? (f[0][1] > 0 ? 1.06 : .8) : .93;
    double cc[3] = {c[0] * shade, c[1] * shade, c[2] * shade};
    for (const auto& v : f) vertex(cx + v[0] * hx, cy + v[1] * hy, cz + v[2] * hz, cc);
    m.indices.insert(m.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
  }
}

Mesh MeshBuilder::done(const std::string& name) {
  m.name = name;
  m.compute_normals();
  return std::move(m);
}

}  // namespace tessera
