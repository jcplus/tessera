#include "tessera/body/drape.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::body {

V3 Stance::point(V3 p) const {
  const double c = std::cos(yaw), s = std::sin(yaw);
  return {x + c * p.x + s * p.z, y + p.y, z - s * p.x + c * p.z};
}

int joint_of(const Skin& skin, const std::string& name) {
  for (size_t i = 0; i < skin.joints.size(); ++i)
    if (skin.joints[i].name == name) return int(i);
  return -1;
}

std::vector<V3> rest_joints(const Skin& skin) {
  std::vector<V3> at(skin.joints.size());
  for (size_t j = 0; j < at.size(); ++j) {
    const Joint& jt = skin.joints[j];
    at[j] = V3{jt.offset[0], jt.offset[1], jt.offset[2]} + (jt.parent >= 0 ? at[size_t(jt.parent)] : V3{});
  }
  return at;
}

namespace {
V3 turned(const float* m, V3 v) {
  return {m[0] * v.x + m[4] * v.y + m[8] * v.z, m[1] * v.x + m[5] * v.y + m[9] * v.z, m[2] * v.x + m[6] * v.y + m[10] * v.z};
}
}  // namespace

V3 carried(const Skin& skin, const Pose& pose, int joint, V3 rest) {
  V3 bind{};
  for (int j = joint; j >= 0; j = skin.joints[size_t(j)].parent) {
    const float* o = skin.joints[size_t(j)].offset;
    bind = bind + V3{o[0], o[1], o[2]};
  }
  const float* m = &pose.world[size_t(joint) * 16];
  return turned(m, rest - bind) + V3{m[12], m[13], m[14]};
}

void Drape::lock(int owner, int joint, V3 root, V3 dir, double length, int count, double width, double stiff, const float color[3]) {
  count = std::max(3, count);
  const V3 d = unit(dir);
  const double seg = length / (count - 1);
  Ribbon r{{}, width, {color[0], color[1], color[2]}};
  for (int i = 0; i < count; ++i) {
    Point p;
    p.owner = owner, p.joint = joint;
    p.rest = root + d * (seg * i);
    p.pinned = i < 2 && (i == 0 || stiff > .3);
    r.points.push_back(int(points_.size()));
    points_.push_back(p);
  }
  for (int i = 0; i + 1 < count; ++i) links_.push_back({r.points[size_t(i)], r.points[size_t(i) + 1], float(seg), 1});
  if (stiff > 0)
    for (int i = 0; i + 2 < count; ++i) links_.push_back({r.points[size_t(i)], r.points[size_t(i) + 2], float(2 * seg), float(stiff * .3)});
  ribbons_.push_back(std::move(r));
}

void Drape::cloth(int owner, int joint, V3 root, V3 across, V3 dir, double wide, double length, int rows, const float color[3]) {
  rows = std::max(3, rows);
  const V3 a = unit(across), d = unit(dir);
  constexpr int kCols = 3;
  const double seg = length / (rows - 1), gap = wide / (kCols - 1);
  Sheet s{int(points_.size()), rows, {color[0], color[1], color[2]}};
  for (int i = 0; i < rows; ++i)
    for (int k = 0; k < kCols; ++k) {
      Point p;
      p.owner = owner, p.joint = joint;
      p.rest = root + a * (gap * (k - 1)) + d * (seg * i);
      p.pinned = i == 0;
      p.air = .8f;
      points_.push_back(p);
    }
  auto id = [&](int i, int k) { return s.first + i * kCols + k; };
  auto tie = [&](int p, int q, float keep) { links_.push_back({p, q, float(len(points_[size_t(q)].rest - points_[size_t(p)].rest)), keep}); };
  for (int i = 0; i < rows; ++i)
    for (int k = 0; k < kCols; ++k) {
      if (k + 1 < kCols) tie(id(i, k), id(i, k + 1), 1);
      if (i + 1 < rows) tie(id(i, k), id(i + 1, k), 1);
      if (i + 1 < rows && k + 1 < kCols) tie(id(i, k), id(i + 1, k + 1), .5f), tie(id(i, k + 1), id(i + 1, k), .5f);
      if (i + 2 < rows) tie(id(i, k), id(i + 2, k), .1f);
    }
  sheets_.push_back(s);
}

void Drape::guard(int owner, int joint, V3 centre, double radius) { guards_.push_back({owner, joint, centre, radius}); }

void Drape::clear() {
  points_.clear(), links_.clear(), ribbons_.clear(), sheets_.clear(), guards_.clear();
  placed_ = false;
}

void Drape::step(double dt, const std::vector<const Skin*>& skins, const std::vector<Pose>& poses, const std::vector<Stance>& stances, V3 wind) {
  if (points_.empty() || dt <= 0) return;
  constexpr double kRate = 240;  // small enough for the links to hold at a gallop
  const int steps = std::clamp(int(std::ceil(dt * kRate)), 1, 64);
  const double h = dt / steps;
  // Where the pins and guards are now, and where they were: they are moved
  // evenly between the two so that nothing is jerked.
  auto place = [&](int owner, int joint, V3 rest) {
    return stances[size_t(owner)].point(carried(*skins[size_t(owner)], poses[size_t(owner)], joint, rest));
  };
  std::vector<V3> goal(points_.size());
  for (size_t i = 0; i < points_.size(); ++i) goal[i] = place(points_[i].owner, points_[i].joint, points_[i].rest);
  if (!placed_) {
    for (size_t i = 0; i < points_.size(); ++i) points_[i].at = points_[i].before = goal[i];
    placed_ = true;
  }
  std::vector<V3> from(points_.size()), balls(guards_.size());
  for (size_t i = 0; i < points_.size(); ++i) from[i] = points_[i].at;
  for (size_t g = 0; g < guards_.size(); ++g) balls[g] = place(guards_[g].owner, guards_[g].joint, guards_[g].centre);
  for (int s = 1; s <= steps; ++s) {
    time_ += h;
    for (size_t i = 0; i < points_.size(); ++i) {
      Point& p = points_[i];
      if (p.pinned) {
        p.before = p.at, p.at = from[i] + (goal[i] - from[i]) * (double(s) / steps);
        continue;
      }
      const V3 v = (p.at - p.before) * (1 / h);
      // Eddies in the wake: the air is not the same along a lock or a flag.
      const V3 eddy{noise3({p.at.x * 1.7, p.at.y * 1.7, time_ * 6}) - .5, noise3({p.at.y * 1.7, p.at.z * 1.7, time_ * 6 + 19}) - .5,
                    noise3({p.at.z * 1.7, p.at.x * 1.7, time_ * 6 + 37}) - .5};
      const V3 rel = wind - v;
      const double speed = len(rel);
      // Drag grows with the square of the speed through the air.
      const V3 drag = rel * (p.air * speed * .5) + eddy * (p.air * speed * speed * .45);
      p.before = p.at;
      p.at = p.at + (v + (V3{0, -9.81, 0} + drag) * h) * h;
    }
    for (int it = 0; it < 4; ++it)
      for (const Link& l : links_) {
        Point &a = points_[size_t(l.a)], &b = points_[size_t(l.b)];
        const V3 d = b.at - a.at;
        const double long_ = len(d);
        const double wa = a.pinned ? 0 : 1, wb = b.pinned ? 0 : 1;
        if (long_ < 1e-9 || wa + wb == 0) continue;
        const V3 fix = d * ((long_ - l.length) / long_ * l.keep / (wa + wb));
        a.at = a.at + fix * wa, b.at = b.at - fix * wb;
      }
    for (Point& p : points_) {
      if (p.pinned) continue;
      for (size_t g = 0; g < guards_.size(); ++g) {
        if (guards_[g].owner != p.owner) continue;
        const V3 d = p.at - balls[g];
        const double far = len(d);
        if (far < guards_[g].radius && far > 1e-9) p.at = balls[g] + d * (guards_[g].radius / far);
      }
    }
  }
}

Mesh Drape::mesh(const std::string& name) const {
  MeshBuilder b;
  b.m.name = name;
  auto shade = [](const float c[3], double f, double out[3]) {
    for (int k = 0; k < 3; ++k) out[k] = c[k] * f;
  };
  for (const Ribbon& r : ribbons_) {
    const uint32_t first = uint32_t(b.m.positions.size() / 3);
    for (size_t i = 0; i < r.points.size(); ++i) {
      const V3 at = points_[size_t(r.points[i])].at;
      const V3 along = points_[size_t(r.points[std::min(i + 1, r.points.size() - 1)])].at - points_[size_t(r.points[i ? i - 1 : 0])].at;
      V3 side = cross(along, V3{0, 1, 0});
      if (len(side) < 1e-6) side = {1, 0, 0};
      // The ribbon is rolled a little differently for each, so that a bunch of
      // them has body seen from any side.
      const double roll = double(first % 97) * .37;
      const V3 s = unit(side), u = unit(cross(s, along));
      const V3 wide = (s * std::cos(roll) + u * std::sin(roll)) * (r.width * .5 * (1 - .85 * double(i) / double(r.points.size() - 1)));
      double c[3];
      shade(r.color, .85 + .3 * double(i) / double(r.points.size() - 1), c);
      b.vertex(at.x - wide.x, at.y - wide.y, at.z - wide.z, c);
      b.vertex(at.x + wide.x, at.y + wide.y, at.z + wide.z, c);
    }
    for (uint32_t i = 0; i + 1 < uint32_t(r.points.size()); ++i) {
      const uint32_t a = first + i * 2;
      b.m.indices.insert(b.m.indices.end(), {a, a + 1, a + 3, a, a + 3, a + 2});
    }
  }
  for (const Sheet& s : sheets_) {
    const uint32_t first = uint32_t(b.m.positions.size() / 3);
    for (int i = 0; i < s.rows * 3; ++i) {
      const V3 at = points_[size_t(s.first + i)].at;
      double c[3];
      shade(s.color, i % 3 == 1 ? 1.1 : .9, c);
      b.vertex(at.x, at.y, at.z, c);
    }
    for (int i = 0; i + 1 < s.rows; ++i)
      for (int k = 0; k < 2; ++k) {
        const uint32_t a = first + uint32_t(i * 3 + k);
        b.m.indices.insert(b.m.indices.end(), {a, a + 1, a + 4, a, a + 4, a + 3});
      }
  }
  b.m.double_sided = true;
  return std::move(b.m);
}

}  // namespace tessera::body
