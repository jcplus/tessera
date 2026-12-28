// Acid that living forms spit: it flies in drops, spreads where it falls, eats
// its way into the ground and is used up by that. While it does, bubbles rise
// in it and fumes go off with the air.
#include "grime.hpp"

namespace tessera::grime {
namespace {
constexpr double kEats = 5;         // m3 of ground that a m3 of it takes away
constexpr double kFast = .006;      // m/s at which it goes down where it stands deep
constexpr double kFull = .0035;     // m that count as deep
constexpr double kDeepest = .22;    // m
constexpr double kThin = 1e-5;      // m; less than that is gone
}  // namespace

Acids::Tile* Acids::tile(int i, int j, bool make) {
  const std::pair<int, int> at{int(std::floor(double(i) / kSide)), int(std::floor(double(j) / kSide))};
  auto it = tiles_.find(at);
  if (it == tiles_.end()) {
    if (!make || tiles_.size() >= 400) return nullptr;
    it = tiles_.emplace(at, Tile{}).first;
  }
  return &it->second;
}

void Acids::lie(double x, double z, double volume) {
  if (!(volume > 0)) return;
  const double r = std::max(.13, .75 * std::cbrt(volume));
  const int n = int(std::ceil(r * 1.4 / kCell)), ci = int(std::floor(x / kCell)), cj = int(std::floor(z / kCell));
  double sum = 0;
  const auto share = [&](int i, int j) {
    const double px = (i + .5) * kCell, pz = (j + .5) * kCell, rough = noise3({px * 2.3, pz * 2.3, 6}), d = std::hypot(px - x, pz - z) / (r * (.6 + .8 * rough));
    return d < 1 ? eased((1 - d) * 1.8) : 0.;
  };
  for (int j = cj - n; j <= cj + n; ++j)
    for (int i = ci - n; i <= ci + n; ++i) sum += share(i, j);
  for (int j = cj - n; j <= cj + n; ++j)
    for (int i = ci - n; i <= ci + n; ++i) {
      const double w = sum > 0 ? share(i, j) / sum : i == ci && j == cj;
      if (!(w > 0)) continue;
      if (Tile* t = tile(i, j, true)) t->acid[in(i, j)] += float(volume * w / (kCell * kCell)), t->wet = true;
    }
  changed_ = true;
}

void Acids::spit(V3 at, V3 v, double volume) {
  came_ += volume;
  // One great drop, some lesser ones and a spray of small ones. The more there
  // is of it the more stays together.
  const double great = 5 + 15 * clamp((std::cbrt(volume) - .25) / .6, 0, 1);
  const int parts = std::clamp(int(9 + 10 * std::cbrt(volume / .003)), 8, 46);
  std::vector<double> size;
  double sum = 0;
  for (int k = 0; k < parts; ++k) size.push_back(k == 0 ? great : std::pow(dice_(), 2.5) + .03), sum += size.back();
  for (int k = 0; k < parts; ++k) {
    const double part = volume * size[size_t(k)] / sum, loose = (k ? .11 : .01) * len(v);
    if (drops_.size() >= kDrops) { lie(at.x, at.z, part); continue; }
    const auto any = [&] { return 2 * dice_() - 1; };
    drops_.push_back({at + V3{any(), any(), any()} * (std::cbrt(volume) * .22), v * (1 + (k ? .12 * any() : 0)) + V3{any(), any(), any()} * loose, part});
  }
}

// How steep the ground is, and which way it falls.
static std::array<double, 2> falls(const Context& ctx, double x, double z) {
  const auto h = [&](double a, double b) { return ctx.height(clamp(a, 0, ctx.n - 1), clamp(b, 0, ctx.n - 1)); };
  constexpr double e = .1;
  return {(h(x - e, z) - h(x + e, z)) / (2 * e), (h(x, z - e) - h(x, z + e)) / (2 * e)};
}
constexpr double kSteep = 1.2;

void Acids::step(Context& ctx, Around& around, const Draught& air, double dt) {
  std::erase_if(drops_, [&](Drop& d) {
    const V3 from = d.p;
    d.v.y -= 9.81 * dt, d.p = d.p + d.v * dt;
    const V3 way = d.p - from;
    const double far = len(way), r = std::cbrt(d.holds * .239);
    if (far < 1e-9) return false;
    // Whoever stands in its way.
    for (const Around::Thing& t : around.things()) {
      if (!t.upright) continue;
      const Solid& s = t.solid;
      const V3 c = from + way * clamp(dot(s.p - from, way) / (far * far), 0, 1);
      const double tall = s.half.y + s.half.x, wide = s.half.x * .8 + r;
      if (std::fabs(c.y - s.p.y) > tall + r || std::hypot(c.x - s.p.x, c.z - s.p.z) > wide) continue;
      Json b = Json::object();
      b["body"] = t.id, b["at"] = list(c), b["volume"] = d.holds;
      burns_.push_back(std::move(b)), smoke(c, .1 + r), elsewhere_ += d.holds;
      return true;
    }
    const bool on = d.p.x > 0 && d.p.z > 0 && d.p.x < ctx.n - 1 && d.p.z < ctx.n - 1;
    const double land = on ? ctx.height(d.p.x, d.p.z) : -1e9;
    const double hit = around.ray(ctx, from, way * (1 / far), far);
    if (d.p.y > land && !std::isfinite(hit)) return d.p.y < -1e4;
    const V3 at = std::isfinite(hit) ? from + way * (hit / far) : V3{d.p.x, land, d.p.z};
    if (on && at.y - ctx.height(clamp(at.x, 0, ctx.n - 1), clamp(at.z, 0, ctx.n - 1)) < .06) {
      // On what is steep nothing stays: it runs down to the foot.
      const auto rest = [&](double x, double z, double much) {
        for (int k = 0; k < 60; ++k) {
          const auto [a, b] = falls(ctx, x, z);
          const double s = std::hypot(a, b);
          if (s < kSteep) break;
          x += a / s * .08, z += b / s * .08;
        }
        lie(clamp(x, 0, ctx.n - 1), clamp(z, 0, ctx.n - 1), much);
      };
      // Some of it is thrown on.
      rest(at.x, at.z, d.holds * .84);
      for (int k = 0; k < 4; ++k) {
        const double a = dice_() * 2 * M_PI, off = r * (3 + 9 * dice_()) + .1;
        rest(at.x + std::cos(a) * off, at.z + std::sin(a) * off, d.holds * .04);
      }
    } else elsewhere_ += d.holds;
    smoke(at + V3{0, .05, 0}, .08 + r * 1.5);
    return true;
  });
  if ((due_ += dt) >= .1) eat(ctx, due_), due_ = 0;
  std::erase_if(bubbles_, [&](Bubble& b) { return (b.age += dt) > b.life; });
  std::erase_if(fumes_, [&](Fume& f) {
    f.age += dt;
    // Warm at first, it rises; the air takes it along and spreads it.
    const V3 to = air.at(f.p) + V3{0, .55 * std::exp(-f.age * .5) + .08, 0};
    f.v = f.v + (to - f.v) * (1 - std::exp(-2.5 * dt)), f.p = f.p + f.v * dt, f.r += (.11 + .10 * f.r) * dt;
    return f.age > f.life;
  });
}

void Acids::smoke(V3 at, double r) {
  if (fumes_.size() >= kFumes) return;
  fumes_.push_back({at, {(dice_() - .5) * .2, .25, (dice_() - .5) * .2}, r, 0, 2.6 + 3 * dice_()});
}

void Acids::eat(const Context& ctx, double dt) {
  const auto ground = [&](int i, int j) { return ctx.height(clamp((i + .5) * kCell, 0, ctx.n - 1), clamp((j + .5) * kCell, 0, ctx.n - 1)); };
  for (auto& [at, t] : tiles_) {
    if (!t.wet) continue;
    changed_ = true;
    if (t.land.empty()) {
      t.land.resize(t.acid.size());
      for (int j = 0; j < kSide; ++j)
        for (int i = 0; i < kSide; ++i) t.land[size_t(j) * kSide + size_t(i)] = float(ground(at.first * kSide + i, at.second * kSide + j));
    }
    bool wet = false;
    double worked = 0;
    for (int j = 0; j < kSide; ++j)
      for (int i = 0; i < kSide; ++i) {
        const size_t c = size_t(j) * kSide + size_t(i);
        float &h = t.acid[c], &e = t.eaten[c];
        if (h <= 0) continue;
        if (h < kThin) { used_ += h * kCell * kCell, h = 0; continue; }
        wet = true;
        // Some of the ground gives sooner than the rest of it.
        const int gi = at.first * kSide + i, gj = at.second * kSide + j;
        const double soft = .45 + 1.1 * noise3({gi * .37, gj * .37, 3}), by = std::min({kFast * soft * std::min(1., .12 + h / kFull) * dt * (1 - e / kDeepest), h * kEats, kDeepest - double(e)});
        // Uneaten as well: it dries off.
        const double lost = std::min(double(h), by / kEats + h * .012 * dt);
        e += float(std::max(0., by)), h -= float(lost), worked += std::max(0., by) * kCell * kCell, used_ += lost * kCell * kCell;
        // Down into its own pits and off its heaps.
        for (const auto& [di, dj] : {std::pair{1, 0}, std::pair{0, 1}, std::pair{-1, 0}, std::pair{0, -1}}) {
          const bool here = i + di >= 0 && j + dj >= 0 && i + di < kSide && j + dj < kSide;
          Tile* o = here ? &t : tile(gi + di, gj + dj, h > 1e-3);
          if (!o) continue;
          const size_t k = in(gi + di, gj + dj);
          const double low = here ? t.land[k] : o->land.empty() ? ground(gi + di, gj + dj) : double(o->land[k]);
          const double fall = (t.land[c] - e + h) - (low - o->eaten[k] + o->acid[k]);
          if (fall <= 0 || h < 6e-4) continue;
          const double goes = std::min({.18 * fall, .2 * (h - 5e-4), 1.2e6 * h * h * h * fall / kCell * dt / kCell});
          h -= float(goes), o->acid[k] += float(goes), o->wet = true;
        }
        const double lively = std::min(1., h / kFull) * std::max(0., by) / (kFast * dt);
        if (bubbles_.size() < kBubbles && dice_() < lively * 5.5 * dt && std::hypot(falls(ctx, (gi + .5) * kCell, (gj + .5) * kCell)[0], falls(ctx, (gi + .5) * kCell, (gj + .5) * kCell)[1]) < kSteep) {
          // Many small ones, few great ones, the greatest where it stands deep.
          const double r = (.004 + .042 * std::pow(dice_(), 3.2)) * (.6 + .4 * std::min(3., h / kFull));
          bubbles_.push_back({(gi + dice_()) * kCell, (gj + dice_()) * kCell, r, 0, .3 + 16 * r + .5 * dice_()});
        }
      }
    t.wet = wet;
    eaten_ += worked;
    // About as much smoke as it does work.
    for (t.smokes += worked * 1500; t.smokes >= 1; t.smokes -= 1)
      for (int k = 0; k < 40; ++k) {
        const int i = int(dice_() * kSide) % kSide, j = int(dice_() * kSide) % kSide;
        if (t.acid[size_t(j) * kSide + size_t(i)] < 4e-4) continue;
        const double x = (at.first * kSide + i + .5) * kCell, z = (at.second * kSide + j + .5) * kCell;
        smoke({x, t.land[size_t(j) * kSide + size_t(i)] + .06, z}, .07 + .1 * dice_());
        break;
      }
  }
}

double Acids::level(const Context& ctx, double x, double z) const {
  const int i = int(std::floor(x / kCell)), j = int(std::floor(z / kCell));
  const auto it = tiles_.find({int(std::floor(double(i) / kSide)), int(std::floor(double(j) / kSide))});
  const double land = ctx.height(clamp(x, 0, ctx.n - 1), clamp(z, 0, ctx.n - 1));
  return it == tiles_.end() ? land : land - it->second.eaten[in(i, j)] + it->second.acid[in(i, j)];
}

void Acids::publish(Context& ctx, double x, double z) {
  if (burns_.empty()) ctx.records.erase("grime.burns");
  else {
    Json all = Json::array();
    for (Json& b : burns_) all.push(std::move(b));
    ctx.records["grime.burns"] = std::move(all), ctx.touch("grime.burns"), burns_.clear();
  }
  if (Table& box = ctx.tables["grime.acid_moved"]; true) box.comps = 4, box.data.clear();
  if (came_ <= 0) return;
  Table &drops = ctx.tables["grime.acid_drops"], &bubbles = ctx.tables["grime.bubbles"], &fumes = ctx.tables["grime.fumes"];
  drops.comps = 7, drops.data.clear(), bubbles.comps = 5, bubbles.data.clear(), fumes.comps = 5, fumes.data.clear();
  for (const Drop& d : drops_) drops.data.insert(drops.data.end(), {float(d.p.x), float(d.p.y), float(d.p.z), float(d.v.x), float(d.v.y), float(d.v.z), float(std::cbrt(d.holds * .239))});
  for (const Bubble& b : bubbles_) bubbles.data.insert(bubbles.data.end(), {float(b.x), float(level(ctx, b.x, b.z)), float(b.z), float(b.r), float(b.age / b.life)});
  for (const Fume& f : fumes_) {
    const double t = f.age / f.life;
    fumes.data.insert(fumes.data.end(), {float(f.p.x), float(f.p.y), float(f.p.z), float(f.r), float(eased(t * 7) * (1 - t) * (1 - t))});
  }
  const int i0 = int(std::floor(x / kCell)) - kWindow / 2, j0 = int(std::floor(z / kCell)) - kWindow / 2;
  const bool shifts = std::abs(i0 - x0_) > 40 || std::abs(j0 - z0_) > 40;
  if (shifts) x0_ = i0, z0_ = j0, changed_ = true;
  if (!changed_) return;
  changed_ = false;
  Table &w = ctx.tables["grime.acid_window"], &m = ctx.tables["grime.acid"];
  w.comps = 4, w.data = {float(x0_ * kCell), float(z0_ * kCell), float(kCell), float(kWindow)};
  int lo[2] = {kWindow, kWindow}, hi[2] = {0, 0};
  m.comps = 2, m.data.assign(size_t(kWindow) * kWindow * 2, 0.f);
  for (const auto& [at, t] : tiles_) {
    const int a = at.first * kSide - x0_, b = at.second * kSide - z0_;
    if (a + kSide <= 0 || b + kSide <= 0 || a >= kWindow || b >= kWindow) continue;
    lo[0] = std::min(lo[0], std::max(0, a)), hi[0] = std::max(hi[0], std::min(kWindow, a + kSide)), lo[1] = std::min(lo[1], std::max(0, b)), hi[1] = std::max(hi[1], std::min(kWindow, b + kSide));
    for (int j = std::max(0, -b); j < std::min(kSide, kWindow - b); ++j)
      for (int i = std::max(0, -a); i < std::min(kSide, kWindow - a); ++i) {
        const size_t k = size_t(j) * kSide + size_t(i);
        float* c = &m.data[(size_t(b + j) * kWindow + size_t(a + i)) * 2];
        c[0] = t.acid[k], c[1] = t.eaten[k];
      }
  }
  // Tiles are never given up, so that nothing outside of this has changed.
  if (shifts || fresh_) lo[0] = lo[1] = 0, hi[0] = hi[1] = kWindow;
  fresh_ = false;
  if (lo[0] < hi[0]) ctx.tables["grime.acid_moved"].data = {float(lo[0]), float(lo[1]), float(hi[0] - lo[0]), float(hi[1] - lo[1])};
}

void Acids::present(const Context& ctx, Scene& scene) const {
  // The floor of its pits and what stands in them, for hosts that draw meshes.
  Mesh m;
  m.name = "grime.acid", m.material = {.12f, 0, 0, .5f}, m.casts_shadow = false;
  for (const auto& [at, t] : tiles_)
    for (int j = 0; j < kSide; ++j)
      for (int i = 0; i < kSide; ++i) {
        const size_t k = size_t(j) * kSide + size_t(i);
        if (t.acid[k] < 3e-4f && t.eaten[k] < 2e-3f) continue;
        const uint32_t first = uint32_t(m.positions.size() / 3);
        const bool wet = t.acid[k] >= 3e-4f;
        for (const auto& [a, b] : {std::pair{0, 0}, std::pair{1, 0}, std::pair{0, 1}, std::pair{1, 1}}) {
          const double x = (at.first * kSide + i + a) * kCell, z = (at.second * kSide + j + b) * kCell;
          m.positions.insert(m.positions.end(), {float(x), float(ctx.height(clamp(x, 0, ctx.n - 1), clamp(z, 0, ctx.n - 1)) + .005), float(z)});
          if (wet) m.colors.insert(m.colors.end(), {.38f, .52f, .06f});
          else m.colors.insert(m.colors.end(), {.05f, .05f, .035f});
        }
        m.indices.insert(m.indices.end(), {first, first + 2, first + 1, first + 1, first + 2, first + 3});
      }
  if (!m.indices.empty()) m.compute_normals(), scene.add(std::move(m));
  std::vector<float> rows;
  for (const Drop& d : drops_) {
    const float r = float(std::cbrt(d.holds * .239));
    const V3 a = d.p - unit(d.v) * (r * 1.4);
    rows.insert(rows.end(), {float(a.x), float(a.y), float(a.z), r * .5f, float(d.p.x), float(d.p.y), float(d.p.z), r, 1.f});
  }
  Mesh flying;
  flying.name = "grime.acid_drops", flying.material = {.1f, 0, 0, .5f};
  tubes(rows, true, flying);
  if (!flying.indices.empty()) scene.add(std::move(flying));
}

void Acids::told(Json& r) const {
  double lies = 0, flies = 0;
  for (const auto& [at, t] : tiles_)
    for (float h : t.acid) lies += h * kCell * kCell;
  for (const Drop& d : drops_) flies += d.holds;
  r["acid_came_m3"] = came_, r["acid_flying_m3"] = flies, r["acid_lying_m3"] = lies, r["acid_used_m3"] = used_, r["acid_elsewhere_m3"] = elsewhere_, r["eaten_m3"] = eaten_;
  r["bubbles"] = int(bubbles_.size()), r["fumes"] = int(fumes_.size());
}

void Acids::clear() {
  const uint32_t keep = 11;
  *this = Acids{}, dice_.s = keep;
}

Json Acids::save() const {
  Json s = Json::object(), tiles = Json::array();
  std::vector<double> drops, bubbles, fumes;
  for (const Drop& d : drops_) drops.insert(drops.end(), {d.p.x, d.p.y, d.p.z, d.v.x, d.v.y, d.v.z, d.holds});
  for (const Bubble& b : bubbles_) bubbles.insert(bubbles.end(), {b.x, b.z, b.r, b.age, b.life});
  for (const Fume& f : fumes_) fumes.insert(fumes.end(), {f.p.x, f.p.y, f.p.z, f.v.x, f.v.y, f.v.z, f.r, f.age, f.life});
  for (const auto& [at, t] : tiles_) {
    std::vector<double> c;
    for (size_t k = 0; k < t.acid.size(); ++k)
      if (t.acid[k] > 0 || t.eaten[k] > 0) c.insert(c.end(), {double(k), t.acid[k], t.eaten[k]});
    Json j = Json::object();
    j["x"] = at.first, j["z"] = at.second, j["wet"] = t.wet, j["smokes"] = t.smokes, j["cells"] = Json::list(c);
    tiles.push(std::move(j));
  }
  s["drops"] = Json::list(drops), s["bubbles"] = Json::list(bubbles), s["fumes"] = Json::list(fumes), s["tiles"] = std::move(tiles);
  s["sums"] = Json::list<double>({came_, used_, elsewhere_, eaten_, due_, double(dice_.s)});
  return s;
}

void Acids::load(const Json& s) {
  clear();
  const auto each = [&](const char* key, size_t row, auto&& f) {
    std::vector<double> v;
    for (const Json& j : s.get(key).items()) v.push_back(j.number());
    for (size_t i = 0; i + row <= v.size(); i += row) f(&v[i]);
  };
  each("drops", 7, [&](const double* v) { drops_.push_back({{v[0], v[1], v[2]}, {v[3], v[4], v[5]}, v[6]}); });
  each("bubbles", 5, [&](const double* v) { bubbles_.push_back({v[0], v[1], v[2], v[3], v[4]}); });
  each("fumes", 9, [&](const double* v) { fumes_.push_back({{v[0], v[1], v[2]}, {v[3], v[4], v[5]}, v[6], v[7], v[8]}); });
  each("sums", 6, [&](const double* v) { came_ = v[0], used_ = v[1], elsewhere_ = v[2], eaten_ = v[3], due_ = v[4], dice_.s = uint32_t(v[5]); });
  for (const Json& j : s.get("tiles").items()) {
    Tile& t = tiles_[{j.integer("x", 0), j.integer("z", 0)}];
    t.wet = j.flag("wet", false), t.smokes = j.num("smokes", 0);
    const auto& c = j.get("cells").items();
    for (size_t i = 0; i + 2 < c.size(); i += 3)
      if (const double k = c[i].number(); k >= 0 && k < kSide * kSide) t.acid[size_t(k)] = float(c[i + 1].number()), t.eaten[size_t(k)] = float(c[i + 2].number());
  }
  changed_ = true;
}

}  // namespace tessera::grime
