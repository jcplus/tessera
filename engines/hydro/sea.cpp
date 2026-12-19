#include "sea.hpp"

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

// Inverse transform of n x n values, n a power of two, without scaling.
void transform(std::vector<Complex>& v, int n) {
  std::vector<Complex> turn(n / 2), line(n);
  for (int i = 0; i < n / 2; ++i) turn[i] = std::polar(1.0, 2 * M_PI * i / n);
  auto pass = [&](size_t start, size_t step) {
    for (int i = 0, j = 0; i < n; ++i) {
      line[j] = v[start + size_t(i) * step];
      for (int bit = n >> 1; (j ^= bit) < bit && bit; bit >>= 1) {}
    }
    for (int len = 2; len <= n; len <<= 1)
      for (int i = 0; i < n; i += len)
        for (int j = 0; j < len / 2; ++j) {
          Complex a = line[i + j], b = line[i + j + len / 2] * turn[size_t(j) * (n / len)];
          line[i + j] = a + b, line[i + j + len / 2] = a - b;
        }
    for (int i = 0; i < n; ++i) v[start + size_t(i) * step] = line[i];
  };
  for (int z = 0; z < n; ++z) pass(size_t(z) * n, 1);
  for (int x = 0; x < n; ++x) pass(x, n);
}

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
    Tile tile{sizes[t], std::cos(turns[t]), std::sin(turns[t]), ends[t], ends[t + 1], {}, {}};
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
    tile.amplitude.resize(size_t(n) * n * 4);
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        Complex a = first(x, z), b = std::conj(first((n - x) % n, (n - z) % n));
        float* o = &tile.amplitude[size_t(z * n + x) * 4];
        o[0] = float(a.real()), o[1] = float(a.imag()), o[2] = float(b.real()), o[3] = float(b.imag());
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
  const int n = kTile;
  std::vector<Complex> shift(size_t(n) * n), rise(size_t(n) * n);
  for (auto& t : tiles_) {
    const double cell = 2 * M_PI / t.size;
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        const size_t at = size_t(z) * n + x;
        const float* a = &t.amplitude[at * 4];
        shift[at] = rise[at] = 0;
        if (!a[0] && !a[1] && !a[2] && !a[3]) continue;
        const int i = x < n / 2 ? x : x - n, j = z < n / 2 ? z : z - n;
        const double kx = cell * (i * t.c - j * t.s), kz = cell * (i * t.s + j * t.c), k = std::hypot(kx, kz);
        const double flat = std::tanh(std::min(k * depth_, 20.0));
        const Complex turn = std::polar(1.0, -std::fmod(std::sqrt(kG * k * flat) * seconds, 2 * M_PI));
        const Complex h = Complex(a[0], a[1]) * turn + Complex(a[2], a[3]) * std::conj(turn), ih = h * Complex(0, 1);
        shift[at] = (kx * ih + Complex(0, 1) * (kz * ih)) / (k * flat);
        rise[at] = h + Complex(0, 1) * (-k / flat * h);  // height, and how much the surface spreads
      }
    transform(shift, n), transform(rise, n);
    t.field.resize(shift.size());
    for (size_t i = 0; i < shift.size(); ++i) t.field[i] = {float(rise[i].real()), float(shift[i].real()), float(shift[i].imag()), float(rise[i].imag())};
  }
}

WindSea::At WindSea::at(double x, double z) const {
  At sum;
  const int n = kTile;
  for (const auto& t : tiles_) {
    double u = (t.c * x + t.s * z) / t.size * n, v = (t.c * z - t.s * x) / t.size * n;
    const double fu = std::floor(u), fv = std::floor(v);
    const float a = float(u - fu), b = float(v - fv);
    const int i = int(int64_t(fu) & (n - 1)), j = int(int64_t(fv) & (n - 1)), e = (i + 1) & (n - 1), s = (j + 1) & (n - 1);
    const At* f[4] = {&t.field[size_t(j) * n + i], &t.field[size_t(j) * n + e], &t.field[size_t(s) * n + i], &t.field[size_t(s) * n + e]};
    const float w[4] = {(1 - a) * (1 - b), a * (1 - b), (1 - a) * b, a * b};
    for (int q = 0; q < 4; ++q) sum.y += w[q] * f[q]->y, sum.x += w[q] * f[q]->x, sum.z += w[q] * f[q]->z, sum.white += w[q] * f[q]->white;
  }
  sum.white = float(ramp(limit_, limit_ + .5, crest_h_ * sum.y - crest_s_ * sum.white));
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
// What keeps such a wave steady is dispersion, which the flow does not have,
// so the shape stays below the one that would break at once.
void shape(double height, double k, double depth, double out[6]) {
  const double length = 2 * M_PI / k, ursell = height * length * length / (depth * depth * depth), t = ramp(10, 40, ursell);
  const double q = std::min(ursell / 210 * (1 - t) + std::exp(-2 * M_PI * M_PI / std::sqrt(3 * std::max(ursell, 1e-6))) * t, .15);
  double odd = 0;
  for (int n = 1; n <= 6; ++n) {
    out[n - 1] = n * std::pow(q, n - 1) * (1 - q * q) / (1 - std::pow(q, 2 * n));
    if (n % 2) odd += out[n - 1];
  }
  for (int n = 0; n < 6; ++n) out[n] /= odd;
}

}  // namespace

Swell::Swell(const Setting& s, double depth, double gravity) : depth_(std::max(depth, .5)) {
  if (s.height <= 0) return;
  // Both turn away from the given direction so that it stays their mean.
  const double main = s.toward - (1 - s.regular) * s.crossing, young = s.toward + s.regular * s.crossing;
  ux_ = std::cos(main), uz_ = std::sin(main);
  const int stride = int(std::lround(kYoung * .61803398875));
  for (int i = 0; i <= kYoung; ++i) {
    double f = 1, way = main, share = s.regular;
    if (i) {
      const int j = i - 1;
      f = quantile(jonswap, .85, 1.25, (j + .5) / kYoung);
      const double wide = s.spreading * (f <= 1 ? std::pow(f, 5) : std::pow(f, -2.5));
      way = young + quantile([&](double a) { return std::pow(std::cos(a / 2), 2 * wide); }, -M_PI, M_PI, ((j * stride) % kYoung + .5) / kYoung);
      f *= kYoungPeak, share = (1 - s.regular) / kYoung;
    }
    // The flow carries every wave at the speed of a long one.
    const double w = 2 * M_PI * f / s.period, k = w / std::sqrt(gravity * depth_);
    if (!i) k_ = k;
    if (share <= 0) continue;
    parts_.push_back({k * std::cos(way), k * std::sin(way), w, 2 * M_PI * std::fmod(i * .5698402909 + .17, 1), s.height / 4 * std::sqrt(2 * share), std::cos(way), std::sin(way)});
  }
}

double Swell::sum(double x, double z, double nx, double nz, bool into, double seconds) const {
  double c = 0, s = 0, whole_c = 0, whole_s = 0;
  for (const auto& p : parts_) {
    const double phase = p.kx * x + p.kz * z - std::fmod(p.w * seconds, 2 * M_PI) + p.phase, a = p.a * std::cos(phase), b = p.a * std::sin(phase);
    // A border that lets waves out again takes in half of a level it is held
    // at, so a wave that comes straight in needs twice its own.
    const double in = into ? 1 + p.dx * nx + p.dz * nz : 1;
    c += in * a, s += in * b, whole_c += a, whole_s += b;
  }
  const double size = std::hypot(c, s);
  if (size < 1e-9) return 0;
  double w[6], out = 0;
  shape(2 * std::hypot(whole_c, whole_s), k_, depth_, w);
  const double phase = std::atan2(s, c);
  for (int n = 0; n < 6; ++n) out += w[n] * std::cos((n + 1) * phase);
  return size * out;
}

double Swell::drive(double x, double z, double nx, double nz, double seconds) const { return sum(x, z, nx, nz, true, seconds); }
double Swell::level(double x, double z, double seconds) const { return sum(x, z, 0, 0, false, seconds); }
double Swell::along(double nx, double nz) const {
  const double in = ux_ * nx + uz_ * nz;
  return 1 - ramp(.05, .5, std::fabs(in));
}

}  // namespace tessera::hydro
