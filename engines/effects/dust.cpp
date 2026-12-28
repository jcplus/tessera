// The finest snow in the air: heavy enough to sink and roll over the ground.
#include <algorithm>
#include <array>
#include <cmath>

#include "powder.hpp"
#include "tessera/kernel/io.hpp"

namespace tessera::effects {
namespace {

constexpr double kWeight = .9;   // how hard a thick cloud pulls the air down
constexpr double kSinks = .16;   // m/s through the air
constexpr double kCurl = 16, kDrag = .35, kThins = .38, kTurn = .75;
constexpr int kRounds = 16;
constexpr size_t kMost = 40;     // pushes at a time

// Piles of soft balls that tile: a coarse and a fine one.
class Billows {
 public:
  static constexpr int kSide = 48;
  static const Billows& get() {
    static const Billows b;
    return b;
  }
  double at(int which, V3 p) const {  // p in tiles
    const double v[3] = {p.x * kSide, p.y * kSide, p.z * kSide};
    int i[3];
    double f[3];
    for (int k = 0; k < 3; ++k) i[k] = int(std::floor(v[k])), f[k] = v[k] - i[k];
    double sum = 0;
    for (int c = 0; c < 8; ++c) {
      const int x = (i[0] + (c & 1)) & 0xffff, y = (i[1] + (c >> 1 & 1)) & 0xffff, z = (i[2] + (c >> 2)) & 0xffff;
      sum += ((c & 1) ? f[0] : 1 - f[0]) * ((c >> 1 & 1) ? f[1] : 1 - f[1]) * ((c >> 2) ? f[2] : 1 - f[2]) * v_[size_t(which)][size_t(((z % kSide) * kSide + y % kSide) * kSide + x % kSide)];
    }
    return sum;
  }

 private:
  std::array<std::vector<float>, 2> v_;
  // How near the closest of many scattered points is, upside down.
  static double balls(V3 p, int period) {
    p = p * period;
    const int cx = int(std::floor(p.x)), cy = int(std::floor(p.y)), cz = int(std::floor(p.z));
    double least = 9;
    for (int z = -1; z <= 1; ++z)
      for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
          uint32_t seed = stir(cell_seed((cx + x + period) % period, (cy + y + period) % period) + uint32_t((cz + z + period) % period + period * 131));
          const V3 d = V3{cx + x + draw_from(seed), cy + y + draw_from(seed), cz + z + draw_from(seed)} - p;
          least = std::min(least, dot(d, d));
        }
    return 1 - std::min(1., std::sqrt(least));
  }
  Billows() {
    for (auto& v : v_) v.resize(size_t(kSide) * kSide * kSide);
    for (int z = 0; z < kSide; ++z)
      for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
          const V3 p{(x + .5) / kSide, (y + .5) / kSide, (z + .5) / kSide};
          const size_t k = size_t((z * kSide + y) * kSide + x);
          const double b = balls(p, 8), c = balls(p, 16);
          v_[0][k] = float(balls(p, 4) * .55 + b * .28 + c * .17), v_[1][k] = float(b * .6 + c * .4);
        }
  }
};

double bumps(V3 p) {
  const Billows& b = Billows::get();
  return b.at(0, p * .85) * .42 + b.at(1, p * 2.1) * .33 + b.at(1, p * 5.9) * .25;
}

}  // namespace

// Blends the eight cells about a point; places are in cells, the middle of the
// first at .5. Outside it is as at the edge.
float Dust::blend(const float* f, double x, double y, double z) {
  const float u = float(std::clamp(x - .5, 0., kX - 1.001)), v = float(std::clamp(y - .5, 0., kY - 1.001)), w = float(std::clamp(z - .5, 0., kZ - 1.001));
  const int i = int(u), j = int(v), k = int(w);
  const float a = u - float(i), b = v - float(j), c = w - float(k);
  const float* p = f + at(i, j, k);
  const int up = kX, in = kX * kY;
  const float l0 = (p[0] * (1 - a) + p[1] * a) * (1 - b) + (p[up] * (1 - a) + p[up + 1] * a) * b;
  const float l1 = (p[in] * (1 - a) + p[in + 1] * a) * (1 - b) + (p[in + up] * (1 - a) + p[in + up + 1] * a) * b;
  return l0 * (1 - c) + l1 * c;
}

void Dust::clear() {
  const double keep = quiet_;
  *this = Dust();
  quiet_ = std::max(keep, 9.);
}

void Dust::place(const Context& ctx) {
  double old[3];
  std::copy(corner_, corner_ + 3, old);
  const bool moved = placed_;
  if (!pushes_.empty() || !placed_) {
    // About the strongest push. While something hangs in the air the box moves
    // no further than it must, and by whole cells.
    const Push* p = &pushes_.front();
    for (const Push& q : pushes_)
      if (q.amount > p->amount) p = &q;
    const double want[3] = {p->at.x, ctx.height(p->at.x, p->at.z) + drift_at(ctx, p->at.x, p->at.z) - .5, p->at.z}, size[3] = {kX * kCell, 0, kZ * kCell}, room[3] = {kX * kCell / 2 - 1.1, .4, kZ * kCell / 2 - 1.1};
    for (int k = 0; k < 3; ++k) {
      const double off = want[k] - corner_[k] - size[k] / 2;
      if (!placed_) corner_[k] = std::round((want[k] - size[k] / 2) / kCell) * kCell;
      else if (std::fabs(off) > room[k]) corner_[k] += std::round((off - std::copysign(room[k], off)) / kCell) * kCell;
    }
    placed_ = true;
  }
  if (wind_[0].empty()) {
    for (Field* f : {&wind_[0], &wind_[1], &wind_[2], &dust_, &press_}) f->assign(kCells, 0.f);
    for (auto& r : rode_)
      for (Field& f : r) f.assign(kCells, 0.f);
  }
  int by[3];
  for (int k = 0; k < 3; ++k) by[k] = moved ? int(std::lround((corner_[k] - old[k]) / kCell)) : 0;
  if (by[0] || by[1] || by[2]) {
    Field next(kCells);
    auto shift = [&](Field& f) {
      for (int z = 0; z < kZ; ++z)
        for (int y = 0; y < kY; ++y)
          for (int x = 0; x < kX; ++x) {
            const int a = x + by[0], b = y + by[1], c = z + by[2];
            next[at(x, y, z)] = a < 0 || b < 0 || c < 0 || a >= kX || b >= kY || c >= kZ ? 0 : f[at(a, b, c)];
          }
      f.swap(next);
    };
    for (Field* f : {&wind_[0], &wind_[1], &wind_[2], &dust_, &press_}) shift(*f);
    for (auto& r : rode_)
      for (Field& f : r) shift(f);
  } else if (!solid_.empty()) return;
  solid_.assign(kCells, 0);
  for (int z = 0; z < kZ; ++z)
    for (int x = 0; x < kX; ++x) {
      const double px = corner_[0] + (x + .5) * kCell, pz = corner_[2] + (z + .5) * kCell, top = ctx.height(px, pz) + drift_at(ctx, px, pz);
      for (int y = 0; y < kY && corner_[1] + (y + .5) * kCell < top; ++y) solid_[at(x, y, z)] = 1;
    }
}

void Dust::step(const Context& ctx, double dt, V3 wind) {
  if (!busy()) return;
  if (!pushes_.empty()) quiet_ = 0;
  quiet_ += dt;
  if (quiet_ >= 9) {
    clear();
    return;
  }
  place(ctx);
  age_ += dt;
  if (pushes_.size() > kMost) {  // the thinnest are left out
    std::stable_sort(pushes_.begin(), pushes_.end(), [](const Push& a, const Push& b) { return a.amount > b.amount; });
    pushes_.resize(kMost);
  }
  const float h = float(dt / kCell);
  auto each = [](auto&& f) {
    for (int z = 0; z < kZ; ++z)
      for (int y = 0; y < kY; ++y)
        for (int x = 0; x < kX; ++x) f(x, y, z, at(x, y, z));
  };
  // 0 at the open sides, 1 a little way in.
  auto inward = [](int x, int y, int z) {
    return float(eased(std::min(std::min(x, kX - 1 - x), std::min(z, kZ - 1 - z)) * kCell / .4) * eased((kY - 1 - y) * kCell / .4));
  };
  // The wind carries itself.
  Field next[3], spin[4];
  for (Field& f : next) f.resize(kCells);
  for (Field& f : spin) f.assign(kCells, 0.f);
  each([&](int x, int y, int z, size_t k) {
    const double a = x + .5 - h * wind_[0][k], b = y + .5 - h * wind_[1][k], c = z + .5 - h * wind_[2][k];
    for (int i = 0; i < 3; ++i) next[i][k] = blend(wind_[i].data(), a, b, c);
  });
  // The swirls in it, spun up again where the cells blur them.
  auto near = [](const Field& f, int x, int y, int z) { return f[at(std::clamp(x, 0, kX - 1), std::clamp(y, 0, kY - 1), std::clamp(z, 0, kZ - 1))]; };
  auto across = [&](const Field& f, int axis, int x, int y, int z) {
    return axis == 0 ? near(f, x + 1, y, z) - near(f, x - 1, y, z) : axis == 1 ? near(f, x, y + 1, z) - near(f, x, y - 1, z) : near(f, x, y, z + 1) - near(f, x, y, z - 1);
  };
  each([&](int x, int y, int z, size_t k) {
    const float s = float(.5 / kCell);
    const float a = (across(next[2], 1, x, y, z) - across(next[1], 2, x, y, z)) * s, b = (across(next[0], 2, x, y, z) - across(next[2], 0, x, y, z)) * s, c = (across(next[1], 0, x, y, z) - across(next[0], 1, x, y, z)) * s;
    spin[0][k] = a, spin[1][k] = b, spin[2][k] = c, spin[3][k] = std::sqrt(a * a + b * b + c * c);
  });
  const double breeze = 1 - std::exp(-dt * (.4 + .25 * len(wind))), slows = std::exp(-dt * kDrag);
  each([&](int x, int y, int z, size_t k) {
    if (solid_[k]) {
      for (int i = 0; i < 3; ++i) wind_[i][k] = 0;
      return;
    }
    V3 v{next[0][k], next[1][k], next[2][k]};
    v.y -= dt * kWeight * std::min(2.f, dust_[k]);
    const V3 toward{across(spin[3], 0, x, y, z), across(spin[3], 1, x, y, z), across(spin[3], 2, x, y, z)};
    v = v + cross(toward * (1 / (len(toward) + 1e-3)), V3{spin[0][k], spin[1][k], spin[2][k]}) * (dt * kCurl * kCell);
    v.x += (wind.x - v.x) * breeze, v.z += (wind.z - v.z) * breeze;
    const V3 p{corner_[0] + (x + .5) * kCell, corner_[1] + (y + .5) * kCell, corner_[2] + (z + .5) * kCell};
    for (const Push& q : pushes_) {
      const V3 away = p - q.at;
      const double far = len(away), r = far / q.r;
      if (r < 1.6) v = v + (q.way + away * (q.out / (far + .01)) - v) * (std::exp(-r * r * 2.2) * .92);
    }
    v = v * (slows * (.9 + .1 * inward(x, y, z)));
    wind_[0][k] = float(v.x), wind_[1][k] = float(v.y), wind_[2][k] = float(v.z);
  });
  // Air that piles up raises the pressure, which pushes it apart again.
  Field pile(kCells), other(kCells);
  auto speed = [&](int axis, int x, int y, int z) { return y < 0 ? 0.f : near(wind_[axis], x, y, z); };
  each([&](int x, int y, int z, size_t k) {
    pile[k] = .5f * (speed(0, x + 1, y, z) - speed(0, x - 1, y, z) + speed(1, x, y + 1, z) - speed(1, x, y - 1, z) + speed(2, x, y, z + 1) - speed(2, x, y, z - 1));
  });
  auto pressure = [&](int x, int y, int z, float here) {
    if (y < 0) return here;
    if (x < 0 || z < 0 || x >= kX || y >= kY || z >= kZ) return 0.f;
    const size_t k = at(x, y, z);
    return solid_[k] ? here : press_[k];
  };
  for (int i = 0; i < kRounds; ++i) {
    each([&](int x, int y, int z, size_t k) {
      const float p = press_[k];
      other[k] = (pressure(x + 1, y, z, p) + pressure(x - 1, y, z, p) + pressure(x, y + 1, z, p) + pressure(x, y - 1, z, p) + pressure(x, y, z + 1, p) + pressure(x, y, z - 1, p) - pile[k]) / 6;
    });
    press_.swap(other);
  }
  each([&](int x, int y, int z, size_t k) {
    if (solid_[k]) return;
    const float p = press_[k];
    wind_[0][k] -= .5f * (pressure(x + 1, y, z, p) - pressure(x - 1, y, z, p));
    wind_[1][k] -= .5f * (pressure(x, y + 1, z, p) - pressure(x, y - 1, z, p));
    wind_[2][k] -= .5f * (pressure(x, y, z + 1, p) - pressure(x, y, z - 1, p));
  });
  // It carries the dust there and back, and half of what the round trip got
  // wrong is taken off, within the values the dust came from.
  Field there(kCells);
  auto from = [&](size_t k, int x, int y, int z, float way, double out[3]) {
    out[0] = x + .5 - way * h * wind_[0][k], out[1] = y + .5 - way * h * (wind_[1][k] - kSinks), out[2] = z + .5 - way * h * wind_[2][k];
  };
  each([&](int x, int y, int z, size_t k) {
    double p[3];
    from(k, x, y, z, 1, p), there[k] = blend(dust_.data(), p[0], p[1], p[2]);
  });
  Field fixed(kCells);
  each([&](int x, int y, int z, size_t k) {
    if (solid_[k]) {
      fixed[k] = 0;
      return;
    }
    double p[3], q[3];
    from(k, x, y, z, 1, p), from(k, x, y, z, -1, q);
    float now = there[k] + .5f * (dust_[k] - blend(there.data(), q[0], q[1], q[2])), lo = 1e3f, hi = -1e3f;
    const int i = int(std::floor(p[0] - .5)), j = int(std::floor(p[1] - .5)), l = int(std::floor(p[2] - .5));
    for (int c = 0; c < 8; ++c) {
      const float v = near(dust_, i + (c & 1), j + (c >> 1 & 1), l + (c >> 2));
      lo = std::min(lo, v), hi = std::max(hi, v);
    }
    now = std::clamp(now, lo, hi);
    const V3 at{corner_[0] + (x + .5) * kCell, corner_[1] + (y + .5) * kCell, corner_[2] + (z + .5) * kCell};
    for (const Push& s : pushes_) {
      const double r = len(at - s.at) / s.r;
      if (r < 2.4) now += float(s.amount * std::exp(-r * r * 2.6));
    }
    now = std::max(0.f, now * float(std::exp(-dt * kThins * (1 + .35 * len(wind)))) - float(dt * .012));
    fixed[k] = std::min(4.f, now) * (.92f + .08f * inward(x, y, z));
  });
  dust_.swap(fixed);
  // The fine shapes ride along. Two copies start over by turns before they smear.
  for (int i = 0; i < 2; ++i) {
    const double turn = std::fmod(age_ / kTurn + i * .5, 1);
    const bool anew = turn < dt / kTurn;
    for (Field& f : next) std::fill(f.begin(), f.end(), 0.f);
    if (!anew)
      each([&](int x, int y, int z, size_t k) {
        for (int a = 0; a < 3; ++a) next[a][k] = blend(rode_[i][a].data(), x + .5 - h * wind_[0][k], y + .5 - h * wind_[1][k], z + .5 - h * wind_[2][k]) - float(dt) * wind_[a][k];
      });
    for (int a = 0; a < 3; ++a) rode_[i][a].swap(next[a]);
  }
  pushes_.clear();
}

double Dust::total() const {
  double sum = 0;
  for (float v : dust_) sum += v;
  return sum * kCell * kCell * kCell;
}
double Dust::leak() const {
  if (wind_[0].empty()) return 0;
  double most = 0;
  for (int z = 2; z < kZ - 2; ++z)
    for (int y = 2; y < kY - 2; ++y)
      for (int x = 2; x < kX - 2; ++x) {
        const double d = wind_[0][at(x + 1, y, z)] - wind_[0][at(x - 1, y, z)] + wind_[1][at(x, y + 1, z)] - wind_[1][at(x, y - 1, z)] + wind_[2][at(x, y, z + 1)] - wind_[2][at(x, y, z - 1)];
        most = std::max(most, std::fabs(d) / (2 * kCell));
      }
  return most;
}
double Dust::thick(V3 p) const {
  return dust_.empty() ? 0 : blend(dust_.data(), (p.x - corner_[0]) / kCell, (p.y - corner_[1]) / kCell, (p.z - corner_[2]) / kCell);
}

void Dust::present(Scene& scene) const {
  if (dust_.empty() || !scene.wants("effects.powder")) return;
  // Finer cells than the flow has, carved by the shapes that ride on it: the
  // middle stays whole and the thin edges tear.
  int lo[3] = {kX, kY, kZ}, hi[3] = {-1, -1, -1};
  for (int z = 0; z < kZ; ++z)
    for (int y = 0; y < kY; ++y)
      for (int x = 0; x < kX; ++x)
        if (dust_[at(x, y, z)] > .004f) {
          const int i[3] = {x, y, z};
          for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], i[k]), hi[k] = std::max(hi[k], i[k]);
        }
  if (hi[0] < 0) return;
  Volume v;
  double size = 0;
  for (int k = 0; k < 3; ++k) lo[k] = std::max(0, lo[k] - 1), size = std::max(size, hi[k] + 2. - lo[k]);
  const double cell = std::max(.4, size / 72);  // in cells of the flow
  v.name = "effects.powder", v.albedo = .98f, v.cell = float(cell * kCell);
  for (int k = 0; k < 3; ++k) v.at[k] = float(corner_[k] + lo[k] * kCell), v.n[k] = std::clamp(int(std::ceil((hi[k] + 2 - lo[k]) / cell)), 2, 72);
  v.cells.assign(size_t(v.n[0]) * size_t(v.n[1]) * size_t(v.n[2]) * 3, 0.f);
  const double turn[2] = {std::fmod(age_ / kTurn, 1), std::fmod(age_ / kTurn + .5, 1)}, part[2] = {1 - std::fabs(turn[0] * 2 - 1), 1 - std::fabs(turn[1] * 2 - 1)}, even = std::hypot(part[0], part[1]);
  size_t k = 0;
  for (int z = 0; z < v.n[2]; ++z)
    for (int y = 0; y < v.n[1]; ++y)
      for (int x = 0; x < v.n[0]; ++x, k += 3) {
        const double a = lo[0] + (x + .5) * cell, b = lo[1] + (y + .5) * cell, c = lo[2] + (z + .5) * cell;
        const double here = blend(dust_.data(), a, b, c) * eased(std::min(std::min(a, kX - a), std::min(c, kZ - c)) * kCell / .55);
        if (here < .004) continue;
        const V3 p{corner_[0] + a * kCell, corner_[1] + b * kCell, corner_[2] + c * kCell};
        double shape = -.4;
        for (int i = 0; i < 2; ++i) {
          const auto& r = rode_[i];
          const V3 off{blend(r[0].data(), a, b, c), blend(r[1].data(), a, b, c), blend(r[2].data(), a, b, c)};
          shape += part[i] * bumps(p + off + V3{.43, .43, .43} * (1 - i));
        }
        shape = .4 + shape / even;
        const double left = clamp(.5 + (shape - .4) * 3.3, .04, 1);
        v.cells[k] = float(9 * clamp((here - (1 - left) * .8) / left, 0, 4) * eased(here / .1));
      }
  scene.volumes.push_back(std::move(v));
}

Json Dust::save() const {
  Json s = Json::object();
  if (!busy()) return s;
  s["quiet"] = quiet_, s["age"] = age_, s["placed"] = placed_, s["corner"] = Json::list(std::vector<double>{corner_[0], corner_[1], corner_[2]});
  Json air = Json::array(), pushes = Json::array();
  std::vector<const Field*> all{&wind_[0], &wind_[1], &wind_[2], &dust_, &press_};
  for (const auto& r : rode_)
    for (const Field& f : r) all.push_back(&f);
  if (!dust_.empty())
    for (const Field* f : all) air.push(io::base64(reinterpret_cast<const uint8_t*>(f->data()), f->size() * 4));
  for (const Push& p : pushes_) pushes.push(Json::list(std::vector<double>{p.at.x, p.at.y, p.at.z, p.way.x, p.way.y, p.way.z, p.r, p.out, p.amount}));
  s["air"] = air, s["pushes"] = pushes;
  return s;
}
void Dust::load(const Json& s) {
  *this = Dust();
  if (!s.has("quiet") || s.get("corner").size() != 3) return;
  std::vector<Field> all;
  for (const Json& f : s.get("air").items()) {
    all.push_back(io::unbase64(f.string()));
    if (all.back().size() != kCells) return;
  }
  if (all.size() == 11) {
    for (int i = 0; i < 3; ++i) wind_[i] = all[size_t(i)], rode_[0][i] = all[size_t(5 + i)], rode_[1][i] = all[size_t(8 + i)];
    dust_ = all[3], press_ = all[4];
  } else if (!all.empty()) return;
  quiet_ = s.num("quiet", 0), age_ = s.num("age", 0), placed_ = s.flag("placed", false);
  for (size_t i = 0; i < 3; ++i) corner_[i] = s.get("corner")[i].number();
  for (const Json& p : s.get("pushes").items())
    if (p.size() == 9) pushes_.push_back({{p[0].number(), p[1].number(), p[2].number()}, {p[3].number(), p[4].number(), p[5].number()}, p[6].number(), p[7].number(), p[8].number()});
}

}  // namespace tessera::effects
