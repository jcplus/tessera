// Smooth union of tapered segments and its surface (surface nets).
#include "tessera/kernel/shape.hpp"

#include <algorithm>
#include <cmath>

namespace tessera {

namespace {
double smin(double a, double b, double k) {
  double h = std::max(k - std::fabs(a - b), 0.0) / k;
  return std::min(a, b) - h * h * k * .25;
}

uint32_t hash3(int x, int y, int z) {
  uint32_t h = uint32_t(x) * 73856093u ^ uint32_t(y) * 19349663u ^ uint32_t(z) * 83492791u;
  h ^= h >> 13, h *= 0x5bd1e995u, h ^= h >> 15;
  return h;
}
}  // namespace

double noise3(V3 p) {  // value noise 0..1
  int x = int(std::floor(p.x)), y = int(std::floor(p.y)), z = int(std::floor(p.z));
  double fx = p.x - x, fy = p.y - y, fz = p.z - z;
  auto s = [](double t) { return t * t * (3 - 2 * t); };
  fx = s(fx), fy = s(fy), fz = s(fz);
  auto v = [&](int i, int j, int k) { return (hash3(x + i, y + j, z + k) & 0xffff) / 65535.0; };
  double a = v(0, 0, 0) + (v(1, 0, 0) - v(0, 0, 0)) * fx, b = v(0, 1, 0) + (v(1, 1, 0) - v(0, 1, 0)) * fx;
  double c = v(0, 0, 1) + (v(1, 0, 1) - v(0, 0, 1)) * fx, e = v(0, 1, 1) + (v(1, 1, 1) - v(0, 1, 1)) * fx;
  double ab = a + (b - a) * fy, ce = c + (e - c) * fy;
  return ab + (ce - ab) * fz;
}

double segment_distance(const Segment& p, V3 q) {
  V3 ab = p.b - p.a;
  double l2 = dot(ab, ab), t = l2 > 0 ? std::clamp(dot(q - p.a, ab) / l2, 0.0, 1.0) : 0;
  V3 d = q - (p.a + ab * t);
  if (p.aspect != 1) {
    V3 s = p.side - (l2 > 0 ? ab * (dot(p.side, ab) / l2) : V3{});
    double sl = len(s);
    if (sl > 1e-9) {
      s = s * (1 / sl);
      double along = dot(d, s);
      d = d - s * (along * (1 - 1 / p.aspect));
    }
  }
  double r = len(d) - (p.ra + (p.rb - p.ra) * t);
  if (p.lump > 0) r -= p.lump * (noise3(q * (1 / p.grain)) * 2 - 1);
  return r;
}

Surface surface_nets(const std::vector<Segment>& parts, double cell, double blend) {
  const double h = cell, k = std::max(blend, 1e-4);
  // Bounds of every segment.
  V3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
  for (const Segment& p : parts) {
    double r = std::max(p.ra, p.rb) * std::max(1.0, p.aspect) + p.lump + k;
    for (V3 e : {p.a, p.b}) {
      lo = {std::min(lo.x, e.x - r), std::min(lo.y, e.y - r), std::min(lo.z, e.z - r)};
      hi = {std::max(hi.x, e.x + r), std::max(hi.y, e.y + r), std::max(hi.z, e.z + r)};
    }
  }
  lo = lo - V3{2 * h, 2 * h, 2 * h}, hi = hi + V3{2 * h, 2 * h, 2 * h};
  const int nx = int(std::ceil((hi.x - lo.x) / h)) + 1, ny = int(std::ceil((hi.y - lo.y) / h)) + 1, nz = int(std::ceil((hi.z - lo.z) / h)) + 1;
  auto id = [&](int x, int y, int z) { return (size_t(z) * ny + y) * nx + x; };
  auto at = [&](double x, double y, double z) { return V3{lo.x + x * h, lo.y + y * h, lo.z + z * h}; };
  std::vector<float> field(size_t(nx) * ny * nz, 1e9f);
  for (const Segment& p : parts) {
    double r = std::max(p.ra, p.rb) * std::max(1.0, p.aspect) + p.lump + k * 1.5;
    V3 a{std::min(p.a.x, p.b.x) - r, std::min(p.a.y, p.b.y) - r, std::min(p.a.z, p.b.z) - r};
    V3 b{std::max(p.a.x, p.b.x) + r, std::max(p.a.y, p.b.y) + r, std::max(p.a.z, p.b.z) + r};
    int x0 = std::max(0, int((a.x - lo.x) / h)), x1 = std::min(nx - 1, int((b.x - lo.x) / h) + 1);
    int y0 = std::max(0, int((a.y - lo.y) / h)), y1 = std::min(ny - 1, int((b.y - lo.y) / h) + 1);
    int z0 = std::max(0, int((a.z - lo.z) / h)), z1 = std::min(nz - 1, int((b.z - lo.z) / h) + 1);
    for (int z = z0; z <= z1; ++z)
      for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
          float& f = field[id(x, y, z)];
          f = float(smin(f, segment_distance(p, at(x, y, z)), k));
        }
  }
  return surface_of(field, nx, ny, nz, lo, h);
}

Surface surface_of(const std::vector<float>& field, int nx, int ny, int nz, V3 lo, double h) {
  auto id = [&](int x, int y, int z) { return (size_t(z) * ny + y) * nx + x; };
  auto at = [&](double x, double y, double z) { return V3{lo.x + x * h, lo.y + y * h, lo.z + z * h}; };
  // Surface nets: one vertex per cell the surface passes through.
  Surface out;
  std::vector<int> vid(size_t(nx) * ny * nz, -1);
  std::vector<V3>& verts = out.verts;
  for (int z = 0; z + 1 < nz; ++z)
    for (int y = 0; y + 1 < ny; ++y)
      for (int x = 0; x + 1 < nx; ++x) {
        float c[8];
        int inside = 0;
        for (int i = 0; i < 8; ++i) c[i] = field[id(x + (i & 1), y + (i >> 1 & 1), z + (i >> 2))], inside += c[i] < 0;
        if (inside == 0 || inside == 8) continue;
        V3 sum;
        int count = 0;
        static const int edges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
        for (auto& e : edges) {
          float a = c[e[0]], b = c[e[1]];
          if ((a < 0) == (b < 0)) continue;
          double t = a / (a - b);
          V3 pa{double(e[0] & 1), double(e[0] >> 1 & 1), double(e[0] >> 2)}, pb{double(e[1] & 1), double(e[1] >> 1 & 1), double(e[1] >> 2)};
          sum = sum + pa + (pb - pa) * t, ++count;
        }
        sum = sum * (1.0 / count);
        vid[id(x, y, z)] = int(verts.size());
        verts.push_back(at(x + sum.x, y + sum.y, z + sum.z));
      }
  // Faces across every edge with a sign change, wound to face outwards.
  std::vector<uint32_t>& tris = out.tris;
  auto quad = [&](int a, int b, int c, int e, bool flip) {
    if (a < 0 || b < 0 || c < 0 || e < 0) return;
    if (flip) std::swap(b, e);
    tris.insert(tris.end(), {uint32_t(a), uint32_t(b), uint32_t(c), uint32_t(a), uint32_t(c), uint32_t(e)});
  };
  for (int z = 1; z + 1 < nz; ++z)
    for (int y = 1; y + 1 < ny; ++y)
      for (int x = 1; x + 1 < nx; ++x) {
        bool in = field[id(x, y, z)] < 0;
        if (in != (field[id(x + 1, y, z)] < 0))  // x edge: cells around it in (y, z)
          quad(vid[id(x, y - 1, z - 1)], vid[id(x, y, z - 1)], vid[id(x, y, z)], vid[id(x, y - 1, z)], !in);
        if (in != (field[id(x, y + 1, z)] < 0))  // y edge: cells in (z, x)
          quad(vid[id(x - 1, y, z - 1)], vid[id(x - 1, y, z)], vid[id(x, y, z)], vid[id(x, y, z - 1)], !in);
        if (in != (field[id(x, y, z + 1)] < 0))  // z edge: cells in (x, y)
          quad(vid[id(x - 1, y - 1, z)], vid[id(x, y - 1, z)], vid[id(x, y, z)], vid[id(x - 1, y, z)], !in);
      }
  return out;
}

}  // namespace tessera
