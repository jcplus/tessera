// Internal: the parts a plant is grown from and how they become one mesh.
#pragma once

#include <string>
#include <vector>

#include "skeleton.hpp"
#include "tessera/kernel/math.hpp"
#include "tessera/kernel/shape.hpp"
#include "tessera/plant/plant.hpp"

namespace tessera::plant {

constexpr double kTau = 6.283185307179586;
constexpr double kGolden = 2.399963229728653;  // the angle between successive leaves

// A tapering skin swept along a curve: trunks, limbs, twigs, cactus stems.
struct Limb {
  std::vector<V3> p;
  std::vector<double> r;
  std::string region = "bark";
  double flare = 0;                // root flare at the first point, share of the radius
  double ribs = 0, rib_depth = 0;  // lengthwise ribs (cacti)
  double marks = 0;                // dark cross marks on the bark, 0..1
  bool round_tip = false;
};
// One folded leaf, leaf spray or leaflet.
struct Blade {
  V3 base, axis, face;  // where it starts, where it points, what it faces
  double length = .1, width = .05, fold = .2;
  V3 cluster;           // the leaves around this point are lit as one mass
  std::string region = "leaves";
  double tone = 1;
  double hold = 0;      // height it hangs from
};
// A thin flat strip along a curve (blades of grass, stalks, petals). `fold`
// lifts the edges against the midrib (0 flat).
struct Ribbon {
  std::vector<V3> spine;
  std::vector<double> width;  // full width at each spine point
  V3 up{0, 1, 0};             // the strip faces roughly this way
  double fold = 0;
  std::string region = "leaves";
};

// A bough that can carry snow: its limb, and the sprays that grow from it.
struct Bough {
  size_t limb = 0, first = 0, last = 0;  // blades first .. last - 1
};

struct Growth {
  std::vector<Bough> boughs;
  std::vector<Limb> limbs;
  std::vector<Blade> blades;
  std::vector<Ribbon> ribbons;
  V3 crown;         // centre of the foliage
  double soft = 0;  // 0 each leaf is lit by itself, 1 the crown is lit as one body
  double flowers = 0, berries = 0;  // share of leaves replaced by blossom or fruit
  // Wind: how far the plant bends (0 rigid), and the height below which
  // ribbons still move with the crown they hang from.
  double flex = 1, sway_floor = 0;
};

// Joints and looping sway for a plant of that flex; `at_height`: see below.
void rig(Mesh& m, double flex, const std::vector<float>& at_height, double tall);
Growth grow(const Design& d, uint32_t variant);

Mesh assemble(const Design& d, const Growth& g, uint32_t seed, const std::string& name, Form form);

// A crown of leaves on a skeleton that grew into an envelope.
struct Foliage {
  double size = .3, aspect = .55;  // leaf length in metres, width against it
  int count = 2000;
  int reach = 3;                   // leaves sit within this many steps of a tip
  double lift = .35;               // pointing up (> 0) or hanging (< 0)
  double scatter = .55;            // how far directions vary
  double strands = 0;              // 0..1: hanging strands from the twigs
  int strand_leaves = 5000;        // at most this many leaves on them
  double strand_length = 1, low = 0;  // longest strand, and the height they stop at
};
void dress(Growth& g, Skeleton& s, const Foliage& f, double H, Rng& r);
// Skins a thickened skeleton; parts thinner than `least` are left out.
void clothe(Growth& g, const Skeleton& s, double H, double least, double flare, double marks);

// Small helpers for growth code.
inline V3 lerp(V3 a, V3 b, double t) { return a + (b - a) * t; }
inline V3 polar(double azimuth, double elevation) {
  return {std::cos(elevation) * std::sin(azimuth), std::sin(elevation), std::cos(elevation) * std::cos(azimuth)};
}

Growth broadleaf(const Design& d, Rng& r);
Growth conifer(const Design& d, Rng& r);
Growth palm(const Design& d, Rng& r);
Growth shrub(const Design& d, Rng& r);
Growth herb(const Design& d, Rng& r);
Growth succulent(const Design& d, Rng& r);

extern const Archetype kBroadleaf, kConifer, kPalm, kShrub, kHerb, kSucculent;

}  // namespace tessera::plant
