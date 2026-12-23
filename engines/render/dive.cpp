#include "dive.hpp"

#include <algorithm>
#include <cmath>

#include "tessera/kernel/crew.hpp"
#include "tessera/kernel/shading.hpp"

namespace tessera::render {
namespace {

namespace laws {
using namespace shared;
#define constant const
#define device
#define SURFACE_LAWS(...) __VA_ARGS__
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "surface.inl"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#undef SURFACE_LAWS
#undef constant
#undef device
}  // namespace laws

constexpr double kIndex = 1.333;                      // of refraction
constexpr double kTakes[3] = {.42, .13, .11};         // 1/m, lost from a view: clear water near a coast
constexpr double kDims[3] = {.36, .09, .08};          // 1/m, lost from daylight on its way down
constexpr double kScatters = .075;                    // 1/m, turned aside and seen, again and again
constexpr double kReach = 70;                         // metres, nothing is seen farther
constexpr float kFoot = .04f;                         // metres, finer waves are left out

// Sunlight that waves gather and thin out, on a level some way down: 1 is the
// mean. Halved again and again for light seen from afar.
struct Net {
  static constexpr int kSide = 512, kLevels = 5;
  static constexpr double kWide = 32;  // metres
  double x = 0, z = 0, level = 0;      // its middle
  std::vector<float> map[kLevels];

  double at(double px, double pz, double blur) const {
    const double u = (px - x) / kWide + .5, v = (pz - z) / kWide + .5, edge = std::max(std::fabs(u - .5), std::fabs(v - .5));
    if (edge >= .49) return 1;
    const int l = std::clamp(int(blur), 0, kLevels - 1), side = kSide >> l;
    const double gx = clamp(u * side - .5, 0, side - 1.001), gz = clamp(v * side - .5, 0, side - 1.001);
    const int i = int(gx), j = int(gz);
    const double s = gx - i, t = gz - j;
    const float* q = &map[l][size_t(j) * side + i];
    const double got = (q[0] * (1 - s) + q[1] * s) * (1 - t) + (q[side] * (1 - s) + q[side + 1] * s) * t;
    return got + (1 - got) * eased((edge - .4) / .09);
  }
};

// The way light goes on through a surface with normal `n` that points to where it comes from.
bool bend(const V3& way, const V3& n, double ratio, V3& out) {
  const double c = -dot(way, n), k = 1 - ratio * ratio * (1 - c * c);
  if (k <= 0) return false;
  out = unit(way * ratio + n * (ratio * c - std::sqrt(k)));
  return true;
}
}  // namespace

Dive::Dive(const Context& ctx, const double eye[3], bool possible) {
  const Channel *h = ctx.find("terrain.height"), *d = ctx.find("hydro.depth"), *foam = ctx.find("hydro.foam");
  if (!possible || !h || !d || h->n != ctx.n || d->n != ctx.n) return;
  n_ = ctx.n;
  if (eye[0] < 0 || eye[2] < 0 || eye[0] > n_ - 1 || eye[2] > n_ - 1) return;
  const size_t k = size_t(std::lround(eye[2])) * n_ + size_t(std::lround(eye[0]));
  if (d->data[k] < .05f || eye[1] > h->data[k] + d->data[k] + 4) return;
  const WaterSurface surface = water_surface(ctx);
  if (!surface.any() || surface.sheet.y.size() != h->data.size()) return;
  top_ = surface.sheet.y, bed_ = h->data;
  const double under = at(top_, 1, 0, eye[0], eye[2]) - eye[1];
  if (under <= .02 || eye[1] < at(bed_, 1, 0, eye[0], eye[2])) return;
  depth_ = under;
  slope_.resize(top_.size() * 2);
  for (int z = 0, i = 0; z < n_; ++z)
    for (int x = 0; x < n_; ++x, ++i) {
      const int e = x < n_ - 1 ? i + 1 : i, w = x ? i - 1 : i, s = z < n_ - 1 ? i + n_ : i, a = z ? i - n_ : i;
      slope_[size_t(i) * 2] = (top_[size_t(e)] - top_[size_t(w)]) / float(std::max(1, e - w));
      slope_[size_t(i) * 2 + 1] = (top_[size_t(s)] - top_[size_t(a)]) / float(std::max(1, (s - a) / n_));
    }
  if (foam && foam->comps == 2 && foam->n == n_) foam_ = foam->data;
}

double Dive::at(const std::vector<float>& f, int comps, int c, double x, double z) const {
  const double gx = clamp(x, 0, n_ - 1.001), gz = clamp(z, 0, n_ - 1.001);
  const int i = int(gx), j = int(gz);
  const double s = gx - i, t = gz - j;
  const float *a = &f[(size_t(j) * n_ + i) * comps + c], *b = a + size_t(n_) * comps;
  return (a[0] * (1 - s) + a[comps] * s) * (1 - t) + (b[0] * (1 - s) + b[comps] * s) * t;
}

void Dive::over(const View& v, const Lit& lit, const Around& around, const std::vector<float>& far, std::vector<float>& shown) const {
  if (depth_ <= 0) return;
  const float* q = around.q.data();
  const V3 eye{v.eye[0], v.eye[1], v.eye[2]}, sun{lit.sun[0], lit.sun[1], lit.sun[2]};
  const double level = eye.y + depth_;
  auto normal = [&](double x, double z, float foot) {  // of the surface, up
    const laws::float3 r = laws::ripples(q, laws::float2(float(x), float(z)), foot);
    return unit(V3{-(at(slope_, 2, 0, x, z) + r.x), 1, -(at(slope_, 2, 1, x, z) + r.y)});
  };
  V3 beam{0, -1, 0};
  const bool sunny = sun.y > .02 && bend(sun * -1, {0, 1, 0}, 1 / kIndex, beam);
  // Light let through by the surface, on level ground right below it.
  double direct[3], open[3];
  const double through = sunny ? 1 - .02 - .98 * std::pow(1 - sun.y, 5) : 0;
  for (int i = 0; i < 3; ++i) direct[i] = lit.sun_color[i] * through, open[i] = lit.sky[i] * .62;

  Net net;
  if (sunny) {
    const double deep = clamp(level - at(bed_, 1, 0, eye.x, eye.z), 1, 5);
    net.level = level - deep;
    net.x = eye.x + beam.x / beam.y * (net.level - eye.y), net.z = eye.z + beam.z / beam.y * (net.level - eye.y);
    constexpr int kRays = 1024;
    constexpr double kFrom = Net::kWide * 1.08;
    std::vector<float> to(size_t(kRays) * kRays * 2);
    const double x0 = net.x + beam.x / beam.y * deep - kFrom / 2, z0 = net.z + beam.z / beam.y * deep - kFrom / 2;
    share_out(kRays, 32, [&](int from, int end) {
      for (int j = from; j < end; ++j)
        for (int i = 0; i < kRays; ++i) {
          const double x = x0 + (i + .5) * kFrom / kRays, z = z0 + (j + .5) * kFrom / kRays;
          V3 ray = beam;
          bend(sun * -1, normal(x, z, kFoot), 1 / kIndex, ray);
          const double down = deep / std::max(.2, -ray.y);
          float* p = &to[(size_t(j) * kRays + i) * 2];
          p[0] = float(((x + ray.x * down - net.x) / Net::kWide + .5) * Net::kSide - .5), p[1] = float(((z + ray.z * down - net.z) / Net::kWide + .5) * Net::kSide - .5);
        }
    });
    auto& m = net.map[0];
    m.assign(size_t(Net::kSide) * Net::kSide, 0.f);
    const float each = float((kFrom / kRays) * (kFrom / kRays) / ((Net::kWide / Net::kSide) * (Net::kWide / Net::kSide)));
    for (size_t k = 0; k < to.size(); k += 2) {
      const float fx = std::floor(to[k]), fz = std::floor(to[k + 1]), s = to[k] - fx, t = to[k + 1] - fz;
      if (!(fx >= 0 && fz >= 0 && fx < Net::kSide - 1 && fz < Net::kSide - 1)) continue;
      float* p = &m[size_t(fz) * Net::kSide + size_t(fx)];
      p[0] += each * (1 - s) * (1 - t), p[1] += each * s * (1 - t), p[Net::kSide] += each * (1 - s) * t, p[Net::kSide + 1] += each * s * t;
    }
    for (int l = 1; l < Net::kLevels; ++l) {
      const int side = Net::kSide >> l;
      net.map[l].resize(size_t(side) * side);
      for (int j = 0; j < side; ++j)
        for (int i = 0; i < side; ++i) {
          const float* p = &net.map[l - 1][size_t(j) * 2 * side * 2 + size_t(i) * 2];
          net.map[l][size_t(j) * side + i] = (p[0] + p[1] + p[side * 2] + p[side * 2 + 1]) / 4;
        }
    }
  }
  auto gathered = [&](const V3& p, double blur) {
    if (!sunny) return 1.0;
    const double t = (net.level - p.y) / beam.y;
    // Right under the surface the light has not come together yet.
    const double got = net.at(p.x + beam.x * t, p.z + beam.z * t, blur), down = level - p.y;
    return 1 + (std::min(got, 5.0) - 1) * clamp(down / 1.2, .1, 1) * std::exp(-.06 * std::max(0.0, down - 2));
  };

  const double bright = direct[1] * std::max(sun.y, 0.0), share = bright / std::max(1e-9, bright + open[1]);  // of the light that comes from the sun
  share_out(v.h, 8, [&](int from, int to) {
    for (int y = from; y < to; ++y)
      for (int x = 0; x < v.w; ++x) {
        const double px = (x + .5) / v.w * 2 - 1, py = 1 - (y + .5) / v.h * 2;
        V3 ray{v.look[0] + v.side[0] * px + v.rise[0] * py, v.look[1] + v.side[1] * px + v.rise[1] * py, v.look[2] + v.side[2] * px + v.rise[2] * py};
        const double stretch = len(ray);  // `look` is a unit long
        ray = ray * (1 / stretch);
        const size_t k = size_t(y) * v.w + x;
        float* c = &shown[k * 3];
        double t = far[k] * stretch;
        // Where the view leaves the water.
        double leaves = 1e9;
        if (ray.y > 1e-3) {
          leaves = depth_ / ray.y;
          for (int i = 0; i < 5 && leaves < 2 * kReach; ++i) leaves += clamp((at(top_, 1, 0, eye.x + ray.x * leaves, eye.z + ray.z * leaves) - eye.y - ray.y * leaves) / std::max(ray.y, .15), -4, 4);
          leaves = std::max(leaves, .01);
        }
        double seen[3] = {c[0], c[1], c[2]};
        const double mu = dot(ray, sunny ? beam * -1 : V3{0, 1, 0});
        // Light that water throws towards the eye, for each metre: Henyey and
        // Greenstein's lobe about the way of the sun, softened by light turned
        // aside more than once.
        const double lobe = .25 * (.55 + .45 * std::min(8.0, (1 - .72 * .72) / std::pow(std::max(1e-4, 1 + .72 * .72 - 2 * .72 * mu), 1.5)));
        auto scattered = [&](const V3& p, double gain, double out[3]) {
          const double down = std::max(0.0, level - p.y);
          for (int i = 0; i < 3; ++i)
            out[i] = kScatters * (direct[i] * lobe * gain * std::exp(-kDims[i] * down / std::max(.3, -beam.y)) + open[i] * .5 * std::exp(-kDims[i] * down));
        };
        if (leaves < t + .35) {
          t = leaves;
          const V3 p = eye + ray * t;
          const float foot = std::max(kFoot * .5f, float(t * q[27] / std::sqrt(std::max(ray.y, .05))));
          const V3 n = normal(p.x, p.z, foot);
          const double ci = clamp(dot(ray, n), .001, 1);
          const double inside = 1 - kIndex * kIndex * (1 - ci * ci);
          // Unresolved waves soften the rim of the window.
          const double soft = clamp(.5 * foot + .02, .02, .2), window = eased((inside / soft + 1) / 2), ct = std::sqrt(std::max(1e-5, inside));
          const double rs = (kIndex * ci - ct) / (kIndex * ci + ct), rp = (ci - kIndex * ct) / (ci + kIndex * ct), pass = window * (1 - .5 * (rs * rs + rp * rp));
          V3 out = unit((ray - n * ci) * kIndex + n * ct);
          out.y = std::max(out.y, .01);
          const laws::float3 above = q[0] > 0 ? laws::sky_seen(q, laws::float3(float(out.x), float(out.y), float(out.z))) : laws::float3(lit.sky[0], lit.sky[1], lit.sky[2]);
          const double sky[3] = {above.x, above.y, above.z}, off = 1 - dot(out, sun);
          const double glare = sunny ? 14 * std::exp(-off * 700) + .9 * std::exp(-off * 60) : 0;
          // Past the rim it mirrors the water and the ground below.
          const V3 back = ray - n * (2 * ci);
          const double falls = std::max(.03, -back.y), path = std::min(kReach, std::max(0.0, p.y - at(bed_, 1, 0, p.x, p.z)) / falls);
          const V3 lands = p + back * path;
          double glows[3];
          scattered(p + back * std::min(path / 2, 6.0), 1, glows);
          const double down = std::max(0.0, level - lands.y);
          static constexpr double kGround[3] = {.34, .29, .20};
          const double froth = foam_.empty() ? 0 : eased((at(foam_, 2, 0, p.x, p.z) + .3 * (noise3({p.x * 3, 1, p.z * 3}) - .5) - .1) / .8);
          for (int i = 0; i < 3; ++i) {
            const double kept = std::exp(-kTakes[i] * path);
            const double mirrored = kGround[i] * (direct[i] * std::max(0.0, sun.y) + open[i]) * std::exp(-kDims[i] * down) * kept + glows[i] / kTakes[i] * (1 - kept);
            seen[i] = mirrored * (1 - pass) + (sky[i] * kIndex * kIndex + lit.sun_color[i] * glare) * pass;
            seen[i] += (.3 * (direct[i] * std::max(0.0, sun.y) + open[i]) - seen[i]) * froth;  // light that foam lets through
          }
        } else if (t < kReach) {
          const V3 p = eye + ray * t;
          const double down = std::max(0.0, level - p.y), gain = gathered(p, std::log2(std::max(1.0, t * q[27] * Net::kSide / Net::kWide)));
          for (int i = 0; i < 3; ++i)
            seen[i] *= share * gain * std::exp(-kDims[i] * down / std::max(.3, -beam.y)) + (1 - share) * std::exp(-kDims[i] * down);
        }
        // What the water takes and what it adds on the way.
        const double way = std::min(t, kReach), whole = 1 - eased((t - .7 * kReach) / (.3 * kReach));
        double added[3] = {};
        constexpr int kSteps = 18;
        const double jitter = laws::lattice(x, y, 5);
        for (int s = 0; s < kSteps; ++s) {
          const double u = (s + jitter) / kSteps, far_ = way * u * u, step = way * 2 * u / kSteps;
          const V3 p = eye + ray * far_;
          double glow[3];
          scattered(p, gathered(p, 1 + far_ * .2), glow);
          for (int i = 0; i < 3; ++i) added[i] += glow[i] * std::exp(-kTakes[i] * far_) * step;
        }
        for (int i = 0; i < 3; ++i) c[i] = float(seen[i] * std::exp(-kTakes[i] * way) * whole + added[i]);
      }
  });
}

}  // namespace tessera::render
