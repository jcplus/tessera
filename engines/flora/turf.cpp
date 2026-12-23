// Turf as patches of one square metre. How many blades give a cover is found
// by looking at the patch from above, so that callers ask for the cover and
// never for a number of plants. Near the eye blades are narrow and many, then
// wider and fewer; beyond, single tufts stand out of ground of the same colour.
#include "turf.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace tessera {
namespace {

constexpr int kVariants = 3, kBlock = 4;
constexpr double kMost = .95;
// Cover at each level; a cell between two takes one of them by chance.
constexpr double kLevels[] = {.1, .2, .3, .4, .5, .6, .7, .8, .9, kMost};
constexpr double kBlooms[] = {.01, .02, .04, .08, .16, .32};
constexpr double kTall[] = {.06, .12, .24, .48, .96, 1.92};  // heights that patches are made for, m

enum Kind { kNear, kMiddle, kWide, kTufts, kFlowers, kWideFlowers };
struct Make {
  const char* id;
  int blades, bends;  // most to a square metre; parts along one
  double width;       // against a blade seen near by
  double from, to;    // metres from the eye
};
constexpr Make kMakes[] = {{"near", 1100, 3, 1, 0, 7},       {"middle", 700, 2, 2, 7, 16},     {"wide", 240, 1, 5, 16, 40},
                           {"tufts", 8, 1, 7, 36, 130},      {"flowers", 420, 0, 1, 0, 16},    {"wide_flowers", 90, 0, 2.4, 16, 45}};
constexpr double kBand = .5;  // share of a distance over which one kind takes over from the next

enum Stands : uint8_t { kOpen, kWater, kRoad, kBuilding, kStone, kRock, kPainted, kSteep, kHeight, kStandsCount };
const char* const kStands[] = {"open", "water", "road", "building", "stone", "rock", "painted", "steep", "height"};

double chance(int x, int z, uint32_t salt) {
  uint32_t h = uint32_t(x) * 0x9e3779b1u ^ uint32_t(z) * 0x85ebca6bu ^ salt * 0xc2b2ae35u;
  h ^= h >> 15, h *= 0x2c1b3c6du, h ^= h >> 12, h *= 0x297a2d39u, h ^= h >> 15;
  return h / 4294967296.0;
}

// The square metre from above, as cells that say what is seen there. What
// leaves on one side comes in on the other.
class Above {
 public:
  void add(const V3& a, const V3& b, const V3& c, double tone) {
    const double area = (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
    if (std::fabs(area) < 1e-12) return;
    auto lo = [](double p, double q, double r) { return int(std::ceil(std::min({p, q, r}) * kSide - .5)); };
    auto hi = [](double p, double q, double r) { return int(std::floor(std::max({p, q, r}) * kSide - .5)); };
    for (int j = lo(a.z, b.z, c.z), top = hi(a.z, b.z, c.z); j <= top; ++j)
      for (int i = lo(a.x, b.x, c.x), end = hi(a.x, b.x, c.x); i <= end; ++i) {
        const double x = (i + .5) / kSide, z = (j + .5) / kSide;
        const double u = ((x - a.x) * (c.z - a.z) - (z - a.z) * (c.x - a.x)) / area, v = ((b.x - a.x) * (z - a.z) - (b.z - a.z) * (x - a.x)) / area;
        if (u < 0 || v < 0 || u + v > 1) continue;
        const float y = float(a.y + u * (b.y - a.y) + v * (c.y - a.y));
        Seen& s = cells_[size_t(((j % kSide) + kSide) % kSide * kSide + ((i % kSide) + kSide) % kSide)];
        if (s.y < -1e8f) ++covered_;
        if (y > s.y) s.y = y, s.tone = float(tone);
      }
  }
  double cover() const { return double(covered_) / (kSide * kSide); }
  double tone() const {
    double sum = 0;
    for (const Seen& s : cells_) sum += s.y > -1e8f ? s.tone : 0;
    return covered_ ? sum / covered_ : 1;
  }

 private:
  static constexpr int kSide = 256;
  struct Seen {
    float y = -1e9f, tone = 0;
  };
  std::vector<Seen> cells_ = std::vector<Seen>(size_t(kSide) * kSide);
  int covered_ = 0;
};

// Points that stay evenly spread however many of them are taken.
void spread(int i, double& x, double& z) {
  x = i * .7548776662466927, z = i * .5698402909980532;
  x -= std::floor(x), z -= std::floor(z);
}

struct Sprout {  // a corner of a patch while it is made
  V3 at, up;
  double tone, dry;
};

struct Cell {
  float cover, height, dry, flowers;
};

}  // namespace

const Turf::Patch& Turf::patch(int kind, int tall, int variant) {
  auto [it, fresh] = patches_.try_emplace((kind * 16 + tall) * 16 + variant);
  Patch& p = it->second;
  if (!fresh) return p;
  const Make& make = kMakes[kind];
  const double high = kTall[tall];
  const bool blooms = kind == kFlowers || kind == kWideFlowers;
  Rng r(uint32_t(variant * 7919 + kind * 104729 + tall * 1299709 + 17));
  for (int skip = 0; skip < 4; ++skip) r();
  // Blades of one clump lean out from it and grow alike.
  struct Clump {
    double x, z, turn, share;
  } clumps[7];
  const double shift_x = r(), shift_z = r();
  for (int i = 0; i < 7; ++i) {
    Clump& c = clumps[i];
    spread(i + 1, c.x, c.z);
    c.x += (r() - .5) * .2, c.z += (r() - .5) * .2, c.turn = r() * 2 * M_PI, c.share = .78 + .22 * r();
  }
  std::vector<Sprout> corners;
  constexpr int kParts = Trodden::kParts;
  uint8_t part = 0;
  Above above;
  const double* levels = blooms ? kBlooms : kLevels;
  const size_t count = blooms ? std::size(kBlooms) : std::size(kLevels);
  auto face = [&](const Sprout& a, const Sprout& b, const Sprout& c) {
    corners.push_back(a), corners.push_back(b), corners.push_back(c), p.part.push_back(part);
    above.add(a.at, b.at, c.at, (a.tone + b.tone + c.tone) / 3);
  };
  for (int i = 0; i < make.blades; ++i) {
    double x, z;
    spread(i, x, z);
    x += shift_x, z += shift_z, x -= std::floor(x), z -= std::floor(z);
    part = uint8_t(std::min(kParts - 1, int(z * kParts)) * kParts + std::min(kParts - 1, int(x * kParts)));
    if (blooms) {
      const double size = .021 * make.width * (.8 + .4 * r()), y = high * (.86 + .2 * r()), turn = r() * 2 * M_PI, tip = .15 + .5 * r();
      const V3 up = unit({std::sin(turn) * std::sin(tip), std::cos(tip), std::cos(turn) * std::sin(tip)});
      const V3 a = unit(cross(up, {std::cos(turn), .1, -std::sin(turn)})), b = cross(up, a), c{x, y, z};
      const double tone = .9 + .15 * r();
      for (int k = 0; k < 3; ++k) {  // five corners as a fan
        auto rim = [&](int n) { return Sprout{c + a * (size * std::cos(n * .4 * M_PI)) + b * (size * std::sin(n * .4 * M_PI)), up, tone, 0}; };
        face(rim(0), rim(k + 1), rim(k + 2));
      }
    } else {
      const Clump* own = clumps;
      double best = 9, dx = 0, dz = 0;
      for (const Clump& c : clumps) {
        double px = c.x - x, pz = c.z - z;
        px -= std::round(px), pz -= std::round(pz);
        if (px * px + pz * pz < best) best = px * px + pz * pz, own = &c, dx = px, dz = pz;
      }
      x += dx * .22, z += dz * .22;
      const double out = std::atan2(-dx, -dz), turn = (r() < .55 ? out : own->turn) + (r() - .5) * 2.2;
      const double length = high * own->share * (.68 + .5 * r()), width = std::max(.018, .042 * std::sqrt(high)) * make.width * (.8 + .4 * r());
      const double tone = .88 + .24 * r(), dry = r() < .14 ? .5 : 0;
      // From the root up and over: the tip hangs level or below. Short grass splays more.
      double rise = 1.38 - .3 * r() - .25 * clamp(1 - high / .24, 0, 1);
      const double bend = (1.1 + .5 * r()) / make.bends;
      if (make.bends == 1) rise -= .42;
      const V3 across{std::cos(turn), 0, -std::sin(turn)};
      V3 at{x, 0, z};
      Sprout left, right;
      for (int s = 0; s <= make.bends; ++s) {
        const double u = double(s) / make.bends, half = width * .5 * (1 - .45 * u * u);
        // Lit much like the ground it covers, a little by the way each blade faces.
        const V3 up = unit({-std::sin(turn) * .3, 1, -std::cos(turn) * .3});
        const double shade = kind == kTufts ? tone * (.94 + .12 * u) : tone * (.5 + .62 * std::sqrt(u));
        if (s == make.bends) {
          face(left, right, {at, up, shade, dry});
        } else {
          const Sprout l{at - across * half, up, shade, dry}, q{at + across * half, up, shade, dry};
          if (s) face(left, right, q), face(left, q, l);
          left = l, right = q;
        }
        at = at + V3{std::sin(turn) * std::cos(rise), std::sin(rise), std::cos(turn) * std::cos(rise)} * (length / make.bends);
        rise -= bend;
      }
    }
    while (kind != kTufts && p.until.size() < count && above.cover() >= levels[p.until.size()]) p.until.push_back(uint32_t(corners.size()));
    if (p.until.size() == count) break;
  }
  p.most = p.until.size() == count ? levels[count - 1] : above.cover();
  p.until.resize(count, uint32_t(corners.size()));
  // Seen from above it is as bright as the ground coloured for it.
  const double even = 1 / std::max(.1, above.tone());
  Mesh& m = p.mesh;
  for (const Sprout& s : corners) {
    m.indices.push_back(uint32_t(m.indices.size()));
    m.positions.insert(m.positions.end(), {float(s.at.x - .5), float(s.at.y), float(s.at.z - .5)});
    m.normals.insert(m.normals.end(), {float(s.up.x), float(s.up.y), float(s.up.z)});
    const double t = s.tone * even;
    m.colors.insert(m.colors.end(), {float(t * (1 + .5 * s.dry)), float(t * (1 + .1 * s.dry)), float(t * (1 + .3 * s.dry))});
  }
  m.double_sided = true, m.casts_shadow = false, m.steady = true, m.thin = true;
  m.material = {.8f, 0, .1f, .12f};
  return p;
}

const Mesh& Turf::cut(int kind, int tall, int level, int variant, int part) {
  auto [it, fresh] = cuts_.try_emplace((((kind * 16 + tall) * 16 + level) * 16 + variant) * 32 + part + 1);
  Mesh& m = it->second;
  if (!fresh) return m;
  const Patch& p = patch(kind, tall, variant);
  m = p.mesh;
  const size_t end = p.until[size_t(level)];
  m.indices.resize(end), m.positions.resize(end * 3), m.normals.resize(end * 3), m.colors.resize(end * 3);
  m.name = std::string("flora.turf.") + kMakes[kind].id + "." + std::to_string(int(std::lround(kTall[tall] * 100))) + "." + std::to_string(level) + "." + std::to_string(variant);
  if (part >= 0) {
    float top = 0;
    for (size_t v = 1; v < m.positions.size(); v += 3) top = std::max(top, m.positions[v]);
    size_t kept = 0;
    auto keep = [&](std::vector<float>& values, size_t from) { std::copy_n(values.begin() + long(from * 9), 9, values.begin() + long(kept * 9)); };
    for (size_t f = 0; f < end / 3; ++f)
      if (p.part[f] == part) keep(m.positions, f), keep(m.normals, f), keep(m.colors, f), ++kept;
    m.positions.resize(kept * 9), m.normals.resize(kept * 9), m.colors.resize(kept * 9), m.indices.resize(kept * 3);
    if (kept) {  // a speck as high as the whole, so that the wind bends both alike
      for (int i = 0; i < 3; ++i) {
        m.indices.push_back(uint32_t(m.indices.size()));
        m.positions.insert(m.positions.end(), {0, top, 0}), m.normals.insert(m.normals.end(), {0, 1, 0}), m.colors.insert(m.colors.end(), {1, 1, 1});
      }
    }
    m.name += "." + std::to_string(part);
    return m;
  }
  if (kind == kTufts) {  // four metres each way
    Mesh wide = m;
    wide.positions.clear(), wide.normals.clear(), wide.colors.clear(), wide.indices.clear();
    for (int j = 0; j < kBlock; ++j)
      for (int i = 0; i < kBlock; ++i) {
        const Mesh& one = patch(kind, tall, (variant + i + 2 * j) % kVariants).mesh;
        for (size_t v = 0; v < one.positions.size(); v += 3)
          wide.positions.insert(wide.positions.end(), {one.positions[v] + float(i) - 1.5f, one.positions[v + 1], one.positions[v + 2] + float(j) - 1.5f});
        wide.normals.insert(wide.normals.end(), one.normals.begin(), one.normals.end());
        wide.colors.insert(wide.colors.end(), one.colors.begin(), one.colors.end());
      }
    for (uint32_t v = 0; v < wide.positions.size() / 3; ++v) wide.indices.push_back(v);
    m = std::move(wide);
  }
  return m;
}

const std::vector<uint8_t>& Turf::stands(Context& ctx) {
  static const Json none = Json::array();
  auto list = [&](const char* name) -> const Json& {
    const auto it = ctx.records.find(name);
    return it == ctx.records.end() ? none : it->second;
  };
  const Json &sites = list("settlement.sites"), &roads = list("settlement.roads"), &stones = list("stone.instances");
  const std::vector<float> rock = face_relief(ctx);
  std::vector<double> told{double(ctx.n), double(mark_of(rock.data(), rock.size() * 4) >> 12)};
  for (const Json& b : sites.items()) told.insert(told.end(), {b.num("x", 0), b.num("z", 0), b.num("w", 1), b.num("d", 1), b.num("yaw", 0)});
  told.push_back(-1);
  for (const Json& s : stones.items()) told.insert(told.end(), {s[1].number(), s[2].number(), s[3].number()});
  told.push_back(-1);
  std::vector<std::pair<std::vector<Vec2>, double>> ways;
  for (const Json& w : roads.items()) {
    ways.push_back({read_path(w.get("path")), w.num("width", 4)});
    told.push_back(ways.back().second);
    for (const Vec2& p : ways.back().first) told.push_back(p.x), told.push_back(p.z);
  }
  const uint64_t mark = mark_of(told.data(), told.size() * sizeof(double));
  const int n = ctx.n;
  if (mark == stood_ && stands_.size() == size_t(n) * n) return stands_;
  stood_ = mark;
  stands_.assign(size_t(n) * n, kOpen);
  for (int z = 0; z < n; ++z)
    for (int x = 0; x < n; ++x)
      if (is_face(rock, n, x, z) || is_face(rock, n, x - 1, z) || is_face(rock, n, x, z - 1) || is_face(rock, n, x - 1, z - 1)) stands_[size_t(z) * n + x] = kRock;
  for (const Json& s : stones.items())
    if (s[3].number() >= .5)
      for (const Area& a : fill_band(n, {{s[1].number(), s[2].number()}}, s[3].number() * .5)) stands_[size_t(a.k)] = kStone;
  for (const auto& [path, width] : ways)
    for (const Area& a : fill_band(n, path, width / 2 + .7)) stands_[size_t(a.k)] = kRoad;
  for (const Json& b : sites.items()) {
    const double far = std::hypot(b.num("w", 1), b.num("d", 1)) / 2 + 1, x0 = b.num("x", 0), z0 = b.num("z", 0);
    for (int z = std::max(0, int(z0 - far)); z <= std::min(n - 1, int(z0 + far) + 1); ++z)
      for (int x = std::max(0, int(x0 - far)); x <= std::min(n - 1, int(x0 + far) + 1); ++x)
        if (occupies(b, x, z, .6)) stands_[size_t(z) * n + x] = kBuilding;
  }
  return stands_;
}

static bool under_water(const Channel* depth, size_t k) { return depth && depth->data[k] > .04f; }
static int tall_of(double height) {
  int i = 0;
  while (i + 1 < int(std::size(kTall)) && height * height > kTall[i] * kTall[i + 1]) ++i;
  return i;
}

Json Turf::lay(Context& ctx, const Json& a) {
  const int n = ctx.n;
  auto within = [&](const char* key, double normal, double least, double most) {
    const double v = a.num(key, normal);
    if (!(v >= least && v <= most)) {
      Json low(least), high(most);
      throw Error(std::string(key) + " must be " + low.dump() + ".." + high.dump());
    }
    return v;
  };
  const double cover = within("cover", .9, 0, 1), height = within("height", .35, .03, 2), dry = within("dry", .15, 0, 1), flowers = within("flowers", 0, 0, .3);
  const double fade = within("fade", 1, 0, 50), slope = std::tan(within("slope", 45, 1, 89) * M_PI / 180);
  const double low = a.num("min_height", -1e9), high = a.num("max_height", 1e9);
  const bool avoid = a.flag("avoid_cover", true);
  std::vector<Area> cells;
  if (a.has("path") || a.has("circle")) cells = read_area(n, a, 4);
  else
    for (int k = 0; k < n * n; ++k) cells.push_back({k % n, k / n, k, 1e9});
  if (cells.empty()) throw Error("the area holds no cell of the map");
  Json r = Json::object();
  r["cells"] = cells.size();
  if (cover == 0) {
    clear(ctx, cells);
    r["asked"] = 0, r["cover"] = 0;
    return r;
  }
  const std::vector<uint8_t>& stand = stands(ctx);
  Channel& turf = ctx.channel("flora.turf", 4);
  const Channel *h = ctx.find("terrain.height"), *paint = ctx.find("terrain.cover"), *depth = ctx.find("hydro.depth");
  const double most = std::min(patch(kNear, tall_of(height), 0).most, kMost);
  size_t kept[kStandsCount] = {};
  double seen = 0, grown = 0;
  for (const Area& c : cells) {
    const size_t k = size_t(c.k);
    float* to = turf.cell(c.k);
    int why = kOpen;
    if (avoid && paint && paint->cell(c.k)[3] > 80 / 255.f) why = kPainted;
    if (h) {
      const auto& y = h->data;
      const int l = c.x ? -1 : 0, o = c.x < n - 1 ? 1 : 0, u = c.z ? -n : 0, d = c.z < n - 1 ? n : 0;
      if (std::hypot((y[k + o] - y[k + l]) / std::max(1, o - l), (y[k + d] - y[k + u]) / std::max(1, (d - u) / n)) > slope) why = kSteep;
      if (y[k] < low || y[k] > high) why = kHeight;
    }
    if (why != kOpen) {
      std::fill(to, to + 4, 0.f);
      ++kept[why];
      continue;
    }
    // Under water, roads and houses it is kept, for when they go.
    const double own = cover * (fade > 0 ? clamp((c.d + .5) / fade, 0, 1) : 1);
    to[0] = float(own), to[1] = float(height), to[2] = float(dry), to[3] = float(flowers);
    why = under_water(depth, k) ? int(kWater) : int(stand[k]);
    ++kept[why];
    if (why == kOpen) seen += std::min(own, most), ++grown;
  }
  ctx.touch("flora.turf");
  const double share = seen / double(cells.size());
  r["asked"] = cover, r["cover"] = share, r["cover_where_open"] = grown > 0 ? seen / grown : 0.0;
  Json bare = Json::object(), reasons = Json::array();
  for (int why = 1; why < kStandsCount; ++why)
    if (kept[why]) bare[kStands[why]] = kept[why];
  if (bare.size()) reasons.push(std::string("part of the area bears no turf, see bare"));
  if (cover > most + .005) {
    Json top(std::round(most * 100) / 100), tall(height);
    reasons.push("blades " + tall.dump() + " m high cover at most " + top.dump() + "; the ground between them has their colour");
  }
  if (grown > 0 && std::min(cover, most) - seen / grown > .02) reasons.push(std::string("the edge thins out over fade"));
  r["bare"] = bare;
  if (cover - share > .02) r["reasons"] = reasons;
  return r;
}

Json Turf::stats(Context& ctx) {
  Json r = Json::object();
  const Channel *turf = ctx.find("flora.turf"), *depth = ctx.find("hydro.depth");
  size_t cells = 0;
  double sum = 0;
  if (turf && turf->n == ctx.n && turf->comps == 4) {
    const std::vector<uint8_t>& stand = stands(ctx);
    std::map<int, double> most;
    for (size_t k = 0; k < stand.size(); ++k) {
      const float* t = turf->cell(int(k));
      if (t[0] <= 0 || stand[k] || under_water(depth, k)) continue;
      const int tall = tall_of(t[1]);
      if (!most.count(tall)) most[tall] = std::min(patch(kNear, tall, 0).most, kMost);
      ++cells, sum += std::min(double(t[0]), most[tall]);
    }
  }
  r["trodden"] = trodden.stats();
  r["cells"] = cells, r["cover"] = cells ? sum / double(cells) : 0.0;
  return r;
}

void Turf::clear(Context& ctx, const std::vector<Area>& cells) {
  Channel* turf = ctx.find("flora.turf");
  if (!turf || turf->comps != 4) return;
  bool any = false;
  for (const Area& c : cells) {
    float* t = turf->cell(c.k);
    any |= t[0] > 0;
    std::fill(t, t + 4, 0.f);
  }
  if (any) ctx.touch("flora.turf");
}

bool Turf::burn(Context& ctx, double x, double z, double reach) {
  Channel* turf = ctx.find("flora.turf");
  if (!turf || turf->n != ctx.n || turf->comps != 4) return false;
  bool any = false;
  const int n = ctx.n;
  for (int j = std::max(0, int(std::ceil(z - reach))); j <= std::min(n - 1, int(std::floor(z + reach))); ++j)
    for (int i = std::max(0, int(std::ceil(x - reach))); i <= std::min(n - 1, int(std::floor(x + reach))); ++i) {
      float* t = turf->cell(j * n + i);
      if (t[0] <= 0 || (i - x) * (i - x) + (j - z) * (j - z) > reach * reach) continue;
      std::fill(t, t + 4, 0.f), any = true;
    }
  if (any) ctx.touch("flora.turf");
  return any;
}

const Turf::Look& Turf::look(double x, double z, float dry) {
  if (looks_.size() > 60000) looks_.clear();  // the eye has gone elsewhere
  Look& l = looks_[uint64_t(x * 2) << 32 | uint64_t(z * 2)];
  if (l.dry == dry) return l;
  double c[3], petals[3];
  turf_colour(x, z, dry, c);
  l.drift = float(turf_bloom(x, z, petals)), l.dry = dry, l.lively = float(.84 + .3 * noise3({x / 4.3, 3, z / 4.3}));
  for (int i = 0; i < 3; ++i) l.colour[i] = float(c[i]), l.petals[i] = float(petals[i]);
  return l;
}

void Turf::present(Context& ctx, Scene& scene) {
  const Channel *turf = ctx.find("flora.turf"), *ground = ctx.find("terrain.height");
  if (!scene.has_eye || !turf || !ground || turf->n != ctx.n || turf->comps != 4) return;
  const int n = ctx.n;
  const auto& h = ground->data;
  const Channel *depth = ctx.find("hydro.depth"), *snow = ctx.find("weather.snow"), *flow = ctx.find("weather.wind");
  const auto ws = ctx.records.find("weather.state");
  const Gusts gusts(ws != ctx.records.end() ? ws->second : Json());
  const std::vector<uint8_t>& stand = stands(ctx);
  auto cell = [&](int x, int z) -> const Cell* {
    const size_t k = size_t(z) * n + x;
    if (stand[k] || under_water(depth, k)) return nullptr;
    const auto* c = reinterpret_cast<const Cell*>(turf->cell(int(k)));
    return c->cover > 0 && c->height > 0 ? c : nullptr;
  };
  // How much of its height a kind has at a distance. The next one has grown up
  // before this one sinks into the ground, so nothing ever shows up at once.
  auto stature = [&](int kind, double far) {
    const Make& m = kMakes[kind];
    const double from = m.from * reach, to = m.to * reach;
    const double in = from > 0 ? eased((far - from * (1 - kBand / 2)) / (from * kBand / 2)) : 1;
    const double band = kind == kTufts || kind == kWideFlowers ? .5 : kBand / 2;
    const double out = kind == kTufts || kind == kWideFlowers ? eased((to - far) / (to * band)) : 1 - eased((far - to) / (to * band));
    return std::min(in, out);
  };
  std::unordered_map<const Mesh*, std::vector<Instance>*> lists;
  auto put = [&](int kind, int tall, int level, int variant, Instance in, const Cell& c, const Look& l, double wx, double wz, double up, int part = -1, Trodden::Lie lie = {}) {
    const Mesh& m = cut(kind, tall, level, variant, part);
    if (m.indices.empty()) return;
    auto [own, first] = lists.try_emplace(&m, nullptr);
    if (first && scene.wants(m.name)) own->second = &scene.instances[m.name], scene.add(m);
    if (!own->second) return;
    in.sy = float(c.height / kTall[tall] * l.lively * up);
    if (flow && flow->n == n) {
      const float* v = flow->cell(ctx.index(wx, wz));
      const double speed = std::hypot(v[0], v[1]);
      const double load = 1.3 * speed * speed / (144 + speed * speed) * gusts.bend(wx, wz, .9 + .45 * std::sqrt(c.height), .02 * (chance(int(wx), int(wz), 8) - .5));
      const double aside = c.height * up * load / (1 + std::fabs(load)) / std::max(1e-6, speed);
      in.lean_x = float(v[0] * aside), in.lean_z = float(v[1] * aside);
    }
    if (lie.down > 0) {  // it turns about its root
      const double rise = 1 - .9 * lie.down, along = .75 * c.height * up * std::sqrt(1 - rise * rise);
      in.sy *= float(rise);
      // Low down, those that stand about keep the light off it.
      const float dim = float(1 - .36 * lie.down * std::min(1.0, c.height / .4));
      in.r *= dim, in.g *= dim, in.b *= dim;
      in.lean_x = float(in.lean_x * rise + lie.x * along), in.lean_z = float(in.lean_z * rise + lie.z * along);
    }
    if (snow && snow->n == n) {
      const float w = float(clamp(snow->data[size_t(ctx.index(wx, wz))] * 20, 0, .85));
      in.r += (.85f - in.r) * w, in.g += (.86f - in.g) * w, in.b += (.9f - in.b) * w;
    }
    own->second->push_back(in);
  };
  auto quarter = [](int x, int z) { return float(int(chance(x, z, 3) * 4) * M_PI / 2); };
  // A metre someone trod on goes part by part, each as it lies there.
  auto lay_out = [&](int kind, int tall, int level, int variant, const Instance& in, const Cell& c, const Look& l, int x, int z, double up) {
    const auto* lies = trodden.at(z * n + x);
    if (!lies) return put(kind, tall, level, variant, in, c, l, x, z, up);
    constexpr int kParts = Trodden::kParts;
    const int turns = int(std::lround(in.yaw / (M_PI / 2)));
    for (int part = 0; part < kParts * kParts; ++part) {
      int i = part % kParts, j = part / kParts;
      for (int t = 0; t < turns; ++t) std::swap(i, j), j = kParts - 1 - j;
      put(kind, tall, level, variant, in, c, l, x, z, up, part, (*lies)[size_t(j * kParts + i)]);
    }
  };
  auto coloured = [](Instance& in, const float* c) { in.r = c[0], in.g = c[1], in.b = c[2]; };
  const double ex = scene.eye[0], ey = scene.eye[1], ez = scene.eye[2];
  auto range = [&](double far, int step, int& x0, int& x1, int& z0, int& z1) {
    auto bound = [&](double v) { return std::clamp(int(std::floor(clamp(v, -1, n) / step)), 0, (n - 1) / step); };
    x0 = bound(ex - far), x1 = bound(ex + far), z0 = bound(ez - far), z1 = bound(ez + far);
  };
  int x0, x1, z0, z1;
  // Metre by metre near the eye.
  range(kMakes[kWide].to * (1 + kBand / 2) * reach + 1, 1, x0, x1, z0, z1);
  for (int z = z0; z <= z1; ++z)
    for (int x = x0; x <= x1; ++x) {
      const Cell* c = cell(x, z);
      if (!c) continue;
      const size_t k = size_t(z) * n + x;
      const double far = std::sqrt((x - ex) * (x - ex) + (h[k] - ey) * (h[k] - ey) + (z - ez) * (z - ez));
      Instance in;
      in.x = float(x), in.y = h[k], in.z = float(z), in.yaw = quarter(x, z);
      const int west = x ? 1 : 0, o = x < n - 1 ? 1 : 0, u = z ? 1 : 0, d = z < n - 1 ? 1 : 0;
      in.rise_x = (h[k + o] - h[k - west]) / float(o + west), in.rise_z = (h[k + size_t(d) * n] - h[k - size_t(u) * n]) / float(d + u);
      const Look& l = look(x, z, c->dry);
      coloured(in, l.colour);
      const int tall = tall_of(c->height), variant = int(chance(x, z, 1) * kVariants);
      auto level_of = [&](const double* levels, int count, double want, double dice) {
        int i = -1;
        while (i + 1 < count && levels[i + 1] <= want + 1e-6) ++i;
        const double from = i < 0 ? 0 : levels[i];
        return i + 1 < count && dice * (levels[i + 1] - from) < want - from - 1e-6 ? i + 1 : i;
      };
      const int level = level_of(kLevels, int(std::size(kLevels)), c->cover, chance(x, z, 2));
      // The last blades end sooner on some cells than on others, so that no line shows.
      const double ragged = 1 + .33 * chance(x, z, 9);
      for (int kind : {kNear, kMiddle, kWide}) {
        const double up = level < 0 ? 0 : kind == kWide ? std::min(stature(kind, far), stature(kind, std::max(far * ragged, kMakes[kWide].to * .6 * reach))) : stature(kind, far);
        if (up > .01) lay_out(kind, tall, level, variant, in, *c, l, x, z, up);
      }
      if (c->flowers <= 0) continue;
      // Flowers stand in drifts.
      const int bloom = level_of(kBlooms, int(std::size(kBlooms)), c->flowers * l.drift, chance(x, z, 4));
      if (bloom < 0) continue;
      coloured(in, l.petals);
      for (int kind : {kFlowers, kWideFlowers}) {
        const double up = kind == kWideFlowers ? std::min(stature(kind, far), stature(kind, std::max(far * ragged, kMakes[kind].to * .45 * reach))) : stature(kind, far);
        if (up > .01) lay_out(kind, tall, bloom, variant, in, *c, l, x, z, up);
      }
    }
  // Four metres at a time farther off, where all of it is alike.
  range(kMakes[kTufts].to * reach + kBlock, kBlock, x0, x1, z0, z1);
  for (int bz = z0; bz <= z1; ++bz)
    for (int bx = x0; bx <= x1; ++bx) {
      const int x = bx * kBlock, z = bz * kBlock;
      if (x + kBlock > n || z + kBlock > n) continue;
      const double cx = x + 1.5, cz = z + 1.5;
      const double flat = std::hypot(cx - ex, cz - ez);
      if (flat > kMakes[kTufts].to * reach) continue;
      const float *a = &h[size_t(z) * n + x], *b = a + size_t(kBlock - 1) * n;
      const double y = (a[0] + a[3] + b[0] + b[3]) / 4, far = std::hypot(flat, y - ey), up = stature(kTufts, far);
      if (up <= .01) continue;
      Cell all{0, 0, 0, 0};
      int held = 0;
      for (int j = 0; j < kBlock; ++j)
        for (int i = 0; i < kBlock; ++i)
          if (const Cell* c = cell(x + i, z + j)) all.cover += c->cover / 16, all.height += c->height, all.dry += c->dry, ++held;
      // Where part of it is bare the ground alone shows the rest.
      if (held < kBlock * kBlock || chance(bx, bz, 5) > all.cover * 1.4) continue;
      all.height /= float(held), all.dry /= float(held);
      Instance in;
      in.rise_x = (a[3] - a[0] + b[3] - b[0]) / 6, in.rise_z = (b[0] - a[0] + b[3] - a[3]) / 6;
      const double aside_x = chance(bx, bz, 6) * 2 - 1, aside_z = chance(bx, bz, 7) * 2 - 1;  // out of rank and file
      in.x = float(cx + aside_x), in.y = float(y + in.rise_x * aside_x + in.rise_z * aside_z), in.z = float(cz + aside_z), in.yaw = quarter(bx, bz);
      const Look& l = look(cx, cz, all.dry);
      coloured(in, l.colour);
      put(kTufts, tall_of(all.height), 0, int(chance(bx, bz, 1) * kVariants), in, all, l, cx, cz, up);
    }
}

}  // namespace tessera
