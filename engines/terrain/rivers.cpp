#include "rivers.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::terrain {
namespace {

Vec2 between(Vec2 a, Vec2 b, double t) { return {a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t}; }
double apart(Vec2 a, Vec2 b) { return std::hypot(a.x - b.x, a.z - b.z); }

// Points of a line sorted into squares, to find which reaches come together.
class Squares {
 public:
  Squares(const std::vector<Vec2>& line, double size) : size_(size) {
    lo_ = hi_ = line.front();
    for (Vec2 p : line) lo_ = {std::min(lo_.x, p.x), std::min(lo_.z, p.z)}, hi_ = {std::max(hi_.x, p.x), std::max(hi_.z, p.z)};
    nx_ = int((hi_.x - lo_.x) / size) + 1, nz_ = int((hi_.z - lo_.z) / size) + 1;
    first_.assign(size_t(nx_) * nz_, -1), next_.assign(line.size(), -1);
    for (int i = int(line.size()); i-- > 0;) {
      int& head = first_[at(line[size_t(i)])];
      next_[size_t(i)] = head, head = i;
    }
  }
  template <class F>
  void near(Vec2 p, F&& f) const {
    const int i = int((p.x - lo_.x) / size_), j = int((p.z - lo_.z) / size_);
    for (int z = std::max(0, j - 1); z <= std::min(nz_ - 1, j + 1); ++z)
      for (int x = std::max(0, i - 1); x <= std::min(nx_ - 1, i + 1); ++x)
        for (int k = first_[size_t(z) * nx_ + x]; k >= 0; k = next_[size_t(k)]) f(k);
  }

 private:
  size_t at(Vec2 p) const { return size_t((p.z - lo_.z) / size_) * nx_ + size_t((p.x - lo_.x) / size_); }
  double size_;
  Vec2 lo_, hi_;
  int nx_, nz_;
  std::vector<int> first_, next_;
};

// Signed bend at every point times the width; above 0 towards the left hand
// normal (-dz, dx).
std::vector<double> bends(const std::vector<Vec2>& p, double width) {
  std::vector<double> k(p.size(), 0);
  for (size_t i = 1; i + 1 < p.size(); ++i) {
    const Vec2 a{p[i].x - p[i - 1].x, p[i].z - p[i - 1].z}, b{p[i + 1].x - p[i].x, p[i + 1].z - p[i].z};
    const double turn = std::atan2(a.x * b.z - a.z * b.x, a.x * b.x + a.z * b.z);
    k[i] = turn / std::max(1e-9, .5 * (std::hypot(a.x, a.z) + std::hypot(b.x, b.z))) * width;
  }
  return k;
}

}  // namespace

double length_of(const std::vector<Vec2>& line) {
  double sum = 0;
  for (size_t i = 1; i < line.size(); ++i) sum += apart(line[i - 1], line[i]);
  return sum;
}

namespace {
// Even spacing along a smooth line without cutting its bends.
std::vector<Vec2> respaced(const std::vector<Vec2>& line, double step) {
  const double whole = length_of(line);
  const int parts = std::max(1, int(std::lround(whole / step)));
  const auto at = [&](int i) { return line[size_t(std::clamp(i, 0, int(line.size()) - 1))]; };
  std::vector<Vec2> out{line.front()};
  double gone = 0;
  int done = 1;
  for (int i = 1; i < int(line.size()); ++i) {
    const double len = apart(at(i - 1), at(i));
    for (; len > 0 && done < parts && done * whole / parts <= gone + len; ++done) {
      const double t = (done * whole / parts - gone) / len;
      const Vec2 a = at(i - 2), b = at(i - 1), c = at(i), d = at(i + 1);
      const auto mix = [&](double p, double q, double r, double s) { return q + .5 * t * (r - p + t * (2 * p - 5 * q + 4 * r - s + t * (3 * (q - r) + s - p))); };
      out.push_back({mix(a.x, b.x, c.x, d.x), mix(a.z, b.z, c.z, d.z)});
    }
    gone += len;
  }
  out.push_back(line.back());
  return out;
}
bool uneven(const std::vector<Vec2>& line, double step) {
  for (size_t i = 1; i < line.size(); ++i)
    if (const double d = apart(line[i - 1], line[i]); d < .75 * step || d > 1.3 * step) return true;
  return false;
}
}  // namespace

std::vector<Vec2> spaced(const std::vector<Vec2>& line, double step) {
  const double whole = length_of(line);
  const int parts = std::max(1, int(std::lround(whole / step)));
  std::vector<Vec2> out{line.front()};
  double gone = 0, next = whole / parts;
  for (size_t i = 1; i < line.size(); ++i) {
    const double len = apart(line[i - 1], line[i]);
    while (len > 0 && next <= gone + len && int(out.size()) < parts) out.push_back(between(line[i - 1], line[i], (next - gone) / len)), next += whole / parts;
    gone += len;
  }
  out.push_back(line.back());
  return out;
}

std::vector<Vec2> smoothed(std::vector<Vec2> line, int passes) {
  for (int pass = 0; pass < passes && line.size() > 2; ++pass) {
    std::vector<Vec2> out{line.front()};
    for (size_t i = 0; i + 1 < line.size(); ++i) {
      if (i) out.push_back(between(line[i], line[i + 1], .25));
      if (i + 2 < line.size()) out.push_back(between(line[i], line[i + 1], .75));
    }
    out.push_back(line.back());
    line = std::move(out);
  }
  return line;
}

Course wander(const std::vector<Vec2>& valley, const Wander& w, const std::function<double(double, double)>& freedom, std::vector<Loop>& loops) {
  const double step = std::max(.6, w.width * .4), first = length_of(valley);
  Course out;
  out.width = w.width, out.line = spaced(valley, step);
  auto& p = out.line;
  if (p.size() < 8 || w.steps <= 0) return out;
  // An uneven first course, so that no two bends grow alike.
  Rng rng(w.seed * 2654435761u + 11);
  double wave[3], phase[3];
  for (int i = 0; i < 3; ++i) wave[i] = 2 * M_PI / (w.width * (9 + 9 * rng())), phase[i] = 2 * M_PI * rng();
  std::vector<Vec2> was = p;
  for (size_t i = 1; i + 1 < p.size(); ++i) {
    const double s = double(i) * step, end = eased(double(i) * step / (4 * w.width)) * eased(double(p.size() - 1 - i) * step / (6 * w.width));
    const double len = std::max(1e-9, apart(was[i - 1], was[i + 1])), dx = (was[i + 1].x - was[i - 1].x) / len, dz = (was[i + 1].z - was[i - 1].z) / len;
    double off = 0;
    for (int k = 0; k < 3; ++k) off += std::sin(wave[k] * s + phase[k]);
    off *= .12 * w.width * end * freedom(was[i].x, was[i].z);
    p[i] = {was[i].x - dz * off, was[i].z + dx * off};
  }
  std::vector<Loop> cut;
  for (int turn = 0; turn < w.steps; ++turn) {
    if (length_of(p) >= first * w.sinuosity) break;
    // Averaged over three points, or the spacing of the points would show.
    const std::vector<double> raw = bends(p, w.width);
    std::vector<double> k(raw.size(), 0);
    for (size_t i = 1; i + 1 < k.size(); ++i) k[i] = .25 * raw[i - 1] + .5 * raw[i] + .25 * raw[i + 1];
    const double fade = std::exp(-step / (1.6 * w.width));
    double sum = 0, weight = 0;
    was = p;
    for (size_t i = 1; i + 1 < p.size(); ++i) {
      sum = sum * fade + k[i - 1], weight = weight * fade + 1;
      const double end = eased(double(i) * step / (4 * w.width)) * eased(double(p.size() - 1 - i) * step / (6 * w.width));
      const double rate = -k[i] + 2.5 * sum / weight, free = end * freedom(was[i].x, was[i].z);
      // Banks give way unevenly, which starts new bends behind those that have
      // travelled on.
      double uneven_banks = 0;
      for (int j = 0; j < 3; ++j) uneven_banks += std::sin(wave[j] * double(i) * step + phase[j] + turn * (.011 + .007 * j));
      const double move = clamp((-rate * .12 + .006 * uneven_banks) * w.width * free, -.2 * step, .2 * step);
      const double len = std::max(1e-9, apart(was[i - 1], was[i + 1])), dx = (was[i + 1].x - was[i - 1].x) / len, dz = (was[i + 1].z - was[i - 1].z) / len;
      const Vec2 mid = between(was[i - 1], was[i + 1], .5);
      p[i] = between({was[i].x - dz * move, was[i].z + dx * move}, mid, .02);
    }
    if (uneven(p, step)) p = respaced(p, step);
    // Where two reaches meet, the river takes the short way.
    const int least = int(std::ceil(7 * w.width / step));
    const Squares squares(p, w.width);
    int from = -1, to = -1;
    std::vector<Vec2> kept;
    for (int i = 0; i < int(p.size()); ++i) {
      kept.push_back(p[size_t(i)]);
      from = i, to = -1;
      squares.near(p[size_t(i)], [&](int j) {
        if (j > to && j - i >= least && apart(p[size_t(i)], p[size_t(j)]) < w.width) to = j;
      });
      if (to < 0) continue;
      cut.push_back({std::vector<Vec2>(p.begin() + from, p.begin() + to + 1), double(turn)});
      i = to - 1;
    }
    if (kept.size() < p.size()) p = respaced(kept, step);
  }
  p = respaced(p, step);
  // A loop the river or a younger loop has crossed since is gone, and so are
  // the oldest; silt has plugged the ends of the others.
  const int last = cut.empty() ? 1 : std::max(1, w.steps);
  const Squares river(p, w.width);
  std::vector<Loop> stay;
  for (size_t i = cut.size(); i-- > 0;) {
    Loop& loop = cut[i];
    loop.age = 1 - loop.age / last;
    if (loop.age > .7) continue;
    std::vector<Vec2> part;
    for (Vec2 q : loop.line) {
      double close = 1e9;
      for (Vec2 r : p) close = std::min(close, apart(q, r));
      if (close > 1.6 * w.width) part.push_back(q);
      else if (!part.empty() && length_of(part) > 3 * w.width) break;
      else part.clear();
    }
    if (part.size() < 3 || length_of(part) < 3 * w.width) continue;
    bool crossed = false;
    for (const Loop& other : stay)
      for (Vec2 a : other.line)
        for (Vec2 b : part) crossed |= apart(a, b) < 1.5 * w.width;
    if (!crossed) stay.push_back({part, loop.age});
  }
  loops.insert(loops.end(), stay.begin(), stay.end());
  return out;
}

std::vector<double> water_levels(const std::vector<double>& ground, double mouth) {
  const size_t n = ground.size();
  std::vector<double> run(n), out(n);
  double low = 1e30;
  for (size_t i = 0; i < n; ++i) run[i] = low = std::max(mouth, std::min(low, ground[i]));
  // The mean over the stretch ahead still never rises.
  const size_t ahead = std::max<size_t>(2, n / 24);
  std::vector<double> sum(n + 1, 0);
  for (size_t i = 0; i < n; ++i) sum[i + 1] = sum[i] + run[i];
  for (size_t i = 0; i < n; ++i) {
    const size_t to = std::min(n, i + ahead);
    out[i] = (sum[to] - sum[i] + double(i + ahead - to) * run[n - 1]) / double(ahead);
  }
  return out;
}

int cut_channels(std::vector<float>& h, int n, const std::vector<Bed>& beds, const std::vector<uint8_t>& kept) {
  struct Cell {
    float near = 1e9f;       // metres beyond the bank; below 0 in the channel
    float across = 0;        // -1..1 in the channel, towards the outer bank of a bend
    float bend = 0, level = 0, depth = 0, half = 1, flood = 0;
    double weight = 0, sum = 0;
  };
  std::vector<Cell> cells(h.size());
  for (const Bed& c : beds) {
    const double mean = [&] {
      double s = 0;
      for (double w : c.wide) s += w;
      return s / double(c.wide.size());
    }();
    const std::vector<double> k = bends(c.line, mean);
    for (size_t i = 1; i < c.line.size(); ++i) {
      const Vec2 a = c.line[i - 1], b = c.line[i];
      const double dx = b.x - a.x, dz = b.z - a.z, len2 = dx * dx + dz * dz;
      if (len2 <= 0) continue;
      const double reach = std::max(c.wide[i - 1], c.wide[i]) / 2 + c.flood + 2 * c.depth + 2;
      for (int z = std::max(0, int(std::min(a.z, b.z) - reach)); z <= std::min(n - 1, int(std::max(a.z, b.z) + reach) + 1); ++z)
        for (int x = std::max(0, int(std::min(a.x, b.x) - reach)); x <= std::min(n - 1, int(std::max(a.x, b.x) + reach) + 1); ++x) {
          const double t = clamp(((x - a.x) * dx + (z - a.z) * dz) / len2, 0, 1);
          const double px = x - a.x - dx * t, pz = z - a.z - dz * t, d = std::hypot(px, pz);
          const double half = .5 * (c.wide[i - 1] + (c.wide[i] - c.wide[i - 1]) * t), beyond = d - half;
          if (beyond > c.flood + 2 * c.depth) continue;
          Cell& e = cells[size_t(z) * n + x];
          const double level = c.level[i - 1] + (c.level[i] - c.level[i - 1]) * t, w = std::pow(1 / (std::max(0., beyond) + .5), 3);
          e.weight += w, e.sum += w * level;
          if (beyond >= e.near) continue;
          const double bend = clamp((k[i - 1] + (k[i] - k[i - 1]) * t) * 2.5, -1, 1), side = dx * pz - dz * px;
          e.near = float(beyond), e.half = float(half), e.level = float(level), e.depth = float(c.depth), e.flood = float(c.flood);
          // The outer bank lies away from the side the river bends to.
          e.bend = float(std::fabs(bend)), e.across = float(clamp(d / std::max(.1, half), 0, 1.5) * (side * bend > 0 ? -1 : 1));
        }
    }
  }
  int changed = 0;
  for (size_t i = 0; i < h.size(); ++i) {
    const Cell& e = cells[i];
    if (e.near > 1e8f) continue;
    const double deep = e.depth, brim = .12 * deep + .1;
    double y;
    if (e.near < 0) {
      // Flat in the middle; the deepest line moves to the outer bank.
      const double u = e.across, t = std::fabs(u), skew = e.bend * u;
      const double bank = 1 - eased((t - (skew > 0 ? .8 : .8 - .5 * e.bend)) / (skew > 0 ? .2 : .2 + .5 * e.bend));
      y = e.level + brim - (deep * (1 + .45 * skew) + brim) * bank;
    } else {
      // The plain rises a little from the bank and joins the land. Between
      // reaches that stand at different heights it slopes from one to the other.
      const double plain = e.sum / e.weight + brim + .012 * e.near;
      const double out = eased(e.near / std::max(1e-6, double(e.flood) + 2 * deep));
      y = plain + (h[i] - plain) * out;
      if (h[i] < plain && e.near < 2 * e.half) y = std::max(y, plain - .25 * std::max(0., double(e.near) - 1.5));  // the bank holds the water in
    }
    if (kept[i]) y = std::min(y, double(h[i]));
    changed += std::fabs(y - h[i]) > 1e-4;
    h[i] = float(y);
  }
  return changed;
}

}  // namespace tessera::terrain
