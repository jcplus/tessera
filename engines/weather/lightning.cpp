// Lightning: when and where it strikes, how a flash runs its course, and the
// branching channel it follows.
#include <algorithm>
#include <cmath>

#include "weather.hpp"

namespace tessera::weather {
namespace {

constexpr double kSlot = 4;      // seconds in which at most one flash falls
constexpr double kFar = 3500;    // metres from the middle of the map

uint32_t mixed(uint32_t seed, long slot) {
  uint32_t h = seed * 2246822519u + uint32_t(slot) * 374761393u + uint32_t(uint64_t(slot) >> 32) * 668265263u;
  h = (h ^ (h >> 15)) * 1274126177u, h = (h ^ (h >> 13)) * 2654435761u;
  return h ^ (h >> 16);
}
double falling(double t, double tau) { return t < 0 ? 0 : std::exp(-t / tau); }

}  // namespace

std::vector<Strike> strikes(uint32_t seed, double per_minute, double middle, double base, double from, double to) {
  std::vector<Strike> out;
  if (per_minute <= 0 || !(to >= from) || (to - from) / kSlot > 1e5) return out;
  const double chance = std::min(1.0, per_minute * kSlot / 60);
  for (long slot = long(std::floor(from / kSlot)); slot <= long(std::floor(to / kSlot)); ++slot) {
    const uint32_t h = mixed(seed, slot);
    Rng r(h);
    if (r() >= chance) continue;
    Strike s;
    s.time = slot * kSlot + .2 + r() * (kSlot - .3 - kFlash);
    if (s.time < from || s.time > to) continue;
    const double turn = 2 * M_PI * r(), away = kFar * std::sqrt(r());
    s.seed = h, s.x = middle + away * std::cos(turn), s.z = middle + away * std::sin(turn);
    s.ground = r() < .4;  // most flashes stay within the cloud
    s.strength = .6 + .4 * r();
    s.top = base + 120;
    const double lean = 2 * M_PI * r(), off = (s.ground ? .25 : .9) * base * r();
    s.top_x = s.x + off * std::cos(lean), s.top_z = s.z + off * std::sin(lean);
    out.push_back(s);
  }
  return out;
}

Flash flash_at(const Strike& s, double age) {
  Flash f;
  if (age < -kLeader || age > kFlash) return f;
  f.live = true;
  const double lead = clamp((age + kLeader) / kLeader, 0, 1);
  f.leader = s.ground ? lead : 1;
  if (age < 0) {  // the leader feels its way down, faintly
    f.channel = .05 * lead * s.strength, f.cloud = .07 * lead * lead * s.strength;
    return f;
  }
  // The first stroke and two more along the same path.
  const bool odd = s.seed & 1;
  const double second = age - (odd ? .143 : .154), third = age - (odd ? .379 : .307);
  const double stroke = 1.4 * falling(age, .052) + (odd ? 1.06 : .86) * falling(second, .042) + (odd ? .73 : .32) * falling(third, .064);
  const double tail = falling(age, .27) + .42 * falling(second, .19) + .53 * falling(third, .31);
  const double out = clamp((kFlash - age) * 4, 0, 1);
  f.channel = s.strength * clamp(stroke + .12 * tail, 0, 1) * out;
  f.cloud = s.strength * clamp(.75 * stroke + .3 * tail, 0, 1) * out;
  return f;
}

namespace {

struct Path {
  std::vector<V3> p;
  std::vector<double> t;  // when the leader gets there, 0..1
  double power;
  int level;
};

// Moves the middle of every stretch aside, half as far each time.
void jag(std::vector<V3>& p, int i, int j, double off, Rng& r) {
  if (j - i < 2) return;
  const int k = (i + j) / 2;
  const double u = double(k - i) / (j - i) + .19 * (r() - .5);
  p[size_t(k)] = p[size_t(i)] + (p[size_t(j)] - p[size_t(i)]) * u + V3{r() - .5, (r() - .5) * .35, r() - .5} * off;
  jag(p, i, k, off * .505, r), jag(p, k, j, off * .505, r);
}

Path path(V3 a, V3 b, int pieces, double t0, double t1, double power, int level, Rng& r) {
  Path q;
  q.p.assign(size_t(pieces) + 1, a), q.p.back() = b, q.power = power, q.level = level;
  jag(q.p, 0, pieces, len(b - a) * (level ? .42 : .3), r);
  std::vector<double> run{0};
  for (size_t i = 1; i < q.p.size(); ++i) run.push_back(run.back() + len(q.p[i] - q.p[i - 1]));
  for (double v : run) q.t.push_back(t0 + (t1 - t0) * v / std::max(1e-9, run.back()));
  return q;
}

}  // namespace

std::vector<Bolt> bolt(const Strike& s) {
  Rng r(s.seed ^ 0x51ad895du);
  const V3 top{s.top_x, s.top, s.top_z}, foot{s.x, s.y, s.z};
  const double height = std::max(1.0, s.top - s.y);
  std::vector<Path> all{path(top, foot, 320, 0, 1, 1, 0, r)};
  // Side branches leave the trunk downwards and die out in the air.
  auto fork = [&](const Path& from, double u, double reach, double drop, double power) {
    const size_t i = size_t(u * double(from.p.size() - 1));
    const V3 a = from.p[i], ahead = from.p[std::min(from.p.size() - 1, i + 6)] - a;
    const double turn = std::atan2(ahead.z, ahead.x) + (r() < .5 ? -1 : 1) * (.4 + 1.3 * r());
    V3 b{a.x + reach * std::cos(turn), std::max(s.y + .05 * (a.y - s.y), a.y - drop), a.z + reach * std::sin(turn)};
    const double span = len(b - a) / height;
    return path(a, b, std::clamp(int(4 + 200 * span), 4, 130), from.t[i], std::min(1.0, from.t[i] + span), power, from.level + 1, r);
  };
  for (int i = 0; i < 4; ++i) {  // the strong ones, spread over the height
    const double u = .08 + .15 * i + .1 * r();
    all.push_back(fork(all[0], u, height * (i < 2 ? .25 + .3 * r() : .1 + .2 * r()), height * (1 - u) * (.2 + .45 * r()), .5 + .2 * r()));
  }
  for (int i = 0; i < 8; ++i) {
    const double u = .08 + .84 * r();
    all.push_back(fork(all[0], u, height * (.03 + .12 * r()), height * (1 - u) * (.06 + .18 * r()), .25 + .2 * r()));
  }
  const size_t branches = all.size();
  for (size_t k = 1; k < branches; ++k)
    for (int i = int(len(all[k].p.back() - all[k].p[0]) / height * 6 + r()); i > 0; --i) {
      const double span = len(all[k].p.back() - all[k].p[0]);
      const Path from = all[k];
      all.push_back(fork(from, .15 + .65 * r(), span * (.1 + .25 * r()), span * (.1 + .25 * r()), from.power * (.4 + .3 * r())));
    }
  std::vector<Bolt> out;
  for (const Path& q : all)
    for (size_t i = 0; i + 1 < q.p.size(); ++i) {
      const double along = double(i) / double(q.p.size() - 1);
      out.push_back({q.p[i], q.p[i + 1], q.t[i], q.t[i + 1], q.power * (q.level ? std::exp(-2.3 * along * along) : 1), q.level});
    }
  return out;
}

}  // namespace tessera::weather
