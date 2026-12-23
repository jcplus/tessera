// Where moss and lichens grow: how damp and how shaded each place is, and how
// far the cover has come there. Rock and buildings show it (plant/moss.hpp).
#include "lichen.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>

#include "tessera/plant/moss.hpp"

namespace tessera {
using plant::kMossComps;
using plant::MossCell;

static double humid(const std::string& climate) {
  static const std::pair<const char*, double> kDamp[] = {{"desert", .08}, {"polar", .3}, {"mediterranean", .34}, {"subtropical", .5}, {"subarctic", .5}, {"snowy", .5},
                                                         {"temperate", .56}, {"boreal", .6}, {"tropical", .66}, {"equatorial", .74}};
  for (const auto& [id, damp] : kDamp)
    if (climate == id) return damp;
  return .56;
}

void damp_and_shade(const Context& ctx, const std::vector<Crown>& crowns, Channel& moss) {
  const int n = ctx.n;
  const auto planet = ctx.records.find("planet.state");
  const Json* place = planet != ctx.records.end() && planet->second.is_object() ? &planet->second : nullptr;
  const double base = humid(place ? place->text("climate", "") : ""), north = place ? place->num("latitude", 45) : 45;
  const SkyState sky = sky_at(ctx.clock, north, place ? place->num("heading", 0) : 0, Orbit{});
  const double level = std::hypot(sky.pole[0], sky.pole[2]), much = std::min(1.0, std::fabs(north) / 30) * (north < 0 ? -1 : 1) / std::max(1e-9, level);
  const double ax = level > 1e-6 ? sky.pole[0] * much : 0, az = level > 1e-6 ? sky.pole[2] * much : 0;
  const Channel *h = ctx.find("terrain.height"), *wet = ctx.find("hydro.wetness");
  std::vector<float> dark(size_t(n) * n, 0.f);
  for (const Crown& c : crowns) {
    const double r = c.r * 1.25;
    for (int z = std::max(0, int(c.z - r)); z <= std::min(n - 1, int(c.z + r) + 1); ++z)
      for (int x = std::max(0, int(c.x - r)); x <= std::min(n - 1, int(c.x + r) + 1); ++x) {
        const double q = std::hypot(x - c.x, z - c.z) / r;
        float& d = dark[size_t(z) * n + x];
        if (q < 1) d += (1 - d) * float(.8 * (1 - q * q));
      }
  }
  for (int z = 0, k = 0; z < n; ++z)
    for (int x = 0; x < n; ++x, ++k) {
      float* m = moss.cell(k);
      if (m[0] <= 0) continue;
      double toward = 0;
      if (h) {
        const int l = std::max(0, x - 1), r = std::min(n - 1, x + 1), u = std::max(0, z - 1), d = std::min(n - 1, z + 1);
        const double sx = (h->data[size_t(z * n + l)] - h->data[size_t(z * n + r)]) / (r - l), sz = (h->data[size_t(u * n + x)] - h->data[size_t(d * n + x)]) / (d - u);
        toward = (sx * ax + sz * az) / std::sqrt(1 + sx * sx + sz * sz);  // the way the ground falls
      }
      const double shade = clamp(.4 + .5 * dark[size_t(k)] + .2 * toward, 0, 1);
      m[2] = float(clamp(base + .4 * (wet ? wet->data[size_t(k)] : 0) + .22 * (shade - .4), 0, 1)), m[3] = float(shade), m[4] = float(ax), m[5] = float(az);
    }
}

Json lay_moss(Context& ctx, const std::vector<Crown>& crowns, const Json& a) {
  const double cover = a.num("cover", .5);
  if (!(cover >= 0 && cover <= 1)) throw Error("cover must be 0..1");
  int kind = -1;
  const std::string id = a.text("kind", "mix");
  std::string all;
  for (size_t i = 0; i < std::size(plant::kMosses); ++i) {
    if (id == plant::kMosses[i]) kind = int(i);
    all += (i ? ", " : "") + std::string(plant::kMosses[i]);
  }
  if (kind < 0) throw Error("unknown moss '" + id + "' (" + all + ")");
  const int n = ctx.n;
  std::vector<Area> cells;
  if (a.has("path") || a.has("circle")) cells = read_area(n, a, 4);
  else
    for (int k = 0; k < n * n; ++k) cells.push_back({k % n, k / n, k, 1e9});
  if (cells.empty()) throw Error("the area holds no cell of the map");
  Channel& moss = ctx.channel("flora.moss", kMossComps);
  for (const Area& c : cells) {
    float* m = moss.cell(c.k);
    std::fill(m, m + kMossComps, 0.f);
    m[0] = float(cover), m[1] = float(kind);
  }
  damp_and_shade(ctx, crowns, moss);
  double damp = 0, shade = 0, room = 0;
  for (const Area& c : cells) {
    const float* m = moss.cell(c.k);
    damp += m[2], shade += m[3], room += plant::moss_room(m[2], m[3]);
  }
  ctx.touch("flora.moss");
  Json r = Json::object();
  r["cells"] = cells.size(), r["cover"] = cover;
  if (cover > 0) r["damp"] = damp / double(cells.size()), r["shade"] = shade / double(cells.size()), r["room"] = room / double(cells.size());
  return r;
}

void grow_moss(Context& ctx, const std::vector<Crown>& crowns, double years) {
  Channel* moss = ctx.find("flora.moss");
  if (!moss || moss->n != ctx.n || moss->comps != kMossComps || years <= 0) return;
  const int n = ctx.n;
  const int steps = std::clamp(int(std::ceil(years)), 1, 200);
  const double dt = years / steps;
  bool any = false;
  for (const float& v : moss->data) any |= v > 0;
  if (!any) return;
  for (int s = 0; s < steps; ++s) {
    if (s % 10 == 0) damp_and_shade(ctx, crowns, *moss);
    // It creeps on to the next metre from where it is dense.
    const std::vector<float> was = moss->data;
    for (int z = 0, k = 0; z < n; ++z)
      for (int x = 0; x < n; ++x, ++k) {
        float* m = moss->cell(k);
        if (m[0] > 0) {
          const double room = plant::moss_room(m[2], m[3]);
          m[0] = float(clamp(m[0] + (room - m[0]) * (1 - std::exp(-dt * (room > m[0] ? .07 : .12))), 0, 1));
          if (m[0] < .01) std::fill(m, m + kMossComps, 0.f);
          continue;
        }
        const float* best = nullptr;
        for (const auto& [i, j] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) {
          if (x + i < 0 || z + j < 0 || x + i >= n || z + j >= n) continue;
          const float* q = &was[size_t((z + j) * n + x + i) * kMossComps];
          if (q[0] > .3f && (!best || q[0] > best[0])) best = q;
        }
        if (best) std::copy(best, best + kMossComps, m), m[0] = float(.05 * dt * (best[0] - .2) + .012);
      }
  }
  damp_and_shade(ctx, crowns, *moss);
  ctx.touch("flora.moss");
}

void clear_moss(Context& ctx, const std::vector<Area>* cells) {
  Channel* moss = ctx.find("flora.moss");
  if (!moss) return;
  bool any = false;
  auto wipe = [&](float* m, int comps) {
    any |= m[0] > 0;
    std::fill(m, m + comps, 0.f);
  };
  if (cells)
    for (const Area& c : *cells) wipe(moss->cell(c.k), moss->comps);
  else
    for (int k = 0; k < moss->n * moss->n; ++k) wipe(moss->cell(k), moss->comps);
  if (any) ctx.touch("flora.moss");
}

Json moss_stats(const Context& ctx) {
  const Channel* moss = ctx.find("flora.moss");
  size_t cells = 0;
  double sum = 0;
  if (moss && moss->comps == kMossComps)
    for (int k = 0; k < moss->n * moss->n; ++k)
      if (moss->cell(k)[0] > 0) ++cells, sum += moss->cell(k)[0];
  Json r = Json::object();
  r["cells"] = cells, r["cover"] = cells ? sum / double(cells) : 0.0;
  return r;
}

}  // namespace tessera
