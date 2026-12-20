// Lights at night: which windows are lit, and lamps along the streets.
#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

#include "settlement.hpp"

namespace tessera::settlement {

namespace {

constexpr double kPost = 5.1;     // height of a street lamp's light
constexpr double kApart = 26;     // metres from one lamp to the next, on alternate sides
constexpr float kGlow[3] = {1, .64f, .3f};

double draw(int a, int b, int c) {
  uint32_t h = uint32_t(a) * 73856093u ^ uint32_t(b) * 19349663u ^ uint32_t(c) * 83492791u;
  h ^= h >> 13, h *= 0x5bd1e995u, h ^= h >> 15, h *= 0x27d4eb2du, h ^= h >> 16;
  return (h & 0xffffff) / 16777215.0;
}

// Share of the rooms with a light on, by the hour, were it dark all day.
double awake(double hour, bool home) {
  static const double kHome[][2] = {{0, .16}, {1.5, .07}, {4.5, .05}, {6.5, .4}, {8, .3}, {16, .3}, {19, .62}, {21.5, .6}, {23, .3}, {24, .16}};
  static const double kWork[][2] = {{0, .05}, {5, .05}, {8, .7}, {17.5, .75}, {20, .3}, {22, .1}, {24, .05}};
  const auto* t = home ? kHome : kWork;
  for (int i = 1;; ++i)
    if (hour <= t[i][0] || t[i][0] >= 24) return t[i - 1][1] + (t[i][1] - t[i - 1][1]) * clamp((hour - t[i - 1][0]) / (t[i][0] - t[i - 1][0]), 0, 1);
}

Mesh post() {
  MeshBuilder b;
  b.box(0, .25, 0, .26, .5, .26, 0x33383a, MeshBuilder::kNoBottom);
  b.cone(0, .5, 0, .075, .05, kPost - .3, 0x3a4042, 0x3a4042, 8);
  // The arm reaches out over the road, towards +z, and holds the head.
  b.box(0, kPost + .24, .33, .07, .07, .8, 0x3a4042);
  b.box(0, kPost + .17, .75, .34, .09, .5, 0x2c3133);
  Mesh m = b.done("settlement.lamp");
  return m;
}

}  // namespace

void present_lights(const Context& ctx, const std::vector<Road>& roads, const std::vector<Site>& sites, Scene& scene) {
  // Street lamps stand there by day as well.
  struct Post {
    double x, y, z, nx, nz;
  };
  std::vector<Post> posts;
  const Channel* water = ctx.find("hydro.depth");
  for (size_t i = 0; i < roads.size(); ++i) {
    const Road& r = roads[i];
    if (!has_pavement(r)) continue;
    const double whole = length(r.path), off = kRoads[r.cls].carriage / kRoads[r.cls].width * r.width / 2 + .5;
    const int count = int((whole - 6) / kApart) + 1;
    double gone = 0;
    size_t leg = 1;
    for (int k = 0; whole > 8 && k < count; ++k) {
      const double s = whole / 2 + (k - (count - 1) / 2.0) * kApart;
      while (leg + 1 < r.path.size() && gone + std::hypot(r.path[leg].x - r.path[leg - 1].x, r.path[leg].z - r.path[leg - 1].z) < s)
        gone += std::hypot(r.path[leg].x - r.path[leg - 1].x, r.path[leg].z - r.path[leg - 1].z), ++leg;
      const Vec2 a = r.path[leg - 1], b = r.path[leg];
      const double l = std::max(1e-6, std::hypot(b.x - a.x, b.z - a.z)), t = (s - gone) / l, side = k % 2 ? -1 : 1;
      const double nx = side * (b.z - a.z) / l, nz = -side * (b.x - a.x) / l, x = a.x + (b.x - a.x) * t + nx * off, z = a.z + (b.z - a.z) * t + nz * off;
      if (x < 1 || z < 1 || x > ctx.n - 2 || z > ctx.n - 2) continue;
      if (water && water->data[size_t(ctx.index(x, z))] > .02f) continue;
      bool free = true;
      for (size_t j = 0; j < roads.size() && free; ++j) {
        const double paved = has_pavement(roads[j]) ? kRoads[roads[j].cls].carriage / kRoads[roads[j].cls].width * roads[j].width : roads[j].width;
        free = road_distance(roads[j], {x, z}) > paved / 2 + .3;
      }
      for (size_t j = 0; j < sites.size() && free; ++j) free = !occupies(sites[j], x, z, .4);
      for (size_t j = 0; j < posts.size() && free; ++j) free = std::hypot(posts[j].x - x, posts[j].z - z) > 9;
      if (free) posts.push_back({x, ctx.height(x, z), z, -nx, -nz});
    }
  }
  if (!posts.empty()) {
    const Mesh& m = scene.add(post());
    for (const Post& p : posts) {
      Instance in;
      in.x = float(p.x), in.y = float(p.y), in.z = float(p.z), in.yaw = float(std::atan2(p.nx, p.nz));
      scene.instances[m.name].push_back(in);
    }
  }
  // Nobody needs a light before the sun is low.
  auto ws = ctx.records.find("weather.state");
  if (ws == ctx.records.end() || !ws->second.is_object() || ws->second.get("sun").size() != 3) return;
  const double sun = ws->second.get("sun")[1].number(), hour = ws->second.num("hour", 12);
  const double dark = 1 - eased((sun + .12) / (.19 + .1 * ws->second.num("cloud", 0)));
  if (dark <= 0) return;
  for (size_t i = 0; i < posts.size(); ++i) {
    if (dark < .35 + .25 * draw(int(i), 5, 1)) continue;  // each has its own sensor
    const Post& p = posts[i];
    Lamp l;
    l.at[0] = float(p.x + .75 * p.nx), l.at[1] = float(p.y + kPost + .03), l.at[2] = float(p.z + .75 * p.nz);
    for (int k = 0; k < 3; ++k) l.color[k] = 6 * kGlow[k];
    l.half_w = .16f, l.half_h = .1f, l.cast = 3, l.reach = 24;
    scene.lamps.push_back(l);
  }
  std::map<std::tuple<std::string, std::string, double, double, int>, std::vector<Pane>> known;
  for (const Site& b : sites) {
    auto [it, added] = known.try_emplace({b.type, b.style, b.w, b.d, b.floors});
    if (added) it->second = panes(b);
    const Kind* kind = is_fort(b.type) ? nullptr : kind_of(b.type);
    if (b.type == "barn" || (b.type == "chapel" && hour < 17)) continue;
    const bool home = !kind || kind->home;
    const int at = int(std::lround(b.x * 8)) * 4099 + int(std::lround(b.z * 8));
    const double c = std::cos(b.yaw), s = std::sin(b.yaw), y0 = ctx.height(b.x, b.z);
    const double usual = draw(at, 1, 2);  // some have more light than others
    for (size_t i = 0; i < it->second.size(); ++i) {
      const Pane& p = it->second[i];
      const int n = int(i) + 10;
      const double share = p.shop ? (home ? hour > 7 && hour < 21.5 ? .95 : .12 : .75) : awake(hour, home) * (.65 + .7 * usual);
      if (draw(at, n, 3) >= share || dark < .15 + .7 * draw(at, n, 4)) continue;
      // Curtains, lamps of their own kind, a lamp in a far corner.
      const double cool = home && !p.shop ? std::pow(draw(at, n, 5), 5) : .45 + .4 * draw(at, n / 6, 5), level = (p.shop ? .95 : .3 + .75 * draw(at, n, 6));
      Lamp l;
      l.at[0] = float(b.x + c * p.at[0] + s * p.at[2]), l.at[1] = float(y0 + p.at[1]), l.at[2] = float(b.z - s * p.at[0] + c * p.at[2]);
      l.face[0] = float(c * p.face[0] + s * p.face[2]), l.face[2] = float(-s * p.face[0] + c * p.face[2]);
      const double warm[3] = {1, .55, .22}, white[3] = {.82, .9, 1};
      for (int k = 0; k < 3; ++k) l.color[k] = float(level * (warm[k] + (white[k] - warm[k]) * (kind ? cool : 0)));
      l.half_w = float(p.half_w), l.half_h = float(p.half_h);
      if (p.floor == 0) l.cast = float(1.1 * p.half_w * p.half_h * 4), l.reach = 9;
      scene.lamps.push_back(l);
    }
  }
}

}  // namespace tessera::settlement
