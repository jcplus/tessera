// Prints, furrows and drifts in snow.
#include "tracks.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace tessera {
namespace {

constexpr size_t kMost = 12000;   // prints; the oldest go first
constexpr size_t kDeep = 24;      // prints that count in one cell, the latest
constexpr double kSlope = .4;     // how wide the side of a print is against its depth
constexpr double kRim = .035;     // how far the snow pushed out lies about it
constexpr double kPushed = .22;   // height of that against the depth of the print
constexpr double kFilled = .8;    // of new snow, what a print fills up by
constexpr double kGone = .003;    // shallower than that is no print
constexpr double kReach = .12;    // metres about a sole that a print changes at most
constexpr int kFinest = 64;       // parts of a cell along each side

// How far a point is inside the outline of a sole, metres, below 0 outside.
// Along the sole u runs from heel to toe, -1..1; across it v is to the outside.
double inside(const Tracks::Print& p, double along, double out) {
  const double half = p.length / 2, u = along / half;
  if (p.hoof) {
    // Two toes side by side with a gap between them, wider apart in front.
    const double wide = p.width / 2, r = std::hypot(u, out / wide), gap = .1 * wide * (1 + u);
    return std::min((1 - r) * std::min(half, wide), std::fabs(out) < gap ? std::fabs(out) - gap * .5 : 1.);
  }
  // Narrower at the heel and the waist, which is cut in from the inside.
  const double ball = eased((u + .35) / .7), heel = eased((-.25 - u) / .5);
  const double wide = p.width / 2 * (.66 + .34 * ball + .1 * heel), in = wide * (1 - .3 * (1 - ball) * (1 - heel));
  const double end = u > 0 ? .42 * p.length : .3 * p.length;  // the ends are round
  const double left = half - std::fabs(along), round = left >= end * .5 ? 1 : left <= 0 ? 0 : std::sqrt(1 - std::pow(1 - left / (end * .5), 2));
  const double w = (out > 0 ? wide : in) * round;
  return left <= 0 ? left - std::max(0., std::fabs(out) - wide * .5) : std::min(w - std::fabs(out), left);
}

struct Dent {
  double down = 0, up = 0, trodden = 0;  // trodden: 0 beside prints .. 1 on their floor
  double lies = 0;                       // drifts and what was piled up
  double height() const { return up * (1 - trodden) - down + lies; }
};
void dent(const Tracks::Print& p, double x, double z, Dent& d) {
  const double dx = x - p.x, dz = z - p.z, c = std::cos(p.yaw), s = std::sin(p.yaw);
  const double along = s * dx + c * dz, left = c * dx - s * dz;
  if (std::fabs(along) > p.length / 2 + kReach || std::fabs(left) > p.width / 2 + kReach) return;
  // Snow never breaks along a clean line.
  const double in = inside(p, along, p.right ? -left : left) - .003 * swells(x * 13, z * 13);
  // The side begins a little outside the sole, as snow gives way about it.
  const double side = clamp(kSlope * p.depth, .012, .035), floor = eased(in / side + .45);
  const double u = 2 * along / p.length, arch = p.hoof ? 0 : std::exp(-std::pow((u + .15) / .22, 2));
  // The pattern of the sole, and what the toes drag out in front as they leave.
  const double lug = p.hoof ? 0 : std::min(.006, .12 * p.depth) * eased(std::sin(along * 150 + 80 * std::fabs(left)) * 2), ahead = eased(along / (.6 * p.length));
  d.trodden = std::max(d.trodden, floor), d.down = std::max(d.down, p.depth * floor * (1 - .14 * arch) - lug * floor);
  d.up = std::max(d.up, kPushed * p.depth * (.9 + .1 * ahead) * clamp(.95 + .6 * layers(x * 9, z * 9, 3), .5, 1) * std::exp(-std::pow(std::min(0., in) / kRim, 2)) * (1 - eased((-in - .08) / .03)));
}

}  // namespace

void Tracks::sort(int n) {
  cells_.clear(), n_ = n;
  for (size_t i = 0; i < prints_.size(); ++i) {
    const Print& p = prints_[i];
    const double r = p.length / 2 + kReach;
    for (int z = std::max(0, int(std::floor(p.z - r))); z <= std::min(n - 2, int(std::floor(p.z + r))); ++z)
      for (int x = std::max(0, int(std::floor(p.x - r))); x <= std::min(n - 2, int(std::floor(p.x + r))); ++x) cells_[z * n + x].push_back(int(i));
  }
}

double Tracks::press(const Context& ctx, Print p) {
  p.snow = float(snow_at(ctx, p.x, p.z)), p.depth = float(sink_in(p.snow));
  if (p.depth < kGone) return 0;
  if (prints_.size() >= kMost) prints_.erase(prints_.begin(), prints_.begin() + long(kMost / 10));
  prints_.push_back(p), sort(ctx.n);
  return p.depth;
}

// Bodies that lie or roll in snow plough it. They rest on what bears them,
// which lies below its surface.
void Tracks::bodies(const Context& ctx) {
  for (auto& [id, r] : rolls_) r.seen = false;
  const auto poses = ctx.tables.find("physics.poses");
  if (poses != ctx.tables.end() && poses->second.comps == 15) {
    const auto& p = poses->second.data;
    std::unordered_map<int, const Json*> known;
    for (const Json& j : ctx.record("physics.bodies").items()) known[j.integer("id", 0)] = &j;
    for (size_t i = 0; i + 14 < p.size(); i += 15) {
      const int id = int(p[i]);
      const V3 at{p[i + 1], p[i + 2], p[i + 3]};
      const auto last = rolls_.find(id);
      if (last != rolls_.end() && len(at - last->second.at) < .02) {
        last->second.seen = true;
        continue;
      }
      const auto of = known.find(id);
      if (of == known.end() || of->second->flag("pinned", false) || snow_at(ctx, at.x, at.z) < .01) continue;
      const Solid s = solid_of(*of->second);
      const double foot = s.least().y, r = std::sqrt(s.extent({1, 0, 0}) * s.extent({0, 0, 1}));
      if (foot > ctx.height(at.x, at.z) + drifts_.height(ctx, at.x, at.z) + .02) continue;
      const V3 middle{at.x, foot + r, at.z};
      if (of->second->flag("upright", false)) {  // on foot: a print each stride
        const double tall = s.most().y - foot;
        if (last != rolls_.end() && std::hypot(at.x - last->second.at.x, at.z - last->second.at.z) < .4 * tall) {
          last->second.seen = true;
          continue;
        }
        const double way = last == rolls_.end() ? 0 : std::atan2(at.x - last->second.at.x, at.z - last->second.at.z);
        Print q;
        q.right = last != rolls_.end() && last->second.at.y > 0;
        const double off = (q.right ? -1 : 1) * tall * .06;
        q.x = float(at.x + std::cos(way) * off), q.z = float(at.z - std::sin(way) * off), q.yaw = float(way), q.length = float(clamp(tall * .15, .05, 1)), q.width = q.length * .38f;
        press(ctx, q), rolls_[id] = {{at.x, q.right ? -1. : 1., at.z}, true};
        continue;
      }
      powder_.plough(ctx, drifts_, last == rolls_.end() ? middle : V3{last->second.at.x, middle.y, last->second.at.z}, middle, r);
      rolls_[id] = {at, true};
    }
  }
  std::erase_if(rolls_, [](const auto& e) { return !e.second.seen; });
}

// Animals on foot: two prints to a stride, as the hind feet come down where
// the fore feet stood.
void Tracks::animals(const Context& ctx) {
  const auto& all = ctx.record("fauna.animals").items();
  if (hooves_.size() != all.size()) hooves_.assign(all.size(), {1e9, 1e9, 0, 1});
  for (size_t i = 0; i < all.size(); ++i) {
    const Json& a = all[i];
    if (a.size() < 11) continue;
    Hoof& h = hooves_[i];
    const double x = a[1].number(), z = a[3].number(), gone = std::hypot(x - h.x, z - h.z), length = a[6].number();
    h.x = x, h.z = z;
    if (gone <= 0 || gone > 2 || length < .15 || snow_at(ctx, x, z) < .01 || std::fabs(a[2].number() - tread_height(ctx, x, z)) > .05) continue;
    h.gone += gone;
    if (h.gone < .3 * length) continue;
    h.gone = std::fmod(h.gone, .3 * length), h.side = -h.side;
    const double yaw = a[4].number(), off = h.side * std::min(.25 * a[7].number(), .2);
    Print p;
    p.hoof = true, p.right = h.side < 0, p.yaw = float(yaw), p.length = float(clamp(length * .06, .02, .3)), p.width = p.length * .8f;
    p.x = float(x + std::cos(yaw) * off), p.z = float(z - std::sin(yaw) * off);
    press(ctx, p);
  }
}

// Things come to rest where the snow bears them. Made anew where that has
// changed by more than half a centimetre.
void Tracks::firm(Context& ctx) {
  const Channel *snow = ctx.find("weather.snow"), *h = ctx.find("terrain.height");
  const bool lies = snow && h && snow->n == ctx.n && std::any_of(snow->data.begin(), snow->data.end(), [](float v) { return v > .01f; });
  if (!lies) return void((ctx.channels.erase("terrain.firm"), lain_.clear()));
  const size_t all = h->data.size();
  bool fresh = lain_.size() != 2 * all + 1 || std::fabs(lain_[2 * all] - drifts_.worn()) > .02;
  for (size_t k = 0; !fresh && k < all; ++k) fresh = lain_[k] != h->data[k] || std::fabs(lain_[all + k] - snow->data[k]) > .005f;
  if (!fresh) return;
  lain_ = h->data, lain_.insert(lain_.end(), snow->data.begin(), snow->data.end()), lain_.push_back(float(drifts_.worn()));
  std::vector<float> out(h->data);
  const int n = ctx.n;
  for (int z = 1; z + 1 < n; ++z)
    for (int x = 1; x + 1 < n; ++x) {
      const size_t k = size_t(z) * n + x;
      if (snow->data[k] > .01f && open_ground(ctx, x, z) && open_ground(ctx, x - 1, z) && open_ground(ctx, x, z - 1) && open_ground(ctx, x - 1, z - 1)) out[k] = float(tread_height(ctx, x, z));
    }
  ctx.channel("terrain.firm").data = std::move(out);
  ctx.touch("terrain.firm");
}

void Tracks::tick(Context& ctx, double dt) {
  const Channel* snow = ctx.find("weather.snow");
  double mean = 0;
  if (snow)
    for (float v : snow->data) mean += v / double(snow->data.size());
  if (mean <= 0 && prints_.empty() && powder_.empty() && lain_.empty() && !ctx.find("terrain.firm")) return void((clock_ = ctx.clock.t, mean_ = 0));
  if (mean <= 0) drifts_.clear();
  const double hours = clock_ < 0 ? 0 : clamp((ctx.clock.t - clock_) / 3600, 0, 240), fell = clock_ < 0 ? 0 : std::max(0., mean - mean_);
  clock_ = ctx.clock.t, mean_ = mean;
  drifts_.tick(ctx, hours, fell);
  const Json& w = ctx.record("weather.state");
  const double wind = w.is_object() ? w.num("wind_speed", 0) : 0, toward = w.is_object() ? w.num("wind_dir", 0) : 0;
  const double blows = wind > 5 && w.num("temperature", 0) < 0 ? 1.5 * hours * std::pow((wind - 2) / 8, 3) : 0;
  const size_t before = prints_.size();
  std::erase_if(prints_, [&](Print& p) {
    const float now = float(snow_at(ctx, p.x, p.z));
    if (now > p.snow) p.depth -= float(kFilled) * (now - p.snow);
    p.depth -= float(.03 * blows * (1 + 2 * eased(p.depth / .09)));  // the deeper, the more shelter
    p.depth = std::min(p.depth, float(sink_in(now))), p.snow = now;
    return p.depth < kGone;
  });
  if (prints_.size() != before || n_ != ctx.n) sort(ctx.n);
  if (!powder_.empty()) {
    if (fell > 0 || blows > 0) powder_.bury(kFilled * fell / .03 + blows, toward, std::min(1., wind / 5));
    if (hours > 0) powder_.thaw(ctx);
  }
  const auto& steps = ctx.record("people.steps").items();
  if (!steps.empty() && steps.back()[0].number() < seen_) seen_ = 0;  // counted anew
  for (const Json& s : steps) {
    if (s.size() < 11 || s[0].number() <= seen_) continue;
    seen_ = s[0].number();
    if (s[10].string() != "snow") continue;
    Print p;
    p.right = s[2].number() > 0, p.x = float(s[3].number()), p.z = float(s[5].number()), p.yaw = float(s[6].number());
    p.length = float(s[8].number()), p.width = float(s[9].number());
    press(ctx, p);
  }
  firm(ctx);
  if (mean > 0) bodies(ctx), animals(ctx);
  powder_.slide(dt);
}

Mesh Tracks::draw(const Context& ctx, const Mesh& ground, const Scene& scene, std::vector<uint8_t>& cut) const {
  Mesh m;
  m.name = "terrain.tracks";
  const int n = ctx.n;
  // Parts of a side for each cell that holds prints.
  std::unordered_map<int, int> parts;
  if (n_ == n)
    for (const auto& [k, who] : cells_) {
      const int x = k % n, z = k / n;
      if (!open_ground(ctx, x, z)) continue;
      const double far = scene.has_eye ? std::hypot(x + .5 - scene.eye[0], ctx.height(x + .5, z + .5) - scene.eye[1], z + .5 - scene.eye[2]) : 12;
      if (const int s = far < 4 ? kFinest : far < 10 ? kFinest / 2 : far < 24 ? kFinest / 4 : far < 50 ? kFinest / 8 : 0) parts[k] = s, cut[size_t(k)] = 1;
    }
  for (const int k : powder_.cells()) {
    const int x = k % n, z = k / n;
    if (!open_ground(ctx, x, z)) continue;
    const double far = scene.has_eye ? std::hypot(x + .5 - scene.eye[0], ctx.height(x + .5, z + .5) - scene.eye[1], z + .5 - scene.eye[2]) : 12;
    if (const int s = far < 10 ? kFinest / 2 : far < 24 ? kFinest / 4 : far < 60 ? kFinest / 8 : 0) parts[k] = std::max(parts[k], s), cut[size_t(k)] = 1;
  }
  const bool drifted = scene.has_eye && drifts_.worn() >= .02;
  constexpr double kFar = 21;
  if (drifted)
    for (int z = std::max(0, int(scene.eye[2] - kFar)); z <= std::min(n - 2, int(scene.eye[2] + kFar)); ++z)
      for (int x = std::max(0, int(scene.eye[0] - kFar)); x <= std::min(n - 2, int(scene.eye[0] + kFar)); ++x) {
        const double far = std::hypot(x + .5 - scene.eye[0], z + .5 - scene.eye[2]);
        if (far > kFar || std::fabs(ctx.height(x, z) - scene.eye[1]) > kFar || snow_at(ctx, x + .5, z + .5) < .12) continue;
        const int k = z * n + x;
        parts[k] = std::max(parts[k], far < 8 ? 16 : 8), cut[size_t(k)] = 1;
      }
  const auto parts_at = [&](int x, int z) {
    const auto it = x < 0 || z < 0 || x + 1 >= n || z + 1 >= n ? parts.end() : parts.find(z * n + x);
    return it == parts.end() ? 1 : it->second;
  };
  const auto offset = [&](double x, double z) {  // of the snow at a point
    // Prints are listed with every cell they reach, so any cell at the point will do.
    const auto it = cells_.find(std::min(n - 2, int(std::floor(z))) * n + std::min(n - 2, int(std::floor(x))));
    Dent d;
    if (it != cells_.end())
      for (size_t i = it->second.size() > kDeep ? it->second.size() - kDeep : 0; i < it->second.size(); ++i) dent(prints_[size_t(it->second[i])], x, z, d);
    if (!powder_.empty()) {
      const double moved = powder_.height(x, z), loose = powder_.loose(x, z);
      d.down += std::max(0., -moved), d.lies = std::max(0., moved);
      if (loose > .02) d.lies += loose * .03 * std::max(0., layers(x * 11, z * 11, 3) - .05);  // crumbs
    }
    if (drifted) d.lies += drifts_.height(ctx, x, z) * (1 - eased((std::hypot(x - scene.eye[0], z - scene.eye[2]) - 14) / 6));
    return d;
  };
  std::vector<int> order;
  for (const auto& [k, s] : parts) order.push_back(k);
  std::sort(order.begin(), order.end());
  std::unordered_map<int64_t, uint32_t> made;  // by place, in the finest parts
  const auto vertex = [&](int i, int j) {
    const auto [it, fresh] = made.emplace(int64_t(j) * n * kFinest + i, uint32_t(m.positions.size() / 3));
    if (!fresh) return it->second;
    const double x = double(i) / kFinest, z = double(j) / kFinest;
    const int a = std::min(n - 2, i / kFinest), b = std::min(n - 2, j / kFinest);
    const double u = x - a, v = z - b;
    // Of the triangle of the plain ground it lies on.
    const int k = b * n + a, at[3] = {u + v <= 1 ? k : k + n + 1, k + 1, k + n};
    const double w[3] = {u + v <= 1 ? 1 - u - v : u + v - 1, u + v <= 1 ? u : 1 - v, u + v <= 1 ? v : 1 - u};
    const auto mixed = [&](const std::vector<float>& of, int comps, int c) {
      double sum = 0;
      for (int t = 0; t < 3; ++t) sum += w[t] * of[size_t(at[t] * comps + c)];
      return sum;
    };
    // Where the plain ground goes on, corners stay as they are there.
    const bool corner = i % kFinest == 0 && j % kFinest == 0;
    const int cx = i / kFinest, cz = j / kFinest;
    const bool plain = corner && (parts_at(cx, cz) == 1 || parts_at(cx - 1, cz) == 1 || parts_at(cx, cz - 1) == 1 || parts_at(cx - 1, cz - 1) == 1);
    const double h = parts_at(cx, cz) > kFinest / 4 || prints_.size() ? .011 : .035;
    const Dent off = plain ? Dent{} : offset(x, z);
    V3 up{mixed(ground.normals, 3, 0), mixed(ground.normals, 3, 1), mixed(ground.normals, 3, 2)};
    if (!plain) {
      const double lo = 1. / kFinest, hi = n - 1 - lo;
      if (x > lo && z > lo && x < hi && z < hi) up.x -= (offset(x + h, z).height() - offset(x - h, z).height()) / (2 * h) * up.y, up.z -= (offset(x, z + h).height() - offset(x, z - h).height()) / (2 * h) * up.y;
    }
    up = unit(up);
    m.positions.insert(m.positions.end(), {float(x), float(mixed(ground.positions, 3, 1) + off.height()), float(z)});
    m.normals.insert(m.normals.end(), {float(up.x), float(up.y), float(up.z)});
    // Less of the sky reaches down there, and what does comes through snow.
    const double dim = 1 - std::exp(-off.down / .09);
    static const double kThrough[3] = {.52, .40, .26};
    for (int c = 0; c < 3; ++c) m.colors.push_back(float(mixed(ground.colors, 3, c) * (1 - kThrough[c] * dim)));
    if (!ground.film.empty()) m.film.push_back(float(mixed(ground.film, 1, 0)));
    return it->second;
  };
  for (const int cell : order) {
    const int x = cell % n, z = cell / n, s = parts[cell], unit_ = kFinest / s;
    // Along a side that a coarser cell shares, only its points are used.
    const int west = std::min(s, parts_at(x - 1, z)), east = std::min(s, parts_at(x + 1, z)), north = std::min(s, parts_at(x, z - 1)), south = std::min(s, parts_at(x, z + 1));
    const auto snap = [&](int t, int to) { return int(std::floor(double(t) * to / s + .5)) * s / to; };
    const auto at = [&](int i, int j) {
      const int a = i, b = j;
      if (a == 0) j = snap(b, west);
      else if (a == s) j = snap(b, east);
      if (b == 0) i = snap(a, north);
      else if (b == s) i = snap(a, south);
      return vertex(x * kFinest + i * unit_, z * kFinest + j * unit_);
    };
    const auto add = [&](uint32_t a, uint32_t b, uint32_t c) {
      if (a != b && b != c && a != c) m.indices.insert(m.indices.end(), {a, b, c});
    };
    for (int j = 0; j < s; ++j)
      for (int i = 0; i < s; ++i) {
        const uint32_t a = at(i, j), b = at(i + 1, j), c = at(i, j + 1), d = at(i + 1, j + 1);
        add(a, c, b), add(b, c, d);
      }
  }
  return m;
}

Json Tracks::save() const {
  Json s = Json::object(), list = Json::array();
  for (const Print& p : prints_) list.push(Json::list<double>({p.x, p.z, p.yaw, p.length, p.width, p.depth, p.snow, double(p.right), double(p.hoof)}));
  s["prints"] = list, s["seen"] = seen_, s["clock"] = clock_, s["mean"] = mean_;
  s["drifts"] = drifts_.save(), s["powder"] = powder_.save();
  Json rolls = Json::array(), hooves = Json::array();
  for (const auto& [id, r] : std::map<int, Roll>(rolls_.begin(), rolls_.end())) rolls.push(Json::list<double>({double(id), r.at.x, r.at.y, r.at.z}));
  for (const Hoof& h : hooves_) hooves.push(Json::list<double>({h.x, h.z, h.gone, double(h.side)}));
  s["rolls"] = rolls, s["hooves"] = hooves;
  return s;
}

void Tracks::load(Context& ctx, const Json& s) {
  clear(), seen_ = 0, clock_ = -1, mean_ = 0;
  if (!s.is_object()) return;
  seen_ = s.num("seen", 0), clock_ = s.num("clock", -1), mean_ = s.num("mean", 0);
  drifts_.load(s.get("drifts")), powder_.load(ctx.n, s.get("powder"));
  for (const Json& e : s.get("rolls").items())
    if (e.size() == 4) rolls_[int(e[0].number())] = {{e[1].number(), e[2].number(), e[3].number()}, true};
  for (const Json& e : s.get("hooves").items())
    if (e.size() == 4) hooves_.push_back({e[0].number(), e[1].number(), e[2].number(), int(e[3].number())});
  for (const Json& e : s.get("prints").items()) {
    if (e.size() < 8 || prints_.size() >= kMost) continue;
    Print p;
    p.x = float(clamp(e[0].number(), 0, ctx.n - 1)), p.z = float(clamp(e[1].number(), 0, ctx.n - 1)), p.yaw = float(e[2].number());
    p.length = float(clamp(e[3].number(), .05, 1)), p.width = float(clamp(e[4].number(), .02, .5));
    p.depth = float(clamp(e[5].number(), 0, 1)), p.snow = float(std::max(0., e[6].number())), p.right = e[7].number() > 0, p.hoof = e.size() > 8 && e[8].number() > 0;
    prints_.push_back(p);
  }
  sort(ctx.n);
}

}  // namespace tessera
