// Rock faces. The height field is turned into distances to its surface, the
// structure of the rock shifts them, and the surface where they vanish is
// taken out again with tetrahedra.
#include "tessera/rock/face.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "kinds.hpp"
#include "strata.hpp"
#include "tessera/kernel/ground.hpp"

namespace tessera::rock {
namespace {

constexpr double kBeds[3] = {0, 2.8, 4.2};  // metres, mean of the thickest beds

double step(double a, double b, double v) { return eased((v - a) / (b - a)); }
double chance(int i, int salt) {
  const double v = std::sin(i * 127.1 + salt * 311.7) * 43758.5453;
  return v - std::floor(v);
}

// Cracks between the blocks of a leaning set of joints: 1 in a crack.
double crack(double u, double spacing, double width, int salt) {
  const double t = u / spacing;
  const int i = int(std::floor(t));
  double best = 1e9;
  for (int k = i - 1; k <= i + 1; ++k) best = std::min(best, std::fabs(t - k - .2 - .6 * chance(k, salt)));
  return step(width / spacing, 0, best);
}
// How far back the block between two cracks stands, 0..1.
double block(double u, double spacing, int salt) {
  const double t = u / spacing;
  int i = int(std::floor(t));
  if (t - i < .2 + .6 * chance(i, salt)) --i;
  return chance(i, salt + 7);
}

double distance_to(V3 p, V3 a, V3 b, V3 c) {
  auto on = [&](V3 q, V3 r) {
    const V3 d = r - q;
    return len(p - q - d * clamp(dot(p - q, d) / dot(d, d), 0, 1));
  };
  const V3 nn = cross(b - a, c - a);
  if (dot(cross(b - a, p - a), nn) >= 0 && dot(cross(c - b, p - b), nn) >= 0 && dot(cross(a - c, p - c), nn) >= 0) return std::fabs(dot(p - a, nn)) / len(nn);
  return std::min({on(a, b), on(b, c), on(c, a)});
}

constexpr int kTile = 16;  // metres worked on at a time

class Carver {
 public:
  Carver(const Bluff& b, int fine) : b_(b), fine_(fine), step_(1.0 / fine) {
    for (float r : b.relief) most_ = std::max(most_, double(r));
    band_ = most_ + 2.2 * step_;
    lowest_ = 1e9;
    for (int k = 0; k < b.n * b.n; ++k) lowest_ = std::min(lowest_, double(b.height[k]));
    lowest_ = std::floor(lowest_) - 8 - .371 * step_;  // off the heights that level ground likes
  }

  void tile(int x0, int z0) {
    const int n = b_.n, x1 = std::min(n - 1, x0 + kTile), z1 = std::min(n - 1, z0 + kTile);
    double lo = 1e9, hi = -1e9;
    bool any = false;
    for (int z = z0; z < z1; ++z)
      for (int x = x0; x < x1; ++x)
        if (is_face(b_.relief, n, x, z)) {
          any = true;
          for (int k : {z * n + x, z * n + x + 1, (z + 1) * n + x, (z + 1) * n + x + 1}) lo = std::min(lo, double(b_.height[k])), hi = std::max(hi, double(b_.height[k]));
        }
    if (!any) return;
    const int nx = (x1 - x0) * fine_ + 1, nz = (z1 - z0) * fine_ + 1;
    const int y0 = int(std::floor((lo - band_ - lowest_) / step_)) - 1, ny = int(std::ceil((hi + band_ - lowest_) / step_)) + 2 - y0;
    auto id = [&](int x, int y, int z) { return (size_t(z) * ny + y) * nx + x; };
    auto at = [&](int x, int y, int z) { return V3{x0 + x * step_, lowest_ + (y0 + y) * step_, z0 + z * step_}; };
    // Distance to the triangles of the height field, near it.
    std::vector<float> f(size_t(nx) * ny * nz, 1e9f);
    const int reach = int(std::ceil(band_));
    for (int z = std::max(0, z0 - reach); z < std::min(n - 1, z1 + reach); ++z)
      for (int x = std::max(0, x0 - reach); x < std::min(n - 1, x1 + reach); ++x) {
        const V3 a = ground(x, z), b = ground(x + 1, z), c = ground(x, z + 1), d = ground(x + 1, z + 1);
        for (const auto& t : {std::array<V3, 3>{a, c, b}, std::array<V3, 3>{b, c, d}}) {
          const double ylo = std::min({t[0].y, t[1].y, t[2].y}) - band_, yhi = std::max({t[0].y, t[1].y, t[2].y}) + band_;
          const int i0 = std::max(0, int(std::ceil((x - band_ - x0) / step_))), i1 = std::min(nx - 1, int((x + 1 + band_ - x0) / step_));
          const int k0 = std::max(0, int(std::ceil((z - band_ - z0) / step_))), k1 = std::min(nz - 1, int((z + 1 + band_ - z0) / step_));
          const int j0 = std::max(0, int(std::ceil((ylo - lowest_) / step_)) - y0), j1 = std::min(ny - 1, int((yhi - lowest_) / step_) - y0);
          for (int k = k0; k <= k1; ++k)
            for (int j = j0; j <= j1; ++j)
              for (int i = i0; i <= i1; ++i) {
                float& q = f[id(i, j, k)];
                q = std::min(q, float(distance_to(at(i, j, k), t[0], t[1], t[2])));
              }
        }
      }
    // Inside is below the ground; then the rock has its say.
    for (int k = 0; k < nz; ++k)
      for (int i = 0; i < nx; ++i) {
        const V3 foot = at(i, 0, k);
        const double g = level(foot.x, foot.z);
        double share[3];
        const double relief = mix(foot.x, foot.z, share);
        for (int j = 0; j < ny; ++j) {
          float& q = f[id(i, j, k)];
          const V3 p = at(i, j, k);
          if (p.y < g) q = -q;
          if (relief <= 0 || std::fabs(q) > band_) continue;
          double back = 0;
          for (int r = 0; r < 3; ++r)
            if (share[r] > 0) back += share[r] * recess(r, b_.seed, p, b_.up);
          q += float(back * relief);
        }
      }
    // Six tetrahedra per cube around its diagonal. Neighbouring cubes divide
    // their common side alike, so the surface closes across them.
    static const int walks[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    for (int z = 0; z + 1 < nz; ++z)
      for (int x = 0; x + 1 < nx; ++x) {
        if (!is_face(b_.relief, n, x0 + x / fine_, z0 + z / fine_)) continue;
        for (int y = 0; y + 1 < ny; ++y) {
          int below = 0;
          for (int c = 0; c < 8; ++c) below += f[id(x + (c & 1), y + (c >> 1 & 1), z + (c >> 2))] < 0;
          if (!below || below == 8) continue;
          for (const auto& w : walks) {
            int corner[4] = {0, 1 << w[0], 1 << w[0] | 1 << w[1], 7}, in[4], out[4], ins = 0, outs = 0;
            for (int c : corner) (f[id(x + (c & 1), y + (c >> 1 & 1), z + (c >> 2))] < 0 ? in[ins++] : out[outs++]) = c;
            if (!ins || !outs) continue;
            auto cut = [&](int a, int b) {
              if (a > b) std::swap(a, b);  // a's bits are part of b's
              const int i = x + (a & 1), j = y + (a >> 1 & 1), k = z + (a >> 2), along = a ^ b;
              const double fa = f[id(i, j, k)], fb = f[id(i + (along & 1), j + (along >> 1 & 1), k + (along >> 2))];
              return vertex(x0 * fine_ + i, y0 + j, z0 * fine_ + k, along, clamp(fa / (fa - fb), .001, .999));
            };
            V3 up;
            for (int c = 0; c < outs; ++c) up = up + corner_at(out[c]) * (1.0 / outs);
            for (int c = 0; c < ins; ++c) up = up - corner_at(in[c]) * (1.0 / ins);
            if (ins == 1) face(cut(in[0], out[0]), cut(in[0], out[1]), cut(in[0], out[2]), up);
            else if (outs == 1) face(cut(in[0], out[0]), cut(in[1], out[0]), cut(in[2], out[0]), up);
            else {
              const uint32_t a = cut(in[0], out[0]), b = cut(in[0], out[1]), c = cut(in[1], out[1]), d = cut(in[1], out[0]);
              face(a, b, c, up), face(a, c, d, up);
            }
          }
        }
      }
  }

  Surface finish() {
    // Points of the border that fell together become one.
    std::vector<uint32_t> id(s_.verts.size());
    std::unordered_map<int64_t, uint32_t> same;
    for (uint32_t v = 0; v < id.size(); ++v) {
      id[v] = v;
      if (!border_[v]) continue;
      const V3 p = s_.verts[v];
      const int64_t key = ((int64_t(std::lround(p.x * 4096)) << 42) ^ (int64_t(std::lround(p.z * 4096)) << 21) ^ int64_t(std::lround(p.y * 2048) & 0x1fffff));
      id[v] = same.emplace(key, v).first->second;
    }
    std::vector<uint32_t> tris;
    for (size_t t = 0; t < s_.tris.size(); t += 3) {
      const uint32_t a = id[s_.tris[t]], b = id[s_.tris[t + 1]], c = id[s_.tris[t + 2]];
      if (a != b && b != c && c != a) tris.insert(tris.end(), {a, b, c});
    }
    s_.tris = std::move(tris);
    drop_loose();
    double area = 0;  // of what is neither flat nor even
    for (size_t t = 0; t < s_.tris.size(); t += 3) {
      const V3 a = s_.verts[s_.tris[t]], nn = cross(s_.verts[s_.tris[t + 1]] - a, s_.verts[s_.tris[t + 2]] - a);
      if (nn.y < .8 * len(nn)) area += len(nn) / 2;
    }
    reduce(s_, size_t(area * 14) + 64, &border_);
    return std::move(s_);
  }

 private:
  V3 ground(int x, int z) const { return {double(x), b_.height[z * b_.n + x], double(z)}; }
  static V3 corner_at(int c) { return {double(c & 1), double(c >> 1 & 1), double(c >> 2)}; }
  double level(double x, double z) const {  // on the triangles of the height field
    const int n = b_.n, i = std::min(n - 2, int(x)), j = std::min(n - 2, int(z));
    const double u = x - i, v = z - j;
    const float *a = &b_.height[j * n + i], *c = a + n;
    return u + v <= 1 ? a[0] + (a[1] - a[0]) * u + (c[0] - a[0]) * v : c[1] + (c[0] - c[1]) * (1 - u) + (a[1] - c[1]) * (1 - v);
  }
  double mix(double x, double z, double share[3]) const {
    const int n = b_.n, i = std::min(n - 2, int(x)), j = std::min(n - 2, int(z));
    const double u = x - i, v = z - j, w[4] = {(1 - u) * (1 - v), u * (1 - v), (1 - u) * v, u * v};
    const int k[4] = {j * n + i, j * n + i + 1, (j + 1) * n + i, (j + 1) * n + i + 1};
    double sum = 0;
    share[0] = share[1] = share[2] = 0;
    for (int c = 0; c < 4; ++c) {
      const double r = w[c] * b_.relief[size_t(k[c])];
      sum += r, share[b_.rock[size_t(k[c])] % 3] += r;
    }
    for (int r = 0; r < 3 && sum > 0; ++r) share[r] /= sum;
    return sum;
  }
  // Point on a lattice edge. On the border it is moved onto the side of the cell.
  uint32_t vertex(int x, int y, int z, int along, double t) {
    const int64_t key = (((int64_t(x) << 21) | int64_t(z)) << 21 | int64_t(y)) << 3 | along;
    auto [it, fresh] = ids_.emplace(key, uint32_t(s_.verts.size()));
    if (!fresh) return it->second;
    const V3 from{x * step_, lowest_ + y * step_, z * step_};
    V3 p = from + corner_at(along) * (t * step_);
    uint8_t kind = kInside;
    const bool fx = !(along & 1) && x % fine_ == 0, fz = !(along >> 2) && z % fine_ == 0;
    const int cx = x / fine_, cz = z / fine_;
    if (fx && fz) {
      int rock = 0;
      for (int j = -1; j <= 0; ++j)
        for (int i = -1; i <= 0; ++i) rock += is_face(b_.relief, b_.n, cx + i, cz + j);
      if (rock < 4) p.y = b_.height[cz * b_.n + cx], kind = kPinned;
    } else if (fx && is_face(b_.relief, b_.n, cx - 1, cz) != is_face(b_.relief, b_.n, cx, cz)) {
      p = onto(p, ground(cx, cz), ground(cx, cz + 1)), kind = kSliding;
    } else if (fz && is_face(b_.relief, b_.n, cx, cz - 1) != is_face(b_.relief, b_.n, cx, cz)) {
      p = onto(p, ground(cx, cz), ground(cx + 1, cz)), kind = kSliding;
    }
    if (kind == kSliding && std::fabs(p.x - std::round(p.x)) < 1e-9 && std::fabs(p.z - std::round(p.z)) < 1e-9) kind = kPinned;
    s_.verts.push_back(p), border_.push_back(kind);
    return it->second;
  }
  static V3 onto(V3 p, V3 a, V3 b) {
    const V3 d = b - a;
    return a + d * clamp(dot(p - a, d) / dot(d, d), 0, 1);
  }
  void face(uint32_t a, uint32_t b, uint32_t c, V3 up) {
    if (dot(cross(s_.verts[b] - s_.verts[a], s_.verts[c] - s_.verts[a]), up) < 0) std::swap(b, c);
    s_.tris.insert(s_.tris.end(), {a, b, c});
  }
  // Chips that came loose in the air are not part of the face.
  void drop_loose() {
    std::vector<uint32_t> up(s_.verts.size());
    for (uint32_t v = 0; v < up.size(); ++v) up[v] = v;
    auto root = [&](uint32_t v) {
      while (up[v] != v) v = up[v] = up[up[v]];
      return v;
    };
    for (size_t t = 0; t < s_.tris.size(); t += 3)
      for (int i = 1; i < 3; ++i) up[root(s_.tris[t + size_t(i)])] = root(s_.tris[t]);
    std::vector<uint32_t> size(up.size(), 0);
    std::vector<uint8_t> held(up.size(), 0);
    uint32_t most = 0;
    for (size_t t = 0; t < s_.tris.size(); t += 3) most = std::max(most, ++size[root(s_.tris[t])]);
    for (uint32_t v = 0; v < up.size(); ++v)
      if (border_[v]) held[root(v)] = 1;
    std::vector<uint32_t> kept;
    for (size_t t = 0; t < s_.tris.size(); t += 3) {
      const uint32_t r = root(s_.tris[t]);
      if (held[r] || size[r] == most) kept.insert(kept.end(), {s_.tris[t], s_.tris[t + 1], s_.tris[t + 2]});
    }
    s_.tris = std::move(kept);
  }

  const Bluff& b_;
  const int fine_;
  const double step_;
  double most_ = 0, band_ = 0, lowest_ = 0;
  Surface s_;
  std::vector<uint8_t> border_;
  std::unordered_map<int64_t, uint32_t> ids_;
};

}  // namespace

double recess(int rock, uint32_t seed, V3 p, V3 up) {
  const V3 laid{p.x, dot(p, up), p.z};  // as the beds lie
  const double o = (seed % 997) * 1.7;
  const V3 q = p + V3{o, 0, -o};
  const double broad = fbm(q * .22, 2), rough = fbm(q * .9, 3);
  const double warp = fbm(q * .16 + V3{31, 5, 9}, 2) * 1.6;
  if (rock == 1) {  // sandstone: beds of all thicknesses, few cracks
    const Strata beds(seed, laid, kBeds[1]);
    const double joint = crack(.83 * q.x + .56 * q.z + .1 * p.y + warp, 4.2, .22, 5);
    const double out = .52 * beds.hard(0) + .5 * beds.hard(1) + .2 * beds.hard(2);
    return clamp(.5 * beds.undercut(0) + .4 * beds.undercut(1) - out + broad * .6 + rough * .35 + joint * .55, -1, 1);
  }
  if (rock == 2) {  // limestone: two joint sets cut pillars, water dissolves hollows
    const double u = .91 * q.x + .41 * q.z + .05 * p.y + warp, v = -.41 * q.x + .91 * q.z - .04 * p.y + warp * .7;
    const double joint = std::max(crack(u, 2.3, .3, 17), crack(v, 2.7, .3, 23));
    const double back = block(u, 2.3, 17) + block(v, 2.7, 23) - 1;
    const Strata beds(seed, laid, kBeds[2]);
    const double pit = std::max(0.0, noise3(q * .85) - .6) * 2;
    return clamp(back * .55 * (1 - joint) + joint * .6 - .2 * beds.hard(0) - .16 * beds.hard(1) + .45 * beds.undercut(0) + .3 * beds.undercut(1) + pit * .7 + broad * .6 + rough * .3, -1, 1);
  }
  // granite: big blocks rounded at their joints
  const double u = .74 * q.x + .67 * q.z + .12 * p.y + warp, v = -.67 * q.x + .74 * q.z + warp, w = p.y + .15 * q.x + warp;
  const double joint = std::max({crack(u, 3.1, .75, 41), crack(v, 3.4, .75, 43), crack(w, 2.6, .6, 47)});
  const double back = (block(u, 3.1, 41) + block(v, 3.4, 43) + block(w, 2.6, 47)) / 1.5 - 1;
  return clamp(back * .65 * (1 - joint) + joint * joint * .75 + broad * .9 + rough * .22, -1, 1);
}

void face_color(int rock, uint32_t seed, V3 p, double out[3], V3 up) {
  rock = std::clamp(rock, 0, 2);
  const double o = (seed % 997) * 1.7;
  const V3 q = p + V3{o, 0, -o};
  const Kind& k = kKinds[rock];
  const double blotch = 2 * fbm(q * .13 + V3{4, 9, 2}, 2) + fbm(q * .5, 2);
  double tone = k.grain * (noise3(q * 3) - .5), rust;
  if (k.bedding > 0) {
    // Layers show where the rock was laid bare lately and drown in dust elsewhere.
    const Strata beds(seed, {p.x, dot(p, up), p.z}, kBeds[rock]);
    const double bare = .45 + .55 * step(-.4, .3, blotch);
    tone += k.banding * bare * (beds.hard(0) + .85 * beds.hard(1) + .7 * beds.hard(2)) + .12 * blotch;
    rust = beds.rust();
  } else {  // rock of one piece is blotched, not banded
    tone += .2 * blotch, rust = 1.1 * blotch - .35;
  }
  // Cracks and hollows hold shadow and dirt; water leaves dark streaks.
  tone -= .22 * std::max(0.0, recess(rock, seed, p, up));
  tone -= .25 * std::max(0.0, noise3({q.x * 1.6, q.y * .12, q.z * 1.6}) - .62);
  static const double kRust[3] = {.10, -.02, -.17};  // from grey to rust in linear light, about the mean
  MeshBuilder::rgb(k.color, 1 + tone, out);
  for (int i = 0; i < 3; ++i) out[i] = std::pow(clamp(out[i], 0, 1), 2.2) * (1 + k.rust * clamp(rust, -1, 1) * kRust[i]);
}

Surface face_surface(const Bluff& b) {
  int cells = 0;
  for (int z = 0; z + 1 < b.n; ++z)
    for (int x = 0; x + 1 < b.n; ++x) cells += is_face(b.relief, b.n, x, z);
  if (!cells) return {};
  Carver c(b, cells < 2500 ? 4 : cells < 7000 ? 3 : 2);
  for (int z = 0; z + 1 < b.n; z += kTile)
    for (int x = 0; x + 1 < b.n; x += kTile) c.tile(x, z);
  return c.finish();
}

}  // namespace tessera::rock
