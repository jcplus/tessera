// Turf: grass as a closed cover, asked for by how it looks from above.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "tessera/kernel.hpp"
#include "trodden.hpp"

namespace tessera {

class Turf {
 public:
  // Lays turf over an area, or takes it away with a cover of 0. Returns what
  // cover came of it and what kept it from the rest.
  Json lay(Context& ctx, const Json& a);
  Json stats(Context& ctx);
  static void clear(Context& ctx, const std::vector<Area>& cells);
  // Burns it off within `reach` metres of a place. Whether there was any.
  static bool burn(Context& ctx, double x, double z, double reach);
  // The blades around scene.eye; without an eye only the ground shows it.
  void present(Context& ctx, Scene& scene);

  Trodden trodden;  // how it lies where someone went
  double reach = 1;  // share of the usual distances to which blades are drawn

 private:
  // Blades of one square metre that go on in its neighbours, in the order in
  // which they come as the cover grows.
  struct Patch {
    Mesh mesh;
    std::vector<uint8_t> part;    // of the metre, for the root of each triangle
    std::vector<uint32_t> until;  // indices up to each level of cover
    double most = 0;              // cover with all of them
  };
  const Patch& patch(int kind, int tall, int variant);
  // All of it, or only what grows on one part of the metre.
  const Mesh& cut(int kind, int tall, int level, int variant, int part = -1);
  // What stands on each cell: see kStands.
  const std::vector<uint8_t>& stands(Context& ctx);

  // What a place looks like, which stays as long as it is as dry.
  struct Look {
    float dry = -1, colour[3], petals[3], drift, lively;
  };
  const Look& look(double x, double z, float dry);

  std::unordered_map<uint64_t, Look> looks_;
  std::map<int, Patch> patches_;
  std::map<int, Mesh> cuts_;
  std::vector<uint8_t> stands_;
  uint64_t stood_ = 0;
};

// Whether a building of settlement.sites covers a place, with `pad` metres about it.
bool occupies(const Json& building, double x, double z, double pad);

}  // namespace tessera
