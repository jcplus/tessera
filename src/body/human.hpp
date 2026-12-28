// Internal: the parametric human. `figure_of` turns what a person is (sex,
// age, height, weight) into measurements and plain factors; `shape_of` finds
// the body that has them; `dress` turns the body into a mesh.
#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "rig.hpp"

namespace tessera::body {

// What a tape or a rule reads on a body, in metres. Girths follow the outside
// of the section, as a tape does.
enum Measure {
  kNeck, kChest, kUnder, kWaist, kHip, kHead, kThigh, kKnee, kCalf, kAnkle, kArm, kForearm, kWrist,  // girths
  kStature, kCrotch, kFoot, kShoulders, kUpperArmLength, kForearmLength, kThighLength, kShinLength,
  kChestDepth, kWaistDepth, kHipDepth, kHipWidth,
  kMeasures
};
const char* measure_name(int m);

// Plain numbers for the solver; no meaning attached.
struct Figure {
  std::array<double, kMeasures> want{};   // metres
  std::array<double, kMeasures> slack{};  // how far off it may be; 0 leaves it free
  double head_tall = 0;                   // chin to crown, metres
  V3 hands{1, 1, 1};                      // size against the rest of the body
  double eyes = 1;
  // The features of the face against those of the sex and age: size of eyes,
  // nose and mouth, breadth of the jaw, length of the chin; metres of cheek.
  double nose = 1, mouth = 1, jaw = 1, chin = 1, cheek = 0;
  double young = 0;                       // 1 the face of a small child, below 0 a heavier jaw and nose
  std::array<double, 6> face{};           // face modes, in standard deviations
  double bow = 0;                         // forward bend of the upper back, radians
  // Per side (left, right): bone lengths and thickness against what was solved.
  std::array<std::array<double, 2>, 4> length{{{1, 1}, {1, 1}, {1, 1}, {1, 1}}};  // upper arm, forearm, thigh, shin
  std::array<std::array<double, 2>, 4> bulk{{{1, 1}, {1, 1}, {1, 1}, {1, 1}}};
  std::array<double, 2> hand{1, 1}, foot{1, 1};
  double belly = 0;                       // metres pushed forward
};
Figure figure_of(const Design& d);
double stature_of(const Design& d);

// A vertex of a body: where it is, where it was on the standard body (paint
// and seams are laid out there), and what moves it.
struct Point {
  V3 p, n, rest;
  V3 outer, inner;       // the same place on the outer and the inner garment
  float arm = 0, leg = 0;  // along a limb: 1 at the elbow or knee, 2 at the wrist or ankle
  float eye = 0, lip = 0, ear = 0;
  std::array<uint8_t, 4> joint{};
  std::array<float, 4> weight{};
  // Where it lies among the places that move with the face, and its share of
  // each; kStill for what does not move.
  std::array<uint16_t, 3> from{0xffff, 0xffff, 0xffff};
  std::array<float, 3> share{};
};
constexpr uint16_t kStill = 0xffff;
using Tri = std::array<uint32_t, 3>;

struct Human {
	double headDrop = 0;  // metres removed between the shoulder and head pivots
  Rig rig;  // bones in the standing pose, with helpers that share out twists
  std::array<std::vector<Point>, 3> points;
  std::array<std::vector<Tri>, 3> tris;
  std::array<double, kMeasures> got{};
  // The line of the teeth's edges above and below, right to left, and the tongue.
  std::array<std::vector<Point>, 3> inner;
  std::array<std::vector<Tri>, 3> inner_tris;
  // For each place that moves with the face, what a metre along each axis of
  // the standard face comes to here.
  std::vector<std::array<V3, 3>> face;
  double scale = 1;  // against the standard body
};
// Solved once per figure and kept.
std::shared_ptr<const Human> human_of(const Design& d);

// What a face can do: names, and for each the shift of each place of
// Human::face on the standard face, metres.
struct FaceMove {
  std::string name;
  std::vector<V3> move, arc;  // `arc`: see Morph; empty for most
};
const std::vector<FaceMove>& face_moves();

Mesh dress(const Design& d, const Human& h, int level);

}  // namespace tessera::body
