// Poses of rigged meshes: sampling motion clips and linear blend skinning.
#include <array>
#include <cmath>

#include "tessera/kernel/scene.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera {

int Skin::clip(const std::string& name) const {
  for (size_t i = 0; i < clips.size(); ++i)
    if (clips[i].name == name) return int(i);
  return -1;
}

std::vector<float> Skin::mix(const Json& weights) const {
  if (weights.is_null()) return {};
  if (!weights.is_object()) throw Error("face must be an object of weights, 0..1 each");
  std::vector<float> out(morphs.size(), 0.f);
  bool any = false;
  for (const auto& [name, w] : weights.members()) {
    size_t i = 0;
    while (i < morphs.size() && morphs[i].name != name) ++i;
    if (i == morphs.size()) throw Error("no face movement '" + name + "' for this body");
    if (!w.is_number() || !(w.number() >= 0 && w.number() <= 1)) throw Error("face movement '" + name + "' must be 0..1");
    out[i] = float(w.number()), any |= out[i] > 0;
  }
  if (!any) out.clear();
  return out;
}

namespace {
void nlerp(const float* a, const float* b, float t, float* out) {
  float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], s = d < 0 ? -1.f : 1.f, l = 0;
  for (int i = 0; i < 4; ++i) out[i] = a[i] * (1 - t) + b[i] * s * t, l += out[i] * out[i];
  l = std::sqrt(l);
  for (int i = 0; i < 4; ++i) out[i] = l > 0 ? out[i] / l : (i == 3);
}
// Column-major matrix from rotation q and translation t.
void compose(const float* q, const float* t, float* m) {
  float x = q[0], y = q[1], z = q[2], w = q[3];
  m[0] = 1 - 2 * (y * y + z * z), m[1] = 2 * (x * y + z * w), m[2] = 2 * (x * z - y * w), m[3] = 0;
  m[4] = 2 * (x * y - z * w), m[5] = 1 - 2 * (x * x + z * z), m[6] = 2 * (y * z + x * w), m[7] = 0;
  m[8] = 2 * (x * z + y * w), m[9] = 2 * (y * z - x * w), m[10] = 1 - 2 * (x * x + y * y), m[11] = 0;
  m[12] = t[0], m[13] = t[1], m[14] = t[2], m[15] = 1;
}
void multiply(const float* a, const float* b, float* out) {
  for (int c = 0; c < 4; ++c)
    for (int r = 0; r < 4; ++r) {
      float s = 0;
      for (int k = 0; k < 4; ++k) s += a[k * 4 + r] * b[c * 4 + k];
      out[c * 4 + r] = s;
    }
}
void rebuild_world(const Skin& skin, Pose& p) {
  const size_t n = skin.joints.size();
  p.world.assign(n * 16, 0.f);
  for (size_t j = 0; j < n; ++j) {
    const Joint& jt = skin.joints[j];
    float off[3] = {jt.offset[0], jt.offset[1], jt.offset[2]};
    if (j == 0)
      for (int k = 0; k < 3; ++k) off[k] += p.root[k];
    float local[16];
    compose(&p.local[j * 4], off, local);
    if (jt.parent < 0) std::copy(local, local + 16, &p.world[j * 16]);
    else multiply(&p.world[size_t(jt.parent) * 16], local, &p.world[j * 16]);
  }
}

// Turns, x y z w, for the legs.
using Turn = std::array<double, 4>;
Turn then(const Turn& a, const Turn& b) {  // b first
  return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1], a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
          a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3], a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}
Turn undo(const Turn& q) { return {-q[0], -q[1], -q[2], q[3]}; }
Turn about(V3 axis, double angle) {
  const V3 u = unit(axis) * std::sin(angle / 2);
  return {u.x, u.y, u.z, std::cos(angle / 2)};
}
Turn from_to(V3 a, V3 b) {
  a = unit(a), b = unit(b);
  const V3 c = cross(a, b);
  const double w = 1 + dot(a, b), l = std::sqrt(dot(c, c) + w * w);
  return l < 1e-9 ? Turn{1, 0, 0, 0} : Turn{c.x / l, c.y / l, c.z / l, w / l};
}
}  // namespace

Pose pose_of(const Skin& skin, int clip, double time) {
  const size_t n = skin.joints.size();
  Pose p;
  p.local.assign(n * 4, 0.f);
  for (size_t j = 0; j < n; ++j) p.local[j * 4 + 3] = 1;
  if (clip >= 0 && size_t(clip) < skin.clips.size()) {
    const Clip& c = skin.clips[size_t(clip)];
    if (c.frames > 0 && c.rotations.size() == size_t(c.frames) * n * 4) {
      double f = std::fmod(time / std::max(1e-6f, c.duration), 1.0);
      if (f < 0) f += 1;
      double at = f * c.frames;
      int f0 = int(at) % c.frames, f1 = (f0 + 1) % c.frames;
      float t = float(at - std::floor(at));
      for (size_t j = 0; j < n; ++j) nlerp(&c.rotations[(size_t(f0) * n + j) * 4], &c.rotations[(size_t(f1) * n + j) * 4], t, &p.local[j * 4]);
      if (c.root.size() == size_t(c.frames) * 3)
        for (int k = 0; k < 3; ++k) p.root[k] = c.root[size_t(f0) * 3 + k] * (1 - t) + c.root[size_t(f1) * 3 + k] * t;
    }
  }
  rebuild_world(skin, p);
  return p;
}

void solve_foot_ik(const Skin& skin, Pose& pose, float foot_l, float foot_r) {
  if (std::fabs(foot_l) < 1e-4f && std::fabs(foot_r) < 1e-4f) return;
  const size_t n = skin.joints.size();
  if (pose.world.size() != n * 16 || pose.local.size() != n * 4) return;
  auto find_joint = [&](const char* name) -> int {
    for (size_t i = 0; i < n; ++i)
      if (skin.joints[i].name == name) return int(i);
    return -1;
  };
  const int tl = find_joint("thigh_l"), sl = find_joint("shin_l"), fl = find_joint("foot_l");
  const int tr = find_joint("thigh_r"), sr = find_joint("shin_r"), fr = find_joint("foot_r");
  if (tl < 0 || sl < 0 || fl < 0 || tr < 0 || sr < 0 || fr < 0) return;

  // Drop the pelvis to keep the lower foot within reach, plus a small knee-softening margin on slopes.
  const float low = std::min(foot_l, foot_r), diff = std::fabs(foot_l - foot_r);
  const float drop = std::min(0.f, low) - std::min(.04f, diff * .08f);
  pose.root[1] += drop;
  rebuild_world(skin, pose);

  const auto at = [&](int j) { return V3{pose.world[size_t(j) * 16 + 12], pose.world[size_t(j) * 16 + 13], pose.world[size_t(j) * 16 + 14]}; };
  const auto local = [&](int j) { return Turn{pose.local[size_t(j) * 4], pose.local[size_t(j) * 4 + 1], pose.local[size_t(j) * 4 + 2], pose.local[size_t(j) * 4 + 3]}; };
  const auto world = [&](int j) {
    Turn q = local(j);
    for (int k = skin.joints[size_t(j)].parent; k >= 0; k = skin.joints[size_t(k)].parent) q = then(local(k), q);
    return q;
  };
  // The ankle goes as much higher as the ground is; the foot stays turned as
  // the clip has it, and the knee bends the way it does already.
  auto solve_leg = [&](int jh, int jk, int ja, float foot_off) {
    const V3 hip = at(jh), knee = at(jk), ankle = at(ja), to = ankle + V3{0, foot_off - drop, 0};
    const double a = len(knee - hip), b = len(ankle - knee);
    if (a < 1e-4 || b < 1e-4) return;
    const Turn thigh = world(jh), shin = world(jk), foot = world(ja), above = then(thigh, undo(local(jh)));
    const V3 ahead{pose.world[size_t(jh) * 16], pose.world[size_t(jh) * 16 + 1], pose.world[size_t(jh) * 16 + 2]};
    V3 hinge = cross(knee - hip, ankle - knee);
    if (len(hinge) < .02 * a * b || dot(hinge, ahead) < 0) hinge = ahead;  // nearly straight: the axis of the knee
    const double far = clamp(len(to - hip), std::fabs(a - b) + .02, (a + b) * .998);
    const double bend = std::acos(clamp((far * far - a * a - b * b) / (2 * a * b), -1, 1));
    const double now = std::acos(clamp(dot(knee - hip, ankle - knee) / (a * b), -1, 1));
    const Turn more = about(hinge, bend - now);
    const auto spin = [](const Turn& q, V3 v) {
      const V3 u{q[0], q[1], q[2]}, t = cross(u, v) * 2;
      return v + t * q[3] + cross(u, t);
    };
    const Turn swing = from_to(knee + spin(more, ankle - knee) - hip, to - hip);
    const Turn thigh_to = then(swing, thigh), shin_to = then(swing, then(more, shin));
    const auto set = [&](int j, const Turn& parent, const Turn& whole) {
      const Turn q = then(undo(parent), whole);
      for (size_t k = 0; k < 4; ++k) pose.local[size_t(j) * 4 + k] = float(q[k]);
    };
    set(jh, above, thigh_to), set(jk, thigh_to, shin_to), set(ja, shin_to, foot);
  };

  solve_leg(tl, sl, fl, foot_l);
  solve_leg(tr, sr, fr, foot_r);
  for (size_t j = 0; j < n; ++j) {
    const Joint& jt = skin.joints[j];
    if (jt.driver < 0) continue;
    const float* q = &pose.local[size_t(jt.driver) * 4];
    const float a = 2 * std::atan2(q[0] * jt.axis[0] + q[1] * jt.axis[1] + q[2] * jt.axis[2], q[3]);
    const float h = std::remainder(a, 6.2831853f) * jt.share * .5f;
    for (int k = 0; k < 3; ++k) pose.local[j * 4 + size_t(k)] = jt.axis[k] * std::sin(h);
    pose.local[j * 4 + 3] = std::cos(h);
  }
  rebuild_world(skin, pose);
}

void posed(const Mesh& m, const Pose& pose, std::vector<float>& positions, std::vector<float>& normals, const std::vector<float>* mix) {
  positions = m.positions, normals = m.normals;
  if (!m.skin) return;
  const Skin& s = *m.skin;
  const size_t n = s.joints.size(), verts = m.positions.size() / 3;
  if (s.joint_ids.size() != verts * 4 || pose.world.size() != n * 16) return;
  // Bind positions: the rest pose world origin of every joint.
  std::vector<float> bind(n * 3, 0.f);
  for (size_t j = 0; j < n; ++j) {
    const Joint& jt = s.joints[j];
    for (int k = 0; k < 3; ++k) bind[j * 3 + k] = jt.offset[k] + (jt.parent >= 0 ? bind[size_t(jt.parent) * 3 + k] : 0);
  }
  bool has_n = m.normals.size() == m.positions.size();
  std::vector<float> from, facing;
  if (mix && mix->size() == s.morphs.size() && !mix->empty()) {
    from = m.positions, facing = m.normals;
    for (size_t k = 0; k < mix->size(); ++k) {
      const float w = (*mix)[k], a = 4 * w * (1 - w);
      if (w <= 0) continue;
      const Morph& h = s.morphs[k];
      for (size_t i = 0; i < h.at.size(); ++i)
        for (size_t c = 0; c < 3; ++c) {
          from[h.at[i] * 3 + c] += w * h.move[i * 3 + c] + (h.arc.empty() ? 0 : a * h.arc[i * 3 + c]);
          if (has_n) facing[h.at[i] * 3 + c] += w * h.turn[i * 3 + c];
        }
    }
  }
  const std::vector<float>&P = from.empty() ? m.positions : from, &N = facing.empty() ? m.normals : facing;
  for (size_t v = 0; v < verts; ++v) {
    float p[3] = {0, 0, 0}, q[3] = {0, 0, 0};
    for (int i = 0; i < 4; ++i) {
      float w = s.weights[v * 4 + i];
      if (w <= 0) continue;
      size_t j = s.joint_ids[v * 4 + i];
      const float* M = &pose.world[j * 16];
      float x = P[v * 3] - bind[j * 3], y = P[v * 3 + 1] - bind[j * 3 + 1], z = P[v * 3 + 2] - bind[j * 3 + 2];
      for (int r = 0; r < 3; ++r) p[r] += w * (M[r] * x + M[4 + r] * y + M[8 + r] * z + M[12 + r]);
      if (has_n)
        for (int r = 0; r < 3; ++r) q[r] += w * (M[r] * N[v * 3] + M[4 + r] * N[v * 3 + 1] + M[8 + r] * N[v * 3 + 2]);
    }
    for (int r = 0; r < 3; ++r) positions[v * 3 + r] = p[r];
    if (has_n) {
      float l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
      for (int r = 0; r < 3; ++r) normals[v * 3 + r] = l > 0 ? q[r] / l : 0;
    }
  }
}

}  // namespace tessera
