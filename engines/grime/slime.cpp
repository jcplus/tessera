// Slime, a thick fluid: a film that oozes from the skin and creeps down it by
// its weight, strings that take what the underside can hold no longer, drops,
// and what lies on the ground as a fine field of thickness in tiles. The same tiles hold
// where dust was swept off. Whoever goes there carries some of it along.
#include <array>

#include "grime.hpp"

namespace tessera::grime {

float* Slimes::cell(int i, int j, bool swept, bool make) {
  const std::pair<int, int> at{int(std::floor(double(i) / kSide)), int(std::floor(double(j) / kSide))};
  auto it = tiles_.find(at);
  if (it == tiles_.end()) {
    if (!make || tiles_.size() >= 2000) return nullptr;
    it = tiles_.emplace(at, Tile{}).first;
    // Each runs at its own times, so that not all fall into one step.
    it->second.owed = .19 * (((at.first * 5 + at.second * 3) % 7 + 7) % 7) / 7.;
  }
  if (make) it->second.runs = it->second.fresh = true;
  const size_t k = size_t(j - at.second * kSide) * kSide + size_t(i - at.first * kSide);
  return &(swept ? it->second.swept : it->second.slime)[k];
}
float Slimes::peek(int i, int j, bool swept) const {
  const float* c = const_cast<Slimes*>(this)->cell(i, j, swept, false);
  return c ? *c : 0.f;
}
double Slimes::deep(double x, double z) const { return peek(int(std::floor(x / kCell)), int(std::floor(z / kCell)), false); }

namespace {
// Runs over the cells of a patch with an uneven rim; `f` gets 0..1.
template <class F>
void patch(double x, double z, double r, double cell, F&& f) {
  const int i0 = int(std::floor((x - r * 1.35) / cell)), i1 = int(std::floor((x + r * 1.35) / cell)), j0 = int(std::floor((z - r * 1.35) / cell)), j1 = int(std::floor((z + r * 1.35) / cell));
  for (int j = j0; j <= j1; ++j)
    for (int i = i0; i <= i1; ++i) {
      const double px = (i + .5) * cell, pz = (j + .5) * cell, rough = .55 * noise3({px * 1.1, pz * 1.1, 4}) + .45 * noise3({px * 3.7, pz * 3.7, 9});
      const double at = std::hypot(px - x, pz - z) / std::max(r * (.55 + .85 * rough), cell * .75);
      if (at < 1) f(i, j, eased((1 - at) * 2.5));
    }
}
}  // namespace

void Slimes::spill(double x, double z, double r, double deep) {
  patch(x, z, r, kCell, [&](int i, int j, double w) {
    if (float* c = cell(i, j, false, true)) {
      const float was = *c;
      *c = std::max(was, std::min(.12f, was + float(deep * w))), made_ += double(*c - was) * kCell * kCell;
    }
  });
  changed_ = true;
}
void Slimes::sweep(double x, double z, double r, double much) {
  patch(x, z, r, kCell, [&](int i, int j, double w) {
    if (float* c = cell(i, j, true, true)) *c = std::max(*c, float(much * w));
  });
  changed_ = true;
}

Json Slimes::window(const Context& ctx, const Json& a) {
  Json r = Json::object();
  if (a.flag("remove", false)) return n_ = 0, r["removed"] = true, r;
  const double size = number(a, "size", 48, 4, 100), x = number(a, "x", ctx.n / 2., -1e5, 1e5), z = number(a, "z", ctx.n / 2., -1e5, 1e5);
  n_ = int(std::ceil(size / kCell)), follow_ = a.integer("follow", 0);
  x0_ = int(std::floor(x / kCell)) - n_ / 2, z0_ = int(std::floor(z / kCell)) - n_ / 2, changed_ = true, since_ = 1;
  r["cells"] = n_, r["cell"] = kCell;
  return r;
}

// A sheet of a fluid that stands still under a small load (Bingham): the flux
// goes with the third power of its thickness, less the part that does not shear.
double Slimes::creep(double deep, double slope) {
  const double load = kDense * 9.81 * std::fabs(slope) * deep;
  if (load <= kHolds) return 0;
  const double b = kHolds / load;
  return std::copysign(kDense * 9.81 * std::fabs(slope) * deep * deep * deep / (3 * kStiff) * (1 - b) * (1 - b) * (1 + b / 2), slope);
}

// All of `volume` onto the cells about a place.
void Slimes::pour(double x, double z, double volume) {
  if (!(volume > 0)) return;
  double sum = 0;
  const double r = std::max(.09, 1.5 * std::cbrt(volume));
  patch(x, z, r, kCell, [&](int, int, double w) { sum += w; });
  double put = 0;
  if (sum > 0)
    patch(x, z, r, kCell, [&](int i, int j, double w) {
      const double part = volume * w / sum;
      if (float* c = cell(i, j, false, true)) *c += float(part / (kCell * kCell)), put += part;
    });
  elsewhere_ += volume - put, changed_ = true;
}

namespace {
// Its film: cells round the longest axis of a solid, each with a way out, the
// ways round and along, and its size.
struct Skin {
  int axis = 2;
  double half = 1, girth = 1;  // half its length, its mean radius
  explicit Skin(const Solid& s) {
    const V3 h = s.half;
    axis = h.x > h.y && h.x > h.z ? 0 : h.y > h.z ? 1 : 2;
    half = axis == 0 ? h.x : axis == 1 ? h.y : h.z;
    girth = axis == 0 ? (h.y + h.z) / 2 : axis == 1 ? (h.z + h.x) / 2 : (h.x + h.y) / 2;
    if (s.shape == Solid::Shape::Capsule) axis = 1, half = h.y + h.x, girth = h.x;
  }
  static double wide(double t) { return std::pow(std::max(.02, 1 - std::pow(std::fabs(t), 2.5)), .52); }
};
}  // namespace

// m3 of the film on a skin.
double Slimes::on_skin(const Solid& s, const Slimy& o) const {
  const Skin skin(s);
  double on = 0;
  for (int j = 0; j < kAlong; ++j)
    for (int i = 0; i < kRound; ++i) on += o.film[size_t(j) * kRound + size_t(i)] * 2 * M_PI * skin.girth * Skin::wide((j + .5) * 2 / kAlong - 1) / kRound * 2 * skin.half / kAlong;
  return on;
}

// Takes a share of what lies about a place, `most` m3 at the most; what it got.
double Slimes::lift(double x, double z, double r, double most, double share) {
  double got = 0;
  patch(x, z, r, kCell, [&](int i, int j, double w) {
    float* c = cell(i, j, false, false);
    if (!c) return;
    c = cell(i, j, false, true);
    const double by = std::min(*c * share * w, std::max(0., most - got) / (kCell * kCell));
    *c -= float(by), got += by * kCell * kCell;
  });
  return got;
}

bool Slimes::root(const Context& ctx, Around& around, const Around::Thing& t, Drip& o, Rng& r) const {
  const Solid& s = t.solid;
  const V3 lo = s.least(), hi = s.most();
  const double size = s.boundRadius() * 2;
  for (int k = 0; k < 6; ++k) {
    const V3 from{lo.x + (hi.x - lo.x) * (.08 + .84 * r()), lo.y - 1, lo.z + (hi.z - lo.z) * (.08 + .84 * r())};
    const double d = ray(s, from, {0, 1, 0});
    if (!std::isfinite(d)) continue;
    const V3 p = from + V3{0, d + o.r * 1.5, 0};
    o.top = hold_at(around, t.id, p);
    const double down = around.ray(ctx, p + V3{0, -o.r * 3 - size * .02, 0}, {0, -1, 0}, 400), land = ctx.height(p.x, p.z);
    // What lies closer below than a string is thick touches it: nothing hangs lower than that.
    o.floor = std::min(p.y, std::isfinite(down) ? std::max(land, p.y - o.r * 3 - size * .02 - down) : land);
    o.ground = o.floor - land < .05;
    for (int i = 0; i < kKnots; ++i) o.p[i] = o.was[i] = p + V3{0, -o.length * i / (kKnots - 1), 0};
    return true;
  }
  return false;
}

Json Slimes::add(Context& ctx, Around& around, const Json& a) {
  const Around::Thing* t = around.find(a.integer("of", 0));
  if (!t) throw Error("no body " + std::to_string(a.integer("of", 0)));
  const Solid& s = t->solid;
  const V3 lo = s.least(), hi = s.most();
  const double size = s.boundRadius() * 2, much = number(a, "much", .6, 0, 1);
  const int want = a.integer("drips", 6);
  if (want < 0 || want > 200 || drips_.size() + size_t(want) > 2000) throw Error("drips must be 0..200, 2000 for all bodies");
  const double thick = number(a, "thick", .005 * std::pow(size, .5), 1e-4, 1), pool = number(a, "pool", -1, -1, 100);
  Rng r(uint32_t(a.integer("seed", t->id * 131 + 7)));
  remove(t->id);
  Slimy own;
  own.body = t->id, own.much = much, own.full = .0045 * much * std::pow(size, .3);
  // As much comes as keeps the sheet that thick half way round.
  own.comes = much > 0 ? kDense * 9.81 * own.full * own.full * own.full / (3 * kStiff) / (M_PI * Skin(s).girth) : 0;
  own.film.assign(size_t(kRound) * kAlong, 0.f);
  int hung = 0;
  for (int k = 0; k < want * 4 && hung < want; ++k) {
    Drip o;
    o.r = thick * (.4 + r() * r()), o.most = o.r * (60 + 170 * r());
    if (!root(ctx, around, *t, o, r)) continue;
    // Begun long ago.
    V3 top;
    held(around, o.top, top);
    if (r() < .6) o.length = r() * std::clamp(top.y - o.floor, 0., o.most);
    o.holds = o.length * M_PI * .36 * o.r * o.r, made_ += o.holds;
    for (int i = 0; i < kKnots; ++i) o.p[i] = o.was[i] = top + V3{0, -o.length * i / (kKnots - 1), 0};
    drips_.push_back(o), ++hung;
  }
  // It has oozed for long: what it shed meanwhile is what lies about below.
  const double hours = std::max(600., 3 * M_PI * Skin(s).girth * own.full / std::max(1e-12, own.comes * M_PI * Skin(s).girth));
  for (int k = 0; k < 160 && much > 0; ++k) ooze(ctx, around, *t, own, std::min(20., hours / 160), false);
  made_ += own.on = on_skin(s, own);
  slimy_.push_back(std::move(own));
  const double gap = lo.y - ctx.height(s.p.x, s.p.z), wide = pool >= 0 ? pool : gap < size * .15 ? size * .05 : gap < size * 2 ? size * .025 : 0;
  if (wide > 0 && std::max(lo.y - 1, 0.) < 1e5) {
    const int spots = pool == 0 ? 0 : std::clamp(int(size / std::max(wide, .05)), 6, 30);
    for (int k = 0; k < spots; ++k) {
      // Beside and under what is lowest of it.
      const V3 at{lo.x + (hi.x - lo.x) * r(), lo.y - 1, lo.z + (hi.z - lo.z) * r()};
      const double d = ray(s, at, {0, 1, 0});
      if (!std::isfinite(d) || d - 1 > (hi.y - lo.y) * .45) continue;
      const double e = wide * (.5 + r());
      spill(at.x, at.z, e, std::min(.016, .003 + .008 * e)), sweep(at.x, at.z, e * 1.1, 1);
    }
  }
  Json out = Json::object();
  out["drips"] = hung;
  return out;
}

// The film on its skin creeps down for dt; what its underside can bear no more
// goes to the strings there, and what comes down to the floor onto the floor.
void Slimes::ooze(const Context& ctx, const Around& around, const Around::Thing& t, Slimy& s, double dt, bool sheds) {
  const Skin skin(t.solid);
  const V3 down = t.solid.q.inv_rotate({0, -1, 0});
  const double dl = 2 * skin.half / kAlong, da = 2 * M_PI / kRound;
  const auto id = [](int i, int j) { return size_t(j) * kRound + size_t((i + kRound) % kRound); };
  const auto way = [&](double x, double y, double z) { return skin.axis == 2 ? V3{x, y, z} : skin.axis == 1 ? V3{x, z, y} : V3{z, x, y}; };
  const auto wide = [&](int j) { return skin.girth * Skin::wide((j + .5) * 2 / kAlong - 1); };
  const auto lean = [&](int j) { const double t0 = (j + .5) * 2 / kAlong - 1, e = 1. / kAlong; return skin.girth * (Skin::wide(std::min(1., t0 + e)) - Skin::wide(std::max(-1., t0 - e))) / dl; };
  // Where what comes off each cell goes, found anew when it has turned.
  if (sheds && (s.to.empty() || dot(down, s.down) < .985 || (s.mapped -= dt) < 0)) {
    s.to.assign(s.film.size(), -1), s.down = down, s.mapped = t.pinned ? 1e9 : 4;
    std::vector<std::pair<int, V3>> tops;
    for (size_t k = 0; k < drips_.size(); ++k)
      if (V3 p; drips_[k].top.body == s.body && held(around, drips_[k].top, p)) tops.push_back({int(k), p});
    for (int j = 0; j < kAlong; ++j)
      for (int i = 0; i < kRound; ++i) {
        const double a = (i + .5) * da, r = wide(j), z = ((j + .5) * 2 / kAlong - 1) * skin.half, l = lean(j);
        const V3 out = unit(way(std::cos(a), std::sin(a), -l)), at = t.solid.p + t.solid.q.rotate(way(std::cos(a) * r, std::sin(a) * r, z));
        if (dot(out, down) < .1) continue;
        if (at.x > 0 && at.z > 0 && at.x < ctx.n - 1 && at.z < ctx.n - 1 && at.y - ctx.height(at.x, at.z) < skin.girth * .45) { s.to[id(i, j)] = -2; continue; }
        if (dot(out, down) < .45) continue;
        double best = 1e30;
        for (const auto& [k, p] : tops)
          if (const double d = dot(p - at, p - at); d < best) best = d, s.to[id(i, j)] = k;
      }
  }
  std::vector<float> was = s.film;
  const auto flows = [&](size_t from, size_t to, double flux, double edge, double size_from, double size_to) {
    // Upstream decides; no more than a part of what is there goes in one step.
    const double volume = std::min(flux * edge * dt, .3 * was[from] * size_from);
    s.film[from] -= float(volume / size_from), s.film[to] += float(volume / size_to);
  };
  for (int j = 0; j < kAlong; ++j) {
    const double r = wide(j), side = r * da, size = side * dl;
    for (int i = 0; i < kRound; ++i) {
      const size_t c = id(i, j);
      const double a = (i + .5) * da, l = lean(j);
      // Glands in patches, more of them on the back; they well up and rest.
      const double beds = noise3({std::cos(a) * 1.7 + s.body, std::sin(a) * 1.7, j * .45}), beat = noise3({j * .31 + 9, i * .4, s.due * .02 + s.body});
      const double comes = s.comes * (.35 + 2.6 * clamp((beds - .38) * 3, 0, 1)) * (.5 + beat) * dt;
      s.film[c] += float(comes);
      if (sheds) made_ += comes * size;
      const V3 round = way(-std::sin(a + da / 2), std::cos(a + da / 2), 0), along = unit(way(std::cos(a) * l, std::sin(a) * l, 1));
      const double pull = dot(down, round);
      const size_t n = id(i + 1, j), up = pull > 0 ? c : n, to = pull > 0 ? n : c;
      if (was[up] > 0) flows(up, to, std::fabs(creep(was[up], pull)), dl, size, size);
      if (j + 1 < kAlong) {
        const double pulls = dot(down, along), size2 = wide(j + 1) * da * dl;
        const size_t m = id(i, j + 1);
        const bool on = pulls > 0;
        if (was[on ? c : m] > 0) flows(on ? c : m, on ? m : c, std::fabs(creep(was[on ? c : m], pulls)), std::min(side, wide(j + 1) * da), on ? size : size2, on ? size2 : size);
      }
    }
  }
  // What hangs below holds on by its firmness and its skin, up to so much.
  const double bears = kHolds / (kDense * 9.81) + .0022, goes = 1 - std::exp(-dt / 6);
  for (int j = 0; j < kAlong; ++j)
    for (int i = 0; i < kRound; ++i) {
      float& h = s.film[id(i, j)];
      const double size = wide(j) * da * dl;
      if (!sheds) {
        h = std::min(h, float(2.2 * s.full + bears));
        continue;
      }
      const int to = s.to[id(i, j)];
      if (to == -1) continue;
      const double over = (h - (to == -2 ? kHolds / (kDense * 9.81) : bears)) * goes;
      if (over <= 0) continue;
      h -= float(over);
      if (to == -2) {
        const double a = (i + .5) * da, z = ((j + .5) * 2 / kAlong - 1) * skin.half;
        const V3 at = t.solid.p + t.solid.q.rotate(way(std::cos(a) * wide(j) * 1.04, std::sin(a) * wide(j) * 1.04, z));
        pour(at.x, at.z, over * size);
      } else drips_[size_t(to)].feed += over * size;
    }
  s.on = on_skin(t.solid, s);
}

int Slimes::remove(int body) {
  const size_t had = slimy_.size();
  // What was on it goes with it.
  std::erase_if(slimy_, [&](const Slimy& s) { return (!body || s.body == body) && (elsewhere_ += s.on, true); });
  std::erase_if(drips_, [&](const Drip& d) { return (!body || d.top.body == body) && (elsewhere_ += d.holds + d.feed, true); });
  return int(had - slimy_.size());
}

void Slimes::clear() {
  slimy_.clear(), drips_.clear(), drops_.clear(), loads_.clear(), tiles_.clear();
  shown_[0] = 0, dust_ = 0, made_ = dried_ = elsewhere_ = 0, n_ = 0, follow_ = 0, changed_ = false;
}

// It creeps from where its surface stands higher to where it stands lower, down
// slopes and off its own heaps by the same law as on the skin, and dries.
void Slimes::run(const Context& ctx, double dt) {
  std::vector<std::pair<std::pair<int, int>, Tile*>> all;
  for (auto& [at, t] : tiles_)
    if (t.runs && (t.owed += dt) >= .19) all.push_back({at, &t});
  const auto ground = [&](const std::pair<int, int>& at, Tile& t) -> std::vector<float>& {
    if (t.land.empty()) {
      t.land.resize(t.slime.size());
      for (int j = 0; j < kSide; ++j)
        for (int i = 0; i < kSide; ++i) t.land[size_t(j) * kSide + size_t(i)] = float(ctx.height(clamp((at.first * kSide + i + .5) * kCell, 0, ctx.n - 1), clamp((at.second * kSide + j + .5) * kCell, 0, ctx.n - 1)));
    }
    return t.land;
  };
  for (auto& [at, tile] : all) {
    Tile& t = *tile;
    const std::vector<float>& land = ground(at, t);
    double most = 0;
    dt = t.owed, t.owed = 0;
    const double dries = std::exp(-dt / kDries);
    const int i0 = at.first * kSide, j0 = at.second * kSide;
    for (int j = 0; j < kSide; ++j)
      for (int i = 0; i < kSide; ++i) {
        const size_t c = size_t(j) * kSide + size_t(i);
        float& h = t.slime[c];
        if (i + 1 < kSide && j + 1 < kSide && h <= 0 && t.slime[c + 1] < 8e-4f && t.slime[c + kSide] < 8e-4f) continue;
        if (h > 0) dried_ += h * (1 - dries) * kCell * kCell, h *= float(dries), most = std::max(most, double(h) * 1e-3);
        for (const auto& [di, dj] : {std::pair{1, 0}, std::pair{0, 1}}) {
          const bool in = i + di < kSide && j + dj < kSide;
          Tile* beside = &t;
          size_t k = size_t(j + dj) * kSide + size_t(i + di);
          if (!in) {
            const auto it = tiles_.find({at.first + di, at.second + dj});
            if (h < 8e-4f && it == tiles_.end()) continue;
            if (it == tiles_.end()) {
              if (!cell(i0 + i + di, j0 + j + dj, false, true)) continue;
              beside = &tiles_.at({at.first + di, at.second + dj});
            } else beside = &it->second;
            k = size_t(dj ? 0 : j) * kSide + size_t(di ? 0 : i);
          }
          float& o = beside->slime[k];
          if (std::max(h, o) < 8e-4f) continue;
          const float there = in ? land[k] : ground({at.first + di, at.second + dj}, *beside)[k];
          const double fall = (land[c] + h) - (there + o), up = fall > 0 ? h : o, steep = fall / kCell;
          double by = std::fabs(creep(up, steep / std::sqrt(1 + steep * steep))) * dt / kCell;
          by = std::copysign(std::min({by, .22 * std::fabs(fall), .22 * up}), fall);
          if (by == 0) continue;
          h -= float(by), o += float(by), most = std::max(most, std::fabs(by));
          if (!in) beside->runs = beside->fresh = true;
        }
      }
    if ((t.unseen += most) > 1e-5) t.unseen = 0, changed_ = t.fresh = true;  // what nobody could see waits until it adds up
    else t.runs = false;
  }
}

void Slimes::tread(const Context& ctx, const Around& around, double dt) {
  for (const Around::Thing& t : around.things()) {
    if (!t.stirs()) continue;
    const Solid& s = t.solid;
    const double land = ctx.height(s.p.x, s.p.z), speed = std::hypot(t.velocity.x, t.velocity.z);
    if (s.least().y > land + .15 || s.p.x < 0 || s.p.z < 0 || s.p.x > ctx.n - 1 || s.p.z > ctx.n - 1) continue;
    Load& l = loads_[t.id];
    if (!l.known) l.known = true, l.last = s.p;
    const V3 by{s.p.x - l.last.x, 0, s.p.z - l.last.z};
    l.last = s.p;
    if (len(by) > 3) continue;  // set down elsewhere
    if (t.upright) {
      l.gone += len(by);
      if (l.gone < .4 || speed < .1) continue;
      l.gone = 0, l.foot = -l.foot;
      const V3 way = unit(V3{t.velocity.x, 0, t.velocity.z});
      const double x = s.p.x - way.z * .08 * l.foot, z = s.p.z + way.x * .08 * l.foot, under = deep(x, z);
      for (double e : {-.06, .07}) {
        const double px = x + way.x * e, pz = z + way.z * e;
        sweep(px, pz, .09, .9);
        if (under > .002) l.carried += lift(px, pz, .09, std::max(0., 4e-4 - l.carried) / 2, .5);
        else if (l.carried > 4e-6) pour(px, pz, l.carried * .2), l.carried *= .8;
      }
      continue;
    }
    const auto own = std::find_if(slimy_.begin(), slimy_.end(), [&](const Slimy& o) { return o.body == t.id; });
    // Along its longest side it lies on the ground.
    const V3 h = s.half;
    const int k = h.x >= h.y && h.x >= h.z ? 0 : h.y >= h.z ? 1 : 2;
    const V3 axis = s.q.rotate({k == 0 ? h.x : 0., k == 1 ? h.y : 0., k == 2 ? h.z : 0.});
    const double wide = std::min({h.x, h.y, h.z}), along = len(axis);
    const int parts = std::clamp(int(along / std::max(.08, wide * .5)), 1, 24);
    double met = 0, laid = 0;
    const double full = wide * along * .004;  // m3 that clings to it at the most
    for (int e = -parts; e <= parts; ++e) {
      const V3 p = s.p + axis * (.8 * e / parts);
      if (p.y - wide * 1.3 > ctx.height(p.x, p.z) + .1) continue;
      met = std::max(met, deep(p.x, p.z));
      if (speed + len(t.spin) * wide < .04) continue;
      sweep(p.x, p.z, wide * .75, 1);
      if (own == slimy_.end()) {
        if (deep(p.x, p.z) > .003) l.carried += lift(p.x, p.z, wide * .6, std::max(0., full - l.carried) / (2 * parts + 1), .3);
        else if (l.carried > 1e-5) {
          const double part = l.carried * (1 - std::exp(-speed * dt * .8)) / (2 * parts + 1);
          pour(p.x, p.z, part), l.carried -= part;
        }
      }
      if (const double film = own != slimy_.end() ? std::max(.0015, .0045 * own->much) : 0; film > 0)
        patch(p.x, p.z, wide * .62, kCell, [&](int i, int j, double w) {
          // Smeared on: no thicker than the film that it leaves.
          if (float* c = cell(i, j, false, true)) {
            const float was = *c;
            *c = std::max(was, float(film * w * (.6 + .8 * noise3({i * .31, j * .31, 2})))), laid += double(*c - was) * kCell * kCell;
          }
        });
    }
    if (laid > 0) {
      // What it leaves behind comes off its skin.
      const double on = on_skin(s, *own), share = on > 0 ? std::min(1., laid / on) : 0;
      for (float& h : own->film) h *= float(1 - share);
      made_ += laid - share * on, own->on = on * (1 - share);
    }
    changed_ = true;
  }
}

void Slimes::place(double x, double z) {
  const int i = int(std::floor(x / kCell)) - n_ / 2, j = int(std::floor(z / kCell)) - n_ / 2;
  if (std::abs(i - x0_) < 32 && std::abs(j - z0_) < 32) return;
  x0_ = i, z0_ = j, changed_ = true;
}

void Slimes::step(Context& ctx, Around& around, const Draught& air, double dt, double) {
  std::erase_if(slimy_, [&](const Slimy& s) { return !around.find(s.body); });
  std::erase_if(drips_, [&](const Drip& d) { return !around.find(d.top.body); });
  for (Slimy& o : slimy_) {
    // Slow as it is, twice a second is often enough, each body at its own time.
    if ((o.due += dt) < .5 + .02 * (o.body % 7)) continue;
    ooze(ctx, around, *around.find(o.body), o, o.due, true), o.due = 0;
  }
  const double keep = std::exp(-1.5 * dt);
  for (Drip& d : drips_) {
    V3 top;
    if (!held(around, d.top, top)) continue;
    const double comes = d.feed * (1 - std::exp(-2 * dt)), thick = M_PI * .36 * d.r * d.r;  // m3 to a metre of it
    d.holds += comes, d.feed -= comes;
    // As long as what is in it reaches, but no faster than it can stretch.
    const double want = d.holds / thick, fast = .55 * std::sqrt(d.r * 9.81) * (.15 + .85 * std::min(1., d.length / (d.r * 25)));
    d.length += clamp(want - d.length, 0, fast * dt);
    if (d.lands) d.length = std::min(d.length, len(d.p[kKnots - 1] - top) * 1.04);
    if (d.lands) d.age = comes > 0 && want > d.length ? std::max(0., d.age - dt) : d.age + dt;
    const V3 breath = air.at((d.p[kKnots - 1] + top) * .5) * (std::min(1., .004 / d.r) * dt * dt);
    d.p[0] = top;
    const double rest = d.length / (kKnots - 1);
    for (int i = 1; i < kKnots; ++i) {
      if (d.lands && i == kKnots - 1) continue;
      const V3 go = (d.p[i] - d.was[i]) * keep;
      d.was[i] = d.p[i], d.p[i] = d.p[i] + go + V3{0, -9.81 * dt * dt, 0} + breath;
    }
    for (int round = 0; round < 6; ++round)
      for (int i = 1; i < kKnots; ++i) {
        const V3 by = d.p[i] - d.p[i - 1];
        const double l = len(by);
        if (l <= rest || l < 1e-12) continue;
        const double fa = i == 1 ? 0 : 1, fb = d.lands && i == kKnots - 1 ? 0 : 1;
        if (fa + fb == 0) continue;
        const V3 move = by * ((l - rest) / l / (fa + fb));
        d.p[i - 1] = d.p[i - 1] + move * fa, d.p[i] = d.p[i] - move * fb;
      }
    V3& tip = d.p[kKnots - 1];
    if (!d.lands && tip.y <= d.floor + d.r) tip.y = d.floor, d.lands = true, d.age = 0;
    if (d.lands) {
      // What is more than it is long runs down through it.
      const double down = std::max(0., d.holds - thick * d.length) * (1 - std::exp(-dt * 2));
      d.holds -= down;
      if (d.ground) pour(tip.x, tip.z, down);
      else elsewhere_ += down;
    }
    // The neck of a string thins as e to the minus time; then it parts.
    const double lasts = 5 + 40 * d.r;
    if (d.lands ? d.age > lasts * 1.6 || len(tip - top) > d.length * 1.3 : d.length > d.most) {
      const double falls = d.holds * .85;
      if (d.lands) {
        if (d.ground) pour(tip.x, tip.z, falls);
        else elsewhere_ += falls;
        d.holds -= falls;
      } else if (drops_.size() < size_t(kDrops)) {
        const double r = std::cbrt(falls * .239);
        drops_.push_back({tip, (tip - d.was[kKnots - 1]) * (1 / std::max(dt, 1e-6)), r, d.floor, std::min(d.length * .2, r * 11), falls, d.ground}), d.holds -= falls;
      }
      d.lands = false, d.length = std::min(d.length, d.holds / thick), d.age = 0;
      const Around::Thing* t = around.find(d.top.body);
      if (!t->pinned) root(ctx, around, *t, d, dice_);
      else if (d.ground) d.floor = ctx.height(top.x, top.z);
      if (held(around, d.top, top))
        for (int i = 0; i < kKnots; ++i) d.p[i] = d.was[i] = top + V3{0, -d.length * i / (kKnots - 1), 0};
    }
  }
  std::erase_if(drops_, [&](Drop& d) {
    d.v.y -= 9.81 * dt, d.p = d.p + d.v * dt, d.tail = std::max(d.r * 2, d.tail * std::exp(-2 * dt));
    if (d.p.y > d.floor) return false;
    if (!d.ground) return elsewhere_ += d.holds, true;
    // Most of it stays where it falls, some is thrown about.
    pour(d.p.x, d.p.z, d.holds * .8);
    for (int k = 0; k < 5; ++k) {
      const double a = dice_() * 2 * M_PI, far = d.r * (6 + 9 * dice_()) + .05;
      pour(d.p.x + std::cos(a) * far, d.p.z + std::sin(a) * far, d.holds * .04);
    }
    return true;
  });
  tread(ctx, around, dt);
  since_ += dt, run(ctx, dt);
  if (follow_)
    if (const Around::Thing* t = around.find(follow_)) place(t->solid.p.x, t->solid.p.z);
  if (since_ < .19) return;
  publish(ctx), since_ = 0;
}

void Slimes::rows(std::vector<float>& out) const {
  const size_t from = out.size();
  for (const Drip& d : drips_) {
    const double thin = d.lands ? std::exp(-d.age / (5 + 40 * d.r) * 2.2) : std::exp(-1.2 * d.length / d.most), grown = std::min(1., d.length / (d.r * 6));
    const auto wide = [&](double s) {
      const double end = d.lands ? 1.5 * std::exp((s - 1) * 14) : 1.05 * std::exp(-(s - 1) * (s - 1) * 40);
      return float(d.r * grown * (1.7 * std::exp(-s * 9) + .5 * thin * (1 + .5 * std::sin(s * 31 + d.r * 900)) + end));
    };
    for (int i = 0; i + 1 < kKnots; ++i) {
      const V3 a = d.p[i], b = d.p[i + 1];
      out.insert(out.end(), {float(a.x), float(a.y), float(a.z), wide(double(i) / (kKnots - 1)), float(b.x), float(b.y), float(b.z), wide(double(i + 1) / (kKnots - 1)), 1.f});
    }
  }
  for (const Drop& d : drops_) {
    const V3 up = d.p - unit(d.v + V3{0, -.01, 0}) * d.tail;
    out.insert(out.end(), {float(up.x), float(up.y), float(up.z), float(d.r * .12), float(d.p.x), float(d.p.y), float(d.p.z), float(d.r), 1.f});
  }
  if (!drips_.empty()) out.resize(from + (drips_.size() * (kKnots - 1) + kDrops) * kRow, 0.f);  // as many rows each time
}

void Slimes::publish(Context& ctx) {
  if (!n_ || !changed_) return;
  changed_ = false;
  Table &w = ctx.tables["grime.window"], &m = ctx.tables["grime.marks"], &boxes = ctx.tables["grime.marked"];
  w.comps = 5, w.data = {float(x0_ * kCell), float(z0_ * kCell), float(kCell), float(n_), float(dust_)};
  const size_t whole = size_t(n_) * size_t(n_) * 2;
  const int dx = x0_ - shown_[1], dz = z0_ - shown_[2];
  const bool other = m.data.size() != whole || shown_[0] != n_ || std::abs(dx) >= n_ || std::abs(dz) >= n_, moves = other || dx || dz;
  m.comps = 2, boxes.comps = 4, boxes.data.clear();
  if (moves) m.data.assign(whole, 0.f);
  shown_[0] = n_, shown_[1] = x0_, shown_[2] = z0_;
  std::vector<std::array<int, 4>> fresh;
  for (auto& [at, t] : tiles_) {
    if (!moves && !t.fresh) continue;
    const int i0 = at.first * kSide - x0_, j0 = at.second * kSide - z0_;
    const int a = std::max(0, i0), b = std::min(n_, i0 + kSide), c = std::max(0, j0), d = std::min(n_, j0 + kSide);
    if (a < b && c < d) {
      for (int j = c; j < d; ++j)
        for (int i = a; i < b; ++i) {
          const size_t k = size_t(j - j0) * kSide + size_t(i - i0);
          float* to = &m.data[(size_t(j) * size_t(n_) + size_t(i)) * 2];
          to[0] = t.slime[k], to[1] = t.swept[k];
        }
      if (t.fresh) fresh.push_back({a, c, b - a, d - c});
    }
    t.fresh = false;
  }
  // Where it is other than before: what came into sight, and what changed.
  const auto box = [&](int i, int j, int wide, int deep) { boxes.data.insert(boxes.data.end(), {float(i), float(j), float(wide), float(deep)}); };
  if (other) return box(0, 0, n_, n_);
  if (dx) box(dx > 0 ? n_ - dx : 0, 0, std::abs(dx), n_);
  if (dz) box(0, dz > 0 ? n_ - dz : 0, n_, std::abs(dz));
  for (const auto& [i, j, wide, deep] : fresh) box(i, j, wide, deep);
}

// What lies on the ground, for hosts that draw meshes.
void Slimes::pools(const Context& ctx, Scene& scene) const {
  Mesh m;
  m.name = "grime.pools", m.material = {.12f, 0, 0, .5f}, m.casts_shadow = false;
  std::map<std::pair<int, int>, uint32_t> made;
  const auto corner = [&](int i, int j) {
    auto [it, fresh] = made.emplace(std::pair{i, j}, uint32_t(m.positions.size() / 3));
    if (fresh) {
      const double x = i * kCell, z = j * kCell, h = (peek(i, j, false) + peek(i - 1, j, false) + peek(i, j - 1, false) + peek(i - 1, j - 1, false)) / 4;
      m.positions.insert(m.positions.end(), {float(x), float(ctx.height(x, z) + h + .004), float(z)}), m.colors.insert(m.colors.end(), {.30f, .28f, .19f}), m.film.push_back(float(clamp(h * 400, 0, 1)));
    }
    return it->second;
  };
  for (const auto& [at, t] : tiles_)
    for (int j = 0; j < kSide; ++j)
      for (int i = 0; i < kSide; ++i) {
        if (t.slime[size_t(j) * kSide + size_t(i)] < .0012f || m.positions.size() > 600000) continue;
        const int x = at.first * kSide + i, z = at.second * kSide + j;
        if (x < 0 || z < 0 || (x + 1) * kCell > ctx.n - 1 || (z + 1) * kCell > ctx.n - 1) continue;
        const uint32_t a = corner(x, z), b = corner(x + 1, z), c = corner(x, z + 1), d = corner(x + 1, z + 1);
        m.indices.insert(m.indices.end(), {a, c, b, b, c, d});
      }
  if (m.indices.empty()) return;
  m.compute_normals(), scene.add(std::move(m));
}

void Slimes::film(std::vector<float>& out) const {
  for (const Slimy& s : slimy_)
    for (float h : s.film) out.insert(out.end(), {float(s.body), float(s.full * 1.6), h});
}

Json Slimes::told(const Around& around) const {
  double lies = 0, on = 0;
  for (const Slimy& o : slimy_)
    if (const Around::Thing* t = around.find(o.body)) on += on_skin(t->solid, o);
  for (const auto& [at, t] : tiles_)
    for (float h : t.slime) lies += h * kCell * kCell;
  Json r = Json::object();
  int landed = 0;
  for (const Drip& d : drips_) landed += d.lands;
  r["bodies"] = int(slimy_.size()), r["drips"] = int(drips_.size()), r["reaching"] = landed, r["drops"] = int(drops_.size()), r["lying_m3"] = lies, r["dust"] = dust_;
  double hangs = 0, falls = 0;
  for (const Drip& d : drips_) hangs += d.holds + d.feed;
  for (const Drop& d : drops_) falls += d.holds;
  for (const auto& [id, l] : loads_) hangs += l.carried;
  r["came_m3"] = made_, r["on_skin_m3"] = on, r["strings_m3"] = hangs, r["falling_m3"] = falls, r["dried_m3"] = dried_, r["elsewhere_m3"] = elsewhere_;
  return r;
}

Json Slimes::save() const {
  Json s = Json::object(), tiles = Json::array();
  std::vector<double> who, drips, drops, loads;
  for (const Slimy& o : slimy_) who.insert(who.end(), {double(o.body), o.much, o.full, o.comes, o.due}), who.insert(who.end(), o.film.begin(), o.film.end());
  for (const Drip& d : drips_) {
    drips.insert(drips.end(), {double(d.top.body), double(d.top.joint), d.top.at.x, d.top.at.y, d.top.at.z, d.r, d.floor, d.holds, d.length, d.most, d.age, double(d.ground), double(d.lands), d.feed});
    for (int i = 0; i < kKnots; ++i) drips.insert(drips.end(), {d.p[i].x, d.p[i].y, d.p[i].z, d.was[i].x, d.was[i].y, d.was[i].z});
  }
  for (const Drop& d : drops_) drops.insert(drops.end(), {d.p.x, d.p.y, d.p.z, d.v.x, d.v.y, d.v.z, d.r, d.floor, d.tail, double(d.ground), d.holds});
  for (const auto& [id, l] : loads_) loads.insert(loads.end(), {double(id), l.carried, l.gone, l.last.x, l.last.y, l.last.z, double(l.foot), double(l.known)});
  for (const auto& [at, t] : tiles_) {
    std::vector<double> c;
    for (size_t k = 0; k < t.slime.size(); ++k)
      if (t.slime[k] > 0 || t.swept[k] > 0) c.insert(c.end(), {double(k), std::round(t.slime[k] * 1e6) / 1e6, std::round(t.swept[k] * 1e3) / 1e3});
    Json j = Json::object();
    j["x"] = at.first, j["z"] = at.second, j["runs"] = t.runs, j["owed"] = t.owed, j["cells"] = Json::list(c);
    tiles.push(std::move(j));
  }
  s["slimy"] = Json::list(who), s["drips"] = Json::list(drips), s["drops"] = Json::list(drops), s["loads"] = Json::list(loads), s["tiles"] = std::move(tiles);
  s["came"] = made_, s["dried"] = dried_, s["elsewhere"] = elsewhere_, s["dust"] = dust_, s["since"] = since_, s["dice"] = double(dice_.s), s["window"] = Json::list<double>({double(n_), double(follow_), double(x0_), double(z0_)});
  return s;
}

void Slimes::load(const Json& s) {
  clear();
  const auto each = [&](const char* key, size_t row, auto&& f) {
    std::vector<double> v;
    for (const Json& j : s.get(key).items()) v.push_back(j.number());
    for (size_t i = 0; i + row <= v.size(); i += row) f(&v[i]);
  };
  each("slimy", 5 + size_t(kRound) * kAlong, [&](const double* v) {
    Slimy o;
    o.body = int(v[0]), o.much = v[1], o.full = v[2], o.comes = v[3], o.due = v[4], o.film.assign(v + 5, v + 5 + kRound * kAlong);
    slimy_.push_back(std::move(o));
  });
  each("drips", 14 + 6 * kKnots, [&](const double* v) {
    Drip d;
    d.top.body = int(v[0]), d.top.joint = int(v[1]), d.top.at = {v[2], v[3], v[4]}, d.r = v[5], d.floor = v[6], d.holds = v[7], d.length = v[8], d.most = v[9], d.age = v[10], d.ground = v[11] != 0, d.lands = v[12] != 0, d.feed = v[13];
    for (int i = 0; i < kKnots; ++i) v += i ? 6 : 14, d.p[i] = {v[0], v[1], v[2]}, d.was[i] = {v[3], v[4], v[5]};
    drips_.push_back(d);
  });
  each("drops", 11, [&](const double* v) { drops_.push_back({{v[0], v[1], v[2]}, {v[3], v[4], v[5]}, v[6], v[7], v[8], v[10], v[9] != 0}); });
  each("loads", 8, [&](const double* v) { loads_[int(v[0])] = {v[1], v[2], {v[3], v[4], v[5]}, int(v[6]), v[7] != 0}; });
  for (const Json& j : s.get("tiles").items()) {
    Tile& t = tiles_[{j.integer("x", 0), j.integer("z", 0)}];
    t.runs = j.flag("runs", false), t.owed = j.num("owed", 0);
    const auto& c = j.get("cells").items();
    for (size_t i = 0; i + 2 < c.size(); i += 3)
      if (const double k = c[i].number(); k >= 0 && k < kSide * kSide) t.slime[size_t(k)] = float(c[i + 1].number()), t.swept[size_t(k)] = float(c[i + 2].number());
  }
  made_ = s.num("came", 0), dried_ = s.num("dried", 0), elsewhere_ = s.num("elsewhere", 0), dust_ = s.num("dust", 0), since_ = s.num("since", 0), dice_.s = uint32_t(s.num("dice", 7));
  if (const Json& w = s.get("window"); w.size() == 4) n_ = std::clamp(int(w[0].number()), 0, 1000), follow_ = int(w[1].number()), x0_ = int(w[2].number()), z0_ = int(w[3].number());
  changed_ = true;
}

}  // namespace tessera::grime
