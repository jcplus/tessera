// The surface of the roads: where each one lies, how they meet, what they
// shed on each other and on the ground beside them, and how they age. The
// surface is cut out of the ground's own triangles, so the ground leaves out
// what lies under a road and no face is drawn twice.
#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "settlement.hpp"
#include "tessera/kernel/shape.hpp"
#include "tessera/rock/rock.hpp"

namespace tessera::settlement {

namespace {

constexpr double kReach = 6;        // how far beside a road its traces are followed
constexpr double kCurb = .15;       // height of a pavement above the carriage
constexpr double kCrown = .05;      // height of the middle of a road above its edges
constexpr size_t kMaxStones = 600;  // loose stones drawn on one map
constexpr int kStoneShapes = 4;

struct Rgb {
  double c[3];
};
Rgb rgb(uint32_t hex) {
  Rgb r;
  MeshBuilder::rgb(hex, 1, r.c);
  return r;
}
void blend(Rgb& a, const Rgb& b, double t) {
  t = clamp(t, 0, 1);
  for (int i = 0; i < 3; ++i) a.c[i] += (b.c[i] - a.c[i]) * t;
}
double hash(int a, int b, int c = 0) {
  uint32_t h = uint32_t(a) * 73856093u ^ uint32_t(b) * 19349663u ^ uint32_t(c) * 83492791u;
  h ^= h >> 13, h *= 0x5bd1e995u, h ^= h >> 15;
  return (h & 0xffff) / 65535.0;
}
double noise(double x, double z, double size, double layer) { return noise3({x / size, layer * 7.3, z / size}); }

// Union of two shapes given as metres inside each; corners between them are
// rounded over about k metres.
double join(double a, double b, double k) {
  double h = std::max(0.0, 1 - std::fabs(a - b) / k);
  return std::max(a, b) + h * h * k * .25;
}

struct Near {
  int road;
  float in, carriage;  // metres inside the whole width and the carriage, negative outside
  float o, t;          // metres left of the middle and along the line
};

class Pavement {
 private:
  const Context& ctx_;
  const Channel* wet_ = ctx_.find("weather.wet");
  const std::vector<Road>& roads_;
  int n_;

 public:
  std::vector<float> edge;  // metres inside any road; kBuried under a building
  Blocks blocks;            // cells that hold some road

  Pavement(const Context& ctx, const std::vector<Road>& roads, const std::vector<Site>& sites) : ctx_(ctx), roads_(roads), n_(ctx.n), blocks(ctx.n) {
    for (const Road& r : roads) wear_.push_back(wear_of(r));
    bridged_.assign(size_t(n_) * n_, 0);
    for (const Bridge& br : find_bridges(ctx, roads))
      for (const Area& a : fill_band(n_, br.path, br.width / 2 + 1.5)) bridged_[size_t(a.k)] = 1;
    find_near();
    combine();
    for (const Site& s : sites) {
      if (s.type == "gate") continue;
      double r = std::hypot(s.w, s.d) / 2 + 1;
      for (int z = std::max(0, int(s.z - r)); z <= std::min(n_ - 1, int(s.z + r) + 1); ++z)
        for (int x = std::max(0, int(s.x - r)); x <= std::min(n_ - 1, int(s.x + r) + 1); ++x)
          if (occupies(s, x, z)) edge[size_t(z) * n_ + x] = kBuried;
    }
    dig();
    blocks.fill(8, [&](int x, int z, int s) { return even(x, z, s); });
  }


  // Colour and cover of what roads leave on the ground.
  void spill(std::vector<float>& out) const {
    out.assign(size_t(n_) * n_ * 4, 0.f);
    for (int k = 0; k < n_ * n_; ++k) {
      double cover = 0;
      Rgb c{{0, 0, 0}};
      for (const Near& e : near(k)) {
        const Road& r = roads_[size_t(e.road)];
        const Surface& s = surface_of(r);
        if (has_pavement(r)) continue;
        double off = std::max(0.0, -double(e.in)), patch = noise(k % n_, k / n_, 2.2, 1);
        // Hard roads stand on a shoulder of earth and gravel; loose ones shed their own.
        double w = s.loose > .2 ? std::sqrt(s.loose) * std::exp(-off / (s.reach * .6)) * (.45 + .55 * patch)
                                : .75 * std::exp(-off * off / (s.reach * s.reach)) * (.6 + .4 * patch);
        blend(c, rgb(s.grain), w / std::max(1e-9, w + cover));
        cover = 1 - (1 - cover) * (1 - w);
      }
      for (int i = 0; i < 3; ++i) out[size_t(k) * 4 + i] = float(c.c[i]);
      out[size_t(k) * 4 + 3] = float(cover);
    }
  }

  Mesh mesh() {
    blocks.triangles(blocks.corners(true), [&](int a, int b, int c) { triangle(a, b, c); });
    for (size_t i = 0; i < roads_.size(); ++i) lines(int(i));
    out_.double_sided = true;
    if (!out_.film.empty()) out_.film.resize(out_.positions.size() / 3, 0.f);
    return std::move(out_);
  }

  // Stones that left a gravel road and lie beside it or on the next road.
  std::vector<std::pair<int, Instance>> stones() const {  // variant and place
    std::vector<std::pair<double, Instance>> found;
    for (int k = 0; k < n_ * n_; ++k) {
      if (edge[size_t(k)] >= kBuried) continue;
      double w = 0;
      for (const Near& e : near(k)) {
        const Surface& s = surface_of(roads_[size_t(e.road)]);
        if (s.stony && e.in < .2) w = std::max(w, s.loose * std::exp(-std::max(0.0, -double(e.in)) / s.reach));
      }
      int x = k % n_, z = k / n_;
      double h = hash(x, z, 5);
      if (h > .12 * w) continue;
      Instance in;
      in.x = float(clamp(x + hash(x, z, 6) - .5, 0, n_ - 1)), in.z = float(clamp(z + hash(x, z, 7) - .5, 0, n_ - 1));
      in.y = float(ctx_.height(in.x, in.z)), in.yaw = float(6.28 * hash(x, z, 8));
      in.sx = in.sy = in.sz = float(.2 + .34 * hash(x, z, 9)), in.y += in.sy * .12f;  // a third in the ground
      if (ctx_.depth(in.x, in.z) > .02) continue;
      found.push_back({h, in});
    }
    if (found.size() > kMaxStones) {
      std::nth_element(found.begin(), found.begin() + long(kMaxStones), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
      found.resize(kMaxStones);
    }
    std::vector<std::pair<int, Instance>> out;
    for (const auto& f : found) out.push_back({int(hash(int(f.second.x * 8), int(f.second.z * 8), 10) * kStoneShapes), f.second});
    return out;
  }

 private:
  enum Kind { kSurface, kHole, kHeap, kWalk };
  struct Span {
    const Near *from, *to;
    const Near* begin() const { return from; }
    const Near* end() const { return to; }
  };

  std::vector<double> wear_;
  std::vector<uint8_t> bridged_;
  std::vector<uint32_t> start_;
  std::vector<Near> near_;
  std::vector<float> drive_, walk_;  // metres inside any carriage; inside any road with pavements
  Mesh out_;
  struct Key {
    uint64_t look;
    long long x, z;
    bool operator==(const Key& o) const { return look == o.look && x == o.x && z == o.z; }
  };
  struct KeyHash {
    size_t operator()(const Key& k) const { return size_t((k.look * 0x9e3779b97f4a7c15ull ^ uint64_t(k.x)) * 0x9e3779b97f4a7c15ull ^ uint64_t(k.z) * 0xc2b2ae3d27d4eb4full); }
  };
  std::unordered_map<Key, uint32_t, KeyHash> ids_;

  Span near(int k) const { return {near_.data() + start_[size_t(k)], near_.data() + start_[size_t(k) + 1]}; }
  const Near* at(int k, int road) const {
    for (const Near& e : near(k))
      if (e.road == road) return &e;
    return nullptr;
  }
  // The more important road first; between equals the earlier one.
  bool before(int a, int b) const {
    int ca = roads_[size_t(a)].cls, cb = roads_[size_t(b)].cls;
    return ca != cb ? ca < cb : a < b;
  }

  // The middle line of a road with points a metre apart.
  struct Line {
    std::vector<Vec2> p;
    double limit;
    int count() const { return int(p.size()); }
    Vec2 at(double t, double o) const {  // metres along and to the left
      t = clamp(t, 0, count() - 1);
      int i = std::min(count() - 2, int(t)), a = std::max(0, i - 1), b = std::min(count() - 1, i + 2);
      double f = t - i, dx = p[size_t(b)].x - p[size_t(a)].x, dz = p[size_t(b)].z - p[size_t(a)].z, l = std::max(1e-9, std::hypot(dx, dz));
      const Vec2 &u = p[size_t(i)], &v = p[size_t(i) + 1];
      return {clamp(u.x + (v.x - u.x) * f - dz / l * o, 0, limit), clamp(u.z + (v.z - u.z) * f + dx / l * o, 0, limit)};
    }
  };
  // On this road and away from any crossing or bridge deck.
  bool clear(int road, Vec2 p, double room) const {
    int k = ctx_.index(p.x, p.z);
    if (bridged_[size_t(k)]) return false;
    const Near* me = at(k, road);
    if (!me || me->carriage < -.3f) return false;
    for (const Near& q : near(k))
      if (q.road != road && roads_[size_t(q.road)].cls != kPath && q.carriage > -room) return false;
    return true;
  }

  // Holes where a surface gave way; they need the fine grid.
  struct Hole {
    Vec2 p;
    double r;
  };
  std::vector<int> holed_;  // index into holes_ per grid point, -1 for none
  std::vector<Hole> holes_;
  void dig() {
    holed_.assign(size_t(n_) * n_, -1);
    for (int i = 0; i < int(roads_.size()); ++i) {
      const Road& r = roads_[size_t(i)];
      const double w = wear_[size_t(i)], half = std::min(kRoads[r.cls].carriage, r.width) / 2;
      if (w <= .45 || has_pavement(r) || half <= 1.2) continue;
      const Line line{resample(r.path, 1), double(n_ - 1)};
      for (int j = 0; j * 13 + 6 < line.count(); ++j) {
        if (hash(i, j, 11) >= w - .45) continue;
        Vec2 p = line.at(j * 13 + 6 + 6 * (hash(i, j, 12) - .5), (hash(i, j, 13) - .5) * 1.1 * half);
        double size = .6 + .45 * hash(i, j, 14);
        if (!clear(i, p, 2)) continue;
        for (int z = std::max(0, int(p.z) - 2); z <= std::min(n_ - 1, int(p.z) + 3); ++z)
          for (int x = std::max(0, int(p.x) - 2); x <= std::min(n_ - 1, int(p.x) + 3); ++x) holed_[size_t(z) * n_ + x] = int(holes_.size());
        holes_.push_back({p, size});
      }
    }
  }

  // Whether a block can be drawn by its corners and middle alone: level to a
  // centimetre, its borders straight, nothing blending in.
  bool even(int x, int z, int s) const {
    const int a = z * n_ + x;
    if (s == 1) {
      for (int k : {a, a + 1, a + n_, a + n_ + 1})
        if (inside(k) > 0) return true;
      return false;
    }
    const Channel *h = ctx_.find("terrain.height"), *water = ctx_.find("hydro.depth");
    auto node = [&](int i, int j) { return size_t(a + j * n_ + i); };
    int road = -1;
    bool any = false;
    for (int j = 0; j <= s; ++j)
      for (int i = 0; i <= s; ++i) {
        size_t k = node(i, j);
        if (edge[k] >= kBuried || holed_[k] >= 0 || (water && water->data[k] > kWet)) return false;
        any |= edge[k] > 0;
        const Near* best = nullptr;
        for (const Near& e : near(int(k)))
          if (!best || e.in > best->in) best = &e;
        if (!best) continue;
        if (road < 0) road = best->road;
        const Surface& own = surface_of(roads_[size_t(best->road)]);
        if (own.loose > .2 && s > 2) return false;
        for (const Near& e : near(int(k))) {
          const Surface& q = surface_of(roads_[size_t(e.road)]);
          if (&q != &own && (e.in > -1.5 || (q.loose > .2 && e.in > (s > 2 ? -5 : -2)))) return false;
        }
      }
    if (!any) return false;
    auto straight = [&](auto&& f, double tolerance) { return blocks.straight(x, z, s, f, tolerance); };
    auto crossed = [&](const std::vector<float>& f) {
      bool in = false, out = false;
      for (int j = 0; j <= s; ++j)
        for (int i = 0; i <= s; ++i) (f[node(i, j)] > 0 ? in : out) = true;
      return in && out;
    };
    if (h && !straight([&](size_t k) { return double(h->data[k]); }, .012)) return false;
    if (!straight([&](size_t k) { return clamp(edge[k] * .1, 0, kCrown); }, .03)) return false;
    if (s > 2 && crossed(edge)) return false;  // the ground beside a road shows what it shed
    for (const auto* f : {&edge, &drive_, &walk_})
      if (crossed(*f) && !straight([&](size_t k) { return double((*f)[k]); }, .03)) return false;
    double mean = 0;
    for (size_t k : {node(0, 0), node(s, 0), node(0, s), node(s, s)}) mean += colour(road, int(k)).c[0] / 4;
    if (std::fabs(colour(road, int(node(s / 2, s / 2))).c[0] - mean) > .03) return false;
    return true;
  }

  void find_near() {
    std::vector<std::pair<int, Near>> all;
    std::vector<float> best(size_t(n_) * n_, 1e9f);
    std::vector<Near> hit(best.size());
    std::vector<int> cells;
    for (size_t i = 0; i < roads_.size(); ++i) {
      const Road& r = roads_[i];
      const double half = r.width / 2, reach = half + kReach, side = has_pavement(r) ? (r.width - kRoads[r.cls].carriage) / 2 : 0;
      double along = 0;
      for (size_t j = 1; j < r.path.size(); ++j) {
        Vec2 a = r.path[j - 1], b = r.path[j];
        double dx = b.x - a.x, dz = b.z - a.z, l = std::hypot(dx, dz);
        if (l < 1e-9) continue;
        dx /= l, dz /= l;
        for (int z = std::max(0, int(std::min(a.z, b.z) - reach)); z <= std::min(n_ - 1, int(std::max(a.z, b.z) + reach) + 1); ++z)
          for (int x = std::max(0, int(std::min(a.x, b.x) - reach)); x <= std::min(n_ - 1, int(std::max(a.x, b.x) + reach) + 1); ++x) {
            double t = clamp((x - a.x) * dx + (z - a.z) * dz, 0, l), d = std::hypot(x - a.x - dx * t, z - a.z - dz * t);
            size_t k = size_t(z) * n_ + x;
            if (d > reach || d >= best[k]) continue;
            if (best[k] > 1e8f) cells.push_back(int(k));
            best[k] = float(d);
            double o = (z - a.z) * dx - (x - a.x) * dz;
            // Past its end a road closes quickly, so that one that joins another
            // leaves no mark on the far side.
            double past = 0, ahead = (x - a.x) * dx + (z - a.z) * dz;
            if (j == 1) past = std::max(past, -ahead);
            if (j + 1 == r.path.size()) past = std::max(past, ahead - l);
            hit[k] = {int(i), float(half - d - 1.5 * past), float(half - side - d - 1.5 * past), float(o < 0 ? -d : d), float(along + t)};
          }
        along += l;
      }
      const Surface& s = surface_of(r);
      for (int k : cells) {
        Near e = hit[size_t(k)];
        if (!side) {  // the edge of a road without kerbs frays
          double amount = std::min(s.fray * (s.loose > .2 ? .5 + .5 * wear_[i] : wear_[i]), .35 * half);
          e.in += float(amount * (2 * noise(k % n_, k / n_, 3.1, 2) - 1) * clamp((half + 2 - std::fabs(e.in)) / 2, 0, 1));
          e.carriage = e.in;
        }
        all.push_back({k, e});
        best[size_t(k)] = 1e9f;
      }
      cells.clear();
    }
    start_.assign(size_t(n_) * n_ + 1, 0);
    for (const auto& [k, e] : all) ++start_[size_t(k) + 1];
    for (size_t k = 1; k < start_.size(); ++k) start_[k] += start_[k - 1];
    near_.resize(all.size());
    auto next = start_;
    for (const auto& [k, e] : all) near_[next[size_t(k)]++] = e;
  }

  void combine() {
    edge.assign(size_t(n_) * n_, float(-kReach));
    drive_ = walk_ = edge;
    const Channel* h = ctx_.find("terrain.height");
    for (int k = 0; k < n_ * n_; ++k) {
      double e = -kReach, d = -kReach, w = -kReach, ke = 0, kd = 0, kw = 0;
      // Corners are only rounded where the ground can carry a road.
      int x = k % n_, z = k / n_;
      double steep = 0;
      for (int q : {std::max(0, x - 1) + z * n_, std::min(n_ - 1, x + 1) + z * n_, x + std::max(0, z - 1) * n_, x + std::min(n_ - 1, z + 1) * n_})
        if (h) steep = std::max(steep, std::fabs(double(h->data[size_t(q)]) - h->data[size_t(k)]));
      const double round = clamp((.6 - steep) / .3, 0, 1);
      for (const Near& q : near(k)) {
        const Road& r = roads_[size_t(q.road)];
        double corner = std::max(.01, round * std::min(6.0, 1.1 * r.width));
        e = ke ? join(e, q.in, std::min(ke, corner)) : q.in, ke = ke ? std::min(ke, corner) : corner;
        if (r.cls != kPath) d = kd ? join(d, q.carriage, std::min(kd, corner)) : q.carriage, kd = kd ? std::min(kd, corner) : corner;
        if (has_pavement(r)) w = kw ? join(w, q.in, std::min(kw, corner)) : q.in, kw = kw ? std::min(kw, corner) : corner;
      }
      edge[size_t(k)] = float(std::max(e, d)), drive_[size_t(k)] = float(d), walk_[size_t(k)] = float(w);
    }
  }

  // How much loose material of other roads lies on this one, 0..1. Grains
  // scatter off the edge and wheels carry them along; on a hard surface
  // traffic sweeps the middle clean.
  double shed(int road, int k, uint32_t& grain) const {
    const Surface& s = surface_of(roads_[size_t(road)]);
    const bool hard = s.loose < .2;
    const Near* me = at(k, road);
    double most = 0;
    for (const Near& e : near(k)) {
      const Road& q = roads_[size_t(e.road)];
      const Surface& t = surface_of(q);
      if (e.road == road || t.loose < .2 || &t == &s) continue;
      double track = (hard ? 1.2 + 1.8 * t.loose : 1.5) * std::min(1.0, q.width / 3.5);
      double amount = t.loose * (hard ? 1 : .5) * std::exp(-std::max(0.0, -double(e.in)) / track);
      if (hard && me) amount *= std::exp(-std::max(0.0, double(me->carriage)) / 2.4);
      if (amount > most) most = amount, grain = t.grain;
    }
    return most;
  }

  // How a road's surface looks at a grid point: its own material and age,
  // earth from beside it and what its neighbours have shed or tracked on to it.
  Rgb colour(int road, int k) const {
    const Road& r = roads_[size_t(road)];
    const Surface& s = surface_of(r);
    const double w = wear_[size_t(road)], x = k % n_, z = k / n_;
    const bool hard = s.loose < .2;
    Rgb c = rgb(s.color);
    if (hard) blend(c, rgb(0x97948b), .4 * w + .25 * w * (noise(x, z, 4, 3) - .5));
    double shade = 1 + (hard ? .05 + .14 * w : .14) * (2 * noise(x, z, 2.6, 4) - 1);
    const Near* me = at(k, road);
    if (me && !hard) shade *= 1.03 - .13 * std::exp(-std::pow((std::fabs(me->o) - 1) / .6, 2));  // wheels press the stones down
    for (double& v : c.c) v *= shade;
    if (!has_pavement(r)) {
      const Channel* cover = ctx_.find("terrain.cover");
      const float* g = cover ? cover->cell(k) : nullptr;
      bool bare = g && g[3] > .3f && g[1] <= g[0];  // grass holds the soil, sand and mud wash over
      Rgb soil = bare ? Rgb{{g[0], g[1], g[2]}} : rgb(hard ? s.grain : 0x8d7d57);
      double in = std::max(0.0, double(edge[size_t(k)] >= kBuried ? 0 : edge[size_t(k)]));
      blend(c, soil, (bare ? .85 : .5) * (.4 + .6 * w) * std::exp(-in / (bare ? .9 : .45)) * (.4 + .6 * noise(x, z, 1.7, 5)));
    }
    uint32_t grain = 0;
    double amount = shed(road, k, grain);
    if (amount > 0) blend(c, rgb(grain), .8 * amount * (.4 + .6 * noise(x, z, 1.9, 6)));
    if (wet_)
      for (double& v : c.c) v *= 1 - .3 * wet_->data[size_t(k)];
    return c;
  }

  struct Tri {
    int v[3];
    double y[3];
    bool deck;
  };

  // One vertex of a piece, shared with the pieces around it that look alike.
  uint32_t vertex(const Tri& t, const std::array<double, 3>& w, int road, Kind kind, double up, const Rgb look[3], P3* at = nullptr) {
    P3 p{0, up, 0};
    Rgb c{{0, 0, 0}};
    for (int i = 0; i < 3; ++i) {
      int k = t.v[i];
      p[0] += w[size_t(i)] * (k % n_), p[1] += w[size_t(i)] * t.y[i], p[2] += w[size_t(i)] * (k / n_);
      for (int j = 0; j < 3; ++j) c.c[j] += w[size_t(i)] * look[i].c[j];
    }
    if (at) *at = p;
    Key key{(uint64_t(road) << 8) | (uint64_t(kind) << 1) | uint64_t(t.deck), std::llround(p[0] * 4096), std::llround(p[2] * 4096)};
    auto [it, added] = ids_.emplace(key, uint32_t(out_.positions.size() / 3));
    if (!added) return it->second;
    push(p, c);
    if (wet_) {
      // Loose stones and earth let water sink in.
      double film = 0;
      for (int i = 0; i < 3; ++i) film += w[size_t(i)] * wet_->data[size_t(t.v[i])];
      out_.film.resize(out_.positions.size() / 3 - 1, 0.f);
      out_.film.push_back(float(film * (surface_of(roads_[size_t(road)]).loose < .2 ? 1 : .45)));
    }
    double nx = 0, nz = 0;
    for (int i = 0; i < 3; ++i) {
      int x = t.v[i] % n_, z = t.v[i] / n_;
      const auto& h = ctx_.find("terrain.height")->data;
      auto y = [&](int a, int b) { return double(h[size_t(std::clamp(b, 0, n_ - 1)) * n_ + std::clamp(a, 0, n_ - 1)]); };
      nx += w[size_t(i)] * (y(x - 1, z) - y(x + 1, z)) / 2, nz += w[size_t(i)] * (y(x, z - 1) - y(x, z + 1)) / 2;
    }
    normal(nx, 1, nz);
    return it->second;
  }
  void push(const P3& p, const Rgb& c) {
    for (double v : p) out_.positions.push_back(float(v));
    for (double v : c.c) out_.colors.push_back(float(std::pow(clamp(v, 0, 1), 2.2)));
  }
  void normal(double x, double y, double z) {
    double l = std::sqrt(x * x + y * y + z * z);
    for (double v : {x, y, z}) out_.normals.push_back(float(v / l));
  }
  void emit(const Tri& t, const Piece& p, int road, Kind kind, double up, const Rgb look[3], const double* sink = nullptr) {
    if (!p.count) return;
    uint32_t id[16];
    for (int i = 0; i < p.count; ++i) {
      double crown = 0;
      for (int j = 0; j < 3; ++j) crown += p.at[size_t(i)][size_t(j)] * inside(t.v[j]);
      double drop = sink ? clamp(p.value(i, sink) * .16, 0, .08) : 0;
      id[i] = vertex(t, p.at[size_t(i)], road, kind, up + clamp(crown * .1, 0, kCrown) - drop, look);
    }
    for (int i = 1; i + 1 < p.count; ++i)
      if (id[0] != id[i] && id[i] != id[i + 1] && id[0] != id[i + 1]) out_.indices.insert(out_.indices.end(), {id[0], id[i], id[i + 1]});
  }
  double inside(int k) const { return edge[size_t(k)] >= kBuried ? -1 : edge[size_t(k)]; }

  // Upright faces where a raised pavement ends: along the zero line of f.
  void step(const Tri& t, const Piece& p, const double f[3], uint32_t colour) {
    for (int i = 0; i < p.count; ++i) {
      int j = (i + 1) % p.count;
      if (std::fabs(p.value(i, f)) > 1e-6 || std::fabs(p.value(j, f)) > 1e-6) continue;
      Rgb c[3] = {rgb(colour), rgb(colour), rgb(colour)};
      P3 a{}, b{};
      double ca = 0, cb = 0;
      for (int v = 0; v < 3; ++v) {
        double in = inside(t.v[v]), x = t.v[v] % n_, z = t.v[v] / n_;
        double wa = p.at[size_t(i)][size_t(v)], wb = p.at[size_t(j)][size_t(v)];
        a[0] += wa * x, a[1] += wa * t.y[v], a[2] += wa * z, b[0] += wb * x, b[1] += wb * t.y[v], b[2] += wb * z;
        ca += wa * in, cb += wb * in;
      }
      a[1] += clamp(ca * .1, 0, kCrown), b[1] += clamp(cb * .1, 0, kCrown);
      uint32_t id = uint32_t(out_.positions.size() / 3);
      P3 a1 = a, b1 = b;
      a1[1] += kCurb, b1[1] += kCurb;
      push(a, c[0]), push(b, c[0]), push(b1, c[0]), push(a1, c[0]);
      for (int q = 0; q < 4; ++q) normal(-(b[2] - a[2]), 0, b[0] - a[0]);
      out_.indices.insert(out_.indices.end(), {id, id + 1, id + 2, id, id + 2, id + 3});
    }
  }

  // The surface of one road, with its holes cut in.
  void surface(const Tri& t, const Piece& p, int road) {
    if (!p.count) return;
    const Surface& s = surface_of(roads_[size_t(road)]);
    Rgb look[3];
    for (int i = 0; i < 3; ++i) look[i] = colour(road, t.v[i]);
    double sink[3], lost[3];
    int hole = t.deck ? -1 : holed_[size_t(t.v[0])];
    uint32_t grain = 0;
    for (int i = 0; i < 3; ++i) {
      int x = t.v[i] % n_, z = t.v[i] / n_;
      if (hole >= 0 && holed_[size_t(t.v[i])] == hole) sink[i] = holes_[size_t(hole)].r - std::hypot(x - holes_[size_t(hole)].p.x, z - holes_[size_t(hole)].p.z) + .3 * (hash(x, z, 15) - .5);
      else sink[i] = -1;
      lost[i] = shed(road, t.v[i], grain) + .7 * (hash(x, z, 16) - .5) - .42;
    }
    Piece rest = p;
    if (Piece low = p.keep(sink, 1); low.count) {
      Rgb worn[3] = {look[0], look[1], look[2]};
      for (Rgb& c : worn) blend(c, rgb(s.loose < .2 ? 0x6f675a : 0x5c4c37), .6);
      emit(t, low, road, kHole, 0, worn, sink);
      rest = p.keep(sink, -1);
    }
    if (Piece heap = grain ? rest.keep(lost, 1) : Piece(); heap.count) {  // patches of what the other road lost
      Rgb over[3] = {look[0], look[1], look[2]};
      for (Rgb& c : over) blend(c, rgb(grain), .7);
      emit(t, heap, road, kHeap, 0, over);
      rest = rest.keep(lost, -1);
    }
    emit(t, rest, road, kSurface, 0, look);
  }

  // Height of the drawn surface at a point.
  double top(double x, double z) const {
    int i = std::clamp(int(x), 0, n_ - 2), j = std::clamp(int(z), 0, n_ - 2), k = j * n_ + i;
    double u = x - i, v = z - j, in = (inside(k) * (1 - u) + inside(k + 1) * u) * (1 - v) + (inside(k + n_) * (1 - u) + inside(k + n_ + 1) * u) * v;
    double deep = ctx_.depth(x, z);
    return ctx_.height(x, z) + (deep > kWet ? deep + .5 : 0) + clamp(in * .1, 0, kCrown);
  }
  // Paint and cracks: thin strips just above the surface. Cutting them into it
  // would take many times the faces.
  void strip(const Vec2& a0, const Vec2& a1, const Vec2& b0, const Vec2& b1, const Rgb& c) {
    uint32_t id = uint32_t(out_.positions.size() / 3);
    for (const Vec2* p : {&a0, &a1, &b1, &b0}) push({p->x, top(p->x, p->z) + .025, p->z}, c), normal(0, 1, 0);
    out_.indices.insert(out_.indices.end(), {id, id + 1, id + 2, id, id + 2, id + 3});
  }
  void lines(int road) {
    const Road& r = roads_[size_t(road)];
    const RoadClass& rc = kRoads[r.cls];
    const Surface& s = surface_of(r);
    if (s.loose > .2) return;
    const double w = wear_[size_t(road)], half = std::min(rc.carriage, r.width) / 2;
    const Line line{resample(r.path, 1), double(n_ - 1)};
    const int count = line.count();
    if (count < 3) return;
    auto point = [&](double t, double o) { return line.at(t, o); };
    auto open = [&](Vec2 p) { return clear(road, p, 1.2); };
    auto paint = [&](double t0, double t1, double o0, double o1, uint32_t colour) {
      if (!open(point(t0, o0)) || !open(point(t1, o1)) || !open(point((t0 + t1) / 2, (o0 + o1) / 2))) return;
      Vec2 m = point(t0, o0);
      Rgb c = colour_at(road, m);
      blend(c, rgb(colour), 1 - .8 * w * (.5 + noise(m.x, m.z, 3, 7)));
      strip(point(t0, o0), point(t0, o1), point(t1, o0), point(t1, o1), c);
    };
    for (int t = 0; rc.lanes && t + 2 < count; t += 2) {
      if (rc.lanes >= 4)
        for (int d : {-1, 1}) paint(t, t + 2, d * .175 - .075, d * .175 + .075, 0xe2b53c);
      if (t % 6 == 0) {
        if (rc.lanes >= 4)
          for (int d : {-1, 1}) paint(t, t + 2, d * half / 2 - .07, d * half / 2 + .07, 0xf2f2f0);
        else paint(t, t + 2, -.07, .07, 0xf2f2f0);
      }
      if (rc.edges)
        for (int d : {-1, 1}) paint(t, t + 2, d * (half - .285) - .065, d * (half - .285) + .065, 0xf2f2f0);
    }
    if (w < .12) return;
    // Cracks run in from one side, closer, longer and wider with age.
    const double gap = 26 - 20 * w;
    for (int i = 0; i * gap < count; ++i) {
      if (hash(road, i, 3) > .3 + .7 * w) continue;
      double where = (i + .6 * (hash(road, i, 1) - .5)) * gap, from = hash(road, i, 2) < .5 ? -1 : 1, span = half * (.5 + 1.4 * w) * (.6 + .8 * hash(road, i, 10));
      span = std::min(span, 2 * half - .1);
      const int steps = std::max(2, int(std::ceil(span / .9)));
      auto node = [&](int q) { return where + .9 * (hash(road * 31 + i, q, 4) - .5); };
      for (int q = 0; q < steps; ++q) {
        auto wide = [&](int e) { return (.02 + .035 * w) * (1 - .85 * double(e) / steps); };
        double o0 = from * (half - .05 - span * q / steps), o1 = from * (half - .05 - span * (q + 1) / steps), t0 = node(q), t1 = node(q + 1);
        if (!open(point(t0, o0)) || !open(point(t1, o1))) break;
        Rgb c = colour_at(road, point(t0, o0));
        blend(c, rgb(0x1c1c1d), .7);
        strip(point(t0 - wide(q), o0), point(t0 + wide(q), o0), point(t1 - wide(q + 1), o1), point(t1 + wide(q + 1), o1), c);
      }
    }
  }
  Rgb colour_at(int road, Vec2 p) const { return colour(road, ctx_.index(p.x, p.z)); }

  // Shares a piece out among the roads that reach it. The tougher road keeps
  // its shape and the looser one fills in around it; where loose material
  // meets a road it creeps over the edge.
  void share(const Tri& t, Piece p, bool carriage) {
    if (!p.count) return;
    std::vector<std::pair<int, double>> found;
    for (int k : t.v)
      for (const Near& e : near(k)) {
        if (carriage && roads_[size_t(e.road)].cls == kPath) continue;
        auto it = std::find_if(found.begin(), found.end(), [&](const auto& f) { return f.first == e.road; });
        double in = carriage ? e.carriage : e.in;
        if (it == found.end()) found.push_back({e.road, in});
        else it->second = std::max(it->second, in);
      }
    if (found.empty()) return;
    auto best = *std::max_element(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    found.erase(std::remove_if(found.begin(), found.end(), [&](const auto& f) { return f.second < -1.5 && f.first != best.first; }), found.end());
    std::sort(found.begin(), found.end(), [&](const auto& a, const auto& b) { return before(a.first, b.first); });
    bool alike = true;
    for (const auto& f : found) {
      const Road &a = roads_[size_t(f.first)], &b = roads_[size_t(found[0].first)];
      alike &= a.surface == b.surface && a.age == b.age && a.cls == b.cls;
    }
    if (alike) return surface(t, p, best.first);
    for (size_t i = 0; i + 1 < found.size() && p.count; ++i) {
      double f[3];
      for (int j = 0; j < 3; ++j) {
        const Near* e = at(t.v[j], found[i].first);
        double creep = 0;
        for (size_t q = i + 1; q < found.size(); ++q)
          if (const Near* other = at(t.v[j], found[q].first))
            creep = std::max(creep, surface_of(roads_[size_t(found[q].first)]).loose * clamp(1 + other->in, 0, 1));
        f[j] = (e ? double(carriage ? e->carriage : e->in) : -kReach) - 1.5 * creep * hash(t.v[j] % n_, t.v[j] / n_, 8);
      }
      surface(t, p.keep(f, 1), found[i].first);
      p = p.keep(f, -1);
    }
    surface(t, p, found.back().first);
  }

  void triangle(int a, int b, int c) {
    Tri t{{a, b, c}, {0, 0, 0}, false};
    double e[3], d[3], w[3];
    bool any = false;
    for (int i = 0; i < 3; ++i) {
      size_t k = size_t(t.v[i]);
      e[i] = inside(t.v[i]), d[i] = drive_[k], w[i] = walk_[k];
      any |= e[i] > 0;
    }
    if (!any) return;
    const Channel *h = ctx_.find("terrain.height"), *water = ctx_.find("hydro.depth");
    bool on_bridge = false;
    for (int i = 0; i < 3; ++i) {
      size_t k = size_t(t.v[i]);
      double deep = water ? water->data[k] : 0;
      t.y[i] = h ? h->data[k] : 0;
      if (deep > kWet) {
        t.y[i] += deep + .5, t.deck = true;
        on_bridge |= bridged_[k] != 0;
      }
    }
    if (on_bridge) return;  // drawn by present_bridges instead of a flat deck
    Piece p = Piece::whole().keep(e, 1);
    share(t, p.keep(d, 1), true);
    Piece rest = p.keep(d, -1), raised = rest.keep(w, 1);
    if (raised.count) {
      Rgb look[3];
      for (int i = 0; i < 3; ++i) {
        look[i] = rgb(0xb8b3a9);
        for (double& v : look[i].c) v *= .95 + .1 * noise(t.v[i] % n_, t.v[i] / n_, 3, 9);
      }
      emit(t, raised, 0, kWalk, kCurb, look);
      step(t, raised, d, 0x9a968e);
      step(t, raised, w, 0x9a968e);
    }
    share(t, rest.keep(w, -1), false);
  }
};

}  // namespace

const Surface& surface_of(const Road& r) { return kSurfaces[r.surface >= 0 ? r.surface : kRoads[r.cls].surface]; }

int surface_index(const std::string& id) {
  for (int i = 0; i < int(std::size(kSurfaces)); ++i)
    if (id == kSurfaces[i].id) return i;
  return -1;
}

bool has_pavement(const Road& r) { return r.width > kRoads[r.cls].carriage + 1 && surface_of(r).loose < .2; }

double wear_of(const Road& r) {
  double t = r.age / surface_of(r).life;
  return 1 - std::exp(-t * t);
}

void mark_ground(Context& ctx, const std::vector<Road>& roads, const std::vector<Site>& sites) {
  if (roads.empty() && sites.empty()) {
    ctx.channels.erase("settlement.edge"), ctx.channels.erase("settlement.spill");
    return;
  }
  Pavement p(ctx, roads, sites);
  p.spill(ctx.channel("settlement.spill", 4).data);
  Channel& edge = ctx.channel("settlement.edge", 2);
  for (size_t k = 0; k < p.edge.size(); ++k) edge.data[k * 2] = p.edge[k], edge.data[k * 2 + 1] = p.blocks.size[k];
}

void present_roads(const Context& ctx, const std::vector<Road>& roads, const std::vector<Site>& sites, Scene& scene) {
  if (roads.empty() || !ctx.find("terrain.height")) return;
  Pavement p(ctx, roads, sites);
  Mesh m = p.mesh();
  m.name = "settlement.roads";
  m.material = {.78f, 0, 0, .35f};
  if (!m.indices.empty()) scene.add(std::move(m));
  auto stones = p.stones();
  if (stones.empty()) return;
  for (int v = 0; v < kStoneShapes; ++v) {
    const std::string name = "settlement.stone." + std::to_string(v);
    std::vector<Instance> of;
    for (const auto& s : stones)
      if (s.first == v) of.push_back(s.second);
    if (of.empty()) continue;
    static const Design gravel = rock::read(Json::parse(R"({"archetype":"shard","pattern":"limestone"})"));
    Mesh m = *rock::cached(gravel, .1, uint32_t(v), 32);
    m.name = name;
    scene.add(std::move(m));
    scene.instances[name] = std::move(of);
  }
}

}  // namespace tessera::settlement
