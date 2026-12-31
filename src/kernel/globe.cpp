#include "tessera/kernel/globe.hpp"

#include <algorithm>
#include <cmath>

#include "tessera/kernel/noise.hpp"

namespace tessera {

Seat Seat::at(double latitude, double longitude, double heading, double radius) {
  constexpr double kRad = M_PI / 180;
  const double a = latitude * kRad, b = longitude * kRad, h = heading * kRad, c = std::cos(h), s = std::sin(h);
  const V3 east{-std::sin(b), 0, -std::cos(b)}, north{-std::sin(a) * std::cos(b), std::cos(a), std::sin(a) * std::sin(b)};
  Seat out;
  out.up = {std::cos(a) * std::cos(b), std::sin(a), -std::cos(a) * std::sin(b)};
  out.x = east * c - north * s, out.z = east * -s - north * c, out.radius = radius;
  return out;
}

V3 Seat::under(double dx, double dz) const {
  const double u = dx / radius, v = dz / radius;
  return x * u + z * v + up * std::sqrt(std::max(0., 1 - u * u - v * v));
}

std::optional<Seat> seat_of(const Context& ctx) {
  const auto it = ctx.records.find("planet.state");
  if (it == ctx.records.end() || !it->second.is_object() || it->second.text("mode", "") != "real") return {};
  const Json& p = it->second;
  return Seat::at(p.num("latitude", 0), p.num("longitude", 0), p.num("heading", 0), p.num("radius", 6371000));
}

std::vector<Spot> spots(int n, const std::vector<Area>& area, const std::optional<Seat>& seat) {
  std::vector<Spot> out;
  if (!seat) {
    out.reserve(area.size());
    for (const Area& c : area) out.push_back({uint32_t(c.k + 1), c.k, double(c.x), double(c.z), c.d, 1, 0});
    return out;
  }
  // Belts of latitude a metre wide, each cut into metres all round.
  const double R = seat->radius, mid = (n - 1) / 2.;
  for (const Area& c : area) {
    const V3 way = seat->under(c.x - mid, c.z - mid);
    const int belt = int(std::floor(std::asin(clamp(way.y, -1, 1)) * R));
    double east = std::atan2(-way.z, way.x);
    if (east < 0) east += 2 * M_PI;
    for (int j = belt - 1; j <= belt + 1; ++j) {
      const double lat = (j + .5) / R;
      if (std::fabs(lat) >= M_PI / 2) continue;
      const int64_t round = std::max<int64_t>(1, std::llround(2 * M_PI * std::cos(lat) * R)), own = int64_t(east / (2 * M_PI) * double(round));
      for (int64_t i = own - 1, seen = 0; i <= own + 1 && seen < round; ++i, ++seen) {
        const int64_t at = (i + round) % round;
        const double lon = (double(at) + .5) * 2 * M_PI / double(round);
        const Vec2 p = seat->over({std::cos(lat) * std::cos(lon), std::sin(lat), -std::cos(lat) * std::sin(lon)});
        const double x = p.x + mid, z = p.z + mid;
        if (int(std::floor(x + .5)) != c.x || int(std::floor(z + .5)) != c.z) continue;
        const V3 e{-std::sin(lon), 0, -std::cos(lon)};
        const double ex = dot(e, seat->x), ez = dot(e, seat->z), l = std::max(1e-9, std::hypot(ex, ez));
        out.push_back({stir(uint32_t(at) ^ stir(uint32_t(j) + 0x9e3779b9u)), c.k, x, z, c.d, ex / l, ez / l});
      }
    }
  }
  std::sort(out.begin(), out.end(), [](const Spot& a, const Spot& b) { return a.id != b.id ? a.id < b.id : a.k < b.k; });
  return out;
}

}  // namespace tessera
