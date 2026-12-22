// The easing of short waves over deep water; see deep.inl.
#pragma once
#include <array>
#include <vector>

#include "surf.hpp"
#include "tessera/kernel/gpu.hpp"

namespace tessera::hydro {

// Wave number of waves with an angular frequency.
double wave_number(double w, double depth, double gravity);

class Deep {
 public:
  // Lays out the grids for water up to `deepest` metres; false where all of it is thin.
  bool plan(int n, double deepest);
  bool on() const { return on_; }
  // Cells where waves of a wave number come in over the border: there the easing is theirs.
  struct Gate {
    int cell;
    double still, depth;
  };
  void gates(const std::vector<Gate>& list, double k);
  // Brings the easing up to the surface as it stands.
  void solve(const float* h, const float* d, const float* walls);
  // For each cell: what it adds to the fall of the surface to the east and the south, m, and what spills there, m2/s.
  const float* told() const { return told_.data(); }
  void clear();
  // The easing now and one pass before, for saved worlds.
  std::vector<float> state() const;
  void state(const std::vector<float>& s);

  // The same on the GPU, in the buffers of the flow.
  void lend();                 // into buffers
  void take();                 // back out of them
  size_t calls() const;        // dispatches for one pass
  void solve(gpu::Batch& batch, gpu::Buffer& h, gpu::Buffer& d, gpu::Buffer& walls);
  gpu::Buffer* shared() { return told_buffer_.get(); }

 private:
  struct Level {
    int n, first, parts;  // cells along a side, where they begin, how many of the three easings it has
  };
  std::array<int, 9> law(size_t level, int colour) const;  // the numbers `l` of deep.inl
  int n_ = 0;
  bool on_ = false;
  std::vector<Level> all_;  // every grid down to a few cells
  size_t used_ = 0;         // those that the depth asks for
  size_t cells_ = 0;
  std::vector<float> bonds_, ease_, gates_, told_;
  std::shared_ptr<gpu::Program> program_;
  std::shared_ptr<gpu::Buffer> bond_buffer_, ease_buffer_, gate_buffer_, told_buffer_;
  std::vector<std::shared_ptr<gpu::Buffer>> laws_;
};

}  // namespace tessera::hydro
