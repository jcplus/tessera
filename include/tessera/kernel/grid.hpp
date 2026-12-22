// Grid geometry shared by engines: areas, paths, walk masks, path search.
#pragma once

#include <cmath>
#include <algorithm>
#include <cstdint>
#include <vector>

#include "tessera/kernel/context.hpp"
#include "tessera/kernel/math.hpp"

namespace tessera {

std::vector<Vec2> read_path(const Json& j);  // [[x,z],...] or [{x,z},...]
// Cells inside a closed polygon; d is the distance to the nearest edge.
struct Area {
  int x, z, k;
  double d;
};
std::vector<Area> fill_polygon(int n, const std::vector<Vec2>& path);
// Cells within r of a polyline; d is r minus the distance to the line.
std::vector<Area> fill_band(int n, const std::vector<Vec2>& path, double r);
// A region argument: {"circle":{x,z,r}} or {"path":[[x,z],...]} (closed), or
// with "radius" a band along the path.
std::vector<Area> read_area(int n, const Json& args, double default_radius);
std::vector<Vec2> circle_path(double x, double z, double r, int segments = 40);
Json op_spec(const char* summary, Json params);
// What an engine leaves in the shared state. `outputs` maps each name to
//   kind   channel | rows (a list of lists) | list (of objects) | object
//   for    engines (another engine has to read it) | host | internal
//   holds  what stands in each place and its unit: a list for channels and
//          rows, by key for the others; keys that are not always there end in ?
//   range  [least, most] of every value of a channel, null for no bound
//   when   what brings it up to date
// They become the head of "writes"; `also` names what it changes of others.
void declare(Json& d, const char* outputs, const std::vector<std::string>& also = {});

// Walkable grid shared by navigation and moving agents: water deeper than
// max_depth, building footprints and stones too high to step over are blocked.
std::vector<uint8_t> walk_mask(Context& ctx, double max_depth);
// A* with an octile heuristic; to < 0 explores everything reachable.
// Returns the predecessor of each cell, -1 where unreached.
std::vector<int> grid_search(const Context& ctx, const std::vector<uint8_t>& blocked, int from, int to, double max_step,
                             bool diagonal, double slope_cost);
// Cells from start to goal; empty when the goal was not reached.
std::vector<int> trace_path(const std::vector<int>& prev, int from, int to);
// Value of the "hour" field of the weather record, or fallback without one.
double world_hour(const Context& ctx, double fallback = 12);

// Value of a grid at a place, on the two triangles each cell is drawn with.
inline double surface(const float* f, int n, double x, double z) {
  x = clamp(x, 0, n - 1.00001);
  z = clamp(z, 0, n - 1.00001);
  int i = int(x) + int(z) * n;
  double u = x - std::floor(x), v = z - std::floor(z);
  return u + v <= 1 ? f[i] * (1 - u - v) + f[i + 1] * u + f[i + n] * v
                    : f[i + n + 1] * (u + v - 1) + f[i + 1] * (1 - v) + f[i + n] * (1 - u);
}

}  // namespace tessera
