// Organic shapes: a smooth union of tapered segments turned into one closed
// low-poly surface (surface nets). Bodies and plants grow their skin this way.
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

namespace tessera {

struct V3 {
  double x = 0, y = 0, z = 0;
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double len(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 unit(V3 a) {
  double l = len(a);
  return l > 0 ? a * (1 / l) : V3{0, 1, 0};
}

// A segment from a to b with radius ra..rb. With aspect > 1 the section is
// stretched along `side` into a plate (wings, fins, leaves): ra, rb are then
// half the thickness. `lump` roughens the surface by up to that many metres
// with noise of feature size `grain`.
struct Segment {
  V3 a, b;
  double ra = .1, rb = .1;
  V3 side{0, 1, 0};
  double aspect = 1;
  double lump = 0, grain = 1;
};
double segment_distance(const Segment& s, V3 p);
double noise3(V3 p);  // smooth value noise in 0..1

struct Surface {
  std::vector<V3> verts;        // shared vertices
  std::vector<uint32_t> tris;   // wound outwards
};
// `cell` is the sampling step, `blend` the smooth-union radius (metres).
Surface surface_nets(const std::vector<Segment>& parts, double cell, double blend);

// Simplifies a closed surface to at most `triangles`, spending them where it
// bends. It stays closed and keeps its faces' directions, so it can end with
// a few more than asked for.
void reduce(Surface& s, size_t triangles);

}  // namespace tessera
