// Landscapes shaped by rivers, and the flow of water over a height field.
#pragma once

#include <cstdint>
#include <vector>

#include "tessera/kernel.hpp"

namespace tessera::terrain {

// Where water goes from every cell. Hollows spill over their lowest rim, so
// every cell drains to an outlet.
struct Flow {
  std::vector<int> order;     // downstream cells before the ones that feed them
  std::vector<int> receiver;  // next cell downstream; itself at an outlet
  std::vector<float> area;    // square metres draining through the cell
};
// `outlet` marks cells where water leaves; `inflow` adds area from outside.
Flow route_flow(int n, double cell, const std::vector<float>& h, const std::vector<uint8_t>& outlet, const std::vector<float>* inflow = nullptr);
// Every cell on the rim of the map is an outlet.
// Cells on the border where water leaves: all but those it comes in through.
std::vector<uint8_t> rim(int n, const std::vector<float>* inflow = nullptr);
// Raises hollows until they drain along the flow.
void fill_hollows(std::vector<float>& h, const Flow& flow, int n, double cell);

// A kind of landscape: what the rivers work against.
struct Landform {
  const char* name;
  double amplitude;  // metres above and below the middle
  double scale;      // size of the blocks that rise faster or slower
  int octaves;
  bool ridged;
  double concavity;  // how fast rivers flatten downstream
  double talus;      // steepest slope that stands, rise per metre
  double hillslope;  // metres from a crest over which soil creep rounds the land
  double valley;     // valley floor width per square root of the area drained
};
const Landform* landform(const std::string& name);

struct ReliefOptions {
  uint32_t seed = 1;
  double amplitude, scale;
  int octaves;
  bool ridged;
  double ribs = 0;  // 0..1: how far frost and falling rock have cut the steep faces
  double gullies = 0;  // 0..1: how far running water has cut the slopes
  char sea = 0;  // n, s, e or w: the side the sea is on; i: all around; 0: none
};
// Gullies down the slopes of land as it stands, `share` of their full depth.
// `where`: 0..1 for every cell, or everywhere.
void cut_gullies(std::vector<float>& h, int n, const GullyForm& form, double share, const std::vector<float>* where = nullptr);
// Heights of a map cut out of a region twice its size, so that rivers enter
// it already grown. Without sea the middle of the range is 0; with it the
// waterline is. `inflow` receives, along the border, the area beyond the map that
// drains in through each cell; 0 where nothing does.
std::vector<float> river_relief(int n, const Landform& form, const ReliefOptions& o, std::vector<float>& inflow);

}  // namespace tessera::terrain
