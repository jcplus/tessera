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
inline Q inverse(Q q) { return {-q.x, -q.y, -q.z, q.w}; }
inline V3 turn(Q q, V3 v) {
  const V3 u{q.x, q.y, q.z}, t = cross(u, v) * 2;
  return v + t * q.w + cross(u, t);
}
// The shortest turn that takes one direction to another.
inline Q between(V3 a, V3 b) {
  a = unit(a), b = unit(b);
  const double c = dot(a, b);
  if (c < -.9999) return axis_angle(std::fabs(a.x) < .8 ? cross(a, {1, 0, 0}) : cross(a, {0, 1, 0}), 3.141592653589793);
  const V3 v = cross(a, b);
  Q q{v.x, v.y, v.z, 1 + c};
  const double l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  return {q.x / l, q.y / l, q.z / l, q.w / l};
}
// The part of a turn that is about an axis.
inline Q twist_of(Q q, V3 axis, double share) {
  const double a = 2 * std::atan2(q.x * axis.x + q.y * axis.y + q.z * axis.z, q.w);
  return axis_angle(axis, std::remainder(a, 6.283185307179586) * share);
}
// Part of the way from one turn to another, the short way round.
inline Q toward(Q a, Q b, double t) {
  const double s = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0 ? -t : t, r = 1 - t;
  const Q q{a.x * r + b.x * s, a.y * r + b.y * s, a.z * r + b.z * s, a.w * r + b.w * s};
  const double l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  return {q.x / l, q.y / l, q.z / l, q.w / l};
}
inline Q pitch(double a) { return axis_angle({1, 0, 0}, a); }
inline Q yaw(double a) { return axis_angle({0, 1, 0}, a); }
inline Q roll(double a) { return axis_angle({0, 0, 1}, a); }

struct Bone {
  std::string name;
  int parent = -1;
  V3 head;  // joint position in the rest pose
  // How the bone is turned from the rest pose when standing at ease: motions
  // are told from there.
  Q stance;
  // A helper takes `share` of the turn of bone `driver` about `axis`.
  int driver = -1;
  double share = 0;
  V3 axis{0, 1, 0};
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
  int frames = 16;
};

// One archetype: its parameters and regions, its skeleton and shape, and
// its motion.
struct Kind {
  Archetype spec;
  Rig (*rig)(const Design&);
  std::vector<ClipSpec> (*clips)(const Design&, const Rig&);
  // phase 0..1 through the clip
  Frame (*motion)(const Design&, const Rig&, const std::string& clip, double phase);
  // Its skin at a level of detail, 0 the finest; none: grown around the rig.
  Mesh (*skin)(const Design&, int level) = nullptr;
  // The machinery in it, if it has any, on the same joints.
  Mesh (*works)(const Design&, int level) = nullptr;
};
const Kind& kind(const std::string& type);

const Kind& biped_kind();
const Kind& quadruped_kind();
const Kind& equine_kind();
const Kind& winged_kind();
const Kind& finned_kind();
const Kind& larva_kind();
const Kind& medusa_kind();
const Kind& cetacean_kind();
const Kind& roe_kind();
const Kind& hexapod_kind();
Pace hexapod_pace(const Design& d, double speed);

// A clip of one moment.
Clip still(const Rig& rig, const Frame& f, const std::string& name);

// The skeleton of a rig as a skin holds it.
std::vector<Joint> joints_of(const Rig& rig);
// Surface, weights and colours around a rig.
Mesh grow(const Design& d, const Rig& rig);

constexpr double kTau = 6.283185307179586;

}  // namespace tessera::body
