#include "tessera/kernel/gust.hpp"

#include <cmath>

#include "tessera/kernel/math.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera {
namespace {
constexpr double kTau = 2 * M_PI, kDamping = .24;
// A front is sin^8 of half the phase; these are its waves after the mean.
constexpr double kMean = 35. / 128, kWaves[4] = {-56. / 128, 28. / 128, -8. / 128, 1. / 128};
}  // namespace

Gusts::Gusts(const Json& weather) {
  if (!weather.is_object()) return;
  const double to = weather.num("wind_dir", 0);
  speed_ = weather.num("wind_speed", 0), along_x_ = std::cos(to), along_z_ = std::sin(to);
  gone_ = weather.get("gusts").num("gone", 0);
}

double Gusts::phase(double x, double z) const {
  const double along = x * along_x_ + z * along_z_, across = z * along_x_ - x * along_z_;
  // Fronts are not straight.
  return kTau * ((gone_ - along) / kApart + .16 * std::sin(across / 23) + .07 * std::sin(across / 9.1 + 2));
}

// Some fronts are stronger than others, and no front is as strong all along.
double Gusts::strength(double x, double z) const {
  const double along = x * along_x_ + z * along_z_, across = z * along_x_ - x * along_z_;
  return eased(speed_ / 5) * (.35 + 1.1 * noise3({(gone_ - along) / (1.7 * kApart), 5, across / 45}));
}

double Gusts::wind(double x, double z) const {
  return 1 + strength(x, z) * (std::pow(.5 - .5 * std::cos(phase(x, z)), 4) - kMean);
}

double Gusts::bend(double x, double z, double period, double late) const {
  const double force = strength(x, z);
  if (force <= 0) return 1;
  const double at = phase(x, z) - kTau * late, ratio = period * speed_ / kApart;
  double sum = 0;
  for (int n = 1; n <= 4; ++n) {  // each wave through a damped spring
    const double r = n * ratio, even = 1 - r * r, loss = 2 * kDamping * r;
    sum += kWaves[n - 1] * (even * std::cos(n * at) + loss * std::sin(n * at)) / (even * even + loss * loss);
  }
  return 1 + 2 * force * sum;  // the load goes with the square of the wind
}

}  // namespace tessera
