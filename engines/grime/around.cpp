#include <limits>

#include "grime.hpp"

namespace tessera::grime {

double number(const Json& a, const char* key, double fallback, double lo, double hi) {
  const double v = a.num(key, fallback);
  if (!(v >= lo && v <= hi)) throw Error(std::string(key) + " is out of range");
  return v;
}
V3 triple(const Json& j, const char* what) {
  if (!j.is_array() || j.size() != 3) throw Error(std::string(what) + " must be [x,y,z]");
  for (const Json& v : j.items())
    if (!v.is_number() || !(std::fabs(v.number()) <= 1e6)) throw Error(std::string(what) + " must be [x,y,z]");
  return {j[0].number(), j[1].number(), j[2].number()};
}
Json list(V3 v) { return Json::list<double>({v.x, v.y, v.z}); }

void Around::look(const Context& ctx) {
  const auto it = ctx.tables.find("physics.poses");
  const std::vector<float> none, &rows = it == ctx.tables.end() || it->second.comps != 15 ? none : it->second.data;
  bool same = rows.size() == ids_.size() * 15;
  for (size_t i = 0; same && i < ids_.size(); ++i) same = int(rows[i * 15]) == ids_[i];
  if (!same) {
    // Shapes are read only when others come or go.
    things_.clear(), place_.clear(), ids_.clear(), ready_ = false;
    for (size_t i = 0; i < rows.size(); i += 15) ids_.push_back(int(rows[i]));
    for (const Json& b : ctx.record("physics.bodies").items()) {
      Thing t;
      t.id = b.integer("id", 0), t.solid = solid_of(b), t.pinned = b.flag("pinned", false), t.upright = b.flag("upright", false);
      place_[t.id] = things_.size(), things_.push_back(std::move(t));
    }
  }
  for (size_t i = 0; i < rows.size(); i += 15) {
    const auto at = place_.find(int(rows[i]));
    if (at == place_.end()) continue;
    const float* p = &rows[i];
    Thing& t = things_[at->second];
    t.solid.p = {p[1], p[2], p[3]}, t.solid.q.v = {p[4], p[5], p[6]}, t.solid.q.w = p[7], t.velocity = {p[8], p[9], p[10]}, t.spin = {p[11], p[12], p[13]};
    if (t.upright) {
      // It faces where it goes; what hangs on it turns with it.
      double& yaw = heading_[t.id];
      const double speed = std::hypot(t.velocity.x, t.velocity.z);
      if (speed > .3) yaw += std::remainder(std::atan2(t.velocity.x, t.velocity.z) - yaw, 2 * M_PI) * .45;
      t.solid.q.v = {0, std::sin(yaw / 2), 0}, t.solid.q.w = std::cos(yaw / 2);
    }
  }
  joints_.clear();
  if (const auto j = ctx.tables.find("fauna.joints"); j != ctx.tables.end() && j->second.comps == 12)
    for (size_t i = 0; i + 11 < j->second.data.size(); i += 12) {
      const float* p = &j->second.data[i];
      auto [at, fresh] = joints_.emplace(int(p[0]), std::pair{p, 0});
      ++at->second.second;
    }
}

const Around::Thing* Around::find(int id) const {
  const auto it = place_.find(id);
  return it == place_.end() ? nullptr : &things_[it->second];
}

const float* Around::joints(int body, int& count) const {
  const auto it = body ? joints_.find(body) : joints_.end();
  if (it == joints_.end()) return count = 0, nullptr;
  return count = it->second.second, it->second.first;
}

double Around::ray(const Context& ctx, V3 from, V3 way, double far, V3* normal) {
  if (!ready_) {
    ready_ = true, still_.clear();
    for (const Thing& t : things_)
      if (t.pinned) still_.push_back(t.solid);
    for (const Obstacle& o : buildings(ctx)) still_.push_back(o.solid);
    for (const Obstacle& o : boulders(ctx)) still_.push_back(o.solid);
    std::vector<Bounds> boxes(still_.size());
    for (size_t i = 0; i < still_.size(); ++i) boxes[i].add(still_[i].least()), boxes[i].add(still_[i].most());
    tree_.build(boxes);
  }
  double best = far;
  V3 n{0, 1, 0}, one;
  bool met = false;
  int which = -1;
  const double d = still_.empty() ? INFINITY : tree_.ray(Ray(from, way), far, which, [&](int i) { return tessera::ray(still_[size_t(i)], from, way); });
  if (which >= 0 && d < best) best = d, met = true, tessera::ray(still_[size_t(which)], from, way, &one), n = one;
  // Down to the ground in steps, then closer.
  const double step = std::max(.4, far / 160);
  double before = 0;
  for (double t = 0; t < best; before = t, t += step) {
    const V3 p = from + way * std::min(best, t + step);
    if (p.x < 0 || p.z < 0 || p.x > ctx.n - 1 || p.z > ctx.n - 1) break;
    if (p.y > ctx.height(p.x, p.z)) continue;
    double lo = t, hi = std::min(best, t + step);
    for (int k = 0; k < 14; ++k) {
      const double m = (lo + hi) / 2;
      const V3 q = from + way * m;
      (q.y > ctx.height(q.x, q.z) ? lo : hi) = m;
    }
    best = hi, met = true;
    // The ground can stand up as a wall: which way it looks there.
    const V3 at = from + way * hi;
    constexpr double e = .2;
    n = unit(V3{ctx.height(clamp(at.x - e, 0, ctx.n - 1), at.z) - ctx.height(clamp(at.x + e, 0, ctx.n - 1), at.z), 2 * e, ctx.height(at.x, clamp(at.z - e, 0, ctx.n - 1)) - ctx.height(at.x, clamp(at.z + e, 0, ctx.n - 1))});
    break;
  }
  if (!met) return INFINITY;
  if (normal) *normal = n;
  return best;
}

Hold hold_at(const Around& around, int body, V3 p) {
  Hold h;
  h.body = body, h.at = p;
  const Around::Thing* t = around.find(body);
  if (!t) return h.body = 0, h;
  int count = 0;
  const float* j = around.joints(body, count);
  double best = INFINITY;
  for (int i = 0; i < count; ++i)
    if (const V3 o = p - V3{j[i * 12 + 2], j[i * 12 + 3], j[i * 12 + 4]}; dot(o, o) < best) best = dot(o, o), h.joint = i;
  if (h.joint < 0) return h.at = t->solid.q.inv_rotate(p - t->solid.p), h;
  const float* q = j + h.joint * 12;
  const V3 o = p - V3{q[2], q[3], q[4]}, nose{q[5], q[6], q[7]}, top{q[8], q[9], q[10]};
  h.at = {dot(o, cross(top, nose)), dot(o, top), dot(o, nose)};
  return h;
}

bool held(const Around& around, const Hold& h, V3& p) {
  if (!h.body) return p = h.at, true;
  const Around::Thing* t = around.find(h.body);
  if (!t) return false;
  int count = 0;
  const float* j = h.joint < 0 ? nullptr : around.joints(h.body, count);
  if (!j || h.joint >= count) return p = t->solid.p + t->solid.q.rotate(h.at), true;
  const float* q = j + h.joint * 12;
  const V3 nose{q[5], q[6], q[7]}, top{q[8], q[9], q[10]};
  return p = V3{q[2], q[3], q[4]} + cross(top, nose) * h.at.x + top * h.at.y + nose * h.at.z, true;
}

void tubes(const std::vector<float>& rows, bool slime, Mesh& m) {
  const int sides = slime ? 8 : 3;
  for (size_t i = 0; i + kRow <= rows.size(); i += kRow) {
    const float* r = &rows[i];
    if (r[3] <= 0 && r[7] <= 0) continue;
    const V3 a{r[0], r[1], r[2]}, b{r[4], r[5], r[6]};
    if (len(b - a) < 1e-9) continue;
    const V3 way = unit(b - a), u = unit(cross(way, std::fabs(way.y) < .9 ? V3{0, 1, 0} : V3{1, 0, 0})), v = cross(way, u);
    const uint32_t first = uint32_t(m.positions.size() / 3);
    const double old = r[8];
    for (int end = 0; end < 2; ++end)
      for (int k = 0; k < sides; ++k) {
        const V3 n = u * std::cos(k * 2 * M_PI / sides) + v * std::sin(k * 2 * M_PI / sides), p = (end ? b : a) + n * double(end ? r[7] : r[3]);
        m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)}), m.normals.insert(m.normals.end(), {float(n.x), float(n.y), float(n.z)});
        if (slime) m.colors.insert(m.colors.end(), {.52f, .50f, .36f});
        else m.colors.insert(m.colors.end(), {float(.72 - .30 * old), float(.72 - .33 * old), float(.70 - .37 * old)});
      }
    for (int k = 0; k < sides; ++k) {
      const uint32_t p = first + uint32_t(k), q = first + uint32_t((k + 1) % sides), s = uint32_t(sides);
      m.indices.insert(m.indices.end(), {p, q, p + s, q, q + s, p + s});
    }
  }
}

}  // namespace tessera::grime
