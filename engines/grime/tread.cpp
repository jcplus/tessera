// Whoever walks through slime: it holds their feet and slows them, and as a
// foot comes up it draws strings out of what lies there, that thin and part.
#include "grime.hpp"

namespace tessera::grime {
namespace {
constexpr double kHolds = .0009;  // m of slime that a sole does not feel
}

// How fast one can walk in slime so deep: each step has to be drawn out of it.
double Mire::fastest(double deep) { return .75 + 3.35 * std::exp(-std::max(0., deep - kHolds) / .0011); }

void Mire::feet(int body, V3 left, V3 right) {
  Walker& w = walkers_[body];
  w.told = true, w.sole[0] = left, w.sole[1] = right;
}

void Mire::step(Context& ctx, const Around& around, Slimes& slime, double dt) {
  std::erase_if(walkers_, [&](const auto& w) { return !around.find(w.first); });
  for (const Around::Thing& t : around.things()) {
    if (!t.upright) continue;
    const V3 p = t.solid.p;
    const bool on = p.x > 0 && p.z > 0 && p.x < ctx.n - 1 && p.z < ctx.n - 1 && t.solid.least().y < ctx.height(p.x, p.z) + .15;
    double deep = 0;
    if (on)
      for (const auto& [dx, dz] : {std::pair{0., 0.}, std::pair{.13, 0.}, std::pair{-.13, 0.}, std::pair{0., .13}, std::pair{0., -.13}}) deep += slime.deep(p.x + dx, p.z + dz) / 5;
    const auto it = walkers_.find(t.id);
    if (it == walkers_.end() && deep < kHolds) continue;
    Walker& w = it == walkers_.end() ? walkers_[t.id] : it->second;
    // It takes hold at once and lets go after a step or two.
    w.deep += (deep - w.deep) * (1 - std::exp(-dt / (deep > w.deep ? .08 : .45)));
    if (w.told) draw(ctx, slime, w, dt);
  }
  Table& m = ctx.tables["grime.mire"];
  m.comps = 3, m.data.clear();
  for (const auto& [id, w] : walkers_)
    if (w.deep > kHolds) m.data.insert(m.data.end(), {float(id), float(w.deep), float(fastest(w.deep))});
}

void Mire::draw(const Context& ctx, Slimes& slime, Walker& w, double dt) {
  for (int side = 0; side < 2; ++side) {
    const V3 sole = w.sole[side];
    if (sole.x < 0 || sole.z < 0 || sole.x > ctx.n - 1 || sole.z > ctx.n - 1) continue;
    const double up = sole.y - ctx.height(sole.x, sole.z);
    if (up < .022) {
      // It stands in it: what it treads on sticks to it.
      w.under[side] = slime.deep(sole.x, sole.z), w.stood[side] = sole, w.drawn[side] = false;
    } else if (!w.drawn[side] && w.under[side] > kHolds) {
      w.drawn[side] = true;
      const double much = std::min(1., (w.under[side] - kHolds) / .003);
      for (int k = 0; k < kStrings; ++k) {
        String& s = w.strings[side][k];
        const double a = dice_() * 2 * M_PI, far = std::sqrt(dice_());
        s = {}, s.off = {.036 * far * std::cos(a), 0, .036 * far * std::sin(a)};
        s.foot = w.stood[side] + s.off * (1.2 + .6 * dice_()), s.foot.y = ctx.height(clamp(s.foot.x, 0, ctx.n - 1), clamp(s.foot.z, 0, ctx.n - 1));
        s.r = (.0025 + .0065 * dice_() * dice_()) * (.5 + .8 * much), s.most = (.09 + .34 * dice_() * dice_()) * (.5 + .8 * much), s.live = true;
      }
    }
    for (String& s : w.strings[side]) {
      if (!s.live) continue;
      s.age += dt;
      const V3 end = sole + s.off;
      const double far = len(end - s.foot);
      if (s.parted < 0) {
        s.length = std::max(s.length, far);
        // The neck of it thins the more it is drawn; then it parts.
        if (far > s.most || s.age > 1.6 || (up < .022 && s.age > .2)) s.parted = 0;
      } else if ((s.parted += dt / .55) > 1) s.live = false;
    }
  }
}

void Mire::rows(std::vector<float>& out) const {
  for (const auto& [id, w] : walkers_) {
    if (!w.told) continue;
    for (int side = 0; side < 2; ++side)
      for (const String& s : w.strings[side]) {
        const V3 end = w.sole[side] + s.off;
        const double thin = s.live ? std::clamp(1 - s.length / (s.most * 1.15), .1, 1.) : 0;
        out.insert(out.end(), {float(s.foot.x), float(s.foot.y), float(s.foot.z), s.live ? float(s.r) : 0.f, float(end.x), float(end.y), float(end.z), float(thin), float(std::max(0., s.parted)), float(id), float(side)});
      }
  }
}

// As pieces of thread, for hosts that draw meshes.
void Mire::pieces(std::vector<float>& out) const {
  std::vector<float> all;
  rows(all);
  for (size_t i = 0; i + kPull <= all.size(); i += kPull) {
    const float* s = &all[i];
    if (s[3] <= 0) continue;
    const V3 a{s[0], s[1], s[2]}, b{s[4], s[5], s[6]};
    constexpr int kParts = 6;
    for (int k = 0; k < kParts; ++k) {
      const auto at = [&](double u) { return a * (1 - u) + b * u; };
      const auto wide = [&](double u) {
        const double neck = s[7] + (1 - s[7]) * std::pow(std::fabs(2 * u - 1), 1.6), gap = s[8] > 0 && std::fabs(u - .55) < s[8] * .55 ? 0 : 1;
        return float(s[3] * neck * gap * (1 - s[8]));
      };
      const V3 p = at(double(k) / kParts), q = at(double(k + 1) / kParts);
      out.insert(out.end(), {float(p.x), float(p.y), float(p.z), wide(double(k) / kParts), float(q.x), float(q.y), float(q.z), wide(double(k + 1) / kParts), 1.f});
    }
  }
}

Json Mire::save() const {
  Json all = Json::array();
  for (const auto& [id, w] : walkers_) {
    std::vector<double> v{double(id), w.deep, double(w.told)};
    for (int side = 0; side < 2; ++side) {
      v.insert(v.end(), {w.sole[side].x, w.sole[side].y, w.sole[side].z, w.stood[side].x, w.stood[side].y, w.stood[side].z, w.under[side], double(w.drawn[side])});
      for (const String& s : w.strings[side]) v.insert(v.end(), {s.off.x, s.off.z, s.foot.x, s.foot.y, s.foot.z, s.r, s.most, s.length, s.age, s.parted, double(s.live)});
    }
    all.push(Json::list(v));
  }
  Json r = Json::object();
  r["walkers"] = std::move(all), r["dice"] = double(dice_.s);
  return r;
}

void Mire::load(const Json& j) {
  walkers_.clear(), dice_.s = uint32_t(j.num("dice", 5));
  for (const Json& e : j.get("walkers").items()) {
    if (e.size() != 3 + 2 * (8 + size_t(kStrings) * 11)) throw Error("a walker in the snapshot is broken");
    size_t i = 0;
    const auto next = [&] { return e[i++].number(); };
    Walker& w = walkers_[int(next())];
    w.deep = next(), w.told = next() != 0;
    for (int side = 0; side < 2; ++side) {
      for (V3* p : {&w.sole[side], &w.stood[side]}) p->x = next(), p->y = next(), p->z = next();
      w.under[side] = next(), w.drawn[side] = next() != 0;
      for (String& s : w.strings[side]) s.off.x = next(), s.off.z = next(), s.foot.x = next(), s.foot.y = next(), s.foot.z = next(), s.r = next(), s.most = next(), s.length = next(), s.age = next(), s.parted = next(), s.live = next() != 0;
    }
  }
}

}  // namespace tessera::grime
