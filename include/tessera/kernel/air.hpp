// Sunlight in clear air: what reaches the ground and what the air sends back
// from every part of the sky.
#pragma once

#include <vector>

namespace tessera {

// Share of the sun's red, green and blue light left on its way through the air
// to a point `height` kilometres up. `up` is the sine of the sun's altitude;
// below the horizon of the point nothing arrives.
void sunbeam(double up, double out[3], double height = 0);

// The clear sky over the ground for one altitude of the sun. Radiance is per
// steradian, for sunlight of 1 above the air.
class Sky {
 public:
  explicit Sky(double sun_up, int across = 64, int around = 24, int steps = 40);
  // `up` is the sine of the altitude looked at, `along` the cosine of the angle
  // between that direction and the sun.
  void at(double up, double along, double out[3]) const;
  // What `at` adds up at that altitude, the mean of all sides: light scattered
  // evenly, by gas and by haze, the last two before their lobes (air_lobes).
  void parts(double up, double even[3], double gas[3], double haze[3]) const;

 private:
  int across_, around_;
  double sun_up_;
  std::vector<float> table_;  // scattered evenly, by gas without its lobe, by haze without its lobe
};

// How much more gas and haze send towards the eye from one side than another;
// `along` is the cosine of the angle between the view and the sun.
void air_lobes(double along, double& gas, double& haze);

// The same light summed up and brought to a range that can be shown: the eye
// follows most of the change from noon to night, not all of it.
struct Daylight {
  double beam[3];     // sunlight, about 1 at noon; fades out as the sun sets
  double sky[3];      // light of the open sky on level ground, about .8 at noon
  double horizon[3];  // colour of the sky just over the horizon, 0..1
  double glow;        // a radiance L of Sky shows as 1 - exp(-L * glow)
  double day;         // 1 in daylight, 0 at night
};
Daylight daylight_at(double sun_up);

}  // namespace tessera
