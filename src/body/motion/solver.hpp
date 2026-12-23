// Internal: the pose solver. A body is a list of degrees of freedom about
// anatomical axes (ranges from the joint table); a pose is one angle for each.
// Goals say where parts have to be or which way they have to face; the solver
// finds the angles that meet them, within range, clear of the rest of the
// body, and otherwise as near as can be to the pose it is given to keep to.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../human.hpp"

namespace tessera::body {

struct Dof {
  std::string name;  // "knee_l.flexion", as in the joint table
  int bone = 0;
  enum Kind { kSwing, kTwist, kSlide } kind = kSwing;
  V3 axis;            // in the standing pose
  double lo = 0, hi = 0;
  double rest = 0;    // the angle as the body stands
  double stiff = 1;   // how unwilling it is to leave the pose to keep to
  double span() const { return hi - lo; }
};

struct Goal {
  enum Kind { kAt, kTurn, kFace } kind = kAt;
  int bone = 0;
  V3 local;        // kAt: a place on the body as it stands, from the head of the bone; kFace: a direction
  V3 to;           // where it has to be, or which way it has to face
  Q turn;          // kTurn: how the bone is turned from the standing pose
  double weight = 1;
  std::string name;
};

struct Placed {
  std::vector<Q> rot, world;  // of each bone, from the standing pose
  std::vector<V3> at;         // of its head
};

// Something round and hard, from a to b.
struct Bar {
  V3 a, b;
  double r = 0;
};

class Mover {
 public:
  explicit Mover(const Design& d);
  using Pose = std::vector<double>;  // radians or metres, one for each degree of freedom

  const std::vector<Dof>& dofs() const { return dofs_; }
  int dof(const std::string& name) const;  // -1 when there is none
  int bone(const std::string& name) const;
  // The degree of freedom a joint of the table belongs to: its own, or that
  // of the part of the back it is in.
  int dof_of_joint(const std::string& name) const;
  const Pose& standing() const { return stand_; }
  // Where the head of a bone is as the body stands.
  V3 home(int bone) const { return home_[size_t(bone)]; }
  double size() const { return size_; }
  double leg() const { return leg_; }  // hip to ground
  const Human& human() const { return *human_; }

  Placed place(const Pose& x) const;
  Frame frame(const Pose& x) const;
  V3 point(const Placed& p, int bone, V3 local) const { return p.at[size_t(bone)] + turn(p.world[size_t(bone)], local); }
  // The skin as the body is posed, coarse.
  void skin(const Placed& p, std::vector<V3>& at, std::vector<V3>& out, int but = 0) const;  // but: leaves a limb out

  struct Ask {
    std::vector<Goal> goals;
    std::vector<char> free;  // which may move; empty: all but the fingers and the root
    bool clear = true;       // limbs keep out of each other and of the trunk
    double floor = -1e9;     // and hands above this height
    int rounds = 16;
  };
  // Starts from x and keeps to `keep`. Returns the worst miss of a goal, metres or radians.
  double solve(Pose& x, const Pose& keep, const Ask& ask) const;
  double miss(const Placed& p, const Goal& g) const;
  // How far limbs are within each other or the trunk, by the solver's reckoning.
  double inside(const Pose& x) const;

  // How much further out from the side an arm has to be held, all else as it
  // is, for nothing of it to be within the trunk or a leg.
  double spread(const Pose& x, int side) const;

  // The hand: fingers bend by `grip` (0 straight .. 1 as far as they go) until
  // they meet the palm or the bar (given from the head of the hand as it
  // stands); then the thumb closes over them. Returns how many fingers touch.
  int close(Pose& x, int side, double grip, const Bar* bar) const;

  // Places on the foot as it stands, from the head of its bone (heel, ball)
  // and of the toe (tip); the middle of the palm and which way it faces, from
  // the head of the hand.
  struct Foot {
    V3 heel, ball, tip;
  };
  Foot foot[2];
  V3 palm[2], palm_out[2];
  // The front of the thigh: how far the skin is from the bone.
  double thigh_thick = .07;

 private:
  std::shared_ptr<const Human> human_;
  std::vector<Dof> dofs_;
  std::vector<std::vector<int>> of_;  // degrees of freedom of each bone
  std::vector<V3> home_, long_;
  std::vector<std::vector<char>> under_;  // under_[b][a]: bone a is b or above it
  Pose stand_;
  double size_ = 1, leg_ = .9;
  struct Ball {
    int bone, limb;  // limb: 1, 2 arms, 3, 4 legs
    V3 local;
    double r;
    double slack[3] = {0, 0, 0};  // how far it is in already as the body stands: trunk, legs, arms
  };
  std::vector<Ball> balls_;
  std::vector<int> limb_;  // of each place of the coarse skin; 0 trunk, -1 none
  struct Tie {
    int follower, leader;
    double ratio;
  };
  std::vector<Tie> ties_;

  V3 axis_in_world(const Placed& p, const Pose& x, int dof) const;
  struct Hit {
    int ball, place;
    V3 n;
    double deep;  // below 0 when it is only near
    int with;     // trunk, legs, arms
  };
  void hits(const Placed& p, std::vector<Hit>& out, bool measure, int only = 0) const;  // only: of one limb
};

// Kept for each design.
std::shared_ptr<const Mover> mover_of(const Design& d);

// The clips the solver makes: whether it is one of them, and its frame.
std::vector<ClipSpec> moving_clips(const Design& d);
const std::vector<Frame>* moving_frames(const Design& d, const std::string& clip);

}  // namespace tessera::body
