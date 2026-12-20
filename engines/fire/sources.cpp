// Kinds of fire, and the points their heat and smoke come from.
#include <algorithm>
#include <cmath>

#include "fire.hpp"

namespace tessera::fire {

// Smoke of flaming wood is measured; the amounts
// for burning houses and smouldering heaps are chosen by eye, as is that for
// hearths, where the steam that condenses over the chimney is counted in.
const std::vector<Kind> kKinds = {
    {"campfire", 60, .25, 15, .74, true, 3.2, 0, 0},
    {"bonfire", 2500, .9, 15, .74, true, 3.2, 0, 0},
    {"blaze", 8000, 3, 45, .55, true, 3.2, 0, 0},
    {"smoulder", 12, .6, 90, .9, false, 0, .25, 0},
    {"hearth", 9, .2, 320, .9, false, 0, .3, 2},
};
const Kind& kind_of(const std::string& id) {
  for (const Kind& k : kKinds)
    if (id == k.id) return k;
  throw Error("unknown kind of fire '" + id + "'");
}

Points disc(double x, double y, double z, double r, double heaped, int count, uint32_t seed) {
  Rng draw(seed);
  Points out;
  for (int i = 0; i < count; ++i) {
    const double far = r * std::sqrt((i + .5) / count), turn = i * 2.39996323 + draw() * .3;  // even over the disc
    out.push_back({x + far * std::cos(turn), y + heaped * (1 - far / r) * draw(), z + far * std::sin(turn)});
  }
  return out;
}

Points over_surface(const std::vector<std::array<double, 9>>& triangles, int count, uint32_t seed) {
  std::vector<double> area;
  double all = 0;
  for (const auto& t : triangles) {
    const double u[3] = {t[3] - t[0], t[4] - t[1], t[5] - t[2]}, v[3] = {t[6] - t[0], t[7] - t[1], t[8] - t[2]};
    all += .5 * std::sqrt(std::pow(u[1] * v[2] - u[2] * v[1], 2) + std::pow(u[2] * v[0] - u[0] * v[2], 2) + std::pow(u[0] * v[1] - u[1] * v[0], 2));
    area.push_back(all);
  }
  Points out;
  if (!(all > 0)) return out;
  Rng draw(seed);
  for (int i = 0; i < count; ++i) {
    const double pick = all * (i + draw()) / count;
    const auto& t = triangles[std::min(size_t(std::upper_bound(area.begin(), area.end(), pick) - area.begin()), triangles.size() - 1)];
    const double s = std::sqrt(draw()), q = draw(), a = 1 - s, b = s * (1 - q), c = s * q;
    out.push_back({a * t[0] + b * t[3] + c * t[6], a * t[1] + b * t[4] + c * t[7], a * t[2] + b * t[5] + c * t[8]});
  }
  return out;
}

}  // namespace tessera::fire
