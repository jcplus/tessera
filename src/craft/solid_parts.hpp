// Closed parts of a craft and what is left of them once they are joined.
#pragma once

#include <vector>

#include "tessera/kernel/shape.hpp"

namespace tessera::craft {

using Ring = std::vector<V3>;

struct Part {
  Surface shape;             // closed
  std::vector<int> regions;  // one to a triangle
};

// Rings of equal length joined into a closed skin with flat ends. regions[k]
// is what lies between ring k and the next.
struct Loft {
  std::vector<Ring> rings;
  std::vector<int> regions;
  void add(Ring r, int region);  // `region` lies between the last ring and this one
  void add(const std::vector<Ring>& list, int region);
  Part part() const;
};
// Rings with `steps` for each one given, eased from one to the next.
std::vector<Ring> eased(const std::vector<Ring>& rings, int steps);

// Corners of triangles, three by three, with normals: the outside of all parts.
struct Corner {
  V3 at, normal;
  int region;
};
std::vector<Corner> joined(const std::vector<Part>& parts, double crease);

}  // namespace tessera::craft
