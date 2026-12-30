#include "surf.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>

#include "sea.hpp"

namespace tessera::hydro {
namespace {
constexpr float kWet = .01f;  // thinner water carries no foam
constexpr double kLife = 5.5;
}  // namespace

bool whiten(int n, const float* h, const float* d, const Pair* flow, double g, double dt, std::vector<float>& foam, bool coastal_froth) {
  const size_t count = size_t(n) * n;
  std::vector<Pair> v(count);
  for (int z = 0, i = 0; z < n; ++z)
    for (int x = 0; x < n; ++x, ++i) {
      if (d[i] < kWet) continue;
      const float deep = std::max(d[i], .05f);
      v[i] = {.5f * (flow[i].x + (x ? flow[i - 1].x : 0)) / deep, .5f * (flow[i].z + (z ? flow[i - n].z : 0)) / deep};
    }
  const std::vector<float> old = foam;
  std::atomic<bool> left{false};
  const double soon = 1 - std::exp(-dt / .05), rises = std::exp(-dt / 1.6), pops = std::exp(-dt * 2);
  share_out(n, 12, [&](int z0, int z1) {
    bool any = false;
    for (int z = z0, i = z0 * n; z < z1; ++z)
      for (int x = 0; x < n; ++x, ++i) {
        float* f = &foam[size_t(i) * 2];
        if (d[i] < kWet) {  // what is left on dry ground pops sooner
          f[0] = float(std::max(0.0, f[0] * pops - .02 * dt)), f[1] = 0;
          any |= f[0] > 0;
          continue;
        }
        const double level = h[i] + d[i], speed = std::sqrt(double(v[i].x) * v[i].x + double(v[i].z) * v[i].z);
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
        const double zx = side(e) - side(o), zz = side(s) - side(a), drop = std::sqrt(zx * zx + zz * zz);
        double roller = 0;
        if (drop > .1) {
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
            const double back = std::max(-into, 0.0), feed = d[lo] + std::min(2.0 * d[lo], back * back / (2 * g));
            // Most of what is steep enough is neither high enough for its depth nor runs together.
            const bool may = jump > .2 * d[lo] && from - into > .12;
            const double pace = may ? from + std::sqrt(.5 * g * ahead * (deep + ahead) / deep) : 0;
            // A jump that stands still in a stream foams as well when fast
            // thin water runs into it.
            const double swift = may ? back / std::sqrt(g * std::max<double>(d[lo], .02)) : 0;
            if (may) roller = ramp(.05, .12, drop / 2) * ramp(.05, .20, jump) * ramp(.2, .45, jump / d[lo]) * ramp(.01, .07, feed) * ramp(.12, .55, from - into) * std::max(ramp(.15, .7, pace), ramp(1, 1.7, swift));
          }
        }
        if (coastal_froth && (top > 0 || old[size_t(i)*2] > 0 ||
            old[size_t(e)*2] > 0 || old[size_t(o)*2] > 0 ||
            old[size_t(s)*2] > 0 || old[size_t(a)*2] > 0)) {
          // Bubble patches spread into adjacent wet water, never onto rock.
          // This supplements the return-flow backtrace rather than moving foam
          // in a prescribed direction.
          double total = 0;
          int count_wet = 0;
          for (int j : {e,o,s,a}) {
            if (j != i && d[j] >= kWet) total += old[size_t(j)*2], ++count_wet;
          }
          if (count_wet) {
            const double spread = std::min(.17, dt*(.27 + .12*std::min(speed,2.0)));
            top += spread*(total/count_wet - old[size_t(i)*2]);
            top = std::max(top,0.0);
          }
        }
        // Water thrown against something that stands higher.
        auto against = [&](int j, double speed_to) { return j != i ? std::max(speed_to, 0.0) * ramp(.1, .4, h[j] - level) : 0; };
        const double slam = std::max({h[e], h[o], h[s], h[a]}) - level <= .1 ? 0 : ramp(.45, 1.6, std::max(against(e, v[i].x), against(o, -v[i].x)) + std::max(against(s, v[i].z), against(a, -v[i].z))) * ramp(.01, .05, d[i]);
        // The edge that runs up over dry ground.
        double rise = -flow[i].x - flow[i].z + (x ? flow[i - 1].x : 0) + (z ? flow[i - n].z : 0);
        const bool edge = d[e] < kWet || d[o] < kWet || d[s] < kWet || d[a] < kWet;
        const double tip = edge && rise > .002 ? ramp(.35, 1.2, speed) : 0;
        // Water that drops onto this from a bed that lies above its surface: a
        // sheet over a step, a chute too steep for a level of its own. What
        // counts is the power that it brings.
        double power = 0;
        auto drops = [&](int j, double in) {
          if (j != i && in > 0 && h[j] > level) power += in * (h[j] - level);
        };
        drops(o, x ? flow[o].x : 0), drops(e, -flow[i].x), drops(a, z ? flow[a].z : 0), drops(s, -flow[i].z);
        const double plunge = ramp(.03, .6, power);
        // Over deep water a crest too steep to stand spills down its front.
        double spill = 0;
        if (d[i] > 2 && drop > .5 && x > 1 && z > 1 && x < n - 2 && z < n - 2) {
          const double about = .25 * (side(i - 2) + side(i + 2) + side(i - 2 * n) + side(i + 2 * n));
          spill = ramp(.25, .42, drop / 2) * ramp(.02, .25, level - about) * ramp(.1, .8, -(v[i].x * zx + v[i].z * zz) / drop);
        }
        const double churned = std::max({1.1 * roller, 1.3 * plunge, .9 * spill});
        top += std::max(churned - top, 0.0) * soon + (2.2 * slam + 1.6 * tip) * dt;
        air += std::max(std::max({.6 * roller, 1.1 * plunge, .5 * spill}) - air, 0.0) * soon + 1.5 * slam * dt;
        if (top <= 0 && air <= 0) {
          f[0] = f[1] = 0;
          continue;
        }
        // Foam floats together where the water below meets and sinks.
        top *= 1 + clamp(rise / std::max<double>(d[i], .05) * dt, -.1, .1) * (1 - roller);
        // Thick foam falls in within a second or two; the lace it leaves stays.
        top = std::min(top, 2.0);
        f[0] = float(std::max(0.0, top * std::exp(-dt * 5.5 / kLife * (.11 + .45 * top)) - (coastal_froth ? .008 : .012) * dt));
        f[1] = float(std::min(air, 1.5) * rises);
        if (f[1] < 1e-3f) f[1] = 0;
        any |= f[0] > 0 || f[1] > 0;
      }
    if (any) left = true;
  });
  return left;
}

void curl(int n, const float* h, const float* d, const std::vector<float>& hull, double g, std::vector<float>& shift, std::vector<Lip>& lips) {
  constexpr double kLeast = .35;  // metres; lower fronts only ripple
  std::vector<float> weight;
  auto inside = [&](double x, double z) { return x >= 1 && z >= 1 && x < n - 2 && z < n - 2; };
  auto open = [&](size_t i) { return d[i] > .1f && (hull.empty() || !(hull[i] > 0)); };
  auto free = [&](double x, double z) { return inside(x, z) && open(size_t(std::lround(z)) * n + size_t(std::lround(x))); };
  auto level = [&](double x, double z) {
    const int a = int(x), b = int(z);
    const double u = x - a, v = z - b;
    const size_t i = size_t(b) * n + a;
    auto y = [&](size_t j) { return double(h[j]) + d[j]; };
    return (y(i) * (1 - u) + y(i + 1) * u) * (1 - v) + (y(i + n) * (1 - u) + y(i + n + 1) * u) * v;
  };
  auto curve = [&](double x, double z) {
    const int a = int(x), b = int(z);
    auto bend = [](double t, double out[4]) {
      out[0] = t * (-.5 + t * (1 - .5 * t)), out[1] = 1 + t * t * (-2.5 + 1.5 * t), out[2] = t * (.5 + t * (2 - 1.5 * t)), out[3] = t * t * (-.5 + .5 * t);
    };
    double u[4], v[4], sum = 0;
    bend(x - a, u), bend(z - b, v);
    for (int j = 0; j < 4; ++j)
      for (int i = 0; i < 4; ++i) {
        const size_t k = size_t(b + j - 1) * n + a + i - 1;
        sum += u[i] * v[j] * (double(h[k]) + d[k]);
      }
    return sum;
  };
  for (int z = 1; z < n - 1; ++z)
    for (int x = 1; x < n - 1; ++x) {
      const size_t i = size_t(z) * n + x;
      if (!open(i) || !open(i + 1) || !open(i - 1) || !open(i + n) || !open(i - n)) continue;
      auto y = [&](size_t j) { return double(h[j]) + d[j]; };
      const double gx = .5 * (y(i + 1) - y(i - 1)), gz = .5 * (y(i + n) - y(i - n)), steep = std::hypot(gx, gz);
      if (steep < .25) continue;
      const double px = -gx / steep, pz = -gz / steep;  // the way it runs down
      if (!inside(x + px, z + pz) || !inside(x - px, z - pz)) continue;
      double crest = 0, foot = 0, top = level(x, z), low = top, sharp = 0;
      for (double a = .5; a <= 4 && free(x - a * px, z - a * pz); a += .5) {
        const double v = level(x - a * px, z - a * pz);
        if (v < top + .04) break;
        sharp += (v - top) * (v - top) / .5, top = v, crest = a;
      }
      for (double a = .5; a <= 4 && free(x + a * px, z + a * pz); a += .5) {
        const double v = level(x + a * px, z + a * pz);
        if (v > low - .04) break;
        sharp += (v - low) * (v - low) / .5, low = v, foot = a;
      }
      // The top runs between the points of the grid; a curve through them
      // tells where and how high.
      if (inside(x - (crest + 1.5) * px, z - (crest + 1.5) * pz)) {
        const double about = crest;
        for (double a = about - .75; a <= about + .75; a += .125)
          if (const double v = curve(x - a * px, z - a * pz); v > top) top = v, crest = a;
      }
      // The slope that counts is the mean over the height of the face, so that a
      // little more or less at its ends makes no difference.
      const double J = std::min(top - low, 6.0), face = std::max(crest + foot, 1.0), over = ramp(.35, .75, sharp / std::max(top - low, .1)) * ramp(kLeast, 2 * kLeast, J);
      if (over <= 0) continue;
      if (weight.empty()) weight.assign(size_t(n) * n, 0.f);
      // Every cell of the face has its say, the steep ones the most, so that a
      // front moves on without starts.
      const double say = steep * steep, F = std::max(J, .75 * face);
      const double cx = x - crest * px, cz = z - crest * pz;
      // It goes as fast as the front and falls half its height by itself.
      const double pace = std::sqrt(g * (d[i] + .5 * J));
      if (level(x + 1.5 * px, z + 1.5 * pz) - level(x + .5 * px, z + .5 * pz) >= level(x + .5 * px, z + .5 * pz) - level(x - .5 * px, z - .5 * pz) &&
          level(x - .5 * px, z - .5 * pz) - level(x - 1.5 * px, z - 1.5 * pz) >= level(x + .5 * px, z + .5 * pz) - level(x - .5 * px, z - .5 * pz)) lips.push_back({cx + .6 * F * over * px, top + .34 * J * over, cz + .6 * F * over * pz, pace * px, 0, pace * pz, .05 * over * J * pace});
      const int r = std::min(16, int(std::ceil(1 + 4 * J)));
      for (int b = std::max(0, int(cz) - r); b <= std::min(n - 1, int(cz) + r); ++b)
        for (int a = std::max(0, int(cx) - r); a <= std::min(n - 1, int(cx) + r); ++a) {
          const size_t k = size_t(b) * n + a;
          const double ahead = (a - cx) * px + (b - cz) * pz, across = (a - cx) * pz - (b - cz) * px, w = say * std::exp(-across * across);
          if (w < .02 * say || ahead > face || !open(k)) continue;
          // The points nearest to the top are brought up to it, or it would bob
          // as it passes from one to the next.
          const double off = std::max(std::fabs(ahead) - .5, 0.0), short_of = std::max(top - h[k] - d[k], 0.0) * clamp(1 - 2 * off, 0, 1) * std::min(1.0, 3 * over);
          double forward, up;
          if (ahead < .5) {  // the back rises to a peak
            forward = .6 * F * std::exp(std::min(ahead, 0.) / (.9 * F)), up = .34 * J * std::exp(-off / (1.5 * J));
          } else {  // the lip hangs over the hollow
            const double s = (ahead - .5) / face, t = 1 - s;
            forward = .6 * F * t * t - .55 * F * std::sin(3.14159265 * s), up = .34 * J * std::pow(1 - off / face, 3);
          }
          shift[k * 4] += float(w * over * forward * px), shift[k * 4 + 1] += float(w * (over * up + short_of)), shift[k * 4 + 2] += float(w * over * forward * pz);
          weight[k] += float(w);
        }
    }
  constexpr float kEnough = .25f;  // less only at the ends of a crest
  for (size_t k = 0; k < weight.size(); ++k)
    for (int c = 0; c < 3; ++c) shift[k * 4 + size_t(c)] /= std::max(weight[k], kEnough);
}

}  // namespace tessera::hydro
