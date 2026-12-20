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
// The same from a field sampled on a grid, x running fastest: negative inside.
// `lo` is the place of the first sample and `cell` the step between samples.
Surface surface_of(const std::vector<float>& field, int nx, int ny, int nz, V3 lo, double cell);

// Simplifies a surface to at most `triangles`, spending them where it bends.
// It keeps its topology and its faces' directions, so it can end with a few
// more than asked for. An open surface says which vertices lie on its border
// in `border`: kPinned ones stay, kSliding ones lie on a straight line between
// others and may go. Afterwards `border` describes the vertices left.
enum : uint8_t { kInside = 0, kSliding = 1, kPinned = 2 };
void reduce(Surface& s, size_t triangles, std::vector<uint8_t>* border = nullptr);

// Normals that stay sharp where faces meet at more than the angle whose
// cosine is `crease`. Vertices there are split: `source` names the original.
struct Shaded {
  std::vector<uint32_t> source, tris;
  std::vector<V3> normals;
};
Shaded shade(const Surface& s, double crease);

}  // namespace tessera
