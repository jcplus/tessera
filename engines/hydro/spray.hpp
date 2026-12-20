// Hydro engine: water that leaves the ground, as particles in a box of air.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "tessera/kernel.hpp"

namespace tessera::hydro {

// A fall: water that leaves a lip as a sheet and drops.
struct Fall {
  double x = 0, y = 0, z = 0;  // middle of the lip, metres
  double direction = 0;        // radians in map axes
  double speed = 2;            // m/s over the lip
  double rate = 2;             // m3/s
  double width = 2;            // metres across
  double viscosity = 1e-6;     // m2/s; water 1e-6, lava about 0.4
  double cell = .15;           // metres
  int most = 262144;           // particles at most
  Json save() const;
  static Fall load(const Json& j);
};

class Spray {
 public:
  Spray(const Context& ctx, const Fall& fall, bool gpu, uint32_t seed);
  // Advances the particles; what joins the flow is added to `depth`, and
  // the air it brings down to `foam` (two to a cell) when there is one.
  void run(const Context& ctx, std::vector<float>& depth, float* foam, double seconds);
  // The water in the air as a surface.
  void draw(Scene& scene, const std::string& name) const;

  struct Summary {
    int particles = 0, most = 0, nodes[3] = {0, 0, 0}, steps = 0, blocks = 0, box_blocks = 0;
    double cell = 0, at[3] = {0, 0, 0}, in_air = 0, joined = 0, lost = 0, seconds = 0, wall = 0, fastest = 0;
    std::string device = "cpu";
  };
  Summary summary() const;

 private:
  struct Table {
    std::vector<uint8_t> own;
    std::shared_ptr<gpu::Buffer> shared;
    void make(size_t bytes, bool gpu);
    void* data() { return shared ? shared->data : own.data(); }
    const void* data() const { return shared ? shared->data : own.data(); }
  };
  Fall fall_;
  bool gpu_;
  uint32_t seed_;
  int n_[3] = {0, 0, 0};
  double at_[3] = {0, 0, 0};  // where node 0 stands, metres
  double dx_, volume_;        // metres; m3 of water a particle carries
  double owed_ = 0;           // particles still to let out
  double gone_ = 0, wall_ = 0, fastest_ = 0, joined_ = 0, lost_ = 0;
  int steps_ = 0, live_ = 0, high_ = 0, nb_[3] = {0, 0, 0}, blocks_ = 0;
  double worked_ = 0;
  std::vector<int> free_;
  Table law_, parts_, sums_, nodes_, columns_, joins_, list_;

  size_t count() const { return size_t(n_[0]) * n_[1] * n_[2]; }
  float* parts() { return static_cast<float*>(parts_.data()); }
  const float* parts() const { return static_cast<const float*>(parts_.data()); }
  void let_out(double seconds);
  void steps(int count);
  void mark();
  void take_stock();
};

}  // namespace tessera::hydro
