#include "ripples.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace tessera::hydro {
namespace {
constexpr float kNone = -1e6f;
constexpr const char* kStill = "hydro.still";

double hash(int x, int z) {
  uint32_t h = uint32_t(x) * 374761393u + uint32_t(z) * 668265263u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return double((h ^ (h >> 16)) & 0xffffff) / double(0xffffff);
}
double lump(double x, double z) {
  const double fx = std::floor(x), fz = std::floor(z);
  const int i = int(fx), j = int(fz);
  double u = x - fx, v = z - fz;
  u = u * u * (3 - 2 * u), v = v * v * (3 - 2 * v);
  return (hash(i, j) * (1 - u) + hash(i + 1, j) * u) * (1 - v) + (hash(i, j + 1) * (1 - u) + hash(i + 1, j + 1) * u) * v;
}
}  // namespace

double relief(double x, double z) { return .075 * (lump(x * .55, z * .55) - .5) + .032 * (lump(x * 1.7 + 19, z * 1.7 + 7) - .5) + .012 * (lump(x * 5.3 + 3, z * 5.3 + 41) - .5); }

Json Ripples::set(const Context& ctx, const Json& a) {
  Json r = Json::object();
  if (a.flag("remove", false)) {
    *this = Ripples();
    r["removed"] = true;
    return r;
  }
  if (!ctx.find("terrain.height")) throw Error("ripples need terrain.height");
  const double size = a.num("size", 14), cell = a.num("cell", .08);
  if (!(size >= 2 && size <= 64)) throw Error("size must be 2..64 metres");
  if (!(cell >= .03 && cell <= .5) || size / cell > 512) throw Error("cell must be 0.03..0.5 metres, at most 512 to a side");
  const int follow = a.integer("follow", 0);
  if (!follow && !(a.has("x") && a.has("z"))) throw Error("ripples need x and z, or a body to follow");
  const double x = a.num("x", ctx.n / 2.), z = a.num("z", ctx.n / 2.);
  if (!std::isfinite(x) || !std::isfinite(z) || std::fabs(x) > 1e5 || std::fabs(z) > 1e5) throw Error("x and z must be on the map");
  const double foam_gain = a.num("shore_foam_gain", 1);
  if (!(foam_gain >= 0 && foam_gain <= 4)) throw Error("shore_foam_gain must be 0..4");
  *this = Ripples();
  shore_foam_gain_ = foam_gain;
  n_ = int(std::ceil(size / cell)), cell_ = cell, follow_ = follow;
  shore_spray_ = a.flag("shore_spray", false);
  for (auto* f : {&up_, &speed_, &depth_, &foam_, &crest_}) f->assign(size_t(n_) * n_, 0);
  light_.assign(size_t(n_) * n_, 1);
  x0_ = int(std::floor(x / cell_)) - n_ / 2, z0_ = int(std::floor(z / cell_)) - n_ / 2;
  r["cells"] = n_, r["cell"] = cell_;
  return r;
}

// Goes along by whole cells; what was there stays where it is in the world.
void Ripples::place(const Context&, double x, double z) {
  const int nx = int(std::floor(x / cell_)) - n_ / 2, nz = int(std::floor(z / cell_)) - n_ / 2, dx = nx - x0_, dz = nz - z0_;
  if (std::abs(dx) < 8 && std::abs(dz) < 8) return;
  std::vector<float> up(up_.size(), 0), speed(up_.size(), 0), foam(up_.size(), 0);
  for (int j = 0; j < n_; ++j)
    for (int i = 0; i < n_; ++i) {
      const int a = i + dx, b = j + dz;
      if (a < 0 || b < 0 || a >= n_ || b >= n_) continue;
      up[size_t(j) * n_ + i] = up_[size_t(b) * n_ + a], speed[size_t(j) * n_ + i] = speed_[size_t(b) * n_ + a], foam[size_t(j) * n_ + i] = foam_[size_t(b) * n_ + a];
    }
  up_.swap(up), speed_.swap(speed), foam_.swap(foam), x0_ = nx, z0_ = nz, age_ = 1e9;
}

// The still surface has to change as smoothly as the depth does: a film that
// wavers about some least depth must not switch its cell on and off, or the rim
// jumps between the shape of the bed and that of the grid. So each cell counts
// by how deep it is, its level spreads out evenly to all sides, and the further
// from water the lower it lies, until it is under the bed.
void Ripples::level(Context& ctx) {
  const Channel *h = ctx.find("terrain.height"), *d = ctx.find("hydro.depth");
  const int n = ctx.n;
  Channel& out = ctx.channel(kStill);
  if (!h || !d) return void(std::fill(out.data.begin(), out.data.end(), kNone));
  const size_t all = size_t(n) * n;
  std::vector<float> sum(all, 0), share(all, 0), line(size_t(n) * 2);
  // About one height, so that small differences are not lost in great ones.
  double middle = 0, count = 0;
  for (size_t k = 0; k < all; ++k)
    if (d->data[k] > .004f) middle += h->data[k] + d->data[k], count += 1;
  middle = count ? middle / count : 0;
  std::vector<uint8_t> row(size_t(n), 0);
  for (int z = 0; z < n; ++z)
    for (int x = 0; x < n; ++x) {
      const size_t k = size_t(z) * n + x;
      const float w = float(eased((d->data[k] - .004) / .026));
      if (w > 0) share[k] = w, sum[k] = w * float(h->data[k] + d->data[k] - middle), row[size_t(z)] = 1;
    }
  // Each pass takes in two cells to every side, by 1 4 6 4 1.
  auto spread = [&](size_t from, size_t by) {
    auto at = [&](const std::vector<float>& f, int i) { return i < 0 || i >= n ? 0.f : f[from + size_t(i) * by]; };
    for (int i = 0; i < n; ++i) {
      line[size_t(i)] = (at(sum, i - 2) + at(sum, i + 2)) * .0625f + (at(sum, i - 1) + at(sum, i + 1)) * .25f + at(sum, i) * .375f;
      line[size_t(n + i)] = (at(share, i - 2) + at(share, i + 2)) * .0625f + (at(share, i - 1) + at(share, i + 1)) * .25f + at(share, i) * .375f;
    }
    for (int i = 0; i < n; ++i) sum[from + size_t(i) * by] = line[size_t(i)], share[from + size_t(i) * by] = line[size_t(n + i)];
  };
  for (int pass = 0; pass < 2; ++pass) {
    for (int z = 0; z < n; ++z)
      if (row[size_t(z)]) spread(size_t(z) * n, 1);
    for (int x = 0; x < n; ++x) spread(size_t(x), size_t(n));
    std::fill(row.begin(), row.end(), 1);
  }
  bool fresh = false;
  for (size_t k = 0; k < all; ++k) {
    float now = kNone;
    if (share[k] > 1e-3f) {
      const double w = share[k], sunk = .13 * (1 - eased((w - .004) / .1));
      now = float(std::min(sum[k] / w + middle, h->data[k] + d->data[k] + .04) - sunk);
    }
    // What is there goes over to it within a second or two.
    float& was = out.data[k];
    if (was != kNone && now != kNone && std::fabs(was - now) < .3f) now = was + (now - was) * .4f;
    if (std::fabs(was - now) > 1e-5f) was = now, fresh = true;
  }
  if (fresh) ctx.touch(kStill);
}

double Ripples::deep(const Context& ctx, double x, double z) const {
  const Channel *s = ctx.find(kStill), *h = ctx.find("terrain.height");
  const int n = ctx.n;
  if (!s || !h || x < 0 || z < 0 || x > n - 1.001 || z > n - 1.001) return 0;
  const int i = int(x), j = int(z);
  const double u = x - i, v = z - j;
  double top = 0, all = 0, bed = 0;
  for (int b = 0; b < 2; ++b)
    for (int a = 0; a < 2; ++a) {
      const size_t k = size_t(j + b) * n + i + a;
      const double w = (a ? u : 1 - u) * (b ? v : 1 - v);
      bed += w * h->data[k];
      if (s->data[k] != kNone) top += w * s->data[k], all += w;
    }
  if (all <= 1e-6) return 0;
  return std::max(0., top / all - bed - relief(x, z));
}

void Ripples::push(double x, double z, double r, double v) {
  const double cx = x / cell_ - x0_, cz = z / cell_ - z0_, w = std::max(r / cell_, 1.);
  for (int j = std::max(0, int(cz - 2 * w)); j <= std::min(n_ - 1, int(cz + 2 * w) + 1); ++j)
    for (int i = std::max(0, int(cx - 2 * w)); i <= std::min(n_ - 1, int(cx + 2 * w) + 1); ++i) {
      const double q = ((i - cx) * (i - cx) + (j - cz) * (j - cz)) / (w * w);
      // Down in the middle and up round it: no water is made or lost.
      speed_[size_t(j) * n_ + i] += float(v * (1 - q) * std::exp(-q));
    }
}

double Ripples::random() { return dice_ = dice_ * 1664525u + 1013904223u, double(dice_ >> 8) / double(1 << 24); }

double Ripples::top(const Context& ctx, double x, double z) const {
  double up = 0;
  const double u = x / cell_ - x0_ - .5, v = z / cell_ - z0_ - .5;
  if (u >= 0 && v >= 0 && u < n_ - 1 && v < n_ - 1) {
    const int i = int(u), j = int(v);
    for (int b = 0; b < 2; ++b)
      for (int a = 0; a < 2; ++a) {
        const size_t k = size_t(j + b) * n_ + i + a;
        up += (a ? u - i : 1 - u + i) * (b ? v - j : 1 - v + j) * (up_[k] + crest_[k]);
      }
  }
  return ctx.height(x, z) + relief(x, z) + deep(ctx, x, z) + up;
}

void Ripples::kick(double x, double z, double r, double v, double air) {
  const double cx = x / cell_ - x0_ - .5, cz = z / cell_ - z0_ - .5, w = std::max(r / cell_, 1.75);
  v *= std::min(1., r * r / (w * w * cell_ * cell_));  // the same water, spread wider on a coarse grid
  for (int j = std::max(0, int(std::ceil(cz - w))); j <= std::min(n_ - 1, int(cz + w)); ++j)
    for (int i = std::max(0, int(std::ceil(cx - w))); i <= std::min(n_ - 1, int(cx + w)); ++i) {
      const double q = 1 - ((i - cx) * (i - cx) + (j - cz) * (j - cz)) / (w * w);
      const size_t k = size_t(j) * n_ + i;
      if (q <= 0 || depth_[k] <= 0) continue;
      speed_[k] += float(v * q * q), foam_[k] = float(std::min(1., foam_[k] + q * air));
    }
}

// Pressed up before a body that moves, drawn down behind it; the figures hold
// for a body of 0.23 m and a sixtieth of a second.
void Ripples::drag(double x, double z, double r, double vx, double vz, double vy, double share) {
  const double size = r / .23, root = std::sqrt(size), v = std::hypot(vx, vz) / root, press = clamp(-vy / root * .045, -.075, .075);
  if (v < .005 && std::fabs(press) < .001) return;
  const double way = std::atan2(vz, vx), w = std::min(v, 2.52);
  for (int i = 0; i < 20; ++i) {
    const double t = i * M_PI / 10, c = std::cos(t);
    kick(x + r * std::cos(way + t), z + r * std::sin(way + t), .091 * size, (press + (.154 - .044 * std::min(1., w / 1.5)) * w * c) * root * share,
         .031 * std::max(0., w - .56) * std::fabs(c) * share);
  }
}

void Ripples::strike(double x, double z, double power, double size, bool entry) {
  const double p = clamp(power, .16, 1.25), root = std::sqrt(size), share = entry ? std::min(1., p) : 1;
  if (hits_.size() == 10) hits_.erase(hits_.begin());
  Hit h{x, z, p, random() * 2 * M_PI, entry ? .164 : .059 * p, entry ? 1.18 : 1.07, entry ? .287 : .24 * std::sqrt(p), size, 0, entry, false, {}};
  kick(x, z, (entry ? .311 : .196 * p) * size, (entry ? -1.6 * share : -1.95 * p) * root, .32);
  // What it shoved aside goes into a longer wave that runs outwards.
  const int around = entry ? 23 : 14;
  for (int i = 0; i < around; ++i) {
    const double t = i * 2 * M_PI / around, way = t + h.phase, d = ((entry ? .245 : .127 * p) + .013 * std::sin(5 * way)) * size;
    kick(x + std::cos(t) * d, z + std::sin(t) * d, (entry ? .109 : .083 * p) * size,
         (entry ? .59 * share : .775 * p) * (1 + .21 * std::cos(3 * way) + .19 * std::sin(7 * way)) * root, .13);
  }
  // Fine spray gets away before the sheet begins to tear.
  const int count = int(std::ceil((entry ? 21 : 14) * p));
  const auto either = [&] { return 2 * random() - 1; };
  for (int i = 0; i < count; ++i) {
    Burst b{};
    b.at = .022 + .048 * random(), b.angle = 2 * M_PI * (i + .43 * either()) / count + h.phase, b.lift = 1.84 + random(), b.spread = 1.24 + .73 * random(), b.count = 7;
    h.bursts.push_back(b);
  }
  if (!entry)
    for (int i = 0; i < 5; ++i) {
      Burst b{};
      b.at = .135 + .033 * random(), b.angle = 2 * M_PI * random(), b.lift = 1.21 + .69 * random(), b.spread = .23 + .48 * random(), b.count = 7, b.middle = true;
      h.bursts.push_back(b);
    }
  cast(h), hits_.push_back(std::move(h));
}

// The steep lip near the blow breaks before it turns into plain waves. It is
// laid over them for as long as it stands.
void Ripples::crest(const Hit& a) {
  const double t = a.age, life = t / a.period, p = a.power, rise = std::pow(std::sin(M_PI * std::pow(life, .73)), 1.48);
  const double r0 = a.radius + a.speed * t, reach = r0 + .216, tall = a.entry ? .079 * std::min(1., p) : .065, fine = cell_ / a.size;
  const double cx = a.x / cell_ - x0_ - .5, cz = a.z / cell_ - z0_ - .5, w = reach / fine;
  const auto bell = [](double q) { return std::exp(-q * q); };
  for (int j = std::max(0, int(std::ceil(cz - w))); j <= std::min(n_ - 1, int(cz + w)); ++j)
    for (int i = std::max(0, int(std::ceil(cx - w))); i <= std::min(n_ - 1, int(cx + w)); ++i) {
      const size_t k = size_t(j) * n_ + i;
      const double dx = (i - cx) * fine, dz = (j - cz) * fine, r = std::hypot(dx, dz);
      if (r > reach || depth_[k] <= 0) continue;
      const double way = std::atan2(dz, dx), b = way + a.phase + .067 * std::sin(6 * way + a.phase + life * 3.4);
      const double low = .39 * std::cos(3 * b) + .24 * std::sin(5 * way + a.phase);
      const double high = .23 * std::cos(9 * b + .35 + life * 2) + .16 * std::sin(14 * b + 1.21 - life * 2.3) + .13 * std::cos(23 * b - .68 + life * 3);
      const double d = r - r0 - (low * .028 + high * .039) * std::min(1., t * 19);
      const double wide = std::max((d > 0 ? .074 : .045) * (.81 + life * .42), .8 * fine), rim = bell(d / wide);
      const double back = a.entry ? 0 : .093 * bell((t - .167) / .046) * bell(r / .058);
      const double up = rise * (tall * p * rim * std::max(.06, .79 + low + .88 * high) - .039 * bell(r / (a.radius + .45 * t)) * p) + back;
      // A film has not the water for it.
      crest_[k] += float(up * a.size * clamp(depth_[k] / (.35 * a.size), 0, 1));
      foam_[k] = std::max(foam_[k], float(std::min(.86, rim * rise * (.66 + high * .77 + .18 * std::cos(36 * way + t * 8)))));
    }
}

void Ripples::burst(const Context& ctx, const Hit& a, const Burst& q) {
  const double nx = std::cos(q.angle), nz = std::sin(q.angle), rest = ctx.height(a.x, a.z) + relief(a.x, a.z) + deep(ctx, a.x, a.z), root = std::sqrt(a.size);
  double high = -1e9, r = 0;
  for (int j = -4; j <= 4; ++j) {
    const double d = std::max(0., (q.middle ? 0 : a.radius + a.speed * a.age) + j * .013);
    const double h = (top(ctx, a.x + d * a.size * nx, a.z + d * a.size * nz) - rest) / a.size;
    if (h > high) high = h, r = d;
  }
  if (high < .002) return;
  const double force = std::sqrt(a.power) * clamp(.76 + high * 4.6, .72, 1.38);
  const auto either = [&] { return 2 * random() - 1; };
  for (int j = 0; j < q.count && drops_.size() < 1900; ++j) {
    const bool mist = !q.middle || j > 3;
    const double side = (mist ? .028 : .013) * either(), width = mist ? .0014 + .0022 * random() : .00245 + .0037 * random();
    const double across = (mist ? .48 : .135) * either(), out = q.spread * force + (mist ? .62 : .21) * either();
    const double up = clamp(q.lift * force + (mist ? .93 : .38) * either(), .33, 2.8), from = r + .018 * either();
    const double x = a.x + (from * nx - side * nz) * a.size, z = a.z + (from * nz + side * nx) * a.size;
    drops_.push_back({x, top(ctx, x, z) + width, z, (out * nx - across * nz) * root, up * root, (out * nz + across * nx) * root, width * std::sqrt(a.power) * std::min(root, 1.6), 0});
  }
}

void Ripples::work(const Context& ctx, double dt) {
  std::fill(crest_.begin(), crest_.end(), 0.f);
  for (Hit& a : hits_) {
    const double root = std::sqrt(a.size), r = (a.entry ? .21 : .146 * a.power) * a.size, v = (a.entry ? 1.62 * std::min(1., a.power) : 1.95 * a.power) * root;
    a.age += dt / root;
    // The hollow falls shut and draws back again, so that a trough follows the
    // wave and no water is won.
    if (!a.back && a.age >= .49 * a.period) a.back = true, kick(a.x, a.z, r, v, .24);
    if (a.age >= a.period) {
      kick(a.x, a.z, r, -v, .075);
      continue;
    }
    crest(a);
  }
  for (Hit& a : hits_) {
    for (const Burst& b : a.bursts)
      if (a.age >= b.at) burst(ctx, a, b);
    std::erase_if(a.bursts, [&](const Burst& b) { return a.age >= b.at; });
  }
  std::erase_if(hits_, [](const Hit& a) { return a.age >= a.period; });
}

void Ripples::cast(Sheet& s) const {
  const double strength = std::sqrt(s.power), lasts = strength * (s.entry ? .16 : .131), f = s.phase;
  s.columns.resize(kAround), s.strong.assign(size_t(kAround) * kRows, 0);
  for (int i = 0; i < kAround; ++i) {
    const double t = 2 * M_PI * i / kAround + f, b = t + .11 * std::cos(4 * t + f);
    const double arc = .44 * std::sin(3 * b + f) + .27 * std::cos(5 * b - f) + .18 * std::sin(8 * b - 3 * f);
    const double finger = .52 * std::cos(12 * t - f) + .33 * std::sin(19 * t + f) + .24 * std::cos(31 * t + 2 * f);
    Column c{};
    c.nx = std::cos(t), c.nz = std::sin(t), c.arc = arc, c.finger = finger, c.live = true;
    c.lift = strength * (s.entry ? 2.16 : 1.99) * (1.055 + .33 * arc + .136 * finger);
    c.side = .18 * std::cos(6 * b - f) + .052 * std::sin(18 * t + f);
    c.spread = (s.entry ? 1.68 : 1.56) + .32 * std::cos(4 * b - 2 * f) + .26 * arc + .091 * finger;
    c.start = .004 + .009 * (1 - arc), c.end = c.start + lasts * (.93 + .14 * arc), c.offset = .018 * arc + .007 * finger;
    if (s.bow) {
      // A body that ploughs through sheds a fan to each side of its bow.
      const double lobe = std::max(0., 1 - std::pow((c.nx * s.nx + c.nz * s.nz - .54) / .5, 2));
      c.lift *= lobe * .91, c.spread *= .79, c.live = lobe > .03;
    }
    s.columns[size_t(i)] = c;
    for (int j = 0; c.live && j < kRows; ++j) {
      const double u = j / double(kRows - 1);
      const double spots = .41 * std::sin(11 * t + u * 11 + f) + .33 * std::sin(17 * t - u * 14 - f) + .28 * std::cos(t * 24 + u * 9) + .15 * std::cos(38 * t - u * 23 - f);
      s.strong[size_t(j) * kAround + i] = float(strength * (.145 + .021 * arc + .017 * finger + .053 * spots + .045 * u + (s.entry ? .017 : 0)));
    }
  }
}

void Ripples::cast(const Hit& h) {
  if (sheets_.size() == 6) sheets_.erase(sheets_.begin());
  Sheet s{};
  s.x = h.x, s.z = h.z, s.power = h.power, s.phase = h.phase, s.radius = h.radius, s.speed = h.speed, s.size = h.size, s.entry = h.entry;
  cast(s);
  const size_t all = size_t(kAround) * kRows;
  s.edge.assign(all, 1), s.from.assign(all * 6, 0), s.at.assign(all * 7, 0), s.born.assign(all, 0);
  sheets_.push_back(std::move(s));
}

// Moves one sheet on; false once nothing of it is left. Places are kept in its
// own measure about where it began, heights from nought.
bool Ripples::hang(const Context& ctx, Sheet& s, double seconds) {
  const double root = std::sqrt(s.size), dt = seconds / root;
  s.age += dt;
  if (s.age > .36) return false;
  const bool first = s.last.empty();
  if (first) s.last.assign(kAround, 0);
  const auto spot = [](int j, int i) { return size_t(j) * kAround + size_t((i + kAround) % kAround); };
  for (int i = 0; i < kAround; ++i) {
    const Column& c = s.columns[size_t(i)];
    const double d = s.radius + s.age * s.speed + c.offset, x = d * c.nx + s.vx * s.age, z = d * c.nz + s.vz * s.age;
    const double y = top(ctx, s.x + x * s.size, s.z + z * s.size) / s.size, was = first ? y : s.last[size_t(i)];
    s.last[size_t(i)] = float(y);
    for (int j = 0; j < kRows; ++j) {
      const size_t k = spot(j, i);
      float *at = &s.at[k * 7], *o = &s.from[k * 6];
      const double u = j / double(kRows - 1), a = s.age - c.start - u * (c.end - c.start);
      if (a <= 0 || j == kRows - 1 || !c.live) {
        at[0] = float(x), at[1] = float(y - .012), at[2] = float(z);
        continue;
      }
      if (!s.born[k]) {
        s.born[k] = 1;
        // The lip rolls out and down, so that the sheet can fold over.
        const double roll = std::exp(-u * 9);
        const double out = c.spread * (1 - .28 * std::sin(M_PI * u)) + .255 * roll + .077 * std::sin(11 * u + s.phase + 3 * c.arc) + .051 * std::sin(15 * u + 2 * c.finger);
        const double side = c.side * (1 - .9 * u) + .075 * std::sin(12 * u + 6 * c.arc);
        o[0] = float(x - (c.nx * s.speed + s.vx) * a), o[1] = float(y + (was - y) * a / dt - .004), o[2] = float(z - (c.nz * s.speed + s.vz) * a);
        o[3] = float(c.nx * out - c.nz * side + s.vx * .76), o[5] = float(c.nz * out + c.nx * side + s.vz * .76);
        o[4] = float(c.lift * (1 - .65 * u - .155 * roll) + .085 * std::sin(8 * u + c.arc * 3) + .036 * std::cos(19 * u + 4 * c.finger));
      }
      at[0] = float(o[0] + a * o[3]), at[1] = float(o[1] + a * (o[4] - 9.81 * a * .5)), at[2] = float(o[2] + a * o[5]);
    }
  }
  bool left = false;
  for (int j = 0; j < kRows; ++j)
    for (int i = 0; i < kAround; ++i) {
      const size_t k = spot(j, i);
      const Column& c = s.columns[size_t(i)];
      float* at = &s.at[k * 7];
      const auto p = [&](size_t q) { const float* v = &s.at[q * 7]; return V3{v[0], v[1], v[2]}; };
      const V3 n = cross(p(spot(j, i + 1)) - p(spot(j, i - 1)), p(spot(std::min(j + 1, kRows - 1), i)) - p(spot(std::max(j - 1, 0), i)));
      const double area = len(n), u = j / double(kRows - 1), stretch = std::min(4., area / (.000065 + .002 * s.radius));
      at[3] = float(n.x / std::max(area, 1e-7)), at[4] = float(n.y / std::max(area, 1e-7)), at[5] = float(n.z / std::max(area, 1e-7));
      const double old = s.edge[k], margin = std::min(s.strong[k] - s.age - .008 * stretch, old - dt * .58), out = s.age - c.start - u * (c.end - c.start);
      s.edge[k] = float(margin), at[6] = float(std::min(margin / .024, out / .022 + .25));
      left |= margin > 0;
      const bool bead = j == 1 && i % 3 == 0 && out >= .031 && out < .031 + dt && margin > 0, lip = j == 0 || bead;
      if (!(bead || (old > 0 && margin <= 0)) || !s.born[k] || out <= .005) continue;
      if (drops_.size() >= 1900 || random() > (lip ? .76 : .079)) continue;
      const V3 w{s.x + at[0] * s.size, at[1] * s.size, s.z + at[2] * s.size};
      if (w.y < top(ctx, w.x, w.z) + .006 * s.size) continue;
      const auto either = [&] { return 2 * random() - 1; };
      const float* o = &s.from[k * 6];
      const double r = (.0047 + .0045 * random()) / (1 + stretch * .113) * std::min(root, 1.6), vy = o[4] - 9.81 * out + (bead ? .09 + .56 * random() : 0);
      const auto off = [&](double loose, double width) {
        const double a = o[3] + loose * either(), b = vy + loose * 1.5 * either(), e = o[5] + loose * either();
        drops_.push_back({w.x, w.y, w.z, a * root, b * root, e * root, width, 0});
      };
      off(.17, r);
      if (random() < .61) off(.36, r * .48);
    }
  return left;
}

// Drops fly, slow down in the air the more the smaller they are, and rain back.
void Ripples::fly(const Context& ctx, double dt) {
  for (Drop& d : drops_) {
    const double slow = std::exp(-.00185 * dt / d.r);
    d.age += dt, d.x += d.vx * dt, d.y += (d.vy - .5 * 9.81 * dt) * dt, d.z += d.vz * dt;
    d.vx *= slow, d.vz *= slow, d.vy = (d.vy - 9.81 * dt) * slow;
    if (d.vy >= 0 || d.y >= top(ctx, d.x, d.z)) continue;
    if (d.r > .0039 && d.vy < -.2 && deep(ctx, d.x, d.z) > .003) {
      const double hit = clamp(d.r * d.r / 8.1e-5 * -d.vy * .28, .047, .52);
      push(d.x, d.z, .028 + d.r * 3.9, -hit), kick(d.x, d.z, .028 + d.r * 3.9, 0, hit * .82);
    }
    d.r = 0;
  }
  std::erase_if(drops_, [](const Drop& d) { return d.r <= 0; });
}

// Waves of a depth that changes: they slow and steepen towards the rim. All
// eight neighbours pull, the sides four times as hard as the corners, or a
// ring would run faster along the grid than across it.
void Ripples::run(double dt) {
  const int steps = std::max(1, int(std::ceil(dt * 2.2 / (cell_ * .6))));
  const float h = float(dt / steps), calm = float(std::exp(-.55 * h)), k2 = float(9.81 / (cell_ * cell_));
  const size_t w = size_t(n_);
  const size_t side[4] = {size_t(-1), 1, size_t(0) - w, w}, corner[4] = {size_t(0) - w - 1, size_t(0) - w + 1, w - 1, w + 1};
  for (int s = 0; s < steps; ++s) {
    for (size_t j = 1; j + 1 < w; ++j)
      for (size_t i = 1; i + 1 < w; ++i) {
        const size_t k = j * w + i;
        const float d = depth_[k];
        if (d <= 0) { speed_[k] = up_[k] = 0; continue; }
        float pull = 0, slant = 0;
        const auto by = [&](size_t o) { return depth_[o] > 0 ? std::min(.45f, .5f * (d + depth_[o])) * (up_[o] - up_[k]) : 0.f; };
        for (const size_t o : side) pull += by(k + o);
        for (const size_t o : corner) slant += by(k + o);
        speed_[k] = (speed_[k] + (4 * pull + slant) / 6 * k2 * h) * calm;
      }
    for (size_t k = 0; k < up_.size(); ++k) up_[k] = std::clamp(up_[k] + speed_[k] * h, -std::min(.9f * depth_[k], .3f), .3f);
    // It runs out over the border of the window.
    for (size_t i = 0; i < w; ++i)
      for (size_t m = 0; m < 10; ++m)
        for (size_t k : {m * w + i, (w - 1 - m) * w + i, i * w + m, i * w + w - 1 - m}) up_[k] *= .9f + .01f * float(m), speed_[k] *= .9f + .01f * float(m);
  }
  const float fade = float(std::exp(-4.1 * dt));
  for (float& f : foam_) f = f < 1e-4f ? 0 : f * fade;
}

// Each cell of the surface bends the sunlight that falls on it. It lands as a
// square of the same size and is shared out among the cells it covers.
void Ripples::focus(const Context& ctx) {
  V3 sun{};
  for (const char* name : {"weather.state", "planet.state"}) {
    const Json& s = std::as_const(ctx).record(name);
    if (s.is_object() && s.get("sun").size() == 3) { sun = {s.get("sun")[0].number(), s.get("sun")[1].number(), s.get("sun")[2].number()}; break; }
  }
  if (len(sun) < .5) sun = {.4, .8, .45};
  sun = unit(sun);
  if (sun.y < .05) return void(std::fill(light_.begin(), light_.end(), 1.f));
  const double part = 1 / 1.333;
  const auto down = [&](V3 n) {  // metres aside for each metre down
    const double c = dot(sun, n), deepest = std::sqrt(std::max(0., 1 - part * part * (1 - c * c)));
    const V3 ray = sun * -part + n * (part * c - deepest);
    return Vec2{ray.x / -ray.y, ray.z / -ray.y};
  };
  const Vec2 flat = down({0, 1, 0});
  std::fill(light_.begin(), light_.end(), 0.f);
  const size_t w = size_t(n_);
  const auto high = [&](size_t k, size_t here) { return depth_[k] > 0 ? up_[k] + crest_[k] : up_[here] + crest_[here]; };
  for (int j = 0; j < n_; ++j)
    for (int i = 0; i < n_; ++i) {
      const size_t k = size_t(j) * w + size_t(i);
      double x = i, z = j;
      if (depth_[k] > 0 && i && j && i + 1 < n_ && j + 1 < n_) {
        const double sx = (high(k + 1, k) - high(k - 1, k)) / (2 * cell_), sz = (high(k + w, k) - high(k - w, k)) / (2 * cell_);
        if (sx != 0 || sz != 0) {
          const Vec2 to = down(unit({-sx, 1, -sz}));
          const double fall = std::max(0., double(depth_[k] + up_[k] + crest_[k])) / cell_;
          x += (to.x - flat.x) * fall, z += (to.z - flat.z) * fall;
        }
      }
      const int a = int(std::floor(x)), b = int(std::floor(z));
      for (int q = 0; q < 4; ++q) {
        const int c = a + (q & 1), d = b + (q >> 1);
        if (c < 0 || d < 0 || c >= n_ || d >= n_) continue;
        light_[size_t(d) * w + size_t(c)] += float(((q & 1) ? x - a : 1 - x + a) * ((q >> 1) ? z - b : 1 - z + b));
      }
    }
}

// Where a rising water column meets land, its upward impulse becomes spray.
void Ripples::shore_spray(Context& ctx, double dt) {
  const Channel *d = ctx.find("hydro.depth"), *h = ctx.find("terrain.height"), *wave = ctx.find("hydro.surface"),
                *current = ctx.find("hydro.current");
  if (!d || !h || !current) return;
  Channel& white = ctx.channel("hydro.foam", 2);
  const int n = ctx.n;
  const auto& depths = d->data;
  const auto height = [&](int i) { return h->data[i] + depths[i] + (wave ? wave->cell(i)[1] : 0.f); };
  std::vector<float> level(depths.size());
  for (int i = 0; i < n*n; ++i) level[i] = height(i);
  if (shore_level_.size() != depths.size()) {
    shore_level_ = std::move(level);
    return;
  }
  bool aerated = false;
  for (int z = 2; z < n - 2; ++z) for (int x = 2; x < n - 2; ++x) {
    const int i = x + n*z;
    const double depth = depths[i];
    if (depth < .055 || depth > 2.5) continue;
    const int nx = int(depths[i+1] < .09f) - int(depths[i-1] < .09f);
    const int nz = int(depths[i+n] < .09f) - int(depths[i-n] < .09f);
    if (nx == 0 && nz == 0) continue;
    // The crest still has momentum one cell out, before shallow water damps it.
    const int offshore = i - nx - n*nz;
    const double rise = (.28*(level[i]-shore_level_[i])+.72*(level[offshore]-shore_level_[offshore]))/dt;
    const double piled = level[offshore] - level[i];
    const float* flow = current->cell(i);
    const float* approach = current->cell(offshore);
    const double thrust = .4 * (flow[0]*nx + flow[1]*nz) + .6 * (approach[0]*nx + approach[1]*nz);
    const bool strikes = thrust > .018 && rise >= .020 && piled >= -.020;
    const bool splashes = strikes && thrust > .045 && rise >= .029;
    if (!strikes) continue;
    const double pulse = clamp(4*rise+3*piled+.25*thrust, 0, 2.5);
    if (shore_foam_gain_ > 0 && pulse > 0) {
      // Deposit at impact only. Hydro transport carries the froth away on
      // the return flow; don't stamp any foam into offshore cells here.
      float* liquid = white.cell(i);
      liquid[0] = std::max(liquid[0], float(clamp(.73 * pulse * shore_foam_gain_, 0, .95)));
      liquid[1] = std::max(liquid[1], float(clamp(.23 * pulse * shore_foam_gain_, 0, .4)));
      aerated = true;
    }
    if (!splashes) continue;
    for (double due = pulse*26*dt + random(); due >= 1 && drops_.size() < 1900; --due) {
      const double along = random() - .5, kick = .25 + .8*random(), climb = .8 + 1.05*random();
      drops_.push_back({x+.34*nx-.59*nz*along,level[i]+.075,z+.34*nz+.59*nx*along,
                        -nx*kick-nz*along,climb*std::sqrt(.35+pulse),-nz*kick+nx*along,.01+.028*random(),0});
    }
  }
  shore_level_.swap(level);
  if (aerated) ctx.touch("hydro.foam");
}

void Ripples::step(Context& ctx, double dt) {
  if (!on() || !(dt > 0)) return;
  dt = std::min(dt, .25);
  const auto poses = ctx.tables.find("physics.poses");
  const auto each = [&](auto what) {
    if (poses == ctx.tables.end() || poses->second.comps != 15) return;
    const auto& p = poses->second.data;
    for (size_t i = 0; i + 14 < p.size(); i += 15) what(&p[i]);
  };
  if (follow_) each([&](const float* b) { if (int(b[0]) == follow_) place(ctx, b[1], b[3]); });
  age_ += dt;
  if (age_ > .5) {
    age_ = 0, level(ctx);
    for (int j = 0; j < n_; ++j)
      for (int i = 0; i < n_; ++i) depth_[size_t(j) * n_ + i] = float(deep(ctx, (x0_ + i + .5) * cell_, (z0_ + j + .5) * cell_));
  }
  // Bodies that stand or move in it, and what they press aside in a sixtieth
  // of a second.
  struct Wade { double x, z, r, vx, vz, vy, share; };
  std::vector<Wade> wades;
  std::vector<int> in;
  const Json& all = std::as_const(ctx).record("physics.bodies");
  each([&](const float* b) {
    const int id = int(b[0]);
    const double x = b[1], z = b[3], speed = std::hypot(b[8], b[10]);
    const double cx = x / cell_ - x0_, cz = z / cell_ - z0_;
    if (cx < 0 || cz < 0 || cx >= n_ || cz >= n_) return;
    const bool was = std::find(in_.begin(), in_.end(), id) != in_.end();
    if (speed + std::fabs(b[9]) < .05) {
      if (was) in.push_back(id);
      return;
    }
    const double wet = deep(ctx, x, z);
    if (wet < .004) return;
    const Json* of = nullptr;
    for (const Json& j : all.items())
      if (j.integer("id", 0) == id) { of = &j; break; }
    if (!of || of->flag("pinned", false)) return;
    const Solid s = solid_of(*of);
    const double surface = ctx.height(x, z) + relief(x, z) + wet, foot = s.least().y;
    if (foot > surface + .02 || s.most().y < surface - .3) return;
    in.push_back(id);
    const bool walks = of->flag("upright", false);
    const double tall = s.most().y - foot, r = walks ? tall * .07 : std::min(1.5, std::sqrt(s.extent({1, 0, 0}) * s.extent({0, 0, 1})));
    const double root = std::sqrt(std::max(r, .03) / .23), into = clamp((surface - foot) / (walks ? .1 : r), 0, 1);
    if (!was && b[9] < -.6) strike(x, z, -b[9] / (2.6 * std::sqrt(r / .164)), std::max(walks ? 2 * r : r, .04) / .164 * clamp(wet / (.5 * r), .3, 1), true);
    wades.push_back({x, z, r, b[8], b[10], b[9], into});
    auto t = std::find_if(treads_.begin(), treads_.end(), [&](const Tread& q) { return q.id == id; });
    const double stride = tall * (.34 + .05 * std::min(speed, 5.));
    if (t == treads_.end()) treads_.push_back({id, x, z, stride, 1, 0}), t = treads_.end() - 1;
    // Fast enough, it sheds sheets from its bow and drops from its flanks.
    t->bow -= dt / root;
    if (speed / root > 1.28 && t->bow <= 0 && wet > .3 * r && into > .3) {
      t->bow = .105;
      if (sheets_.size() == 6) sheets_.erase(sheets_.begin());
      Sheet f{};
      f.x = x, f.z = z, f.radius = .237, f.speed = .26, f.size = r / .23, f.power = std::min(1.25, .14 * speed / root), f.phase = random() * 2 * M_PI, f.bow = true;
      f.nx = b[8] / speed, f.nz = b[10] / speed, f.vx = b[8] / root, f.vz = b[10] / root;
      cast(f);
      const size_t many = size_t(kAround) * kRows;
      f.edge.assign(many, 1), f.from.assign(many * 6, 0), f.at.assign(many * 7, 0), f.born.assign(many, 0);
      sheets_.push_back(std::move(f));
    }
    const double drive = std::min(2.65, std::max(0., speed / root - .38) + std::fabs(b[9]) / root * .39) * into;
    if (drive > .025)
      for (double due = (8 + 95 * drive) * dt * std::min(1., r / .15) + random(); due >= 1 && drops_.size() < 1900; --due) {
        const double way = std::atan2(b[10], b[8]) + (random() < .5 ? -1 : 1) * (.66 + .72 * random()), out = (.17 + drive * (.16 + random() * .32)) * root;
        drops_.push_back({x + std::cos(way) * (r + .012), surface + .003, z + std::sin(way) * (r + .012), b[8] * .62 + std::cos(way) * out, (.12 + random() * (.24 + .52 * drive)) * root,
                          b[10] * .62 + std::sin(way) * out, .0018 + .0048 * random(), 0});
      }
    const double gone = std::hypot(x - t->x, z - t->z);
    t->x = x, t->z = z, t->gone += std::min(gone, stride);
    if (!walks || t->gone < stride) return;
    // On foot: a step each time the body has gone on by a stride of its size.
    t->gone = std::fmod(t->gone, stride), t->side = -t->side;
    const double fx = b[8] / std::max(speed, 1e-6), fz = b[10] / std::max(speed, 1e-6);
    const double px = x + fx * stride * .4 - fz * t->side * tall * .06, pz = z + fz * stride * .4 + fx * t->side * tall * .06, here = deep(ctx, px, pz);
    if (here < .003) return;
    strike(px, pz, (.35 + .28 * speed) * clamp(here / .04, .2, 1), tall / .92, false);
  });
  in_.swap(in);
  if (shore_spray_) shore_spray(ctx, dt);
  std::erase_if(treads_, [&](const Tread& t) { bool here = false; each([&](const float* b) { here |= int(b[0]) == t.id; }); return !here; });
  // Crowns stand and tear within a fifth of a second.
  const int turns = std::max(1, int(std::ceil(dt * 60 - 1e-6)));
  const double h = dt / turns;
  for (int turn = 0; turn < turns; ++turn) {
    for (const Wade& w : wades) drag(w.x + w.vx * h * (turn + 1 - turns), w.z + w.vz * h * (turn + 1 - turns), w.r, w.vx, w.vz, w.vy, w.share * h * 60);
    work(ctx, h), fly(ctx, h);
    std::erase_if(sheets_, [&](Sheet& s) { return !hang(ctx, s, h); });
    run(h);
  }
  focus(ctx), publish(ctx);
}

void Ripples::publish(Context& ctx) const {
  Table &t = ctx.tables["hydro.ripples"], &l = ctx.tables["hydro.gleam"];
  t.comps = l.comps = 2, t.data.resize(up_.size() * 2), l.data.resize(up_.size() * 2);
  for (size_t k = 0; k < up_.size(); ++k) {
    // Steep crests are drawn lower than they were worked out.
    const float up = up_[k] / (1 + std::fabs(up_[k]) * 2.8f) + crest_[k];
    t.data[k * 2] = std::max(up, -.9f * depth_[k]), t.data[k * 2 + 1] = depth_[k];
    l.data[k * 2] = light_[k], l.data[k * 2 + 1] = foam_[k];
  }
  Table& d = ctx.tables["hydro.drops"];
  d.comps = 7, d.data.clear();
  for (const Drop& p : drops_)
    for (double v : {p.x, p.y, p.z, p.vx, p.vy, p.vz, p.r}) d.data.push_back(float(v));
  Table& f = ctx.tables["hydro.film"];
  f.comps = 7, f.data.clear();
  for (const Sheet& s : sheets_)
    for (size_t k = 0; k < s.at.size(); k += 7) {
      const float* v = &s.at[k];
      f.data.insert(f.data.end(), {float(s.x + v[0] * s.size), float(v[1] * s.size), float(s.z + v[2] * s.size), v[3], v[4], v[5], s.columns[k / 7 % kAround].live ? v[6] : -1.f});
    }
  Table& at = ctx.tables["hydro.window"];
  at.comps = 4, at.data = {float(x0_ * cell_), float(z0_ * cell_), float(cell_), float(n_)};
}

// Cut along the tears, where what is left of its strength is nought.
void Ripples::draw(Scene& scene) const {
  if (sheets_.empty() || !scene.wants("water.film")) return;
  Mesh m;
  m.name = "water.film", m.double_sided = m.thin = true, m.casts_shadow = false;
  m.material.roughness = .08f, m.material.specular = 1;
  for (const Sheet& s : sheets_) {
    std::map<std::pair<size_t, size_t>, uint32_t> seen;
    const auto vertex = [&](size_t a, size_t b) {  // on the edge from a to b, or a itself
      const auto [it, fresh] = seen.try_emplace({std::min(a, b), std::max(a, b)}, uint32_t(m.positions.size() / 3));
      if (!fresh) return it->second;
      const float *p = &s.at[a * 7], *q = &s.at[b * 7], t = a == b ? 0 : p[6] / (p[6] - q[6]);
      const V3 at{p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t, p[2] + (q[2] - p[2]) * t}, n = unit({p[3] + (q[3] - p[3]) * t, p[4] + (q[4] - p[4]) * t, p[5] + (q[5] - p[5]) * t});
      m.positions.insert(m.positions.end(), {float(s.x + at.x * s.size), float(at.y * s.size), float(s.z + at.z * s.size)});
      m.normals.insert(m.normals.end(), {float(n.x), float(n.y), float(n.z)});
      m.colors.insert(m.colors.end(), {.62f, .74f, .78f}), m.film.push_back(kOpenWater);
      return it->second;
    };
    const auto face = [&](size_t a, size_t b, size_t c) {
      const size_t in[3] = {a, b, c};
      uint32_t out[4];
      int many = 0;
      for (int i = 0; i < 3; ++i) {
        const size_t p = in[i], q = in[(i + 1) % 3];
        const bool here = s.at[p * 7 + 6] > 0, next = s.at[q * 7 + 6] > 0;
        if (here) out[many++] = vertex(p, p);
        if (here != next) out[many++] = vertex(p, q);
      }
      for (int i = 2; i < many; ++i) m.indices.insert(m.indices.end(), {out[0], out[i - 1], out[i]});
    };
    for (int j = 0; j + 1 < kRows; ++j)
      for (int i = 0; i < kAround; ++i) {
        const int next = (i + 1) % kAround;
        if (!s.columns[size_t(i)].live || !s.columns[size_t(next)].live) continue;
        const size_t a = size_t(j) * kAround + i, b = size_t(j) * kAround + next;
        face(a, b, a + kAround), face(a + kAround, b, b + kAround);
      }
  }
  if (!m.indices.empty()) scene.add(std::move(m));
}

void Ripples::clear(Context& ctx) {
  *this = Ripples();
  for (const char* t : {"hydro.ripples", "hydro.gleam", "hydro.film", "hydro.drops", "hydro.window"}) ctx.tables.erase(t);
  ctx.channels.erase(kStill);
}

Json Ripples::save() const {
  Json s = Json::object();
  if (!on()) return s;
  s["n"] = n_, s["cell"] = cell_, s["follow"] = follow_, s["x0"] = x0_, s["z0"] = z0_, s["dice"] = double(dice_), s["age"] = age_;
  s["up"] = Json::list(up_), s["speed"] = Json::list(speed_), s["depth"] = Json::list(depth_), s["foam"] = Json::list(foam_), s["crest"] = Json::list(crest_), s["light"] = Json::list(light_);
  std::vector<double> drops, treads;
  for (const Drop& d : drops_) drops.insert(drops.end(), {d.x, d.y, d.z, d.vx, d.vy, d.vz, d.r, d.age});
  for (const Tread& t : treads_) treads.insert(treads.end(), {double(t.id), t.x, t.z, t.gone, double(t.side), t.bow});
  if (shore_spray_) s["shore_spray"] = true, s["shore_foam_gain"] = shore_foam_gain_, s["shore_level"] = Json::list(shore_level_);
  s["drops"] = Json::list(drops), s["treads"] = Json::list(treads), s["in"] = Json::list(in_);
  Json hits = Json::array(), sheets = Json::array();
  for (const Hit& h : hits_) {
    std::vector<double> v{h.x, h.z, h.power, h.phase, h.radius, h.speed, h.period, h.size, h.age, double(h.entry), double(h.back)};
    for (const Burst& b : h.bursts) v.insert(v.end(), {b.at, b.angle, b.lift, b.spread, double(b.count), double(b.middle)});
    hits.push(Json::list(v));
  }
  for (const Sheet& f : sheets_) {
    Json one = Json::object();
    one["is"] = Json::list(std::vector<double>{f.x, f.z, f.power, f.phase, f.radius, f.speed, f.size, f.age, double(f.entry), double(f.bow), f.nx, f.nz, f.vx, f.vz});
    one["edge"] = Json::list(f.edge), one["from"] = Json::list(f.from), one["at"] = Json::list(f.at), one["last"] = Json::list(f.last);
    one["born"] = Json::list(std::vector<int>(f.born.begin(), f.born.end()));
    sheets.push(one);
  }
  s["hits"] = hits, s["sheets"] = sheets;
  return s;
}

void Ripples::load(Context& ctx, const Json& s) {
  *this = Ripples();
  const int n = s.integer("n", 0);
  if (n <= 0) return;
  const size_t all = size_t(n) * size_t(n);
  if (n > 2200 || s.get("up").size() != all || s.get("speed").size() != all || s.get("depth").size() != all) throw Error("saved ripples are broken");
  n_ = n, cell_ = s.num("cell", .08), follow_ = s.integer("follow", 0), x0_ = s.integer("x0", 0), z0_ = s.integer("z0", 0), dice_ = uint32_t(s.num("dice", 1)), age_ = s.num("age", 1e9);
  const auto read = [&](const Json& from, std::vector<float>& to, size_t size, float other) {
    to.clear();
    for (const Json& v : from.items()) to.push_back(float(v.number()));
    if (to.empty()) to.assign(size, other);
    if (to.size() != size) throw Error("saved ripples are broken");
  };
  read(s.get("up"), up_, all, 0), read(s.get("speed"), speed_, all, 0), read(s.get("depth"), depth_, all, 0);
  read(s.get("foam"), foam_, all, 0), read(s.get("crest"), crest_, all, 0), read(s.get("light"), light_, all, 1);
  shore_spray_ = s.flag("shore_spray", false);
  shore_foam_gain_ = clamp(s.num("shore_foam_gain", 1), 0, 4);
  for (const Json& v : s.get("shore_level").items()) shore_level_.push_back(float(v.number()));
  const auto &d = s.get("drops").items(), &t = s.get("treads").items();
  for (size_t i = 0; i + 7 < d.size(); i += 8) drops_.push_back({d[i].number(), d[i + 1].number(), d[i + 2].number(), d[i + 3].number(), d[i + 4].number(), d[i + 5].number(), d[i + 6].number(), d[i + 7].number()});
  for (size_t i = 0; i + 5 < t.size(); i += 6) treads_.push_back({int(t[i].number()), t[i + 1].number(), t[i + 2].number(), t[i + 3].number(), int(t[i + 4].number()), t[i + 5].number()});
  for (const Json& v : s.get("in").items()) in_.push_back(int(v.number()));
  for (const Json& v : s.get("hits").items()) {
    if (v.size() < 11 || (v.size() - 11) % 6 || !(v[7].number() > 0) || !(v[6].number() > 0)) throw Error("saved ripples are broken");
    Hit h{v[0].number(), v[1].number(), v[2].number(), v[3].number(), v[4].number(), v[5].number(), v[6].number(), v[7].number(), v[8].number(), v[9].number() != 0, v[10].number() != 0, {}};
    for (size_t i = 11; i < v.size(); i += 6) h.bursts.push_back({v[i].number(), v[i + 1].number(), v[i + 2].number(), v[i + 3].number(), int(v[i + 4].number()), v[i + 5].number() != 0});
    hits_.push_back(std::move(h));
  }
  const size_t many = size_t(kAround) * kRows;
  for (const Json& one : s.get("sheets").items()) {
    const Json& v = one.get("is");
    if (v.size() != 14 || !(v[6].number() > 0)) throw Error("saved ripples are broken");
    Sheet f{};
    f.x = v[0].number(), f.z = v[1].number(), f.power = v[2].number(), f.phase = v[3].number(), f.radius = v[4].number(), f.speed = v[5].number(), f.size = v[6].number(), f.age = v[7].number();
    f.entry = v[8].number() != 0, f.bow = v[9].number() != 0, f.nx = v[10].number(), f.nz = v[11].number(), f.vx = v[12].number(), f.vz = v[13].number();
    cast(f);
    read(one.get("edge"), f.edge, many, 1), read(one.get("from"), f.from, many * 6, 0), read(one.get("at"), f.at, many * 7, 0);
    if (one.get("last").size()) read(one.get("last"), f.last, kAround, 0);
    std::vector<float> born;
    read(one.get("born"), born, many, 0);
    f.born.assign(born.begin(), born.end());
    sheets_.push_back(std::move(f));
  }
  publish(ctx);
}

}  // namespace tessera::hydro
