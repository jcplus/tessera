// Where clouds stand over the land, and where showers fall from them.
#include "tessera/kernel/cloud_field.hpp"

#include <algorithm>
#include <cmath>

#include "tessera/kernel/math.hpp"

namespace tessera {
namespace {

uint32_t mixed(uint32_t a, uint32_t b, uint32_t c, uint32_t seed) {
  uint32_t h = a * 374761393u + b * 668265263u + c * 2147483647u + seed * 2246822519u;
  h = (h ^ (h >> 13)) * 1274126177u, h = (h ^ (h >> 16)) * 2654435761u;
  return h ^ (h >> 15);
}
double unit(uint32_t a, uint32_t b, uint32_t c, uint32_t seed) { return mixed(a, b, c, seed) / 4294967296.0; }

// Smooth noise over the tile, 0..1 about .5.
double swell(double x, double z, int cells_x, int cells_z, uint32_t seed) {
  const double i = std::floor(x), j = std::floor(z), u = eased(x - i), v = eased(z - j);
  auto g = [&](int a, int b) { return unit(uint32_t(((int(i) + a) % cells_x + cells_x) % cells_x), uint32_t(((int(j) + b) % cells_z + cells_z) % cells_z), 7, seed); };
  return (g(0, 0) * (1 - u) + g(1, 0) * u) * (1 - v) + (g(0, 1) * (1 - u) + g(1, 1) * u) * v;
}

const CloudKind kKinds[] = {
    {"stratus", 9000, 5, 5, 0, .5, false, .03, .25, 900},         {"nimbostratus", 16000, 6, 6, 0, .5, false, .02, .25, 1600},
    {"stratocumulus", 12000, 12, 12, .75, .35, false, .035, .6, 600}, {"altocumulus", 14000, 26, 26, .9, .35, false, .02, .5, 700},
    {"cumulus", 12000, 12, 12, .5, .75, true, .04, .7, 520},       {"cumulonimbus", 36000, 9, 9, .4, .7, true, .025, .7, 1600},
    {"cirrus", 40000, 4, 18, 0, .9, false, .0022, .7, 5000},
};

float quantile(std::vector<float> v, double q) {
  auto at = v.begin() + long(q * double(v.size() - 1));
  std::nth_element(v.begin(), at, v.end());
  return *at;
}

}  // namespace

const CloudKind& cloud_kind(const std::string& type) {
  for (const CloudKind& k : kKinds)
    if (type == k.name) return k;
  return kKinds[2];
}

double billow(double x, double y, double z, int cells, uint32_t seed) {
  const int i = int(std::floor(x)), j = int(std::floor(y)), k = int(std::floor(z));
  double best = 1;
  auto around = [cells](int v) { return uint32_t(((v % cells) + cells) % cells); };
  for (int c = -1; c <= 1; ++c)
    for (int b = -1; b <= 1; ++b)
      for (int a = -1; a <= 1; ++a) {
        const uint32_t h = mixed(around(i + a), around(j + b), around(k + c), seed);
        const double dx = i + a + (h & 1023) / 1023.0 - x, dy = j + b + (h >> 10 & 1023) / 1023.0 - y, dz = k + c + (h >> 20 & 1023) / 1023.0 - z;
        best = std::min(best, dx * dx + dy * dy + dz * dz);
      }
  return 1 - std::sqrt(best);
}

double cloud_cover(double cover) { return std::round(clamp(cover, 0, 1) * 50) / 50; }

std::vector<float> cloud_columns(const CloudKind& kind, double cover, uint32_t seed, int n) {
  std::vector<float> field(size_t(n) * n);
  for (int z = 0, at = 0; z < n; ++z)
    for (int x = 0; x < n; ++x, ++at) {
      const double u = (x + .5) / n, v = (z + .5) / n;
      double drift = 0, sum = 0, part = 1;
      for (int o = 0, a = kind.swells_x, b = kind.swells_z; o < 4; ++o, a *= 2, b *= 2, part *= .5)
        drift += part * swell(u * a, v * b, a, b, seed + uint32_t(o) * 31), sum += part;
      drift /= sum;
      // Round cells, pulled out of line by the drift.
      const double w = .6 * (drift - .5), round = kind.cells > 0 ? billow(u * kind.swells_x + w, 3.5, v * kind.swells_z - w, kind.swells_x, seed + 99) : 0;
      const double broad = swell(u * 3, v * 3, 3, 3, seed + 5);
      field[size_t(at)] = float(drift * (1 - kind.cells) + kind.cells * round + .25 * broad);
    }
  // Cut where the wanted share of the sky stays clear.
  const auto ends = std::minmax_element(field.begin(), field.end());
  const double least = *ends.first, most = *ends.second;
  const double cut = cover >= .995 ? least - 1 : quantile(field, 1 - cover), range = std::max(1e-6, (most - least) * kind.rim);
  for (float& v : field) v = float((v - cut) / range);
  return field;
}

void ShowerField::set(const std::string& type, double cover, uint32_t seed) {
  cover = cloud_cover(cover);
  const std::string key = type + " " + std::to_string(cover) + " " + std::to_string(seed);
  if (key == key_) return;
  key_ = key, rate_.clear();
  const CloudKind& kind = cloud_kind(type);
  if (type != "cumulonimbus" || cover < .02) return;
  tile_ = kind.tile;
  constexpr int kCloud = 192, kRain = 512;
  const std::vector<float> over = cloud_columns(kind, cover, seed, kCloud);
  // Shafts some 1500 m apart.
  std::vector<float> shaft(size_t(kRain) * kRain);
  for (int z = 0, k = 0; z < kRain; ++z)
    for (int x = 0; x < kRain; ++x, ++k) {
      const double u = (x + .5) / kRain, v = (z + .5) / kRain;
      shaft[size_t(k)] = float(.65 * swell(u * 24, v * 24, 24, 24, seed + 211) + .35 * swell(u * 56, v * 56, 56, 56, seed + 223));
    }
  const double dry = quantile(shaft, .5), core = quantile(shaft, .93);
  double sum = 0;
  for (int z = 0, k = 0; z < kRain; ++z)
    for (int x = 0; x < kRain; ++x, ++k) {
      const float o = over[size_t(z * kCloud / kRain) * kCloud + size_t(x * kCloud / kRain)];
      sum += shaft[size_t(k)] = float(eased((shaft[size_t(k)] - dry) / (core - dry)) * eased(o / .25));
    }
  // Little cloud cannot hold all the rain.
  const float scale = float(std::min(8.0, double(shaft.size()) / std::max(1e-9, sum)));
  for (float& v : shaft) v *= scale;
  rate_ = std::move(shaft);
}

bool ShowerField::follow(const Json& weather) {
  const Json &rain = weather.get("showers"), &sheet = weather.get("clouds"), &gone = sheet.get("offset"), &lean = rain.get("lean");
  if (!rain.is_object() || gone.size() != 2 || lean.size() != 2) return false;
  set(sheet.text("type", ""), sheet.num("cover", 0), uint32_t(sheet.num("seed", 0)));
  sail_x = gone[0].number(), sail_z = gone[1].number(), lean_x = lean[0].number(), lean_z = lean[1].number();
  base = sheet.num("base", 1000);
  return moving();
}

double ShowerField::at(double x, double y, double z) const {
  if (rate_.empty()) return 1;
  const int n = 512;
  const double fallen = std::max(0.0, base - y);
  const double u = (x - lean_x * fallen - sail_x) / tile_ * n - .5, v = (z - lean_z * fallen - sail_z) / tile_ * n - .5;
  const double i = std::floor(u), j = std::floor(v), a = u - i, b = v - j;
  auto wrap = [](double k) { return size_t(int64_t(k) & (n - 1)); };
  const size_t x0 = wrap(i), x1 = wrap(i + 1), z0 = wrap(j) * n, z1 = wrap(j + 1) * n;
  return (rate_[z0 + x0] * (1 - a) + rate_[z0 + x1] * a) * (1 - b) + (rate_[z1 + x0] * (1 - a) + rate_[z1 + x1] * a) * b;
}

}  // namespace tessera
