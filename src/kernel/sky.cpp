// Game clock and the sky over a place on a planet.
#include <cmath>

#include "tessera/kernel/math.hpp"
#include "tessera/kernel/sky.hpp"

namespace tessera {

static double wrap(double v, double m) {
  v = std::fmod(v, m);
  return v < 0 ? v + m : v;
}
double Clock::hour() const { return 24 * (days() - std::floor(days())); }
double Clock::day_of_year() const { return 1 + wrap(std::floor(days()), year_days); }
Json Clock::json() const {
  Json j = Json::object();
  j["t"] = t, j["d0"] = d0, j["scale"] = scale, j["day_seconds"] = day_seconds, j["year_days"] = year_days;
  j["hour"] = hour(), j["day_of_year"] = day_of_year();
  return j;
}
void Clock::read(const Json& j) {
  if (!j.is_object()) return;
  t = j.num("t", t), d0 = j.num("d0", d0), scale = j.num("scale", scale);
  day_seconds = j.num("day_seconds", day_seconds), year_days = j.num("year_days", year_days);
}

SkyState sky_at(const Clock& clock, double latitude, double heading, const Orbit& orbit) {
  const double rad = M_PI / 180, phi = latitude * rad, h = heading * rad;
  const double D = clock.days(), season = 2 * M_PI * (D - 80) / clock.year_days;
  const double H = 2 * M_PI * (clock.hour() - 12) / 24;
  SkyState s;
  // Direction of a body with declination dec and hour angle ha, in map axes.
  auto aim = [&](double dec, double ha, double out[3]) {
    double e = -std::cos(dec) * std::sin(ha);
    double north = std::cos(phi) * std::sin(dec) - std::sin(phi) * std::cos(dec) * std::cos(ha);
    double up = std::sin(phi) * std::sin(dec) + std::cos(phi) * std::cos(dec) * std::cos(ha);
    out[0] = e * std::cos(h) - north * std::sin(h);
    out[1] = up;
    out[2] = -(e * std::sin(h) + north * std::cos(h));
    return std::asin(clamp(up, -1, 1)) / rad;
  };
  double dec = orbit.tilt * rad * std::sin(season);
  s.declination = dec / rad;
  s.sun_altitude = aim(dec, H, s.sun);
  aim(M_PI / 2, 0, s.pole), aim(0, H + season, s.spring);
  double c = clamp(-std::tan(phi) * std::tan(dec), -1, 1);
  s.daylight_hours = 24 * std::acos(c) / M_PI;
  if (orbit.moon && orbit.moon_days > 0) {
    s.moon_phase = wrap(D / orbit.moon_days + .3, 1);
    double lag = 2 * M_PI * s.moon_phase, hm = H - lag;
    s.moon_altitude = aim(orbit.tilt * rad * std::sin(season + lag), hm, s.moon);
    s.moon_light = .5 * (1 - std::cos(lag));
    // Two tides a lunar day; spring tides at new and full moon.
    s.tide = orbit.tide * (.7 + .3 * std::cos(2 * lag)) * std::cos(2 * hm);
  } else {
    s.tide = orbit.tide * .35 * std::cos(2 * H);
  }
  return s;
}

}  // namespace tessera
