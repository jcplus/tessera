// Joint tables: each archetype's joints and their degrees of freedom.
//
// Every degree of freedom is a rotation (or, for the free root, a
// translation) about a fixed anatomical axis of its joint, measured in
// degrees from the archetype's default pose, which is the zero position of
// every joint. A degree of freedom carries:
//   range      [min, max] physiological limits; null when not yet set, which
//              locks it at zero (the free root has no limits);
//   comfort    the relaxed angle, or null;
//   stiffness  a constant passive stiffness in stiffness_units (N*m/rad, per
//              spinal segment), or null; a degree of freedom whose stiffness
//              changes with the pose is null here and covered by passive terms.
// Passive terms give elastic energy as a function of the pose, angles in
// radians: "exp" E = scale * exp(sum(weights[dof] * angle) + bias), which may
// span several degrees of freedom (a muscle crossing two joints); "torque"
// E = -value * angle. Torque is -dE/dangle and stiffness d2E/dangle2, so both
// change with the pose and the stiffness matrix stays symmetric.
// Couplings tie one degree of freedom to another: follower = ratio * leader,
// summed over every coupling with the same follower.
//
// Sided joints are listed once in the data and expanded here into "_l" and
// "_r" copies; both sides use the same numbers and sign convention, so the
// same values give a mirrored pose.
#pragma once

#include <string>

#include "tessera/kernel/json.hpp"

namespace tessera::body {

// The validated, expanded table of an archetype ("biped"). Throws Error for an
// archetype without a table or a table that breaks its own rules.
const Json& joint_table(const std::string& archetype);

// Passive mechanics at a pose ({"knee_r.flexion": 30, ...} in degrees, missing
// degrees of freedom at 0): per degree of freedom its stiffness (constant or
// from the passive terms), the passive torque where terms define it, the
// off-diagonal stiffness between degrees of freedom that share a term, and the
// names still without a stiffness. Throws Error for an unknown name, a
// non-number, an angle outside the range or a locked degree of freedom away from 0.
Json passive_state(const std::string& archetype, const Json& pose);

}  // namespace tessera::body
