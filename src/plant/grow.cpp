// From grown parts to one flat-shaded low-poly mesh.
#include <algorithm>
#include <cmath>

#include "grow.hpp"

namespace tessera::plant {

Part part(V3 a, V3 b, double ra, double rb, const std::string& region, double lump, double grain) {
  Part p;
  p.a = a, p.b = b, p.ra = ra, p.rb = rb, p.region = region, p.lump = lump, p.grain = grain;
  return p;
}

namespace {

double hash01(uint32_t x) {
  x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu, x ^= x >> 16;
  return (x & 0xffffff) / double(0xffffff);
}

struct Out {
  Mesh& m;
  const Design& d;
  void face(V3 a, V3 b, V3 c, const std::string& region, double shade) {
    V3 n = cross(b - a, c - a);
    if (len(n) < 1e-14) return;
    n = unit(n);
    uint32_t hex = d.color(region);
    float col[3];
    for (int i = 0; i < 3; ++i) col[i] = float(std::pow(((hex >> (16 - 8 * i)) & 255) / 255.0, 2.2) * shade);
    for (V3 p : {a, b, c}) {
      m.indices.push_back(uint32_t(m.positions.size() / 3));
      m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)});
      m.normals.insert(m.normals.end(), {float(n.x), float(n.y), float(n.z)});
      m.colors.insert(m.colors.end(), col, col + 3);
    }
  }
};

}  // namespace

Mesh assemble(const Design& d, const Growth& g, uint32_t seed, const std::string& name) {
  Mesh m;
  m.name = name;
  m.double_sided = true;
  Out out{m, d};
  uint32_t face_id = seed * 2654435761u;
  auto solid = [&](const std::vector<Part>& parts, double cell, double blend, bool leaves) {
    if (parts.empty()) return;
    std::vector<Segment> segs(parts.begin(), parts.end());
    Surface s = surface_nets(segs, cell, blend);
    double lo = 1e9, hi = -1e9;
    for (const V3& v : s.verts) lo = std::min(lo, v.y), hi = std::max(hi, v.y);
    for (size_t t = 0; t + 2 < s.tris.size(); t += 3) {
      V3 a = s.verts[s.tris[t]], b = s.verts[s.tris[t + 1]], c = s.verts[s.tris[t + 2]];
      V3 mid = (a + b + c) * (1.0 / 3);
      std::string region = parts[0].region;
      double best = 1e9;
      for (const Part& p : parts) {
        double dist = segment_distance(p, mid);
        if (dist < best) best = dist, region = p.region;
      }
      double h = hash01(++face_id), shade = .9 + .2 * h;
      if (leaves) {
        shade *= .68 + .45 * (hi > lo ? (mid.y - lo) / (hi - lo) : 1);
        // Blossom and fruit come in patches, not as scattered faces.
        double pick = std::clamp((noise3(mid * (1 / (cell * 1.4))) - .5) * 2.4 + .5 + (hash01(face_id * 7 + 3) - .5) * .3, 0.0, 1.0);
        if (pick < g.flowers) region = "flowers", shade = .95 + .1 * h;
        else if (pick < g.flowers + g.berries) region = "berries", shade = .95;
      }
      if (g.rings > 0 && region == "bark" && std::fmod(mid.y * g.rings, 1.0) < .3) shade *= .72;
      if (g.ribs > 0 && region == "stem" && std::cos(std::atan2(mid.x, mid.z) * g.ribs) > .35) shade *= .78;
      out.face(a, b, c, region, shade);
    }
  };
  solid(g.wood, g.wood_cell, g.wood_blend, false);
  const size_t leafy = m.positions.size() / 3;
  solid(g.leaves, g.leaf_cell, g.leaf_blend, true);
  for (const Ribbon& r : g.ribbons) {
    const size_t n = r.spine.size();
    if (n < 2) continue;
    std::vector<V3> L(n), M(n), R(n);
    for (size_t i = 0; i < n; ++i) {
      V3 t = unit(r.spine[std::min(i + 1, n - 1)] - r.spine[i ? i - 1 : 0]);
      V3 side = cross(t, r.up);
      if (len(side) < 1e-6) side = cross(t, V3{1, 0, 0});
      side = unit(side);
      V3 nrm = unit(cross(side, t));
      double w = r.width[std::min(i, r.width.size() - 1)] / 2;
      M[i] = r.spine[i];
      L[i] = r.spine[i] - side * w + nrm * (r.fold * w);
      R[i] = r.spine[i] + side * w + nrm * (r.fold * w);
    }
    for (size_t i = 0; i + 1 < n; ++i) {
      double shade = (.72 + .35 * double(i) / double(n - 1)) * (.92 + .16 * hash01(++face_id));
      out.face(L[i], M[i], M[i + 1], r.region, shade);
      out.face(L[i], M[i + 1], L[i + 1], r.region, shade);
      out.face(M[i], R[i], R[i + 1], r.region, shade);
      out.face(M[i], R[i + 1], M[i + 1], r.region, shade);
    }
  }
  rig(m, g, leafy);
  return m;
}

// A chain of four joints up the plant, weighted by height, with looping sway
// clips for calm air, a breeze and a gale. Foliage from `leafy` on moves at
// least with the height it hangs from.
void rig(Mesh& m, const Growth& g, size_t leafy) {
  const size_t verts = m.positions.size() / 3;
  if (g.flex <= 0 || !verts) return;
  double hi = 0;
  for (size_t v = 0; v < verts; ++v) hi = std::max(hi, double(m.positions[v * 3 + 1]));
  if (hi <= 0) return;
  constexpr int kJ = 4;
  const double at[kJ] = {0, .25, .55, .8}, share[kJ] = {.1, .25, .3, .35};
  const char* names[kJ] = {"base", "stem", "crown", "top"};
  auto skin = std::make_shared<Skin>();
  for (int j = 0; j < kJ; ++j) {
    Joint jt;
    jt.name = names[j], jt.parent = j - 1;
    jt.offset[1] = float((at[j] - (j ? at[j - 1] : 0)) * hi);
    skin->joints.push_back(jt);
  }
  skin->joint_ids.assign(verts * 4, 0), skin->weights.assign(verts * 4, 0.f);
  for (size_t v = 0; v < verts; ++v) {
    double y = m.positions[v * 3 + 1];
    if (v >= leafy) y = std::max(y, g.sway_floor);
    double u = std::clamp(y / hi, 0.0, 1.0);
    int k = 0;
    while (k + 1 < kJ && u >= at[k + 1]) ++k;
    double w = k + 1 < kJ ? (u - at[k]) / (at[k + 1] - at[k]) : 0;
    skin->joint_ids[v * 4] = uint16_t(k), skin->weights[v * 4] = float(1 - w);
    skin->joint_ids[v * 4 + 1] = uint16_t(std::min(k + 1, kJ - 1)), skin->weights[v * 4 + 1] = float(w);
  }
  struct Air { const char* name; double bend, pace; };
  for (Air air : {Air{"calm", .025, 1}, Air{"breeze", .08, 1}, Air{"gale", .18, 1.45}}) {
    Clip c;
    c.name = air.name, c.frames = 24;
    c.duration = float((.9 + .45 * std::sqrt(hi)) / air.pace);
    const double a = air.bend * g.flex;
    for (int f = 0; f < c.frames; ++f) {
      double ph = kTau * f / c.frames;
      for (int j = 0; j < kJ; ++j) {
        double lag = j * .45;
        double ax = a * share[j] * (std::sin(ph - lag) + .25 * std::sin(3 * ph - 2 * lag + 1));
        double az = a * share[j] * .45 * std::sin(2 * ph - lag + .7);
        // Rotation about X, then about Z.
        double cx = std::cos(ax / 2), sx = std::sin(ax / 2), cz = std::cos(az / 2), sz = std::sin(az / 2);
        c.rotations.insert(c.rotations.end(), {float(cz * sx), float(sz * sx), float(sz * cx), float(cz * cx)});
      }
    }
    skin->clips.push_back(std::move(c));
  }
  m.skin = skin;
}

}  // namespace tessera::plant
