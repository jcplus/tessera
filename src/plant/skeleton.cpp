// Growth of branch skeletons by space colonisation.
#include "skeleton.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::plant {

namespace {
constexpr double kPi = 3.141592653589793;
}

int Skeleton::add(V3 p, int parent, bool closed, bool hang) {
  Node k;
  k.p = p, k.parent = parent, k.closed = closed, k.hang = hang;
  n.push_back(k);
  return int(n.size()) - 1;
}

V3 Skeleton::dir(int i) const {
  int p = n[size_t(i)].parent;
  return p < 0 ? V3{0, 1, 0} : unit(n[size_t(i)].p - n[size_t(p)].p);
}

std::vector<int> Skeleton::children() const {
  std::vector<int> c(n.size(), 0);
  for (const Node& k : n)
    if (k.parent >= 0) ++c[size_t(k.parent)];
  return c;
}

std::vector<int> Skeleton::to_tip() const {
  std::vector<int> d(n.size(), 1 << 20), c = children();
  for (size_t i = n.size(); i-- > 0;) {
    if (!c[i]) d[i] = 0;
    if (n[i].parent >= 0) d[size_t(n[i].parent)] = std::min(d[size_t(n[i].parent)], d[i] + 1);
  }
  return d;
}

double Envelope::reach(V3 p) const {
  if (!pads.empty()) {
    double best = 9;
    for (const auto& [c, r] : pads) {
      V3 q = p - c;
      best = std::min(best, std::sqrt(q.x * q.x + q.z * q.z + q.y * q.y * 3.2) / r);
    }
    return best;
  }
  double v = (p.y - centre.y) / radius.y, narrow = std::max(.15, 1 - taper * v);
  if (v < 0) v *= 1 + flat;
  double x = (p.x - centre.x) / (radius.x * narrow), z = (p.z - centre.z) / (radius.z * narrow);
  double wave = noise3(p * (1 / grain) + V3{phase, phase * .7, -phase}) - .5;
  return std::sqrt(x * x + v * v + z * z) / (1 + lump * 2 * wave);
}

V3 random_unit(Rng& r) {
  double y = r() * 2 - 1, a = r() * 2 * kPi, h = std::sqrt(std::max(0.0, 1 - y * y));
  return {h * std::cos(a), y, h * std::sin(a)};
}

V3 rotated(V3 v, V3 axis, double angle) {
  double c = std::cos(angle), s = std::sin(angle);
  return v * c + cross(axis, v) * s + axis * (dot(axis, v) * (1 - c));
}

V3 turned(V3 dir, double angle, Rng& r) {
  V3 q = random_unit(r), side = q - dir * dot(q, dir);
  if (len(side) < 1e-6) return dir;
  return unit(dir * std::cos(angle) + unit(side) * std::sin(angle));
}

std::vector<int> stem(Skeleton& s, int from, V3 dir, double length, double step, double wander, V3 pull, bool closed, Rng& r) {
  std::vector<int> ids;
  const int k = std::max(1, int(std::lround(length / step)));
  V3 p = s.n[size_t(from)].p, drift;
  for (int i = 0; i < k; ++i) {
    V3 q = random_unit(r);
    drift = drift * .75 + q * (wander * .5);
    dir = unit(dir + drift * .5 + pull * (step / length));
    p = p + dir * (length / k);
    from = s.add(p, from, closed);
    ids.push_back(from);
  }
  return ids;
}

void colonize(Skeleton& s, const Envelope& e, const Habit& h, Rng& r) {
  // Free space: points in the outer shell of the crown, fewer inside.
  std::vector<V3> pts;
  V3 lo = e.centre - e.radius * 1.5, hi = e.centre + e.radius * 1.5;
  for (const auto& [c, pr] : e.pads) {
    lo = {std::min(lo.x, c.x - pr), std::min(lo.y, c.y - pr), std::min(lo.z, c.z - pr)};
    hi = {std::max(hi.x, c.x + pr), std::max(hi.y, c.y + pr), std::max(hi.z, c.z + pr)};
  }
  for (int t = 0; t < h.points * 60 && int(pts.size()) < h.points; ++t) {
    V3 p{lo.x + (hi.x - lo.x) * r(), lo.y + (hi.y - lo.y) * r(), lo.z + (hi.z - lo.z) * r()};
    if (p.y < e.floor) continue;
    double q = e.reach(p);
    if (q < 1 && (!e.pads.empty() || q > 1 - e.shell || r() < e.core)) pts.push_back(p);
  }
  const size_t base = s.n.size();
  std::vector<std::vector<int>> kids(base);
  std::vector<V3> drift(base);
  std::vector<double> run(base, 1e9), far(base, 0);  // length since the last fork, and from the seed
  for (size_t i = 0; i < base; ++i)
    if (s.n[i].parent >= 0) kids[size_t(s.n[i].parent)].push_back(int(i));
  std::vector<int> near(pts.size(), -1);
  std::vector<double> dist(pts.size(), 1e18);
  auto look = [&](size_t k, size_t from) {
    for (size_t i = from; i < s.n.size(); ++i) {
      if (s.n[i].closed) continue;
      V3 d = pts[k] - s.n[i].p;
      double q = dot(d, d);
      if (q < dist[k]) dist[k] = q, near[k] = int(i);
    }
  };
  for (size_t k = 0; k < pts.size(); ++k) look(k, 0);
  const double see = h.sense * h.sense, kill = h.kill * h.kill, reach = 2 * std::max({e.radius.x, e.radius.y, e.radius.z});
  std::vector<uint8_t> used(pts.size(), 0);
  for (int round = 0; round < h.rounds && int(s.n.size()) < h.limit; ++round) {
    const size_t had = s.n.size();
    std::vector<V3> pull(had);
    std::vector<uint8_t> asked(had, 0);
    for (size_t k = 0; k < pts.size(); ++k) {
      if (used[k] || near[k] < 0) continue;
      if (dist[k] < kill) { used[k] = 1; continue; }
      // Early rounds see the whole crown, so that seeds find their space.
      if (dist[k] > see && round > 12) continue;
      size_t i = size_t(near[k]);
      pull[i] = pull[i] + (pts[k] - s.n[i].p) * (1 / std::sqrt(dist[k])), asked[i] = 1;
    }
    bool shut = false;
    for (size_t i = 0; i < had; ++i) {
      if (!asked[i] || len(pull[i]) < 1e-5) continue;
      const bool sharp = r() < h.kink;
      V3 d = drift[i] * .82 + random_unit(r) * (h.wobble * .5);
      if (sharp) d = d + random_unit(r) * .8;
      V3 p = s.n[i].p + unit(unit(pull[i]) + h.tropism + d) * h.step;
      bool dup = false;
      for (int c : kids[i]) dup = dup || len(s.n[size_t(c)].p - p) < h.step * .4;
      const bool fork = !kids[i].empty();
      // Main limbs run on before they fork; outer twigs fork freely.
      const bool early = fork && i >= base && run[i] < h.fork_gap * std::max(.1, 1 - far[i] / reach);
      if (dup || early || kids[i].size() >= 3) {
        s.n[i].closed = true, shut = true;
        continue;
      }
      int c = s.add(p, int(i));
      kids[i].push_back(c), kids.emplace_back(), drift.push_back(d);
      run.push_back(fork ? 0 : run[i] + h.step), far.push_back(far[i] + h.step);
    }
    if (s.n.size() == had && !shut) break;
    for (size_t k = 0; k < pts.size(); ++k) {
      if (used[k]) continue;
      if (near[k] >= 0 && s.n[size_t(near[k])].closed) near[k] = -1, dist[k] = 1e18, look(k, 0);
      else look(k, had);
    }
  }
}

void sag(Skeleton& s, double amount, double floor) {
  std::vector<double> out(s.n.size(), 0), drop(s.n.size(), 0);
  for (size_t i = 0; i < s.n.size(); ++i) {
    if (s.n[i].parent < 0) continue;
    size_t p = size_t(s.n[i].parent);
    double run = std::hypot(s.n[i].p.x - s.n[p].p.x, s.n[i].p.z - s.n[p].p.z);
    out[i] = out[p] + run, drop[i] = drop[p] + amount * out[i] * run;
  }
  for (size_t i = 0; i < s.n.size(); ++i)
    if (drop[i] > 0) s.n[i].p.y = std::max(s.n[i].p.y - drop[i], std::min(s.n[i].p.y, floor));
}

void relax(Skeleton& s, int passes) {
  std::vector<int> c = s.children(), next(s.n.size(), -1);
  for (size_t i = 0; i < s.n.size(); ++i)
    if (s.n[i].parent >= 0 && c[size_t(s.n[i].parent)] == 1) next[size_t(s.n[i].parent)] = int(i);
  for (; passes > 0; --passes) {
    std::vector<V3> p(s.n.size());
    for (size_t i = 0; i < s.n.size(); ++i) {
      p[i] = s.n[i].p;
      if (next[i] >= 0 && s.n[i].parent >= 0) p[i] = p[i] * .5 + (s.n[size_t(s.n[i].parent)].p + s.n[size_t(next[i])].p) * .25;
    }
    for (size_t i = 0; i < s.n.size(); ++i) s.n[i].p = p[i];
  }
}

void thicken(Skeleton& s, double tip, double base) {
  // The load is the number of tips carried plus a little per length; the
  // exponent that turns load into radius follows from the two ends.
  std::vector<double> load(s.n.size(), 0);
  double most = 1;
  for (size_t i = s.n.size(); i-- > 0;) {
    if (s.n[i].hang) continue;
    if (load[i] <= 0) load[i] = 1;
    most = std::max(most, load[i]);
    if (s.n[i].parent >= 0) load[size_t(s.n[i].parent)] += load[i] * 1.004;
  }
  const double power = std::clamp(std::log(std::max(1.01, base / tip)) / std::log(std::max(2.0, most)), .3, .62);
  const double unit_r = base / std::pow(most, power);
  for (size_t i = 0; i < s.n.size(); ++i) s.n[i].r = s.n[i].hang ? tip * .5 : unit_r * std::pow(std::max(1.0, load[i]), power);
}

}  // namespace tessera::plant
