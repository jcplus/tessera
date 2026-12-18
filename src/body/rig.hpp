// Internal: skeleton, shape primitives and motion for the body builder.
#pragma once

#include <cmath>
#include <string>
#include <vector>

#include "tessera/body/body.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera::body {

inline V3 mirror(V3 a) { return {-a.x, a.y, a.z}; }

struct Q {
  double x = 0, y = 0, z = 0, w = 1;
};
inline Q axis_angle(V3 axis, double a) {
  V3 u = unit(axis);
  double s = std::sin(a / 2);
  return {u.x * s, u.y * s, u.z * s, std::cos(a / 2)};
}
inline Q operator*(Q a, Q b) {
  return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
          a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
// Rotations about the model axes: +X is the creature's left, +Y up, +Z ahead.
// A positive pitch swings a bone that points down backwards and one that
// points ahead downwards.
inline Q pitch(double a) { return axis_angle({1, 0, 0}, a); }
inline Q yaw(double a) { return axis_angle({0, 1, 0}, a); }
inline Q roll(double a) { return axis_angle({0, 0, 1}, a); }

struct Bone {
  std::string name;
  int parent = -1;
  V3 head;  // joint position in the rest pose
};

// A shape segment owned by one bone, with the body region it colours.
struct Prim : Segment {
  int bone = 0;
  std::string region = "base";
  // Colours only the part behind a plane: points p with dot(p - cut_at, cut_n) < 0.
  V3 cut_at, cut_n;
  bool cut = false;
};
// A painted spot on the surface (eyes, nose).
struct Decal {
  V3 at;
  double r;
  std::string region;
};

struct Rig {
  std::vector<Bone> bones;
  std::vector<Prim> prims;
  std::vector<Decal> decals;
  double blend = .03;   // smooth-union radius in metres
  double cell = .03;    // surface sampling step in metres
  double belly_y = -1e9;  // below this height a down-facing base region turns to belly
  V3 axis_from{0, 0, -1}, axis_to{0, 0, 1};  // body axis for stripes

  int add(const std::string& name, int parent, V3 head) {
    bones.push_back({name, parent, head});
    return int(bones.size() - 1);
  }
  int find(const std::string& name) const {
    for (size_t i = 0; i < bones.size(); ++i)
      if (bones[i].name == name) return int(i);
    return -1;
  }
  void prim(int bone, V3 a, V3 b, double ra, double rb, const std::string& region) {
    Prim p;
    p.bone = bone, p.a = a, p.b = b, p.ra = ra, p.rb = rb, p.region = region;
    prims.push_back(p);
  }
  void plate(int bone, V3 a, V3 b, double ta, double tb, V3 side, double aspect, const std::string& region) {
    prim(bone, a, b, ta, tb, region);
    prims.back().side = side, prims.back().aspect = aspect;
  }
};

// Joint rotations and a root offset for one moment of a clip.
struct Frame {
  std::vector<Q> rot;
  V3 root;
};
struct ClipSpec {
  std::string name;
  double duration;
};

// One archetype: its parameters and regions, its skeleton and shape, and
// its motion.
struct Kind {
  Archetype spec;
  Rig (*rig)(const Design&);
  std::vector<ClipSpec> (*clips)(const Design&, const Rig&);
  // phase 0..1 through the clip
  Frame (*motion)(const Design&, const Rig&, const std::string& clip, double phase);
};
const Kind& kind(const std::string& type);

const Kind& biped_kind();
const Kind& quadruped_kind();
const Kind& winged_kind();
const Kind& finned_kind();

// Surface, weights and colours around a rig.
Mesh grow(const Design& d, const Rig& rig);

constexpr double kTau = 6.283185307179586;

}  // namespace tessera::body
