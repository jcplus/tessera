// Moss and lichens: a thin cover that settles on rock, walls and roofs. It
// becomes part of the surface it grows on, which is cut finer and raised
// there, so that no second skin lies over the first.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>

#include "tessera/kernel/context.hpp"
#include "tessera/kernel/scene.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera::plant {

inline const char* const kMosses[] = {"mix", "cushion_moss", "feather_moss", "star_moss", "silver_lichen", "golden_lichen", "reindeer_lichen"};

// What flora.moss holds of a square metre.
struct MossCell {
  float cover, kind, damp, shade, away_x, away_z;  // away: the side the midday sun does not reach
};
constexpr int kMossComps = 6;

// Share of what can grow that a place carries for good, by damp and shade.
double moss_room(double damp, double shade);

// What a surface offers. `room`: for each of its vertices, 0 where nothing can
// hold .. 1. `place`: how a place lies; asked from several threads at once.
// `most` is the share of its full height the cover may stand up.
struct MossPlace {
  double crease = 0, open = 1;  // how deep in a crack or corner, 0..1; share of the cover that comes this far
};
struct MossSites {
  std::function<double(size_t vertex, V3 at, V3 normal)> room;
  std::function<MossPlace(V3 at, V3 out)> place;
  double most = 1;
};

// Whether any moss may stand about a place.
bool mossy(const Channel* moss, double x, double z, double reach);

// Surfaces with moss on them, kept until they, the moss or the eye change.
class Moss {
 public:
  // `host` stands in the world as it is. Near the eye, if there is one, the
  // cover is finer, and single shoots stand on it within a few metres.
  // Adds the host with its cover to the scene, and the shoots by themselves.
  void add(Scene& scene, const Mesh& host, const Channel& moss, uint32_t seed, const MossSites& sites);
  // Forgets surfaces that were not asked for since the last call.
  void sweep();

 private:
  struct Kept {
    uint64_t mark = 0;
    bool used = false;
    Mesh mesh, shoots;
  };
  std::map<std::string, Kept> kept_;
};

}  // namespace tessera::plant
