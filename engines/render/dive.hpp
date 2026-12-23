// The picture as an eye under water sees it. Works on the finished picture and
// the distance of what each pixel shows, so it is one for CPU and GPU.
#pragma once

#include <vector>

#include "around.hpp"
#include "tessera/kernel.hpp"

namespace tessera::render {

class Dive {
 public:
  struct Lit {
    float sun[3], sun_color[3], sky[3];
  };
  struct View {
    const double *eye, *look, *side, *rise;  // as for clouds
    int w, h;
  };
  // Whether the eye is under water, and how deep.
  Dive(const Context& ctx, const double eye[3], bool possible = true);
  double depth() const { return depth_; }
  // `far`: metres along `look` to what each pixel shows. `shown`: rgb in linear light.
  void over(const View& v, const Lit& lit, const Around& around, const std::vector<float>& far, std::vector<float>& shown) const;

 private:
  double depth_ = 0;
  int n_ = 0;
  std::vector<float> top_, slope_, bed_, foam_;  // height of the water, its slope along x and z, height of the ground, foam
  double at(const std::vector<float>& f, int comps, int c, double x, double z) const;
};

}  // namespace tessera::render
