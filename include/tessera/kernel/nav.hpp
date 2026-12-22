// Shared navigation: mover-typed traversal costs, A*, flow fields, and local avoidance.
#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "tessera/kernel/context.hpp"
#include "tessera/kernel/math.hpp"

namespace tessera::nav {

// Traversal parameters for one mover archetype.
struct Mover {
  const char* id;
  double max_step;      // highest climb between adjacent cells, metres
  double max_depth;     // deepest wadeable water, metres
  double road_mult;     // cost multiplier on roads and bridges (< 1 prefers roads)
  double offroad_mult;  // cost multiplier on open ground
  double sand_mult;     // cost multiplier on loose sand
  double slope_cost;    // extra cost per metre climbed
  double wade_cost;     // extra cost per metre of water depth
  double radius;        // personal body radius, metres
};

// Known mover archetypes: foot, hoof, paw, wader.
const Mover* mover_of(const std::string& id);
std::vector<std::string> mover_ids();

// Per-cell traversal cost grid. cost[k] <= 0 means blocked.
struct CostField {
  int n = 0;
  double min_cost = 1;
  double max_step = 1e9;  // highest climb between adjacent cells, metres
  std::vector<uint8_t> blocked;
  std::vector<float> cost;
  std::vector<float> level;   // height walked on: the ground, or the deck of a bridge
  std::vector<uint8_t> deck;  // 1 where a bridge carries the cell

  bool passable(int x, int z) const {
    return x >= 0 && z >= 0 && x < n && z < n && !blocked[size_t(z) * n + x];
  }
  bool passable_at(double x, double z) const {
    if (x < 0 || z < 0 || x > n - 1 || z > n - 1) return false;
    return !blocked[size_t(std::lround(z)) * n + size_t(std::lround(x))];
  }
  // Whether the height between two neighbouring cells can be climbed. A deck is
  // one continuous surface, so its own slope never stops anyone.
  bool climbable(size_t from, size_t to, double step) const {
    return (deck[from] && deck[to]) || std::fabs(level[to] - level[from]) <= step;
  }
  // Whether a body at (x, z) can move to (nx, nz), a short way off.
  bool can_move(double x, double z, double nx, double nz) const {
    if (!passable_at(nx, nz)) return false;
    if (!passable_at(x, z)) return true;  // the way out of a blocked cell is open
    const size_t from = size_t(std::lround(z)) * n + size_t(std::lround(x)), to = size_t(std::lround(nz)) * n + size_t(std::lround(nx));
    return from == to || climbable(from, to, max_step);
  }
};

// Height underfoot at (x, z): the deck where a bridge crosses, else the ground.
double walk_height(const Context& ctx, double x, double z);

// Builds a traversal cost field for `mover`. Optional overrides when >= 0.
CostField build_cost(Context& ctx, const Mover& mover, double max_depth_override = -1);

// Nearest passable cell to (x, z), searching outwards up to `max_radius` cells.
bool nearest_free(const CostField& field, double x, double z, double& ox, double& oz, int max_radius = 24);

// Cost-weighted A* search; to < 0 explores all reachable cells.
// Returns predecessor cell index per cell (-1 when unreached).
std::vector<int> search_cost(const CostField& field, int from, int to, double max_step, bool diagonal,
                             double slope_cost);

// Shared flow field towards a single goal cell.
struct FlowField {
  int n = 0;
  int goal = -1;
  std::vector<float> dist;   // cost-to-go (1e30 when unreachable)
  std::vector<float> dir_x;  // unit desired direction x, along the cheapest route
  std::vector<float> dir_z;  // unit desired direction z

  bool valid() const { return n > 0 && goal >= 0 && dist.size() == size_t(n) * n; }
};

FlowField build_flow(const CostField& field, int goal, double max_step, double slope_cost);
// Samples the desired unit heading at continuous (x, z); returns false when unreachable.
bool sample_flow(const FlowField& flow, double x, double z, double& dx, double& dz);

// Reciprocal velocity avoidance (ORCA) with Weidmann density-speed modulation.
struct Agent {
  double x = 0, z = 0;
  double vx = 0, vz = 0;
  double pref_x = 0, pref_z = 0;
  double radius = 0.28;
  double max_speed = 1.35;
  bool active = true;
  double y = 0;     // underfoot
  double dash = 0;  // m/s it can make to get out of the way of what does not steer
};

// Something that keeps to its own way, as a disc or, when long, several.
struct Rover {
  double x = 0, z = 0, vx = 0, vz = 0, radius = 0;
  double low = 0, high = 0;  // from where to where it reaches up, m
};
// Bodies that roll or slide over the land, and with `herds` the larger animals.
std::vector<Rover> rovers(const Context& ctx, bool herds);
// Changes when a body on land comes to rest, or is moved from where it lay, so
// that a field made before is out of date.
uint64_t lying(const Context& ctx);

// Computes collision-free velocities (written to agent.vx/vz) and integrates
// positions with non-penetration projection against both peers and blocked cells.
// Rovers do not give way: agents alone get out of theirs.
void avoid(std::vector<Agent>& agents, double dt, const CostField* field = nullptr, double time_horizon = 2.5,
           const std::vector<Rover>& others = {});

// Empirical pedestrian speed multiplier from local density (agents per m^2).
double density_speed_factor(double density);

}  // namespace tessera::nav
