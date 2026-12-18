// Poses of rigged meshes: sampling motion clips and linear blend skinning.
#include <cmath>

#include "tessera/kernel/scene.hpp"

namespace tessera {

int Skin::clip(const std::string& name) const {
  for (size_t i = 0; i < clips.size(); ++i)
    if (clips[i].name == name) return int(i);
  return -1;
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
  return p;
}

void posed(const Mesh& m, const Pose& pose, std::vector<float>& positions, std::vector<float>& normals) {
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
  for (size_t v = 0; v < verts; ++v) {
    float p[3] = {0, 0, 0}, q[3] = {0, 0, 0};
    for (int i = 0; i < 4; ++i) {
      float w = s.weights[v * 4 + i];
      if (w <= 0) continue;
      size_t j = s.joint_ids[v * 4 + i];
      const float* M = &pose.world[j * 16];
      float x = m.positions[v * 3] - bind[j * 3], y = m.positions[v * 3 + 1] - bind[j * 3 + 1], z = m.positions[v * 3 + 2] - bind[j * 3 + 2];
      for (int r = 0; r < 3; ++r) p[r] += w * (M[r] * x + M[4 + r] * y + M[8 + r] * z + M[12 + r]);
      if (has_n)
        for (int r = 0; r < 3; ++r) q[r] += w * (M[r] * m.normals[v * 3] + M[4 + r] * m.normals[v * 3 + 1] + M[8 + r] * m.normals[v * 3 + 2]);
    }
    for (int r = 0; r < 3; ++r) positions[v * 3 + r] = p[r];
    if (has_n) {
      float l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
      for (int r = 0; r < 3; ++r) normals[v * 3 + r] = l > 0 ? q[r] / l : 0;
    }
  }
}

}  // namespace tessera
