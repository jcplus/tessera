// Where climbers are rooted and how far they have come. What they climb is
// drawn by other engines, and so are they, over its surface (plant/climber.hpp).
#include "climb.hpp"

#include <algorithm>
#include <cmath>

#include "tessera/kernel/ground.hpp"
#include "tessera/kernel/solid.hpp"
#include "tessera/plant/climber.hpp"

namespace tessera {
using plant::Climber;

namespace {

constexpr size_t kMostClimbers = 400;
constexpr double kLeastStone = .8;  // m a stone stands up to be worth climbing

void write(Context& ctx, const std::vector<Climber>& all) {
  Json list = Json::array();
  for (const Climber& c : all) {
    Json e = Json::array();
    for (double v : {double(c.kind), std::round(c.x * 1000) / 1000, std::round(c.z * 1000) / 1000, std::round(c.length * 1000) / 1000, std::round(c.density * 100) / 100, double(c.seed), double(c.on)}) e.push(v);
    list.push(e);
  }
  ctx.records["flora.climbers"] = list;
  ctx.touch("flora.climbers");
}

// What stands near enough to be climbed.
class Supports {
 public:
  explicit Supports(const Context& ctx) : ctx_(ctx), walls_(buildings(ctx)), stones_(boulders(ctx)), relief_(face_relief(ctx)) {}
  int at(double x, double z) const {
    double best = plant::kRootReach - .5;
    int on = -1;
    const V3 p{x, ctx_.height(x, z) + .3, z};
    auto look = [&](const std::vector<Obstacle>& all, int kind) {
      for (const Obstacle& o : all) {
        if (kind == plant::kOnStone && o.solid.p.y + o.solid.half.y < p.y - .3 + kLeastStone) continue;
        const V3 d = p - o.solid.p, h = o.solid.half;
        double u[3];
        const V3 axes[3] = {o.solid.q.rotate({1, 0, 0}), o.solid.q.rotate({0, 1, 0}), o.solid.q.rotate({0, 0, 1})};
        const double half[3] = {h.x, h.y, h.z};
        for (int k = 0; k < 3; ++k) u[k] = std::max(0.0, std::fabs(dot(d, axes[k])) - half[k]);
        const double away = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
        if (away < best) best = away, on = kind;
      }
    };
    look(walls_, plant::kOnBuilding), look(stones_, plant::kOnStone);
    const int i = int(x), j = int(z);
    for (int v = j - 2; v <= j + 2; ++v)
      for (int u = i - 2; u <= i + 2; ++u) {
        if (!is_face(relief_, ctx_.n, u, v)) continue;
        const double away = std::hypot(std::max(0.0, std::fabs(u + .5 - x) - .5), std::max(0.0, std::fabs(v + .5 - z) - .5));
        if (away < best) best = away, on = plant::kOnRock;
      }
    return on;
  }

 private:
  const Context& ctx_;
  std::vector<Obstacle> walls_, stones_;
  std::vector<float> relief_;
};

double number(const Json& a, const char* key, double fallback, double lo, double hi) {
  const double v = a.num(key, fallback);
  if (v >= lo && v <= hi) return v;
  char text[96];
  std::snprintf(text, sizeof text, "%s must be %g..%g", key, lo, hi);
  throw Error(text);
}

}  // namespace

Json plant_climbers(Context& ctx, const Json& a) {
  Climber c;
  const std::string id = a.text("kind", "ivy");
  c.kind = -1;
  std::string all;
  for (int i = 0; i < plant::kClimberKinds; ++i) {
    if (id == plant::kClimbers[i]) c.kind = i;
    all += (i ? ", " : "") + std::string(plant::kClimbers[i]);
  }
  if (c.kind < 0) throw Error("unknown climber '" + id + "' (" + all + ")");
  c.length = number(a, "length", 4, .2, plant::kLongest), c.density = number(a, "density", 1, 0, 2);
  const int count = int(number(a, "count", 12, 1, double(kMostClimbers)));
  std::vector<Climber> plants = plant::read_climbers(ctx);
  Rng random((uint32_t(a.num("seed", ctx.seed)) + uint32_t(plants.size()) * 977u) * 2654435761u + 17);
  const Supports supports(ctx);
  int planted = 0, refused = 0;
  auto root = [&](double x, double z) {
    c.x = x, c.z = z, c.seed = uint32_t(random() * 1e9);
    c.on = x >= 0 && z >= 0 && x <= ctx.n - 1 && z <= ctx.n - 1 && ctx.depth(x, z) < .05 && plants.size() < kMostClimbers ? supports.at(x, z) : -1;
    if (c.on < 0) return false;
    plants.push_back(c);
    return ++planted, true;
  };
  if (a.has("points")) {
    for (const Vec2& p : read_path(a.get("points"))) refused += !root(p.x, p.z);
  } else if (a.has("path") || a.has("circle")) {
    const std::vector<Area> cells = read_area(ctx.n, a, 4);
    if (cells.empty()) throw Error("the area holds no cell of the map");
    for (int i = 0; i < count * 60 && planted < count; ++i) {
      const Area& at = cells[std::min(cells.size() - 1, size_t(random() * double(cells.size())))];
      const double x = at.x + random() - .5, z = at.z + random() - .5;
      bool near = false;
      for (const Climber& p : plants) near |= std::hypot(p.x - x, p.z - z) < 1.5;
      if (!near) root(x, z);
    }
  } else throw Error("needs points, or an area as path or circle");
  if (planted) write(ctx, plants);
  Json r = Json::object(), on = Json::object();
  int counts[3] = {};
  for (size_t i = plants.size() - size_t(planted); i < plants.size(); ++i) ++counts[plants[i].on];
  for (int i = 0; i < 3; ++i) on[plant::kSupports[i]] = counts[i];
  r["planted"] = planted, r["refused"] = refused, r["on"] = on, r["total"] = plants.size();
  if (refused || !planted) r["reason"] = "nothing to climb within 2 m: a building, bare rock or a stone at least 0.8 m high, on dry ground";
  return r;
}

int grow_climbers(Context& ctx, double years) {
  std::vector<Climber> all = plant::read_climbers(ctx);
  if (all.empty() || years <= 0) return 0;
  static const double kYearly[] = {.7, 1.1, 1.4};  // m
  const Channel* temp = ctx.find("weather.temperature");
  int grew = 0;
  for (Climber& c : all) {
    const double warm = clamp(((temp ? temp->data[size_t(ctx.index(c.x, c.z))] : 15) - 2) / 13, 0, 1.2);
    const double next = std::min(plant::kLongest, c.length + kYearly[c.kind] * warm * years);
    grew += next > c.length + 1e-3, c.length = next;
  }
  if (grew) write(ctx, all);
  return grew;
}

template <class F>
static int drop(Context& ctx, F&& gone) {
  std::vector<Climber> all = plant::read_climbers(ctx);
  const size_t before = all.size();
  all.erase(std::remove_if(all.begin(), all.end(), gone), all.end());
  if (all.size() != before) write(ctx, all);
  return int(before - all.size());
}

int clear_climbers(Context& ctx, const std::vector<Area>* cells) {
  if (!cells) return drop(ctx, [](const Climber&) { return true; });
  std::vector<uint8_t> chosen(size_t(ctx.n) * ctx.n, 0);
  for (const Area& c : *cells) chosen[size_t(c.k)] = 1;
  return drop(ctx, [&](const Climber& c) { return chosen[size_t(ctx.index(c.x, c.z))] != 0; });
}

int burn_climbers(Context& ctx, double x, double z, double r) {
  return drop(ctx, [&](const Climber& c) { return std::hypot(c.x - x, c.z - z) <= r; });
}

}  // namespace tessera
