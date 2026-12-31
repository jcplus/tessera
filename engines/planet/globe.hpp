// The land of a whole planet: a height, a climate and a colour for any point
// of the globe, found on its own, so that every map laid anywhere on it has
// the same land; and the ground beyond the map as one closed surface.
#pragma once

#include <cstdint>
#include <vector>

#include "tessera/kernel.hpp"

namespace tessera::planet {

struct GlobeForm {
  double radius = 6371000;  // metres, of the sea
  double relief = 8000;     // metres, of the highest land over the sea
  double sea = .6;          // share of the globe under water
  double gullies = .7;      // 0..1, how deep water has cut the slopes
  uint32_t seed = 1;
  bool operator==(const GlobeForm& o) const {
    return radius == o.radius && relief == o.relief && sea == o.sea && gullies == o.gullies && seed == o.seed;
  }
};

struct Land {
  double height = 0;       // metres over the sea; below 0 its bed
  double temperature = 0;  // yearly mean, deg C
  double moisture = 0;     // 0..1
};

class Globe {
 public:
  explicit Globe(const GlobeForm& form);
  // `cell` is the distance between the points looked at: shapes that they
  // could not show are left out.
  Land at(V3 way, double cell) const;
  static void colour(const Land& land, double steep, double relief, double out[3]);
  const GlobeForm& form() const { return form_; }

 private:
  GlobeForm form_;
  V3 shift_;
  double shore_ = 0, tall_ = 1, deep_ = 1;
  struct Base {
    double v;
    V3 slope;
  };
  Base base(V3 way) const;
};

// What the border of the map looks like, once round it from (0, 0) along x.
struct Rim {
  int n = 0;
  std::vector<float> height, colour;  // of 4 (n - 1) points; three values each for the colour
};

// The planet from the border of the map to the far side: rings that grow with
// the distance, so that cells look alike from the map. `detail` is how many
// cells go round. `datum` is the height of map height 0 over the sea.
Mesh surroundings(const Globe& globe, const Seat& seat, const Rim& rim, double datum, int detail);

}  // namespace tessera::planet
