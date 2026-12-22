// What hangs from a body and flies behind it: manes, tails, hair and cloth.
// Points with mass, held apart or together by links, some of them pinned to a
// joint of a moving body, the rest pulled by their weight and by the air that
// passes them.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "tessera/kernel/scene.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera::body {

// Where a mesh stands: its origin and its turn about the upright.
struct Stance {
  double x = 0, y = 0, z = 0, yaw = 0;
  V3 point(V3 local) const;
};

// A point of a mesh's rest shape carried by one of its joints in a pose.
V3 carried(const Skin& skin, const Pose& pose, int joint, V3 rest);
// The joint of a name, -1 when there is none.
int joint_of(const Skin& skin, const std::string& name);
// Where the joints are in the rest pose.
std::vector<V3> rest_joints(const Skin& skin);

class Drape {
 public:
  // A lock of hair: `count` points from a joint along `dir`, `length` long.
  // It tapers from `width` metres across. `stiff` 0..1 keeps its shape.
  void lock(int owner, int joint, V3 root, V3 dir, double length, int count, double width, double stiff, const float color[3]);
  // A strip of cloth `wide` metres across and `length` long, hanging from the
  // two ends of its upper edge.
  void cloth(int owner, int joint, V3 root, V3 across, V3 dir, double wide, double length, int rows, const float color[3]);
  // Parts of the body that nothing may pass through: balls about joints.
  void guard(int owner, int joint, V3 centre, double radius);

  // Moves everything on by dt. `poses` and `stances` are those of the owners
  // now; `wind` is the velocity of the air in m/s.
  void step(double dt, const std::vector<const Skin*>& skins, const std::vector<Pose>& poses, const std::vector<Stance>& stances, V3 wind);
  void clear();
  bool empty() const { return points_.empty(); }
  // Ribbons for the locks and sheets for the cloth, both sides seen.
  Mesh mesh(const std::string& name) const;

 private:
  struct Point {
    V3 at, before, rest;  // rest: offset from the pin in the joint's frame
    int owner = 0, joint = -1;
    bool pinned = false;
    float air = 1;  // how much the air takes it with it
  };
  struct Link {
    int a, b;
    float length;
    float keep;  // 1 holds the length fully
  };
  struct Ribbon {
    std::vector<int> points;
    double width;
    float color[3];
  };
  struct Sheet {
    int first, rows;
    float color[3];
  };
  struct Guard {
    int owner, joint;
    V3 centre;
    double radius;
  };
  std::vector<Point> points_;
  std::vector<Link> links_;
  std::vector<Ribbon> ribbons_;
  std::vector<Sheet> sheets_;
  std::vector<Guard> guards_;
  bool placed_ = false;
  double time_ = 0;
};

}  // namespace tessera::body
