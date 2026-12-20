// Gusts: fronts of stronger wind that cross the land at the speed of the wind,
// and how something springy bends under them and swings back.
#pragma once

#include "tessera/kernel/json.hpp"

namespace tessera {

class Gusts {
 public:
  static constexpr double kApart = 60;  // metres from front to front
  // From weather.state; without one the air is even.
  explicit Gusts(const Json& weather);
  // Wind at a point over the mean wind there. Its mean over time is 1.
  double wind(double x, double z) const;
  // Load on something with a natural period of `period` seconds over the load
  // of the mean wind: it gives way late, goes past and swings back. `late`
  // delays it by a share of the time between fronts. The mean over time is 1.
  double bend(double x, double z, double period, double late = 0) const;

 private:
  double phase(double x, double z) const;
  double strength(double x, double z) const;
  double speed_ = 0, along_x_ = 1, along_z_ = 0, gone_ = 0;
};

}  // namespace tessera
