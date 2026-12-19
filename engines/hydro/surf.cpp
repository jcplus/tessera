#include "surf.hpp"

#include <algorithm>
#include <cmath>

#include "sea.hpp"

namespace tessera::hydro {
namespace {
constexpr float kWet = .01f;  // thinner water carries no foam
constexpr double kLife = 5.5;
}  // namespace

bool whiten(int n, const float* h, const float* d, const Pair* flow, double g, double dt, std::vector<float>& foam) {
  const size_t count = size_t(n) * n;
  std::vector<Pair> v(count);
  for (int z = 0, i = 0; z < n; ++z)
    for (int x = 0; x < n; ++x, ++i) {
      if (d[i] < kWet) continue;
      const float deep = std::max(d[i], .05f);
      v[i] = {.5f * (flow[i].x + (x ? flow[i - 1].x : 0)) / deep, .5f * (flow[i].z + (z ? flow[i - n].z : 0)) / deep};
    }
  const std::vector<float> old = foam;
  bool any = false;
  for (int z = 0, i = 0; z < n; ++z)
    for (int x = 0; x < n; ++x, ++i) {
      float* f = &foam[size_t(i) * 2];
      if (d[i] < kWet) {  // what is left on dry ground pops sooner
        f[0] = float(std::max(0.0, f[0] * std::exp(-dt * 2) - .02 * dt)), f[1] = 0;
        any |= f[0] > 0;
        continue;
      }
      const double level = h[i] + d[i], speed = std::hypot(v[i].x, v[i].z);
      // Foam goes with the water.
      double top = old[size_t(i) * 2], air = old[size_t(i) * 2 + 1];
      if (speed > .01) {
        const double u = clamp(x - v[i].x * dt, 0, n - 1), w = clamp(z - v[i].z * dt, 0, n - 1);
        const int a = std::min(int(u), n - 2), b = std::min(int(w), n - 2);
        const double s = u - a, t = w - b;
        auto mix = [&](int c) {
          const float* o = &old[(size_t(b) * n + a) * 2 + c];
          return (o[0] * (1 - s) + o[2] * s) * (1 - t) + (o[size_t(n) * 2] * (1 - s) + o[size_t(n) * 2 + 2] * s) * t;
        };
        top = mix(0), air = mix(1);
      }
      const int e = x < n - 1 ? i + 1 : i, o = x ? i - 1 : i, s = z < n - 1 ? i + n : i, a = z ? i - n : i;
      auto side = [&](int j) { return d[j] > kWet ? double(h[j]) + d[j] : level; };
      const double zx = side(e) - side(o), zz = side(s) - side(a), drop = std::hypot(zx, zz);
      double roller = 0;
      if (drop > .05) {
        // A front: high water running down onto low water that it catches up
        // with. Neither a steep stream where all the water runs alike nor the
        // smooth back of a swell is one, and a step that is low for the
        // depth goes over into waves instead of breaking.
        const double dx = -zx / drop, dz = -zz / drop;
        const int ix = int(std::lround(dx)), iz = int(std::lround(dz));
        const int hi = std::clamp(z - iz, 0, n - 1) * n + std::clamp(x - ix, 0, n - 1), lo = std::clamp(z + iz, 0, n - 1) * n + std::clamp(x + ix, 0, n - 1);
        if (d[hi] > kWet && d[lo] > kWet) {
          const double deep = d[hi], jump = clamp(double(h[hi]) + d[hi] - h[lo] - d[lo], 0, deep), ahead = std::max(deep - jump, 0.0);
          const double from = v[hi].x * dx + v[hi].z * dz, into = v[lo].x * dx + v[lo].z * dz;
          const double pace = from + std::sqrt(.5 * g * ahead * (deep + ahead) / deep), back = std::max(-into, 0.0);
          const double feed = d[lo] + std::min(2.0 * d[lo], back * back / (2 * g));
          // A jump that stands still in a stream foams as well when fast
          // thin water runs into it.
          const double swift = back / std::sqrt(g * std::max<double>(d[lo], .02));
          roller = ramp(.05, .12, drop / 2) * ramp(.05, .20, jump) * ramp(.2, .45, jump / d[lo]) * ramp(.01, .07, feed) * ramp(.12, .55, from - into) * std::max(ramp(.15, .7, pace), ramp(1, 1.7, swift));
        }
      }
      // Water thrown against something that stands higher.
      auto against = [&](int j, double speed_to) { return j != i ? std::max(speed_to, 0.0) * ramp(.1, .4, h[j] - level) : 0; };
      const double slam = ramp(.45, 1.6, std::max(against(e, v[i].x), against(o, -v[i].x)) + std::max(against(s, v[i].z), against(a, -v[i].z))) * ramp(.01, .05, d[i]);
      // The edge that runs up over dry ground.
      double rise = -flow[i].x - flow[i].z + (x ? flow[i - 1].x : 0) + (z ? flow[i - n].z : 0);
      const bool edge = d[e] < kWet || d[o] < kWet || d[s] < kWet || d[a] < kWet;
      const double tip = edge && rise > .002 ? ramp(.35, 1.2, speed) : 0;
      top += std::max(1.1 * roller - top, 0.0) * (1 - std::exp(-dt / .05)) + (2.2 * slam + 1.6 * tip) * dt;
      air += std::max(.6 * roller - air, 0.0) * (1 - std::exp(-dt / .05)) + 1.5 * slam * dt;
      // Foam floats together where the water below meets and sinks.
      top *= 1 + clamp(rise / std::max<double>(d[i], .05) * dt, -.1, .1) * (1 - roller);
      // Thick foam falls in within a second or two; the lace it leaves stays.
      top = std::min(top, 2.0);
      f[0] = float(std::max(0.0, top * std::exp(-dt * 5.5 / kLife * (.11 + .45 * top)) - .012 * dt));
      f[1] = float(std::min(air, 1.5) * std::exp(-dt / 1.6));
      if (f[1] < 1e-3f) f[1] = 0;
      any |= f[0] > 0 || f[1] > 0;
    }
  return any;
}

}  // namespace tessera::hydro
