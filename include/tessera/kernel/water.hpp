// The surface of the water, one for all: what is drawn is what carries ships
// and what a ray meets.
#pragma once

#include "tessera/kernel/context.hpp"
#include "tessera/kernel/rays.hpp"

namespace tessera {

class WaterSurface {
 public:
  Sheet sheet;
  bool any() const { return !sheet.y.empty(); }
  struct At {
    int sheets = 0;  // 0 where it is dry; more than 1 under a crest that hangs over
    double y = 0;    // of the topmost
  };
  At at(double x, double z) const;
  // The same, but past the border of the map the water goes on at the level it
  // has there, for what floats off the map.
  At past(double x, double z) const;
  // No water stands higher within `reach` along x or z, also past the border.
  double below(double x, double z, double reach) const;
  // Distance to the water from either side, infinite without; what lies below
  // the ground does not count.
  double ray(const Ray& r, double far, V3* normal = nullptr) const;

 private:
  friend WaterSurface water_surface(const Context& ctx, const Bounds* part);
  const Context* ctx_ = nullptr;
  const Channel* ground_ = nullptr;  // looked up once, not for every place
  double ground(double x, double z) const;
};

// terrain.height, hydro.depth and hydro.surface put together, as they stand
// now, over the whole map or the part within some bounds.
WaterSurface water_surface(const Context& ctx, const Bounds* part = nullptr);

}  // namespace tessera
