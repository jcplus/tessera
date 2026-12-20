// Where clouds stand over the land, and where showers fall from them.
//
// A square tile of sky repeats in every direction and sails with the wind.
// Whoever draws the clouds and whoever lets it rain read the same tile.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "tessera/kernel/json.hpp"

namespace tessera {

struct CloudKind {
  const char* name;
  double tile;             // metres before the sky repeats
  int swells_x, swells_z;  // clouds across a tile
  double cells;            // 0 drifts of cloud .. 1 separate round ones
  double rim;              // share of the range of noise over which a cloud rises to full height
  bool heaped;             // flat base and domed top, or a sheet
  double extinction;       // per metre
  double erosion;
  double detail;           // metres to a tile of the rim's lumps
};
const CloudKind& cloud_kind(const std::string& type);

// 1 at scattered points, falling to 0 half way between them; repeats after
// `cells` in each direction.
double billow(double x, double y, double z, int cells, uint32_t seed);
// Smooth noise over a tile, 0..1 about .5, with so many lumps each way.
double swell(double x, double z, int cells_x, int cells_z, uint32_t seed);
// Cover in the steps in which clouds are built.
double cloud_cover(double cover);
// Strength of the cloud over each column of a tile of n x n: above 0 there is
// cloud, at 1 it has its full height.
std::vector<float> cloud_columns(const CloudKind& kind, double cover, uint32_t seed, int n);

// Metres a second at which drops fall; they go along with the wind meanwhile.
constexpr double kDropFall = 8;

// Showers: shafts of rain under the thick parts of heaped clouds. Other clouds
// rain evenly.
class ShowerField {
 public:
  // Kept until the cloud changes.
  void set(const std::string& type, double cover, uint32_t seed);
  // From weather.state; false if no showers are about.
  bool follow(const Json& weather);
  bool moving() const { return !rate_.empty(); }
  double sail_x = 0, sail_z = 0;  // metres the clouds have moved
  double lean_x = 0, lean_z = 0;  // metres along for each metre of fall
  double base = 1000;             // height of the cloud base
  // Rain at a point as a multiple of the mean over the tile.
  double at(double x, double y, double z) const;

 private:
  std::string key_;
  double tile_ = 1;
  std::vector<float> rate_;
};

}  // namespace tessera
