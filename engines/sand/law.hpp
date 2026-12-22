// What sand does: how firm it is, how steep it stands, how water soaks into
// it and how running water carries it. Pure functions in SI units.
//
// Packing w, -1..1: 1 just poured, 0 as it grew, -0.4 patted, -1 stamped.
// Moisture 0..1: share of the pores filled with water.
#pragma once

#include <algorithm>
#include <cmath>

#include "tessera/kernel/math.hpp"

namespace tessera::sand {

inline double ramp(double a, double b, double v) { return eased((v - a) / (b - a)); }
inline double mix(double a, double b, double t) { return a + (b - a) * t; }

constexpr double kWeight = 16900;  // unit weight of damp sand, N/m3
constexpr double kRepose = .675;   // dry sand rests at 34 degrees
constexpr double kPores = .4;      // share of the volume

struct Strength {
  double crit = kRepose;  // steepest stable slope, rise per metre
  double rate = .2;       // share of the excess that slides at a time
  double soft = 0;        // 0..1, undermines the bank above
};

// Water bridges between the grains hold damp sand together. They form with
// the first water and then hardly change.
inline double bond(double moisture) { return ramp(.03, .20, moisture); }
// Pa: 0.3 kPa poured loosely, 1 kPa as it grew, 2.5 kPa stamped.
inline double cohesion(double moisture, double w) { return 1000 * bond(moisture) * (w >= 0 ? mix(1, .3, std::min(w, 1.0)) : mix(1, 2.5, std::min(-w, 1.0))); }

// Steepest slope of a bank `wall` metres high that cohesion c (Pa) holds,
// between the slope of repose and nearly upright.
inline double steepest(double c, double wall, double repose) {
  if (c <= 1) return repose;
  const double phi = std::atan(repose), x = std::max(wall, 0.0) * kWeight / (4 * c * std::cos(phi));
  const double a = 1 + x * std::sin(phi), b = x * std::cos(phi);
  const double angle = M_PI - std::asin(std::min(x / std::hypot(a, b), 1.0)) - std::atan2(b, a);
  return std::min(std::tan(clamp(angle, phi, 1.5533)), 12.0);
}
// Highest bank that stands upright, metres.
inline double upright(double c, double repose = kRepose) {
  double lo = 0, hi = 5;
  for (int i = 0; i < 40; ++i) {
    double m = .5 * (lo + hi);
    (steepest(c, m, repose) >= 12 ? lo : hi) = m;
  }
  return lo;
}

// wall: height over the foot of the slope; above: height over the ground
// water; depth: water on top, all in metres.
inline Strength strength(double moisture, double w, double wall, double above, double depth) {
  const double under = ramp(.004, .025, depth), soaked = std::max(ramp(.84, .985, moisture), under);
  // Water that seeps out of a face lifts the grains, and soaked sand runs
  // down to half the slope of repose. High above the ground water it only
  // soaks in and presses them together.
  const double perched = ramp(.5, .65, above);
  const double repose = mix(kRepose, mix(.31, kRepose, perched), soaked) * (1 - .1 * std::max(w, 0.0));
  Strength s;
  s.crit = steepest(cohesion(moisture, w) * (1 - soaked * (1 - .4 * perched)), wall, repose);
  s.rate = mix(mix(.20, .07, soaked), .016, under);
  s.soft = ramp(.03, .14, depth);
  return s;
}

// Slope of a heap that grains roll down until they rest: dry 31 degrees,
// damp 42, soaked half of that.
inline double heap_slope(double moisture) { return mix(.6, .9, bond(moisture)) * (1 - .5 * ramp(.84, .985, moisture)); }

// Share of the pores that stay filled at a height over the ground water.
inline double retained(double above) { return .0286 + .9714 * std::pow(1 + std::pow(std::max(3.5 * above, 1e-6), 4.5), -.42); }
// Moisture at a surface that has lain open: damp up to half a metre over the
// ground water, dry from 0.9 m.
inline double surface_moisture(double above) { return std::min(retained(above), mix(.9, .7, ramp(.015, .1, above))) * (1 - ramp(.45, .9, above)); }
// Moisture of sand that a cut `dug` metres deep lays bare under the dry skin.
inline double bared_moisture(double above, double above_before, double dug) {
  const double skin = .01 + .07 * ramp(.3, 1.2, above_before);
  return std::max(std::min(retained(above), .8), ramp(0, -.05, above)) * ramp(skin, skin + .03, dug);
}

// Sand carried along the bed, m2/s, by a current of `speed` m/s in water
// `depth` metres deep: none below the threshold of motion, then with the 3/2
// power of the excess, and never more than the sheet can hold.
inline double bedload(double speed, double depth) {
  if (speed < .05 || depth < .0006) return 0;
  const double shields = .00433 / std::cbrt(std::max(depth, .003)) * speed * speed / .00486, excess = std::max(shields - .06, 0.0);
  const double rate = 1.67e-4 * excess * std::sqrt(excess), limit = .1 * std::min(depth, .12) * speed;
  return rate * limit / (rate + limit + 1e-12) * ramp(.0006, .004, depth);
}

// Aeolian saltation transport, m2/s, by wind of `speed` m/s over dry/damp sand
// (Bagnold cubic excess law). Standing water suppresses wind transport; capillary
// moisture raises the fluid threshold velocity.
inline double windload(double speed, double moisture, double depth) {
  if (depth > .002) return 0;
  const double thresh = 4.5 + 9.0 * bond(moisture);
  if (speed <= thresh) return 0;
  const double ex = speed - thresh;
  return std::min(2.5e-5 * ex * ex * ex, .02) * (1 - ramp(.0005, .002, depth));
}

// Water through the surface, m/s: above 0 it wells up, below 0 it soaks in.
inline double exchange(double table, double ground, double depth, double moisture) {
  const double head = table - (ground + depth);
  if (head > 0) return std::min(.05 * head * ramp(0, .02, head), .012);
  return -mix(.0026, .0011, ramp(.1, .8, moisture)) * ramp(0, .09, ground - table) * mix(.4, 1, ramp(.03, .01, depth));
}

}  // namespace tessera::sand
