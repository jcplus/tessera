// What the skin of a biped does over a clip: soles against the ground, limbs
// against each other. It looks at the skin as it is drawn, not at the figures
// the solver works with.
#include <algorithm>
#include <cmath>

#include "../human.hpp"
#include "tessera/body/motion.hpp"

namespace tessera::body {
namespace {

enum Part { kTrunk, kArmL, kArmR, kLegL, kLegR, kFold };
const char* kParts[] = {"trunk", "arm_l", "arm_r", "leg_l", "leg_r", "fold"};

// Which limb a place is on; folds are where skin meets skin at any time.
int part_of(const Point& p) {
  if (p.arm > .6) return p.p.x > 0 ? kArmL : kArmR;
  if (p.leg > .45) return p.p.x > 0 ? kLegL : kLegR;
  return p.arm > .02 ? kFold : kTrunk;
}

V3 nearest(V3 p, V3 a, V3 b, V3 c) {
  const V3 ab = b - a, ac = c - a, ap = p - a;
  const double d1 = dot(ab, ap), d2 = dot(ac, ap);
  if (d1 <= 0 && d2 <= 0) return a;
  const V3 bp = p - b;
  const double d3 = dot(ab, bp), d4 = dot(ac, bp);
  if (d3 >= 0 && d4 <= d3) return b;
  if (const double vc = d1 * d4 - d3 * d2; vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
  const V3 cp = p - c;
  const double d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0 && d5 <= d6) return c;
  if (const double vb = d5 * d2 - d1 * d6; vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
  const double va = d3 * d6 - d5 * d4;
  if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
  const double k = 1 / (va + (d5 * d2 - d1 * d6) + (d1 * d4 - d3 * d2));
  return a + ab * ((d5 * d2 - d1 * d6) * k) + ac * ((d1 * d4 - d3 * d2) * k);
}

// How many times the skin of all but one limb goes round a place: none
// outside it, once within.
double wound(const std::vector<V3>& at, const std::vector<Tri>& tris, const std::vector<int>& face, int own, V3 p) {
  double sum = 0;
  for (size_t i = 0; i < tris.size(); ++i) {
    if (face[i] == own) continue;
    const Tri& t = tris[i];
    const V3 a = at[t[0]] - p, b = at[t[1]] - p, c = at[t[2]] - p;
    const double A = len(a), B = len(b), C = len(c);
    if (A < 1e-7 || B < 1e-7 || C < 1e-7) continue;
    sum += 2 * std::atan2(dot(a, cross(b, c)), A * B * C + dot(a, b) * C + dot(b, c) * A + dot(c, a) * B);
  }
  return std::fabs(sum) / (4 * 3.141592653589793);
}

}  // namespace

Json check(const Design& d, const Skin& skin, int clip, double stride) {
  const auto h = human_of(d);
  const std::vector<Point>& P = h->points[1];
  const std::vector<Tri>& T = h->tris[1];
  const double size = stature_of(d) / 1.75, seconds = skin.clips[size_t(clip)].duration;
  std::vector<int> part;
  for (const Point& p : P) part.push_back(part_of(p));
  std::vector<int> face(T.size(), kFold);
  for (size_t t = 0; t < T.size(); ++t)
  {
    const int a = part[T[t][0]], b = part[T[t][1]], c = part[T[t][2]];
    if (a == b && a == c) face[t] = a;
    else if (a != kFold && b != kFold && c != kFold) face[t] = kTrunk;  // the hips, from trunk to leg
  }

  const auto posed = [&](double phase) {
    const Pose pose = pose_of(skin, clip, phase * seconds);
    std::vector<V3> at;
    for (const Point& p : P) {
      V3 q{};
      for (size_t k = 0; k < 4; ++k) {
        if (p.weight[k] <= 0) continue;
        const float* m = &pose.world[size_t(p.joint[k]) * 16];
        const V3 v = p.p - h->rig.bones[p.joint[k]].head;
        q = q + V3{m[0] * v.x + m[4] * v.y + m[8] * v.z + m[12], m[1] * v.x + m[5] * v.y + m[9] * v.z + m[13], m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14]} * double(p.weight[k]);
      }
      at.push_back(q);
    }
    return at;
  };

  // The soles: how far what bears goes from one moment to the next.
  constexpr int kMoments = 64, kLooks = 16;
  double slide = 0, sunk = 0, afloat = 0, through = 0;
  double gone[2] = {0, 0};
  std::vector<V3> was;
  for (int m = 0; m <= kMoments; ++m) {
    const double phase = double(m) / kMoments;
    std::vector<V3> now = posed(m == kMoments ? 0 : phase);
    double low = 1e9;
    for (V3& p : now) p.z += stride * phase, low = std::min(low, p.y);
    sunk = std::max(sunk, -low), afloat = std::max(afloat, low);
    if (!was.empty())
      for (int side = 0; side < 2; ++side) {
        double least = 1e9;  // the place that moves least among those that are down
        for (size_t i = 0; i < P.size(); ++i)
          if (part[i] == (side ? kLegR : kLegL) && P[i].leg > 1.8 && now[i].y < .004 * size && was[i].y < .004 * size) least = std::min(least, std::hypot(now[i].x - was[i].x, now[i].z - was[i].z));
        if (least < 1e8) gone[side] += least;
      }
    was = std::move(now);
  }
  slide = std::max(gone[0], gone[1]);

  std::string where;
  double when = 0, along = 0;
  for (int m = 0; m < kLooks; ++m) {
    const std::vector<V3> now = posed(double(m) / kLooks);
    std::vector<V3> mid(T.size());
    for (size_t t = 0; t < T.size(); ++t) {
      const V3 a = now[T[t][0]], b = now[T[t][1]], c = now[T[t][2]];
      mid[t] = (a + b + c) * (1 / 3.);
    }
    for (size_t i = 0; i < P.size(); ++i) {
      if (part[i] == kTrunk || part[i] == kFold) continue;
      double best = .11 * size;
      double deep = 0;
      int into = -1;
      for (size_t t = 0; t < T.size(); ++t) {
        // A leg folds at the hip against its own trunk; that is no fault.
        if (face[t] == part[i] || face[t] == kFold || (part[i] >= kLegL && face[t] == kTrunk)) continue;
        const V3 off = now[i] - mid[t];
        if (std::fabs(off.x) > best + .07 || std::fabs(off.y) > best + .07 || std::fabs(off.z) > best + .07) continue;
        const V3 q = nearest(now[i], now[T[t][0]], now[T[t][1]], now[T[t][2]]);
        const double far = len(now[i] - q);
        if (far >= best) continue;
        best = far, into = face[t];
        // Within, the nearest place is square under a face, not off an edge.
        const V3 f = cross(now[T[t][1]] - now[T[t][0]], now[T[t][2]] - now[T[t][0]]);
        deep = dot(now[i] - q, f) < -.7 * far * len(f) ? far : 0;
      }
      if (deep > std::max(through, .003) && wound(now, T, face, part[i], now[i]) > .6) through = deep, where = std::string(kParts[part[i]]) + " in " + kParts[into], when = double(m) / kLooks, along = std::max(P[i].arm, P[i].leg);
    }
  }
  Json o = Json::object();
  o["slide"] = slide, o["sunk"] = sunk, o["afloat"] = afloat, o["through"] = through, o["where"] = where, o["when"] = when, o["along"] = along;
  return o;
}

}  // namespace tessera::body
