// The rooms behind the windows of buildings too far off to be drawn with them:
// for each pane the room it is a window of, and the wall of that room the pane
// is in, as the opening through which a renderer photographs it.
#include <algorithm>
#include <cmath>
#include <set>

#include "rooms.hpp"

namespace tessera::settlement {

namespace {

constexpr float kByDay = .70f;  // share of the light of the sky that a room takes by day

}  // namespace

std::vector<Glimpse> glimpses(const Context& ctx, const std::vector<Site>& sites, Scene& scene, Shells& known) {
  std::vector<Glimpse> out;
  if (!scene.sees_rooms || !scene.has_eye) return out;
  std::vector<std::pair<double, size_t>> order;
  for (size_t i = 0; i < sites.size(); ++i) {
    const Site& b = sites[i];
    if (!b.rooms || !has_rooms(b) || seen_inside(b, scene)) continue;
    const double far = std::hypot(b.x - scene.eye[0], b.z - scene.eye[2]);
    if (far > kGlimpse) continue;
    if (scene.cone > -1) {  // nothing is taken for what is out of view
      const double to[3] = {b.x - scene.eye[0], ctx.height(b.x, b.z) + 3 - scene.eye[1], b.z - scene.eye[2]};
      const double len = std::hypot(to[0], to[1], to[2]), round = std::hypot(b.w, b.d) / 2 + 4;
      const double angle = std::acos(clamp((to[0] * scene.look[0] + to[1] * scene.look[1] + to[2] * scene.look[2]) / std::max(len, 1e-6), -1, 1));
      if (len > round && angle > std::acos(scene.cone) + std::asin(round / len)) continue;
    }
    order.push_back({far, i});
  }
  std::sort(order.begin(), order.end());
  std::set<std::string> taken;
  for (const auto& [far, site] : order) {
    const Site& b = sites[site];
    const Interior& in = interior_of(b);
    const std::vector<Pane> glass = panes(b);
    const std::string plan = mesh_key(b) + (b.mirror ? ".m" : "");
    const double c = std::cos(b.yaw), s = std::sin(b.yaw), ground = ctx.height(b.x, b.z);
    const auto world = [&](double x, double z, float out_[3], double ox, double oz) { out_[0] = float(ox + c * x + s * z), out_[2] = float(oz - s * x + c * z); };
    for (size_t i = 0; i < glass.size(); ++i) {
      const Pane& p = glass[i];
      float at[3], face[3] = {0, 0, 0};
      world(p.at[0], p.at[2], at, b.x, b.z), world(p.face[0], p.face[2], face, 0, 0);
      at[1] = float(ground + p.at[1]);
      if (face[0] * (scene.eye[0] - at[0]) + face[2] * (scene.eye[2] - at[2]) <= 0) continue;  // turned away
      const int room = room_behind(in, p);
      if (room < 0) continue;
      const Room& r = in.rooms[size_t(room)];
      const bool across = std::fabs(p.face[0]) > .5;  // the wall stands across x
      const int way = across ? (p.face[0] > 0 ? 2 : 3) : (p.face[2] > 0 ? 0 : 1);
      const double wide = across ? r.r.z1 - r.r.z0 : r.r.x1 - r.r.x0, deep = across ? r.r.x1 - r.r.x0 : r.r.z1 - r.r.z0, high = r.high + (r.raftered ? 1 : 0);
      const double middle[3] = {across ? (p.face[0] > 0 ? r.r.x1 : r.r.x0) : (r.r.x0 + r.r.x1) / 2, r.y + high / 2, across ? (r.r.z0 + r.r.z1) / 2 : (p.face[2] > 0 ? r.r.z1 : r.r.z0)};
      // Across the opening from its left and down from its top, as seen from outside.
      const double right[2] = {p.face[2], -p.face[0]}, off = (p.at[0] - middle[0]) * right[0] + (p.at[2] - middle[2]) * right[1];
      const double u0 = clamp((off - p.half_w) / wide + .5, 0, 1), u1 = clamp((off + p.half_w) / wide + .5, 0, 1);
      const double v0 = clamp((middle[1] + high / 2 - p.at[1] - p.half_h) / high, 0, 1), v1 = clamp((middle[1] + high / 2 - p.at[1] + p.half_h) / high, 0, 1);
      if (u1 - u0 < .01 || v1 - v0 < .01) continue;
      const std::string name = plan + "#" + std::to_string(room) + "#" + std::to_string(way);
      if (!taken.count(name)) {
        if (taken.size() >= kGlimpsed) continue;
        taken.insert(name);
        if (known.size() > 64 && !known.count(plan)) known.clear();
        std::shared_ptr<const Mesh>& shell = known[plan];
        if (!shell) shell = std::make_shared<const Mesh>(building(b, nullptr, 0, true));
        RoomView& view = scene.rooms[name];
        for (int k = 0; k < 3; ++k) view.at[k] = float(middle[k]), view.face[k] = float(p.face[k]);
        view.width = float(wide), view.height = float(high), view.depth = float(deep), view.mesh = shell;
      }
      // The pane, less what of it lies outside the room's wall.
      const double shift = ((u0 + u1) / 2 - .5) * wide - off;
      Window w;
      w.room = name;
      w.at[0] = float(at[0] + face[2] * shift), w.at[1] = float(ground + middle[1] + high / 2 - (v0 + v1) / 2 * high), w.at[2] = float(at[2] - face[0] * shift);
      std::copy(face, face + 3, w.face);
      w.width = float((u1 - u0) * wide), w.height = float((v1 - v0) * high);
      w.part[0] = float(u0), w.part[1] = float(v0), w.part[2] = float(u1), w.part[3] = float(v1);
      w.gain[0] = w.gain[1] = w.gain[2] = 0, w.day = kByDay;
      out.push_back({site, i, w});
    }
  }
  return out;
}

}  // namespace tessera::settlement
