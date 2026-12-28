// What gathers on things that are left alone: threads and webs of silk that
// hang between them and tear, slime that drips from living forms and is
// carried about, and dust.
#pragma once

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <vector>

#include "tessera/kernel.hpp"

namespace tessera::grime {

double number(const Json& a, const char* key, double fallback, double lo, double hi);
V3 triple(const Json& j, const char* what);
Json list(V3 v);

// What stands and moves about, as this engine needs it.
class Around {
 public:
  struct Thing {
    int id = 0;
    Solid solid;
    bool pinned = false, upright = false;
    V3 velocity, spin;
    bool stirs() const { return !pinned && (dot(velocity, velocity) > 4e-4 || dot(spin, spin) > 1e-3); }
  };
  void look(const Context& ctx);
  const Thing* find(int id) const;
  const std::vector<Thing>& things() const { return things_; }
  // Nearest of the ground, buildings, rocks and pinned bodies, infinite for none.
  double ray(const Context& ctx, V3 from, V3 way, double far, V3* normal = nullptr);
  // The joints of the form that lives in a body, first row and count; none for null.
  const float* joints(int body, int& count) const;
  const std::map<int, double>& headings() const { return heading_; }
  void face(int body, double yaw) { heading_[body] = yaw; }

 private:
  std::vector<Thing> things_;
  std::map<int, size_t> place_;
  std::vector<int> ids_;
  std::vector<Solid> still_;  // for rays, made when first asked for
  Tree tree_;
  bool ready_ = false;
  std::map<int, std::pair<const float*, int>> joints_;
  std::map<int, double> heading_;  // which way those that stand upright face: where they last went
};

// A place on a body that goes with it, or with the joint of the form in it.
struct Hold {
  int body = 0, joint = -1;  // body 0: the world
  V3 at;
  double until = -1;  // the time at which it lets go, below 0 for never
};
Hold hold_at(const Around& around, int body, V3 p);
bool held(const Around& around, const Hold& h, V3& p);  // false when the body is gone

// For drawing: a piece of thread from one point to the next.
constexpr int kRow = 9;  // x, y, z, radius of either end; 0 fresh silk .. 0.9 old and dusty, 1 slime

// Fine threads between two others: they go with them and cost nothing to work
// out. Row of the one, how far along it (0..1), row of the other, how far
// along, radius, own length. Where one of the two has parted, or it is drawn
// beyond kGives of its length, it hangs from what is left.
constexpr int kFine = 6;
constexpr double kGives = 2.2;

struct Snap {
  V3 at;
  int web = 0, body = 0;
};

class Webs {
 public:
  Json add(Context& ctx, Around& around, const Json& a);
  Json corner(Context& ctx, Around& around, V3 at, double reach, double old, Rng& r, double thick, double gale, double dense);  // {id, lines} or {}
  int remove(int id);  // 0 for all
  // air: what goes with it; focus: whoever looks on, only webs near it stir in the wind; none for all.
  void step(const Context& ctx, const Around& around, const Draught& air, const V3* focus, double dt, double now, std::vector<Snap>& snaps);
  void rows(std::vector<float>& out, bool moored) const;
  void fine(std::vector<float>& out, bool moored) const;
  void plan(std::vector<float>& out) const;  // for each web: id, 1 if it moors, its first row and how many, its first fine thread and how many
  // What moved since `calm`: writes its rows into the whole tables, and lists it: 1 if it moors, first row, how many; and those rows.
  void moved(std::vector<float>& threads, std::vector<float>& cobwebs, std::vector<float>& which, std::vector<float>& rows) const;
  void calm();
  Json told() const;
  Json save() const;
  void load(const Json& j);
  void clear() { webs_.clear(), next_ = 1; }
  bool empty() const { return webs_.empty(); }
  size_t count() const { return webs_.size(); }
  uint32_t version = 0;  // grows when webs come or go

 private:
  struct Node {
    V3 p, was;
    int hold = -1, touch = 0;  // touch: the body that pushes it aside
  };
  struct Line {
    int a = 0, b = 0;
    double rest = 0, r = 0;
    bool cut = false;
  };
  struct Fine {
    int a = 0, b = 0;
    double s = 0, t = 0, r = 0, rest = 0;
  };
  struct Web {
    int id = 0, of = 0;
    double strength = .3, old = 0, quiet = 0, age = 0, gale = 7, owed = 0;  // gale: m/s of air across a fresh thread at which it parts; owed: time it has not yet gone through
    std::vector<Node> nodes;
    std::vector<Hold> holds;
    std::vector<Line> lines;
    std::vector<Fine> fines;
    V3 lo, hi;
    bool stirred = false;  // since it was last laid out
    bool moored = false;  // held by something that may move
  };
  std::vector<Web> webs_;
  int next_ = 1;
  void lift(const Context& ctx, Web& w) const;
  int node(Web& w, V3 p, const Hold* h = nullptr) const;
  void thread(Web& w, int a, int b, int parts, double sag, double r) const;
  void finish(Web& w) const;
  void spare(Web& w) const;
  void catch_on(Web& w, const Around& around, const Around::Thing& t, const Solid& shape, double dt, double now, int& stuck) const;
  void fill(Web& w, double dense, double span, Rng& r) const;
  size_t lines() const;
  static void row(const Web& w, const Line& l, float* out);
};

class Slimes {
 public:
  Json add(Context& ctx, Around& around, const Json& a);
  Json window(const Context& ctx, const Json& a);
  int remove(int body);
  void dust(double much) { dust_ = much, changed_ = true; }
  double dust() const { return dust_; }
  void step(Context& ctx, Around& around, const Draught& air, double dt, double now);
  void rows(std::vector<float>& out) const;
  void film(std::vector<float>& out) const;  // a row for each cell of each slimy body: its id, the thickness that looks full, how thick it is there, m
  void publish(Context& ctx);
  void pools(const Context& ctx, Scene& scene) const;
  Json told(const Around& around) const;
  Json save() const;
  void load(const Json& j);
  void clear();
  int follows() const { return n_ ? follow_ : 0; }
  bool empty() const { return slimy_.empty() && tiles_.empty() && !n_; }
  bool dripping() const { return !drips_.empty() || !drops_.empty(); }
  void spill(double x, double z, double r, double deep);
  void pour(double x, double z, double volume);  // m3, spread no wider than it needs
  void sweep(double x, double z, double r, double much);
  double deep(double x, double z) const;

 public:
  static constexpr int kRound = 24, kAlong = 24;  // cells of a film

 private:
  static constexpr int kSide = 64;         // cells along a tile
  static constexpr double kCell = .1;      // m
  static constexpr int kKnots = 7, kDrops = 96;
  // How it flows: kg/m3, Pa s, and the Pa below which it stands still.
  static constexpr double kDense = 1000, kStiff = 60, kHolds = 8, kDries = 300;  // kDries: s in which most of what lies is gone
  static double creep(double deep, double slope);  // m2/s of a sheet as thick as `deep` where `slope` of its weight pulls along it
  struct Tile {
    std::vector<float> slime = std::vector<float>(size_t(kSide) * kSide, 0.f), swept = slime, land;  // land: height of the ground under each cell, found when first needed
    bool runs = false, fresh = true;  // fresh: other than it was last published
    double owed = 0;                  // s since it last ran
    double unseen = 0;                // m by which it changed since it was last published
  };
  struct Slimy {
    int body = 0;
    double much = .5, full = .01, comes = 0, on = 0;  // on: m3 on the skin; full: thickness that it tends to at its thickest; comes: m/s that oozes from the skin
    std::vector<float> film;                  // m, kRound cells round its longest axis by kAlong along it
    std::vector<int> to;                      // for each cell the string that takes what it sheds, -1 none, -2 the ground
    double due = 0, mapped = -1;
    V3 down;  // the way down in its axes when `to` was found
  };
  // A string of slime: it grows from where it hangs, its neck thins, it parts.
  struct Drip {
    Hold top;
    double r = .02, floor = 0, length = 0, most = 1, age = 0;
    double holds = 0, feed = 0;  // m3 in it, m3 on its way to it
    bool ground = false, lands = false;  // ground: what is below it is the ground; lands: it has got there
    V3 p[kKnots], was[kKnots];
  };
  struct Drop {
    V3 p, v;
    double r = 0, floor = 0, tail = 0, holds = 0;
    bool ground = false;
  };
  // Of one that moves over the ground: how much sticks to it, and its last print.
  struct Load {
    double carried = 0, gone = 0;  // m3 on it; m since its last print
    V3 last;
    int foot = 1;
    bool known = false;
  };
  std::vector<Slimy> slimy_;
  std::vector<Drip> drips_;
  std::vector<Drop> drops_;
  std::map<int, Load> loads_;
  std::map<std::pair<int, int>, Tile> tiles_;
  double dust_ = 0, since_ = 0;
  int n_ = 0, follow_ = 0, x0_ = 0, z0_ = 0;  // the window, in cells
  int shown_[3] = {0, 0, 0};                  // the window that grime.marks holds: cells, and where
  bool changed_ = false;
  Rng dice_{7};
  float* cell(int i, int j, bool swept, bool make);
  float peek(int i, int j, bool swept) const;
  void place(double x, double z);
  void run(const Context& ctx, double dt);
  double on_skin(const Solid& s, const Slimy& o) const;
  double lift(double x, double z, double r, double most, double share);
  bool root(const Context& ctx, Around& around, const Around::Thing& t, Drip& d, Rng& r) const;  // finds it a place on the underside
  void ooze(const Context& ctx, const Around& around, const Around::Thing& t, Slimy& s, double dt, bool sheds);
  double made_ = 0, dried_ = 0, elsewhere_ = 0;  // m3 that came, went, and fell on what is not the ground
  void tread(const Context& ctx, const Around& around, double dt);
};

// Whoever walks through slime.
constexpr int kPull = 11;  // a row of `rows`
class Mire {
 public:
  static double fastest(double deep);  // m/s at which one can walk in slime so deep
  void feet(int body, V3 left, V3 right);  // where the soles are, as the host sees them
  void step(Context& ctx, const Around& around, Slimes& slime, double dt);
  void rows(std::vector<float>& out) const;
  void pieces(std::vector<float>& out) const;
  bool draws() const { return std::any_of(walkers_.begin(), walkers_.end(), [](const auto& w) { return w.second.told; }); }
  Json save() const;
  void load(const Json& j);
  void clear() { walkers_.clear(), dice_.s = 5; }

 private:
  static constexpr int kStrings = 9;
  struct String {
    V3 off, foot;  // where it hangs on the sole, from its middle; where it comes out of what lies there
    double r = 0, most = 0, length = 0, age = 0, parted = -1;  // most: m at which it parts; parted: 0..1 as it draws back, below 0 while it is whole
    bool live = false;
  };
  struct Walker {
    double deep = 0, under[2] = {0, 0};
    bool told = false, drawn[2] = {false, false};
    V3 sole[2], stood[2];
    String strings[2][kStrings];
  };
  std::map<int, Walker> walkers_;
  Rng dice_{5};
  void draw(const Context& ctx, Slimes& slime, Walker& w, double dt);
};

class Acids {
 public:
  void spit(V3 at, V3 v, double volume);
  void step(Context& ctx, Around& around, const Draught& air, double dt);
  void publish(Context& ctx, double x, double z);  // the place its window goes with
  void present(const Context& ctx, Scene& scene) const;
  void told(Json& r) const;
  void clear();
  Json save() const;
  void load(const Json& s);
  bool empty() const { return tiles_.empty() && drops_.empty() && bubbles_.empty() && fumes_.empty(); }

 private:
  static constexpr int kSide = 32, kWindow = 384;
  static constexpr double kCell = .1;
  static constexpr size_t kDrops = 200, kBubbles = 420, kFumes = 90;
  struct Tile {
    std::vector<float> acid = std::vector<float>(size_t(kSide) * kSide, 0.f), eaten = acid, land;
    bool wet = false;
    double smokes = 0;
  };
  struct Drop {
    V3 p, v;
    double holds = 0;
  };
  struct Bubble {
    double x = 0, z = 0, r = 0, age = 0, life = 1;
  };
  struct Fume {
    V3 p, v;
    double r = .1, age = 0, life = 3;
  };
  std::map<std::pair<int, int>, Tile> tiles_;
  std::vector<Drop> drops_;
  std::vector<Bubble> bubbles_;
  std::vector<Fume> fumes_;
  std::vector<Json> burns_;
  double came_ = 0, used_ = 0, elsewhere_ = 0, eaten_ = 0, due_ = 0;
  int x0_ = 0, z0_ = 0;
  bool fresh_ = true, changed_ = false;
  Rng dice_{11};
  static size_t in(int i, int j) { return size_t(((j % kSide) + kSide) % kSide) * kSide + size_t(((i % kSide) + kSide) % kSide); }
  Tile* tile(int i, int j, bool make);
  void lie(double x, double z, double volume);
  void smoke(V3 at, double r);
  void eat(const Context& ctx, double dt);
  double level(const Context& ctx, double x, double z) const;
};

// Pieces of thread for the fine ones of a table of rows.
void lay_fine(const std::vector<float>& rows, const std::vector<float>& fine, std::vector<float>& out);

// Threads as a mesh of round tubes.
void tubes(const std::vector<float>& rows, bool slime, Mesh& m);

}  // namespace tessera::grime
