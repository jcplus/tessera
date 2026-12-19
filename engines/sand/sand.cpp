// Sand engine: a layer of loose sand on top of the solid ground. It slides
// where it stands steeper than it can, damp sand holds and dry sand runs;
// currents and waves carry it along the bed; water soaks in, wells out and
// wets it. Digging, pouring and stamping move real volumes.
//
// The surface is terrain.height itself, so every other engine stands on the
// same ground. Under the layer lies rock that nothing here can move.
//
// Work is done in tiles that rest while nothing changes in them. Both sides
// of an edge between cells use the same flux: sand is neither made nor lost.
//
// Channels: reads terrain.height, hydro.depth, hydro.current, hydro.sea and
// weather.rain; writes sand.depth, sand.moisture, sand.packing, sand.table,
// sand.origin, terrain.height and, where water passes through the surface,
// hydro.depth.
#include <algorithm>
#include <cmath>
#include <queue>

#include "law.hpp"
#include "tessera/kernel.hpp"

namespace tessera {
namespace {
using namespace sand;

constexpr double kStep = .1;       // seconds
constexpr int kTile = 16;          // cells per side
constexpr double kSkin = .05;      // metres of surface that arriving sand mixes with
constexpr double kDeepTable = 3;   // ground water this far down where there is no sea
constexpr float kSome = 1e-4f;     // less sand than this is bare ground

class Sand : public Engine {
 public:
  std::string name() const override { return "sand"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "sand";
    d["version"] = kVersion;
    d["summary"] = "Loose sand on the ground: slopes that slide to rest, damp sand that stands and dry sand that runs, beds that currents and surf carry along, ground water, digging and heaping. No sand is made or lost.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "hydro.depth", "hydro.current", "hydro.sea", "weather.state", "weather.rain", "planet.state"});
    d["writes"] = Json::list(std::vector<std::string>{"sand.depth", "sand.moisture", "sand.packing", "sand.table", "sand.origin", "sand.flow", "terrain.height", "hydro.depth (seepage)"});
    d["presents"] = false;
    Json& o = d["ops"];
    o["reset"] = op_spec("Turn all sand into solid ground; the surface stays.", Json());
    o["lay"] = op_spec("Make the top of the ground sand. The surface stays as it is.",
                       Json::parse(R"({"where":"shore|all|region; shore is the default without a region","circle":"{x,z,r}","path":"[[x,z],...] closed, or with radius a band along it","radius":"half width of a band, metres","depth":"metres of sand, 0..50, default 2; 0 takes the layer away","band":"shore: metres above the sea that still are beach, 0..20, default 2.5","packing":"-1 stamped .. 0 as it grew .. 1 just poured, default 0"})"));
    o["pour"] = op_spec("Pour sand: it fills the ground up to a heap that rests at its own slope.", Json::parse(R"({"x":"metres","z":"metres","volume":"cubic metres, 0..100000, default 5","radius":"width of the stream, 0.5..30, default 1","moisture":"0 dry .. 1 soaked, default 0.05"})"));
    o["dig"] = op_spec("Dig sand out. The walls stand as steep as the sand they lay bare, so a deeper hole is a wider one; returns the volume that came out.", Json::parse(R"({"x":"metres","z":"metres","volume":"cubic metres, 0..100000, default 2","radius":"of the floor, 0.5..30, default 1.5"})"));
    o["press"] = op_spec("Stamp or loosen the surface.", Json::parse(R"({"x":"metres","z":"metres","radius":"0.5..100, default 2","packing":"-1..1, default -1"})"));
    o["flow"] = op_spec("How fast the bed changes against the water: 1 is real time, more bakes months of scour and silting in minutes.", Json::parse(R"({"pace":"0..1000, default 1"})"));
    o["at"] = op_spec("The sand at a point: depth, moisture, packing, ground water, the steepest slope it holds and the highest wall that stands upright.", Json::parse(R"({"x":"metres","z":"metres"})"));
    o["simulate"] = op_spec("Advance time with the water as it is now; until the sand rests or for a fixed time.", Json::parse(R"({"seconds":"default 10","until":"time|settled; default time","max_seconds":"cap for settled, default 600"})"));
    o["stats"] = op_spec("Volume, cells with sand, steepest slope, tiles at work.", Json());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    if (op == "reset") {
      for (const char* c : {"sand.depth", "sand.moisture", "sand.packing", "sand.table", "sand.origin"}) ctx.channels.erase(c);
      ctx.records.erase("sand.flow");
      awake_.clear(), seen_.clear(), clock_ = 0;
      return Json::object();
    }
    if (op == "lay") return lay(ctx, a);
    if (op == "flow") {
      const double pace = a.num("pace", 1);
      if (!(pace >= 0 && pace <= 1000)) throw Error("pace must be 0..1000");
      ctx.records["sand.flow"] = Json::object();
      ctx.records["sand.flow"]["pace"] = pace;
      wake_all(ctx);
      return ctx.records["sand.flow"];
    }
    if (op == "pour") return pour(ctx, a);
    if (op == "stats") return stats(ctx);
    if (op != "dig" && op != "press" && op != "at" && op != "simulate") throw Error("sand has no op '" + op + "'");
    if (!ctx.find("sand.depth")) throw Error("there is no sand; use sand.lay or sand.pour first");
    notice(ctx);
    if (op == "dig") return dig(ctx, a);
    if (op == "press") {
      const double packing = a.num("packing", -1), r = a.num("radius", 2);
      if (!(packing >= -1 && packing <= 1)) throw Error("packing must be -1..1");
      if (!(r >= .5 && r <= 100)) throw Error("radius must be 0.5..100");
      const double x = place(ctx, a, "x"), z = place(ctx, a, "z");
      auto& w = ctx.channel("sand.packing").data;
      int cells = 0;
      around(ctx.n, x, z, r, [&](int k, double) { w[k] = float(packing), ++cells, wake(ctx, k); });
      Json out = Json::object();
      out["cells"] = cells;
      return out;
    }
    if (op == "at") {
      const int k = ctx.index(place(ctx, a, "x"), place(ctx, a, "z"));
      const Ground g(ctx);
      const double c = cohesion(g.wet[k], g.pack[k]);
      const Strength s = hold(g, k);
      Json out = Json::object();
      out["depth"] = g.deep[k], out["moisture"] = g.wet[k], out["packing"] = g.pack[k], out["water_table"] = g.table[k];
      out["steepest"] = std::atan(s.crit) * 180 / M_PI, out["cohesion"] = c, out["upright"] = c > 1 ? upright(c) : 0;
      return out;
    }
    const double seconds = a.num("seconds", 10), cap = a.num("max_seconds", 600);
    const bool settle = a.text("until", "time") == "settled";
    if (!(seconds >= 0 && cap >= 0 && seconds <= 1e5 && cap <= 1e5)) throw Error("seconds out of range");
    const long steps = std::lround((settle ? cap : seconds) / kStep);
    long done = 0;
    wake_all(ctx);
    // Drying and seeping go on for long after; at rest means no sand moves.
    for (int quiet = 0; done < steps && !(settle && quiet > 10); ++done) quiet = step(ctx) < 1e-5 ? quiet + 1 : 0;
    ctx.touch("terrain.height");
    Json r = stats(ctx);
    r["seconds"] = double(done) * kStep, r["settled"] = settle && done < steps;
    return r;
  }

  bool tick(Context& ctx, double dt) override {
    if (!ctx.find("sand.depth") || !ctx.find("terrain.height")) return false;
    clock_ += std::min(dt, .25);
    bool moving = false, worked = false;
    for (; clock_ >= kStep; clock_ -= kStep) {
      if (!worked) notice(ctx);
      worked = true, moving |= step(ctx) > 1e-5;
    }
    if (worked) moving_ = moving;
    if (moving) ctx.touch("terrain.height");
    return moving_;
  }

  Json save(const Context&) const override {
    Json s = Json::object();
    s["clock"] = clock_;
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    clock_ = s.num("clock", 0);
    awake_.clear(), seen_.clear();
    if (ctx.find("sand.depth")) notice(ctx), wake_all(ctx);
  }

 private:
  std::vector<uint8_t> awake_;  // per tile
  std::vector<float> seen_;     // terrain.height as this engine left it
  std::vector<float> rest_;     // level the ground water returns to
  std::vector<float> flux_x_, flux_z_, share_, start_;
  double clock_ = 0;
  bool moving_ = false;
  uint32_t age_ = 0;

  struct Ground {
    int n;
    std::vector<float>&h, &deep, &wet, &pack, &table, &origin;
    Channel *water, *current;
    explicit Ground(Context& ctx)
        : n(ctx.n), h(ctx.channel("terrain.height").data), deep(ctx.channel("sand.depth").data), wet(ctx.channel("sand.moisture").data),
          pack(ctx.channel("sand.packing").data), table(ctx.channel("sand.table").data), origin(ctx.channel("sand.origin").data),
          water(ctx.find("hydro.depth")), current(ctx.find("hydro.current")) {
      if (current && current->comps != 2) current = nullptr;
    }
    double depth(int k) const { return water ? water->data[k] : 0; }
  };

  static double place(const Context& ctx, const Json& a, const char* axis) {
    const double v = a.num(axis, ctx.n / 2.0);
    if (!(v >= 0 && v <= ctx.n - 1)) throw Error(std::string(axis) + " is outside the map");
    return v;
  }
  template <class F>
  static void around(int n, double x, double z, double r, F f) {
    for (int j = std::max(0, int(std::ceil(z - r))); j <= std::min(n - 1, int(z + r)); ++j)
      for (int i = std::max(0, int(std::ceil(x - r))); i <= std::min(n - 1, int(x + r)); ++i)
        if (const double d = std::hypot(i - x, j - z); d <= r) f(j * n + i, d);
  }
  static int tiles(int n) { return (n + kTile - 1) / kTile; }
  void wake(const Context& ctx, int k) {
    const int m = tiles(ctx.n);
    awake_.resize(size_t(m) * m, 0);
    awake_[size_t(k / ctx.n / kTile) * m + k % ctx.n / kTile] = 1;
  }
  void wake_all(const Context& ctx) { awake_.assign(size_t(tiles(ctx.n)) * tiles(ctx.n), 1); }

  // Ground that others have raised or lowered since: the layer rides on it.
  void notice(Context& ctx) {
    const auto& h = ctx.channel("terrain.height").data;
    auto& origin = ctx.channel("sand.origin").data;
    if (seen_.size() != h.size()) {
      seen_ = h, wake_all(ctx), settle_table(ctx);
      return;
    }
    for (size_t k = 0; k < h.size(); ++k)
      if (h[k] != seen_[k]) origin[k] += h[k] - seen_[k], seen_[k] = h[k], wake(ctx, int(k));
  }

  // Level the ground water returns to: the sea, pumped up a little behind the
  // waterline by the waves, or deep down where there is none.
  void settle_table(Context& ctx) {
    const int n = ctx.n;
    const auto& origin = ctx.channel("sand.origin").data;
    const Channel* sea = ctx.find("hydro.sea");
    rest_.assign(size_t(n) * n, 0);
    std::vector<float> far(size_t(n) * n, -1);
    std::queue<int> open;
    double level = 0;
    if (sea)
      for (int k = 0; k < n * n; ++k)
        if (sea->data[k] > 0) far[k] = 0, open.push(k);
    if (!open.empty()) level = sea_level(ctx);
    while (!open.empty()) {
      const int k = open.front(), x = k % n;
      open.pop();
      for (int j : {x > 0 ? k - 1 : -1, x < n - 1 ? k + 1 : -1, k >= n ? k - n : -1, k < n * n - n ? k + n : -1})
        if (j >= 0 && far[j] < 0) far[j] = far[k] + 1, open.push(j);
    }
    for (int k = 0; k < n * n; ++k)
      rest_[k] = far[k] < 0 ? origin[k] - float(kDeepTable) : float(std::min(level + .15 * (1 - std::exp(-far[k] / 5.0)), std::max<double>(origin[k], level)));
  }
  static double sea_level(Context& ctx) {
    double level = 0;
    if (auto p = ctx.records.find("planet.state"); p != ctx.records.end() && p->second.is_object()) level = p->second.num("sea_level", 0);
    for (const auto& e : ctx.record("hydro.edges").items())
      if (e.text("kind", "") == "sea") level = e.num("level", level);
    return level;
  }

  static Strength hold(const Ground& g, int k) {
    const int n = g.n, x = k % n, z = k / n;
    float foot = g.h[k];
    for (int j = std::max(0, z - 1); j <= std::min(n - 1, z + 1); ++j)
      for (int i = std::max(0, x - 1); i <= std::min(n - 1, x + 1); ++i) foot = std::min(foot, g.h[size_t(j) * n + i]);
    return strength(g.wet[k], g.pack[k], g.h[k] - foot, g.h[k] - g.table[k], g.depth(k));
  }

  Json lay(Context& ctx, const Json& a) {
    const int n = ctx.n;
    if (!ctx.find("terrain.height")) throw Error("sand needs terrain.height");
    const bool region = a.has("circle") || a.has("path");
    const std::string where = a.text("where", region ? "region" : "shore");
    const double depth = a.num("depth", 2), band = a.num("band", 2.5), packing = a.num("packing", 0);
    if (where != "shore" && where != "all" && where != "region") throw Error("where must be shore, all or region");
    if (where == "region" && !region) throw Error("a region needs circle or path");
    if (!(depth >= 0 && depth <= 50)) throw Error("depth must be 0..50");
    if (!(band >= 0 && band <= 20)) throw Error("band must be 0..20");
    if (!(packing >= -1 && packing <= 1)) throw Error("packing must be -1..1");
    std::vector<float> share(size_t(n) * n, 0);
    if (where == "all") std::fill(share.begin(), share.end(), 1.f);
    else if (where == "region") {
      for (const auto& c : read_area(n, a, 4)) share[c.k] = float(std::min(1.0, (c.d + .5) / 3));  // thins out at the rim
    } else {
      const Channel* sea = ctx.find("hydro.sea");
      if (!sea || std::none_of(sea->data.begin(), sea->data.end(), [](float v) { return v > 0; })) throw Error("there is no sea; set hydro.edge, run hydro.simulate, or give a region");
      // The sea bed and what is joined to it up to the top of the beach.
      const auto& h = ctx.channel("terrain.height").data;
      const double level = sea_level(ctx);
      std::vector<int> open;
      for (int k = 0; k < n * n; ++k)
        if (sea->data[k] > 0) share[k] = 1, open.push_back(k);
      while (!open.empty()) {
        const int k = open.back(), x = k % n;
        open.pop_back();
        for (int j : {x > 0 ? k - 1 : -1, x < n - 1 ? k + 1 : -1, k >= n ? k - n : -1, k < n * n - n ? k + n : -1})
          if (j >= 0 && !share[j] && h[j] < level + band) share[j] = float(clamp((level + band - h[j]) / std::max(.5 * band, .1), .05, 1)), open.push_back(j);
      }
    }
    start(ctx);
    Ground g(ctx);
    int cells = 0;
    for (int k = 0; k < n * n; ++k) {
      if (!share[k]) continue;
      g.deep[k] = float(depth * share[k]), g.pack[k] = float(packing), g.origin[k] = g.h[k], ++cells;
    }
    settle_table(ctx);
    for (int k = 0; k < n * n; ++k)
      if (share[k]) g.table[k] = rest_[k], g.wet[k] = g.depth(k) > .001 ? 1.f : float(surface_moisture(g.h[k] - g.table[k]));
    wake_all(ctx);
    Json r = stats(ctx);
    r["laid"] = cells;
    return r;
  }
  // Channels for a map that had no sand yet.
  void start(Context& ctx) {
    const bool fresh = !ctx.find("sand.depth");
    Ground g(ctx);
    if (fresh) g.origin = g.h;
    notice(ctx);
    if (!fresh) return;
    settle_table(ctx);
    for (size_t k = 0; k < g.h.size(); ++k) g.table[k] = rest_[k], g.wet[k] = float(surface_moisture(g.h[k] - g.table[k]));
  }

  // Level at which a shape over or under the ground holds a given volume.
  template <class F>
  static double level_for(double lo, double hi, double volume, bool rising, F held) {
    for (int i = 0; i < 50; ++i) {
      const double mid = .5 * (lo + hi);
      ((held(mid) < volume) == rising ? lo : hi) = mid;
    }
    return .5 * (lo + hi);
  }

  Json pour(Context& ctx, const Json& a) {
    if (!ctx.find("terrain.height")) throw Error("sand needs terrain.height");
    const double x = place(ctx, a, "x"), z = place(ctx, a, "z"), volume = a.num("volume", 5), r = a.num("radius", 1), moisture = a.num("moisture", .05);
    if (!(volume > 0 && volume <= 1e5)) throw Error("volume must be in (0, 100000]");
    if (!(r >= .5 && r <= 30)) throw Error("radius must be 0.5..30");
    if (!(moisture >= 0 && moisture <= 1)) throw Error("moisture must be 0..1");
    start(ctx);
    Ground g(ctx);
    // A heap with flanks at their slope of rest and a top as round as the
    // stream is wide. It fills hollows first.
    const double slope = heap_slope(moisture), round = .6 * r, tall = std::cbrt(3 * volume * slope * slope / M_PI);
    const double reach = 3 * tall / slope + 3 * r + 3;
    std::vector<std::pair<int, double>> cells;
    double low = 1e30, high = -1e30;
    around(ctx.n, x, z, reach, [&](int k, double d) {
      const double below = slope * (std::sqrt(d * d + round * round) - round);
      cells.push_back({k, below}), low = std::min(low, g.h[k] + below), high = std::max(high, g.h[k] + below);
    });
    auto held = [&](double top) {
      double sum = 0;
      for (const auto& [k, below] : cells) sum += std::max(0.0, top - below - g.h[k]);
      return sum;
    };
    const double top = level_for(low, high + volume, volume, true, held);
    for (const auto& [k, below] : cells) {
      const double add = top - below - g.h[k];
      if (add <= 0) continue;
      g.wet[k] = float((g.wet[k] * kSkin + moisture * add) / (kSkin + add));
      g.pack[k] = float(mix(g.pack[k], 1, std::min(1.0, add / kSkin)));
      g.h[k] += float(add), g.deep[k] += float(add), seen_[k] = g.h[k], wake(ctx, k);
    }
    ctx.touch("terrain.height");
    Json out = Json::object();
    out["poured"] = volume, out["top"] = top, out["volume"] = total(g);
    return out;
  }

  Json dig(Context& ctx, const Json& a) {
    const double x = place(ctx, a, "x"), z = place(ctx, a, "z"), volume = a.num("volume", 2), r = a.num("radius", 1.5);
    if (!(volume > 0 && volume <= 1e5)) throw Error("volume must be in (0, 100000]");
    if (!(r >= .5 && r <= 30)) throw Error("radius must be 0.5..30");
    Ground g(ctx);
    const int at = ctx.index(x, z);
    const double table = g.table[at], damp = std::max<double>(std::min(g.wet[at], .8f), bared_moisture(std::max(g.h[at] - .5 - table, .05), g.origin[at] - table, 1));
    // Dug out in one go, a wall has to hold for as deep as the hole gets.
    const double deep = std::max(.3, volume / (M_PI * r * r));
    const double slope = std::min(2.0, steepest(cohesion(damp, std::max<double>(g.pack[at], 0)), deep, kRepose)), soaked = std::min(.3, slope);
    const double reach = r + std::cbrt(3 * volume / M_PI) / soaked + 3;
    std::vector<std::pair<int, double>> cells;
    double low = 1e30, high = -1e30;
    around(ctx.n, x, z, reach, [&](int k, double d) {
      if (g.deep[k] < kSome) return;
      cells.push_back({k, std::max(0.0, d - r)}), low = std::min<double>(low, g.h[k] - g.deep[k]), high = std::max<double>(high, g.h[k]);
    });
    // Floor, then walls: flat where the ground water runs in, steep above it.
    auto cut = [&](double floor, const std::pair<int, double>& c) {
      const double sunk = table - floor;
      const double wall = sunk > 0 ? std::max(soaked * c.second, sunk + slope * (c.second - sunk / soaked)) : slope * c.second;
      return clamp(g.h[c.first] - floor - wall, 0, g.deep[c.first]);
    };
    auto held = [&](double floor) {
      double sum = 0;
      for (const auto& c : cells) sum += cut(floor, c);
      return sum;
    };
    Json out = Json::object();
    double taken = 0;
    if (!cells.empty()) {
      const double floor = level_for(low, high, volume, false, held);
      for (const auto& c : cells) {
        const double gone = cut(floor, c);
        const int k = c.first;
        if (gone <= 0) continue;
        g.h[k] -= float(gone), g.deep[k] = std::max(0.f, g.deep[k] - float(gone)), seen_[k] = g.h[k], taken += gone, wake(ctx, k);
        g.wet[k] = std::max(g.wet[k], float(bared_moisture(g.h[k] - g.table[k], g.origin[k] - g.table[k], g.origin[k] - g.h[k])));
        if (g.pack[k] > 0) g.pack[k] *= float(1 - std::min(1.0, gone / .3));  // under the loose top lies firm sand
      }
      out["floor"] = floor;
    }
    ctx.touch("terrain.height");
    out["dug"] = taken, out["volume"] = total(g);
    return out;
  }

  // One step over the tiles at work. Returns the most any cell moved.
  double step(Context& ctx) {
    Ground g(ctx);
    const int n = g.n, m = tiles(n);
    const size_t count = size_t(n) * n;
    if (awake_.size() != size_t(m) * m) wake_all(ctx);
    if (flux_x_.size() != count) flux_x_.assign(count, 0), flux_z_.assign(count, 0), share_.assign(count, 1), start_.assign(count, 0);
    if (rest_.size() != count || ++age_ % 100 == 0) settle_table(ctx);  // the sea comes and goes
    double pace = 1, rain = 0;
    if (auto it = ctx.records.find("sand.flow"); it != ctx.records.end() && it->second.is_object()) pace = it->second.num("pace", 1);
    const Channel* falls = ctx.find("weather.rain");
    if (auto it = ctx.records.find("weather.state"); falls && it != ctx.records.end() && it->second.is_object())
      rain = it->second.num("time_scale", 60) / 3.6e6 * kStep / (kPores * kSkin);  // share of the pores of the skin for each mm/h

    // Water at work wakes a tile that rests.
    auto cells = [&](int t, auto f) {
      const int x0 = t % m * kTile, z0 = t / m * kTile;
      for (int z = z0; z < std::min(n, z0 + kTile); ++z)
        for (int x = x0; x < std::min(n, x0 + kTile); ++x)
          if (!f(z * n + x, x, z)) return;
    };
    auto speed = [&](int k) { return g.current ? std::hypot(g.current->data[size_t(k) * 2], g.current->data[size_t(k) * 2 + 1]) : 0.f; };
    std::vector<int> work;
    std::vector<uint8_t> near(size_t(m) * m, 0);
    for (int t = 0; t < m * m; ++t) {
      if (!awake_[t])
        cells(t, [&](int k, int, int) {
          if (g.deep[k] < kSome) return true;
          const double d = g.depth(k);
          if ((d > .0006 && (g.wet[k] < .99f || bedload(speed(k), d) > 1e-8)) || (rain > 0 && falls->data[k] > 0 && g.wet[k] < .85f)) awake_[t] = 1;
          return !awake_[t];
        });
      if (!awake_[t]) continue;
      for (int j = std::max(0, t / m - 1); j <= std::min(m - 1, t / m + 1); ++j)
        for (int i = std::max(0, t % m - 1); i <= std::min(m - 1, t % m + 1); ++i) near[size_t(j) * m + i] = 1;
    }
    for (int t = 0; t < m * m; ++t)
      if (near[t]) work.push_back(t);
    auto working = [&](int x, int z) { return near[size_t(z / kTile) * m + x / kTile] != 0; };

    // Sand through the edge between cells i and j, metres, above 0 from i to j.
    const double most = .02 / kStep;
    auto through = [&](int i, int j, int side, int comp, bool inner) {
      double out = 0;
      const double hi = g.h[i], hj = g.h[j];
      // By water: the load of the cell it comes from, and the stirred grains
      // that roll downhill.
      auto load = [&](int k) {
        if (!g.current || g.deep[k] < kSome) return 0.0;
        const double v = speed(k);
        return v > 0 ? std::min(bedload(v, g.depth(k)) * pace, most) * g.current->data[size_t(k) * 2 + comp] / v : 0.0;
      };
      const double a = load(i), b = load(j);
      if (a || b) out += (std::max(a, 0.0) + std::min(b, 0.0)) * kStep + clamp(.3 * .5 * (std::fabs(a) + std::fabs(b)) * kStep, 0, .2) * (hi - hj);
      // By its own weight, where it stands steeper than it can.
      const double fall = hi - hj;
      const int from = fall > 0 ? i : j, to = fall > 0 ? j : i;
      if (std::fabs(fall) > .25 && g.deep[from] >= kSome) {
        const double across = inner ? .25 * (double(g.h[i + side]) + g.h[j + side] - g.h[i - side] - g.h[j - side]) : 0, steep = std::hypot(fall, across);
        const Strength s = hold(g, from);
        const double soft = ramp(.03, .14, g.depth(to));  // water at its foot softens a bank
        const double crit = mix(s.crit, std::min(s.crit, .55), soft), rate = mix(s.rate, std::min(s.rate, .012), soft);
        if (steep > crit + 2e-5) out += fall * (1 - crit / steep) * rate;
      }
      return out;
    };
    for (int t : work)
      cells(t, [&](int k, int x, int z) {
        flux_x_[k] = x < n - 1 && working(x + 1, z) ? float(through(k, k + 1, n, 0, z > 0 && z < n - 1)) : 0;
        flux_z_[k] = z < n - 1 && working(x, z + 1) ? float(through(k, k + n, 1, 1, x > 0 && x < n - 1)) : 0;
        return true;
      });
    // No cell gives more sand than it has.
    auto west = [&](int k, int x, int z) { return x > 0 && working(x - 1, z) ? flux_x_[k - 1] : 0.f; };
    auto north = [&](int k, int x, int z) { return z > 0 && working(x, z - 1) ? flux_z_[k - n] : 0.f; };
    for (int t : work)
      cells(t, [&](int k, int x, int z) {
        const float out = std::max(flux_x_[k], 0.f) + std::max(flux_z_[k], 0.f) + std::max(-west(k, x, z), 0.f) + std::max(-north(k, x, z), 0.f);
        share_[k] = out > g.deep[k] ? g.deep[k] / out : 1.f, start_[k] = g.wet[k];
        return true;
      });
    for (int t : work)
      cells(t, [&](int k, int x, int z) {
        if (flux_x_[k]) flux_x_[k] *= share_[flux_x_[k] > 0 ? k : k + 1];
        if (flux_z_[k]) flux_z_[k] *= share_[flux_z_[k] > 0 ? k : k + n];
        return true;
      });

    const double wind_dry = .0042 * kStep;
    double moved = 0;
    for (int t : work) {
      bool busy = false;
      cells(t, [&](int k, int x, int z) {
        const float w = west(k, x, z), a = north(k, x, z), e = -flux_x_[k], s = -flux_z_[k], change = w + a + e + s;
        float arrived = 0, carried = 0;
        const int from[4] = {k - 1, k - n, k + 1, k + n};
        const float in[4] = {w, a, e, s};
        for (int q = 0; q < 4; ++q)
          if (in[q] > 0) arrived += in[q], carried += in[q] * start_[from[q]];
        if (change) {
          const float before = g.h[k];
          g.h[k] += change, g.deep[k] = std::max(0.f, g.deep[k] + (g.h[k] - before)), seen_[k] = g.h[k];
          moved = std::max(moved, std::fabs(double(change)));
          busy |= std::fabs(change) > 1e-6f;
        }
        if (g.deep[k] < kSome) return true;
        double wet = (start_[k] * kSkin + carried) / (kSkin + arrived), pack = g.pack[k];
        // What slid down lies loose; stamped sand stays firm under it, less so.
        if (arrived > 0) pack = pack >= 0 ? std::max(pack, ramp(0, .004, arrived)) : std::min(pack + arrived / .05, 0.0);

        const double depth = g.depth(k), ground = g.h[k];
        double table = g.table[k];
        // Ground water: back to its level within minutes, up under standing
        // water, up by what soaks in where it lies deep.
        const double before_table = table;
        table += (rest_[k] - table) * (1 - std::exp(-kStep / 80));
        const double high = ramp(.25, .45, g.origin[k] - rest_[k]), passing = exchange(table, ground, depth, wet);
        const double soaks = std::min(std::max(-passing, 0.0), depth / kStep), open = ramp(1, .5, depth);
        if (table < ground + depth)
          table = std::min(table + (ramp(.0008, .004, depth) * (.022 + .2 * ramp(.02, .2, depth)) * (1 - high) + soaks / .3 * high) * kStep, ground + depth);
        table -= std::max(passing, 0.0) * kStep / kPores;
        table = std::min(table, std::max<double>(g.origin[k], ground + depth) + .004);
        if (std::fabs(table - before_table) > 1e-5) g.table[k] = float(table), busy = true;
        if (g.water && open > 0 && (soaks > 0 || passing > 0)) {
          const float next = float(std::max(0.0, depth + (passing > 0 ? passing : -soaks) * open * kStep));
          busy |= std::fabs(next - depth) > 1e-6, g.water->data[k] = next;
        }

        // Moisture of the surface.
        const double above = ground - g.table[k], covered = ramp(.0003, .0015, depth);
        if (covered > 0) {
          wet = mix(wet, 1, covered * (1 - std::exp(-kStep * 9)));
          pack *= std::exp(-kStep * covered * ((pack > 0 ? .25 : 0) + 1.6 * std::min(speed(k), 3.f) * (pack < 0 ? 1 : 0)));
        }
        if (covered < 1) {
          const double rest = std::max(surface_moisture(above), bared_moisture(above, g.origin[k] - g.table[k], g.origin[k] - ground));
          if (rain > 0) wet = std::min(std::max(wet, .85), wet + rain * falls->data[k]);
          if (wet > rest) {
            const double drains = wet > .74 ? (wet - .7) / 3 * ramp(-.02, .08, above) * kStep : 0;
            const double dries = wind_dry * (1 + 1.5 * std::max(pack, 0.0)) * mix(1, .3, ramp(.3, .45, above)) * (pack < -.2 ? .33 : 1);
            wet = std::max(wet - (drains + dries) * (1 - covered), std::max(rest, pack < -.2 ? std::min(wet, .2) : 0.0));
          } else {
            // A dry heap on damp ground stays dry for long.
            wet += (rest - wet) * (1 - std::exp(-kStep * mix(1.4, .015, ramp(.01, .06, ground - g.origin[k])))) * (1 - covered);
          }
          if (pack > 0) pack = std::max(pack - kStep / 1500, 0.0);
        }
        busy |= std::fabs(wet - start_[k]) > 1e-5;
        g.wet[k] = float(clamp(wet, 0, 1)), g.pack[k] = float(clamp(pack, -1, 1));
        return true;
      });
      awake_[t] = busy;
    }
    return moved;
  }

  static double total(const Ground& g) {
    double sum = 0;
    for (float v : g.deep) sum += v;
    return sum;
  }
  Json stats(Context& ctx) {
    Json r = Json::object();
    if (!ctx.find("sand.depth")) {
      r["volume"] = 0, r["cells"] = 0;
      return r;
    }
    const Ground g(ctx);
    const int n = g.n;
    int cells = 0;
    double steep = 0;
    for (int k = 0; k < n * n; ++k) {
      if (g.deep[k] < kSome) continue;
      ++cells;
      for (int j : {k % n ? k - 1 : k, k % n < n - 1 ? k + 1 : k, k >= n ? k - n : k, k < n * n - n ? k + n : k}) steep = std::max<double>(steep, g.h[k] - g.h[j]);
    }
    r["volume"] = total(g), r["cells"] = cells, r["steepest"] = std::atan(steep) * 180 / M_PI;
    r["tiles_at_work"] = int(std::count(awake_.begin(), awake_.end(), 1));
    return r;
  }
};

}  // namespace
TESSERA_ENGINE(Sand, "sand")
}  // namespace tessera
