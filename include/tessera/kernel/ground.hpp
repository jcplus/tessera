// The ground as it is drawn, shared by the engines that draw parts of it.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "tessera/kernel/context.hpp"

namespace tessera {

// Metres by which bare rock departs from the height field at every grid
// point (stone.face), 0 where roads and buildings stand. Empty without any.
std::vector<float> face_relief(const Context& ctx);
// Whether a cell is drawn as a rock face instead of plain ground.
inline bool is_face(const std::vector<float>& relief, int n, int x, int z) {
  if (relief.empty() || x < 0 || z < 0 || x + 1 >= n || z + 1 >= n) return false;
  const size_t k = size_t(z) * n + x;
  return relief[k] > 0 || relief[k + 1] > 0 || relief[k + n] > 0 || relief[k + n + 1] > 0;
}
// Linear colour of turf seen from above; dry 0 green .. 1 straw.
void turf_colour(double x, double z, double dry, double out[3]);
// Flowers stand in drifts: their share about a place against the mean, 0..2,
// and their colour there.
double turf_bloom(double x, double z, double out[3]);
// Every grid sample as a vertex with its normal and colour: soil, cover,
// turf, sand, what roads shed, wet banks and snow. Steep ground looks barren unless
// `level` asks for the colours it would have lying flat. Needs terrain.height.
Mesh ground_mesh(const Context& ctx, bool level = false);

// Coats that paint the ground and their colours.
const std::map<std::string, uint32_t>& soils();
// Whether the cell that holds a point is bare land that snow can be seen on:
// no road, building, rock face or water.
bool open_ground(const Context& ctx, int x, int z);
// Snow on open ground at a point, metres; 0 elsewhere.
double snow_at(const Context& ctx, double x, double z);
// How far a foot goes down into snow of that depth: it packs what is under it
// to a bit more than twice as dense, and deep snow bears it in the end.
double sink_in(double snow);
// What the wind has made of deep snow, from terrain.drifts: long ramps towards
// it, steep faces in the lee, ledges worn into what is hard. `form` is that at
// its fullest, metres about nought; `drift_at` how the surface departs from
// terrain.height here, but for what trees do to it.
double drift_form(double x, double z, double toward);
double drift_share(const Context& ctx, double snow);
double drift_at(const Context& ctx, double x, double z);
// Where a foot comes to stand on open ground: down in the snow that lies there.
double tread_height(const Context& ctx, double x, double z);
// What somebody at a height treads on: water | wood | paved | snow | rock | sand | grass | earth.
const char* underfoot(const Context& ctx, double x, double y, double z);

}  // namespace tessera
