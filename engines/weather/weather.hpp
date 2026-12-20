// Weather engine, private declarations.
// Files: climate.cpp (monthly means of each climate), days.cpp (daily weather
// drawn from them and its course through the day), ground.cpp (what the land
// and its roofs do to wind, rain and snow), lightning.cpp (strikes, their light and shape),
// weather.cpp (ops, records, presentation).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "tessera/kernel.hpp"

namespace tessera::weather {

// Monthly means, January first, for the northern hemisphere.
struct Climate {
  double low[12], high[12];       // daily lowest and highest temperature, deg C
  double rain[12], days[12];      // mm of water and wet days in the month
  double cloud[12], humidity[12]; // percent
  double wind[12], from[12];      // m/s; degrees from north the wind comes from
  double start;                   // chance that rain starts after a dry day, over the share of wet days
  double swing_winter, swing_summer;  // deg C that single days stray from the mean
};

// Where the map lies.
struct Place {
  double latitude = 45, elevation = 0, heading = 0;
  std::string band;
};
Climate climate_at(const Place& p);
// Month 0..11 of the table for a day of the year; turned half a year round in
// the south.
int month_of(double day_of_year, double year_days, bool south);
double days_in(int month);

enum class Rain { none, drizzle, steady, shower };
struct Day {
  bool wet = false;
  Rain kind = Rain::none;
  double amount = 0;               // mm over the day
  double start = 0, length = 0;    // hours
  double low = 0, high = 0;        // deg C at map height 0
  double cloud = 0, humidity = 0;  // 0..1
  double wind = 0, toward = 0;     // m/s; radians in map axes
  double wind_x = 0, wind_z = 0;
  double fog = 0;                  // thickest fog of the morning, 0..1
};

// The weather of any day follows from the seed, the place and the date alone,
// so a forecast is what will happen and the clock can jump.
class Days {
 public:
  void place(uint32_t seed, const Place& p, double year_days);
  const Day& at(long day);
  const Climate& climate() const { return climate_; }

 private:
  Day make(long day) const;
  uint32_t seed_ = 1;
  Place place_;
  double year_ = 365;
  bool ready_ = false;
  Climate climate_{};
  double low_[12] = {}, high_[12] = {};
  std::vector<std::pair<long, Day>> kept_;
};

struct Moment {
  double temperature = 12, cloud = 0, humidity = .5, fog = 0, wind = 3, toward = 0;
  double mm_per_hour = 0;  // water falling, as rain or snow
  Rain kind = Rain::none;
};
Moment moment(Days& days, double when);           // `when` in days, fractions are hours
double fallen(Days& days, double from, double to);  // mm between two moments

// What the land does: wind speeds up over crests and slopes that face it and
// slackens in hollows; slanting rain favours the slopes that face the wind.
class Ground {
 public:
  // `wind` is for a unit wind towards `toward`; kept until either changes.
  void shape(const Context& ctx, double toward);
  std::vector<float> slope_x, slope_z, hollow;  // hollow: -.5 crest .. .5 valley
  std::vector<float> wind, turn, along;         // speed factor, change of direction, slope met by the wind
  // Share of rain or snow each cell receives; the mean over the map is 1.
  void share(double speed, bool snow, std::vector<float>& out) const;
  // What roofs keep off. Drops come in at `lean` metres along for each metre
  // of fall, so the lee of a wall stays dry as well; `cover` holds the cell of
  // the roof in the way, -1 in the open. Kept until roofs or lean change.
  void shelter(const Context& ctx, double lean_x, double lean_z);
  std::vector<int> cover;
  // Takes `fall` off covered cells; water runs to the edge of the roof and
  // drips, snow stays up.
  void roofs(std::vector<float>& fall, bool drips) const;
  // Fog that gathers where cold air comes to rest: for every cell the height
  // of its upper side and how much of a beam a metre of it takes. `fog` is how
  // thick it is, 0..1. Returns the share of the fog that lies so, 0 on level
  // land or in a wind, where it covers everything alike.
  double mist(const Context& ctx, double fog, double speed, std::vector<float>& out) const;

 private:
  double toward_ = 1e9;
  int n_ = 0;
  std::vector<float> land_;
  std::vector<float> roof_;
  std::vector<int> eaves_;  // for each cell under a roof the nearest in the open
  double lean_x_ = 1e9, lean_z_ = 1e9;
};

// One flash. Times are seconds as they are shown, not of the game clock, which
// may run an hour in a minute.
constexpr double kLeader = .12, kFlash = 1.1;  // seconds before and after the first stroke
struct Strike {
  double time = 0;
  double x = 0, y = 0, z = 0;               // foot on the ground, if it gets there
  double top_x = 0, top = 0, top_z = 0;     // where it starts, in the cloud
  double strength = 1;
  bool ground = true;
  uint32_t seed = 1;
};
// The strikes of a span of time follow from the seed alone.
std::vector<Strike> strikes(uint32_t seed, double per_minute, double middle, double base, double from, double to);

struct Flash {
  bool live = false;
  double leader = 0;   // how far down the channel has grown, 0..1
  double channel = 0;  // light of the channel, 0..1
  double cloud = 0;    // light of the cloud around it, 0..1
};
Flash flash_at(const Strike& s, double age);

struct Bolt {  // a straight piece of the channel
  V3 a, b;
  double ta, tb;  // when the leader gets to its ends, 0..1
  double power;   // 1 on the trunk, less on branches
  int level;      // 0 trunk, 1 branch, 2 twig
};
std::vector<Bolt> bolt(const Strike& s);

}  // namespace tessera::weather
