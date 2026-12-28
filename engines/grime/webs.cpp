// Webs: threads between points that are held by the place, by bodies or by
// other threads. A thread pulls only when it is taut; drawn out too far it
// parts, and what is left of it springs back and hangs.
#include "grime.hpp"

namespace tessera::grime {
namespace {
constexpr size_t kMost = 160000;  // lines of all webs together
constexpr size_t kMostFine = 900000;
constexpr int kRounds = 10;
constexpr int kStuck = 220;       // nodes that stick to one body at the most
constexpr int kSpare = 56;        // pieces kept back in each web, for threads that are parted in two where someone walks into them
constexpr double kSlim = .62;     // a body that walks upright is slimmer than the post that keeps it out of walls

V3 any_way(Rng& r) {
  const double y = 2 * r() - 1, a = r() * 2 * M_PI, l = std::sqrt(std::max(0., 1 - y * y));
  return {l * std::cos(a), y, l * std::sin(a)};
}
}  // namespace

int Webs::node(Web& w, V3 p, const Hold* h) const {
  Node n;
  n.p = n.was = p;
  if (h) n.hold = int(w.holds.size()), w.holds.push_back(*h);
  w.nodes.push_back(n);
  return int(w.nodes.size()) - 1;
}

// From one node to another in some parts, hanging a little; its nodes are the last ones.
void Webs::thread(Web& w, int a, int b, int parts, double sag, double r) const {
  const V3 from = w.nodes[size_t(a)].p, to = w.nodes[size_t(b)].p;
  const double far = len(to - from), level = std::hypot(to.x - from.x, to.z - from.z);
  int last = a;
  for (int k = 1; k <= parts; ++k) {
    const double t = double(k) / parts;
    // As deep as a chain of that length hangs.
    const V3 p = from * (1 - t) + to * t + V3{0, -4 * t * (1 - t) * std::sqrt(.375 * sag) * level, 0};
    const int now = k == parts ? b : node(w, p);
    w.lines.push_back({last, now, far * (1 + sag) / parts, r});
    last = now;
  }
}

void Webs::spare(Web& w) const {
  for (int k = 0; k < kSpare; ++k) w.lines.push_back({0, 0, 0, 0, true});
}

// Whoever walks upright into a thread takes it along: it sticks to them where
// it met them, between its ends, and is drawn out from there.
void Webs::catch_on(Web& w, const Around& around, const Around::Thing& t, const Solid& shape, double dt, double now, int& stuck) const {
  size_t free = w.lines.size() - size_t(kSpare);
  const auto next = [&] {
    while (free < w.lines.size() && w.lines[free].a != w.lines[free].b) ++free;
    return free < w.lines.size();
  };
  const double wide = shape.half.x * .85, low = shape.p.y - shape.half.y - shape.half.x * .6, high = shape.p.y + shape.half.y + shape.half.x * .6;
  for (const double back : {.5, 0.}) {
    const V3 by = V3{t.velocity.x, 0, t.velocity.z} * (dt * back), axis = shape.p - by;
    for (size_t k = 0, n = w.lines.size(); k < n && stuck < kStuck; ++k) {
      if (w.lines[k].cut) continue;
      const V3 a = w.nodes[size_t(w.lines[k].a)].p, b = w.nodes[size_t(w.lines[k].b)].p;
      const double dx = b.x - a.x, dz = b.z - a.z, d2 = dx * dx + dz * dz, s = d2 > 1e-12 ? clamp(((axis.x - a.x) * dx + (axis.z - a.z) * dz) / d2, 0, 1) : .5;
      const V3 p = a * (1 - s) + b * s, off{p.x - axis.x, 0, p.z - axis.z};
      if (dot(off, off) > wide * wide || p.y < low || p.y > high || s < .06 || s > .94) continue;
      if (!next()) return;
      const uint32_t h = (uint32_t(k) * 2654435761u + uint32_t(w.id) * 40503u) >> 12;
      const double far = len(off);
      // On the side that goes ahead.
      const V3 out = far > .02 ? off * (1 / far) : len(by) > 1e-6 ? unit(by) : V3{1, 0, 0};
      const V3 at = V3{shape.p.x, p.y, shape.p.z} + out * (shape.half.x * (p.y > high - .3 * (high - low) ? .8 : 1));
      Hold on = hold_at(around, t.id, at);
      on.until = now + 9 + h % 31;
      const int m = node(w, at, &on);
      const Line was = w.lines[k];
      w.lines[k].b = m, w.lines[k].rest = was.rest * s;
      w.lines[free] = {m, was.b, was.rest * (1 - s), was.r, false}, ++stuck;
    }
  }
}

void Webs::finish(Web& w) const {
  w.lo = {1e30, 1e30, 1e30}, w.hi = {-1e30, -1e30, -1e30};
  for (const Node& n : w.nodes) {
    w.lo = {std::min(w.lo.x, n.p.x), std::min(w.lo.y, n.p.y), std::min(w.lo.z, n.p.z)};
    w.hi = {std::max(w.hi.x, n.p.x), std::max(w.hi.y, n.p.y), std::max(w.hi.z, n.p.z)};
  }
}

// Fine threads all through it, each from one of its lines to another not far off.
void Webs::fill(Web& w, double dense, double span, Rng& r) const {
  const int n = int(w.lines.size()), want = int(dense * n);
  if (n < 4) return;
  size_t all = size_t(want);
  for (const Web& o : webs_) all += o.fines.size();
  if (all > kMostFine) throw Error("too many fine threads: 900000 at most");
  const auto on = [&](int l, double s) { return w.nodes[size_t(w.lines[size_t(l)].a)].p * (1 - s) + w.nodes[size_t(w.lines[size_t(l)].b)].p * s; };
  for (int k = 0; k < want; ++k) {
    Fine f, best;
    f.a = std::min(n - 1, int(r() * n)), f.s = r();
    const V3 p = on(f.a, f.s);
    const double like = span * (.05 + .45 * r() * r());
    double off = 1e30;
    for (int i = 0; i < 6; ++i) {
      f.b = std::clamp(f.a + int((r() - .5) * 120), 0, n - 1), f.t = r();
      const double d = len(on(f.b, f.t) - p), miss = std::fabs(std::log(std::max(1e-6, d) / like));
      if (f.b != f.a && d > span * .01 && miss < off) off = miss, best = f, best.rest = d;
    }
    if (off > 1.6) continue;
    // Most are nearly straight, some hang far through.
    const double slack = r();
    best.r = w.lines[size_t(best.a)].r * (.22 + .3 * r()), best.rest *= 1.004 + .10 * slack * slack * slack + .02 * w.old;
    w.fines.push_back(best);
  }
}

size_t Webs::lines() const {
  size_t n = 0;
  for (const Web& o : webs_) n += o.lines.size() - (o.of ? 0 : size_t(kSpare));
  return n;
}

Json Webs::corner(Context& ctx, Around& around, V3 at, double reach, double old, Rng& r, double thick, double gale, double dense) {
  // What is near by to every side.
  struct Hit { V3 p, n; double d; };
  std::vector<Hit> hits;
  for (int k = 0; k < 60; ++k) {
    const V3 way = any_way(r);
    Hit h;
    h.d = around.ray(ctx, at, way, reach, &h.n);
    if (std::isfinite(h.d) && h.d > 1e-3) h.p = at + way * h.d, hits.push_back(h);
  }
  // It takes sides that face apart to hang a web between them.
  double apart = 1;
  for (const Hit& a : hits)
    for (const Hit& b : hits) apart = std::min(apart, dot(a.n, b.n));
  Json out = Json::object();
  if (hits.size() < 5 || apart > .7) return out;
  Web w;
  w.id = next_, w.old = old, w.strength = .5 - .25 * old, w.gale = gale;
  // Threads that hold it: each to another place, none beside another.
  std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.d < b.d; });
  std::vector<Hit> ends;
  const size_t want = 6 + size_t(r() * 5);
  // Most of them up on what stands, few on what lies.
  size_t low = 0;
  for (double gap = reach * .45; gap > reach * .08 && ends.size() < want; gap *= .7)
    for (const Hit& h : hits) {
      if (ends.size() >= want) break;
      bool clear = h.n.y < .7 || low < want / 3;
      for (const Hit& e : ends) clear = clear && len(e.p - h.p) > gap;
      if (clear) ends.push_back(h), low += h.n.y >= .7;
    }
  if (ends.size() < 3) return out;
  V3 mid = at * .6;
  for (const Hit& e : ends) mid = mid + e.p * (.4 / double(ends.size()));
  // Round the line from the middle of the ends to the open.
  V3 axis;
  for (const Hit& e : ends) axis = axis + e.n;
  axis = len(axis) > 1e-6 ? unit(axis) : V3{0, 1, 0};
  const V3 u = unit(cross(axis, std::fabs(axis.y) < .9 ? V3{0, 1, 0} : V3{1, 0, 0})), v = cross(axis, u);
  std::sort(ends.begin(), ends.end(), [&](const Hit& a, const Hit& b) { return std::atan2(dot(a.p - mid, v), dot(a.p - mid, u)) < std::atan2(dot(b.p - mid, v), dot(b.p - mid, u)); });
  const int hub = node(w, mid), rings = 4 + int(r() * 4);
  std::vector<std::vector<int>> spokes;
  for (const Hit& e : ends) {
    Hold h;
    h.at = e.p;
    const int end = node(w, e.p, &h), first = int(w.nodes.size());
    thread(w, hub, end, rings, .015 + .07 * old * r(), thick * (1 + .8 * r()));
    std::vector<int> s;
    for (int k = 0; k < rings - 1; ++k) s.push_back(first + k);
    s.push_back(end), spokes.push_back(std::move(s));
  }
  // Threads across, irregular and torn with age, some of them doubled aslant.
  for (size_t s = 0; s < spokes.size(); ++s) {
    const auto &a = spokes[s], &b = spokes[(s + 1) % spokes.size()];
    for (int k = 0; k + 1 < rings; ++k) {
      if (r() < .18 + .25 * old) continue;
      const int to = std::clamp(k + int(r() * 3) - 1, 0, rings - 2);
      thread(w, a[size_t(k)], b[size_t(to)], 2, .03 + .15 * old * r(), thick * (.5 + .4 * r()));
      if (r() < .5) thread(w, a[size_t(k)], b[size_t(std::clamp(to + 1, 0, rings - 2))], 2, .03 + .16 * old * r(), thick * (.4 + .4 * r()));
    }
    // From the frame straight down to the ground, and ends that hang loose.
    if (r() < .5) {
      const int from = a[size_t(rings / 2)];
      const V3 p = w.nodes[size_t(from)].p;
      const double d = around.ray(ctx, p, {0, -1, 0}, reach * 1.6);
      if (std::isfinite(d) && d > .05) {
        Hold h;
        h.at = p + V3{0, -d, 0};
        thread(w, from, node(w, h.at, &h), 3, .005, thick * .7);
      } else thread(w, from, node(w, p + V3{(r() - .5) * .05, -reach * (.1 + .25 * r()), 0}), 3, 0, thick * .8);
    }
  }
  lift(ctx, w), finish(w);
  if (lines() + w.lines.size() > kMost) throw Error("too many threads: 160000 at most");
  fill(w, dense, reach, r);
  const int spun = int(w.lines.size());
  spare(w);
  out["id"] = w.id, out["lines"] = spun, out["fine"] = int(w.fines.size());
  webs_.push_back(std::move(w)), ++next_, ++version;
  return out;
}

Json Webs::add(Context& ctx, Around& around, const Json& a) {
  Rng r(uint32_t(a.integer("seed", next_ * 97 + 5)));
  const double old = number(a, "old", .2, 0, 1), gale = number(a, "gale", 7, .1, 200), dense = number(a, "dense", 0, 0, 40);
  if (!a.has("of")) {
    if (!a.has("at")) throw Error("a web needs a place `at`, or the body it holds as `of`");
    const V3 at = triple(a.get("at"), "at");
    const double reach = number(a, "reach", 1.5, .05, 100), thick = number(a, "thick", .0002 + .0001 * reach, 1e-5, 1);
    Json out = corner(ctx, around, at, reach, old, r, thick, gale, dense);
    if (!out.has("id")) out["id"] = 0, out["lines"] = 0, out["fine"] = 0;
    return out;
  }
  // Moorings: from one place around it, a fan of threads to places on the body, with threads across.
  const Around::Thing* t = around.find(a.integer("of", 0));
  if (!t) throw Error("no body " + std::to_string(a.integer("of", 0)));
  const Solid& s = t->solid;
  const double size = s.boundRadius() * 2, reach = number(a, "reach", size, .05, 1000), thick = number(a, "thick", .0002 + .0001 * size, 1e-5, 1), rise = number(a, "rise", .3, -1, 1);
  const int count = a.integer("count", 12), over = a.integer("over", 3);
  if (count < 0 || count > 400 || over < 0 || over > 200) throw Error("count and over must be 0..400 and 0..200");
  Web w;
  w.id = next_, w.of = t->id, w.old = old, w.gale = gale, w.strength = number(a, "strength", .3, .01, 10), w.moored = !t->pinned;
  int joints = 0;
  w.moored = w.moored || around.joints(t->id, joints);
  const V3 half = (s.most() - s.least()) * .5;
  // A place on its skin that is met from outside, going in to a point within it.
  const auto skin = [&](V3 from, V3 in, V3& p, V3& n) {
    const V3 way = in - from;
    const double d = tessera::ray(s, from, unit(way), &n);
    if (!std::isfinite(d) || d <= 0) return false;
    return p = from + unit(way) * (d + size * .012), true;
  };
  const auto within = [&] {
    // Along its longest axis for the most part.
    const V3 h = s.half, k{h.x >= h.y && h.x >= h.z ? .85 : .2, h.y > h.x && h.y >= h.z ? .85 : .2, h.z > h.x && h.z > h.y ? .85 : .2};
    return s.p + s.q.rotate({h.x * k.x * (2 * r() - 1), h.y * k.y * (2 * r() - 1), h.z * k.z * (2 * r() - 1)});
  };
  int fans = 0, loose = 0;
  for (int i = 0; i < count; ++i) {
    V3 p, n, there;
    const V3 in = within(), side = any_way(r);
    if (!skin(in + side * size, in, p, n)) continue;
    double best = INFINITY;
    for (int k = 0; k < 6 && !std::isfinite(best); ++k) {
      const V3 way = unit(unit(p - in) + any_way(r) * .75 + V3{0, rise, 0});
      const double d = around.ray(ctx, p + way * size * .03, way, reach);
      if (std::isfinite(d) && d > size * .04) best = d, there = p + way * (d + size * .03);
    }
    const Hold on = hold_at(around, t->id, p);
    if (!std::isfinite(best)) {
      // Torn long ago: it hangs from the skin.
      if (r() < .4) thread(w, node(w, p, &on), node(w, p + V3{(r() - .5) * size * .02, -size * (.05 + .16 * r()), 0}), 5, 0, thick), ++loose;
      continue;
    }
    ++fans;
    Hold h;
    h.at = there;
    const int far = node(w, there, &h), threads = 3 + int(r() * 6), parts = std::clamp(int(best / (size * .05)), 5, 11);
    std::vector<int> firsts;
    for (int k = 0; k < threads; ++k) {
      V3 q = p, m;
      if (k && !skin(there, in + any_way(r) * size * .13, q, m)) continue;
      const Hold here = hold_at(around, t->id, q);
      const int end = node(w, q, &here);
      firsts.push_back(int(w.nodes.size()));
      thread(w, far, end, parts, .01 + .12 * r() * r(), thick * (.35 + 1.1 * r() * r()));
    }
    for (size_t k = 0; k + 1 < firsts.size(); ++k)
      for (int j = 1; j < parts - 1; ++j)
        if (r() < .45) thread(w, firsts[k] + j, firsts[k + 1] + std::clamp(j + int(r() * 3) - 1, 0, parts - 2), 2, .04 + .16 * r(), thick * .35);
  }
  // Threads that lie over its skin.
  for (int i = 0; i < over; ++i) {
    const V3 from = within(), to = within(), a0 = any_way(r), a1 = unit(a0 + any_way(r) * .9);
    int last = -1;
    for (int k = 0; k <= 7; ++k) {
      const double u = k / 7.;
      const V3 in = from * (1 - u) + to * u;
      V3 p, n;
      if (!skin(in + unit(a0 * (1 - u) + a1 * u) * size, in, p, n)) { last = -1; continue; }
      p = p + n * (size * .022);
      const Hold h = hold_at(around, t->id, p);
      const int now = node(w, p, &h);
      if (last >= 0) w.lines.push_back({last, now, len(w.nodes[size_t(last)].p - p) * 1.02, thick * .8});
      last = now;
    }
  }
  lift(ctx, w), finish(w);
  if (!w.lines.empty()) fill(w, dense, size * .5, r);
  if (lines() + w.lines.size() > kMost) throw Error("too many threads: 160000 at most");
  Json out = Json::object();
  out["id"] = w.lines.empty() ? 0 : w.id, out["lines"] = int(w.lines.size()), out["moorings"] = fans, out["loose"] = loose, out["fine"] = int(w.fines.size());
  if (!w.lines.empty()) webs_.push_back(std::move(w)), ++next_, ++version;
  return out;
}

int Webs::remove(int id) {
  const size_t had = webs_.size();
  std::erase_if(webs_, [&](const Web& w) { return !id || w.id == id; });
  if (had != webs_.size()) ++version;
  return int(had - webs_.size());
}

// None of it is under the ground.
void Webs::lift(const Context& ctx, Web& w) const {
  for (Node& n : w.nodes)
    if (n.hold < 0 && n.p.x >= 0 && n.p.z >= 0 && n.p.x <= ctx.n - 1 && n.p.z <= ctx.n - 1)
      if (const double g = ctx.height(n.p.x, n.p.z); n.p.y < g) n.p.y = g, n.was = n.p;
}

namespace {
// One thread bears more than another; an old one, brittle and heavy with dust, the least.
double bears(double gale, double old, size_t line) {
  uint32_t h = uint32_t(line) * 2654435761u;
  h = (h ^ (h >> 15)) * 2246822519u;
  return gale * (1 - .55 * old) * (.7 + .9 * double((h >> 8) & 0xffff) / 65536);
}
}  // namespace

void Webs::step(const Context& ctx, const Around& around, const Draught& air, const V3* focus, double whole, double now, std::vector<Snap>& snaps) {
  // The bodies that stir, once for all webs.
  std::vector<std::pair<const Around::Thing*, std::pair<V3, V3>>> movers;
  for (const Around::Thing& t : around.things())
    if (t.stirs()) movers.push_back({&t, {t.solid.least(), t.solid.most()}});
  std::map<int, int> stuck;  // how many nodes hang on whom
  for (Web& w : webs_) {
    const auto meets = [&](const std::pair<V3, V3>& b) { return b.first.x < w.hi.x && b.second.x > w.lo.x && b.first.y < w.hi.y && b.second.y > w.lo.y && b.first.z < w.hi.z && b.second.z > w.lo.z; };
    std::vector<std::pair<const Around::Thing*, std::pair<V3, V3>>> by;
    for (const auto& m : movers)
      if (m.first->id != w.of && meets(m.second)) by.push_back(m);
    // Whoever has some of it hanging on them is at it, though they stand still.
    for (const Node& n : w.nodes) {
      if (n.hold < 0 || w.holds[size_t(n.hold)].until < 0) continue;
      const int who = w.holds[size_t(n.hold)].body;
      ++stuck[who];
      if (std::none_of(by.begin(), by.end(), [&](const auto& m) { return m.first->id == who; }))
        if (const Around::Thing* t = around.find(who)) by.push_back({t, {t->solid.least(), t->solid.most()}});
    }
    std::vector<Solid> shapes;
    for (const auto& [t, box] : by) {
      shapes.push_back(t->solid);
      if (t->upright) shapes.back().half.x *= kSlim, shapes.back().half.z *= kSlim;
    }
    // It is so light that the least breath stirs it.
    const V3 middle = (w.lo + w.hi) * .5;
    static const Draught calm{Context{}};
    const double off = focus ? std::max(0., len(middle - *focus) - len(w.hi - w.lo) / 2) : 0;
    const bool seen = off < 24;
    const Draught stir = seen ? air.about(w.lo, w.hi, w.of) : calm;
    const V3 wind = seen ? air.wind(middle) : V3{};
    const bool blown = len(wind) > .1 || stir.stirred();
    if (!w.moored && by.empty() && !blown && w.quiet > 1.5) continue;
    // A great web that nobody is in takes every other step, twice as long.
    const bool slow = by.empty() && w.lines.size() > 60 && w.age > .5;
    if (slow && w.owed < whole * (off > 50 ? 2.5 : .5)) {  // and one far off every fourth
      w.owed += whole;
      continue;
    }
    const double dt = whole + w.owed;
    w.owed = 0;
    for (size_t m = 0; m < by.size(); ++m)
      if (by[m].first->upright && !w.of) catch_on(w, around, *by[m].first, shapes[m], dt, now, stuck[by[m].first->id]);
    // Where its ends are now.
    double pulled = 0;
    for (Node& n : w.nodes) {
      if (n.hold < 0) continue;
      Hold& h = w.holds[size_t(n.hold)];
      V3 p;
      if ((h.until >= 0 && now > h.until) || !held(around, h, p)) {
        n.hold = -1;
        continue;
      }
      pulled = std::max(pulled, len(p - n.p)), n.p = p;
    }
    // What hardly pulls is let go for a while: a web follows a slow giant well enough so.
    if (pulled < (w.hi.y - w.lo.y) * 2e-4 && by.empty() && !blown && w.quiet > 1.5) continue;
    w.quiet = pulled > 1e-3 || blown || !by.empty() ? 0 : w.quiet + dt;
    w.stirred = true, w.age += dt;
    const double keep = std::exp(-2.2 * dt);
    const double takes = 1 - std::exp(-5 * dt);  // how soon it goes as fast as the air
    std::vector<V3> flow(blown ? w.nodes.size() : 0);
    for (size_t i = 0; i < flow.size(); ++i) {
      const V3 p = w.nodes[i].p;
      // It comes in puffs, each part of the web at another time.
      const double t = now * 1.7, puff = .75 + .45 * std::sin(t + p.x * 1.3 + p.y * .7) * std::sin(t * .37 + p.z * .9) + .2 * std::sin(t * 2.9 + p.y * 3.1 + p.z * 2.3);
      flow[i] = wind * puff + V3{0, .25 * len(wind) * std::sin(t * 2.1 + p.x * 2.1 + p.z), 0} + stir.wakes(p);
    }
    for (size_t i = 0; i < w.nodes.size(); ++i) {
      Node& n = w.nodes[i];
      if (n.hold >= 0) continue;
      V3 go = (n.p - n.was) * keep;
      if (blown) go = go + (flow[i] * dt - go) * takes;
      // Silk is light: the air lets it move no faster than this.
      if (const double l = len(go), most = 6 * dt; l > most) go = go * (most / l);
      n.was = n.p, n.p = n.p + go + V3{0, -4 * std::min(dt * dt, .02), 0};
    }
    const int rounds = !by.empty() ? kRounds : off > 24 ? kRounds / 4 + 1 : kRounds / 2 + 1;  // far off nobody sees how well it is worked
    for (int round = 0; round < rounds; ++round) {
      for (size_t k = 0; k < w.lines.size(); ++k) {
        const Line& l = w.lines[round & 1 ? w.lines.size() - 1 - k : k];
        if (l.cut) continue;
        Node &a = w.nodes[size_t(l.a)], &b = w.nodes[size_t(l.b)];
        const V3 by = b.p - a.p;
        const double d2 = dot(by, by);
        if (d2 <= l.rest * l.rest) continue;
        const double fa = a.hold < 0, fb = b.hold < 0, d = std::sqrt(d2);
        if (fa + fb == 0) continue;
        const V3 move = by * ((d - l.rest) / d / (fa + fb));
        a.p = a.p + move * fa, b.p = b.p - move * fb;
      }
      if (!by.empty() && round % 3 == 2)
        for (Node& n : w.nodes) {
          if (n.hold >= 0) continue;
          for (size_t m = 0; m < by.size(); ++m)
            if (const auto& box = by[m].second; n.p.x > box.first.x && n.p.x < box.second.x && n.p.y > box.first.y && n.p.y < box.second.y && n.p.z > box.first.z && n.p.z < box.second.z && leave(shapes[m], n.p, .005)) n.touch = by[m].first->id;
        }
    }
    lift(ctx, w);
    // Silk is sticky: much of what someone walks into stays on them, and goes
    // with them until it is drawn off the rest of the web.
    for (size_t i = 0; i < w.nodes.size() && !by.empty(); ++i) {
      Node& n = w.nodes[i];
      if (n.hold >= 0 || !n.touch) continue;
      const Around::Thing* t = around.find(n.touch);
      const uint32_t h = (uint32_t(i) * 2654435761u + uint32_t(w.id) * 40503u) >> 12;
      if (!t || !t->upright || h % 100 > 62 || stuck[t->id] >= kStuck) continue;
      Hold on = hold_at(around, t->id, n.p);
      on.until = now + 18 + h % 23;
      n.hold = int(w.holds.size()), w.holds.push_back(on), ++stuck[t->id];
    }
    // What is drawn out too far parts.
    std::vector<int> ends;
    const bool airs = blown && by.empty() && pulled < 1e-3;  // nothing but the air is at it
    for (Line& l : w.lines) {
      if (l.cut) continue;
      Node &a = w.nodes[size_t(l.a)], &b = w.nodes[size_t(l.b)];
      const double drawn = len(b.p - a.p);
      bool gone = false;
      if (blown && w.age > 2) {
        const V3 run = unit(b.p - a.p), v = (flow[size_t(l.a)] + flow[size_t(l.b)]) * .5;
        // Only what is tight between two points bears the load of the air; what hangs loose goes with it.
        gone = drawn > l.rest * .9 && len(v - run * dot(v, run)) > bears(w.gale, w.old, size_t(&l - w.lines.data()));
      }
      if (w.age < 2) l.rest = std::max(l.rest, drawn / (1 + .5 * w.strength));  // it is still being spun
      // Drawn slowly it gives; drawn fast it parts.
      if (drawn > l.rest * (1 + .3 * w.strength)) l.rest *= 1 + .03 * dt;
      if (!gone && (airs || drawn <= l.rest * (1 + w.strength))) continue;
      l.cut = true, ends.push_back(l.a), ends.push_back(l.b);
      const int who = a.touch ? a.touch : b.touch ? b.touch : a.hold >= 0 && w.holds[size_t(a.hold)].body ? w.holds[size_t(a.hold)].body : b.hold >= 0 ? w.holds[size_t(b.hold)].body : 0;
      snaps.push_back({(a.p + b.p) * .5, w.id, who});
      // It sticks to what tore it, for a time.
      for (Node* n : {&a, &b})
        if (n->hold < 0 && n->touch) {
          Hold h = hold_at(around, n->touch, n->p);
          h.until = now + 25;
          n->hold = int(w.holds.size()), w.holds.push_back(h);
        }
    }
    // What hangs loose now draws together from where it parted, as far as it is a single thread.
    if (!ends.empty()) {
      std::vector<int> count(w.nodes.size(), 0);
      for (const Line& l : w.lines)
        if (!l.cut) ++count[size_t(l.a)], ++count[size_t(l.b)];
      for (int round = 0; round < 3; ++round) {
        std::vector<int> on;
        for (Line& l : w.lines) {
          if (l.cut) continue;
          for (const auto& [from, to] : {std::pair{l.a, l.b}, std::pair{l.b, l.a}})
            if (count[size_t(from)] == (round ? 2 : 1) && w.nodes[size_t(from)].hold < 0 && std::find(ends.begin(), ends.end(), from) != ends.end()) {
              l.rest *= .75, on.push_back(to);
              break;
            }
        }
        ends.swap(on);
      }
    }
    for (Node& n : w.nodes) n.touch = 0;
    finish(w);
  }
}

void Webs::row(const Web& w, const Line& l, float* out) {
  const V3 a = w.nodes[size_t(l.a)].p, b = w.nodes[size_t(l.b)].p;
  const float r = l.cut ? 0.f : float(l.r);
  out[0] = float(a.x), out[1] = float(a.y), out[2] = float(a.z), out[3] = r, out[4] = float(b.x), out[5] = float(b.y), out[6] = float(b.z), out[7] = r, out[8] = float(.9 * w.old);
}

void Webs::rows(std::vector<float>& out, bool moored) const {
  for (const Web& w : webs_) {
    if ((w.of != 0) != moored) continue;
    size_t at = out.size();
    out.resize(at + w.lines.size() * kRow);
    for (const Line& l : w.lines) row(w, l, &out[at]), at += kRow;
  }
}

void Webs::fine(std::vector<float>& out, bool moored) const {
  size_t first = 0;
  for (const Web& w : webs_) {
    if ((w.of != 0) != moored) continue;
    for (const Fine& f : w.fines) out.insert(out.end(), {float(first + size_t(f.a)), float(f.s), float(first + size_t(f.b)), float(f.t), float(f.r), float(f.rest)});
    first += w.lines.size();
  }
}

void Webs::plan(std::vector<float>& out) const {
  size_t rows[2] = {0, 0}, fine[2] = {0, 0};
  for (const Web& w : webs_) {
    const int k = w.of != 0;
    out.insert(out.end(), {float(w.id), float(k), float(rows[k]), float(w.lines.size()), float(fine[k]), float(w.fines.size())});
    rows[k] += w.lines.size(), fine[k] += w.fines.size();
  }
}

void Webs::moved(std::vector<float>& threads, std::vector<float>& cobwebs, std::vector<float>& which, std::vector<float>& rows) const {
  size_t first[2] = {0, 0};
  for (const Web& w : webs_) {
    const int k = w.of != 0;
    if (w.stirred) {
      which.insert(which.end(), {float(k), float(first[k]), float(w.lines.size())});
      std::vector<float>& all = k ? threads : cobwebs;
      const size_t from = rows.size(), count = w.lines.size() * kRow;
      rows.resize(from + count);
      for (size_t i = 0; i < w.lines.size(); ++i) row(w, w.lines[i], &rows[from + i * kRow]);
      if ((first[k] + w.lines.size()) * kRow <= all.size()) std::copy(rows.begin() + std::ptrdiff_t(from), rows.end(), all.begin() + std::ptrdiff_t(first[k] * kRow));
    }
    first[k] += w.lines.size();
  }
}

void Webs::calm() {
  for (Web& w : webs_) w.stirred = false;
}

// Where fine threads are, two pieces for each.
void lay_fine(const std::vector<float>& rows, const std::vector<float>& fine, std::vector<float>& out) {
  for (size_t i = 0; i + kFine <= fine.size(); i += kFine) {
    const float *f = &fine[i], *la = &rows[size_t(f[0]) * kRow], *lb = &rows[size_t(f[2]) * kRow];
    const auto on = [](const float* l, double s) { return V3{l[0], l[1], l[2]} * (1 - s) + V3{l[4], l[5], l[6]} * s; };
    if (la[3] <= 0 && lb[3] <= 0) continue;
    V3 a = la[3] > 0 ? on(la, f[1]) : on(lb, f[3]), b = la[3] > 0 ? on(lb, f[3]) : on(la, f[1]);
    const double rest = f[5];
    double d = len(b - a);
    if (la[3] <= 0 || lb[3] <= 0 || d > rest * kGives) b = a + V3{0, -rest * .6, 0}, d = rest * .6;
    const V3 mid = (a + b) * .5 - V3{0, d > 1e-9 && rest > d && la[3] > 0 && lb[3] > 0 ? d * std::sqrt(.375 * (rest / d - 1)) : 0, 0};
    for (const auto& [p, q] : {std::pair{a, mid}, std::pair{mid, b}}) out.insert(out.end(), {float(p.x), float(p.y), float(p.z), f[4], float(q.x), float(q.y), float(q.z), f[4], la[8]});
  }
}

Json Webs::told() const {
  Json all = Json::array();
  for (const Web& w : webs_) {
    int cut = 0;
    int whole = 0;
    for (const Line& l : w.lines) whole += l.a != l.b, cut += l.cut && l.a != l.b;
    Json j = Json::object();
    j["id"] = w.id, j["of"] = w.of, j["lines"] = whole, j["torn"] = cut, j["fine"] = int(w.fines.size()), j["least"] = list(w.lo), j["most"] = list(w.hi);
    all.push(std::move(j));
  }
  return all;
}

Json Webs::save() const {
  Json s = Json::object(), all = Json::array();
  for (const Web& w : webs_) {
    Json j = Json::object();
    j["id"] = w.id, j["of"] = w.of, j["strength"] = w.strength, j["gale"] = w.gale, j["old"] = w.old, j["age"] = w.age, j["quiet"] = w.quiet, j["owed"] = w.owed, j["moored"] = w.moored;
    std::vector<double> n, h, l, t;
    for (const Fine& o : w.fines) t.insert(t.end(), {double(o.a), o.s, double(o.b), o.t, o.r, o.rest});
    for (const Node& o : w.nodes) n.insert(n.end(), {o.p.x, o.p.y, o.p.z, o.was.x, o.was.y, o.was.z, double(o.hold)});
    for (const Hold& o : w.holds) h.insert(h.end(), {double(o.body), double(o.joint), o.at.x, o.at.y, o.at.z, o.until});
    for (const Line& o : w.lines) l.insert(l.end(), {double(o.a), double(o.b), o.rest, o.r, double(o.cut)});
    j["nodes"] = Json::list(n), j["holds"] = Json::list(h), j["threads"] = Json::list(l), j["fine"] = Json::list(t);
    all.push(std::move(j));
  }
  s["webs"] = std::move(all), s["next"] = next_;
  return s;
}

void Webs::load(const Json& s) {
  clear();
  next_ = std::max(1, s.integer("next", 1)), ++version;
  for (const Json& j : s.get("webs").items()) {
    Web w;
    w.id = j.integer("id", 0), w.of = j.integer("of", 0), w.strength = j.num("strength", .3), w.gale = j.num("gale", 7), w.old = j.num("old", 0), w.age = j.num("age", 9), w.quiet = j.num("quiet", 0), w.owed = j.num("owed", 0), w.moored = j.flag("moored", false);
    const auto &n = j.get("nodes").items(), &h = j.get("holds").items(), &l = j.get("threads").items();
    for (size_t i = 0; i + 6 < n.size(); i += 7) {
      Node o;
      o.p = {n[i].number(), n[i + 1].number(), n[i + 2].number()}, o.was = {n[i + 3].number(), n[i + 4].number(), n[i + 5].number()}, o.hold = int(n[i + 6].number());
      w.nodes.push_back(o);
    }
    for (size_t i = 0; i + 5 < h.size(); i += 6) {
      Hold o;
      o.body = int(h[i].number()), o.joint = int(h[i + 1].number()), o.at = {h[i + 2].number(), h[i + 3].number(), h[i + 4].number()}, o.until = h[i + 5].number();
      w.holds.push_back(o);
    }
    for (size_t i = 0; i + 4 < l.size(); i += 5) {
      const Line o{int(l[i].number()), int(l[i + 1].number()), l[i + 2].number(), l[i + 3].number(), l[i + 4].number() != 0};
      if (o.a < 0 || o.b < 0 || size_t(o.a) >= w.nodes.size() || size_t(o.b) >= w.nodes.size()) throw Error("a web in the snapshot is broken");
      w.lines.push_back(o);
    }
    const auto& t = j.get("fine").items();
    for (size_t i = 0; i + 5 < t.size(); i += 6) {
      const Fine o{int(t[i].number()), int(t[i + 2].number()), t[i + 1].number(), t[i + 3].number(), t[i + 4].number(), t[i + 5].number()};
      if (o.a < 0 || o.b < 0 || size_t(o.a) >= w.lines.size() || size_t(o.b) >= w.lines.size()) throw Error("a web in the snapshot is broken");
      w.fines.push_back(o);
    }
    for (const Node& o : w.nodes)
      if (o.hold >= int(w.holds.size())) throw Error("a web in the snapshot is broken");
    finish(w), webs_.push_back(std::move(w));
  }
}

}  // namespace tessera::grime
