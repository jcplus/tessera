// White water: where a moving front, a blocked stream or the tip of a wave
// draws air in, and how the foam drifts and fades after that.
#pragma once
// ALL_AT_ONCE: no cell of the loop that follows reads what another one of it writes.
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wpass-failed"  // it stays a plain loop where that cannot be had
#define ALL_AT_ONCE _Pragma("clang loop vectorize(assume_safety) interleave(enable)")
#define INLINE_THIS __attribute__((always_inline))
#define INLINE_ALWAYS INLINE_THIS static inline
#elif defined(__GNUC__)
#define ALL_AT_ONCE _Pragma("GCC ivdep")
#define INLINE_THIS __attribute__((always_inline))
#define INLINE_ALWAYS INLINE_THIS static inline
#else
#define ALL_AT_ONCE
#define INLINE_THIS
#define INLINE_ALWAYS static inline
#endif


#include <vector>

#include "tessera/kernel.hpp"

namespace tessera::hydro {

struct Pair {
  float x = 0, z = 0;  // the edge to the east and the edge to the south
};

// foam holds two values for each cell: foam on the surface, 0..1 and above
// where it lies thick, and the air still mixed into the water below.
// Returns false when there is none left.
bool whiten(int n, const float* ground, const float* depth, const Pair* flow, double gravity, double dt, std::vector<float>& foam);

// Where a lip goes over, for the spray it throws.
struct Lip {
  double x, y, z, vx, vy, vz;  // m, m/s
  double rate;                 // m3/s it lets fall
};
// A front too steep to stand throws its crest forward over the hollow of its
// face. The flow has one level for each place, so the lip is given as a shift
// of the surface: four values a cell, metres in x, up and in z, the last left
// alone. Cells under a hull are left out.
void curl(int n, const float* ground, const float* depth, const std::vector<float>& hull, double gravity, std::vector<float>& shift, std::vector<Lip>& lips);

// Takes out of a surface what lies within bodies, cut along their sides.
void part(Mesh& m, const std::vector<Solid>& bodies);

}  // namespace tessera::hydro
