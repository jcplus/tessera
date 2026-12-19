// Road beds: a level strip cut into and filled onto sloping ground.
#pragma once

#include <cstdint>
#include <vector>

#include "tessera/kernel/grid.hpp"

namespace tessera {

// Points every `step` metres along the line, ends included.
std::vector<Vec2> resample(const std::vector<Vec2>& p, double step);

struct RoadBed {
  std::vector<Vec2> path;
  double half = 3;         // half the width that must be level
  double grade = .1;       // steepest rise along the road
  double crossfall = .03;  // steepest tilt across it
  double depth = 5;        // deepest cut or highest fill at the middle; steeper than `grade` beyond
};

struct RoadBedReport {
  double cut = 0, fill = 0;  // cubic metres moved
  double grade = 0;          // steepest rise built
  double side = 0;           // steepest ground crossed, measured across the road
  double benched = 0;        // metres cut wholly into the hillside
};

// Shapes the ground under the beds, the more important road first. Along a
// road the height follows the land as closely as the grade allows; across it
// the land's own tilt is kept up to the crossfall and levelled beyond. Gentle
// hillsides are half cut, half filled; steep ones are cut only, as fill would
// not hold. Cells in `fixed` keep their height, and roads that reach them
// meet that height. `water`, if given, is the depth of water on the ground.
RoadBedReport build_road_beds(int n, std::vector<float>& h, const std::vector<RoadBed>& beds, std::vector<uint8_t> fixed,
                              const std::vector<float>* water = nullptr);

}  // namespace tessera
