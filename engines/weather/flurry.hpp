// Snow in the air: flakes that swing and turn as they fall, and what a strong
// wind sweeps along the ground in ribbons.
#pragma once

#include <functional>

#include "tessera/kernel.hpp"

namespace tessera::weather {

struct Flurry {
  double clock = 0;        // simulated seconds
  double hard = 0;         // 0..1, how hard it snows
  double speed = 0;        // m/s at 10 m
  double way_x = 1, way_z = 0;
  double gone_x = 0, gone_z = 0;  // metres the air has moved
  double loose = 0;        // 0..1, how much of the snow on the ground can fly
  uint32_t seed = 1;
};

// How much snow blows past a place, 0..1: long lanes that wander to the sides.
double ribbon(const Flurry& f, double x, double z);
// Share of loose snow that such a wind lifts, 0..1.
double lifts(double speed);

// `top` is the height of whatever a flake lands on; `share` the strength of the
// snowfall at a point over the mean.
void flakes(const Context& ctx, const Flurry& f, const std::function<double(double, double)>& top, const std::function<double(double, double, double)>& share, Scene& scene);
// Grains that hop along close to the snow, and the finer dust among them.
void spindrift(const Context& ctx, const Flurry& f, Scene& scene);

}  // namespace tessera::weather
