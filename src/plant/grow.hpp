// Internal: the parts a plant is grown from and how they become one mesh.
#pragma once

#include <string>
#include <vector>

#include "tessera/kernel/math.hpp"
#include "tessera/kernel/shape.hpp"
#include "tessera/plant/plant.hpp"

namespace tessera::plant {

constexpr double kTau = 6.283185307179586;

// A segment of a solid part, with the region it colours.
struct Part : Segment {
  std::string region;
};
// A thin flat strip along a curve (blades, fronds, petals). `fold` lifts the
// edges against the midrib (0 flat).
struct Ribbon {
  std::vector<V3> spine;
  std::vector<double> width;  // full width at each spine point
  V3 up{0, 1, 0};             // the strip faces roughly this way
  double fold = 0;
  std::string region = "leaves";
};

struct Growth {
  std::vector<Part> wood, leaves;  // two solids, each with its own detail
  double wood_cell = .1, leaf_cell = .3, wood_blend = .05, leaf_blend = .3;
  std::vector<Ribbon> ribbons;
  double flowers = 0, berries = 0;  // share of leaf faces painted as blossom or fruit
  double rings = 0;                 // bark bands per metre (palms)
  double ribs = 0;                  // vertical ribs around the stem (cacti)
  // Wind: how far the plant bends (0 rigid), and the height below which
  // foliage still moves with the crown it hangs from.
  double flex = 1, sway_floor = 0;
};

Mesh assemble(const Design& d, const Growth& g, uint32_t seed, const std::string& name);
void rig(Mesh& m, const Growth& g, size_t leafy);

// Small helpers for growth code.
inline V3 lerp(V3 a, V3 b, double t) { return a + (b - a) * t; }
inline V3 polar(double azimuth, double elevation) {
  return {std::cos(elevation) * std::sin(azimuth), std::sin(elevation), std::cos(elevation) * std::cos(azimuth)};
}
Part part(V3 a, V3 b, double ra, double rb, const std::string& region, double lump = 0, double grain = 1);

Growth broadleaf(const Design& d, Rng& r);
Growth conifer(const Design& d, Rng& r);
Growth palm(const Design& d, Rng& r);
Growth shrub(const Design& d, Rng& r);
Growth herb(const Design& d, Rng& r);
Growth succulent(const Design& d, Rng& r);

extern const Archetype kBroadleaf, kConifer, kPalm, kShrub, kHerb, kSucculent;

}  // namespace tessera::plant
