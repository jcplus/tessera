// Poses of rigged meshes: sampling motion clips and linear blend skinning.
#include <cmath>

#include "tessera/kernel/scene.hpp"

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

void set_pitch_q(float angle, float* q) {
  const float h = angle * .5f;
  q[0] = std::sin(h), q[1] = 0.f, q[2] = 0.f, q[3] = std::cos(h);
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

  // Bind-pose ankle height in model space.
  std::vector<float> bind_y(n, 0.f);
  for (size_t j = 0; j < n; ++j)
    bind_y[j] = skin.joints[j].offset[1] + (skin.joints[j].parent >= 0 ? bind_y[size_t(skin.joints[j].parent)] : 0.f);

  // Drop the pelvis to keep the lower foot within full reach, plus a small knee-softening margin on slopes.
  const float low = std::min(foot_l, foot_r);
  const float diff = std::fabs(foot_l - foot_r);
  const float drop = std::min(0.f, low) - std::min(.04f, diff * .08f);
  pose.root[1] += drop;
  rebuild_world(skin, pose);

  auto solve_leg = [&](int jh, int jk, int ja, float foot_off) {
    const float* o1 = skin.joints[size_t(jk)].offset;
    const float* o2 = skin.joints[size_t(ja)].offset;
    const float L1 = std::sqrt(o1[0] * o1[0] + o1[1] * o1[1] + o1[2] * o1[2]);
    const float L2 = std::sqrt(o2[0] * o2[0] + o2[1] * o2[1] + o2[2] * o2[2]);
    if (L1 < 1e-4f || L2 < 1e-4f) return;
    const float hy = pose.world[size_t(jh) * 16 + 13], hz = pose.world[size_t(jh) * 16 + 14];
    const float ay = pose.world[size_t(ja) * 16 + 13], az = pose.world[size_t(ja) * 16 + 14];
    const float anim_lift = std::max(0.f, (ay - drop) - bind_y[size_t(ja)]);
    const float target_y = bind_y[size_t(ja)] + foot_off + anim_lift;
    const float dy = target_y - hy, dz = az - hz;
    float D = std::sqrt(dy * dy + dz * dz);
    const float d_min = std::fabs(L1 - L2) + .02f, d_max = (L1 + L2) * .995f;
    D = std::max(d_min, std::min(d_max, D));
    const float alpha = std::atan2(dz, -dy);
    const float cos_b = std::max(-1.f, std::min(1.f, (L1 * L1 + D * D - L2 * L2) / (2.f * L1 * D)));
    const float cos_g = std::max(-1.f, std::min(1.f, (L1 * L1 + L2 * L2 - D * D) / (2.f * L1 * L2)));
    const float beta = std::acos(cos_b);
    const float knee_bend = 3.14159265f - std::acos(cos_g);
    // The bones do not hang quite straight at rest.
    const float rest1 = std::atan2(o1[2], -o1[1]), rest2 = std::atan2(o2[2], -o2[1]);
    const float thigh_pitch = rest1 - (alpha + beta);
    const float shin_pitch = knee_bend + rest2 - rest1;
    const float foot_pitch = -(thigh_pitch + shin_pitch);
    set_pitch_q(thigh_pitch, &pose.local[size_t(jh) * 4]);
    set_pitch_q(shin_pitch, &pose.local[size_t(jk) * 4]);
    set_pitch_q(foot_pitch, &pose.local[size_t(ja) * 4]);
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
