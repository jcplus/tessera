// The skin of a body: one closed surface grown around the shape segments
// (smooth union of tapered segments, extracted with surface nets), flat
// shaded for a low-poly look, with skin weights from the distance to each
// bone's segments and colours per body region.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>

#include "rig.hpp"

namespace tessera::body {

std::vector<Joint> joints_of(const Rig& rig) {
  std::vector<Joint> out;
  for (const Bone& b : rig.bones) {
    Joint j;
    j.name = b.name, j.parent = b.parent;
    V3 off = b.parent >= 0 ? b.head - rig.bones[size_t(b.parent)].head : b.head;
    j.offset[0] = float(off.x), j.offset[1] = float(off.y), j.offset[2] = float(off.z);
    out.push_back(j);
  }
  return out;
}

Mesh grow(const Design& d, const Rig& rig) {
  const double h = rig.cell, k = std::max(rig.blend, 1e-4);
  std::vector<Segment> parts(rig.prims.begin(), rig.prims.end());
  Surface surf = surface_nets(parts, h, k);
  const std::vector<V3>& verts = surf.verts;
  const std::vector<uint32_t>& tris = surf.tris;

  // Skin weights per shared vertex: closeness to the nearest bone and to its
  // neighbours in the skeleton, so a leg never pulls on the other leg.
  const size_t nb = rig.bones.size();
  std::vector<std::vector<int>> near(nb);
  for (size_t b = 0; b < nb; ++b) {
    near[b].push_back(int(b));
    if (rig.bones[b].parent >= 0) near[b].push_back(rig.bones[b].parent);
    for (size_t c = 0; c < nb; ++c)
      if (rig.bones[c].parent == int(b)) near[b].push_back(int(c));
  }
  std::vector<uint16_t> jid(verts.size() * 4, 0);
  std::vector<float> jw(verts.size() * 4, 0.f);
  std::vector<double> dist(nb);
  const double fall = std::max(k, h) * .8;
  for (size_t v = 0; v < verts.size(); ++v) {
    std::fill(dist.begin(), dist.end(), 1e9);
    double reach = 1e9;
    int first = 0;
    for (const Prim& p : rig.prims) {
      double s = segment_distance(p, verts[v]);
      if (s < dist[size_t(p.bone)]) dist[size_t(p.bone)] = s;
      if (s < reach) reach = s, first = p.bone;
    }
    std::vector<std::pair<double, int>> w;
    for (int b : near[size_t(first)]) {
      if (dist[size_t(b)] > 1e8) continue;
      double x = std::exp(-(dist[size_t(b)] - reach) / fall);
      if (x > .03) w.push_back({x, b});
    }
    std::sort(w.begin(), w.end(), [](auto& a, auto& b) { return a.first > b.first; });
    w.resize(std::min<size_t>(4, w.size()));
    double total = 0;
    for (auto& e : w) total += e.first;
    for (size_t i = 0; i < w.size(); ++i) jid[v * 4 + i] = uint16_t(w[i].second), jw[v * 4 + i] = float(w[i].first / total);
  }

  // Region colour per face, from the nearest segment, decals and pattern.
  auto rgb = [](uint32_t c, float out[3]) {
    for (int i = 0; i < 3; ++i) out[i] = float(std::pow(((c >> (16 - 8 * i)) & 255) / 255.0, 2.2));
  };
  V3 axis = rig.axis_to - rig.axis_from;
  double axis_len = std::max(1e-6, len(axis));
  Mesh m;
  auto skin = std::make_shared<Skin>();
  for (size_t t = 0; t + 2 < tris.size(); t += 3) {
    V3 a = verts[tris[t]], b = verts[tris[t + 1]], c = verts[tris[t + 2]];
    V3 n = cross(b - a, c - a);
    if (len(n) < 1e-12) continue;
    n = unit(n);
    V3 mid = (a + b + c) * (1.0 / 3);
    std::string region = "base";
    double best = 1e9;
    for (const Prim& p : rig.prims) {
      if (p.cut && dot(mid - p.cut_at, p.cut_n) > 0) continue;
      double s = segment_distance(p, mid);
      if (s < best) best = s, region = p.region;
    }
    for (const Decal& e : rig.decals)
      if (len(mid - e.at) < e.r) region = e.region;
    if (region == "base") {
      double along = dot(mid - rig.axis_from, axis) / (axis_len * axis_len);
      if (d.pattern == "stripes" && std::sin(along * 38 + mid.y * 6 / axis_len) > .45) region = "accent";
      else if (d.pattern == "spots" && noise3(mid * (14 / axis_len)) > .68) region = "accent";
      else if (d.pattern == "patches" && noise3(mid * (4 / axis_len)) > .58) region = "accent";
      if (n.y < -.35 && mid.y < rig.belly_y) region = "belly";
    }
    float col[3];
    rgb(d.color(region), col);
    for (int i = 0; i < 3; ++i) {
      uint32_t src = tris[t + i];
      V3 p = verts[src];
      m.indices.push_back(uint32_t(m.positions.size() / 3));
      m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)});
      m.normals.insert(m.normals.end(), {float(n.x), float(n.y), float(n.z)});
      m.colors.insert(m.colors.end(), col, col + 3);
      skin->joint_ids.insert(skin->joint_ids.end(), &jid[src * 4], &jid[src * 4] + 4);
      skin->weights.insert(skin->weights.end(), &jw[src * 4], &jw[src * 4] + 4);
    }
  }
  skin->joints = joints_of(rig);
  m.skin = skin;
  return m;
}

}  // namespace tessera::body
