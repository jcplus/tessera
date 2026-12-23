// Flags and banners on poles.
#include <algorithm>
#include <cmath>

#include "settlement.hpp"

namespace tessera::settlement {
namespace {

constexpr size_t kMost = 12;

struct Pole {
  double x, y, z, height, length, width, yaw;
  bool hangs;
  body::Garment cut;
};
Pole pole_of(const Context& ctx, const Json& f) {
  Pole p;
  p.x = f.num("x", 0), p.z = f.num("z", 0), p.y = ctx.height(p.x, p.z);
  p.height = f.num("height", 6), p.length = f.num("length", 1.5), p.width = f.num("width", 1), p.yaw = f.num("yaw", 0);
  p.hangs = f.flag("hangs", false);
  p.cut.kind = "cape", p.cut.fabric = f.text("fabric", "nylon"), p.cut.color = uint32_t(f.num("color", 0));
  return p;
}

}  // namespace

Json Settlement::raise(Context& ctx, const Json& a, int group) {
  Json f = Json::object();
  const double x = a.num("x", ctx.n / 2.), z = a.num("z", ctx.n / 2.);
  if (!(x >= 0 && z >= 0 && x <= ctx.n - 1 && z <= ctx.n - 1)) throw Error("the flag is outside the world");
  f["x"] = x, f["z"] = z;
  const auto within = [&](const char* name, double usual, double lo, double hi) {
    const double v = a.num(name, usual);
    if (!(v >= lo && v <= hi)) throw Error(std::string(name) + " is out of range");
    f[name] = v;
    return v;
  };
  const bool hangs = a.flag("hangs", false);
  const double height = within("height", 6, 1.5, 20), length = within("length", 1.5, .3, 4), width = within("width", 1, .2, 3);
  if ((hangs ? length : width) > height - .5) throw Error("the pole is too short for the cloth");
  const std::string fabric = a.text("fabric", "nylon");
  if (!body::fabric(fabric)) throw Error("unknown fabric '" + fabric + "'");
  f["fabric"] = fabric, f["color"] = double(uint32_t(a.num("color", 0xb03a2e)) & 0xffffff);
  f["hangs"] = hangs, f["yaw"] = a.num("yaw", 0) * M_PI / 180, f["group"] = a.integer("group", group);
  Json& list = ctx.records["settlement.flags"];
  if (!list.is_array()) list = Json::array();
  if (list.size() >= kMost) throw Error("at most 12 flags");
  const Json id = f.get("group");
  list.push(std::move(f)), ctx.touch("settlement.flags");
  Json out = Json::object();
  out["group"] = id, out["flags"] = int(list.size());
  return out;
}

void Settlement::fly(Context& ctx, double dt) {
  const auto it = ctx.records.find("settlement.flags");
  if (it == ctx.records.end() || !it->second.size()) {
    flags_.clear(), flown_.clear();
    return;
  }
  std::vector<Pole> poles;
  std::string now;
  for (const Json& f : it->second.items()) poles.push_back(pole_of(ctx, f)), now += f.dump() + std::to_string(poles.back().y);
  const auto w = ctx.records.find("weather.state");
  const Json weather = w == ctx.records.end() ? Json() : w->second;
  const double to = weather.is_object() ? weather.num("wind_dir", 0) : 0, blow = weather.is_object() ? weather.num("wind_speed", 0) : 0;
  if (now != flown_) {
    flags_.clear(), flown_ = now;
    for (const Pole& p : poles)  // a flag is let go down the wind
      flags_.emplace_back(p.cut, V3{p.x, p.y + p.height - .1, p.z}, p.length, p.width, p.hangs, p.hangs ? p.yaw : std::atan2(std::cos(to), std::sin(to)));
  }
  const Gusts gusts(weather);
  dt = std::min(dt, .25);
  const int parts = std::max(1, int(std::ceil(dt / .02 - 1e-9)));
  for (size_t i = 0; i < flags_.size(); ++i) {
    const V3 air = V3{std::cos(to), 0, std::sin(to)} * (blow * gusts.wind(poles[i].x, poles[i].z));
    for (int p = 0; p < parts; ++p) flags_[i].step(dt / parts, [air](V3) { return air; });
  }
}

void Settlement::present_flags(Context& ctx, Scene& scene) {
  const auto it = ctx.records.find("settlement.flags");
  if (it == ctx.records.end() || !it->second.size()) return;
  fly(ctx, 0);  // the list may have changed since the last tick
  MeshBuilder wood, sewn;
  double tone[3];
  MeshBuilder::rgb(0x6b5a48, 1, tone);
  // A round bar from a to b, closed at its ends.
  const auto bar = [&](V3 a, V3 b, double ra, double rb) {
    constexpr int kSides = 8;
    const V3 way = unit(b - a), u = unit(cross(way, std::fabs(way.y) > .9 ? V3{1, 0, 0} : V3{0, 1, 0})), v = cross(way, u);
    const uint32_t first = uint32_t(wood.m.positions.size() / 3);
    for (int k = 0; k < kSides; ++k) {
      const V3 out = u * std::cos(k * 2 * M_PI / kSides) + v * std::sin(k * 2 * M_PI / kSides), p = a + out * ra, q = b + out * rb;
      wood.vertex(p.x, p.y, p.z, tone), wood.vertex(q.x, q.y, q.z, tone);
    }
    const V3 tip = b + way * rb;
    wood.vertex(tip.x, tip.y, tip.z, tone);
    for (uint32_t k = 0; k < kSides; ++k) {
      const uint32_t p = first + k * 2, q = first + (k + 1) % kSides * 2;
      wood.m.indices.insert(wood.m.indices.end(), {p, q, p + 1, q, q + 1, p + 1, p + 1, q + 1, first + kSides * 2});
    }
  };
  for (const Json& f : it->second.items()) {
    const Pole p = pole_of(ctx, f);
    bar({p.x, p.y - .3, p.z}, {p.x, p.y + p.height, p.z}, .03 + .004 * p.height, .022 + .001 * p.height);
    if (p.hangs) bar({p.x, p.y + p.height - .1, p.z}, V3{p.x, p.y + p.height - .1, p.z} + V3{std::sin(p.yaw), 0, std::cos(p.yaw)} * (p.width + .05), .018, .014);
  }
  Mesh poles = wood.done("flagpoles");
  poles.material = Material{.6f, 0, 0, .3f};
  scene.add(std::move(poles));
  for (const body::Flag& f : flags_) f.draw(sewn);
  scene.add(sewn.done("settlement.cloth"));
}

}  // namespace tessera::settlement
