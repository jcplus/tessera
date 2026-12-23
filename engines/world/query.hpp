// What is where: rays against everything that stands, floats and lives in the
// world, and the state of the ground, the water and the air at points.
#pragma once

#include <vector>

#include "tessera/kernel.hpp"

namespace tessera {

class Query {
 public:
  enum Kind { kGround, kWater, kBuilding, kStone, kBody, kPerson, kAnimal, kAircraft, kKinds };
  static const char* const kNames[kKinds];

  struct Hit {
    double distance = -1;  // below 0: nothing met
    int kind = -1, id = -1;
    V3 point, normal;
  };
  // `version` changes whenever anything in the world does.
  void bring(const Context& ctx, uint64_t version);
  // `kinds` has a bit for each kind to look for; bodies in `skip` are passed.
  Hit ray(V3 origin, V3 direction, double far, unsigned kinds, const std::vector<int>& skip) const;

  Json raycast(const Json& args) const;
  Json sample(const Context& ctx, const Json& args) const;

  struct Thing {
    Solid solid;
    int kind, id;
  };
  const std::vector<Thing>& things() const { return things_; }

 private:
  uint64_t version_ = ~0ull;
  Sheet ground_;
  WaterSurface water_;
  std::vector<Obstacle> walls_;
  std::vector<Thing> things_;
  Tree tree_;
};

}  // namespace tessera
