// How stones fall, and how they come to lie.
#include <algorithm>
#include <cmath>

#include "stone.hpp"

namespace tessera::stone {

std::shared_ptr<const Mesh> mesh_of(const Stone& s, const std::vector<Design>& looks) {
  Design d = looks[size_t(s.form)];
  d.pattern = kRocks[s.rock];
  const int triangles = s.size < kLarge ? 48 : s.size < 1 ? 120 : s.size < 2 ? 240 : 480;
  return rock::cached(d, double(s.wear) / (kWears - 1), uint32_t(s.variant), triangles);
}

Bed::Profile Bed::profile(const Mesh& m, const Rest& r, double size) const {
  constexpr int n = Profile::kSide;
  Profile p;
  std::vector<V3> v(m.positions.size() / 3);
  double x1 = -1e9, z1 = -1e9;
  p.x0 = p.z0 = 1e9;
  for (size_t i = 0; i < v.size(); ++i) {
    v[i] = r.place(&m.positions[i * 3], size);
    p.x0 = std::min(p.x0, v[i].x), x1 = std::max(x1, v[i].x);
    p.z0 = std::min(p.z0, v[i].z), z1 = std::max(z1, v[i].z);
  }
  p.dx = (x1 - p.x0) / n, p.dz = (z1 - p.z0) / n;
  std::fill(std::begin(p.low), std::end(p.low), 1e9f);
  std::fill(std::begin(p.high), std::end(p.high), -1e9f);
  for (size_t f = 0; f + 2 < m.indices.size(); f += 3) {
    const V3 &a = v[m.indices[f]], &b = v[m.indices[f + 1]], &c = v[m.indices[f + 2]];
    const double det = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
    if (std::fabs(det) < 1e-12) continue;
    auto cell = [](double q, double q0, double d) { return (q - q0) / d - .5; };
    const int i0 = std::max(0, int(std::ceil(cell(std::min({a.x, b.x, c.x}), p.x0, p.dx)))), i1 = std::min(n - 1, int(std::floor(cell(std::max({a.x, b.x, c.x}), p.x0, p.dx))));
    const int j0 = std::max(0, int(std::ceil(cell(std::min({a.z, b.z, c.z}), p.z0, p.dz)))), j1 = std::min(n - 1, int(std::floor(cell(std::max({a.z, b.z, c.z}), p.z0, p.dz))));
    for (int j = j0; j <= j1; ++j)
      for (int i = i0; i <= i1; ++i) {
        const double x = p.x0 + (i + .5) * p.dx - a.x, z = p.z0 + (j + .5) * p.dz - a.z;
        const double s = (x * (c.z - a.z) - (c.x - a.x) * z) / det, t = ((b.x - a.x) * z - x * (b.z - a.z)) / det;
        if (s < -1e-9 || t < -1e-9 || s + t > 1 + 1e-9) continue;
        const float y = float(a.y + s * (b.y - a.y) + t * (c.y - a.y));
        p.low[j * n + i] = std::min(p.low[j * n + i], y), p.high[j * n + i] = std::max(p.high[j * n + i], y);
      }
  }
  return p;
}

Rest Bed::rest(const Stone& s) const {
  constexpr int n = Profile::kSide;
  const auto mesh = mesh_of(s, looks_);
  const bool large = s.size >= kLarge;
  const double cy = std::cos(s.yaw), sy = std::sin(s.yaw);
  Rest r;
  r.at = {s.x, 0, s.z};
  r.axes[0] = {cy, 0, -sy}, r.axes[1] = {0, 1, 0}, r.axes[2] = {sy, 0, cy};
  // Stones laid before that may lie below.
  std::vector<const Laid*> under;
  if (large && !laid_.empty()) {
    const int reach = int(std::ceil((widest_ + s.size) / 4));
    for (int j = -reach; j <= reach; ++j)
      for (int i = -reach; i <= reach; ++i) {
        auto it = near_.find(key(s.x + i * 4, s.z + j * 4));
        if (it == near_.end()) continue;
        for (int q : it->second)
          if (std::hypot(laid_[size_t(q)].x - s.x, laid_[size_t(q)].z - s.z) < laid_[size_t(q)].radius + s.size * .75) under.push_back(&laid_[size_t(q)]);
      }
  }
  auto below = [&](double x, double z, int& who) {  // top of the stones at a point
    double top = -1e9;
    for (size_t q = 0; q < under.size(); ++q) {
      const Profile& p = under[q]->shape;
      const int i = int(std::floor((x - p.x0) / p.dx)), j = int(std::floor((z - p.z0) / p.dz));
      if (i < 0 || j < 0 || i >= n || j >= n) continue;
      if (p.high[j * n + i] > top) top = p.high[j * n + i], who = int(q);
    }
    return top;
  };
  Profile p = profile(*mesh, r, s.size);
  double ground[n * n], stones[n * n];
  int whose[n * n];
  auto sample = [&] {
    for (int j = 0; j < n; ++j)
      for (int i = 0; i < n; ++i) {
        const double x = p.x0 + (i + .5) * p.dx, z = p.z0 + (j + .5) * p.dz;
        whose[j * n + i] = -1;
        ground[j * n + i] = ctx_.height(x, z), stones[j * n + i] = below(x, z, whose[j * n + i]);
      }
  };
  if (large) {
    // Lean with a plane through what is below.
    sample();
    double sxx = 1e-9, szz = 1e-9, sxz = 0, sxy = 0, szy = 0, mx = 0, my = 0, mz = 0;
    int count = 0;
    for (int pass = 0; pass < 2; ++pass)
      for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
          const int k = j * n + i;
          if (p.low[k] > 1e8f) continue;
          const double x = p.x0 + (i + .5) * p.dx, z = p.z0 + (j + .5) * p.dz, y = std::max(ground[k], stones[k]);
          if (!pass) mx += x, my += y, mz += z, ++count;
          else {
            const double u = x - mx / count, w = z - mz / count, h = y - my / count;
            sxx += u * u, szz += w * w, sxz += u * w, sxy += u * h, szy += w * h;
          }
        }
    const double det = sxx * szz - sxz * sxz;
    double a = 0, b = 0;
    if (count > 2 && det > 1e-12) a = (sxy * szz - szy * sxz) / det, b = (szy * sxx - sxy * sxz) / det;
    const double steep = std::hypot(a, b), keep = s.form == kBoulder ? .6 : .92;  // round stones need not turn all the way
    const double lean = std::min(std::atan(steep) * keep, 42 * M_PI / 180);
    if (steep > 1e-6) {
      // Turn every axis about the level line across the slope.
      const V3 k = V3{-b, 0, a} * (1 / steep);
      const double c = std::cos(lean), si = std::sin(lean);
      for (V3& axis : r.axes) axis = axis * c + cross(k, axis) * si + k * (dot(k, axis) * (1 - c));
    }
    p = profile(*mesh, r, s.size);
  }
  sample();
  double low = 1e9, high = -1e9;
  for (size_t i = 0; i < mesh->positions.size(); i += 3) {
    const double y = r.place(&mesh->positions[i], s.size).y;
    low = std::min(low, y), high = std::max(high, y);
  }
  // Earth gives way a little, stone does not.
  const double tall = high - low, sunk = tall * (s.form == kPebble ? .3 : s.form == kSlab ? .3 : .16);
  double lift = -1e9;
  for (int k = 0; k < n * n; ++k)
    if (p.low[k] < 1e8f) lift = std::max({lift, ground[k] - p.low[k] - sunk, stones[k] - p.low[k] - .004 * s.size});
  // Held when the points of contact reach past the middle on every side; a
  // stone carried by others needs a broader seat than one bedded in earth.
  constexpr int kSides = 16;
  double reach[kSides];
  std::fill(std::begin(reach), std::end(reach), -1e9);
  std::vector<int> bases;
  for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i) {
      const int k = j * n + i;
      if (p.low[k] > 1e8f) continue;
      const double y = p.low[k] + lift;
      const bool rock = y - stones[k] < .03 * s.size;
      if (y - ground[k] > .02 * s.size && !rock) continue;
      const double x = p.x0 + (i + .5) * p.dx - s.x, z = p.z0 + (j + .5) * p.dz - s.z;
      for (int d = 0; d < kSides; ++d) reach[d] = std::max(reach[d], x * std::cos(d * 2 * M_PI / kSides) + z * std::sin(d * 2 * M_PI / kSides));
      if (rock && whose[k] >= 0) bases.push_back(whose[k]);
    }
  std::sort(bases.begin(), bases.end());
  r.on = int(std::unique(bases.begin(), bases.end()) - bases.begin());
  r.firm = *std::min_element(std::begin(reach), std::end(reach)) > (r.on ? .16 : 0) * s.size;
  r.at.y = lift, r.bottom = low + lift, r.top = high + lift;
  return r;
}

void Bed::lay(const Stone& s, const Rest& r) {
  if (s.size < kLarge) return;
  Laid l{profile(*mesh_of(s, looks_), r, s.size), s.x, s.z, s.size * .75};
  near_[key(s.x, s.z)].push_back(int(laid_.size()));
  widest_ = std::max(widest_, s.size);
  laid_.push_back(std::move(l));
}

bool Bed::clear(double x, double z, double radius) const {
  const int reach = int(std::ceil((widest_ + radius) / 4));
  for (int j = -reach; j <= reach; ++j)
    for (int i = -reach; i <= reach; ++i) {
      auto it = near_.find(key(x + i * 4, z + j * 4));
      if (it == near_.end()) continue;
      for (int q : it->second)
        if (std::hypot(laid_[size_t(q)].x - x, laid_[size_t(q)].z - z) < laid_[size_t(q)].radius * .67 + radius) return false;
    }
  return true;
}

Roll roll(const Context& ctx, double x, double z, double size, double friction, Rng& random) {
  constexpr double kStep = .5;  // metres
  const double edge = ctx.n - 2;
  // Large stones run over what stops small ones, and every fall differs.
  const double drag = friction * (1.12 - .12 * std::min(2.0, size)) * (.86 + .28 * random());
  Roll r{x, z, 0, 6.2831853 * random()};
  // Head kept through the bounces: small stones are stopped by every bump.
  const double most = (1 + 8 * random() * random()) * (.5 + .6 * std::min(2.0, size));
  double head = .25 + .5 * random(), vx = 0, vz = 0;  // head: metres the stone could climb
  double fall = 0;                                    // angle of the ground just passed
  for (int i = 0; i < 2000; ++i) {
    const double probe = std::max(1.0, size * .5);
    double gx = (ctx.height(r.x - probe, r.z) - ctx.height(r.x + probe, r.z)) / (2 * probe);
    double gz = (ctx.height(r.x, r.z - probe) - ctx.height(r.x, r.z + probe)) / (2 * probe);
    // Speed carries it on; the slope bends it downhill.
    const double turn = kStep / (2 * head + kStep);
    vx += (gx / std::max(.05, std::hypot(gx, gz)) - vx) * turn + (random() - .5) * .12;
    vz += (gz / std::max(.05, std::hypot(gx, gz)) - vz) * turn + (random() - .5) * .12;
    const double l = std::hypot(vx, vz);
    if (l < 1e-6) break;
    const double nx = r.x + vx / l * kStep, nz = r.z + vz / l * kStep;
    if (nx < 1 || nz < 1 || nx > edge || nz > edge) break;
    const double drop = ctx.height(r.x, r.z) - ctx.height(nx, nz), angle = std::atan(drop / kStep);
    // Landing on flatter ground takes the speed that went into it.
    const double kept = std::cos(std::max(0.0, fall - angle));
    fall = angle;
    head = std::min(most, head * kept * kept + drop - drag * kStep);
    if (head <= 0) break;
    r.x = nx, r.z = nz, r.path += kStep, r.yaw = std::atan2(vx, vz);
  }
  return r;
}

}  // namespace tessera::stone
