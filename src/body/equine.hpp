// Internal: the parametric horse. A standard horse is stretched bone by bone
// to the measures of a design; its gaits are made by planting its hooves.
#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "human.hpp"

namespace tessera::body {

// One stretch of recorded motion: turns of all joints in every frame.
struct Take {
  int frames = 0;
  std::vector<V3> root;
  std::vector<Q> turn;  // frames x joints
};

struct Horse {
  Rig rig;
  std::array<std::vector<Point>, 3> points;  // near, middle, crowd; all share the first ones
  std::array<std::vector<Tri>, 3> tris;
  double size = 1;  // against the standard horse
  std::array<V3, 4> toe;  // tip of each hoof on the ground: left hind, right hind, left fore, right fore
  std::vector<V3> crest, crest_out;  // middle of the neck from the withers to the poll, and which way is out
  V3 back, dock, brow;  // where a rider sits, where the tail hangs, between the ears
  double barrel = 0, croup = 0, neck = 0;  // half widths
};
std::shared_ptr<const Horse> horse_of(const Design& d);
const Take& canter_take();  // one stride, right hind first
const Take& jump_take();

// The gaits, each at a few lengths of stride; grazing, standing, a jump.
std::vector<ClipSpec> equine_clips(const Design& d, const Rig& rig);
Frame equine_motion(const Design& d, const Rig& rig, const std::string& clip, double phase);

Mesh saddle_up(const Design& d, const Horse& h, int level);  // skin, eyes, hooves, mane and tail

}  // namespace tessera::body
