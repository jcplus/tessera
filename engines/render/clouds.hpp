// The cloud layer of weather.state as a volume.
//
// A square tile of cloud, repeated over the sky, is kept as voxels: how dense,
// how much cloud lies towards the sun and overhead, and how far the next cloud
// is. Rays of the view march through it at a fraction of the picture's size;
// the voxels give the light and the way past empty air, so a ray only works
// where cloud is. The same cloud shades the ground.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "tessera/kernel.hpp"

namespace tessera::render {

// What a march needs to know, laid out alike for CPU and GPU.
struct Air {
  float eye[4], look[4], side[4], rise[4];  // side and rise reach the rims of the picture
  float sun[4];    // and the share of the height from which on the cloud is ice
  float sun_color[4], sky[4], ground[4];
  float tile[4];   // drift x and z, side length, height of the base: metres
  float form[4];   // thickness in metres, extinction per metre, erosion, metres to a tile of detail
  float grid[4];   // voxels across, voxels up, samples of detail across, most steps
  float view[4];   // width and height marched, metres to a haze of 1/e
  float flash[4];  // lightning: x, y, z and how bright
};

class Clouds {
 public:
  // Takes the cloud from weather.state; voxels are rebuilt only when the kind
  // of cloud, its cover or the sun has changed.
  void prepare(const Context& ctx, const float sun[3], const float sun_color[3], const float sky[3], const float ground[3]);
  bool on() const { return on_; }

  // Marches one ray for every `scale` x `scale` block of a w x h picture that
  // shows sky (coverage in the 4th value of rgba below 1) and lays the cloud
  // over `behind`, the sky in linear light, three values a pixel.
  struct View {
    const double *eye, *look, *side, *rise;
    int w, h, scale;
  };
  size_t over(const View& view, const std::vector<float>& rgba, std::vector<float>& behind, bool gpu, bool reuse = false) const;

  // Share of the sun that reaches the ground, over a square window in the
  // plane of the cloud base.
  struct Shade {
    float window[4] = {0, 0, 1, 0};  // least x and z, metres per sample, samples across (0: no clouds)
    float slant[4] = {0, 0, 0, 0};   // height of the base; x and z travelled towards the sun per metre of height
    std::vector<float> light{1};
    float at(const float* p) const;
  };
  Shade shade(const double lo[3], const double hi[3]) const;

  // Whether the sun gets between the clouds to a point under them, 1: freely;
  // less the mean over the sky. Coarse: from the voxels alone.
  double beam(double x, double y, double z) const;
  double base() const { return air_.tile[3]; }

 private:
  bool on_ = false;
  Air air_{};
  std::string shape_, lit_;
  std::vector<float> dense_;
  std::vector<float> beams_;  // what gets through under each column
  double beams_mean_ = 0;
  std::vector<uint8_t> clear_;
  std::vector<uint32_t> cells_;  // dense, sun, overhead, clear: a byte each
  mutable std::shared_ptr<gpu::Buffer> sent_;  // cells_ on the device, once asked for
  mutable std::vector<float> prev_seen_;
  mutable std::vector<uint8_t> prev_valid_;
  mutable Air prev_air_{};
  mutable std::string prev_lit_;
  mutable int prev_w_ = 0, prev_h_ = 0;
  mutable bool prev_gpu_ = false;
  mutable uint32_t frame_ = 0;
  void build(const std::string& type, double cover, uint32_t seed, double toward);
  void light();
};

}  // namespace tessera::render
