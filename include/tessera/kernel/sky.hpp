// The shared game clock and the sky over a place on a planet.
#pragma once

#include "tessera/kernel/json.hpp"

namespace tessera {

// ---------------------------------------------------------------- clock
// One game clock for every engine. The host advances it by simulated time
// times scale; engines only read it, or set it through their ops.
struct Clock {
  double t = 0;                  // game seconds advanced since creation
  double d0 = 119 + 9.0 / 24;    // continuous day count at t = 0 (day 120, 09:00)
  double scale = 60;             // game seconds per simulated second
  double day_seconds = 86400, year_days = 365;
  double days() const { return d0 + t / day_seconds; }  // continuous days since day 1, 00:00
  double hour() const;                                   // 0..24 local hours, 24 per day
  double day_of_year() const;                            // 1..year_days, whole days
  void set(double hour, double day) { d0 = (day - 1) + hour / 24 - t / day_seconds; }
  void advance(double dt) { t += dt * scale; }
  Json json() const;
  void read(const Json& j);
};

// Sun and moon seen from a place on a planet, in map axes: +x east, +y up,
// +z south when heading is 0 (heading turns the map clockwise from north).
struct SkyState {
  double sun[3] = {0, 1, 0}, moon[3] = {0, 1, 0};
  // The stars turn as one: the pole they turn about and the point on their
  // equator where the sun stands in spring.
  double pole[3] = {0, 1, 0}, spring[3] = {1, 0, 0};
  double sun_altitude = 0, moon_altitude = 0;  // degrees
  double declination = 0;                      // degrees
  double daylight_hours = 12;
  double moon_phase = 0;   // 0 new, 0.5 full
  double moon_light = 0;   // lit fraction 0..1
  double tide = 0;         // metres above mean sea level
};
struct Orbit {
  double tilt = 23.44;      // degrees
  bool moon = true;
  double moon_days = 29.53; // synodic month in planet days
  double tide = .6;         // tidal amplitude at spring tide, metres
};
SkyState sky_at(const Clock& clock, double latitude, double heading, const Orbit& orbit);

}  // namespace tessera
