// Hydro engine: shallow water on a height field, one metre per cell. Depth
// lives in the cells, velocity on the edges between them. Velocity changes
// with the slope of the surface, the water it runs with (momentum carried
// along and across) and the roughness of the bed; then every edge moves the
// depth of its upstream side. What one cell loses the next one gains, so
// volume is conserved exactly apart from sources, outlets and the border.
//
// The border is open: water that reaches it runs on beyond the map. Rivers
// that come from outside, the sea, lakes that go on outside and walls are
// recorded in hydro.edges. Swell (hydro.swell) comes in over a sea border and
// runs up the shore as part of the flow; the wind sea only moves the surface
// that is drawn.
//
// Water that leaves the ground at a fall (hydro.falls) is worked as particles
// in a box of air about it (spray.cpp) and joins the flow where it lands.
//
// Channels: reads terrain.height and terrain.inflow, writes hydro.depth,
// hydro.spring and hydro.foam. The transport runs on the CPU or, with device gpu, as Metal or
// Vulkan compute.
#include <algorithm>
#include <cmath>
#include <map>
#include <queue>

#include "sea.hpp"
#include "spray.hpp"
#include "surf.hpp"
#include "tessera/kernel.hpp"

namespace tessera {
namespace {

constexpr double kStep = 1.0 / 40;  // 40 Hz; each step takes as many passes as the waves need
constexpr int kWatch = 5;           // steps between looks at the fastest wave
constexpr double kStill = 6e-5;     // metres of change in a step below which water counts as at rest
constexpr float kThin = 1e-4f;      // thinner films stay where they are

using hydro::Pair;

struct Drop {
  double x, z, y, speed, amount;
};

const char* kMetal = R"(
#include <metal_stdlib>
using namespace metal;
struct P { uint n; uint count; float dt; uint ports; float g; uint cells; float rough; float cap; };
kernel void sources(device float* d [[buffer(0)]], device const float4* ports [[buffer(1)]],
                    constant P& p [[buffer(2)]], uint t [[thread_position_in_grid]]) {
  if (t >= p.ports) return;
  float4 q = ports[t];
  if (q.y > 0) d[uint(q.x)] += q.z * p.dt;
}
kernel void outlets(device float* d [[buffer(0)]], device const float4* ports [[buffer(1)]],
                    constant P& p [[buffer(2)]], uint t [[thread_position_in_grid]]) {
  if (t >= p.ports) return;
  float4 q = ports[t];
  if (q.y < 0) { uint k = uint(q.x); d[k] -= min(d[k], q.z * p.dt); }
}
static float speed(float hi, float di, float hj, float dj, float u, float before, float after,
                   float in, float out, float left, float right, float from_left, float to_right, constant P& p) {
  float zi = hi + di, zj = hj + dj, deep = max(zi, zj) - max(hi, hj);
  if (deep < 0.0001f) return 0;
  float mean = max(0.5f * (di + dj), 0.001f), most = 0.25f / p.dt, bed = hj - hi;
  float carried = min(max(in, 0.0f) / mean, most) * (u - before) + max(min(out, 0.0f) / mean, -most) * (after - u)
                + min(max(from_left, 0.0f) / mean, most) * (u - left) + max(min(to_right, 0.0f) / mean, -most) * (right - u);
  float v = u - p.dt * (carried + p.g * (zj - zi) / sqrt(1 + bed * bed));
  float drag = p.dt * p.g * p.rough * p.rough / pow(max(deep, 0.001f), 4.0f / 3.0f);
  v = 2 * v / (1 + sqrt(1 + 4 * drag * fabs(v)));
  v /= 1 + p.dt * 0.3f * max(0.0f, 1 - fabs(v) / 0.1f);
  return fabs(v) < 0.00001f ? 0 : clamp(v, -p.cap, p.cap);
}
kernel void momentum(device const float* h [[buffer(0)]], device const float* d [[buffer(1)]],
                     device const float2* v [[buffer(2)]], device const float2* q [[buffer(3)]],
                     device float2* next [[buffer(4)]], constant P& p [[buffer(5)]], uint i [[thread_position_in_grid]]) {
  if (i >= p.count) return;
  uint n = p.n, x = i % n, z = i / n;
  bool w = x > 0, a = z > 0, e = x < n - 1, b = z < n - 1;
  float2 o = 0;
  if (e && (d[i] > 0 || d[i + 1] > 0)) {
    uint j = i + 1;
    o.x = speed(h[i], d[i], h[j], d[j], v[i].x, w ? v[i - 1].x : 0, v[j].x,
                0.5f * ((w ? q[i - 1].x : 0) + q[i].x), 0.5f * (q[i].x + q[j].x),
                a ? v[i - n].x : 0, b ? v[i + n].x : 0, a ? 0.5f * (q[i - n].y + q[j - n].y) : 0, 0.5f * (q[i].y + q[j].y), p);
  }
  if (b && (d[i] > 0 || d[i + n] > 0)) {
    uint j = i + n;
    o.y = speed(h[i], d[i], h[j], d[j], v[i].y, a ? v[i - n].y : 0, v[j].y,
                0.5f * ((a ? q[i - n].y : 0) + q[i].y), 0.5f * (q[i].y + q[j].y),
                w ? v[i - 1].y : 0, e ? v[i + 1].y : 0, w ? 0.5f * (q[i - 1].x + q[j - 1].x) : 0, 0.5f * (q[i].x + q[j].x), p);
  }
  next[i] = o;
}
static float moved(float hi, float di, float hj, float dj, float u) {
  return u == 0 ? 0 : u * max(0.0f, (u > 0 ? hi + di : hj + dj) - max(hi, hj));
}
kernel void flow(device const float* h [[buffer(0)]], device const float* d [[buffer(1)]],
                 device const float2* next [[buffer(2)]], device float2* v [[buffer(3)]],
                 device float2* q [[buffer(4)]], constant P& p [[buffer(5)]], uint i [[thread_position_in_grid]]) {
  if (i >= p.count) return;
  float2 u = next[i];
  v[i] = u;
  q[i] = float2(u.x == 0 ? 0 : moved(h[i], d[i], h[i + 1], d[i + 1], u.x), u.y == 0 ? 0 : moved(h[i], d[i], h[i + p.n], d[i + p.n], u.y));
}
kernel void apply(device float* d [[buffer(0)]], device const float2* q [[buffer(1)]],
                  constant P& p [[buffer(2)]], uint i [[thread_position_in_grid]]) {
  if (i >= p.count) return;
  float delta = -q[i].x - q[i].y;
  if (i % p.n) delta += q[i - 1].x;
  if (i >= p.n) delta += q[i - p.n].y;
  d[i] = max(0.0f, d[i] + delta * p.dt);
}
kernel void boundary(device float* d [[buffer(0)]], device const float* h [[buffer(1)]], device const float4* cells [[buffer(2)]],
                     constant P& p [[buffer(3)]], uint t [[thread_position_in_grid]]) {
  if (t >= p.cells) return;
  float4 c = cells[t];
  uint k = uint(c.x);
  if (c.y == 1) {
    uint x = k % p.n, z = k / p.n, in = k + (x == 0) - (x == p.n - 1) + ((z == 0) - (z == p.n - 1)) * p.n;
    float off = h[k] + d[k] - (c.w > 0 ? c.z + (max(h[in] + d[in], h[k]) - c.z) * c.w : c.z), pull = sqrt(p.g * max(max(d[k], c.z - h[k]), 0.0f)) * p.dt; d[k] = max(0.0f, d[k] - off * pull / (1 + pull));
  }
  else if (c.y == 2) { if (d[k] > 0) d[k] -= d[k] * min(p.cap, c.z * pow(d[k], 2.0f / 3.0f)) * p.dt; }
  else if (c.y == 3) d[k] += c.z * p.dt;
}
)";

class Hydro : public Engine {
 public:
  std::string name() const override { return "hydro"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "hydro";
    d["version"] = kVersion;
    d["summary"] = "Shallow-water flow with momentum and bed friction: rivers from beyond the map, springs, pouring, outlets; the border is open. Swell that breaks on the shore, foam, and a wind sea on open water. Realtime ticks or baked to rest.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "terrain.inflow", "weather.state", "weather.rain", "planet.state"});
    d["writes"] = Json::list(std::vector<std::string>{"hydro.depth", "hydro.spring", "hydro.bed", "hydro.ports", "hydro.edges", "hydro.sea", "hydro.current", "hydro.foam", "hydro.swell", "hydro.rivers", "hydro.falls", "terrain.height (river beds)"});
    d["presents"] = true;
    d["gpu"] = "Metal or Vulkan compute for transport and falling water";
    Json& o = d["ops"];
    o["reset"] = op_spec("Remove all water, ports, springs, edges and falling drops.", Json());
    o["pour"] = op_spec("Drop a volume from above a point; it lands and flows.", Json::parse(R"({"x":"metres","z":"metres","amount":"cubic metres, default 4","height":"metres above the surface, default 10"})"));
    o["rain"] = op_spec("Add an even depth everywhere.", Json::parse(R"({"depth":"metres, default 0.05"})"));
    o["fill"] = op_spec("Fill every cell below a level that is connected to a point. A lake that reaches the border goes on outside at the same level.", Json::parse(R"({"x":"metres","z":"metres","level":"water surface height"})"));
    o["port"] = op_spec("Place, change or remove a source or outlet (max 64).", Json::parse(R"({"x":"metres","z":"metres","kind":"source|outlet|none","rate":"cubic metres per second, 0.1..1000"})"));
    o["edge"] = op_spec("What lies beyond a part of the map border. By default water runs on out of the map (outflow). The sea and a lake hold their level, give or take water and go on along the border wherever the ground lies lower; a river comes in; a wall stops everything.",
                        Json::parse(R"({"side":"north (z=0)|south (z=max)|west (x=0)|east (x=max)|all","kind":"outflow|sea|lake|inflow|wall","from":"metres along the side, default 0","to":"metres along the side, default the whole side","rate":"inflow, cubic metres per second, 0.1..1000","level":"surface height; a lake needs one, the sea defaults to planet.state sea_level with tide, else 0"})"));
    o["river"] = op_spec("One river: follows the land downhill to the map edge or the sea, carves its bed and fills the lakes on its way. Started on the border it comes in from outside, elsewhere it rises from a spring.",
                         Json::parse(R"({"x":"start, metres","z":"start, metres","rate":"cubic metres per second, 0.1..1000, default 5","width":"half width of the bed, 0.5..30, default by rate","depth":"bed depth, 0..10, default by rate and slope","lakes":"fill the hollows on the way, default true"})"));
    o["rivers"] = op_spec("The rivers the land itself calls for: every valley that drains enough land gets water by its share, rivers from beyond the map (terrain.inflow) come in over the border, and all leave at the edge or in the sea. Replaces earlier springs and inflows.",
                          Json::parse(R"({"rate":"cubic metres per second of the largest river, 0.1..1000, default by the land it drains","min_rate":"smallest stream drawn, default a 25th of rate","carve":"cut beds that fit the water, default true","lakes":"fill the hollows on the way, default true"})"));
    o["bed"] = op_spec("Roughness of the bed, Manning's n: about 0.03 for a clean stream, 0.1 for dense growth, 0 for none.", Json::parse(R"({"roughness":"0..0.3, default 0.035"})"));
    o["swell"] = op_spec("Swell that comes in over the sea border, steepens over the shallows, breaks and runs up the shore: a long groundswell crossed by a weaker, shorter one, so that waves come in sets. Baking to rest leaves it out.",
                         Json::parse(R"({"height":"significant height at the border, metres, 0..6; 0 for a calm sea","period":"seconds between crests, 4..25, default 8","direction":"way the waves travel, radians in map axes, default straight in over the sea border","regular":"share of the energy in the groundswell, 0.5..1, default 0.9","crossing":"angle between the two, radians, 0..1.2, default 0.785"})"));
    o["fall"] = op_spec("Water that leaves a lip as a sheet, falls, breaks up and splashes as particles in a box of air about it, and joins the flow where it comes to rest or sinks into it (at most 4). Baking to rest leaves it out.",
                        Json::parse(R"({"x":"middle of the lip, metres","z":"metres","height":"lip over the ground there, metres, 0..100, default 6","y":"height of the lip instead, metres","direction":"way the water leaves, radians in map axes, default 0","speed":"m/s over the lip, 0..30, default 2","rate":"cubic metres per second, 0.01..100, default 2; 0 removes the fall nearest the point","width":"metres across, 0.1..30, default 2","viscosity":"m2/s, 0..1, default 1e-6 (water); about 0.4 for lava","cell":"metres, 0.05..1, default 0.15","particles":"at most, 1000..4194304, default 262144"})"));
    o["drain"] = op_spec("Empty the connected body of water at a point.", Json::parse(R"({"x":"metres","z":"metres"})"));
    o["simulate"] = op_spec("Advance time; bake until the water is at rest or for a fixed time.", Json::parse(R"({"seconds":"default 10","until":"time|settled; default time","max_seconds":"cap for settled, default 600"})"));
    o["features"] = op_spec("Waterfalls and surface currents for effects.", Json::parse(R"({"min_rate":"default 0.035"})"));
    o["stats"] = op_spec("Volume, wet area, deepest point, ports, activity, and the water coming in and going out per second.", Json());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    prepare(ctx);
    const int n = ctx.n;
    auto& d = ctx.channel("hydro.depth").data;
    if (op == "reset") {
      std::fill(d.begin(), d.end(), 0.f);
      ctx.records["hydro.ports"] = Json::array();
      ctx.records["hydro.edges"] = Json::array();
      ctx.records["hydro.rivers"] = Json::array();
      ctx.records.erase("hydro.swell");
      ctx.records.erase("hydro.falls");
      sprays_.clear(), falls_seen_.clear();
      ctx.channels.erase("hydro.spring"), ctx.channels.erase("hydro.foam");
      sea_time_ = 0;
      drops_.clear();
      momentum(ctx, true);
      awake_ = false;
      return stats(ctx);
    }
    if (op == "pour") {
      double x = clamp(a.num("x", n / 2.0), 0, n - 1), z = clamp(a.num("z", n / 2.0), 0, n - 1);
      double amount = a.num("amount", 4);
      if (amount <= 0 || amount > 1e5) throw Error("amount must be in (0, 100000]");
      if (drops_.size() >= 4096) throw Error("too many falling drops; simulate first");
      drops_.push_back({x, z, ctx.height(x, z) + ctx.depth(x, z) + a.num("height", 10), 0, amount});
      awake_ = true;
      return stats(ctx);
    }
    if (op == "rain") {
      double depth = a.num("depth", .05);
      if (depth < 0 || depth > 100) throw Error("depth must be in [0, 100]");
      for (auto& v : d) v += float(depth);
      awake_ = true;
      return stats(ctx);
    }
    if (op == "fill") return fill(ctx, a);
    if (op == "port") {
      int k = ctx.index(a.num("x", n / 2.0), a.num("z", n / 2.0));
      std::string kind = a.text("kind", "source");
      double rate = a.num("rate", 10);
      if (kind != "source" && kind != "outlet" && kind != "none") throw Error("kind must be source, outlet or none");
      if (kind != "none" && (rate < .1 || rate > 1000)) throw Error("rate must be between 0.1 and 1000");
      Json next = Json::array();
      for (const auto& p : ctx.record("hydro.ports").items())
        if (p.integer("k", -1) != k) next.push(p);
      if (kind != "none") {
        Json p = Json::object();
        p["k"] = k, p["x"] = k % n, p["z"] = k / n, p["kind"] = kind, p["rate"] = rate;
        next.push(p);
      }
      if (next.size() > 64) throw Error("at most 64 ports");
      ctx.records["hydro.ports"] = next;
      awake_ = true;
      return stats(ctx);
    }
    if (op == "edge") return edge(ctx, a);
    if (op == "river") return river(ctx, a);
    if (op == "rivers") return rivers(ctx, a);
    if (op == "bed") {
      double v = a.num("roughness", .035);
      if (!(v >= 0 && v <= .3)) throw Error("roughness must be 0..0.3");
      ctx.records["hydro.bed"] = Json::object();
      ctx.records["hydro.bed"]["roughness"] = v;
      awake_ = true;
      return stats(ctx);
    }
    if (op == "swell") return swell(ctx, a);
    if (op == "fall") return fall(ctx, a);
    if (op == "drain") {
      std::vector<int> stack = {ctx.index(a.num("x", n / 2.0), a.num("z", n / 2.0))};
      while (!stack.empty()) {
        int i = stack.back();
        stack.pop_back();
        if (!d[i]) continue;
        d[i] = 0;
        int x = i % n;
        if (x > 0 && d[i - 1] > 1e-4f) stack.push_back(i - 1);
        if (x < n - 1 && d[i + 1] > 1e-4f) stack.push_back(i + 1);
        if (i >= n && d[i - n] > 1e-4f) stack.push_back(i - n);
        if (i < n * n - n && d[i + n] > 1e-4f) stack.push_back(i + n);
      }
      momentum(ctx, true);
      awake_ = true;
      return stats(ctx);
    }
    if (op == "simulate") {
      double seconds = a.num("seconds", 10), cap = a.num("max_seconds", 600);
      bool settle = a.text("until", "time") == "settled";
      if (seconds < 0 || cap < 0 || seconds > 1e5 || cap > 1e5) throw Error("seconds out of range");
      awake_ = true;
      Json r = run(ctx, settle ? cap : seconds, settle);
      if (!settle && (ctx.record("hydro.falls").size() || !sprays_.empty())) {
        falling(ctx, seconds);
        Json now = stats(ctx);
        if (now.has("falls")) r["falls"] = now.get("falls");
        r["volume"] = now.get("volume");
      }
      ctx.touch("hydro.depth");
      return r;
    }
    if (op == "features") return features(ctx, a.num("min_rate", .035));
    if (op == "stats") return stats(ctx);
    throw Error("hydro has no op '" + op + "'");
  }

  bool tick(Context& ctx, double dt) override {
    if (!ctx.find("terrain.height")) return false;
    // Rain and melting snow from the weather engine feed and wake the water.
    auto w = ctx.records.find("weather.state");
    const bool sky = w != ctx.records.end() && w->second.is_object();
    const Channel* falls = sky ? ctx.find("weather.rain") : nullptr;
    double rain = sky ? w->second.num("rain_rate", 0) : 0;
    if (rain > 0 || (falls && std::any_of(falls->data.begin(), falls->data.end(), [](float v) { return v > 0; }))) {
      prepare(ctx);
      const double scale = w->second.num("time_scale", 60), step = std::min(dt, .25);
      auto& d = ctx.channel("hydro.depth").data;
      for (size_t k = 0; k < d.size(); ++k) {
        const double add = (falls ? falls->data[k] / 3.6e6 * scale : rain) * step;
        // Thin films soak in: most of the rain, and at least 8 mm per game
        // hour, so only runoff that collects into streams and ponds stays.
        d[k] += float(add);
        if (d[k] < .03f) d[k] = float(std::max(0.0, d[k] - std::max(add * .8, .008 / 3600 * scale * step)));
      }
      awake_ = true;
    }
    if (!awake_)
      for (const auto& e : ctx.record("hydro.edges").items()) awake_ |= e.text("kind", "") != "wall";  // what lies beyond keeps moving
    awake_ |= ctx.record("hydro.falls").size() > 0;
    if (!awake_) return false;
    prepare(ctx);
    clock_ += std::min(dt, .25);
    int steps = int(clock_ / kStep);
    clock_ -= steps * kStep;
    if (steps) run(ctx, steps * kStep, false), falling(ctx, steps * kStep);
    return awake_;
  }

  void present(Context& ctx, Scene& scene) override {
    const Channel* dc = ctx.find("hydro.depth");
    if (!dc) return;
    for (size_t i = 0; i < sprays_.size(); ++i) sprays_[i]->draw(scene, "water.fall" + std::to_string(i));
    const int n = ctx.n;
    const auto& d = dc->data;
    const Channel* hc = ctx.find("terrain.height");
    std::vector<float> zero;
    if (!hc) zero.assign(d.size(), 0.f);
    const auto& h = hc ? hc->data : zero;
    // The wind sea rides on open water and dies out in the shallows. Only the
    // drawn surface has it; the flow does not.
    const hydro::WindSea* wind[2] = {nullptr, nullptr};  // on inland water, on the sea
    const Channel *sea = ctx.find("hydro.sea"), *foam = ctx.find("hydro.foam");
    auto ws = ctx.records.find("weather.state");
    if (ws != ctx.records.end() && ws->second.is_object()) {
      const double speed = ws->second.num("wind_speed", 0), toward = ws->second.num("wind_dir", 0);
      const double t = ws->second.num("time", 0) / std::max(1e-6, ws->second.num("time_scale", 60));
      double cells[2] = {0, 0}, deep[2] = {0, 0};
      for (size_t i = 0; i < d.size(); ++i)
        if (d[i] > .3f) ++cells[sea && sea->data[i] > 0], deep[sea && sea->data[i] > 0] += d[i];
      if (speed > 1)
        for (int k = 0; k < 2; ++k) {
          if (!cells[k]) continue;
          // Over a lake the wind has only its width to raise waves.
          const double fetch = k ? hydro::typical_fetch(speed) : std::min(std::sqrt(cells[k]), hydro::typical_fetch(speed));
          wind[k] = &wind_sea(k, speed, toward, fetch, std::max(2.0, deep[k] / cells[k]), ctx.seed);
          winds_[k].sea->advance(t);
        }
    }
    auto wave = [&](int i) {
      hydro::WindSea::At w;
      const hydro::WindSea* from = wind[sea && sea->data[i] > 0];
      if (!from || d[i] < .3f) return w;
      w = from->at(i % n, i / n);
      // No higher than the depth lets waves stand.
      const float keep = float(std::min(1.0, .5 * (d[i] - .3) / std::max(from->height(), .05)));
      w.y *= keep, w.x *= keep, w.z *= keep, w.white *= keep;
      return w;
    };
    Mesh m;
    m.name = "water";
    m.double_sided = true;
    std::vector<int> remap(d.size(), -1);
    auto vertex = [&](int i) {
      if (remap[i] >= 0) return uint32_t(remap[i]);
      // Extend the flat surface to the first dry vertices instead of tracing
      // a staircase on the grid; the ground hides what lies below it.
      double level = h[i] + d[i];
      if (d[i] < .001f) {
        int x = i % n;
        const int off[6][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {1, -1}, {-1, 1}};
        for (auto& o : off) {
          int jx = x + o[0], jz = i / n + o[1];
          if (jx < 0 || jz < 0 || jx >= n || jz >= n) continue;
          int j = jz * n + jx;
          if (d[j] > .001f) { level = std::min<double>(level, h[j] + d[j]); break; }
        }
      }
      double t = 1 - std::exp(-std::max(0.0, level - h[i]) * .54);
      double c[3] = {.31 + (.055 - .31) * t, .84 + (.445 - .84) * t, .75 + (.655 - .75) * t};
      const auto w = wave(i);
      double white = w.white;
      if (foam && foam->comps == 2) {
        const float* f = foam->cell(i);
        for (double& v : c) v += (.80 - v) * .6 * clamp(f[1], 0, 1);  // air in the water makes it milky
        white = std::max(white, clamp(f[0], 0, 1));
      }
      for (double& v : c) v += (.97 - v) * white;
      m.film.push_back(float(kOpenWater - .45 * white));
      remap[i] = int(m.positions.size() / 3);
      const double last = n - 1;
      m.positions.insert(m.positions.end(), {float(clamp(i % n + w.x, 0, last)), float(level + .009 + w.y), float(clamp(i / n + w.z, 0, last))});
      for (double v : c) m.colors.push_back(float(std::pow(v, 2.2)));
      return uint32_t(remap[i]);
    };
    auto wet = [&](int k) { return d[k] > .015f; };
    for (int z = 0; z + 1 < n; ++z)
      for (int x = 0; x + 1 < n; ++x) {
        int a = z * n + x, b = a + 1, c = a + n, e = c + 1;
        if (wet(a) || wet(b) || wet(c)) m.indices.insert(m.indices.end(), {vertex(a), vertex(c), vertex(b)});
        if (wet(b) || wet(c) || wet(e)) m.indices.insert(m.indices.end(), {vertex(b), vertex(c), vertex(e)});
      }
    if (m.indices.empty()) return;
    m.compute_normals();
    scene.add(std::move(m));
  }

  Json save(const Context&) const override {
    Json s = Json::object();
    s["awake"] = awake_;
    Json drops = Json::array();
    for (const auto& p : drops_) drops.push(Json::list(std::vector<double>{p.x, p.z, p.y, p.speed, p.amount}));
    s["drops"] = drops;
    std::vector<float> pairs;
    for (const auto* list : {&speed_, &flow_})
      for (const Pair& v : *list) pairs.push_back(v.x), pairs.push_back(v.z);
    s["motion"] = Json::list(pairs);
    s["sea_time"] = sea_time_;
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    awake_ = s.flag("awake", false);
    sea_time_ = s.num("sea_time", 0);
    drops_.clear();
    for (const auto& p : s.get("drops").items()) drops_.push_back({p[0].number(), p[1].number(), p[2].number(), p[3].number(), p[4].number()});
    momentum(ctx, true);
    const auto& e = s.get("motion").items();
    if (e.size() != speed_.size() * 4) return;
    size_t i = 0;
    for (auto* list : {&speed_, &flow_})
      for (Pair& v : *list) v.x = float(e[i].number()), v.z = float(e[i + 1].number()), i += 2;
  }

 private:
  std::vector<Pair> speed_, flow_, next_;  // velocity, discharge per metre of edge, velocity being worked out
  std::vector<Drop> drops_;
  bool awake_ = false;
  int rest_ = 0;
  double clock_ = 0;
  double g_ = 9.81, pass_ = kStep;  // seconds of the last pass
  float rough_ = .035f;  // Manning's n of the bed
  std::shared_ptr<gpu::Program> program_;
  std::vector<std::unique_ptr<hydro::Spray>> sprays_;
  std::string falls_seen_;  // the record the sprays were made from
  double sea_time_ = 0;  // seconds the swell has been running
  struct Wind {
    double speed = -1, toward = 0, fetch = 0, depth = 0;
    std::unique_ptr<hydro::WindSea> sea;
  } winds_[2];

  // Kept as long as the wind stays about the same.
  const hydro::WindSea& wind_sea(int k, double speed, double toward, double fetch, double depth, uint32_t seed) {
    Wind& w = winds_[k];
    speed = std::round(speed * 4) / 4, toward = std::round(toward * 16) / 16;
    if (!w.sea || w.speed != speed || w.toward != toward || std::fabs(w.fetch / fetch - 1) > .1 || std::fabs(w.depth / depth - 1) > .1)
      w = {speed, toward, fetch, depth, std::make_unique<hydro::WindSea>(speed, toward, fetch, depth, seed + uint32_t(k))};
    return *w.sea;
  }

  void prepare(Context& ctx) {
    ctx.ensure_size();
    if (!ctx.find("hydro.depth")) ctx.channel("hydro.depth");
    ctx.record("hydro.ports");
    ctx.record("hydro.edges");
    auto bed = ctx.records.find("hydro.bed"), pl = ctx.records.find("planet.state");
    rough_ = bed != ctx.records.end() ? float(bed->second.num("roughness", .035)) : .035f;
    g_ = pl != ctx.records.end() && pl->second.is_object() ? pl->second.num("gravity", 9.81) : 9.81;
    momentum(ctx, false);
  }
  void momentum(Context& ctx, bool clear) {
    size_t cells = size_t(ctx.n) * ctx.n;
    if (clear || speed_.size() != cells) speed_.assign(cells, {}), flow_ = next_ = speed_;
  }
  struct Port {
    int k;
    int kind;  // +1 source, -1 outlet
    double rate;
  };
  // What happens in a cell on the border.
  enum Beyond { kWall = 0, kLevel = 1, kRunsOn = 2, kComesIn = 3 };
  struct Border {
    int k, kind;
    // Surface height; speed at a depth of one metre on the land's own slope;
    // or cubic metres per second for this cell.
    double value;
    bool sea = false;
    double along = 0;  // 0..1, how much the level follows the cell inside instead
  };
  static int inside(int k, int n) {
    const int x = k % n, z = k / n;
    return k + (x == 0) - (x == n - 1) + ((z == 0) - (z == n - 1)) * n;
  }
  static int rim_cell(const std::string& side, int t, int n) { return side == "north" ? t : side == "south" ? (n - 1) * n + t : side == "west" ? t * n : t * n + n - 1; }
  static std::pair<std::string, int> rim_place(int k, int n) {
    int x = k % n, z = k / n;
    if (x == 0 || x == n - 1) return {x ? "east" : "west", z};
    return {z ? "south" : "north", x};
  }
  std::vector<Border> border(Context& ctx) {
    const int n = ctx.n;
    const auto& h = ctx.channel("terrain.height").data;
    double sea = 0;
    auto pl = ctx.records.find("planet.state");
    if (pl != ctx.records.end() && pl->second.is_object()) sea = pl->second.num("sea_level", 0);
    std::map<int, Border> rim;
    // Water that reaches the border runs on as a river would on the slope
    // that leads there.
    const int reach = std::min(6, n - 1);
    for (const char* side : {"north", "south", "west", "east"})
      for (int t = 0; t < n; ++t) {
        int k = rim_cell(side, t, n), in = std::string(side) == "north" ? n : std::string(side) == "south" ? -n : std::string(side) == "west" ? 1 : -1;
        double slope = clamp((h[k + in * reach] - h[k]) / reach, .002, .5), v = std::sqrt(slope) / std::max(.01, double(rough_));
        auto [it, added] = rim.emplace(k, Border{k, kRunsOn, v});
        if (!added) it->second.value = std::max(it->second.value, v);
      }
    for (const auto& e : ctx.record("hydro.edges").items()) {
      std::string side = e.text("side", "north"), kind = e.text("kind", "sea");
      int from = std::max(0, int(std::lround(e.num("from", 0)))), to = std::min(n - 1, int(std::lround(e.num("to", n - 1))));
      if (to < from || kind == "outflow") continue;
      auto set = [&](int t, int what, double value) {
        int k = rim_cell(side, t, n);
        rim[k] = {k, what, value, kind == "sea"};
      };
      if (kind != "inflow") {
        for (int t = from; t <= to; ++t) set(t, kind == "wall" ? kWall : kLevel, e.num("level", sea));
        continue;
      }
      // A river comes in where the land is low, more where it is deeper, and
      // does not turn back out beside its mouth.
      double low = 1e30, total = 0;
      auto height = [&](int t) { return double(h[rim_cell(side, t, n)]); };
      for (int t = from; t <= to; ++t) low = std::min(low, height(t));
      auto share = [&](int t) { return std::pow(std::max(0.0, low + 1 - height(t)), 5.0 / 3); };
      for (int t = from; t <= to; ++t) total += share(t);
      for (int t = from; t <= to; ++t) set(t, share(t) > 0 ? kComesIn : kWall, e.num("rate", 1) * share(t) / total);
      for (int way : {-1, 1})
        for (int t = way < 0 ? from - 1 : to + 1; t >= 0 && t < n && height(t) > low - .05 && height(t) < low + 3 && std::abs(t - (way < 0 ? from : to)) <= 40; t += way)
          if (rim[rim_cell(side, t, n)].kind == kRunsOn) set(t, kWall, 0);
    }
    // Open water goes on along the border as far as the ground lies below it.
    std::vector<int> round;
    for (int t = 0; t < n - 1; ++t) round.push_back(t);
    for (int t = 0; t < n - 1; ++t) round.push_back(t * n + n - 1);
    for (int t = n - 1; t > 0; --t) round.push_back((n - 1) * n + t);
    for (int t = n - 1; t > 0; --t) round.push_back(t * n);
    const int ring = int(round.size());
    for (int way : {1, ring - 1})
      for (int i = 0, at = 0; i < 2 * ring; ++i, at = (at + way) % ring) {
        const Border& b = rim[round[at]];
        Border& next = rim[round[(at + way) % ring]];
        if (b.kind == kLevel && next.kind == kRunsOn && h[next.k] < b.value) next = {next.k, kLevel, b.value, b.sea};
      }
    std::vector<Border> out;
    for (const auto& [k, b] : rim)
      if (b.kind != kWall) out.push_back(b);
    return out;
  }
  // The sea border moves with the swell. Where the swell runs along a border
  // the level follows the water inside, so that the waves pass undisturbed.
  struct Surge {
    hydro::Swell swell;
    double period = 8;
    struct Cell {
      size_t at;
      double still, nx, nz, share;
    };
    std::vector<Cell> cells;
    void move(std::vector<Border>& bs, int n, double t) const {
      const double grown = eased(t / (2 * period));
      for (const auto& c : cells) bs[c.at].value = c.still + (c.share > 0 ? grown * c.share * swell.drive(bs[c.at].k % n, bs[c.at].k / n, c.nx, c.nz, t) : 0);
    }
  };
  Surge surge(Context& ctx, std::vector<Border>& bs) {
    Surge out;
    auto it = ctx.records.find("hydro.swell");
    if (it == ctx.records.end() || !it->second.is_object() || it->second.num("height", 0) <= 0) return out;
    const Json& r = it->second;
    const int n = ctx.n;
    const auto& h = ctx.channel("terrain.height").data;
    double deep = 0, ix = 0, iz = 0, still = 1e30;
    int wet = 0;
    for (const auto& b : bs)
      if (b.sea) still = std::min(still, b.value);
    // A lake border at the level of the sea is the same water.
    auto sea = [&](const Border& b) { return b.kind == kLevel && std::fabs(b.value - still) < .02; };
    for (const auto& b : bs) {
      if (!sea(b) || b.value - h[b.k] < .6) continue;
      deep += b.value - h[b.k], ++wet;
      const int in = inside(b.k, n);
      ix += in % n - b.k % n, iz += in / n - b.k / n;
    }
    if (!wet) return out;
    hydro::Swell::Setting s;
    s.height = r.num("height", 0), s.period = out.period = r.num("period", 8);
    s.toward = r.num("direction", std::hypot(ix, iz) > 1e-6 ? std::atan2(iz, ix) : 0);
    s.regular = r.num("regular", .9), s.crossing = r.num("crossing", M_PI / 4);
    out.swell = hydro::Swell(s, deep / wet, g_);
    for (size_t i = 0; i < bs.size(); ++i) {
      if (!sea(bs[i])) continue;
      const int in = inside(bs[i].k, n);
      double nx = in % n - bs[i].k % n, nz = in / n - bs[i].k / n;
      const double l = std::hypot(nx, nz);
      nx /= l, nz /= l;
      const double depth = bs[i].value - h[bs[i].k];
      // A wave cannot stand higher than the water under it lets it.
      const double share = hydro::ramp(.1, .6, depth) * std::min(1.0, .6 * std::max(depth, 0.0) / s.height);
      bs[i].along = out.swell.along(nx, nz);
      out.cells.push_back({i, bs[i].value, nx, nz, share});
    }
    return out;
  }
  Json swell(Context& ctx, const Json& a) {
    const double height = a.num("height", 1), period = a.num("period", 8), regular = a.num("regular", .9), crossing = a.num("crossing", M_PI / 4);
    if (!(height >= 0 && height <= 6)) throw Error("height must be 0..6");
    if (!(period >= 4 && period <= 25)) throw Error("period must be 4..25");
    if (!(regular >= .5 && regular <= 1)) throw Error("regular must be 0.5..1");
    if (!(crossing >= 0 && crossing <= 1.2)) throw Error("crossing must be 0..1.2");
    if (a.has("direction") && !(a.get("direction").is_number() && std::fabs(a.num("direction", 0)) <= 2 * M_PI)) throw Error("direction must be an angle in radians");
    if (height > 0) {
      Json r = Json::object();
      r["height"] = height, r["period"] = period, r["regular"] = regular, r["crossing"] = crossing;
      if (a.has("direction")) r["direction"] = a.num("direction", 0);
      if (!ctx.records.count("hydro.swell")) sea_time_ = 0;
      ctx.records["hydro.swell"] = r;
    } else ctx.records.erase("hydro.swell");
    awake_ = true;
    return stats(ctx);
  }

  // Same rules as the boundary GPU kernel.
  double leaving(const Border& b, double depth, double cap) const { return b.kind == kRunsOn && depth > 0 ? depth * std::min(cap, b.value * std::pow(depth, 2.0 / 3)) : 0; }
  double apply_border(const std::vector<float>& h, std::vector<float>& d, const std::vector<Border>& bs, double dt) {
    double peak = 0;
    for (const auto& b : bs) {
      float before = d[b.k];
      if (b.kind == kLevel) {
        // Water passes at the speed of a wave, so waves leave instead of
        // being thrown back.
        double held = b.value;
        if (b.along > 0) {
          const int in = inside(b.k, int(std::lround(std::sqrt(double(h.size())))));
          held += (std::max<double>(double(h[in]) + d[in], h[b.k]) - held) * b.along;
        }
        double off = h[b.k] + before - held, pull = std::sqrt(g_ * std::max<double>({before, b.value - h[b.k], 0})) * dt;
        d[b.k] = float(std::max(0.0, before - off * pull / (1 + pull)));
      } else if (b.kind == kRunsOn) {
        if (before > 0) d[b.k] -= float(leaving(b, before, .24 / dt) * dt);
      } else d[b.k] += float(b.value * dt);
      peak = std::max(peak, std::fabs(double(d[b.k]) - before));
    }
    return peak;
  }
  // Records what lies beyond a part of one side, in place of what was there.
  static void set_edge(Context& ctx, const std::string& side, const std::string& kind, double from, double to, const char* key = nullptr, double value = 0) {
    Json next = Json::array();
    for (const auto& e : ctx.record("hydro.edges").items())
      if (e.text("side", "") != side || e.num("from", 0) > to || e.num("to", ctx.n - 1) < from) next.push(e);
    if (kind != "outflow") {
      Json e = Json::object();
      e["side"] = side, e["kind"] = kind, e["from"] = from, e["to"] = to;
      if (key) e[key] = value;
      next.push(e);
    }
    if (next.size() > 256) throw Error("at most 256 parts of the border can differ from an open one");
    ctx.records["hydro.edges"] = next;
  }
  Json edge(Context& ctx, const Json& a) {
    const int n = ctx.n;
    std::string side = a.text("side", "north"), kind = a.text("kind", "sea");
    std::vector<std::string> sides = {"north", "south", "west", "east"};
    if (side != "all" && std::find(sides.begin(), sides.end(), side) == sides.end()) throw Error("side must be north, south, west, east or all");
    if (kind != "sea" && kind != "lake" && kind != "outflow" && kind != "inflow" && kind != "wall") throw Error("kind must be outflow, sea, lake, inflow or wall");
    double from = a.num("from", 0), to = a.num("to", n - 1), rate = a.num("rate", 10);
    if (from < 0 || to > n - 1 || to < from) throw Error("from and to must lie along the side, 0.." + std::to_string(n - 1));
    if (kind == "inflow" && (rate < .1 || rate > 1000)) throw Error("rate must be between 0.1 and 1000");
    if (a.has("level") && !a.get("level").is_number()) throw Error("level must be a number");
    if (kind == "lake" && !a.has("level")) throw Error("a lake needs its level");
    if (side != "all") sides = {side};
    bool level = (kind == "sea" || kind == "lake") && a.has("level");
    for (const auto& sd : sides)
      set_edge(ctx, sd, kind, from, to, kind == "inflow" ? "rate" : level ? "level" : nullptr, level ? a.num("level", 0) : rate / double(sides.size()));
    currents(ctx);
    awake_ = true;
    Json r = stats(ctx);
    r["edges"] = ctx.record("hydro.edges");
    return r;
  }

  // Priority flood from the map border: fill[] is the lowest level water must
  // reach at each cell to drain off the map; to[] is where that water goes.
  // `order` lists cells downstream first. The border is closed where water
  // comes in (`inflow`) and near `start`.
  static void flood(const std::vector<float>& h, int n, std::vector<float>& fill, std::vector<int>& to, const std::vector<float>* inflow, std::vector<int>* order = nullptr, int start = -1) {
    const int count = n * n;
    fill = h, to.assign(count, -1);
    if (order) order->clear(), order->reserve(size_t(count));
    std::vector<uint8_t> seen(count, 0);
    using Item = std::pair<float, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
    for (int k = 0; k < count; ++k) {
      int x = k % n, z = k / n;
      if (x && z && x != n - 1 && z != n - 1) continue;
      if (inflow && (*inflow)[k] > 0) continue;
      if (start >= 0 && std::hypot(x - start % n, z - start / n) < n / 3.0) continue;
      seen[k] = 1, open.push({h[k], k});
    }
    while (!open.empty()) {
      auto [f, k] = open.top();
      open.pop();
      if (order) order->push_back(k);
      int x = k % n, z = k / n;
      for (int dz = -1; dz <= 1; ++dz)
        for (int dx = -1; dx <= 1; ++dx) {
          int jx = x + dx, jz = z + dz;
          if ((!dx && !dz) || jx < 0 || jz < 0 || jx >= n || jz >= n) continue;
          int j = jz * n + jx;
          if (seen[j]) continue;
          seen[j] = 1, fill[j] = std::max(h[j], f + 1e-4f), to[j] = k;
          open.push({fill[j], j});
        }
    }
  }

  // Size of the bed a river makes for itself: width grows with the square root
  // of its discharge, depth is what that water needs on the slope.
  static double half_width(double rate) { return clamp(2 * std::sqrt(rate), .5, 30); }
  double bed_depth(double rate, double half, double slope) const {
    return clamp(1.27 * std::pow(std::max(.02, double(rough_)) * rate / (2 * half * std::sqrt(clamp(slope, .002, .5))), .6), .15, 10);
  }
  // Lowers the ground to a rounded bed around one point of a river.
  static void carve(std::vector<float>& h, int n, int k, double floor, double half, double depth) {
    const double reach = half + 1;
    const int x = k % n, z = k / n, r = int(std::ceil(reach));
    for (int dz = -r; dz <= r; ++dz)
      for (int dx = -r; dx <= r; ++dx) {
        int jx = x + dx, jz = z + dz;
        double dist = std::hypot(dx, dz);
        if (jx < 0 || jz < 0 || jx >= n || jz >= n || dist > reach) continue;
        float& y = h[size_t(jz) * n + jx];
        y = float(std::min<double>(y, floor + depth * std::pow(dist / reach, 2)));
      }
  }
  // Fills the hollows that a river passes through to the level they spill at.
  static int fill_lakes(const std::vector<float>& h, std::vector<float>& d, int n, const std::vector<float>* inflow, const std::vector<int>& river) {
    const int count = n * n;
    std::vector<float> fill;
    std::vector<int> to;
    flood(h, n, fill, to, inflow);
    int lakes = 0;
    std::vector<uint8_t> done(count, 0);
    for (int k : river) {
      if (done[k] || fill[k] - h[k] < .15f) continue;
      ++lakes;
      std::vector<int> stack = {k};
      done[k] = 1;
      while (!stack.empty()) {
        int i = stack.back();
        stack.pop_back();
        d[i] = std::max(d[i], fill[i] - h[i]);
        int x = i % n;
        for (int j : {x > 0 ? i - 1 : -1, x < n - 1 ? i + 1 : -1, i >= n ? i - n : -1, i < count - n ? i + n : -1})
          if (j >= 0 && !done[j] && fill[j] - h[j] > .02f) done[j] = 1, stack.push_back(j);
      }
    }
    return lakes;
  }
  bool at_sea(Context& ctx, int k) {
    const Channel *sea = ctx.find("hydro.sea"), *d = ctx.find("hydro.depth");
    return sea && d && sea->data[k] > 0 && d->data[k] > .3f;
  }
  Json river_info(const std::vector<int>& path, int n, double rate, double half, const std::string& enters, const std::string& exit, int lakes) {
    Json info = Json::object(), line = Json::array();
    auto point = [&](int k) { return Json::list(std::vector<int>{k % n, k / n}); };
    for (size_t i = 0; i + 1 < path.size(); i += 2) line.push(point(path[i]));
    line.push(point(path.back()));
    info["source"] = point(path[0]), info["enters"] = enters, info["exit"] = exit;
    info["rate"] = rate, info["width"] = half, info["length"] = path.size(), info["lakes"] = lakes, info["path"] = line;
    return info;
  }

  Json river(Context& ctx, const Json& a) {
    const int n = ctx.n, count = n * n;
    if (!ctx.find("terrain.height")) throw Error("a river needs terrain.height");
    double sx = a.num("x", n / 2.0), sz = a.num("z", n / 2.0);
    if (sx < 0 || sz < 0 || sx > n - 1 || sz > n - 1) throw Error("the source is outside the map");
    double rate = a.num("rate", 5);
    if (rate < .1 || rate > 1000) throw Error("rate must be between 0.1 and 1000");
    double half = a.num("width", half_width(rate));
    if (half < .5 || half > 30) throw Error("width must be 0.5..30");
    if (a.has("depth") && !(a.num("depth", 0) >= 0 && a.num("depth", 0) <= 10)) throw Error("depth must be 0..10");
    auto& h = ctx.channel("terrain.height").data;
    auto& d = ctx.channel("hydro.depth").data;
    const int start = ctx.index(sx, sz);
    const bool outside = start % n == 0 || start / n == 0 || start % n == n - 1 || start / n == n - 1;
    std::vector<float> fill;
    std::vector<int> to;
    const Channel* beyond = ctx.find("terrain.inflow");
    const std::vector<float>* inflow = beyond ? &beyond->data : nullptr;
    flood(h, n, fill, to, inflow, nullptr, outside ? start : -1);
    // Downstream from the source until the edge or the sea.
    std::vector<int> path;
    std::string exit = "edge";
    for (int k = start; k >= 0 && int(path.size()) < count; k = to[k]) {
      path.push_back(k);
      if (at_sea(ctx, k)) {
        exit = "sea";
        break;
      }
    }
    if (path.size() < 2) throw Error("the river starts where it ends");
    // Carve a bed that never climbs.
    double depth = a.has("depth") ? a.num("depth", 0) : bed_depth(rate, half, (fill[path[0]] - fill[path.back()]) / double(path.size())), bed = 1e30;
    for (int k : path) bed = std::min<double>(bed, fill[k]), carve(h, n, k, bed - depth, half, depth);
    int lakes = a.flag("lakes", true) ? fill_lakes(h, d, n, inflow, path) : 0;
    std::string enters = "spring";
    if (outside) {
      auto [side, t] = rim_place(start, n);
      enters = side;
      set_edge(ctx, side, "inflow", std::max(0.0, std::floor(t - half)), std::min<double>(n - 1, std::ceil(t + half)), "rate", rate);
    } else {
      Json ports = Json::array(), port = Json::object();
      for (const auto& p : ctx.record("hydro.ports").items())
        if (p.integer("k", -1) != start) ports.push(p);
      port["k"] = start, port["x"] = start % n, port["z"] = start / n, port["kind"] = "source", port["rate"] = rate;
      ports.push(port);
      if (ports.size() > 64) throw Error("at most 64 ports");
      ctx.records["hydro.ports"] = ports;
    }
    if (exit == "edge") exit = rim_place(path.back(), n).first;
    Json info = river_info(path, n, rate, half, enters, exit, lakes);
    ctx.record("hydro.rivers").push(info);
    ctx.touch("terrain.height"), ctx.touch("hydro.depth");
    awake_ = true;
    Json r = stats(ctx);
    r["river"] = info;
    return r;
  }

  Json rivers(Context& ctx, const Json& a) {
    const int n = ctx.n, count = n * n;
    if (!ctx.find("terrain.height")) throw Error("rivers need terrain.height");
    auto& h = ctx.channel("terrain.height").data;
    auto& d = ctx.channel("hydro.depth").data;
    const Channel* beyond = ctx.find("terrain.inflow");
    std::vector<float> fill;
    std::vector<int> to, order;
    const std::vector<float>* inflow = beyond ? &beyond->data : nullptr;
    flood(h, n, fill, to, inflow, &order);
    std::vector<double> area(count, 1);
    if (beyond)
      for (int k = 0; k < count; ++k) area[k] += beyond->data[k];
    double largest = 1;
    for (size_t i = order.size(); i-- > 0;) {
      int k = order[i];
      largest = std::max(largest, area[k]);
      if (to[k] >= 0) area[to[k]] += area[k];
    }
    double rate = a.num("rate", clamp(std::sqrt(largest) / 60, .5, 200)), least = a.num("min_rate", rate / 25);
    if (!(rate >= .1 && rate <= 1000)) throw Error("rate must be between 0.1 and 1000");
    if (!(least > 0 && least <= rate)) throw Error("min_rate must be above 0 and at most rate");
    const double yield = rate / largest;
    auto wet = [&](int k) { return area[k] * yield >= least && !at_sea(ctx, k); };
    auto crosses = [&](int k) {
      int i = 0;
      for (; k >= 0 && i < 12; k = to[k]) ++i;
      return i == 12;
    };
    std::vector<int> river;  // upstream first
    for (size_t i = order.size(); i-- > 0;)
      if (wet(order[i])) river.push_back(order[i]);
    // What was here before.
    Json keep = Json::array();
    for (const auto& e : ctx.record("hydro.edges").items())
      if (e.text("kind", "") != "inflow") keep.push(e);
    ctx.records["hydro.edges"] = keep;
    ctx.records["hydro.rivers"] = Json::array();
    auto& spring = ctx.channel("hydro.spring").data;
    std::fill(spring.begin(), spring.end(), 0.f);
    // Every cell adds the water its own land yields; rivers from outside
    // bring theirs over the border.
    std::vector<double> bring(count, 0), bed(count, 1e30);
    std::vector<uint8_t> head(count, 0);  // a river comes in here
    struct Mouth {
      std::string side;
      double from, to, rate;
    };
    std::vector<Mouth> mouths;
    const bool cut = a.flag("carve", true);
    auto slope_at = [&](int k) {
      int j = k, i = 0;
      for (; i < 12 && to[j] >= 0; ++i) j = to[j];
      return i ? (fill[k] - fill[j]) / i : .01;
    };
    for (int k : river) {
      const double q = area[k] * yield, half = half_width(q), depth = bed_depth(q, half, slope_at(k));
      double own = q - bring[k];
      bed[k] = std::min<double>(bed[k], fill[k] - depth);
      double in = beyond ? beyond->data[k] * yield : 0;
      if (in >= .5 * least && !crosses(k)) own -= in;  // clips the border: that water stays outside
      else if (in >= .5 * least) {
        auto [side, t] = rim_place(k, n);
        const double reach = std::ceil(half_width(in));
        mouths.push_back({side, std::max(0.0, t - reach), std::min(n - 1.0, t + reach), in});
        head[k] = 1, own -= in;
      }
      spring[k] = float(std::max(0.0, own));
      if (cut) carve(h, n, k, bed[k], half, depth);
      if (to[k] >= 0) bring[to[k]] += q, bed[to[k]] = std::min(bed[to[k]], bed[k] - 1e-4);
    }
    for (bool again = true; again;) {  // mouths that overlap are one
      again = false;
      for (size_t i = 0; i < mouths.size() && !again; ++i)
        for (size_t j = i + 1; j < mouths.size() && !again; ++j)
          if (mouths[i].side == mouths[j].side && mouths[i].from <= mouths[j].to && mouths[j].from <= mouths[i].to) {
            mouths[i] = {mouths[i].side, std::min(mouths[i].from, mouths[j].from), std::max(mouths[i].to, mouths[j].to), mouths[i].rate + mouths[j].rate};
            mouths.erase(mouths.begin() + long(j)), again = true;
          }
    }
    double coming = 0;
    for (const auto& m : mouths) set_edge(ctx, m.side, "inflow", m.from, m.to, "rate", m.rate), coming += m.rate;
    int lakes = a.flag("lakes", true) ? fill_lakes(h, d, n, inflow, river) : 0;
    // Record each river by its longest water: from the mouth up the larger arm.
    std::vector<int> arm(count, -1);
    for (int k : river)
      if (to[k] >= 0 && wet(to[k]) && (arm[to[k]] < 0 || area[k] > area[arm[to[k]]])) arm[to[k]] = k;
    int leaving = 0;
    for (int k : river) {
      if (to[k] >= 0 && wet(to[k])) continue;
      ++leaving;
      std::vector<int> path;
      std::string enters = "spring";
      for (int i = k; i >= 0; i = arm[i]) {
        path.push_back(i);
        if (head[i]) enters = rim_place(i, n).first;
      }
      std::reverse(path.begin(), path.end());
      if (path.size() < 8 || ctx.record("hydro.rivers").size() >= 64) continue;
      ctx.record("hydro.rivers").push(river_info(path, n, area[k] * yield, half_width(area[k] * yield), enters, to[k] < 0 ? rim_place(k, n).first : "sea", 0));
    }
    ctx.touch("terrain.height"), ctx.touch("hydro.depth"), ctx.touch("hydro.spring");
    awake_ = true;
    Json r = stats(ctx);
    r["rivers"] = ctx.record("hydro.rivers").size(), r["cells"] = river.size(), r["lakes"] = lakes;
    r["from_outside"] = coming, r["mouths"] = mouths.size(), r["exits"] = leaving;
    return r;
  }

  // hydro.sea: 1 where the water joins an open sea edge. hydro.current: flow
  // velocity in m/s (x, z) from the transport, plus the ocean drift from
  // planet.state on the sea, fading in the shallows.
  void currents(Context& ctx) {
    const int n = ctx.n, count = n * n;
    const auto& d = ctx.channel("hydro.depth").data;
    Channel& sea = ctx.channel("hydro.sea");
    Channel& cur = ctx.channel("hydro.current", 2);
    std::fill(sea.data.begin(), sea.data.end(), 0.f);
    std::vector<int> stack;
    for (const auto& b : border(ctx))
      if (b.sea && d[b.k] > .05f && !sea.data[b.k]) sea.data[b.k] = 1, stack.push_back(b.k);
    while (!stack.empty()) {
      int i = stack.back();
      stack.pop_back();
      int x = i % n;
      for (int j : {x > 0 ? i - 1 : -1, x < n - 1 ? i + 1 : -1, i >= n ? i - n : -1, i < count - n ? i + n : -1})
        if (j >= 0 && !sea.data[j] && d[j] > .05f) sea.data[j] = 1, stack.push_back(j);
    }
    double dx = 0, dz = 0;
    auto pl = ctx.records.find("planet.state");
    if (pl != ctx.records.end() && pl->second.get("ocean").get("current").size() == 2)
      dx = pl->second.get("ocean").get("current")[0].number(), dz = pl->second.get("ocean").get("current")[1].number();
    for (int i = 0; i < count; ++i) {
      double u = 0, v = 0;
      if (d[i] > .02f) {
        int x = i % n;
        double depth = std::max<double>(d[i], .05);
        u = .5 * (flow_[i].x + (x > 0 ? flow_[i - 1].x : 0)) / depth;
        v = .5 * (flow_[i].z + (i >= n ? flow_[i - n].z : 0)) / depth;
        if (sea.data[i]) {
          double f = std::min(1.0, d[i] / 2.0);
          u += dx * f, v += dz * f;
        }
        double sp = std::hypot(u, v);
        if (sp > 6) u *= 6 / sp, v *= 6 / sp;
      }
      cur.data[size_t(i) * 2] = float(u), cur.data[size_t(i) * 2 + 1] = float(v);
    }
    ctx.touch("hydro.current");
  }

  std::vector<Port> ports(Context& ctx) {
    std::vector<Port> out;
    for (const auto& p : ctx.record("hydro.ports").items())
      out.push_back({p.integer("k", 0), p.text("kind", "source") == "source" ? 1 : -1, p.num("rate", 1)});
    if (const Channel* spring = ctx.find("hydro.spring")) {
      std::map<int, size_t> at;  // one entry per cell
      for (size_t i = 0; i < out.size(); ++i)
        if (out[i].kind > 0) at[out[i].k] = i;
      for (int k = 0; k < ctx.n * ctx.n; ++k) {
        if (!(spring->data[k] > 0)) continue;
        auto it = at.find(k);
        if (it != at.end()) out[it->second].rate += spring->data[k];
        else out.push_back({k, 1, double(spring->data[k])});
      }
    }
    return out;
  }

  // Falling packets land on the triangle under them and deposit their volume.
  void fall(const std::vector<float>& h, float* d, int n) {
    const double dt = kStep;
    std::vector<std::pair<int, double>> deposits;
    std::vector<Drop> keep;
    for (auto p : drops_) {
      p.y -= dt * (p.speed + g_ / 2 * dt);
      p.speed += g_ * dt;
      int x = std::min(n - 2, int(p.x)), z = std::min(n - 2, int(p.z)), i = z * n + x;
      double u = p.x - x, v = p.z - z;
      std::pair<int, double> cells[3];
      if (u + v <= 1) cells[0] = {i, 1 - u - v}, cells[1] = {i + 1, u}, cells[2] = {i + n, v};
      else cells[0] = {i + n + 1, u + v - 1}, cells[1] = {i + 1, 1 - v}, cells[2] = {i + n, 1 - u};
      double top = 0;
      for (auto& [k, w] : cells)
        if (w > 0) top += (h[k] + d[k]) * w;
      if (p.y > top) { keep.push_back(p); continue; }
      // A large body of water lands as wide as it is tall.
      const double wide = std::cbrt(p.amount / M_PI);
      if (wide < 1.5) {
        for (auto& [k, w] : cells)
          if (w > 0) deposits.emplace_back(k, p.amount * w);
        continue;
      }
      const size_t first = deposits.size();
      const int reach = int(std::ceil(wide));
      double total = 0;
      for (int jz = std::max(0, z - reach); jz <= std::min(n - 1, z + reach + 1); ++jz)
        for (int jx = std::max(0, x - reach); jx <= std::min(n - 1, x + reach + 1); ++jx) {
          double w = std::max(0.0, 1 - (std::pow(jx - p.x, 2) + std::pow(jz - p.z, 2)) / (wide * wide));
          if (w > 0) deposits.emplace_back(jz * n + jx, w), total += w;
        }
      for (size_t i = first; i < deposits.size(); ++i) deposits[i].second *= p.amount / total;
    }
    for (auto& [k, v] : deposits) d[k] += float(v);
    drops_ = std::move(keep);
  }

  // Velocity on the edge from cell i to cell j after a pass; the same rules as
  // the GPU kernels. `before` and `after` are the neighbouring edges along the
  // flow, `left` and `right` those beside it, with the discharge that crosses
  // from each.
  float edge_speed(float hi, float di, float hj, float dj, float u, float before, float after, float in, float out, float left, float right,
                   float from_left, float to_right, float dt, float cap, float g) const {
    float zi = hi + di, zj = hj + dj, deep = std::max(zi, zj) - std::max(hi, hj);
    if (deep < kThin) return 0;
    const float mean = std::max(.5f * (di + dj), .001f), most = .25f / dt, bed = hj - hi;
    float carried = std::min(std::max(in, 0.f) / mean, most) * (u - before) + std::max(std::min(out, 0.f) / mean, -most) * (after - u) +
                    std::min(std::max(from_left, 0.f) / mean, most) * (u - left) + std::max(std::min(to_right, 0.f) / mean, -most) * (right - u);
    float v = u - dt * (carried + g * (zj - zi) / std::sqrt(1 + bed * bed));
    if (rough_ > 0) {  // Manning's law, solved for the new speed
      float drag = dt * g * rough_ * rough_ / std::pow(std::max(deep, .001f), 4.f / 3);
      v = 2 * v / (1 + std::sqrt(1 + 4 * drag * std::fabs(v)));
    }
    v /= 1 + dt * .3f * std::max(0.f, 1 - std::fabs(v) / .1f);  // slow water comes to rest
    return std::fabs(v) < 1e-5f ? 0 : std::clamp(v, -cap, cap);
  }
  static float moved(float hi, float di, float hj, float dj, float u) {
    return u == 0 ? 0 : u * std::max(0.f, (u > 0 ? hi + di : hj + dj) - std::max(hi, hj));
  }

  // Passes per step so that the fastest wave crosses a third of a cell.
  int passes(const float* d, const Pair* v, int count) const {
    double fastest = 0;
    for (int i = 0; i < count; ++i)
      if (d[i] > 0) fastest = std::max(fastest, std::max(std::fabs(v[i].x), std::fabs(v[i].z)) + std::sqrt(g_ * d[i]));
    return std::clamp(int(std::ceil(kStep * fastest / .35)), 1, 32);
  }

  // Returns the largest change in depth over the pass.
  double transport(const std::vector<float>& h, std::vector<float>& d, int n, const std::vector<Port>& ps, const std::vector<Border>& bs, float dt) {
    const int count = n * n;
    const float g = float(g_), cap = .24f / dt;
    for (const auto& p : ps)
      if (p.kind > 0) d[p.k] += float(p.rate * dt);
    const Pair *v = speed_.data(), *q = flow_.data();
    for (int z = 0, i = 0; z < n; ++z)
      for (int x = 0; x < n; ++x, ++i) {
        Pair& o = next_[i];
        o = {};
        const bool w = x > 0, a = z > 0, e = x < n - 1, b = z < n - 1;
        if (e && (d[i] > 0 || d[i + 1] > 0)) {
          const int j = i + 1;
          o.x = edge_speed(h[i], d[i], h[j], d[j], v[i].x, w ? v[i - 1].x : 0, v[j].x, .5f * ((w ? q[i - 1].x : 0) + q[i].x), .5f * (q[i].x + q[j].x),
                           a ? v[i - n].x : 0, b ? v[i + n].x : 0, a ? .5f * (q[i - n].z + q[j - n].z) : 0, .5f * (q[i].z + q[j].z), dt, cap, g);
        }
        if (b && (d[i] > 0 || d[i + n] > 0)) {
          const int j = i + n;
          o.z = edge_speed(h[i], d[i], h[j], d[j], v[i].z, a ? v[i - n].z : 0, v[j].z, .5f * ((a ? q[i - n].z : 0) + q[i].z), .5f * (q[i].z + q[j].z),
                           w ? v[i - 1].z : 0, e ? v[i + 1].z : 0, w ? .5f * (q[i - 1].x + q[j - 1].x) : 0, .5f * (q[i].x + q[j].x), dt, cap, g);
        }
      }
    speed_.swap(next_);
    for (int i = 0; i < count; ++i) {
      const Pair& u = speed_[i];
      flow_[i] = {u.x ? moved(h[i], d[i], h[i + 1], d[i + 1], u.x) : 0, u.z ? moved(h[i], d[i], h[i + n], d[i + n], u.z) : 0};
    }
    double peak = 0;
    for (int z = 0, i = 0; z < n; ++z)
      for (int x = 0; x < n; ++x, ++i) {
        float change = (-flow_[i].x - flow_[i].z + (x ? flow_[i - 1].x : 0) + (z ? flow_[i - n].z : 0)) * dt;
        if (!change) continue;
        d[i] = std::max(0.f, d[i] + change);
        peak = std::max(peak, std::fabs(double(change)));
      }
    for (const auto& p : ps)
      if (p.kind < 0) {
        double out = std::min<double>(d[p.k], p.rate * dt);
        d[p.k] -= float(out), peak = std::max(peak, out);
      }
    return std::max(peak, apply_border(h, d, bs, dt));
  }

  Json run(Context& ctx, double seconds, bool settle) {
    const int n = ctx.n;
    const auto& h = ctx.channel("terrain.height").data;
    auto& d = ctx.channel("hydro.depth").data;
    auto ps = ports(ctx);
    auto bs = border(ctx);
    const Surge waves = settle ? Surge() : surge(ctx, bs);
    const bool rolling = waves.swell.on();
    bool feeding = std::any_of(ps.begin(), ps.end(), [](const Port& p) { return p.kind > 0; }) ||
                   std::any_of(bs.begin(), bs.end(), [](const Border& b) { return b.kind == kComesIn; }) || rolling;
    long steps = std::lround(seconds / kStep), done = 0;
    bool gpu_used = false;
    if (ctx.device == "gpu" && steps > 0) {
      try {
        done = run_gpu(ctx, h, d, ps, bs, waves, steps, settle, feeding);
        gpu_used = true;
      } catch (const std::exception& e) {
        if (ctx.gpu_required) throw Error(std::string("hydro gpu failed: ") + e.what());
        ctx.notes.push_back(std::string("hydro gpu path failed, using cpu: ") + e.what());
      }
    }
    if (!gpu_used) {
      for (int each = 1; done < steps && awake_; ++done) {
        if (!drops_.empty()) fall(h, d.data(), n);
        if (done % kWatch == 0 || !drops_.empty()) each = passes(d.data(), speed_.data(), n * n);
        pass_ = kStep / each;
        if (rolling) waves.move(bs, n, sea_time_);
        sea_time_ += kStep;
        double peak = 0;
        for (int pass = 0; pass < each; ++pass) peak = std::max(peak, transport(h, d, n, ps, bs, float(kStep / each)) * each);
        bool still = peak < kStill && drops_.empty();
        rest_ = !feeding && still ? rest_ + 1 : 0;
        if (settle && feeding && still) rest_ = 25;  // steady state with sources
        if (rest_ > 24) sleep();
        foam_time_ += kStep;
        if (done % kWatch == kWatch - 1 || done + 1 == steps) whiten(ctx, h.data(), d.data(), flow_.data());
      }
    }
    currents(ctx);
    Json r = stats(ctx);
    r["seconds"] = done * kStep;
    r["settled"] = !awake_;
    r["device"] = gpu_used ? "gpu" : "cpu";
    return r;
  }

  double foam_time_ = 0;
  void whiten(Context& ctx, const float* h, const float* d, const Pair* flow) {
    Channel& foam = ctx.channel("hydro.foam", 2);
    const bool left = hydro::whiten(ctx.n, h, d, flow, g_, foam_time_, foam.data);
    foam_time_ = 0;
    if (!left && !awake_) std::fill(foam.data.begin(), foam.data.end(), 0.f);
  }

  void sleep() {
    awake_ = false;
    rest_ = 0;
    std::fill(speed_.begin(), speed_.end(), Pair{});
    std::fill(flow_.begin(), flow_.end(), Pair{});
  }

  long run_gpu(Context& ctx, const std::vector<float>& h, std::vector<float>& d, const std::vector<Port>& ps, std::vector<Border> bs, const Surge& waves, long steps,
               bool settle, bool feeding) {
    const int n = ctx.n, count = n * n;
    if (!program_) {
      std::string err;
      program_ = gpu::compile(kMetal, &err, "hydro");
      if (!program_) throw Error(err);
    }
    const size_t bytes = size_t(count) * 4, pairs = size_t(count) * sizeof(Pair);
    auto hb = gpu::buffer(bytes), db = gpu::buffer(bytes), vb = gpu::buffer(pairs), qb = gpu::buffer(pairs), nb = gpu::buffer(pairs);
    auto pb = gpu::buffer(std::max<size_t>(1, ps.size()) * 16), params = gpu::buffer(32);
    // With swell the border moves with every step of a batch.
    std::vector<std::shared_ptr<gpu::Buffer>> cbs;
    for (int i = 0; i < (waves.swell.on() ? kWatch : 1); ++i) cbs.push_back(gpu::buffer(std::max<size_t>(1, bs.size()) * 16));
    auto lay = [&](gpu::Buffer& to) {
      auto* cf = static_cast<float*>(to.data);
      for (size_t i = 0; i < bs.size(); ++i) cf[i * 4] = float(bs[i].k), cf[i * 4 + 1] = float(bs[i].kind), cf[i * 4 + 2] = float(bs[i].value), cf[i * 4 + 3] = float(bs[i].along);
    };
    lay(*cbs[0]);
    std::memcpy(hb->data, h.data(), bytes);
    std::memcpy(db->data, d.data(), bytes);
    std::memcpy(vb->data, speed_.data(), pairs);
    std::memcpy(qb->data, flow_.data(), pairs);
    auto* pf = static_cast<float*>(pb->data);
    for (size_t i = 0; i < ps.size(); ++i) pf[i * 4] = float(ps[i].k), pf[i * 4 + 1] = float(ps[i].kind), pf[i * 4 + 2] = float(ps[i].rate);
    struct P {
      uint32_t n, count;
      float dt;
      uint32_t ports;
      float g;
      uint32_t cells;
      float rough, cap;
    } p{uint32_t(n), uint32_t(count), 0, uint32_t(ps.size()), float(g_), uint32_t(bs.size()), rough_, 0};
    float* dev = static_cast<float*>(db->data);
    std::vector<float> before(count);
    long done = 0;
    gpu::Batch batch;
    while (done < steps && awake_) {
      // Drops are resolved on the CPU between batches (shared memory).
      long chunk = drops_.empty() ? std::min<long>(kWatch, steps - done) : 1;
      if (!drops_.empty()) fall(h, dev, n);
      const int each = passes(dev, static_cast<const Pair*>(vb->data), count);
      pass_ = kStep / each, p.dt = float(pass_), p.cap = .24f / p.dt;
      std::memcpy(params->data, &p, sizeof p);
      std::memcpy(before.data(), dev, bytes);
      if (waves.swell.on())
        for (long i = 0; i < chunk; ++i) waves.move(bs, n, sea_time_ + double(i) * kStep), lay(*cbs[size_t(i)]);
      sea_time_ += double(chunk) * kStep;
      for (long pass = 0; pass < chunk * each; ++pass) {
        if (!ps.empty()) batch.dispatch(*program_, "sources", {db.get(), pb.get(), params.get()}, ps.size());
        batch.dispatch(*program_, "momentum", {hb.get(), db.get(), vb.get(), qb.get(), nb.get(), params.get()}, count);
        batch.dispatch(*program_, "flow", {hb.get(), db.get(), nb.get(), vb.get(), qb.get(), params.get()}, count);
        batch.dispatch(*program_, "apply", {db.get(), qb.get(), params.get()}, count);
        if (!ps.empty()) batch.dispatch(*program_, "outlets", {db.get(), pb.get(), params.get()}, ps.size());
        if (!bs.empty()) batch.dispatch(*program_, "boundary", {db.get(), hb.get(), cbs[waves.swell.on() ? size_t(pass / each) : 0].get(), params.get()}, bs.size());
      }
      batch.run();
      done += chunk;
      foam_time_ += double(chunk) * kStep;
      if (done % kWatch == 0 || done == steps || foam_time_ >= kWatch * kStep) whiten(ctx, h.data(), dev, static_cast<const Pair*>(qb->data));
      double change = 0;
      for (int i = 0; i < count; ++i) change = std::max<double>(change, std::fabs(dev[i] - before[i]));
      rest_ = change < kStill * chunk && drops_.empty() ? rest_ + int(chunk) : 0;
      if (rest_ > 24 && (!feeding || settle)) sleep();
    }
    std::memcpy(d.data(), dev, bytes);
    if (awake_) {
      std::memcpy(speed_.data(), vb->data, pairs);
      std::memcpy(flow_.data(), qb->data, pairs);
    }
    return done;
  }

  Json fill(Context& ctx, const Json& a) {
    const int n = ctx.n;
    const auto& h = ctx.channel("terrain.height").data;
    auto& d = ctx.channel("hydro.depth").data;
    double level = a.num("level", 0);
    int start = ctx.index(a.num("x", n / 2.0), a.num("z", n / 2.0));
    std::vector<uint8_t> seen(d.size(), 0);
    std::vector<int> stack = {start};
    int cells = 0;
    while (!stack.empty()) {
      int i = stack.back();
      stack.pop_back();
      if (seen[i] || h[i] >= level) continue;
      seen[i] = 1;
      d[i] = float(std::max<double>(d[i], level - h[i])), ++cells;
      int x = i % n;
      if (x > 0) stack.push_back(i - 1);
      if (x < n - 1) stack.push_back(i + 1);
      if (i >= n) stack.push_back(i - n);
      if (i < n * n - n) stack.push_back(i + n);
    }
    // Where the lake reaches the border it goes on outside. A border with the
    // sea stays one.
    int shores = 0;
    const Json edges = ctx.record("hydro.edges");
    for (const char* side : {"north", "south", "west", "east"})
      for (int t = 0; t < n; ++t) {
        auto lake = [&](int c) {
          if (!seen[rim_cell(side, c, n)]) return false;
          for (const auto& e : edges.items())
            if (e.text("kind", "") == "sea" && e.text("side", "") == side && c >= e.integer("from", 0) && c <= e.integer("to", n - 1)) return false;
          return true;
        };
        int end = t;
        while (end < n && lake(end)) ++end;
        if (end > t) set_edge(ctx, side, "lake", t, end - 1, "level", level), ++shores;
        t = end;
      }
    currents(ctx);
    awake_ = true;
    Json r = stats(ctx);
    r["filled_cells"] = cells, r["shores_outside"] = shores;
    return r;
  }

  Json features(Context& ctx, double min_rate) {
    const int n = ctx.n;
    const auto& h = ctx.channel("terrain.height").data;
    const auto& d = ctx.channel("hydro.depth").data;
    Json falls = Json::array(), currents = Json::array();
    auto edge = [&](int i, int j, float q) {
      double rate = std::fabs(q);
      if (rate < min_rate) return;
      int from = q > 0 ? i : j, to = q > 0 ? j : i;
      double y = h[from] + d[from], drop = y - h[to] - d[to];
      Json e = Json::object();
      e["from"] = Json::list(std::vector<int>{from % n, from / n});
      e["to"] = Json::list(std::vector<int>{to % n, to / n});
      e["y"] = y, e["drop"] = drop, e["rate"] = rate;
      if (drop > 1.15 && h[from] - h[to] > .9) falls.push(e);
      else if (currents.size() < 1200 && d[from] > .02 && d[to] > .015 && (from * 17 + to * 3) % 7 == 0) {
        e["speed"] = rate / d[from];
        currents.push(e);
      }
    };
    for (int i = 0; i < n * n; ++i) {
      if (flow_[i].x) edge(i, i + 1, flow_[i].x);
      if (flow_[i].z) edge(i, i + n, flow_[i].z);
    }
    Json r = Json::object();
    r["falls"] = falls;
    r["currents"] = currents;
    return r;
  }

  Json fall(Context& ctx, const Json& a) {
    const int n = ctx.n;
    const double x = a.num("x", n / 2.0), z = a.num("z", n / 2.0), rate = a.num("rate", 2);
    if (!(x >= 0 && z >= 0 && x <= n - 1 && z <= n - 1)) throw Error("the lip must lie on the map");
    Json next = Json::array();
    const auto& now = ctx.record("hydro.falls").items();
    if (rate == 0) {
      size_t near = now.size();
      double best = 1e18;
      for (size_t i = 0; i < now.size(); ++i) {
        const double dd = std::hypot(now[i].num("x", 0) - x, now[i].num("z", 0) - z);
        if (dd < best) best = dd, near = i;
      }
      for (size_t i = 0; i < now.size(); ++i)
        if (i != near) next.push(now[i]);
    } else {
      hydro::Fall f;
      const double height = a.num("height", 6);
      f.x = x, f.z = z, f.y = a.has("y") ? a.num("y", 0) : ctx.height(x, z) + height;
      f.direction = a.num("direction", 0), f.speed = a.num("speed", 2), f.rate = rate, f.width = a.num("width", 2);
      f.viscosity = a.num("viscosity", 1e-6), f.cell = a.num("cell", .15), f.most = a.integer("particles", 262144);
      if (!(height >= 0 && height <= 100)) throw Error("height must be 0..100");
      if (!(f.y >= ctx.height(x, z) - 1e-6 && f.y < 1e5)) throw Error("the lip must not lie under the ground");
      if (!(f.speed >= 0 && f.speed <= 30)) throw Error("speed must be 0..30");
      if (!(rate >= .01 && rate <= 100)) throw Error("rate must be 0.01..100, or 0 to remove");
      if (!(f.width >= .1 && f.width <= 30)) throw Error("width must be 0.1..30");
      if (!(f.viscosity >= 0 && f.viscosity <= 1)) throw Error("viscosity must be 0..1");
      if (!(f.cell >= .05 && f.cell <= 1)) throw Error("cell must be 0.05..1");
      if (f.most < 1000 || f.most > 4194304) throw Error("particles must be 1000..4194304");
      if (!std::isfinite(f.direction)) throw Error("direction must be a number");
      for (const auto& e : now) next.push(e);
      next.push(f.save());
      if (next.size() > 4) throw Error("at most 4 falls");
    }
    ctx.records["hydro.falls"] = next;
    sprays_.clear(), falls_seen_.clear();  // made again from the record at the next step
    awake_ = true;
    return stats(ctx);
  }

  // The falls as the record has them; rebuilt when it changes.
  void falling(Context& ctx, double seconds) {
    const Json& rec = ctx.record("hydro.falls");
    const std::string seen = rec.dump() + ctx.device;
    if (seen != falls_seen_) {
      sprays_.clear();
      for (size_t i = 0; i < rec.size(); ++i)
        sprays_.push_back(std::make_unique<hydro::Spray>(ctx, hydro::Fall::load(rec.items()[i]), ctx.device == "gpu", ctx.seed + 7919u * uint32_t(i + 1)));
      falls_seen_ = seen;
    }
    if (sprays_.empty() || seconds <= 0) return;
    auto& d = ctx.channel("hydro.depth").data;
    float* foam = ctx.channel("hydro.foam", 2).data.data();
    for (auto& sp : sprays_) sp->run(ctx, d, foam, seconds);
    ctx.touch("hydro.depth");
    awake_ = true;
  }

  Json stats(Context& ctx) {
    const auto& d = ctx.channel("hydro.depth").data;
    double volume = 0, deepest = 0;
    int wet = 0;
    for (float v : d) volume += v, deepest = std::max<double>(deepest, v), wet += v > .015f;
    Json r = Json::object();
    r["volume"] = volume, r["wet_cells"] = wet, r["max_depth"] = deepest;
    r["ports"] = ctx.record("hydro.ports").size();
    r["edges"] = ctx.record("hydro.edges").size();
    if (const Channel* sea = ctx.find("hydro.sea")) {
      int cells = 0;
      for (float v : sea->data) cells += v > 0;
      r["sea_cells"] = cells;
    }
    double in = 0, out = 0;
    const auto& h = ctx.channel("terrain.height").data;
    for (const auto& p : ports(ctx)) (p.kind > 0 ? in : out) += p.kind > 0 ? p.rate : std::min<double>(p.rate, d[p.k] / kStep);
    for (const auto& b : border(ctx)) {
      if (b.kind == kComesIn) in += b.value;
      if (b.kind == kLevel) {
        double off = h[b.k] + d[b.k] - b.value;
        (off > 0 ? out : in) += std::fabs(off) * std::sqrt(g_ * std::max<double>({d[b.k], b.value - h[b.k], 0}));
      }
      double full = d[b.k];  // as it stood before the last pass let it run on
      for (int i = 0; i < 12; ++i) full = d[b.k] + leaving(b, full, .24 / pass_) * pass_;
      out += leaving(b, full, .24 / pass_);
    }
    r["in"] = in, r["out"] = out;
    r["falling_drops"] = drops_.size();
    if (!sprays_.empty()) {
      Json list = Json::array();
      for (const auto& sp : sprays_) {
        const auto f = sp->summary();
        Json j = Json::object();
        j["particles"] = f.particles, j["most"] = f.most, j["cell"] = f.cell, j["steps"] = f.steps, j["seconds"] = f.seconds, j["wall_seconds"] = f.wall;
        j["blocks"] = f.blocks, j["box_blocks"] = f.box_blocks;
        j["in_air"] = f.in_air, j["joined"] = f.joined, j["lost"] = f.lost, j["fastest"] = f.fastest, j["device"] = f.device;
        j["nodes"] = Json::list(std::vector<double>{double(f.nodes[0]), double(f.nodes[1]), double(f.nodes[2])});
        j["at"] = Json::list(std::vector<double>{f.at[0], f.at[1], f.at[2]});
        list.push(j);
      }
      r["falls"] = list;
    }
    r["active"] = awake_;
    return r;
  }
};

}  // namespace
TESSERA_ENGINE(Hydro, "hydro")
}  // namespace tessera
