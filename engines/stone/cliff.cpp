// Cliffs: steps raised in the ground, and steep ground laid bare as rock.
#include <algorithm>
#include <cmath>

#include "stone.hpp"
#include "tessera/rock/face.hpp"

namespace tessera::stone {
namespace {

double grade(const std::vector<float>& h, int n, int x, int z) {
  const int l = std::max(0, x - 1), r = std::min(n - 1, x + 1), u = std::max(0, z - 1), d = std::min(n - 1, z + 1);
  return std::hypot((h[size_t(z) * n + r] - h[size_t(z) * n + l]) / (r - l), (h[size_t(d) * n + x] - h[size_t(u) * n + x]) / (d - u));
}

}  // namespace

std::vector<float> step_up(int n, const std::vector<Vec2>& path, double height, double back, bool left, uint32_t seed) {
  std::vector<float> rise(size_t(n) * n, 0.f);
  std::vector<double> along{0};
  for (size_t i = 1; i < path.size(); ++i) along.push_back(along.back() + std::hypot(path[i].x - path[i - 1].x, path[i].z - path[i - 1].z));
  const double total = along.back(), taper = std::min(total * .45, height * 1.5 + 2);
  if (total < 2) throw Error("a cliff needs a path of at least 2 metres");
  for (int z = 0; z < n; ++z)
    for (int x = 0; x < n; ++x) {
      double best = 1e18, at = 0;
      V3 side;  // across the line towards the high ground, summed at corners
      for (size_t i = 1; i < path.size(); ++i) {
        const double dx = path[i].x - path[i - 1].x, dz = path[i].z - path[i - 1].z, l = std::hypot(dx, dz);
        if (l < 1e-9) continue;
        const double t = clamp(((x - path[i - 1].x) * dx + (z - path[i - 1].z) * dz) / (l * l), 0, 1);
        const double ox = x - path[i - 1].x - t * dx, oz = z - path[i - 1].z - t * dz, d = std::hypot(ox, oz);
        const V3 across = V3{dz / l, 0, -dx / l} * (left ? 1 : -1);
        if (d < best - 1e-9) best = d, at = along[i - 1] + t * l, side = across;
        else if (d < best + 1e-9) side = side + across;
        if (d <= best + 1e-9 && d > 1e-9) side = side + across * 1e-9;
      }
      if (best > back + 3) continue;
      // Nearest point again, for the sign.
      size_t i = 1;
      while (i + 1 < path.size() && along[i] < at) ++i;
      const double l = std::max(1e-9, along[i] - along[i - 1]), t = (at - along[i - 1]) / l;
      const double px = path[i - 1].x + (path[i].x - path[i - 1].x) * t, pz = path[i - 1].z + (path[i].z - path[i - 1].z) * t;
      double d = (x - px) * side.x + (z - pz) * side.z >= 0 ? best : -best;
      d += 2.4 * (noise3({x / 6.0, seed * .37, z / 6.0}) - .5);  // no cliff runs straight
      const double end = eased(std::min(at, total - at) / taper);
      rise[size_t(z) * n + x] = float(height * end * clamp(d / 1.5, 0, 1) * (1 - eased((d - 1.5) / back)));
    }
  return rise;
}

std::vector<float> step_around(int n, const std::vector<Area>& cells, double height, uint32_t seed) {
  std::vector<float> rise(size_t(n) * n, 0.f);
  for (const Area& c : cells) {
    const double lumps = noise3({c.x / 5.0, seed * .37, c.z / 5.0});
    const double d = c.d - 1.2 * lumps;
    rise[size_t(c.k)] = float(height * clamp(d / 1.5, 0, 1) * (.72 + .28 * noise3({c.x / 7.0, seed * .61 + 9, c.z / 7.0})));
  }
  return rise;
}

int bare(Context& ctx, const std::vector<uint8_t>& where, double steep, double relief, int rock) {
  const int n = ctx.n;
  const std::vector<float>& h = ctx.channel("terrain.height").data;
  Channel& face = ctx.channel("stone.face", 2);
  int cells = 0;
  for (int z = 0; z < n; ++z)
    for (int x = 0; x < n; ++x) {
      const size_t k = size_t(z) * n + x;
      if (!where[k]) continue;
      const double r = relief * eased((grade(h, n, x, z) - steep) / .6);
      if (r < .02) continue;
      face.data[k * 2] = float(r), face.data[k * 2 + 1] = float(rock), ++cells;
    }
  ctx.touch("stone.face");
  return cells;
}

V3 bed_up(const Context& ctx) {
  const auto it = ctx.records.find("stone.bedding");
  if (it == ctx.records.end()) return {0, 1, 0};
  const double dip = it->second.num("dip", 0) * M_PI / 180, to = it->second.num("toward", 0) * M_PI / 180;
  return {std::sin(dip) * std::cos(to), std::cos(dip), std::sin(dip) * std::sin(to)};
}

const Mesh& Faces::mesh(const Context& ctx) {
  const Channel* face = ctx.find("stone.face");
  const std::vector<float>& h = ctx.find("terrain.height")->data;
  rock::Bluff b;
  b.n = ctx.n, b.height = h.data(), b.relief = face_relief(ctx), b.seed = ctx.seed;
  b.up = bed_up(ctx);
  b.rock.resize(h.size());
  for (size_t k = 0; k < h.size(); ++k) b.rock[k] = uint8_t(clamp(face->data[k * 2 + 1], 0, 2));
  const int n = ctx.n;
  // The shape only depends on the rock cells and the ground around them.
  uint64_t key = 1469598103934665603ull ^ ctx.seed;
  for (double v : {b.up.x, b.up.z}) key = (key ^ uint64_t(int64_t(v * 1e6))) * 1099511628211ull;
  auto feed = [&](float v) {
    uint32_t bits;
    std::memcpy(&bits, &v, 4);
    key = (key ^ bits) * 1099511628211ull;
  };
  for (int z = 0; z + 1 < n; ++z)
    for (int x = 0; x + 1 < n; ++x) {
      if (!is_face(b.relief, n, x, z)) continue;
      feed(float(z * n + x)), feed(b.relief[size_t(z) * n + x]), feed(b.rock[size_t(z) * n + x]);
      for (int j = -1; j <= 2; ++j)
        for (int i = -1; i <= 2; ++i) feed(h[size_t(std::clamp(z + j, 0, n - 1)) * n + std::clamp(x + i, 0, n - 1)]);
    }
  if (key != key_) {
    key_ = key;
    surface_ = rock::face_surface(b);
    shaded_ = shade(surface_, std::cos(42 * M_PI / 180));
  }
  mesh_ = Mesh();
  mesh_.name = "stone.face";
  if (surface_.tris.empty()) return mesh_;
  const Mesh ground = ground_mesh(ctx), flat = ground_mesh(ctx, true);
  mesh_.indices = shaded_.tris;
  auto blend = [&](const std::vector<float>& of, V3 p, double out[3], double& relief) {
    const int i = std::min(n - 2, int(p.x)), j = std::min(n - 2, int(p.z));
    const double u = p.x - i, v = p.z - j, w[4] = {(1 - u) * (1 - v), u * (1 - v), (1 - u) * v, u * v};
    const size_t k[4] = {size_t(j) * n + i, size_t(j) * n + i + 1, size_t(j + 1) * n + i, size_t(j + 1) * n + i + 1};
    out[0] = out[1] = out[2] = relief = 0;
    for (int c = 0; c < 4; ++c) {
      relief += w[c] * b.relief[k[c]];
      for (size_t q = 0; q < 3; ++q) out[q] += w[c] * of[k[c] * 3 + q];
    }
  };
  auto kind_at = [&](V3 p) {  // of the nearest bare rock
    const int i = std::min(n - 2, int(p.x)), j = std::min(n - 2, int(p.z));
    double best = 1e9;
    int kind = 0;
    for (int c = 0; c < 4; ++c) {
      const int x = i + (c & 1), z = j + (c >> 1);
      const size_t k = size_t(z) * n + x;
      const double d = std::hypot(p.x - x, p.z - z);
      if (b.relief[k] > 0 && d < best) best = d, kind = b.rock[k];
    }
    return kind;
  };
  const Channel *snow = ctx.find("weather.snow"), *wet = ctx.find("weather.wet");
  for (size_t i = 0; i < shaded_.source.size(); ++i) {
    const V3 p = surface_.verts[shaded_.source[i]];
    V3 nn = shaded_.normals[i];
    double soil[3], turf[3], plain[3], relief, unused;
    blend(ground.colors, p, soil, relief);
    blend(flat.colors, p, turf, unused);
    blend(ground.normals, p, plain, unused);
    const double own = eased(relief / .12);  // meets the ground with its light and colour
    nn = unit(nn * own + V3{plain[0], plain[1], plain[2]} * (1 - own));
    for (size_t q = 0; q < 3; ++q) soil[q] += (turf[q] - soil[q]) * own;
    const size_t near = size_t(std::lround(p.z)) * n + size_t(std::lround(p.x));
    const int rock = kind_at(p);
    double base[3];
    rock::face_color(rock, b.seed, p, base, b.up);
    // Soil and grass hold on ledges, in patches.
    const double ledge = eased((nn.y - .72 - .3 * (noise3(p * .9) - .5)) / .18);
    const double patch = eased((relief / .2 - .35 + 1.2 * (noise3(p * 1.7 + V3{3, 8, 1}) - .5)) / .4);
    const double stone = own * patch * (1 - .6 * ledge);
    const double white = snow && snow->n == n ? clamp(snow->data[near] * 25, 0, 1) * eased((nn.y - .35) / .4) : 0;
    mesh_.positions.insert(mesh_.positions.end(), {float(p.x), float(p.y), float(p.z)});
    mesh_.normals.insert(mesh_.normals.end(), {float(nn.x), float(nn.y), float(nn.z)});
    if (wet) mesh_.film.push_back(float(.5 * wet->data[near] * (1 - white)));
    for (size_t q = 0; q < 3; ++q) {
      double c = base[q] * (wet ? 1 - .3 * wet->data[near] : 1);
      c += (.85 - c) * white;
      mesh_.colors.push_back(float(soil[q] + (c - soil[q]) * stone));
    }
  }
  return mesh_;
}

}  // namespace tessera::stone
