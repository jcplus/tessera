// Daily weather drawn from the monthly means, and its course through the day.
#include <algorithm>
#include <cmath>

#include "weather.hpp"

namespace tessera::weather {
namespace {

constexpr int kMemory = 40;     // days before which the weather is forgotten
constexpr double kKeep = .8;    // of a day's stray from the mean that lasts to the next
constexpr double kShape = .8;   // gamma shape of the water of a wet day: many small, few large

uint32_t mixed(uint32_t seed, long day, uint32_t what) {
  uint32_t h = seed * 0x9e3779b9u ^ uint32_t(day) * 0x85ebca6bu ^ what * 0xc2b2ae35u;
  h ^= h >> 16, h *= 0x7feb352du, h ^= h >> 15, h *= 0x846ca68bu, h ^= h >> 16;
  return h;
}
double chance(uint32_t seed, long day, uint32_t what) { return (mixed(seed, day, what) + .5) / 4294967296.0; }
double normal(uint32_t seed, long day, uint32_t what) {
  return std::sqrt(-2 * std::log(chance(seed, day, what))) * std::cos(2 * M_PI * chance(seed, day, what + 1000));
}
// Gamma with mean 1.
double gamma(uint32_t seed, long day, uint32_t what) {
  const double d = kShape + 1 - 1 / 3.0, c = 1 / std::sqrt(9 * d);
  for (uint32_t i = 0;; ++i) {
    double x = normal(seed, day, what + 10 * i), v = std::pow(1 + c * x, 3), u = chance(seed, day, what + 10 * i + 1);
    if (1 + c * x > 0 && std::log(u) < .5 * x * x + d - d * v + d * std::log(v))
      return d * v * std::pow(chance(seed, day, what + 5), 1 / kShape) / kShape;
  }
}
double wrap(double v, double m) { return v - std::floor(v / m) * m; }

// Share of an event's water that has fallen at u = 0..1, and the rate there.
// A shower bursts early; steady rain swells and fades.
double poured(Rain kind, double u) {
  u = clamp(u, 0, 1);
  return kind == Rain::shower ? 1 - std::pow(1 - u, 3) * (1 + 3 * u) : u - std::sin(2 * M_PI * u) / (2 * M_PI);
}
double pouring(Rain kind, double u) {
  if (u < 0 || u > 1) return 0;
  return kind == Rain::shower ? 12 * u * (1 - u) * (1 - u) : 1 - std::cos(2 * M_PI * u);
}

}  // namespace

void Days::place(uint32_t seed, const Place& p, double year_days) {
  if (ready_ && seed == seed_ && year_days == year_ && p.latitude == place_.latitude && p.elevation == place_.elevation && p.heading == place_.heading &&
      p.band == place_.band)
    return;
  seed_ = seed, place_ = p, year_ = year_days, climate_ = climate_at(p), ready_ = true;
  // Values at mid-month whose straight joins have the month's own mean.
  for (int m = 0; m < 12; ++m) {
    auto peak = [m](const double v[12]) { return v[m] + (2 * v[m] - v[(m + 11) % 12] - v[(m + 1) % 12]) / 8; };
    low_[m] = peak(climate_.low), high_[m] = peak(climate_.high);
  }
  kept_.clear();
}

const Day& Days::at(long day) {
  for (const auto& [k, d] : kept_)
    if (k == day) return d;
  if (kept_.size() > 8) kept_.erase(kept_.begin());
  kept_.emplace_back(day, make(day));
  return kept_.back().second;
}

Day Days::make(long day) const {
  const bool south = place_.latitude < 0;
  const Climate& c = climate_;
  auto month = [&](long d) { return month_of(1 + wrap(double(d), year_), year_, south); };
  // Wet and dry spells, and how far the days stray from the mean: both carry
  // over from day to day.
  bool wet = false;
  double warm = 0, windy = 0, veer = 0, share = 0;
  for (long d = day - kMemory; d <= day; ++d) {
    int m = month(d);
    share = clamp(c.days[m] / days_in(m), 0, .97);
    double begin = share * c.start, stay = 1 - c.start * (1 - share);
    wet = chance(seed_, d, 1) < (wet ? stay : begin);
    const double fresh = std::sqrt(1 - kKeep * kKeep);
    warm = warm * kKeep + normal(seed_, d, 2) * fresh;
    windy = windy * .5 + normal(seed_, d, 3) * std::sqrt(.75);
    veer = veer * .5 + normal(seed_, d, 4) * std::sqrt(.75);
  }
  const int m = month(day);
  Day o;
  o.wet = wet;
  // Temperatures run from mid-month to mid-month.
  const double year = wrap(double(day) + .5, year_) / year_ * 12 - .5;
  int m0 = int(std::floor(year)), m1 = m0 + 1;
  const double f = year - m0;
  m0 = (m0 + 12 + (south ? 6 : 0)) % 12, m1 = (m1 + 12 + (south ? 6 : 0)) % 12;
  const double low = low_[m0] + (low_[m1] - low_[m0]) * f, high = high_[m0] + (high_[m1] - high_[m0]) * f;
  const double winter = .5 + .5 * std::cos(2 * M_PI * (year - .5) / 12) * (south ? -1 : 1);
  const double mean = (low + high) / 2 + warm * (c.swing_summer + (c.swing_winter - c.swing_summer) * winter) - .0065 * place_.elevation;
  // Nights are milder and days cooler under rain clouds; the mean holds.
  const double range = (high - low) / (1 - .25 * share) * (wet ? .75 : 1);
  o.low = mean - range / 2, o.high = mean + range / 2;
  o.cloud = clamp(c.cloud[m] / 100 + .25 * (wet ? 1 - share : -share) + (wet ? .1 : .22) * normal(seed_, day, 5), 0, 1);
  o.humidity = clamp(c.humidity[m] / 100 + .07 * (wet ? 1 - share : -share) + .05 * normal(seed_, day, 6), .05, 1);
  o.wind = std::min(40.0, c.wind[m] * (wet ? 1.15 : 1) / (1 + .15 * share) * std::exp(.45 * windy - .1));
  double from = c.from[m];
  if (south) from = 180 - from;
  const double blow = (from + 180) * M_PI / 180 + .7 * veer, turn = place_.heading * M_PI / 180;
  const double east = std::sin(blow), north = std::cos(blow);
  o.wind_x = o.wind * (east * std::cos(turn) - north * std::sin(turn)), o.wind_z = o.wind * (-east * std::sin(turn) - north * std::cos(turn));
  o.toward = std::atan2(o.wind_z, o.wind_x);
  if (wet) {
    o.amount = c.rain[m] / std::max(.1, c.days[m]) * gamma(seed_, day, 20);
    const double u = chance(seed_, day, 7), v = chance(seed_, day, 8);
    if (chance(seed_, day, 9) < clamp((mean - 10) / 14, 0, .9)) {  // warm ground: showers, mostly after noon
      o.kind = Rain::shower;
      o.length = clamp(.7 + .08 * o.amount + 1.2 * u, .7, 5);
      o.start = clamp(15.5 + 2.6 * normal(seed_, day, 10), 0, 24 - o.length);
    } else {
      o.kind = o.amount < 1 ? Rain::drizzle : Rain::steady;
      o.length = o.kind == Rain::drizzle ? 1.5 + 5 * u : clamp((3 + .7 * o.amount) * (.7 + .8 * u), 3, 22);
      o.start = v * (24 - o.length);
    }
  } else if (o.wind < 4.5 && chance(seed_, day, 11) < .14 * clamp((o.humidity - .6) / .3, 0, 1)) {
    o.fog = .4 + .6 * chance(seed_, day, 12);
  }
  return o;
}

Moment moment(Days& days, double when) {
  const long day = long(std::floor(when));
  const double hour = (when - double(day)) * 24;
  // Daily values belong to noon and run on to the next noon.
  const Day a = days.at(hour < 12 ? day - 1 : day), b = days.at(hour < 12 ? day : day + 1), today = days.at(day);
  const double t = hour < 12 ? (hour + 12) / 24 : (hour - 12) / 24;
  auto run = [&](double Day::*v) { return a.*v + (b.*v - a.*v) * t; };
  Moment o;
  const double low = run(&Day::low), high = run(&Day::high);
  o.temperature = (low + high) / 2 + (high - low) / 2 * std::cos(2 * M_PI * (hour - 15) / 24);
  o.cloud = run(&Day::cloud), o.humidity = clamp(run(&Day::humidity) - .08 * std::cos(2 * M_PI * (hour - 15) / 24), 0, 1);
  double x = run(&Day::wind_x), z = run(&Day::wind_z), speed = run(&Day::wind);
  o.toward = std::atan2(z, x);
  // Calmer by night, stronger after noon, with gusts of a few minutes.
  const double beat = when * 24 * 12;
  auto puff = [&](double k) { return chance(0x77, long(k), 13) * 2 - 1; };
  const double at = beat - std::floor(beat), gust = puff(std::floor(beat)) + (puff(std::floor(beat) + 1) - puff(std::floor(beat))) * eased(at);
  o.wind = speed * (1 + .2 * std::cos(2 * M_PI * (hour - 14) / 24) + .15 * gust);
  if (today.wet) {
    const double u = (hour - today.start) / today.length;
    o.mm_per_hour = today.amount / today.length * pouring(today.kind, u);
    if (o.mm_per_hour > 0) {
      o.kind = today.kind;
      if (o.kind == Rain::shower) o.wind += std::min(8.0, o.mm_per_hour * .25), o.temperature -= std::min(5.0, o.mm_per_hour * .25);
    }
    // Clouds gather before and clear after.
    const double near = std::max({0.0, -u * today.length, (u - 1) * today.length}), under = eased(1 - near / 2.5);
    o.cloud += (std::max(o.cloud, today.kind == Rain::shower ? .85 : .97) - o.cloud) * under;
    o.humidity += (std::max(o.humidity, .93) - o.humidity) * under;
  }
  if (today.fog > 0) {
    const double thick = std::exp(-std::pow((hour - 6) / 2.2, 2));
    o.fog = today.fog * thick, o.humidity += (1 - o.humidity) * thick, o.wind *= 1 - .7 * thick;
  }
  return o;
}

double fallen(Days& days, double from, double to) {
  double mm = 0;
  for (long d = long(std::floor(from)); d <= long(std::floor(to)); ++d) {
    const Day& day = days.at(d);
    if (!day.wet) continue;
    auto until = [&](double when) { return poured(day.kind, ((when - double(d)) * 24 - day.start) / day.length); };
    mm += day.amount * (until(to) - until(from));
  }
  return mm;
}

}  // namespace tessera::weather
