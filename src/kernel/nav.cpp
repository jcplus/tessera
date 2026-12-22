// Shared navigation: mover-typed cost fields, A*, flow fields, and 2D ORCA avoidance.
#include "tessera/kernel/nav.hpp"

#include <algorithm>
#include <cmath>
#include <queue>
#include <unordered_map>

#include "tessera/kernel/blocks.hpp"
#include "tessera/kernel/clip.hpp"
#include "tessera/kernel/grid.hpp"
#include "tessera/kernel/solid.hpp"

namespace tessera::nav {

namespace {

const Mover kMovers[] = {
    {"foot", 1.65, 0.08, 0.65, 1.00, 1.25, 0.70, 2.00, 0.28},
    {"hoof", 1.80, 0.35, 1.00, 0.90, 1.15, 0.60, 1.50, 0.45},
    {"paw", 2.20, 0.25, 1.05, 0.85, 1.10, 0.45, 1.80, 0.30},
    {"wader", 1.50, 1.10, 0.90, 1.00, 1.00, 0.80, 0.90, 0.35},
    {"swim", 1.40, 100.0, 1.00, 1.00, 1.00, 0.10, 0.10, 0.40},
};

struct Vec {
  double x = 0, z = 0;
};
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.z + b.z}; }
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.z - b.z}; }
Vec operator*(Vec a, double s) { return {a.x * s, a.z * s}; }
double dot(Vec a, Vec b) { return a.x * b.x + a.z * b.z; }
double det(Vec a, Vec b) { return a.x * b.z - a.z * b.x; }
double len2(Vec a) { return a.x * a.x + a.z * a.z; }
double len(Vec a) { return std::hypot(a.x, a.z); }

struct Line {
  Vec point;
  Vec dir;  // feasible half-plane lies to the left of dir: det(dir, v - point) >= 0
};

bool lp1(const std::vector<Line>& lines, size_t line_no, double radius, Vec opt, bool dir_opt, Vec& result) {
  double dp = dot(lines[line_no].point, lines[line_no].dir);
  double disc = dp * dp + radius * radius - len2(lines[line_no].point);
  if (disc < 0) return false;
  double sq = std::sqrt(disc);
  double t_left = -dp - sq, t_right = -dp + sq;
  for (size_t i = 0; i < line_no; ++i) {
    double denom = det(lines[line_no].dir, lines[i].dir);
    double num = det(lines[i].dir, lines[line_no].point - lines[i].point);
    if (std::fabs(denom) <= 1e-7) {
      if (num < 0) return false;
      continue;
    }
    double t = num / denom;
    if (denom >= 0) t_right = std::min(t_right, t);
    else t_left = std::max(t_left, t);
    if (t_left > t_right) return false;
  }
  if (dir_opt) {
    result = lines[line_no].point + lines[line_no].dir * (dot(opt, lines[line_no].dir) > 0 ? t_right : t_left);
  } else {
    double t = dot(lines[line_no].dir, opt - lines[line_no].point);
    t = std::clamp(t, t_left, t_right);
    result = lines[line_no].point + lines[line_no].dir * t;
  }
  return true;
}

size_t lp2(const std::vector<Line>& lines, double radius, Vec opt, bool dir_opt, Vec& result) {
  if (dir_opt) result = opt * radius;
  else if (len2(opt) > radius * radius) result = opt * (radius / len(opt));
  else result = opt;
  for (size_t i = 0; i < lines.size(); ++i) {
    if (det(lines[i].dir, lines[i].point - result) > 0) {
      Vec tmp = result;
      if (!lp1(lines, i, radius, opt, dir_opt, result)) {
        result = tmp;
        return i;
      }
    }
  }
  return lines.size();
}

void lp3(const std::vector<Line>& lines, size_t begin_line, double radius, Vec& result) {
  double distance = 0;
  for (size_t i = begin_line; i < lines.size(); ++i) {
    if (det(lines[i].dir, lines[i].point - result) > distance) {
      std::vector<Line> proj;
      proj.reserve(i);
      for (size_t j = 0; j < i; ++j) {
        Line l;
        double d = det(lines[i].dir, lines[j].dir);
        if (std::fabs(d) <= 1e-7) {
          if (dot(lines[i].dir, lines[j].dir) > 0) continue;
          l.point = (lines[i].point + lines[j].point) * 0.5;
        } else {
          l.point = lines[i].point + lines[i].dir * (det(lines[j].dir, lines[i].point - lines[j].point) / d);
        }
        Vec dir = lines[j].dir - lines[i].dir;
        double dl = len(dir);
        if (dl < 1e-9) continue;
        l.dir = dir * (1.0 / dl);
        proj.push_back(l);
      }
      Vec tmp = result;
      Vec opt{-lines[i].dir.z, lines[i].dir.x};
      if (lp2(proj, radius, opt, true, result) < proj.size()) result = tmp;
      distance = det(lines[i].dir, lines[i].point - result);
    }
  }
}

constexpr double kRolls = .2;     // m/s from which a body is something to get away from, below it is in the way
constexpr double kStride = .35;   // what lies lower is stepped over, m
constexpr double kHeadroom = 2;   // what hangs higher is walked under, m
constexpr double kDrop = 3;      // m down to the next cell from which it is a fall
constexpr double kBrinkCost = 6;  // added to a metre along such a brink
constexpr double kAdrift = 1.2;   // m of water in which a body is nobody's obstacle

// Calls use(solid, speed over the ground) for each body on land.
template <class Use>
void on_land(const Context& ctx, Use use) {
  auto it = ctx.records.find("physics.bodies");
  if (it == ctx.records.end()) return;
  for (const Json& b : it->second.items()) {
    if (b.flag("upright", false)) continue;  // it goes by itself and is nobody's obstacle
    const Solid s = solid_of(b);
    if (s.p.x < 0 || s.p.z < 0 || s.p.x > ctx.n - 1 || s.p.z > ctx.n - 1 || ctx.depth(s.p.x, s.p.z) > kAdrift) continue;
    const Json& v = b.get("velocity");
    use(s, V3{v[0].number(), 0, v[2].number()});
  }
}

// Discs that cover a solid seen from above.
void cover(const Solid& s, V3 v, std::vector<Rover>& out) {
  const double ex = s.extent({1, 0, 0}), ez = s.extent({0, 0, 1});
  // The level way in which it is longest, among a few.
  V3 along{1, 0, 0};
  double longest = 0;
  for (int i = 0; i < 12; ++i) {
    const V3 a{std::cos(i * M_PI / 12), 0, std::sin(i * M_PI / 12)};
    if (const double e = s.extent(a); e > longest + 1e-9) longest = e, along = a;
  }
  const double wide = std::min(s.extent({-along.z, 0, along.x}), std::max(ex, ez));
  const int count = std::min(16, std::max(1, int(std::ceil(longest / std::max(wide, .1) - .2))));
  const double gap = count > 1 ? 2 * (longest - wide) / (count - 1) : 0;
  for (int i = 0; i < count; ++i) {
    const V3 at = s.p + along * (gap * (i - (count - 1) / 2.));
    out.push_back({at.x, at.z, v.x, v.z, count > 1 ? std::hypot(wide, gap / 2) : longest, s.least().y, s.most().y});
  }
}

}  // namespace

std::vector<Rover> rovers(const Context& ctx, bool herds) {
  std::vector<Rover> out;
  on_land(ctx, [&](const Solid& s, V3 v) {
    if (std::hypot(v.x, v.z) >= kRolls) cover(s, v, out);
  });
  if (herds)
    for (const Living& a : animals(ctx))
      if (a.solid.half.y >= .3 && a.solid.p.y - a.solid.half.y < ctx.height(a.solid.p.x, a.solid.p.z) + .5) cover(a.solid, a.velocity, out);
  return out;
}

uint64_t lying(const Context& ctx) {
  uint64_t h = 1469598103934665603ull;
  on_land(ctx, [&](const Solid& s, V3 v) {
    if (std::hypot(v.x, v.z) >= kRolls) return;
    for (double c : {s.p.x, s.p.y, s.p.z, s.extent({1, 0, 0}), s.extent({0, 0, 1})}) h = (h ^ uint64_t(std::lround(c * 4))) * 1099511628211ull;
  });
  return h;
}

const Mover* mover_of(const std::string& id) {
  for (const Mover& m : kMovers)
    if (id == m.id) return &m;
  return nullptr;
}

std::vector<std::string> mover_ids() {
  std::vector<std::string> out;
  for (const Mover& m : kMovers) out.push_back(m.id);
  return out;
}

double density_speed_factor(double density) {
  if (density <= 0.1) return 1.0;
  // Weidmann fundamental diagram: free-flow up to ~0.3 ped/m^2, declining smoothly to jam density 5.4 ped/m^2.
  double v = 1.0 - std::exp(-1.913 * (1.0 / std::max(density, 1e-4) - 1.0 / 5.4));
  return clamp(v, 0.15, 1.0);
}

double walk_height(const Context& ctx, double x, double z) {
  double y = ctx.height(x, z);
  auto it = ctx.records.find("settlement.bridges");
  if (it == ctx.records.end()) return y;
  for (const auto& br : it->second.items()) {
    double half = br.num("width", 4) * .5 + .5;
    const auto& pts = br.get("path").items();
    for (size_t i = 1; i < pts.size(); ++i) {
      if (pts[i - 1].size() < 3 || pts[i].size() < 3) continue;
      double ax = pts[i - 1][0].number(), ay = pts[i - 1][1].number(), az = pts[i - 1][2].number();
      double bx = pts[i][0].number(), by = pts[i][1].number(), bz = pts[i][2].number();
      double dx = bx - ax, dz = bz - az, l2 = dx * dx + dz * dz;
      double t = l2 > 1e-9 ? clamp(((x - ax) * dx + (z - az) * dz) / l2, 0, 1) : 0;
      if (std::hypot(x - ax - t * dx, z - az - t * dz) <= half) y = std::max(y, ay + (by - ay) * t);
    }
  }
  return y;
}

CostField build_cost(Context& ctx, const Mover& mover, double max_depth_override) {
  const int n = ctx.n;
  const double wade = max_depth_override >= 0 ? max_depth_override : mover.max_depth;
  CostField f;
  f.n = n;
  f.max_step = mover.max_step;
  const bool swimmer = std::string(mover.id) == "swim";
  const Channel* dep = ctx.find("hydro.depth");
  if (swimmer) {
    // Aquatic movers travel in water >= 0.25 m and pass freely beneath bridges.
    f.blocked.assign(size_t(n) * n, 1);
    if (dep)
      for (size_t k = 0; k < f.blocked.size(); ++k)
        if (dep->data[k] >= 0.25f) f.blocked[k] = 0;
  } else {
    f.blocked = walk_mask(ctx, wade);
  }
  f.cost.assign(size_t(n) * n, 0.f);

  f.level.assign(size_t(n) * n, 0.f);
  if (const Channel* hc = ctx.find("terrain.height")) f.level = hc->data;

  // Cells on a bridge deck are passable over water and carry road cost for land movers.
  f.deck.assign(size_t(n) * n, 0);
  std::vector<uint8_t>& on_bridge = f.deck;
  auto bridges = ctx.records.find("settlement.bridges");
  if (!swimmer && bridges != ctx.records.end()) {
    for (const auto& br : bridges->second.items()) {
      double half = br.num("width", 4) * 0.5;
      std::vector<Vec2> line;
      for (const auto& p : br.get("path").items())
        if (p.size() >= 3) line.push_back({p[0].number(), p[2].number()});
      for (const Area& a : fill_band(n, line, std::max(0.8, half - 0.25))) {
        on_bridge[size_t(a.k)] = 1;
        f.blocked[size_t(a.k)] = 0;
        f.level[size_t(a.k)] = float(walk_height(ctx, a.k % n, a.k / n));
      }
    }
  }

  // Active fires block their core and add steep avoidance cost in the heat halo.
  std::vector<float> heat_cost(size_t(n) * n, 0.f);
  if (auto fires = ctx.records.find("fire.fires"); fires != ctx.records.end()) {
    for (const auto& fl : fires->second.items()) {
      if (fl.num("out", -1) >= 0) continue;
      const double kw = fl.num("kw", 0), rad = fl.num("radius", 0.5);
      if (kw < 20) continue;
      const double fx = fl.num("x", 0), fz = fl.num("z", 0);
      const double core = std::max(0.8, rad + 0.5), halo = core + clamp(std::sqrt(kw) * 0.12, 1.5, 6.0);
      const int x0 = std::max(0, int(std::floor(fx - halo))), x1 = std::min(n - 1, int(std::ceil(fx + halo)));
      const int z0 = std::max(0, int(std::floor(fz - halo))), z1 = std::min(n - 1, int(std::ceil(fz + halo)));
      for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
          const double d = std::hypot(x - fx, z - fz);
          const size_t k = size_t(z) * size_t(n) + size_t(x);
          if (d <= core) f.blocked[k] = 1;
          else if (d < halo) heat_cost[k] = std::max(heat_cost[k], float(6.0 * (1.0 - (d - core) / (halo - core))));
        }
    }
  }

  // Block cells with overhanging rock faces (>= 0.35 m protrusion) so movers do not clip cliff ledges.
  if (!swimmer) {
    if (const Channel* face = ctx.find("stone.face"); face && face->comps >= 2) {
      for (size_t k = 0; k < f.blocked.size(); ++k)
        if (!on_bridge[k] && face->data[k * size_t(face->comps)] >= 0.35f) f.blocked[k] = 1;
    }
  }

  // Bodies at rest that are too high to step over and too low to walk under.
  if (!swimmer)
    on_land(ctx, [&](const Solid& s, V3 v) {
      if (std::hypot(v.x, v.z) >= kRolls) return;
      const V3 lo = s.least(), hi = s.most();
      const Columns through(s);
      for (int z = std::max(0, int(std::ceil(lo.z - mover.radius))); z <= std::min<double>(n - 1, hi.z + mover.radius); ++z)
        for (int x = std::max(0, int(std::ceil(lo.x - mover.radius))); x <= std::min<double>(n - 1, hi.x + mover.radius); ++x) {
          const size_t k = size_t(z) * n + x;
          for (int i = 0; i < 9 && !f.blocked[k]; ++i) {  // the cell itself and a body's width around it
            const double r = i ? mover.radius : 0, a = i * M_PI / 4;
            double low, high;
            if (through.at(x + r * std::cos(a), z + r * std::sin(a), low, high) && high > f.level[k] + kStride && low < f.level[k] + kHeadroom) f.blocked[k] = 1;
          }
        }
    });

  const Channel* edge = ctx.find("settlement.edge");
  const Channel* sand = ctx.find("sand.depth");
  double min_c = 1e9;
  for (size_t k = 0; k < f.blocked.size(); ++k) {
    if (f.blocked[k]) continue;
    bool road = on_bridge[k] != 0;
    if (!swimmer && !road && edge && edge->comps >= 1) {
      float e = edge->data[k * size_t(edge->comps)];
      if (e > 0.f && e < float(kBuried)) road = true;
    }
    double c = swimmer ? 1.0 : (road ? mover.road_mult : mover.offroad_mult);
    if (!swimmer && !road && sand && sand->data[k] > 0.05f) c *= mover.sand_mult;
    if (!swimmer && !on_bridge[k] && dep && dep->data[k] > 0.02f) c += mover.wade_cost * double(dep->data[k]);
    c += double(heat_cost[k]);
    // The brink of a drop: kept off where there is room, still crossed where there is none.
    if (!swimmer) {
      const int x = int(k % size_t(n)), z = int(k / size_t(n));
      bool brink = false;
      for (int dz = -1; dz <= 1; ++dz)
        for (int dx = -1; dx <= 1; ++dx) {
          const int a = x + dx, b = z + dz;
          if (a >= 0 && b >= 0 && a < n && b < n) brink = brink || f.level[k] - f.level[size_t(b) * n + a] > kDrop;
        }
      if (brink) c += kBrinkCost;
    }
    f.cost[k] = float(c);
    min_c = std::min(min_c, c);
  }
  f.min_cost = min_c < 1e8 ? min_c : 1.0;
  return f;
}

bool nearest_free(const CostField& field, double x, double z, double& ox, double& oz, int max_radius) {
  const int n = field.n;
  x = clamp(x, 0, n - 1), z = clamp(z, 0, n - 1);
  for (int r = 0; r < max_radius; ++r)
    for (int dz = -r; dz <= r; ++dz)
      for (int dx = -r; dx <= r; ++dx) {
        if (std::max(std::abs(dx), std::abs(dz)) != r) continue;
        int px = int(std::round(x)) + dx, pz = int(std::round(z)) + dz;
        if (field.passable(px, pz)) {
          ox = px, oz = pz;
          return true;
        }
      }
  ox = x, oz = z;
  return false;
}

std::vector<int> search_cost(const CostField& field, int from, int to, double max_step, bool diagonal,
                             double slope_cost) {
  const int n = field.n;
  auto h = [&](int k) { return field.level[size_t(k)]; };
  auto open_between = [&](int a, int b) { return field.climbable(size_t(a), size_t(b), max_step); };
  std::vector<int> prev(size_t(n) * n, -1);
  std::vector<double> dist(prev.size(), 1e30);
  using Item = std::pair<double, int>;
  std::priority_queue<Item, std::vector<Item>, std::greater<>> open;
  const double min_c = field.min_cost;
  auto guess = [&](int k) {
    if (to < 0) return 0.0;
    double dx = std::abs(k % n - to % n), dz = std::abs(k / n - to / n);
    double d = diagonal ? std::max(dx, dz) + (M_SQRT2 - 1) * std::min(dx, dz) : dx + dz;
    return min_c * d;
  };
  prev[size_t(from)] = from, dist[size_t(from)] = 0;
  open.push({guess(from), from});
  const int moves[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
  while (!open.empty()) {
    auto [f, k] = open.top();
    open.pop();
    if (k == to) break;
    if (f - guess(k) > dist[size_t(k)] + 1e-9) continue;
    int x = k % n, z = k / n;
    for (int m = 0; m < (diagonal ? 8 : 4); ++m) {
      int jx = x + moves[m][0], jz = z + moves[m][1];
      if (jx < 0 || jz < 0 || jx >= n || jz >= n) continue;
      int j = jz * n + jx;
      if (field.blocked[size_t(j)] || !open_between(k, j)) continue;
      if (m >= 4) {  // no corner cutting
        int a = z * n + jx, b = jz * n + x;
        if (field.blocked[size_t(a)] || field.blocked[size_t(b)] ||
            !open_between(k, a) || !open_between(k, b) || !open_between(a, j) || !open_between(b, j))
          continue;
      }
      double step_len = m >= 4 ? M_SQRT2 : 1.0;
      double cell_c = field.cost[size_t(j)] > 0.f ? double(field.cost[size_t(j)]) : 1.0;
      double c = dist[size_t(k)] + step_len * cell_c + slope_cost * std::max(0.f, h(j) - h(k));
      if (c >= dist[size_t(j)]) continue;
      dist[size_t(j)] = c, prev[size_t(j)] = k;
      open.push({c + guess(j), j});
    }
  }
  return prev;
}

FlowField build_flow(const CostField& field, int goal, double max_step, double slope_cost) {
  const int n = field.n;
  FlowField ff;
  ff.n = n, ff.goal = goal;
  ff.dist.assign(size_t(n) * n, 1e30f);
  ff.dir_x.assign(size_t(n) * n, 0.f);
  ff.dir_z.assign(size_t(n) * n, 0.f);
  if (goal < 0 || size_t(goal) >= ff.dist.size() || field.blocked[size_t(goal)]) return ff;

  auto h = [&](int k) { return field.level[size_t(k)]; };
  auto open_between = [&](int a, int b) { return field.climbable(size_t(a), size_t(b), max_step); };
  std::vector<int> onward(ff.dist.size(), -1);  // next cell on the cheapest route
  using Item = std::pair<float, int>;
  std::priority_queue<Item, std::vector<Item>, std::greater<>> open;
  ff.dist[size_t(goal)] = 0.f;
  open.push({0.f, goal});
  const int moves[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};

  // Reverse Dijkstra from goal: edge j -> k costs moving from j to k.
  while (!open.empty()) {
    auto [d, k] = open.top();
    open.pop();
    if (d > ff.dist[size_t(k)] + 1e-5f) continue;
    int x = k % n, z = k / n;
    double cell_c = field.cost[size_t(k)] > 0.f ? double(field.cost[size_t(k)]) : 1.0;
    for (int m = 0; m < 8; ++m) {
      int jx = x + moves[m][0], jz = z + moves[m][1];
      if (jx < 0 || jz < 0 || jx >= n || jz >= n) continue;
      int j = jz * n + jx;
      if (field.blocked[size_t(j)] || !open_between(j, k)) continue;
      if (m >= 4) {
        int a = z * n + jx, b = jz * n + x;
        if (field.blocked[size_t(a)] || field.blocked[size_t(b)] ||
            !open_between(k, a) || !open_between(k, b) || !open_between(a, j) || !open_between(b, j))
          continue;
      }
      double step_len = m >= 4 ? M_SQRT2 : 1.0;
      float c = float(double(d) + step_len * cell_c + slope_cost * std::max(0.f, h(k) - h(j)));
      if (c >= ff.dist[size_t(j)]) continue;
      ff.dist[size_t(j)] = c, onward[size_t(j)] = k;
      open.push({c, j});
    }
  }

  // Every reached cell heads for the next one on its route, never merely for the
  // neighbour nearest the goal, which may lie over a drop.
  for (size_t k = 0; k < onward.size(); ++k) {
    if (onward[k] < 0) continue;
    const int bx = onward[k] % n - int(k) % n, bz = onward[k] / n - int(k) / n;
    const double l = std::hypot(bx, bz);
    ff.dir_x[k] = float(bx / l), ff.dir_z[k] = float(bz / l);
  }
  return ff;
}

bool sample_flow(const FlowField& flow, double x, double z, double& dx, double& dz) {
  if (!flow.valid()) return false;
  int cx = std::clamp(int(std::lround(x)), 0, flow.n - 1);
  int cz = std::clamp(int(std::lround(z)), 0, flow.n - 1);
  size_t k = size_t(cz) * flow.n + cx;
  if (flow.dist[k] >= 1e20f) return false;
  dx = flow.dir_x[k], dz = flow.dir_z[k];
  return dx != 0 || dz != 0;
}

void avoid(std::vector<Agent>& agents, double dt, const CostField* field, double time_horizon,
           const std::vector<Rover>& others) {
  const size_t count = agents.size();
  if (!count || dt <= 0) return;

  // Spatial hash for fast neighbour lookup.
  constexpr double kCell = 2.5;
  auto key_of = [](int gx, int gz) -> int64_t { return (int64_t(gx) << 32) ^ uint32_t(gz); };
  std::unordered_map<int64_t, std::vector<size_t>> grid;
  grid.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    if (!agents[i].active) continue;
    int gx = int(std::floor(agents[i].x / kCell)), gz = int(std::floor(agents[i].z / kCell));
    grid[key_of(gx, gz)].push_back(i);
  }

  const double inv_tau = 1.0 / std::max(0.2, time_horizon);
  const double inv_dt = 1.0 / std::max(1e-4, dt);
  std::vector<Vec> new_v(count);

  std::vector<std::pair<double, size_t>> near;
  std::vector<Line> lines;
  for (size_t i = 0; i < count; ++i) {
    const Agent& a = agents[i];
    if (!a.active) continue;
    int gx = int(std::floor(a.x / kCell)), gz = int(std::floor(a.z / kCell));
    near.clear();
    int crowd = 0;
    for (int dz = -2; dz <= 2; ++dz)
      for (int dx = -2; dx <= 2; ++dx) {
        auto it = grid.find(key_of(gx + dx, gz + dz));
        if (it == grid.end()) continue;
        for (size_t j : it->second) {
          if (j == i) continue;
          double d2 = (agents[j].x - a.x) * (agents[j].x - a.x) + (agents[j].z - a.z) * (agents[j].z - a.z);
          if (d2 < 20.25) near.push_back({d2, j});  // 4.5 m
          if (d2 < 4.0) ++crowd;                    // within 2 m radius
        }
      }
    if (near.size() > 16) {
      std::nth_element(near.begin(), near.begin() + 16, near.end());
      near.resize(16);
    }

    // Weidmann speed modulation from local density (agents / pi*2^2).
    double density = double(crowd) / (M_PI * 4.0);
    double max_spd = a.max_speed * density_speed_factor(density);
    Vec pref{a.pref_x, a.pref_z};
    double pl = len(pref);
    if (pl > max_spd && pl > 1e-9) pref = pref * (max_spd / pl);

    lines.clear();
    Vec vel_a{a.vx, a.vz};
    // What does not steer comes first, so that it gives way last.
    for (size_t r = 0, all = others.size(); r < all + near.size(); ++r) {
      const bool rover = r < all;
      const size_t j = rover ? r : near[r - all].second;
      Agent b;
      if (rover) {
        const Rover& o = others[r];
        const double reach = std::hypot(o.vx - a.vx, o.vz - a.vz) * time_horizon + o.radius + a.radius + 1;
        if (std::hypot(o.x - a.x, o.z - a.z) > reach || o.high < a.y + kStride || o.low > a.y + kHeadroom) continue;
        b.x = o.x, b.z = o.z, b.vx = o.vx, b.vz = o.vz, b.radius = o.radius + .15;
        max_spd = std::max(max_spd, a.dash);
      } else b = agents[j];
      Vec rel_p{b.x - a.x, b.z - a.z};
      Vec rel_v{a.vx - b.vx, a.vz - b.vz};
      double dist2 = len2(rel_p);
      double comb_r = a.radius + b.radius;
      double comb_r2 = comb_r * comb_r;
      Line line;
      Vec u;
      if (dist2 > comb_r2) {
        Vec w = rel_v - rel_p * inv_tau;
        double w_len2 = len2(w);
        double dp = dot(w, rel_p);
        if (dp < 0 && dp * dp > comb_r2 * w_len2) {
          // Project on cut-off circle.
          double w_len = std::sqrt(w_len2);
          Vec unit_w = w_len > 1e-9 ? w * (1.0 / w_len) : Vec{1, 0};
          line.dir = {unit_w.z, -unit_w.x};
          u = unit_w * (comb_r * inv_tau - w_len);
        } else {
          // Project on tangent leg.
          double leg = std::sqrt(std::max(0.0, dist2 - comb_r2));
          if (det(rel_p, w) > 0)
            line.dir = Vec{rel_p.x * leg - rel_p.z * comb_r, rel_p.x * comb_r + rel_p.z * leg} * (1.0 / dist2);
          else
            line.dir = Vec{rel_p.x * leg + rel_p.z * comb_r, -rel_p.x * comb_r + rel_p.z * leg} * (-1.0 / dist2);
          u = line.dir * dot(rel_v, line.dir) - rel_v;
        }
      } else {
        // Overlapping: separate within dt.
        Vec w = rel_v - rel_p * inv_dt;
        double w_len = len(w);
        Vec unit_w;
        if (w_len > 1e-6) {
          unit_w = w * (1.0 / w_len);
        } else {
          double ang = double((i * 2654435761u ^ j * 40503u) & 0xffff) / 65536.0 * 2.0 * M_PI;
          unit_w = {std::cos(ang), std::sin(ang)};
        }
        line.dir = {unit_w.z, -unit_w.x};
        u = unit_w * (comb_r * inv_dt - w_len);
      }
      double b_moving = len2({b.pref_x, b.pref_z}) > 1e-4 ? 1.0 : 0.0;
      double a_moving = pl > 1e-4 ? 1.0 : 0.0;
      double share = (a_moving > 0 && b_moving == 0) ? 0.85 : (a_moving == 0 && b_moving > 0) ? 0.25 : 0.5;
      if (rover) share = 1;
      line.point = vel_a + u * share;
      lines.push_back(line);
    }

    Vec res = pref;
    size_t fail = lp2(lines, max_spd, pref, false, res);
    if (fail < lines.size()) lp3(lines, fail, max_spd, res);
    new_v[i] = res;
  }

  // Integrate positions, keeping agents off blocked cells and off drops they cannot climb.
  for (size_t i = 0; i < count; ++i) {
    Agent& a = agents[i];
    if (!a.active) continue;
    a.vx = new_v[i].x, a.vz = new_v[i].z;
    double nx = a.x + a.vx * dt, nz = a.z + a.vz * dt;
    if (!field || field->can_move(a.x, a.z, nx, nz)) {
      a.x = nx, a.z = nz;
    } else if (field->can_move(a.x, a.z, nx, a.z)) {
      a.x = nx, a.vz = 0;
    } else if (field->can_move(a.x, a.z, a.x, nz)) {
      a.z = nz, a.vx = 0;
    } else {
      a.vx = 0, a.vz = 0;
    }
  }

  // Nobody ends up within what goes its own way slowly; what is fast hits.
  for (Agent& a : agents) {
    if (!a.active) continue;
    for (const Rover& o : others) {
      if (o.high < a.y + kStride || o.low > a.y + kHeadroom || std::hypot(o.vx, o.vz) > 2) continue;
      const double rx = a.x - o.x, rz = a.z - o.z, d = std::hypot(rx, rz), least = a.radius + o.radius;
      if (d >= least || d < 1e-6) continue;
      const double push = std::min(least - d, 1.5 * dt), nx = a.x + rx / d * push, nz = a.z + rz / d * push;
      if (!field || field->passable_at(nx, nz)) a.x = nx, a.z = nz;
    }
  }

  // Two hard non-penetration passes so dense crowds never collapse below body diameter.
  for (int pass = 0; pass < 2; ++pass) {
    grid.clear();
    for (size_t i = 0; i < count; ++i) {
      if (!agents[i].active) continue;
      int gx = int(std::floor(agents[i].x / kCell)), gz = int(std::floor(agents[i].z / kCell));
      grid[key_of(gx, gz)].push_back(i);
    }
    for (size_t i = 0; i < count; ++i) {
      Agent& a = agents[i];
      if (!a.active) continue;
      int gx = int(std::floor(a.x / kCell)), gz = int(std::floor(a.z / kCell));
      for (int dz = -1; dz <= 1; ++dz)
        for (int dx = -1; dx <= 1; ++dx) {
          auto it = grid.find(key_of(gx + dx, gz + dz));
          if (it == grid.end()) continue;
          for (size_t j : it->second) {
            if (j <= i) continue;
            Agent& b = agents[j];
            double rx = a.x - b.x, rz = a.z - b.z;
            double d = std::hypot(rx, rz);
            double min_d = a.radius + b.radius;
            if (d >= min_d) continue;
            double ux, uz;
            if (d > 1e-6) {
              ux = rx / d, uz = rz / d;
            } else {
              double ang = double((i * 73856093u ^ j * 19349663u) & 0xffff) / 65536.0 * 2.0 * M_PI;
              ux = std::cos(ang), uz = std::sin(ang);
            }
            double push = 0.5 * (min_d - d) + 0.005;
            double ax = a.x + ux * push, az = a.z + uz * push;
            double bx = b.x - ux * push, bz = b.z - uz * push;
            if (!field || field->passable_at(ax, az)) a.x = ax, a.z = az;
            if (!field || field->passable_at(bx, bz)) b.x = bx, b.z = bz;
          }
        }
    }
  }
}

}  // namespace tessera::nav
