// Lays out the inside of a building and finds the ways through it.
#include "rooms.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <queue>

namespace tessera::settlement {

namespace {

constexpr double kBody = .22;   // half the width of who walks
constexpr double kCell = .2;    // grid the ways are found on
constexpr double kDoorW = .9, kDoorH = 2.05;
constexpr double kStairW = .9;

// What stands together: footprint against a wall or free, height, and the
// room that stays open in front.
struct Group {
  const char* id;
  double w, d, h, front;
  bool wall;
};
const Group kGroups[] = {
    {"bed", 1.6, 2.05, .85, .6, true},      {"cot", 1.0, 2.0, .8, .6, true},        {"wardrobe", 1.2, .55, 1.95, .6, true}, {"chest", .9, .45, .5, .4, true},
    {"bookcase", 1.1, .32, 1.9, .5, true},  {"cabinet", 1.2, .42, .82, .5, true},   {"sofa", 1.8, .8, .8, .5, true},        {"armchair", .8, .8, .8, .5, true},
    {"stove", .8, .62, .82, .7, true},      {"counter", 1.9, .6, .82, .75, true},   {"desk", 1.3, 1.3, .75, .3, true},      {"shelf", 1.4, .4, 1.8, .7, true},
    {"till", 2.2, 1.5, .8, .8, true},       {"bar", 3.0, 1.5, .8, .8, true},        {"barrel", .62, .62, .82, .3, true},    {"crate", .8, .7, .7, .3, true},
    {"sacks", .9, .6, .6, .3, true},        {"hay", 1.3, .9, .85, .4, true},        {"mailbox", 1.2, .22, 1.5, .5, true},   {"bench", 1.4, .42, .45, .4, true},
    {"plant", .45, .45, 1.1, .2, true},     {"dining", 1.6, 2.3, .75, .3, false},   {"supper", .8, 1.9, .75, .3, false},    {"display", 1.4, .8, .8, .4, false},
    {"workplace", 1.4, 1.5, .75, .2, false}, {"council", 2.4, 2.5, .75, .3, false}, {"millstone", 1.6, 1.6, 1.0, .5, false}};
const Group& group_of(const std::string& id) {
  for (const Group& g : kGroups)
    if (id == g.id) return g;
  throw Error("no furniture '" + id + "'");
}
// What each kind of room holds, the most needed first. Whatever finds no place stays out.
const std::map<std::string, std::vector<std::pair<const char*, int>>> kHolds = {
    {"living", {{"dining", 1}, {"stove", 1}, {"sofa", 1}, {"bookcase", 1}, {"cabinet", 1}, {"armchair", 1}, {"plant", 1}}},
    {"kitchen", {{"counter", 1}, {"stove", 1}, {"cabinet", 1}, {"supper", 1}, {"shelf", 1}, {"barrel", 1}}},
    {"bedroom", {{"bed", 1}, {"wardrobe", 1}, {"chest", 1}, {"cot", 1}, {"armchair", 1}}},
    {"parlour", {{"desk", 1}, {"bookcase", 2}, {"sofa", 1}, {"cot", 1}, {"cabinet", 1}, {"plant", 1}}},
    {"shop", {{"till", 1}, {"shelf", 3}, {"display", 2}, {"barrel", 1}, {"shelf", 2}}},
    {"store", {{"shelf", 2}, {"crate", 2}, {"barrel", 2}, {"sacks", 1}, {"crate", 2}}},
    {"taproom", {{"bar", 1}, {"stove", 1}, {"dining", 2}, {"supper", 2}, {"barrel", 2}, {"bench", 1}}},
    {"guestroom", {{"bed", 1}, {"cot", 1}, {"chest", 1}, {"desk", 1}, {"wardrobe", 1}}},
    {"nave", {{"cabinet", 1}}},
    {"vestry", {{"desk", 1}, {"cabinet", 1}, {"bookcase", 1}, {"bench", 1}}},
    {"barn", {{"hay", 4}, {"sacks", 2}, {"crate", 2}, {"barrel", 2}, {"hay", 3}}},
    {"millroom", {{"millstone", 1}, {"sacks", 3}, {"counter", 1}, {"crate", 2}, {"barrel", 1}}},
    {"lobby", {{"mailbox", 1}, {"bench", 2}, {"plant", 2}}},
    {"hallway", {{"bench", 1}, {"plant", 1}}},
    {"flat", {{"bed", 1}, {"cot", 1}, {"counter", 1}, {"stove", 1}, {"supper", 1}, {"wardrobe", 1}, {"sofa", 1}, {"bookcase", 1}}},
    {"reception", {{"bar", 1}, {"sofa", 2}, {"plant", 3}, {"bench", 1}}},
    {"office", {{"workplace", 12}, {"bookcase", 3}, {"cabinet", 2}, {"plant", 2}}},
    {"meeting", {{"council", 1}, {"cabinet", 1}, {"plant", 1}}}};

struct Uses {
  const char *front, *back[3], *upper, *above[3], *wing, *wing_above;
  int back_most;
};
Uses uses_of(const std::string& id) {
  if (id == "shop") return {"shop", {"store", "kitchen", "store"}, "living", {"bedroom", "bedroom", "bedroom"}, "store", "bedroom", 2};
  if (id == "inn") return {"taproom", {"kitchen", "store", "store"}, "parlour", {"guestroom", "guestroom", "guestroom"}, "guestroom", "guestroom", 3};
  if (id == "chapel") return {"nave", {"vestry", "vestry", "vestry"}, "nave", {"vestry", "vestry", "vestry"}, "vestry", "vestry", 0};
  if (id == "barn") return {"barn", {"barn", "barn", "barn"}, "barn", {"barn", "barn", "barn"}, "barn", "barn", 0};
  if (id == "mill") return {"millroom", {"store", "kitchen", "store"}, "living", {"bedroom", "bedroom", "bedroom"}, "store", "bedroom", 2};
  if (id == "apartment") return {"lobby", {"flat", "flat", "flat"}, "flat", {"flat", "flat", "flat"}, "flat", "flat", 3};
  if (id == "office") return {"reception", {"office", "meeting", "office"}, "office", {"meeting", "office", "meeting"}, "office", "office", 3};
  return {"living", {"kitchen", "bedroom", "store"}, "parlour", {"bedroom", "bedroom", "bedroom"}, "kitchen", "bedroom", 2};
}

struct Layout {
  const Site& b;
  const Kind& k;
  const Style& s;
  std::vector<Mass> masses;
  std::vector<Plan> plans;
  Interior in;
  uint32_t seed;
  std::vector<std::vector<Rect>> blocks, keep;  // by floor: what stands there, and what has to stay open
  int nx = 0, nz = 0;
  P3 start{};

  Layout(const Site& site, const Kind& kind, const Style& style) : b(site), k(kind), s(style), masses(masses_of(site)) {
    for (size_t i = 0; i < masses.size(); ++i) plans.push_back(plan_for_mass(k, s, masses, i));
    seed = 2166136261u;
    for (char c : b.type + b.style + b.shape) seed = (seed ^ uint8_t(c)) * 16777619u;
    for (double v : {b.w * 100, b.d * 100, double(b.floors), double(b.mirror)}) seed = (seed ^ uint32_t(std::lround(v))) * 16777619u;
    blocks.resize(size_t(b.floors)), keep.resize(size_t(b.floors));
    nx = int(b.w / kCell) + 1, nz = int(b.d / kCell) + 1;
  }

  Rect inner(const Mass& m) const { return {m.cx - m.w / 2 + kThick, m.cz - m.d / 2 + kThick, m.cx + m.w / 2 - kThick, m.cz + m.d / 2 - kThick}; }
  double floor_high(int f) const {
    if (f + 1 < b.floors) return floor_y(k, f + 1) - kSlab - floor_y(k, f);
    return plans[0].height - floor_y(k, f) - (raftered() ? 0 : .06);
  }
  bool raftered() const { return std::string(k.id) == "barn" || std::string(k.id) == "chapel"; }

  int add_room(const std::string& use, int wing, int f, Rect r) {
    in.rooms.push_back({use, wing, f, r, floor_y(k, f), floor_high(f), raftered()});
    return int(in.rooms.size()) - 1;
  }
  // Keeps the way through a hole open on both sides.
  void clear_way(const Gap& g) {
    const double deep = std::max(.8, g.kind == Gap::kFront ? g.w * (g.w > 1.5 ? .5 : 1) + .35 : 0);
    const double wide = g.w / 2 + (g.kind == Gap::kFront ? .12 : 0);
    keep[size_t(g.floor)].push_back(g.along_x ? Rect{g.at - wide, g.from - deep, g.at + wide, g.to + deep} : Rect{g.from - deep, g.at - wide, g.to + deep, g.at + wide});
  }
  void add_gap(Gap g) { in.gaps.push_back(g), clear_way(g); }

  // Where walls between rooms may meet a face without cutting a window.
  std::vector<double> seams(double middle, double size, bool blank) const {
    std::vector<double> out;
    const int n = blank ? std::max(2, int(size / .5)) : std::max(1, int(size / k.bay));
    for (int i = 1; i < n; ++i) out.push_back(middle - size / 2 + size * i / n);
    return out;
  }
  static double nearest(const std::vector<double>& all, double want) {
    double best = 1e9;
    for (double v : all)
      if (std::fabs(v - want) < std::fabs(best - want)) best = v;
    return best;
  }

  bool crosses_way(int f, const Rect& r) const {
    return std::any_of(keep[size_t(f)].begin(), keep[size_t(f)].end(), [&](const Rect& q) { return q.meets(r); });
  }

  // Cuts one strip of a wing into rooms side by side along x; returns them.
  std::vector<int> row(int wing, int f, Rect r, int parts, const std::vector<double>& at, const std::function<std::string(int)>& use) {
    std::vector<double> cuts;
    for (int i = 1; i < parts; ++i) {
      const double v = nearest(at, r.x0 + (r.x1 - r.x0) * i / parts);
      if (v < r.x0 + 1.9 || v > r.x1 - 1.9 || (cuts.size() && v < cuts.back() + 1.9)) continue;
      cuts.push_back(v);
    }
    std::vector<int> out;
    double x = r.x0;
    for (size_t i = 0; i <= cuts.size(); ++i) {
      const double to = i < cuts.size() ? cuts[i] - kPartition / 2 : r.x1;
      out.push_back(add_room(use(int(i)), wing, f, {x, r.z0, to, r.z1}));
      if (i < cuts.size()) x = cuts[i] + kPartition / 2;
    }
    return out;
  }

  // A doorway between two rooms that share a wall, clear of the stair; false when there is no room for one.
  bool join(int i, int j, double from, double to, bool along_x) {
    const Room &p = in.rooms[size_t(i)], &q = in.rooms[size_t(j)];
    const double lo = std::max(along_x ? p.r.x0 : p.r.z0, along_x ? q.r.x0 : q.r.z0) + .15 + kDoorW / 2, hi = std::min(along_x ? p.r.x1 : p.r.z1, along_x ? q.r.x1 : q.r.z1) - .15 - kDoorW / 2;
    if (hi < lo) return false;
    const double mid = (lo + hi) / 2;
    for (double off = 0; off <= (hi - lo) / 2 + 1e-9; off += .1)
      for (int side : {1, -1}) {
        Gap g{Gap::kInner, p.floor, along_x, mid + side * off, kDoorW, p.y, std::min(kDoorH, p.high - .1), from, to};
        Rect way = g.ground();
        (along_x ? way.z0 : way.x0) -= .8, (along_x ? way.z1 : way.x1) += .8;
        const auto& taken = blocks[size_t(p.floor)];
        if (std::any_of(taken.begin(), taken.end(), [&](const Rect& t) { return t.meets(way); })) continue;
        add_gap(g);
        return true;
      }
    return false;
  }

  // Doorways from the rooms of a strip to the room before it, or to their neighbours.
  void open_up(const std::vector<int>& strip, const std::vector<int>& before, double from, double to) {
    std::vector<char> open(strip.size(), 0);
    for (size_t i = 0; i < strip.size(); ++i)
      for (int q : before)
        if (!open[i] && join(strip[i], q, from, to, true)) open[i] = 1;
    for (size_t round = 0; round < strip.size(); ++round)
      for (size_t i = 0; i < strip.size(); ++i)
        for (size_t j : {i - 1, i + 1})
          if (!open[i] && j < strip.size() && open[j]) {
            const double x = i < j ? in.rooms[size_t(strip[i])].r.x1 : in.rooms[size_t(strip[i])].r.x0 - kPartition;
            if (join(strip[i], strip[j], x, x + kPartition, false)) open[i] = 1;
          }
  }

  // One flight above the other along the back of a strip.
  void put_stair(const Rect& strip) {
    const double rise = floor_y(k, 1) - floor_y(k, 0);
    double tallest = rise;
    for (int f = 1; f + 1 < b.floors; ++f) tallest = std::max(tallest, floor_y(k, f + 1) - floor_y(k, f));
    const double length = std::ceil(tallest / .21) * .225;
    const double land = std::min(.95, (strip.x1 - strip.x0 - length) / 2);  // where each flight begins and ends
    if (land < .75 || strip.z1 - strip.z0 < kStairW + 1.1) return;
    for (double x = strip.x0 + land; x + length + land <= strip.x1 + 1e-6; x += .1) {
      const Rect r{x, strip.z0, x + length, strip.z0 + kStairW};
      bool free = true;
      for (int f = 0; f < b.floors && free; ++f) free = !crosses_way(f, {r.x0 - .1, r.z0, r.x1 + .1, r.z1});
      if (!free) continue;
      in.stair = {0, b.floors, r.x0, r.x1, r.z0, r.z1, -1};
      for (int f = 0; f < b.floors; ++f) {
        blocks[size_t(f)].push_back(r);
        keep[size_t(f)].push_back({r.x0 - land, r.z0, r.x0, r.z1}), keep[size_t(f)].push_back({r.x1, r.z0, r.x1 + land, r.z1});
      }
      return;
    }
  }

  // Windows and the front door as holes.
  void facades(int f) {
    for (size_t mi = 0; mi < masses.size(); ++mi) {
      const Mass& m = masses[mi];
      for (const Opening& o : plans[mi].open) {
        if (o.floor != f) continue;
        const Faces fc{m.cx, m.cz, m.w, m.d};
        const P3 out = fc.at(o.face, o.u, 0, 0), into = fc.at(o.face, o.u, 0, -kThick);
        const bool along_x = o.face < 2;
        const int across = along_x ? 2 : 0;
        Gap g{o.kind == 1 ? Gap::kFront : o.kind == 2 ? Gap::kGlass : Gap::kWindow, f, along_x, out[along_x ? 0 : 2], o.w, o.y, o.h, std::min(out[size_t(across)], into[size_t(across)]), std::max(out[size_t(across)], into[size_t(across)])};
        in.gaps.push_back(g);
        if (o.kind == 1)
          for (const Rect& r : leaves(g)) blocks[size_t(f)].push_back(r);
        if (o.kind == 1) clear_way(g), start = {out[0], floor_y(k, 0), into[2] - .35};
      }
    }
  }

  void divide(int f) {
    const Uses u = uses_of(k.id);
    const std::string id = k.id;
    const Mass& m = masses[0];
    const Rect r = inner(m);
    const bool upper = f > 0;
    facades(f);
    const double wide = r.x1 - r.x0, deep = r.z1 - r.z0;
    const auto xs = seams(m.cx, m.w, false), zs = seams(m.cz, m.d, k.party);
    std::vector<int> back, front;
    Rect stairs = r;
    // Three strips about a hallway, two, or a single room.
    const size_t bays = zs.size() + 1;
    if (id == "apartment" && bays >= 3 && deep >= 9) {
      const double a = zs[(bays - 1) / 2 - 1], c = zs[(bays - 1) / 2];
      stairs = {r.x0, a + kPartition / 2, r.x1, c - kPartition / 2};
      const int hall = add_room("hallway", 0, f, stairs);
      if (f == 0 && b.floors > 1) put_stair(stairs);
      const int parts = std::clamp(int(wide / 5.5), 1, 4);
      back = row(0, f, {r.x0, r.z0, r.x1, a - kPartition / 2}, parts, xs, [&](int) { return "flat"; });
      open_up(back, {hall}, a - kPartition / 2, a + kPartition / 2);
      if (upper) front = row(0, f, {r.x0, c + kPartition / 2, r.x1, r.z1}, parts, xs, [&](int) { return "flat"; });
      else front = {add_room("lobby", 0, f, {r.x0, c + kPartition / 2, r.x1, r.z1})};
      open_up(front, {hall}, c - kPartition / 2, c + kPartition / 2);
    } else {
      double cut = 1e9;
      if (u.back_most > 0) {
        for (double v : zs)
          if (v - r.z0 >= 2.2 && r.z1 - v >= 2.8 && std::fabs(v - (r.z1 - deep * .56)) < std::fabs(cut - (r.z1 - deep * .56))) cut = v;
      }
      const bool split = cut < 1e8;
      if (split) stairs.z0 = cut + kPartition / 2;
      const int hall = add_room(upper ? u.upper : u.front, 0, f, stairs);
      front = {hall};
      if (masses.size() > 1 && !split) link(f);  // ways to the wings go first: they are bound to where these stand
      if (f == 0 && b.floors > 1) put_stair(stairs);
      if (split) {
        const int parts = std::clamp(int(wide / 2.9), 1, u.back_most);
        back = row(0, f, {r.x0, r.z0, r.x1, cut - kPartition / 2}, parts, xs, [&](int i) { return std::string(upper ? u.above[i % 3] : u.back[i % 3]); });
        open_up(back, {hall}, cut - kPartition / 2, cut + kPartition / 2);
        if (masses.size() > 1) link(f);
      }
    }
    if (id == "apartment" && masses.size() > 1 && bays >= 3 && deep >= 9) link(f);
  }

  // Rooms in the other wings, and ways to them through the walls that touch.
  void link(int f) {
    const Uses u = uses_of(k.id);
    std::vector<std::vector<int>> of(masses.size());
    for (size_t i = 0; i < in.rooms.size(); ++i)
      if (in.rooms[i].floor == f && in.rooms[i].wing == 0) of[0].push_back(int(i));
    for (size_t mi = 1; mi < masses.size(); ++mi) of[mi] = {add_room(f ? u.wing_above : u.wing, int(mi), f, inner(masses[mi]))};
    std::vector<char> open(masses.size(), 0);
    open[0] = 1;
    for (size_t round = 0; round < masses.size(); ++round)
      for (size_t i = 0; i < masses.size(); ++i)
        for (size_t j = 1; j < masses.size(); ++j) {
          if (!open[i] || open[j]) continue;
          const Mass &p = masses[i], &q = masses[j];
          const double edge = p.cz > q.cz ? p.cz - p.d / 2 : p.cz + p.d / 2;  // wings touch front to back only
          if (std::fabs(std::fabs(p.cz - q.cz) - (p.d + q.d) / 2) > .02) continue;
          std::vector<int> near = of[i];
          std::stable_sort(near.begin(), near.end(), [&](int a, int c) {
            auto share = [&](int n) { return std::min(in.rooms[size_t(n)].r.x1, q.cx + q.w / 2) - std::max(in.rooms[size_t(n)].r.x0, q.cx - q.w / 2); };
            return share(a) > share(c);
          });
          for (int n : near) {
            const Rect& r = in.rooms[size_t(n)].r;
            if (std::min(std::fabs(r.z0 - edge), std::fabs(r.z1 - edge)) > kThick + .02) continue;
            if (join(n, of[j][0], edge - kThick, edge + kThick, true)) {
              open[j] = 1;
              break;
            }
          }
        }
  }

  // ------------------------------------------------------------- ways
  bool walkable(int f, double x, double z) const {
    bool open = false;
    for (const Room& r : in.rooms)
      if (r.floor == f && x >= r.r.x0 + kBody && x <= r.r.x1 - kBody && z >= r.r.z0 + kBody && z <= r.r.z1 - kBody) {
        open = true;
        break;
      }
    for (const Gap& g : in.gaps) {
      if (open) break;
      if (g.floor != f || g.kind == Gap::kWindow || g.kind == Gap::kGlass) continue;
      const Rect q = g.ground();
      open = g.along_x ? x >= q.x0 + kBody && x <= q.x1 - kBody && z >= q.z0 - kBody && z <= q.z1 + kBody : z >= q.z0 + kBody && z <= q.z1 - kBody && x >= q.x0 - kBody && x <= q.x1 + kBody;
    }
    if (!open) return false;
    for (const Rect& r : blocks[size_t(f)])
      if (x > r.x0 - kBody && x < r.x1 + kBody && z > r.z0 - kBody && z < r.z1 + kBody) return false;
    return true;
  }
  int cell(double x, double z) const { return std::clamp(int(std::lround((z + b.d / 2) / kCell)), 0, nz - 1) * nx + std::clamp(int(std::lround((x + b.w / 2) / kCell)), 0, nx - 1); }
  double cx(int c) const { return (c % nx) * kCell - b.w / 2; }
  double cz(int c) const { return (c / nx) * kCell - b.d / 2; }
  // The same as `known`, but for what now stands in a rectangle.
  static void shut(std::vector<char>& known, const Rect& r, const Layout& l) {
    for (int j = std::max(0, int((r.z0 - kBody + l.b.d / 2) / kCell)); j < l.nz && l.cz(j * l.nx) < r.z1 + kBody; ++j)
      for (int i = std::max(0, int((r.x0 - kBody + l.b.w / 2) / kCell)); i < l.nx && l.cx(i) < r.x1 + kBody; ++i)
        if (l.cx(i) > r.x0 - kBody && l.cz(j * l.nx) > r.z0 - kBody) known[size_t(j * l.nx + i)] = 0;
  }
  std::vector<char> open_cells(int f) const {
    std::vector<char> out(size_t(nx) * size_t(nz));
    for (size_t c = 0; c < out.size(); ++c) out[c] = walkable(f, cx(int(c)), cz(int(c)));
    return out;
  }
  int close_to(const std::vector<char>& open, double x, double z, double far) const {
    int best = -1;
    double least = far;
    const int n = int(far / kCell) + 1, c = cell(x, z), i = c % nx, j = c / nx;
    for (int q = std::max(0, j - n); q <= std::min(nz - 1, j + n); ++q)
      for (int p = std::max(0, i - n); p <= std::min(nx - 1, i + n); ++p) {
        const int at = q * nx + p;
        const double d = std::hypot(cx(at) - x, cz(at) - z);
        if (open[size_t(at)] && d < least) least = d, best = at;
      }
    return best;
  }
  // Where a floor is entered; without a stair, the middle of its first room.
  P3 entry(int f) const {
    if (f == 0) return start;
    if (in.stair.from >= 0) return {in.stair.x0 - .4, floor_y(k, f), (in.stair.z0 + in.stair.z1) / 2};
    for (const Room& r : in.rooms)
      if (r.floor == f) return {(r.r.x0 + r.r.x1) / 2, r.y, (r.r.z0 + r.r.z1) / 2};
    return start;
  }
  std::vector<char> flood(int f, const std::vector<char>& open) const {
    std::vector<char> seen(open.size(), 0);
    const P3 e = entry(f);
    const int c = close_to(open, e[0], e[2], .6);
    if (c < 0) return seen;
    std::vector<int> todo{c};
    seen[size_t(c)] = 1;
    while (!todo.empty()) {
      const int at = todo.back();
      todo.pop_back();
      for (int go : {-1, 1, -nx, nx}) {
        const int to = at + go;
        if (to < 0 || to >= nx * nz || (std::abs(go) == 1 && to / nx != at / nx) || !open[size_t(to)] || seen[size_t(to)]) continue;
        seen[size_t(to)] = 1, todo.push_back(to);
      }
    }
    return seen;
  }
  // Whether every doorway, the stair and what people use can still be reached.
  bool passable(int f, const std::vector<char>& open) const {
    const auto seen = flood(f, open);
    for (const Gap& g : in.gaps)
      if (g.floor == f && g.kind == Gap::kInner) {
        const Rect q = g.ground();
        const double x = (q.x0 + q.x1) / 2, z = (q.z0 + q.z1) / 2, off = kThick + .35;
        for (int side : {-1, 1})
          if (close_to(seen, g.along_x ? x : x + side * off, g.along_x ? z + side * off : z, .35) < 0) return false;
      }
    if (in.stair.from >= 0 && f + 1 < in.stair.floors && close_to(seen, in.stair.x1 + .4, (in.stair.z0 + in.stair.z1) / 2, .4) < 0) return false;
    for (const Spot& p : in.spots)
      if (in.rooms[size_t(p.room)].floor == f && close_to(seen, p.x, p.z, 1.25) < 0) return false;
    return true;
  }

  // --------------------------------------------------------- furniture
  // Puts down what a group is made of. `x`,`z` the middle of its footprint.
  void set(const Group& g, int room, double x, double z, double yaw) {
    const double c = std::cos(yaw), s = std::sin(yaw), y = in.rooms[size_t(room)].y;
    auto put = [&](const char* what, double u, double v, double turn, double w, double d, double h) {
      in.pieces.push_back({what, room, x + c * u + s * v, y, z - s * u + c * v, std::remainder(yaw + turn, 2 * M_PI), w, d, h});
      blocks[size_t(in.rooms[size_t(room)].floor)].push_back(in.pieces.back().ground());
    };
    auto use = [&](const char* what, double u, double up, double v, double turn) {
      in.spots.push_back({what, room, x + c * u + s * v, y + up, z - s * u + c * v, std::remainder(yaw + turn, 2 * M_PI), {}});
    };
    auto chair = [&](double u, double v, double turn, const char* what = "sit") { put("chair", u, v, turn, .44, .46, .86), use(what, u, 0, v, turn); };
    const std::string id = g.id;
    if (id == "bed") put("bed", 0, 0, 0, g.w, g.d, g.h), use("lie", -.38, .5, .02, 0), use("lie", .38, .5, .02, 0);
    else if (id == "cot") put("bed", 0, 0, 0, g.w, g.d, g.h), use("lie", 0, .5, .02, 0);
    else if (id == "sofa") put(id.c_str(), 0, 0, 0, g.w, g.d, g.h), use("sit", -.4, 0, .1, 0), use("sit", .4, 0, .1, 0);
    else if (id == "armchair") put("sofa", 0, 0, 0, g.w, g.d, g.h), use("sit", 0, 0, .1, 0);
    else if (id == "bench") put(id.c_str(), 0, 0, 0, g.w, g.d, g.h), use("sit", -.35, 0, .02, 0), use("sit", .35, 0, .02, 0);
    else if (id == "stove" || id == "counter") put(id.c_str(), 0, 0, 0, g.w, g.d, g.h), use("work", 0, 0, g.d / 2 + .3, M_PI);
    else if (id == "bookcase" || id == "shelf" || id == "mailbox") put(id.c_str(), 0, 0, 0, g.w, g.d, g.h), use("stand", 0, 0, g.d / 2 + .4, M_PI);
    else if (id == "desk") put("table", 0, -g.d / 2 + .32, 0, g.w, .62, g.h), chair(0, .28, M_PI);
    else if (id == "till" || id == "bar") put("till", 0, g.d / 2 - .3, 0, g.w, .6, g.h + .2), use("work", 0, 0, -.15, 0);
    else if (id == "dining") {
      put("table", 0, 0, 0, g.w, .8, g.h);
      for (double u : {-.4, .4}) chair(u, -.72, 0), chair(u, .72, M_PI);
    } else if (id == "supper") put("table", 0, 0, 0, g.w, .7, g.h), chair(0, -.66, 0), chair(0, .66, M_PI);
    else if (id == "council") {
      put("table", 0, 0, 0, g.w, 1.0, g.h);
      for (double u : {-.75, 0., .75}) chair(u, -.82, 0), chair(u, .82, M_PI);
    } else if (id == "workplace") put("table", 0, .4, 0, g.w, .7, g.h), chair(0, -.28, 0, "work");
    else {
      put(id.c_str(), 0, 0, 0, g.w, g.d, g.h);
      if (id == "millstone" || id == "hay") use("work", 0, 0, g.d / 2 + .35, M_PI);
    }
  }

  bool fits(const Room& r, const Rect& body, const Rect& before, double high, bool wall) const {
    const auto &stand = blocks[size_t(r.floor)], &open = keep[size_t(r.floor)];
    for (const Rect& q : {body, before})
      if (q.x0 < r.r.x0 - 1e-6 || q.z0 < r.r.z0 - 1e-6 || q.x1 > r.r.x1 + 1e-6 || q.z1 > r.r.z1 + 1e-6) return false;
    for (const Rect& q : stand)
      if (q.meets(body, wall ? .02 : .1) || q.meets(before, -1e-6)) return false;
    for (const Rect& q : open)
      if (q.meets(body)) return false;
    // Nothing tall in front of a window.
    for (const Gap& g : in.gaps)
      if (g.floor == r.floor && g.kind != Gap::kInner && r.y + high > g.y + .02) {
        Rect q = g.ground();
        (g.along_x ? q.z0 : q.x0) -= .3, (g.along_x ? q.z1 : q.x1) += .3;
        if (q.meets(body)) return false;
      }
    return true;
  }

  bool furnish(int room, const Group& g, Rng& random, std::vector<char>& open) {
    const Room r = in.rooms[size_t(room)];
    const double wide = r.r.x1 - r.r.x0, deep = r.r.z1 - r.r.z0;
    struct Try { double x, z, yaw, cost; };
    std::vector<Try> tries;
    if (g.wall) {
      const double yaws[4] = {0, M_PI, M_PI / 2, -M_PI / 2};  // with the back to -z, +z, -x, +x
      const double turn = random();
      for (int side = 0; side < 4; ++side) {
        const bool along_x = side < 2;
        const double len = along_x ? wide : deep;
        for (double u = 0; u + g.w <= len + 1e-9; u += .1) {
          const double off = g.d / 2 + .01, at = (along_x ? r.r.x0 : r.r.z0) + u + g.w / 2;
          const double corner = std::min(u, len - g.w - u);  // corners fill first
          Try t{along_x ? at : side == 2 ? r.r.x0 + off : r.r.x1 - off, along_x ? side ? r.r.z1 - off : r.r.z0 + off : at, yaws[side], corner + 1.3 * std::fmod(turn + side * .37, 1.)};
          tries.push_back(t);
        }
      }
    } else {
      const bool many = std::string(g.id) == "workplace";
      for (double z = r.r.z0; z <= r.r.z1; z += .2)
        for (double x = r.r.x0; x <= r.r.x1; x += .2)
          for (double yaw : {0., M_PI / 2}) {
            if (many && yaw > 0) continue;
            const double dx = x - (r.r.x0 + r.r.x1) / 2, dz = z - (r.r.z0 + r.r.z1) / 2;
            tries.push_back({x, z, yaw, many ? z * 10 + x : std::hypot(dx, dz) + (yaw > 0 ? .05 : 0)});
          }
    }
    std::stable_sort(tries.begin(), tries.end(), [](const Try& p, const Try& q) { return p.cost < q.cost; });
    int tested = 0;
    for (const Try& t : tries) {
      const bool turned = std::fabs(std::sin(t.yaw)) > .5;
      const double hx = (turned ? g.d : g.w) / 2, hz = (turned ? g.w : g.d) / 2;
      const Rect body{t.x - hx, t.z - hz, t.x + hx, t.z + hz};
      Rect before = body;
      if (g.wall) {
        const double fx = std::sin(t.yaw) * g.front, fz = std::cos(t.yaw) * g.front;
        before.x0 += std::min(0., fx), before.x1 += std::max(0., fx), before.z0 += std::min(0., fz), before.z1 += std::max(0., fz);
      } else before = {body.x0 - g.front, body.z0 - g.front, body.x1 + g.front, body.z1 + g.front};
      if (!fits(r, body, before, g.h, g.wall)) continue;
      const size_t f = size_t(r.floor), n = in.pieces.size(), m = in.spots.size(), q = blocks[f].size();
      set(g, room, t.x, t.z, t.yaw);
      std::vector<char> now = open;
      for (size_t i = q; i < blocks[f].size(); ++i) shut(now, blocks[f][i], *this);
      if (passable(r.floor, now)) {
        open = std::move(now);
        return true;
      }
      in.pieces.resize(n, Piece{}), in.spots.resize(m, Spot{}), blocks[f].resize(q, Rect{});
      if (++tested >= 6) return false;
    }
    return false;
  }

  void nave(int room, bool tower) {
    const Room r = in.rooms[size_t(room)];
    double z0 = r.r.z0;
    const double mid = (r.r.x0 + r.r.x1) / 2;
    if (tower) {  // the steeple stands at the back
      const double z = masses[0].cz - masses[0].d / 2 + 1.7 + 1.6;
      blocks[0].push_back({mid - 1.6, r.r.z0, mid + 1.6, z}), z0 = z;
    }
    in.pieces.push_back({"altar", room, mid, r.y, z0 + .55, 0, 1.7, .7, .95}), blocks[0].push_back(in.pieces.back().ground());
    in.spots.push_back({"work", room, mid, r.y, z0 + 1.3, M_PI, {}});
    const double wide = (r.r.x1 - r.r.x0) / 2 - .7 - .6;
    if (wide < .9) return;
    for (double z = z0 + 3.0; z + 1.9 < r.r.z1; z += 1.05)
      for (int side : {-1, 1}) {
        const double x = mid + side * (.6 + wide / 2);
        in.pieces.push_back({"pew", room, x, r.y, z, M_PI, wide, .45, .85}), blocks[0].push_back(in.pieces.back().ground());
        const int seats = std::max(1, int(wide / .65));
        for (int i = 0; i < seats; ++i) in.spots.push_back({"sit", room, x + (i - (seats - 1) / 2.) * wide / seats, r.y, z, M_PI, {}});
      }
  }

  void fill(int f) {
    Rng random(seed + uint32_t(f) * 77);
    const size_t count = in.rooms.size();
    std::vector<char> open;
    for (size_t i = 0; i < count; ++i) {
      if (in.rooms[i].floor != f) continue;
      const std::string use = in.rooms[i].use;
      if (use == "nave") nave(int(i), true);
      if (open.empty() || use == "nave") open = open_cells(f);
      for (const auto& [what, many] : kHolds.at(use))
        for (int n = 0; n < many; ++n)
          if (!furnish(int(i), group_of(what), random, open)) break;
      const Room& r = in.rooms[i];
      in.pieces.push_back({"lamp", int(i), (r.r.x0 + r.r.x1) / 2, r.y + std::min(r.high, 3.6) - .75, (r.r.z0 + r.r.z1) / 2, 0, .34, .34, .22});
    }
  }

  // Higher floors are like the first one.
  void repeat(int f) {
    const double up = floor_y(k, f) - floor_y(k, 1);
    std::map<int, int> to;
    for (size_t i = 0, n = in.rooms.size(); i < n; ++i)
      if (in.rooms[i].floor == 1) {
        Room r = in.rooms[i];
        r.floor = f, r.y += up, r.high = floor_high(f), to[int(i)] = int(in.rooms.size()), in.rooms.push_back(r);
      }
    for (size_t i = 0, n = in.gaps.size(); i < n; ++i)
      if (in.gaps[i].floor == 1) {
        Gap g = in.gaps[i];
        g.floor = f, g.y += up, in.gaps.push_back(g);
      }
    for (size_t i = 0, n = in.pieces.size(); i < n; ++i)
      if (auto it = to.find(in.pieces[i].room); it != to.end()) {
        Piece p = in.pieces[i];
        p.room = it->second, p.y += up, in.pieces.push_back(p);
      }
    for (size_t i = 0, n = in.spots.size(); i < n; ++i)
      if (auto it = to.find(in.spots[i].room); it != to.end()) {
        Spot p = in.spots[i];
        p.room = it->second, p.y += up, in.spots.push_back(p);
      }
    blocks[size_t(f)] = blocks[1];
  }

  // Shortest ways from the front door to all that people use, over the floors, bent only where something is in the way.
  void ways() {
    const int per = nx * nz, all = per * b.floors;
    std::vector<char> open;
    std::vector<std::vector<char>> seen;
    for (int f = 0; f < b.floors; ++f) {
      if (f > 0 && in.stair.from < 0) {
        seen.push_back(std::vector<char>(size_t(per), 0));
        continue;
      }
      seen.push_back(f >= 2 ? seen[1] : flood(f, open_cells(f)));
    }
    for (const auto& s : seen) open.insert(open.end(), s.begin(), s.end());
    constexpr double kFine = .1;
    const int fx = int(b.w / kFine) + 2, fz = int(b.d / kFine) + 2;
    std::vector<char> fine[2];
    for (int f = 0; f < std::min(2, b.floors); ++f) {
      fine[f].resize(size_t(fx) * size_t(fz));
      for (int i = 0; i < fx * fz; ++i) fine[f][size_t(i)] = walkable(f, (i % fx) * kFine - b.w / 2, (i / fx) * kFine - b.d / 2);
    }
    auto place = [&](int c) { return P3{cx(c % per), floor_y(k, c / per), cz(c % per)}; };
    auto sees = [&](int a, int c) {
      if (a / per != c / per) return false;
      const P3 p = place(a), q = place(c);
      const auto& map = fine[size_t(std::min(a / per, 1))];
      const int n = std::max(1, int(std::hypot(q[0] - p[0], q[2] - p[2]) / kFine));
      for (int i = 0; i <= n; ++i) {
        const double t = double(i) / n;
        if (!map[size_t(std::lround((p[2] + (q[2] - p[2]) * t + b.d / 2) / kFine)) * size_t(fx) + size_t(std::lround((p[0] + (q[0] - p[0]) * t + b.w / 2) / kFine))]) return false;
      }
      return true;
    };
    auto far = [&](int a, int c) {
      const P3 p = place(a), q = place(c);
      return std::sqrt((p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]));
    };
    std::vector<int> from(size_t(all), -1);
    std::vector<double> cost(size_t(all), 1e30);
    std::vector<char> done(size_t(all), 0);
    const int first = close_to(seen[0], start[0], start[2], .6);
    if (first < 0) return;
    // Foot and head of each flight.
    std::map<int, int> climbs;
    if (in.stair.from >= 0) {
      const double z = (in.stair.z0 + in.stair.z1) / 2;
      for (int f = 0; f + 1 < b.floors; ++f) {
        const int foot = close_to(seen[size_t(f)], in.stair.x1 + .3, z, .5), head = close_to(seen[size_t(f) + 1], in.stair.x0 - .3, z, .5);
        if (foot >= 0 && head >= 0) climbs[f * per + foot] = (f + 1) * per + head;
      }
    }
    using Item = std::pair<double, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> next;
    cost[size_t(first)] = 0, from[size_t(first)] = first, next.push({0, first});
    while (!next.empty()) {
      const auto [d, c] = next.top();
      next.pop();
      if (done[size_t(c)]) continue;
      done[size_t(c)] = 1;
      auto offer = [&](int to, int by) {
        const double v = cost[size_t(by)] + far(by, to);
        if (v < cost[size_t(to)] - 1e-9) cost[size_t(to)] = v, from[size_t(to)] = by, next.push({v, to});
      };
      if (auto it = climbs.find(c); it != climbs.end()) offer(it->second, c);
      const int f = c / per, i = c % per % nx, j = c % per / nx;
      for (int dz = -1; dz <= 1; ++dz)
        for (int dx = -1; dx <= 1; ++dx) {
          const int x = i + dx, z = j + dz;
          if ((!dx && !dz) || x < 0 || z < 0 || x >= nx || z >= nz) continue;
          const int to = f * per + z * nx + x;
          if (!open[size_t(to)] || done[size_t(to)]) continue;
          if (dx && dz && (!open[size_t(f * per + z * nx + i)] || !open[size_t(f * per + j * nx + x)])) continue;
          const int by = from[size_t(c)];
          offer(to, by != c && sees(by, to) ? by : c);
        }
    }
    std::vector<Spot> reached;
    for (Spot& p : in.spots) {
      const int f = in.rooms[size_t(p.room)].floor;
      int best = -1;
      double least = 1e30;
      for (int c = 0; c < per; ++c) {
        const double d = std::hypot(cx(c) - p.x, cz(c) - p.z);
        const Rect& r = in.rooms[size_t(p.room)].r;
        if (d < 1.3 && r.holds(cx(c), cz(c)) && done[size_t(f * per + c)] && cost[size_t(f * per + c)] + 4 * d < least) least = cost[size_t(f * per + c)] + 4 * d, best = f * per + c;
      }
      if (best < 0) continue;
      const double door = masses[0].cz + masses[0].d / 2;
      std::vector<P3> path;
      for (int c = best;; c = from[size_t(c)]) {
        path.push_back(place(c));
        // A flight is climbed from its first step to its last.
        const int by = from[size_t(c)];
        if (c == by) break;
        if (by / per != c / per) {
          const double z = (in.stair.z0 + in.stair.z1) / 2;
          path.push_back({in.stair.x0, floor_y(k, c / per), z}), path.push_back({in.stair.x1, floor_y(k, by / per), z});
        }
      }
      for (P3 q : {P3{start[0], start[1], start[2]}, P3{start[0], start[1], door + .5}, P3{start[0], 0, door + .85}, P3{start[0], 0, door + 1.2}}) path.push_back(q);
      std::reverse(path.begin(), path.end());
      p.path = std::move(path), reached.push_back(std::move(p));
    }
    in.spots = std::move(reached);
  }

  // Boxes that stop what moves. Panes are as firm as the wall about them.
  // The leaves of the front door stand open, square to the wall.
  std::vector<Rect> leaves(const Gap& g) const {
    std::vector<Rect> out;
    const double deep = g.w / (g.w > 1.5 ? 2 : 1), a = g.at - g.w / 2, b = g.at + g.w / 2;
    out.push_back({a - .06, g.from - deep, a - .01, g.from});
    if (g.w > 1.5) out.push_back({b + .01, g.from - deep, b + .06, g.from});
    return out;
  }
  void harden() {
    auto box = [&](double x0, double y0, double z0, double x1, double y1, double z1) {
      if (x1 - x0 > .01 && y1 - y0 > .01 && z1 - z0 > .01) in.solid.push_back({(x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2, (x1 - x0) / 2, (y1 - y0) / 2, (z1 - z0) / 2});
    };
    // A wall along x or z with its doorways left out.
    auto wall = [&](bool along_x, double lo, double hi, double from, double to, double y0, double y1) {
      std::vector<const Gap*> doors;
      for (const Gap& g : in.gaps)
        if (g.along_x == along_x && (g.kind == Gap::kFront || g.kind == Gap::kInner) && g.from < to - .01 && g.to > from + .01 && g.at > lo && g.at < hi && g.y >= y0 - .3 && g.y < y1) doors.push_back(&g);
      std::sort(doors.begin(), doors.end(), [](const Gap* p, const Gap* q) { return p->at < q->at; });
      auto part = [&](double a, double c, double low, double top) { along_x ? box(a, low, from, c, top, to) : box(from, low, a, to, top, c); };
      double at = lo;
      for (const Gap* g : doors) part(at, g->at - g->w / 2, y0, y1), part(g->at - g->w / 2, g->at + g->w / 2, g->y + g->h, y1), at = g->at + g->w / 2;
      part(at, hi, y0, y1);
    };
    const double top = plans[0].height;
    for (const Mass& m : masses) {
      const Rect r = inner(m), o{m.cx - m.w / 2, m.cz - m.d / 2, m.cx + m.w / 2, m.cz + m.d / 2};
      box(o.x0, -1.5, o.z0, o.x1, .3, o.z1);
      for (int f = 0; f < b.floors; ++f) {
        const double y0 = floor_y(k, f), y1 = f + 1 < b.floors ? floor_y(k, f + 1) : top;
        wall(true, o.x0, o.x1, o.z0, r.z0, y0, y1), wall(true, o.x0, o.x1, r.z1, o.z1, y0, y1);
        wall(false, r.z0, r.z1, o.x0, r.x0, y0, y1), wall(false, r.z0, r.z1, r.x1, o.x1, y0, y1);
        if (f == 0) continue;
        const Stair& s = in.stair;  // the floor, but for the well of the stair
        if (s.from >= 0 && m.primary) {
          box(r.x0, y0 - kSlab, r.z0, r.x1, y0, s.z0), box(r.x0, y0 - kSlab, s.z1, r.x1, y0, r.z1);
          box(r.x0, y0 - kSlab, s.z0, s.x0, y0, s.z1), box(s.x1, y0 - kSlab, s.z0, r.x1, y0, s.z1);
        } else box(r.x0, y0 - kSlab, r.z0, r.x1, y0, r.z1);
      }
      if (!raftered()) box(r.x0, top - .06, r.z0, r.x1, top, r.z1);
    }
    // Walls between rooms: where two of them lie a partition apart.
    for (const Room& p : in.rooms)
      for (const Room& q : in.rooms) {
        if (p.floor != q.floor || p.wing != q.wing) continue;
        if (std::fabs(q.r.x0 - p.r.x1 - kPartition) < .01 && q.r.z0 < p.r.z1 && p.r.z0 < q.r.z1) wall(false, std::max(p.r.z0, q.r.z0), std::min(p.r.z1, q.r.z1), p.r.x1, q.r.x0, p.y, p.y + p.high);
        if (std::fabs(q.r.z0 - p.r.z1 - kPartition) < .01 && q.r.x0 < p.r.x1 && p.r.x0 < q.r.x1) wall(true, std::max(p.r.x0, q.r.x0), std::min(p.r.x1, q.r.x1), p.r.z1, q.r.z0, p.y, p.y + p.high);
      }
    if (in.stair.from >= 0)
      for (int f = 0; f + 1 < b.floors; ++f) {
        const Stair& s = in.stair;
        const double y0 = floor_y(k, f), rise = floor_y(k, f + 1) - y0;
        const int n = int(std::ceil(rise / .21)) - 1;
        for (int i = 0; i < n; ++i) box(s.x1 - (s.x1 - s.x0) * (i + 1) / n, y0 + rise * i / (n + 1), s.z0, s.x1 - (s.x1 - s.x0) * i / n, y0 + rise * (i + 1) / (n + 1), s.z1);
      }
    for (const Piece& p : in.pieces) {
      if (p.what == "lamp") continue;
      const Rect r = p.ground();
      box(r.x0, p.y, r.z0, r.x1, p.y + (p.what == "bed" ? .5 : p.what == "chair" ? .44 : p.h), r.z1);
    }
    for (const Gap& g : in.gaps)
      if (g.kind == Gap::kFront)
        for (const Rect& r : leaves(g)) box(r.x0, g.y, r.z0, r.x1, g.y + g.h, r.z1);
    if (std::string(k.id) == "chapel") box(masses[0].cx - 1.6, .3, masses[0].cz - masses[0].d / 2 + .1, masses[0].cx + 1.6, top, masses[0].cz - masses[0].d / 2 + 3.3);
  }

  void make() {
    for (int f = 0; f < std::min(2, b.floors); ++f) {
      divide(f), fill(f);
    }
    for (int f = 2; f < b.floors; ++f) repeat(f);
    ways();
    harden();
  }
};

}  // namespace

Rect Piece::ground() const {
  const bool turned = std::fabs(std::sin(yaw)) > .5;
  const double hx = (turned ? d : w) / 2, hz = (turned ? w : d) / 2;
  return {x - hx, z - hz, x + hx, z + hz};
}

bool has_rooms(const Site& b) {
  if (is_fort(b.type) || b.type == "dock" || !kind_of(b.type)) return false;
  for (const Mass& m : masses_of(b))
    if (std::min(m.w, m.d) < 3) return false;
  return true;
}

const Interior& interior_of(const Site& b) {
  static thread_local std::map<std::string, Interior> known;
  char key[160];
  std::snprintf(key, sizeof key, "%s.%s.%s%d.%.3fx%.3fx%d", b.type.c_str(), b.style.c_str(), b.shape.c_str(), b.mirror, b.w, b.d, b.floors);
  if (auto it = known.find(key); it != known.end()) return it->second;
  if (known.size() > 256) known.clear();
  Layout l(b, *kind_of(b.type), kStyles[std::max(0, style_index(b.style))]);
  l.make();
  return known[key] = std::move(l.in);
}

int room_behind(const Interior& in, const Pane& p) {
  const double x = p.at[0] - p.face[0] * .6, z = p.at[2] - p.face[2] * .6;
  for (size_t k = 0; k < in.rooms.size(); ++k)
    if (in.rooms[k].floor == p.floor && in.rooms[k].r.holds(x, z)) return int(k);
  return -1;
}

Json to_json(const Interior& in) {
  auto near = [](double v) { return std::round(v * 1000) / 1000; };
  Json rooms = Json::array(), ways = Json::array(), pieces = Json::array(), spots = Json::array(), solid = Json::array();
  for (const Room& r : in.rooms) {
    Json o = Json::object();
    o["use"] = r.use, o["floor"] = r.floor, o["wing"] = r.wing, o["y"] = near(r.y), o["high"] = near(r.high);
    o["area"] = Json::list<double>({near(r.r.x0), near(r.r.z0), near(r.r.x1), near(r.r.z1)});
    rooms.push(o);
  }
  static const char* const kinds[] = {"window", "front", "glass", "inner"};
  for (const Gap& g : in.gaps) {
    Json o = Json::object();
    const Rect r = g.ground();
    o["kind"] = kinds[g.kind], o["floor"] = g.floor, o["y"] = near(g.y), o["h"] = near(g.h);
    o["area"] = Json::list<double>({near(r.x0), near(r.z0), near(r.x1), near(r.z1)});
    ways.push(o);
  }
  for (const Piece& p : in.pieces) {
    Json o = Json::object();
    o["what"] = p.what, o["room"] = p.room, o["at"] = Json::list<double>({near(p.x), near(p.y), near(p.z)}), o["yaw"] = near(p.yaw), o["size"] = Json::list<double>({p.w, p.d, p.h});
    pieces.push(o);
  }
  for (const Spot& p : in.spots) {
    Json o = Json::object(), path = Json::array();
    for (const P3& q : p.path) path.push(Json::list<double>({near(q[0]), near(q[1]), near(q[2])}));
    o["for"] = p.what, o["room"] = p.room, o["at"] = Json::list<double>({near(p.x), near(p.y), near(p.z)}), o["yaw"] = near(p.yaw), o["path"] = path;
    spots.push(o);
  }
  for (const auto& s : in.solid) solid.push(Json::list<double>({near(s[0]), near(s[1]), near(s[2]), near(s[3]), near(s[4]), near(s[5])}));
  Json out = Json::object();
  out["rooms"] = rooms, out["ways"] = ways, out["pieces"] = pieces, out["spots"] = spots, out["solid"] = solid;
  if (in.stair.from >= 0) {
    const Stair& s = in.stair;
    out["stair"] = Json::list<double>({near(s.x0), near(s.z0), near(s.x1), near(s.z1), double(s.floors)});
  }
  return out;
}

}  // namespace tessera::settlement
