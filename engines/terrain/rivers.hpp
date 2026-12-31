// Rivers that wander: bends that grow and travel downstream, loops that are
// cut off and silt up, and the bed, banks and flood plain they leave.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "tessera/kernel.hpp"

namespace tessera::terrain {

struct Course {
  std::vector<Vec2> line;  // evenly spaced, downstream
  double width = 0;
};
struct Loop {
  std::vector<Vec2> line;
  double age = 0;  // 0 cut off just now .. 1 at the start
};

struct Wander {
  double width = 6;
  int steps = 400;          // of growing bends
  double sinuosity = 1.8;   // stops once the river is this many times its valley's length
  uint32_t seed = 1;
};
std::vector<Vec2> smoothed(std::vector<Vec2> line, int passes);  // corners cut, ends kept
std::vector<Vec2> spaced(const std::vector<Vec2>& line, double step);
double length_of(const std::vector<Vec2>& line);
// `freedom`: 0..1, how far the ground at a place lets the river move aside.
Course wander(const std::vector<Vec2>& valley, const Wander& w, const std::function<double(double, double)>& freedom, std::vector<Loop>& loops);

// Heights of the water along a river: never rising downstream, not below
// `mouth`, with still reaches eased into the rapids that follow them.
std::vector<double> water_levels(const std::vector<double>& ground, double mouth);

struct Bed {
  std::vector<Vec2> line;
  std::vector<double> level;   // of the water, for each point
  std::vector<double> wide;    // metres, for each point
  double depth = 1, flood = 0; // metres of flood plain beyond each bank
};
// Cuts the beds: deep under the outer bank of a bend, shelving on the inner
// one. Cells marked in `kept`, the beds of other rivers, are only lowered.
// Returns the cells changed.
int cut_channels(std::vector<float>& h, int n, const std::vector<Bed>& channels, const std::vector<uint8_t>& kept);

}  // namespace tessera::terrain
