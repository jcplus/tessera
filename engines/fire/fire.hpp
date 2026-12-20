// Fire engine: private declarations.
#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "tessera/kernel.hpp"

namespace tessera::fire {

constexpr double kGravity = 9.81;
// Heat that a cubic metre of outdoor air takes up, kJ per kelvin, and its
// temperature: together the kJ in a cubic metre at heat 1.
constexpr double kHolds = 1.2 * 1.005, kAir = 293, kFull = kHolds * kAir;
constexpr double kRises = .7;        // share of a fire's heat that goes up with the gas; the rest is radiated
constexpr double kWood = 17000;      // kJ in a kg of wood
constexpr double kDims = 8.7;        // m2 of shadow from a gram of smoke
constexpr double kHottest = .73;     // heat of a flame: 797 K above the air

// Metres over which a fire of so many kW acts; what a grid has to resolve.
double breadth(double kw);

// One kind of fire.
struct Kind {
  const char* id;
  double kw, radius;    // rate of heat, and how far from the middle it burns
  double smoke;         // grams from a kg of wood
  double albedo;        // how much of the light smoke meets it sends on
  bool flames;          // false: the wood smoulders out of sight, only gas comes out
  double fine;          // cells to the breadth of the fire; 0 for the fixed size below
  double cell;          // metres, when the size is fixed
  double draught;       // m/s
};
extern const std::vector<Kind> kKinds;
const Kind& kind_of(const std::string& id);

// Where heat and smoke come from: points that share it evenly.
using Points = std::vector<std::array<double, 3>>;
// Over a disc, and up to `heaped` metres higher towards its middle.
Points disc(double x, double y, double z, double r, double heaped, int count, uint32_t seed);
// Evenly over the area of triangles, three corners each.
Points over_surface(const std::vector<std::array<double, 9>>& triangles, int count, uint32_t seed);

// What one fire lets in, by the second.
struct Feed {
  double kw = 0;        // heat of the fuel that comes out
  double warm = 0;      // kW of heat in gas that has burnt already
  double smoke = 0;     // g/s that comes with that gas
  double burn_smoke = 0;  // g from a kJ burnt here
  double draught = 0;     // m/s at which that gas comes out, upwards
};
struct Wind {
  double x = 0, z = 0;  // m/s at 10 m
};

// A box of air about one fire.
class Plume {
 public:
  struct Plan {
    int n[3] = {32, 64, 32};
    double cell = .1, at[3] = {0, 0, 0};  // the least corner, metres
    double floor = 0;                      // height of it over the land
  };
  struct Reading {
    double speed[3], rise, smoke;  // m/s; kelvin above the air; g/m3
  };

  Plume(const Context& ctx, const Plan& plan, const Points& from, double kw);
  // Moves the box to another place, keeping the air in the part both cover.
  void shift(const Context& ctx, const Plan& plan, const Points& from);
  void run(const Context& ctx, double seconds, const Feed& feed, Wind wind);

  const Plan& plan() const { return plan_; }
  const float* state() const { return now().data(); }  // 8 to a cell, see flow.inl
  size_t cells() const { return size_t(plan_.n[0]) * plan_.n[1] * plan_.n[2]; }
  Reading read(double x, double y, double z) const;
  // kW burning in the box at the moment, the middle of the flames, their top
  // over the lowest, grams of smoke in the air, kJ of heat, and what is left
  // of the flow that ought not to be, 1/s.
  struct Summary {
    double kw = 0, at[3] = {0, 0, 0}, top = 0, smoke = 0, heat = 0, fastest = 0, leak = 0;
    int steps = 0;
    std::string device = "cpu";
  };
  Summary summary() const;
  Json save() const;
  void load(const Json& s);

 private:
  // A table that the device can see when there is one.
  struct Table {
    std::vector<float> own;
    std::shared_ptr<gpu::Buffer> shared;
    size_t size = 0;
    void make(size_t count, bool gpu);
    float* data() { return shared ? static_cast<float*>(shared->data) : own.data(); }
    const float* data() const { return shared ? static_cast<const float*>(shared->data) : own.data(); }
  };
  struct Level {
    int n[3];
    size_t from;
    Table about;  // as `l` of flow.inl, for either colour
    Table other;
    size_t count() const { return size_t(n[0]) * n[1] * n[2]; }
  };
  Plan plan_;
  double burns_, gone_ = 0, fastest_ = 0;
  int steps_ = 0;
  bool gpu_ = false;
  std::vector<Level> levels_;
  Table law_, a_, b_, c_, d_, let_in_, open_, press_, owed_;
  std::vector<uint32_t> sources_;  // cells, one for every point
  size_t points_ = 1;

  Table& now() { return a_; }
  const Table& now() const { return a_; }
  void lay_out(const Context& ctx, const Points& from);
  void set_law(double dt, const Feed& feed, Wind wind);
  void step_cpu(double left, double longest, const Feed& feed, Wind wind);
  void step_gpu(const Feed& feed, Wind wind, double dt);
  double next(double left) const;
};

}  // namespace tessera::fire
