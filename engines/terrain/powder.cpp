#include "powder.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace tessera {
namespace {

constexpr size_t kMost = 2048;  // square metres kept ploughed; the longest untouched go first

double square(double v) { return v * v; }
double step(double a, double b, double v) { return eased((v - a) / (b - a)); }
double bell(double v) { return std::exp(-v * v); }

// Lumps that dropped off branches leave pits, each with a small rim.
double pits(double x, double z) {
  x *= 3.2, z *= 3.2;
  const int i = int(std::floor(x)), j = int(std::floor(z));
  double sum = 0;
  for (int b = -1; b <= 1; ++b)
    for (int a = -1; a <= 1; ++a) {
      uint32_t seed = cell_seed(i + a + 311, j + b + 311);
      const double px = i + a + draw_from(seed), pz = j + b + draw_from(seed), wide = .08 + .34 * std::pow(draw_from(seed), 2.5), away = std::hypot(x - px, z - pz) / wide;
      if (draw_from(seed) < .5) sum += wide / 3.2 * (.30 * bell((away - 1.3) / .35) - .85 * bell(away));
    }
  return sum;
}

}  // namespace

// ---------------------------------------------------------------- drifts

void Drifts::trees(const Context& ctx) {
  const Json& all = ctx.record("flora.instances");
  // As cheap a sign of a change as there is: how many, and where the last stands.
  const size_t wood = all.size() ? all.size() * 1000003u + size_t(all.items().back()[1].number() * 1000) * 31u + size_t(all.items().back()[2].number() * 1000) : 0;
  if (wood == wood_) return;
  wood_ = wood, trunks_.clear(), near_.clear(), tiles_.clear();
  for (const Json& t : all.items()) {
    const double tall = t[3].number();
    if (tall < 2) continue;  // bushes are snowed in
    const Trunk k{t[1].number(), t[2].number(), clamp(tall * .022, .06, .6)};
    const double reach = 9 * k.r;
    for (int z = int(std::floor(k.z - reach)); z <= int(std::floor(k.z + reach)); ++z)
      for (int x = int(std::floor(k.x - reach)); x <= int(std::floor(k.x + reach)); ++x)
        if (x >= 0 && z >= 0 && x < ctx.n && z < ctx.n) near_[z * ctx.n + x].push_back(int(trunks_.size()));
    trunks_.push_back(k);
  }
}

void Drifts::tick(Context& ctx, double hours, double fell) {
  const Json& w = ctx.record("weather.state");
  if (!w.is_object()) return;
  const double wind = w.num("wind_speed", 0), cold = w.num("temperature", 0) < 0 ? 1 : 0;
  if (fell > 0 && wind < 4) worn_ *= std::exp(-fell / .12);
  if (wind > 4 && hours > 0) {
    // Snow begins to move at about 5 m/s, and then with the cube of the wind.
    const double k = 1 - std::exp(-hours * cold * std::pow((wind - 2) / 8, 3) / 3);
    toward_ += std::remainder(w.num("wind_dir", toward_) - toward_, 2 * M_PI) * k, worn_ += (1 - worn_) * k;
  }
  if (std::fabs(std::remainder(toward_ - shown_, 2 * M_PI)) > .12) shown_ = toward_, tiles_.clear();
  if (worn_ > .02) trees(ctx);
  tell(ctx);
}

double Drifts::height(const Context& ctx, double x, double z) const {
  if (worn_ < .02) return 0;
  const double deep = snow_at(ctx, x, z), share = drift_share(ctx, deep);
  if (share <= 0) return 0;
  const int i = std::clamp(int(std::floor(x)), 0, ctx.n - 2), j = std::clamp(int(std::floor(z)), 0, ctx.n - 2), k = j * ctx.n + i;
  if (tiles_.size() > 20000) tiles_.clear();
  const auto [it, fresh] = tiles_.try_emplace(k);
  if (fresh) {
    const auto about = near_.find(k);
    const double c = std::cos(shown_), s = std::sin(shown_);
    for (int b = 0, q = 0; b <= kSide; ++b)
      for (int a = 0; a <= kSide; ++a, ++q) {
        const double px = i + double(a) / kSide, pz = j + double(b) / kSide;
        double h = drift_form(px, pz, shown_);
        for (size_t t = 0; about != near_.end() && t < about->second.size(); ++t) {
          const Trunk& tree = trunks_[size_t(about->second[t])];
          const double dx = px - tree.x, dz = pz - tree.z, u = dx * c + dz * s, v = dz * c - dx * s, r = tree.r, d = std::hypot(u, v) / r, big = r / .22;
          if (d > 9) continue;
          const double front = 1 - step(-.9, .6, u / (d * r + .01));
          if (d < 4) h += pits(px, pz) * (1 - step(2.6, 4, d));
          // A hollow scooped out before it, with a lip about it; behind, a
          // bank against its side that trails off downwind.
          h -= big * .14 * bell(std::max(0., d - .95) / .55) * (.15 + .95 * front);
          h += big * (.084 * bell((d - 2) / .55) * front + .077 * bell((d - .85) / .38) * (1 - front));
          const double lee = step(-.2, .9, u / r), along = u / r - .4, past = .5 * (along + std::sqrt(along * along + .3));
          h += big * .147 * lee * std::exp(-past * .42) * bell(v / r / (.95 + .1 * past)) * (1 - step(4, 9, d));
        }
        it->second[size_t(q)] = float(h);
      }
  }
  const double u = clamp(x - i, 0, 1) * kSide, v = clamp(z - j, 0, 1) * kSide;
  const int a = std::min(int(u), kSide - 1), b = std::min(int(v), kSide - 1);
  const float* t = &it->second[size_t(b * (kSide + 1) + a)];
  const double h = (t[0] * (1 - u + a) + t[1] * (u - a)) * (1 - v + b) + (t[kSide + 1] * (1 - u + a) + t[kSide + 2] * (u - a)) * (v - b);
  return std::max(h * share, -.7 * deep);
}

void Drifts::tell(Context& ctx) const {
  if (worn_ < .02) ctx.records.erase("terrain.drifts");
  else {
    Json rows = Json::array();
    rows.push(Json::list(std::vector<double>{shown_, worn_}));
    ctx.records["terrain.drifts"] = std::move(rows);
  }
}

Json Drifts::save() const { return Json::list(std::vector<double>{toward_, worn_, shown_}); }
void Drifts::load(const Json& s) {
  clear();
  if (s.size() == 3) toward_ = s[0].number(), worn_ = clamp(s[1].number(), 0, 1), shown_ = s[2].number();
}

// ---------------------------------------------------------------- powder

float Powder::cell(int i, int j, int what) const {
  const Tile* t = tile(i >> 5, j >> 5);
  return t ? t->v[size_t(what)][size_t((j & 31) * kSide + (i & 31))] : 0;
}
double Powder::read(double x, double z, int what) const {
  if (tiles_.empty()) return 0;
  const double u = x * kSide - .5, v = z * kSide - .5;
  const int i = int(std::floor(u)), j = int(std::floor(v));
  const double a = u - i, b = v - j;
  return (cell(i, j, what) * (1 - a) + cell(i + 1, j, what) * a) * (1 - b) + (cell(i, j + 1, what) * (1 - a) + cell(i + 1, j + 1, what) * a) * b;
}
double Powder::height(double x, double z) const { return read(x, z, 0); }

const std::vector<int> Powder::cells() const {
  std::vector<int> out;
  for (const auto& [k, t] : tiles_) {
    // Half a cell of the neighbours is blended in along the sides.
    const int x = int(uint32_t(k)), z = int(k >> 32);
    for (int b = -1; b <= 1; ++b)
      for (int a = -1; a <= 1; ++a)
        if (x + a >= 0 && z + b >= 0 && x + a < n_ - 1 && z + b < n_ - 1) out.push_back((z + b) * n_ + x + a);
  }
  std::sort(out.begin(), out.end()), out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

void Powder::plough(const Context& ctx, const Drifts& drifts, V3 from, V3 to, double r) {
  if (n_ != ctx.n) clear(), n_ = ctx.n;
  if (!(r > 0) || r > 8) return;
  const auto base = [&](double x, double z) { return ctx.height(x, z) + drifts.height(ctx, x, z); };
  const double moved = std::hypot(to.x - from.x, to.z - from.z), dropped = std::max(0., from.y - to.y);
  if (moved > 4 * r + 2) from = to;  // it was put there
  const double most = std::max({0., base(to.x, to.z) - (to.y - r), base(from.x, from.z) - (from.y - r)});
  if (most < .002) return;
  const auto mouth_of = [&](double deep) { return std::sqrt(std::max(1e-6, r * r - square(std::max(0., r - deep)))); };
  const double room = mouth_of(most) * 4.3 + .16;
  ++turn_;
  const int i0 = std::max(0, int(std::floor((std::min(from.x, to.x) - room) * kSide))), i1 = std::min((n_ - 1) * kSide - 1, int(std::ceil((std::max(from.x, to.x) + room) * kSide)));
  const int j0 = std::max(0, int(std::floor((std::min(from.z, to.z) - room) * kSide))), j1 = std::min((n_ - 1) * kSide - 1, int(std::ceil((std::max(from.z, to.z) + room) * kSide)));
  const double wx = to.x - from.x, wz = to.z - from.z, long2 = std::max(wx * wx + wz * wz, 1e-9);
  for (int tz = j0 >> 5; tz <= j1 >> 5; ++tz)
    for (int tx = i0 >> 5; tx <= i1 >> 5; ++tx) {
      if (!open_ground(ctx, tx, tz)) continue;
      Tile* t = tile(tx, tz);
      for (int j = std::max(j0, tz * kSide); j <= std::min(j1, tz * kSide + kSide - 1); ++j)
        for (int i = std::max(i0, tx * kSide); i <= std::min(i1, tx * kSide + kSide - 1); ++i) {
          const double x = (i + .5) / kSide, z = (j + .5) / kSide, along = clamp(((x - from.x) * wx + (z - from.z) * wz) / long2, 0, 1);
          const V3 middle = from + (to - from) * along;
          double d = std::hypot(x - middle.x, z - middle.z);
          if (d > room) continue;
          // The edge of a furrow wanders a little, however straight the way.
          d += .06 * std::min(1., r / .2) * layers(x * 3.1, z * 3.1, 3) * step(.45, .95, d / r);
          const double lies = snow_at(ctx, x, z);
          if (lies < .01) continue;
          const double deep = clamp(base(x, z) - (middle.y - r), 0, lies), mouth = mouth_of(deep);
          const size_t q = size_t((j & 31) * kSide + (i & 31));
          double h = t ? t->v[0][q] : 0;
          bool changed = false;
          double firm = t ? t->v[1][q] : 0, loose = t ? t->v[2][q] : 0;
          if (d < r) {
            const double under = std::max(middle.y - std::sqrt(r * r - d * d) - base(x, z), -lies);
            if (h > under) firm = std::max(firm, .35 * step(0, .06, h - under)), loose *= .82, h = under, changed = true;
          }
          // Part of what it pushes away is squeezed; the rest piles up beside it.
          const double out = (d - mouth * .96) / (.012 + mouth * .54);
          if (out > 0 && out < 6 && deep > .002) {
            const double rough = .30 + 1.15 * step(-.5, .6, layers(x * 3.6, z * 3.6, 3)) + .30 * layers(x * 11, z * 11, 3);
            const double pile = out * std::exp(1 - out) * std::max(0., rough) * (deep * std::min(moved, 4 * r + 2) / (2 * mouth) * .17 + dropped * .26);
            if (pile > 1e-6) h += std::min(pile, .5 * r), loose = std::min(1., loose + pile * 40), changed = true;
          }
          if (!changed) continue;
          if (!t) t = &tiles_[key(tx, tz)];
          t->v[0][q] = float(h), t->v[1][q] = float(firm), t->v[2][q] = float(loose), t->moving = 1.1, t->seen = turn_;
        }
    }
  if (tiles_.size() > kMost) {
    std::vector<uint64_t> ages;
    for (const auto& [k, t] : tiles_) ages.push_back(t.seen);
    std::nth_element(ages.begin(), ages.begin() + long(kMost / 10), ages.end());
    const uint64_t old = ages[kMost / 10];
    std::erase_if(tiles_, [&](const auto& e) { return e.second.seen <= old; });
  }
}

// Where it is too steep to stand, some slides to the next cell. How steep it
// can stand changes from patch to patch, so that a bank breaks in pieces.
void Powder::slide(double dt) {
  std::vector<std::pair<uint64_t, Tile*>> live;
  for (auto& [k, t] : tiles_)
    if (t.moving > 0) live.push_back({k, &t});
  if (live.empty()) return;
  std::sort(live.begin(), live.end());
  const int rounds = std::clamp(int(std::lround(dt * 180)), 1, 12);
  std::vector<std::array<float, kSide * kSide>> gains(live.size());
  for (int round = 0; round < rounds; ++round) {
    for (size_t l = 0; l < live.size(); ++l) {
      const int tx = int(uint32_t(live[l].first)), tz = int(live[l].first >> 32);
      Tile& t = *live[l].second;
      if (t.holds.empty()) {
        t.holds.resize(kSide * kSide);
        for (int j = 0; j < kSide; ++j)
          for (int i = 0; i < kSide; ++i) t.holds[size_t(j * kSide + i)] = float(.8 + .55 * step(-.4, .4, layers((tx + (i + .5) / kSide) * 3.5 + 9, (tz + (j + .5) / kSide) * 3.5 + 9, 4)));
      }
      const Tile* next[9];
      for (int b = -1; b <= 1; ++b)
        for (int a = -1; a <= 1; ++a) next[(b + 1) * 3 + a + 1] = tile(tx + a, tz + b);
      for (int j = 0; j < kSide; ++j)
        for (int i = 0; i < kSide; ++i) {
          const size_t q = size_t(j * kSide + i);
          double gained = 0;
          for (int o = 0; o < 9; ++o) {
            if (o == 4) continue;
            const int a = i + o % 3 - 1, b = j + o / 3 - 1, sx = a < 0 ? 0 : a >= kSide ? 2 : 1, sz = b < 0 ? 0 : b >= kSide ? 2 : 1;
            const Tile* n = next[sz * 3 + sx];
            // Only what slides too, or snow would be won or lost.
            if (!n || n->moving <= 0) continue;
            const size_t p = size_t((b & 31) * kSide + (a & 31));
            const double gap = (o % 2 ? 1. : M_SQRT2) / kSide, drop = double(n->v[0][p]) - t.v[0][q];
            const double firm = std::max(t.v[1][q], n->v[1][p]), loose = step(.15, .7, std::max(t.v[2][q], n->v[2][p])) * (1 - firm);
            const double hold = n->holds.empty() ? t.holds[q] : .5 * (t.holds[q] + n->holds[p]), stands = hold + 2.2 * firm * firm;
            const double over = std::fabs(drop) - (stands + (.72 - stands) * loose) * gap;
            if (over > 0) gained += (drop > 0 ? .12 : -.12) * over;
          }
          gains[l][q] = float(gained);
        }
    }
    for (size_t l = 0; l < live.size(); ++l)
      for (size_t q = 0; q < gains[l].size(); ++q)
        if (const float g = gains[l][q]; g != 0) live[l].second->v[0][q] += g, live[l].second->v[2][q] = std::min(1.f, live[l].second->v[2][q] + std::fabs(g) * 90);
  }
  for (auto& [k, t] : live) t->moving -= dt;
}

void Powder::bury(double amount, double toward, double share) {
  filling_ += amount;
  if (filling_ < .02 || tiles_.empty()) return void(filling_ = tiles_.empty() ? 0 : filling_);
  const double fell = std::exchange(filling_, 0), wx = std::cos(toward), wz = std::sin(toward);
  std::unordered_map<uint64_t, std::array<std::array<float, kSide * kSide>, 3>> now;
  for (const auto& [k, t] : tiles_) {
    const int tx = int(uint32_t(k)), tz = int(k >> 32);
    auto& out = now[k];
    for (int j = 0; j < kSide; ++j)
      for (int i = 0; i < kSide; ++i) {
        const size_t q = size_t(j * kSide + i);
        const int gi = tx * kSide + i, gj = tz * kSide + j;
        const double x = (gi + .5) / kSide, z = (gj + .5) / kSide, was = t.v[0][q];
        double around = 0, shelter = 0;
        for (int a = 0; a < 8; ++a) around += cell(gi + int(std::lround(1.5 * std::cos(a * M_PI / 4))), gj + int(std::lround(1.5 * std::sin(a * M_PI / 4))), 0) / 8;
        // The wind drops its snow right behind whatever stands in its way.
        for (int a = 1; a <= 5; ++a) shelter = std::max(shelter, height(x - wx * a * .035, z - wz * a * .035) - was);
        const double fill = fell * (.35 + 5 * share * step(0, .09, shelter)) * (1 + .6 * swells(x * 5, z * 5));
        double h = was + (around - was) * std::min(.6, fell * 2.4 * .1);
        h += h < 0 ? std::min(-h, fill * .085) : -std::min(h, fell * h * .55);
        out[0][q] = float(h), out[1][q] = float(std::max(0., t.v[1][q] - fell * 1.4)), out[2][q] = float(std::max(0., t.v[2][q] - fell * 1.5));
      }
  }
  std::erase_if(tiles_, [&](auto& e) {
    e.second.v = now[e.first];
    return std::all_of(e.second.v[0].begin(), e.second.v[0].end(), [](float v) { return std::fabs(v) < .002f; });
  });
}

void Powder::thaw(const Context& ctx) {
  if (n_ != ctx.n) return clear();
  std::erase_if(tiles_, [&](auto& e) {
    const int tx = int(uint32_t(e.first)), tz = int(e.first >> 32);
    const auto at = [&](double x, double z) { return snow_at(ctx, tx + x, tz + z); };
    const double a = at(0, 0), b = at(.999, 0), c = at(0, .999), d = at(.999, .999);
    const double most = std::max({a, b, c, d});
    if (most < .005) return true;
    for (int j = 0, q = 0; j < kSide; ++j)
      for (int i = 0; i < kSide; ++i, ++q) {
        const double u = (i + .5) / kSide, v = (j + .5) / kSide, lies = (a * (1 - u) + b * u) * (1 - v) + (c * (1 - u) + d * u) * v;
        float& h = e.second.v[0][size_t(q)];
        h = float(clamp(h, -lies, 2 * lies));
      }
    return false;
  });
}

Json Powder::save() const {
  Json list = Json::array();
  std::vector<uint64_t> order;
  for (const auto& [k, t] : tiles_) order.push_back(k);
  std::sort(order.begin(), order.end());
  for (const uint64_t k : order) {
    const Tile& t = tiles_.at(k);
    Json e = Json::array();
    e.push(double(uint32_t(k))), e.push(double(k >> 32)), e.push(t.moving), e.push(double(t.seen));
    e.push(io::base64(reinterpret_cast<const uint8_t*>(t.v.data()), sizeof t.v));
    list.push(e);
  }
  return list;
}

void Powder::load(int n, const Json& s) {
  clear(), n_ = n, turn_ = 0;
  for (const Json& e : s.items()) {
    if (e.size() != 5 || tiles_.size() >= kMost) continue;
    const int x = int(e[0].number()), z = int(e[1].number());
    const std::vector<float> v = io::unbase64(e[4].string());
    if (x < 0 || z < 0 || x >= n || z >= n || v.size() != 3 * kSide * kSide) throw Error("saved snow is broken");
    Tile& t = tiles_[key(x, z)];
    t.moving = e[2].number(), t.seen = uint64_t(e[3].number()), turn_ = std::max(turn_, t.seen);
    for (size_t q = 0; q < v.size(); ++q) t.v[q / (kSide * kSide)][q % (kSide * kSide)] = std::isfinite(v[q]) ? v[q] : 0;
  }
}

}  // namespace tessera
