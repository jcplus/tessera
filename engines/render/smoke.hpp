// Smoke and flames of the scene, laid over the finished picture.
//
// What light reaches each cell is worked out once on the CPU; then a ray for
// every pixel that looks into a box goes through it up to the first thing
// that stands in the way.
#pragma once

#include <string>
#include <vector>

#include "tessera/kernel.hpp"

namespace tessera::render {

class Smoke {
 public:
  struct View {
    const double *eye, *look, *side, *rise;  // side and rise reach the rims of the picture
    bool parallel;
    int w, h;
  };
  struct Lit {
    float sun[3], sun_color[3], sky[3], ground[3];
    double day;  // 1 in daylight, 0 at night: flames outshine the dark
  };
  // Colour and share of the air between the eye and a point, by channel.
  struct Veil {
    float color[3], share[3];
  };
  // Distance at which the view is blocked, w x h, along the middle of the view.
  using Depth = std::vector<float>;

  // Rays cast, 0 when nothing is in view.
  template <class Air, class See>
  size_t over(const std::vector<Volume>& volumes, const View& view, const Lit& lit, Air&& air, See&& see, std::vector<float>& picture, bool gpu) const {
    size_t rays = 0;
    Depth depth;
    for (const Volume* v : order(volumes, view)) {
      const auto pixels = covered(*v, view);
      if (pixels.empty()) continue;
      if (depth.empty()) depth = see();
      const float mid[3] = {v->at[0] + v->n[0] * v->cell / 2, v->at[1] + v->n[1] * v->cell / 2, v->at[2] + v->n[2] * v->cell / 2};
      rays += draw(*v, view, lit, air(mid), depth, pixels, picture, gpu);
    }
    return rays;
  }

 private:
  static std::vector<const Volume*> order(const std::vector<Volume>& volumes, const View& view);
  static std::vector<uint32_t> covered(const Volume& v, const View& view);
  static std::vector<float> lighten(const Volume& v, const Lit& lit);
  static size_t draw(const Volume& v, const View& view, const Lit& lit, const Veil& veil, const Depth& depth, const std::vector<uint32_t>& pixels, std::vector<float>& picture, bool gpu);
};

}  // namespace tessera::render
