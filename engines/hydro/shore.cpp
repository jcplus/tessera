#include "surf.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::hydro {
namespace {
constexpr float kWet = .015f;     // thinner water does not cover the ground
constexpr double kSkin = 1.25;    // mm of water that clings to ground just left
constexpr double kPores = 3.8;    // mm that the uppermost grains hold
constexpr double kSinks = 1.35;   // mm/s into empty pores
constexpr double kHeld = .55;     // share of the pores that does not drain
constexpr double kDrains = 6;     // s, of what does
constexpr double kDries = 600;    // s, of what the grains hold
constexpr double kRinse = 9;      // 1/s, foam washed off by deep water

double grain(int x, int z) { return 2 * noise3({x * .37, 5.5, z * .37}) - 1; }
}  // namespace

bool drain(int n, const float* h, const float* d, const float* foam, const Channel* face, double dt, std::vector<float>& shore) {
  bool left = false;
  for (int z = 0, i = 0; z < n; ++z)
    for (int x = 0; x < n; ++x, ++i) {
      float* s = &shore[size_t(i) * 3];
      const bool wet = d[i] > kWet;
      if (!wet && s[0] <= 0 && s[1] <= 0 && s[2] <= 0) continue;
      const double g = grain(x, z), sinks = face && face->cell(i)[0] > 0 ? 0 : (kSinks + .84 * g) * dt;
      const double holds = kPores + .63 * g;
      double skin = s[0], pore = s[1], suds = s[2];
      // Threads of foam lie on the ground and on a thin sheet of water alike.
      suds = suds * std::exp(-dt / (3.4 + .5 * g + .9 * pore + .5 * skin)) - .01 * dt;
      if (wet) {
        skin = 1;
        pore += (1 - pore) * (1 - std::exp(-sinks / holds));
        suds = std::max(suds * std::exp(-kRinse * dt * clamp((d[i] - .06) / .2, 0, 1)), .9 * std::min(1.f, foam[i * 2]));
      } else {
        const int e = x < n - 1 ? i + 1 : i, o = x ? i - 1 : i, b = z < n - 1 ? i + n : i, a = z ? i - n : i;
        const double slope = std::hypot(h[e] - h[o], h[b] - h[a]) / 2;
        const double in = std::min(skin * kSkin, sinks * (1 - pore));
        skin = (skin - in / kSkin) * std::exp(-dt * (.12 + 1.5 * std::min(slope, 1.0)));
        pore = std::min(1.0, pore + in / holds);
        if (pore > kHeld) pore = kHeld + (pore - kHeld) * std::exp(-dt / kDrains);
        pore *= std::exp(-dt / kDries);
      }
      s[0] = skin > .01 ? float(skin) : 0, s[1] = pore > .02 ? float(pore) : 0, s[2] = suds > .01 ? float(suds) : 0;
      left |= !wet && (s[0] > 0 || s[1] > 0 || s[2] > 0);
    }
  return left;
}

void lace(Mesh& m, int n, const float* h, const Channel& shore, const float* d, const double* eye) {
  m.material = {.75f, 0, .1f, .3f};
  m.thin = true;
  struct Corner {
    double x, y, z, over;
  };
  for (int z = 0; z + 1 < n; ++z)
    for (int x = 0; x + 1 < n; ++x) {
      const int k[4] = {z * n + x, z * n + x + 1, (z + 1) * n + x, (z + 1) * n + x + 1};
      float s[4], top[4], most = 0;
      int under = 0;
      for (int i = 0; i < 4; ++i) s[i] = shore.cell(k[i])[2] * float(1 - clamp((d[k[i]] - .06) / .06, 0, 1)), top[i] = h[k[i]] + (d[k[i]] > .015f ? d[k[i]] : 0), most = std::max(most, s[i]), under += d[k[i]] > .12f;
      if (most < .04f || under == 4) continue;
      const double far = eye ? std::hypot(x + .5 - eye[0], h[k[0]] - eye[1], z + .5 - eye[2]) : 0;
      if (far > 90) continue;
      const int parts = far < 14 ? 12 : far < 35 ? 6 : 3;
      auto corner = [&](int i, int j) {
        const double u = double(i) / parts, v = double(j) / parts, px = x + u, pz = z + v;
        // The two triangles that the ground and the water are drawn with.
        const double y = u + v <= 1 ? top[0] * (1 - u - v) + top[1] * u + top[2] * v : top[3] * (u + v - 1) + top[1] * (1 - v) + top[2] * (1 - u);
        const double full = (s[0] * (1 - u) + s[1] * u) * (1 - v) + (s[2] * (1 - u) + s[3] * u) * v;
        // Threads between round holes, thinner and then broken as it goes.
        const double bend = noise3({px * .9, 3, pz * .9}) * 1.6;
        const double wide = std::fabs(2 * noise3({px * 1.7 + bend, 7, pz * 1.7 - bend}) - 1), fine = std::fabs(2 * noise3({px * 5.3, 9 + bend, pz * 5.3}) - 1);
        return Corner{px, y + .012, pz, .62 * full - (.6 * std::min(wide, fine * 1.2) + .25 * fine * wide + .02)};
      };
      auto add = [&](Corner a, Corner b, Corner c) {
        Corner in[4];
        int count = 0;
        const Corner t[3] = {a, b, c};
        for (int i = 0; i < 3; ++i) {
          const Corner &p = t[i], &q = t[(i + 1) % 3];
          if (p.over > 0) in[count++] = p;
          if ((p.over > 0) != (q.over > 0)) {
            const double w = p.over / (p.over - q.over);
            in[count++] = {p.x + (q.x - p.x) * w, p.y + (q.y - p.y) * w, p.z + (q.z - p.z) * w, 0};
          }
        }
        if (count < 3) return;
        const uint32_t first = uint32_t(m.positions.size() / 3);
        const V3 up = unit(cross(V3{b.x - a.x, b.y - a.y, b.z - a.z}, V3{c.x - a.x, c.y - a.y, c.z - a.z}));
        for (int i = 0; i < count; ++i) {
          m.positions.insert(m.positions.end(), {float(in[i].x), float(in[i].y), float(in[i].z)});
          m.normals.insert(m.normals.end(), {float(up.x), float(up.y), float(up.z)});
          m.colors.insert(m.colors.end(), {.80f, .82f, .80f});
        }
        for (int i = 2; i < count; ++i) m.indices.insert(m.indices.end(), {first, first + uint32_t(i) - 1, first + uint32_t(i)});
      };
      std::vector<Corner> grid;
      for (int j = 0; j <= parts; ++j)
        for (int i = 0; i <= parts; ++i) grid.push_back(corner(i, j));
      for (int j = 0; j < parts; ++j)
        for (int i = 0; i < parts; ++i) {
          const Corner *a = &grid[size_t(j * (parts + 1) + i)], *c = a + parts + 1;
          add(a[0], c[0], a[1]), add(a[1], c[0], c[1]);
        }
    }
}

}  // namespace tessera::hydro
