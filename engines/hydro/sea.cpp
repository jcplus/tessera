#include "sea.hpp"

#include "deep.hpp"
#include "surf.hpp"

#include <algorithm>
#include <cmath>
#include <complex>

namespace tessera::hydro {
namespace {

constexpr double kG = 9.81;
constexpr double kSlowest = 370, kSlowestSpeed = .23;  // the slowest ripple, rad/m and m/s

double phase_speed(double k) { return std::sqrt(kG / k * (1 + std::pow(k / kSlowest, 2))); }

// Energy of the short waves in shallow water against deep water.
double depth_factor(double k, double depth) {
  double w = std::sqrt(k * depth * std::tanh(std::min(k * depth, 20.0)));
  return w >= 2 ? 1 : w <= 1 ? .5 * w * w : 1 - .5 * (2 - w) * (2 - w);
}

double hashed(uint64_t v) {
  v = (v ^ (v >> 30)) * 0xbf58476d1ce4e5b9ull;
  v = (v ^ (v >> 27)) * 0x94d049bb133111ebull;
  return double((v ^ (v >> 31)) >> 11) / 9007199254740992.0;
}

using Complex = std::complex<double>;

// n x n values, n a power of two, their two parts apart so that whole rows go
// at once.
struct Plane {
  int n;
  std::vector<float> re, im;
  explicit Plane(int n) : n(n), re(size_t(n) * n), im(size_t(n) * n) {}

  // Inverse transform, without scaling. Only columns up to `reach` to either
  // side of the first hold anything to begin with.
  void transform(int reach) {
    down(0, std::min(reach + 1, n)), down(std::max(n - reach, reach + 1), n);
    turn_over(), down(0, n), turn_over();
  }

 private:
  void down(int from, int to) {
    if (from >= to) return;
    float *r = re.data(), *m = im.data();
    for (int i = 0, j = 0; i < n; ++i) {
      if (i < j)
        for (auto* v : {r, m}) std::swap_ranges(v + size_t(i) * n + from, v + size_t(i) * n + to, v + size_t(j) * n + from);
      for (int bit = n >> 1; (j ^= bit) < bit && bit; bit >>= 1) {}
    }
    for (int len = 2; len <= n; len <<= 1)
      for (int j = 0; j < len / 2; ++j) {
        const float c = float(std::cos(2 * M_PI * j / len)), s = float(std::sin(2 * M_PI * j / len));
        for (int i = j; i < n; i += len) {
          float *ar = r + size_t(i) * n, *am = m + size_t(i) * n, *br = ar + size_t(len / 2) * n, *bm = am + size_t(len / 2) * n;
          ALL_AT_ONCE for (int x = from; x < to; ++x) {
            const float pr = br[x] * c - bm[x] * s, pm = br[x] * s + bm[x] * c, qr = ar[x], qm = am[x];
            ar[x] = qr + pr, am[x] = qm + pm, br[x] = qr - pr, bm[x] = qm - pm;
          }
        }
      }
  }
  void turn_over() {
    constexpr int kBlock = 16;
    for (auto* v : {re.data(), im.data()})
      for (int z = 0; z < n; z += kBlock)
        for (int x = z; x < n; x += kBlock)
          for (int j = z; j < std::min(n, z + kBlock); ++j)
            for (int i = std::max(x, j + 1); i < std::min(n, x + kBlock); ++i) std::swap(v[size_t(j) * n + i], v[size_t(i) * n + j]);
  }
};

// The value a standard normal variable exceeds with probability p.
double exceeded(double p) {
  double q = std::sqrt(-2 * std::log(clamp(p, 1e-12, .5)));
  return q - (2.515517 + .802853 * q + .010328 * q * q) / (1 + 1.432788 * q + .189269 * q * q + .001308 * q * q * q);
}

}  // namespace

// A breeze is local and young; strong wind has crossed much water.
double typical_fetch(double speed) { return clamp(2500 * std::pow(speed / 4.5, 3.3), 300, 200000); }
double measured_slope(double speed) { return .003 + .00512 * speed; }
double whitecap_cover(double speed) { return 3.84e-6 * std::pow(speed, 3.41) * ramp(5, 8, speed); }

double WindReach::at(double x, double z) const {
  const double u = clamp(x / step, 0, n - 1.001), v = clamp(z / step, 0, n - 1.001);
  const int i = int(u), j = int(v);
  const double p = u - i, q = v - j;
  // Dry samples say nothing about the water beside them.
  double sum = 0, weight = 0;
  for (int c = 0; c < 4; ++c) {
    const double m = metres[size_t(j + (c >> 1)) * n + i + (c & 1)], w = ((c & 1) ? p : 1 - p) * ((c >> 1) ? q : 1 - q);
    if (m > 0) sum += w * m, weight += w;
  }
  return weight > 0 ? sum / weight : step;
}

WindReach wind_reach(int n, const std::vector<float>& depth, const std::vector<float>* sea, double toward, const double beyond[2]) {
  WindReach out;
  out.step = std::max(2, (n + 191) / 192), out.n = (n - 1) / out.step + 1;
  const int m = out.n;
  const size_t cells = size_t(m) * m;
  std::vector<uint8_t> kind(cells);  // 0 dry, 1 inland, 2 sea
  for (int z = 0; z < m; ++z)
    for (int x = 0; x < m; ++x) {
      const size_t k = size_t(z * out.step) * n + x * out.step;
      kind[size_t(z) * m + x] = depth[k] > .3f ? (sea && (*sea)[k] > 0 ? 2 : 1) : 0;
    }
  out.metres.assign(cells, 0);
  std::vector<float> run(cells);
  double whole = 0;
  for (int ray = -3; ray <= 3; ++ray) {
    const double off = ray * M_PI * 14 / 180, dx = std::cos(toward + off), dz = std::sin(toward + off), weight = std::cos(off) * std::cos(off);
    whole += weight;
    const bool wide = std::fabs(dx) >= std::fabs(dz);
    const double main = wide ? dx : dz, tilt = (wide ? dz : dx) / std::fabs(main), stride = out.step / std::fabs(main);
    const int way = main > 0 ? 1 : -1, first = way > 0 ? 0 : m - 1;
    const auto cell = [&](int a, int b) { return wide ? size_t(b) * m + a : size_t(a) * m + b; };
    for (int i = 0, a = first; i < m; ++i, a += way)
      for (int b = 0; b < m; ++b) {
        const size_t k = cell(a, b);
        run[k] = 0;
        if (!kind[k]) continue;
        const double from = b - tilt;
        double came = beyond[kind[k] - 1];
        if (i && from >= 0 && from <= m - 1) {
          const int lo = std::min(int(from), m - 2);
          came = run[cell(a - way, lo)] * (1 - (from - lo)) + run[cell(a - way, lo + 1)] * (from - lo);
        }
        run[k] = float(came + stride);
        out.metres[k] += float(weight * run[k]);
      }
  }
  for (size_t k = 0; k < cells; ++k)
    if (kind[k]) out.metres[k] /= float(whole), out.most[kind[k] - 1] = std::max(out.most[kind[k] - 1], double(out.metres[k]));
  return out;
}

WindSpectrum::WindSpectrum(double speed, double fetch, double depth) : depth_(depth), speed_(std::max(speed, .5)) {
  const double k0 = kG / (speed_ * speed_), reach = std::max(k0 * fetch, 1.0);
  young_ = clamp(.84 * std::pow(std::tanh(std::pow(reach / 2.2e4, .4)), -.75), .84, 5);
  peak_ = k0 * young_ * young_;
  peak_speed_ = std::sqrt(kG / peak_);
  gamma_ = young_ < 1 ? 1.7 : 1.7 + 6 * std::log10(young_);
  sigma_ = .08 * (1 + 4 / std::pow(young_, 3));
  long_ = .006 * std::sqrt(young_);
  friction_ = speed_ * std::sqrt(1e-3 * (.8 + .065 * speed_));
  fit_slope();
}

// Sets the level of the ripples, or fades the tail earlier in light wind, so
// that the total slope is the measured one.
void WindSpectrum::fit_slope() {
  const double target = measured_slope(speed_);
  auto slope = [&](double fade, double level) {
    fade_ = fade, short_ = level;
    return integrate(peak_ * .4, 5000, 12).slope;
  };
  const double base = slope(1, 0), each = slope(1, 1) - base, least = .0012 * std::min(1.0, speed_ / 2);
  if ((target - base) / each >= least) {
    short_ = (target - base) / each;
    return;
  }
  double lo = 1, hi = 12;
  for (int i = 0; i < 18; ++i) {
    double mid = .5 * (lo + hi);
    (slope(mid, least) > target ? lo : hi) = mid;
  }
  fade_ = hi, short_ = least;
}

double WindSpectrum::curvature(double k) const {
  const double ratio = k / peak_, root = std::sqrt(ratio), off = std::exp(-1.25 / (ratio * ratio));
  if (off < 1e-12) return 0;
  const double c = phase_speed(k);
  const double peaked = std::pow(gamma_, std::exp(-std::pow(root - 1, 2) / (2 * sigma_ * sigma_)));
  const double longer = .5 * long_ * (peak_speed_ / c) * std::exp(-fade_ * young_ / std::sqrt(10.0) * std::max(root - 1, 0.0));
  const double shorter = .5 * short_ * (kSlowestSpeed / c) * std::exp(-.25 * std::pow(k / kSlowest - 1, 2));
  return off * peaked * (longer + shorter) * depth_factor(k, depth_);
}

double WindSpectrum::spreading(double k) const {
  const double c = phase_speed(k);
  const double a = .5 * std::tanh(.173 + 4 * std::pow(c / peak_speed_, 2.5) + .13 * friction_ / kSlowestSpeed * std::pow(kSlowestSpeed / c, 2.5));
  return (1 + 3 * a + std::sqrt(std::pow(1 + 3 * a, 2) + 8 * a * (1 - a))) / (2 * (1 - a));
}

WindSpectrum::Band WindSpectrum::integrate(double k0, double k1, int density) const {
  Band out;
  if (k1 <= k0) return out;
  const int n = std::max(32, int(std::ceil(std::log(k1 / k0) * density)));
  const double step = std::log(k1 / k0) / n;
  for (int i = 0; i < n; ++i) {
    const double k = k0 * std::exp((i + .5) * step), b = curvature(k) * step, wide = 1 / std::tanh(std::min(k * depth_, 20.0));
    out.elevation += b / (k * k), out.slope += b, out.compression += b * wide * wide, out.peaking += b * wide / k;
  }
  return out;
}

WindSea::WindSea(double speed, double toward, double fetch, double depth, uint32_t seed) : depth_(depth) {
  const WindSpectrum spectrum(speed, fetch, depth);
  const int n = kTile;
  // The long tile hands over where both have enough samples to a wave and
  // enough waves to a tile; waves under 3 m are finer than the surface mesh.
  const double sizes[2] = {383, 97}, turns[2] = {.37, -.61}, split = 2 * M_PI / 10.6, ends[3] = {1.5 * 2 * M_PI / sizes[0], split, 2 * M_PI / 3};
  WindSpectrum::Band all;
  for (int t = 0; t < 2; ++t) {
    Tile tile{sizes[t], std::cos(turns[t]), std::sin(turns[t]), ends[t], ends[t + 1], 0, {}, {}};
    auto band = spectrum.integrate(tile.from, tile.to);
    all.elevation += band.elevation, all.compression += band.compression, all.peaking += band.peaking;
    const double cell = 2 * M_PI / tile.size;
    auto first = [&](int x, int z) {
      const int i = x < n / 2 ? x : x - n, j = z < n / 2 ? z : z - n;
      const double kx = cell * (i * tile.c - j * tile.s), kz = cell * (i * tile.s + j * tile.c), k = std::hypot(kx, kz);
      if (k < tile.from || k >= tile.to || i == -n / 2 || j == -n / 2) return Complex(0);
      const double s = spectrum.spreading(k), half = std::max(.5 + .5 * (kx * std::cos(toward) + kz * std::sin(toward)) / k, 1e-6);
      const double norm = .28209479 * std::sqrt(s + .25 + 1 / (32 * s + 8));
      const double density = spectrum.curvature(k) / std::pow(k, 4) * std::exp(s * std::log(half)) * norm;
      const uint64_t id = (uint64_t(seed) << 32) + uint64_t(t) * 1000003u + uint64_t(z * n + x) * 2 + 1;
      // Mostly fixed sizes, so that a tile with few waves still has the right height.
      const double size = .6 - .4 * std::log(std::max(hashed(id * 0x9e3779b97f4a7c15ull), 1e-4));
      return std::polar(std::sqrt(.5 * density * cell * cell * size), 2 * M_PI * hashed((id + 1) * 0x9e3779b97f4a7c15ull));
    };
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        const Complex a = first(x, z), b = std::conj(first((n - x) % n, (n - z) % n));
        if (a == Complex(0) && b == Complex(0)) continue;
        const int i = x < n / 2 ? x : x - n, j = z < n / 2 ? z : z - n;
        const double kx = cell * (i * tile.c - j * tile.s), kz = cell * (i * tile.s + j * tile.c), k = std::hypot(kx, kz), flat = std::tanh(std::min(k * depth_, 20.0));
        tile.reach = std::max(tile.reach, std::abs(i));
        tile.waves.push_back({size_t(z) * n + size_t(x), std::sqrt(kG * k * flat), a, b, kx / (k * flat), kz / (k * flat), k / flat});
      }
    tiles_.push_back(std::move(tile));
  }
  height_ = 4 * std::sqrt(all.elevation);
  // A crest breaks where it is both high and squeezed. Both vary normally, so
  // the threshold follows from the share of the surface that is white.
  const double cover = whitecap_cover(speed);
  if (cover > 1e-6 && all.elevation > 0) {
    const double h = std::sqrt(all.elevation), s = std::sqrt(all.compression), both = std::sqrt(2 + 2 * all.peaking / (h * s));
    crest_h_ = 1 / (h * both), crest_s_ = 1 / (s * both), limit_ = exceeded(cover);
  }
  advance(0);
}

void WindSea::advance(double seconds) {
  share_out(int(tiles_.size()), 1, [&](int first, int last) {
    for (int at = first; at < last; ++at) turn(tiles_[size_t(at)], seconds);
  });
}

void WindSea::turn(Tile& t, double seconds) {
  const int n = kTile;
  Plane shift(n), rise(n);
  for (const Wave& w : t.waves) {
    const Complex turn = std::polar(1.0, -std::fmod(w.pace * seconds, 2 * M_PI));
    const Complex h = w.there * turn + w.back * std::conj(turn);
    // i h along x and, a quarter turn on, along z; the height, and how much the surface spreads.
    const double re = -h.imag(), im = h.real();
    shift.re[w.at] = float(w.x * re - w.z * im), shift.im[w.at] = float(w.x * im + w.z * re);
    rise.re[w.at] = float(h.real() + w.spread * h.imag()), rise.im[w.at] = float(h.imag() - w.spread * h.real());
  }
  shift.transform(t.reach), rise.transform(t.reach);
  t.field.resize(size_t(n) * n);
  for (size_t i = 0; i < t.field.size(); ++i) t.field[i] = {rise.re[i], shift.re[i], shift.im[i], rise.im[i]};
}

WindSea::At WindSea::at(double x, double z) const {
  float sums[4] = {};  // as in At
  const int n = kTile;
  for (const auto& t : tiles_) {
    double u = (t.c * x + t.s * z) / t.size * n, v = (t.c * z - t.s * x) / t.size * n;
    const double fu = std::floor(u), fv = std::floor(v);
    const float a = float(u - fu), b = float(v - fv);
    const int i = int(int64_t(fu) & (n - 1)), j = int(int64_t(fv) & (n - 1)), e = (i + 1) & (n - 1), s = (j + 1) & (n - 1);
    const float w[4] = {(1 - a) * (1 - b), a * (1 - b), (1 - a) * b, a * b};
    const auto &f0 = t.field[size_t(j) * n + i], &f1 = t.field[size_t(j) * n + e], &f2 = t.field[size_t(s) * n + i], &f3 = t.field[size_t(s) * n + e];
    for (int q = 0; q < 4; ++q) sums[q] += w[0] * f0[q] + w[1] * f1[q] + w[2] * f2[q] + w[3] * f3[q];
  }
  At sum{sums[0], sums[1], sums[2], 0};
  sum.white = float(ramp(limit_, limit_ + .5, crest_h_ * sum.y - crest_s_ * sums[3]));
  return sum;
}

// ------------------------------------------------------------------- swell

namespace {

constexpr int kYoung = 11;        // parts of the younger swell
constexpr double kYoungPeak = 1.15, kPeaked = 7;

double jonswap(double f) {
  const double s = f <= 1 ? .07 : .09;
  return std::pow(f, -5) * std::exp(-1.25 * std::pow(f, -4)) * std::pow(kPeaked, std::exp(-(f - 1) * (f - 1) / (2 * s * s)));
}

// Where the running integral of f over [lo, hi] reaches a share of the whole.
template <class F>
double quantile(F f, double lo, double hi, double share) {
  const int n = 720;
  std::vector<double> sum(n + 1, 0);
  const double step = (hi - lo) / n;
  for (int i = 1; i <= n; ++i) sum[i] = sum[i - 1] + .5 * (f(lo + (i - 1) * step) + f(lo + i * step));
  const double target = share * sum[n];
  int i = 1;
  while (i < n && sum[i] < target) ++i;
  return lo + step * (i - 1 + (target - sum[i - 1]) / std::max(sum[i] - sum[i - 1], 1e-300));
}

// Weights of the harmonics of a wave in shallow water, crest minus trough
// kept; the ratio of height to depth and length decides how peaked it is.
// The shape stays below the one that would break at once.
void shape(double height, double k, double depth, double out[6]) {
  const double length = 2 * M_PI / k, ursell = height * length * length / (depth * depth * depth), t = ramp(10, 40, ursell);
  const double q = std::min(ursell / 210 * (1 - t) + std::exp(-2 * M_PI * M_PI / std::sqrt(3 * std::max(ursell, 1e-6))) * t, .15);
  double odd = 0, power = 1;  // q to the n - 1
  for (int n = 1; n <= 6; ++n, power *= q) {
    out[n - 1] = n * power * (1 - q * q) / (1 - power * power * q * q);
    if (n % 2) odd += out[n - 1];
  }
  for (int n = 0; n < 6; ++n) out[n] /= odd;
}

}  // namespace

// The younger swell as its parts share it: how fast each turns against the
// peak, and how far aside it runs. That hangs on how widely it spreads only.
struct Fan {
  double spreading = -1, pace[kYoung], aside[kYoung];
  void open(double wide_as) {
    if (wide_as == spreading) return;
    spreading = wide_as;
    const int stride = int(std::lround(kYoung * .61803398875));
    for (int j = 0; j < kYoung; ++j) {
      const double f = pace[j] = quantile(jonswap, .85, 1.25, (j + .5) / kYoung);
      const double wide = spreading * (f <= 1 ? std::pow(f, 5) : std::pow(f, -2.5));
      aside[j] = quantile([&](double a) { return std::pow(std::cos(a / 2), 2 * wide); }, -M_PI, M_PI, ((j * stride) % kYoung + .5) / kYoung);
    }
  }
};

Swell::Swell(const Setting& s, double depth, double gravity) : depth_(std::max(depth, .5)) {
  if (s.height <= 0) return;
  // Both turn away from the given direction so that it stays their mean.
  const double main = s.toward - (1 - s.regular) * s.crossing, young = s.toward + s.regular * s.crossing;
  ux_ = std::cos(main), uz_ = std::sin(main);
  static thread_local Fan fan;
  fan.open(s.spreading);
  for (int i = 0; i <= kYoung; ++i) {
    double f = 1, way = main, share = s.regular;
    if (i) {
      f = fan.pace[i - 1] * kYoungPeak, way = young + fan.aside[i - 1];
      share = (1 - s.regular) / kYoung;
    }
    const double w = 2 * M_PI * f / s.period, k = wave_number(w, depth_, gravity), pace = w / k / std::sqrt(gravity * depth_);
    if (!i) k_ = k, pace_ = pace;
    if (share <= 0) continue;
    parts_.push_back({k * std::cos(way), k * std::sin(way), w, 2 * M_PI * std::fmod(i * .5698402909 + .17, 1), s.height / 4 * std::sqrt(2 * share), std::cos(way), std::sin(way), pace / pace_});
  }
}

void Swell::Front::add(const Swell& s, double x, double z, double nx, double nz) {
  if (!parts_) {
    parts_ = s.parts_.size(), k_ = s.k_, depth_ = s.depth_;
    for (const auto& p : s.parts_) pace_.push_back(p.w), size_.push_back(p.a);
  }
  for (const auto& p : s.parts_) {
    const double phase = p.kx * x + p.kz * z + p.phase;
    // A border that lets waves out again takes in half of a level it is held
    // at, so a wave that comes straight in needs twice its own.
    places_.push_back({std::cos(phase), std::sin(phase), 1 + (p.dx * nx + p.dz * nz) * p.in});
  }
  level_.push_back(0);
}

const std::vector<double>& Swell::Front::drive(double seconds) {
  std::vector<double> turn(parts_ * 2);
  for (size_t i = 0; i < parts_; ++i) {
    const double a = std::fmod(pace_[i] * seconds, 2 * M_PI);
    turn[i * 2] = size_[i] * std::cos(a), turn[i * 2 + 1] = size_[i] * std::sin(a);
  }
  const Place* p = places_.data();
  for (double& level : level_) {
    double c = 0, s = 0, whole_c = 0, whole_s = 0;
    for (size_t i = 0; i < parts_; ++i, ++p) {
      const double a = p->c * turn[i * 2] + p->s * turn[i * 2 + 1], b = p->s * turn[i * 2] - p->c * turn[i * 2 + 1];
      c += p->in * a, s += p->in * b, whole_c += a, whole_s += b;
    }
    const double size = std::hypot(c, s);
    level = 0;
    if (size < 1e-9) continue;
    double w[6];
    shape(2 * std::hypot(whole_c, whole_s), k_, depth_, w);
    // The cosines of 1 to 6 times the phase, each from the two before it.
    const double first = c / size;
    double before = 1, now = first;
    for (int n = 0; n < 6; ++n) {
      level += size * w[n] * now;
      const double next = 2 * first * now - before;
      before = now, now = next;
    }
  }
  return level_;
}

double Swell::along(double nx, double nz) const {
  const double in = ux_ * nx + uz_ * nz;
  return 1 - ramp(.05, .5, std::fabs(in));
}

}  // namespace tessera::hydro
