// Single scattering along curved paths through gas, haze and ozone, and the
// light scattered more than once as an even glow.
#include "tessera/kernel/air.hpp"

#include <algorithm>
#include <cmath>

#include "tessera/kernel/math.hpp"

namespace tessera {
namespace {

constexpr double kRadius = 6360, kTop = 100;  // km
constexpr double kGas[3] = {.005802, .013558, .03310}, kOzone[3] = {.000650, .001881, .000085};  // per km at their densest
constexpr double kHaze = .003996, kHazeLoss = .00444, kLobe = .78, kGround = .3;

struct Density {
  double gas, haze, ozone;
};
Density density(double h) { return {std::exp(-h / 8), std::exp(-h / 1.2), std::max(0.0, 1 - std::fabs(h - 25) / 15)}; }

// Height after t km from height h in a direction of sine `up`.
double height_at(double h, double up, double t) {
  const double r = kRadius + h;
  return std::sqrt(r * r + t * (t + 2 * r * up)) - kRadius;
}
double to_top(double h, double up) {
  const double r = kRadius + h, b = r * up, outer = kRadius + kTop;
  return std::sqrt(std::max(0.0, outer * outer - r * r + b * b)) - b;
}
// Sine of the altitude of the ground's horizon.
double rim(double h) {
  const double q = kRadius / (kRadius + h);
  return -std::sqrt(std::max(0.0, 1 - q * q));
}
double lum(const double c[3]) { return .2126 * c[0] + .7152 * c[1] + .0722 * c[2]; }

void pass(double h, double up, double out[3]) {
  // Steps are short about the lowest point of the path, where the air is dense.
  const double far = to_top(h, up), low = std::max(0.0, -up * (kRadius + h));
  double gas = 0, haze = 0, ozone = 0;
  for (int side : {-1, 1}) {
    const double span = side < 0 ? std::min(low, far) : far - low;
    if (span <= 0) continue;
    const int n = 48;
    for (int i = 0; i < n; ++i) {
      const double dt = span * (2 * i + 1) / (n * n), t = low + side * (span * i * i / (n * n) + dt / 2);
      const Density d = density(std::max(0.0, height_at(h, up, t)));
      gas += d.gas * dt, haze += d.haze * dt, ozone += d.ozone * dt;
    }
  }
  for (int k = 0; k < 3; ++k) out[k] = std::exp(-gas * kGas[k] - haze * kHazeLoss - ozone * kOzone[k]);
}

// What is left of the sun by height and altitude, fine near the horizon.
struct Beams {
  static constexpr int kUp = 48, kSun = 128;
  std::vector<float> t = std::vector<float>(kUp * kSun * 3);
  Beams() {
    for (int i = 0; i < kUp; ++i) {
      const double h = kTop * sq(double(i) / (kUp - 1)), least = rim(h);
      for (int j = 0; j < kSun; ++j) {
        double c[3];
        pass(h, least + (1 - least) * sq(double(j) / (kSun - 1)), c);
        std::copy(c, c + 3, &t[size_t(i * kSun + j) * 3]);
      }
    }
  }
  static double sq(double v) { return v * v; }
  void at(double h, double up, double out[3]) const {
    const double least = rim(h);
    out[0] = out[1] = out[2] = 0;
    if (up < least) return;
    const double y = std::sqrt(clamp(h / kTop, 0, 1)) * (kUp - 1), x = std::sqrt(clamp((up - least) / (1 - least), 0, 1)) * (kSun - 1);
    const int i = std::min(kUp - 2, int(y)), j = std::min(kSun - 2, int(x));
    const double v = y - i, u = x - j;
    const float* a = &t[size_t(i * kSun + j) * 3];
    const float* b = a + kSun * 3;
    for (int k = 0; k < 3; ++k) out[k] = (a[k] * (1 - u) + a[3 + k] * u) * (1 - v) + (b[k] * (1 - u) + b[3 + k] * u) * v;
  }
};
const Beams& beams() {
  static const Beams b;
  return b;
}

// Walks a view path from height h; `each` gets the height, the sine of the
// sun's altitude there and, per colour, the light scattered towards the eye per
// unit of arriving light: by gas and by haze.
template <class Each>
void walk(double h, double up, double far, double sun_up, double along, int steps, double through[3], Each each) {
  through[0] = through[1] = through[2] = 1;
  for (int i = 0; i < steps; ++i) {
    const double dt = far * (2 * i + 1) / (steps * steps), t = far * i * i / (steps * steps) + dt / 2;
    const double here = std::max(0.0, height_at(h, up, t));
    const Density d = density(here);
    double gas[3], haze[3];
    for (int k = 0; k < 3; ++k) {
      const double scatter = d.gas * kGas[k], loss = scatter + d.haze * kHazeLoss + d.ozone * kOzone[k];
      const double part = through[k] * -std::expm1(-dt * loss) / loss;
      gas[k] = scatter * part, haze[k] = d.haze * kHaze * part;
      through[k] *= std::exp(-dt * loss);
    }
    each(here, ((kRadius + h) * sun_up + t * along) / (kRadius + here), gas, haze);
  }
}

// Light that has been scattered before, the same from all sides. Each further
// scattering passes on a fixed share, so the orders add up to a series.
struct Glow {
  static constexpr int kUp = 12, kSun = 40;
  std::vector<float> t = std::vector<float>(kUp * kSun * 3);
  Glow() {
    for (int i = 0; i < kUp; ++i)
      for (int j = 0; j < kSun; ++j) {
        const double h = .01 + (kTop - 1) * Beams::sq(double(i) / (kUp - 1)), sun = -.4 + 1.4 * j / (kSun - 1);
        double second[3] = {0, 0, 0}, share[3] = {0, 0, 0};
        const int n = 8;
        for (int a = 0; a < n; ++a)
          for (int b = 0; b < n; ++b) {
            const double up = 1 - 2 * (a + .5) / n, turn = M_PI * (b + .5) / n;
            const double along = up * sun + std::sqrt((1 - up * up) * (1 - sun * sun)) * std::cos(turn);
            const bool down = up < rim(h);
            const double r = kRadius + h, far = down ? -r * up - std::sqrt(std::max(0.0, r * r * up * up - r * r + kRadius * kRadius)) : to_top(h, up);
            double through[3];
            walk(h, up, far, sun, along, 20, through, [&](double here, double sun_here, const double* gas, const double* haze) {
              double beam[3];
              beams().at(here, sun_here, beam);
              for (int k = 0; k < 3; ++k) second[k] += beam[k] * (gas[k] + haze[k]) / (4 * M_PI), share[k] += gas[k] + haze[k];
            });
            if (down) {
              double beam[3];
              const double sun_there = (r * sun + far * along) / kRadius;
              beams().at(0, sun_there, beam);
              for (int k = 0; k < 3; ++k) second[k] += through[k] * beam[k] * std::max(0.0, sun_there) * kGround / M_PI;
            }
          }
        for (int k = 0; k < 3; ++k) t[size_t(i * kSun + j) * 3 + size_t(k)] = float(second[k] / (n * n) / (1 - share[k] / (n * n)));
      }
  }
  void at(double h, double sun, double out[3]) const {
    const double y = std::sqrt(clamp((h - .01) / (kTop - 1), 0, 1)) * (kUp - 1), x = clamp((sun + .4) / 1.4, 0, 1) * (kSun - 1);
    const int i = std::min(kUp - 2, int(y)), j = std::min(kSun - 2, int(x));
    const double v = y - i, u = x - j;
    const float* a = &t[size_t(i * kSun + j) * 3];
    const float* b = a + kSun * 3;
    for (int k = 0; k < 3; ++k) out[k] = (a[k] * (1 - u) + a[3 + k] * u) * (1 - v) + (b[k] * (1 - u) + b[3 + k] * u) * v;
  }
};
const Glow& glow() {
  static const Glow g;
  return g;
}

double off(double up, double along, double sun_up) {  // cosine of the angle round the horizon from the sun
  return clamp((along - up * sun_up) / std::sqrt(std::max(1e-9, (1 - up * up) * (1 - sun_up * sun_up))), -1, 1);
}

}  // namespace

void sunbeam(double up, double out[3], double height) { beams().at(clamp(height, 0, kTop), up, out); }

void air_lobes(double along, double& gas, double& haze) {
  const double g = kLobe * kLobe;
  gas = 3 * (1 + along * along) / (16 * M_PI);
  haze = 2 * gas * (1 - g) / ((2 + g) * std::pow(std::max(1e-6, 1 + g - 2 * kLobe * along), 1.5));
}

Sky::Sky(double sun_up, int across, int around, int steps) : across_(across), around_(around), sun_up_(clamp(sun_up, -1, 1)), table_(size_t(across) * around * 9) {
  for (int x = 0; x < across; ++x) {
    const double up = Beams::sq(double(x) / (across - 1));
    for (int z = 0; z < around; ++z) {
      const double turn = 1 - 2 * Beams::sq(double(z) / (around - 1));
      const double along = up * sun_up_ + std::sqrt((1 - up * up) * (1 - sun_up_ * sun_up_)) * turn;
      double sum[9] = {}, through[3];
      walk(0, up, to_top(0, up), sun_up_, along, steps, through, [&](double here, double sun_here, const double* gas, const double* haze) {
        double beam[3], even[3];
        beams().at(here, sun_here, beam), glow().at(here, sun_here, even);
        for (int k = 0; k < 3; ++k) sum[k] += even[k] * (gas[k] + haze[k]), sum[3 + k] += beam[k] * gas[k], sum[6 + k] += beam[k] * haze[k];
      });
      std::copy(sum, sum + 9, &table_[size_t(x * around + z) * 9]);
    }
  }
}

void Sky::parts(double up, double even[3], double gas[3], double haze[3]) const {
  const double x = std::sqrt(clamp(up, 0, 1)) * (across_ - 1);
  const int i = std::min(across_ - 2, int(x));
  double* to[3] = {even, gas, haze};
  for (int part = 0; part < 3; ++part)
    for (int k = 0; k < 3; ++k) {
      double sum = 0;
      for (int z = 0; z < around_; ++z) {
        const float* a = &table_[size_t(i * around_ + z) * 9 + size_t(part * 3 + k)];
        sum += a[0] + (a[around_ * 9] - a[0]) * (x - i);
      }
      to[part][k] = sum / around_;
    }
}

void Sky::at(double up, double along, double out[3]) const {
  up = clamp(up, 0, 1);
  const double x = std::sqrt(up) * (across_ - 1), z = std::sqrt((1 - off(up, along, sun_up_)) / 2) * (around_ - 1);
  const int i = std::min(across_ - 2, int(x)), j = std::min(around_ - 2, int(z));
  const double u = x - i, v = z - j;
  const float* a = &table_[size_t(i * around_ + j) * 9];
  const float* b = a + around_ * 9;
  double gas, haze;
  air_lobes(along, gas, haze);
  const double lobe[3] = {1, gas, haze};
  for (int k = 0; k < 3; ++k) {
    out[k] = 0;
    for (int part = 0; part < 3; ++part) {
      const int q = part * 3 + k;
      out[k] += lobe[part] * ((a[q] * (1 - v) + a[9 + q] * v) * (1 - u) + (b[q] * (1 - v) + b[9 + q] * v) * u);
    }
  }
}

namespace {

// Light of the whole sky on level ground and of its rim, by the sun's altitude.
struct Course {
  static constexpr int kSun = 97;
  struct At {
    double mean[3] = {0, 0, 0}, rim[3] = {0, 0, 0};
  };
  std::vector<At> at = std::vector<At>(kSun);
  Course() {
    for (int s = 0; s < kSun; ++s) {
      const double sun = sun_of(s);
      const Sky sky(sun, 16, 8, 24);
      const int n = 12;
      for (int b = 0; b < n; ++b) {
        const double turn = std::cos(M_PI * (b + .5) / n);
        auto look = [&](double up, double to[3], double part) {
          double c[3];
          sky.at(up, up * sun + std::sqrt((1 - up * up) * (1 - sun * sun)) * turn, c);
          for (int k = 0; k < 3; ++k) to[k] += c[k] * part;
        };
        for (int a = 0; a < n; ++a) look(std::sqrt((a + .5) / n), at[size_t(s)].mean, 1.0 / (n * n));  // even in light on the ground
        look(.03, at[size_t(s)].rim, 1.0 / n);
      }
    }
  }
  static double sun_of(int s) {  // fine about the horizon
    const double v = double(s) / (kSun - 1) * 1.5 - .5;
    return v * std::fabs(v);
  }
  At look(double sun) const {
    const double x = clamp(((sun < 0 ? -std::sqrt(-sun) : std::sqrt(sun)) + .5) / 1.5, 0, 1) * (kSun - 1);
    const int i = std::min(kSun - 2, int(x));
    const double u = x - i;
    At r;
    for (int k = 0; k < 3; ++k) {
      // Between neighbours the light changes by a factor, not by a step.
      auto mid = [u](double a, double b) { return std::exp(std::log(a + 1e-12) * (1 - u) + std::log(b + 1e-12) * u); };
      r.mean[k] = mid(at[size_t(i)].mean[k], at[size_t(i) + 1].mean[k]), r.rim[k] = mid(at[size_t(i)].rim[k], at[size_t(i) + 1].rim[k]);
    }
    return r;
  }
};

}  // namespace

Daylight daylight_at(double sun_up) {
  static const Course course;
  static const Course::At noon = course.look(1);
  const Course::At now = course.look(clamp(sun_up, -1, 1));
  Daylight d;
  double beam[3];
  sunbeam(std::max(0.0, sun_up), beam);
  const double risen = clamp(sun_up / .02 + .25, 0, 1);  // the disc clears the horizon
  const double exposure = std::pow(lum(noon.mean) / std::max(lum(now.mean), 1e-12), .55);
  const double bright = exposure * lum(now.mean) / lum(noon.mean), tone = std::max(1e-12, lum(now.mean));
  d.day = clamp(bright, 0, 1);
  d.glow = 15 * exposure;
  for (int k = 0; k < 3; ++k) {
    d.beam[k] = 1.12 * beam[k] * risen * exposure;
    d.sky[k] = .78 * bright * (.65 + .35 * now.mean[k] / tone);
    d.horizon[k] = (1 - std::exp(-now.rim[k] * d.glow)) * std::min(1.0, d.day * 25);
  }
  return d;
}

}  // namespace tessera
