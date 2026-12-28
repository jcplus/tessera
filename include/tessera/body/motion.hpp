// How a body moves: poses found from plain numbers about the body, the way it
// goes at a speed, and what its skin does in a clip.
#pragma once

#include <string>

#include "tessera/body/body.hpp"

namespace tessera::body {

// Which clip a biped goes in at a speed and how far one loop of it takes the
// body. Moved on by `stride` metres a loop, a foot that is down stays where
// it is.
struct Going {
  std::string clip = "idle";
  double stride = 0;
};
Going going_of(const Design& d, double speed);

// The soles of a biped: how long and wide, how far each is from the middle
// and where the middle of one comes down ahead of the body in a clip that goes
// (0 for others: where it stands). The left one comes down as the clip
// begins, the right one half a loop later.
struct Soles {
  double length = 0, width = 0, apart = 0, ahead = 0;
};
Soles soles_of(const Design& d, const std::string& clip);

// A pose from numbers about the body. `ask`:
//   angles  {degree of freedom: degrees} as the joint table names them; they
//           are kept. Angles of the back count towards the part they are in.
//   reach   {hand_l|hand_r|foot_l|foot_r: [x, y, z]} metres from the ground
//           between the feet, +x to the left, +z ahead: where the middle of
//           the palm or the ankle has to be
//   palm    {hand_l|hand_r: [x, y, z]} which way the palm faces
//   grip    {hand_l|hand_r: 0..1} how far the fingers close
//   held    {hand_l|hand_r: radius} a bar of that radius across the palm, which
//           the fingers close on
//   pelvis  [x, y, z] metres from where it is standing
// Feet stay where they stand unless they are told otherwise. What is not
// given comes as near to standing at ease as the rest allows. The report has
// the angles, how far each part missed, how far limbs are within each other,
// how many fingers touch, and where the bars are.
struct Posed {
  Clip clip;  // "pose", one frame
  Json report;
};
Posed pose(const Design& d, const Json& ask);

// What the skin of a biped does over a clip, measured on the skin itself:
//   slide    metres the sole moves on the ground while it bears
//   sunk     metres the lowest place lies under the ground at worst
//   afloat   metres the lowest place lies above the ground at worst
//   through  metres one limb goes into another or into the trunk at worst
//   where    which goes into which; when: at what share of the loop; along:
//            how far down the limb, 1 the elbow or knee, 2 the wrist or ankle
// `stride` is how far a loop takes the body, 0 for one that stays.
Json check(const Design& d, const Skin& skin, int clip, double stride);

}  // namespace tessera::body
