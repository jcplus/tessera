// Treading: what moves sweeps its shape through the turf from where it was to
// where it is. Blades go down as far as its underside and lie the way it went.
#include "trodden.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace tessera {
namespace {

constexpr double kLook = .2;     // seconds between two looks at who is about
constexpr double kStep = .12;    // metres between two places of a sweep
constexpr double kLeap = 6;      // who is farther off than that did not walk there
constexpr double kRise = 1.6;    // seconds in which blades spring up again by two thirds
constexpr double kMend = 5 * 3600;  // game seconds in which what stays bent does
constexpr double kSet = .3;      // of what is left upright, bent for hours by one tread
constexpr double kMostSet = .8;
constexpr double kSeen = .004;   // less than that is upright

}  // namespace

void Trodden::press(const Context& ctx, const Channel& turf, const Solid& solid, V3 from, double dt) {
  const int n = ctx.n;
  const V3 way = solid.p - from;
  const double far = std::hypot(way.x, way.z);
  const V3 low = solid.least(), high = solid.most();
  const int steps = std::max(1, int(std::ceil(far / kStep)));
  const V3 ahead = far > 1e-6 ? V3{way.x / far, 0, way.z / far} : V3{};
  const Columns under(solid);
  auto part = [](double v) { return int(std::floor((v + .5) * kParts)); };
  for (int s = 1; s <= steps; ++s) {
    const V3 back = way * (double(s) / steps - 1);
    for (int j = std::max(0, part(low.z + back.z)); j <= std::min(n * kParts - 1, part(high.z + back.z)); ++j)
      for (int i = std::max(0, part(low.x + back.x)); i <= std::min(n * kParts - 1, part(high.x + back.x)); ++i) {
        const int k = j / kParts * n + i / kParts;
        const float* t = turf.cell(k);
        if (t[0] <= 0 || t[1] <= 0) continue;
        const double x = (i + .5) / kParts - .5, z = (j + .5) / kParts - .5;
        double bottom, top;
        if (!under.at(x - back.x, z - back.z, bottom, top)) continue;
        const double ground = ctx.height(std::max(0.0, x), std::max(0.0, z));
        if (top + back.y < ground) continue;
        const double down = std::min(1 - (bottom + back.y - ground) / t[1], 1.0);
        if (down <= .02) continue;
        Cell& c = cells_[k];
        const size_t q = size_t(j % kParts * kParts + i % kParts);
        Lie& lie = c.lie[q];
        // Out from under it, and along with it when it moves.
        V3 to{x - solid.p.x - back.x, 0, z - solid.p.z - back.z};
        const double out = std::hypot(to.x, to.z), wide = std::max(.05, std::min(solid.half.x, solid.half.z));
        to = to * ((far > 1e-6 ? .6 : 1) / std::max(out, wide)) + ahead;
        const double size = std::hypot(to.x, to.z);
        if (size > 1e-6 && (down >= lie.down || far > 1e-6)) {
          to = to * (1 / size);
          const double share = lie.down > 0 ? down / (down + .35 * lie.down) : 1;
          lie.x += float((to.x - lie.x) * share), lie.z += float((to.z - lie.z) * share);
        }
        float& bent = c.bent[q];
        const double set = c.held[q] > 0 ? 1 - std::exp(-dt / 20) : kSet;  // a tread, or a weight that stays
        if (s == steps || c.held[q] <= 0) bent = float(std::max(double(bent), bent + (kMostSet * down - bent) * set));
        lie.down = std::max(lie.down, float(down)), c.held[q] = float(kLook * 1.3);
      }
  }
}

bool Trodden::tick(const Context& ctx, double dt) {
  const Channel* turf = ctx.find("flora.turf");
  const double now = ctx.clock.t, gone = seen_ < 0 ? 0 : std::max(0.0, now - seen_);
  seen_ = now;
  if (!turf || turf->n != ctx.n || turf->comps != 4) {
    cells_.clear(), tracks_.clear();
    return false;
  }
  bool rising = false;
  const float spring = float(std::exp(-dt / kRise)), mend = float(std::exp(-gone / kMend));
  for (auto it = cells_.begin(); it != cells_.end();) {
    Cell& c = it->second;
    bool any = false;
    for (size_t q = 0; q < c.lie.size(); ++q) {
      Lie& l = c.lie[q];
      if (l.down <= 0) continue;
      const float mended = c.bent[q] * (1 - mend);
      c.bent[q] -= mended;
      if (c.held[q] > 0) c.held[q] -= float(dt);
      else {
        l.down -= mended;
        const float over = (l.down - c.bent[q]) * spring;
        rising |= over > kSeen;
        l.down = c.bent[q] + (over > kSeen ? over : 0);
        if (l.down < kSeen) l = {}, c.bent[q] = 0, c.held[q] = 0;
      }
      any |= l.down > 0;
    }
    if (any && turf->cell(it->first)[0] > 0) ++it;
    else it = cells_.erase(it);
  }

  wait_ -= dt;
  const bool look = wait_ <= 1e-9;
  if (look) wait_ = kLook;
  std::map<std::pair<int, int>, V3> tracks;
  auto tread = [&](int kind, int id, const Solid& s) {
    const auto was = tracks_.find({kind, id});
    V3 from = was == tracks_.end() ? s.p : was->second;
    if (std::hypot(s.p.x - from.x, s.p.y - from.y, s.p.z - from.z) > kLeap) from = s.p;
    const bool moved = std::hypot(s.p.x - from.x, s.p.y - from.y, s.p.z - from.z) > 1e-3;
    // Small moves add up until the next look.
    if (moved || look) press(ctx, *turf, s, from, look ? kLook : dt), tracks[{kind, id}] = s.p;
    else tracks[{kind, id}] = from;
  };
  for (const Living& a : persons(ctx)) {
    Solid s = a.solid;
    if (s.q.w > .99) s.half.x *= .8, s.half.z *= .8, s.half.y += a.solid.half.x - s.half.x;  // legs are narrower than arms and shoulders
    tread(0, a.id, s);
  }
  const Json& herd = ctx.record("fauna.animals");
  for (const Living& a : animals(ctx)) {  // the trunk, and the legs below it as wide as they stand
    Solid s = a.solid;
    const double feet = herd[size_t(a.id)][2].number(), top = s.p.y + s.half.y;
    s.half.x *= .85, s.half.z *= .85, s.half.y = (top - feet) / 2, s.p.y = (top + feet) / 2;
    if (s.half.y > 0) tread(1, a.id, s);
  }
  for (const Json& m : ctx.record("fauna.riders").items()) {
    const double yaw = m.num("yaw", 0);
    Solid s;
    s.half = {m.num("width", .5) * .42, .5, m.num("length", 2) * .42}, s.p = {m.num("x", 0), m.num("y", 0) + .5, m.num("z", 0)};
    s.q = {{0, std::sin(yaw / 2), 0}, std::cos(yaw / 2)};
    tread(3, int(m.num("id", 0)), s);
  }
  for (const Json& b : ctx.record("physics.bodies").items()) tread(2, int(b.num("id", -1)), solid_of(b));
  tracks_ = std::move(tracks);
  return rising;
}

const std::array<Trodden::Lie, Trodden::kParts * Trodden::kParts>* Trodden::at(int cell) const {
  const auto it = cells_.find(cell);
  return it == cells_.end() ? nullptr : &it->second.lie;
}

Json Trodden::stats() const {
  double area = 0;
  for (const auto& [k, c] : cells_)
    for (const Lie& l : c.lie) area += l.down;
  Json r = Json::object();
  r["cells"] = cells_.size(), r["flat_m2"] = area / (kParts * kParts);
  return r;
}

Json Trodden::save() const {
  std::vector<int> keys;
  for (const auto& [k, c] : cells_) keys.push_back(k);
  std::sort(keys.begin(), keys.end());
  Json s = Json::object(), cells = Json::array(), tracks = Json::array();
  for (int k : keys) {
    const Cell& c = cells_.at(k);
    for (size_t q = 0; q < c.lie.size(); ++q)
      if (c.lie[q].down > 0) cells.push(Json::list<double>({double(k), double(q), c.lie[q].down, c.lie[q].x, c.lie[q].z, c.bent[q], c.held[q]}));
  }
  for (const auto& [who, p] : tracks_) tracks.push(Json::list<double>({double(who.first), double(who.second), p.x, p.y, p.z}));
  s["parts"] = cells, s["tracks"] = tracks, s["wait"] = wait_, s["seen"] = seen_;
  return s;
}

void Trodden::load(const Json& s, int n) {
  clear();
  if (!s.is_object()) return;
  for (const Json& e : s.get("parts").items()) {
    if (e.size() < 7) continue;
    const double k = e[0].number(), q = e[1].number();
    if (!(k >= 0 && k < double(n) * n && q >= 0 && q < kParts * kParts)) continue;
    Cell& c = cells_[int(k)];
    const size_t i = size_t(q);
    c.lie[i] = {float(clamp(e[2].number(), 0, 1)), float(clamp(e[3].number(), -1, 1)), float(clamp(e[4].number(), -1, 1))};
    c.bent[i] = float(clamp(e[5].number(), 0, 1)), c.held[i] = float(clamp(e[6].number(), 0, 1));
  }
  for (const Json& e : s.get("tracks").items())
    if (e.size() >= 5) tracks_[{int(e[0].number()), int(e[1].number())}] = {e[2].number(), e[3].number(), e[4].number()};
  wait_ = clamp(s.num("wait", 0), 0, kLook), seen_ = s.num("seen", -1);
}

}  // namespace tessera
