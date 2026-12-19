// Cutting a triangle by fields given at its corners. Meshes that meet along
// such a cut share its points, so each can leave out what the other draws.
#pragma once

#include <array>
#include <cmath>

namespace tessera {

// First value of settlement.edge (the second is the side of the Blocks block)
// at cells hidden under a building.
constexpr float kBuried = 1000;
// Water deeper than this is crossed on a deck, with the ground left below it.
constexpr float kWet = .05f;

// A convex piece of a triangle; points are weights of its three corners.
struct Piece {
  std::array<std::array<double, 3>, 16> at;
  int count = 0;
  static Piece whole() {
    Piece p;
    p.count = 3;
    p.at[0] = {1, 0, 0}, p.at[1] = {0, 1, 0}, p.at[2] = {0, 0, 1};
    return p;
  }
  double value(int i, const double f[3]) const { return at[size_t(i)][0] * f[0] + at[size_t(i)][1] * f[1] + at[size_t(i)][2] * f[2]; }
  double area() const {  // share of the triangle
    double s = 0;
    for (int i = 1; i + 1 < count; ++i) {
      const auto &a = at[0], &b = at[size_t(i)], &c = at[size_t(i) + 1];
      s += (b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]);
    }
    return std::fabs(s);
  }
  // The part where the field is above 0 (sign 1) or below it (sign -1).
  Piece keep(const double f[3], int sign) const {
    Piece out;
    for (int i = 0; i < count; ++i) {
      int j = (i + 1) % count;
      double a = value(i, f) * sign, b = value(j, f) * sign;
      if (a >= 0) out.push(at[size_t(i)]);
      if ((a > 0 && b < 0) || (a < 0 && b > 0)) {
        double t = a / (a - b);
        std::array<double, 3> m;
        for (int k = 0; k < 3; ++k) m[size_t(k)] = at[size_t(i)][size_t(k)] + (at[size_t(j)][size_t(k)] - at[size_t(i)][size_t(k)]) * t;
        out.push(m);
      }
    }
    if (out.count < 3 || out.area() < 1e-7) out.count = 0;
    return out;
  }

 private:
  void push(const std::array<double, 3>& p) {
    if (count < int(at.size())) at[size_t(count++)] = p;
  }
};

}  // namespace tessera
