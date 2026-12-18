// Hydro engine: shallow water on a height field. One metre per cell. Each
// edge owns a signed discharge shared by its two cells: first budget every
// cell's outflow, then apply equal and opposite transfers, so volume is
// conserved exactly apart from sources and outlets.
//
// Channels: reads terrain.height, writes hydro.depth. Record: hydro.ports.
// The transport runs on the CPU or, with device gpu, as Metal or Vulkan compute.
#include <algorithm>
#include <cmath>
#include <queue>

#include "tessera/kernel.hpp"

namespace tessera {
namespace {

constexpr double kStep = 1.0 / 40;  // 40 Hz, three transport passes per step

struct Drop {
  double x, z, y, speed, amount;
};

const char* kMetal = R"(
#include <metal_stdlib>
using namespace metal;
struct P { uint n; uint count; float dt; uint ports; float g; uint cells; };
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
static float flux(float hi, float di, float hj, float dj, float old, float g) {
  if (di == 0 && dj == 0) return 0;
  float diff = hi + di - hj - dj, head = fabs(diff), wet = diff > 0 ? di : dj;
  float speed = min(18.0f, sqrt(2 * g * (head + min(head * 6, 2.0f))));
  float f = sign(diff) * min(wet * speed, 24 * head);
  float carry = old * diff > 0 ? 0.38f : 0;
  float q = f * (1 - carry) + old * carry;
  return (wet == 0 || fabs(q) < 0.000005f) ? 0 : q;
}
kernel void edges(device const float* h [[buffer(0)]], device const float* d [[buffer(1)]],
                  device float* east [[buffer(2)]], device float* south [[buffer(3)]],
                  constant P& p [[buffer(4)]], uint i [[thread_position_in_grid]]) {
  if (i >= p.count) return;
  if (i % p.n != p.n - 1) east[i] = flux(h[i], d[i], h[i + 1], d[i + 1], east[i], p.g); else east[i] = 0;
  if (i < p.count - p.n) south[i] = flux(h[i], d[i], h[i + p.n], d[i + p.n], south[i], p.g); else south[i] = 0;
}
kernel void budget(device const float* east [[buffer(0)]], device const float* south [[buffer(1)]],
                   device float* b [[buffer(2)]], constant P& p [[buffer(3)]], uint i [[thread_position_in_grid]]) {
  if (i >= p.count) return;
  float s = max(east[i], 0.0f) + max(south[i], 0.0f);
  if (i % p.n) s += max(-east[i - 1], 0.0f);
  if (i >= p.n) s += max(-south[i - p.n], 0.0f);
  b[i] = s * p.dt;
}
kernel void scale(device const float* d [[buffer(0)]], device const float* b [[buffer(1)]],
                  device float* east [[buffer(2)]], device float* south [[buffer(3)]],
                  constant P& p [[buffer(4)]], uint i [[thread_position_in_grid]]) {
  if (i >= p.count) return;
  float q = east[i];
  if (q != 0) { uint from = q > 0 ? i : i + 1; east[i] = q * min(1.0f, d[from] / max(b[from], 1e-12f)); }
  q = south[i];
  if (q != 0) { uint from = q > 0 ? i : i + p.n; south[i] = q * min(1.0f, d[from] / max(b[from], 1e-12f)); }
}
kernel void apply(device float* d [[buffer(0)]], device const float* east [[buffer(1)]],
                  device const float* south [[buffer(2)]], constant P& p [[buffer(3)]], uint i [[thread_position_in_grid]]) {
  if (i >= p.count) return;
  float delta = -east[i] - south[i];
  if (i % p.n) delta += east[i - 1];
  if (i >= p.n) delta += south[i - p.n];
  d[i] = max(0.0f, d[i] + delta * p.dt);
}
kernel void boundary(device float* d [[buffer(0)]], device const float* h [[buffer(1)]], device const float4* cells [[buffer(2)]],
                     constant P& p [[buffer(3)]], uint t [[thread_position_in_grid]]) {
  if (t >= p.cells) return;
  float4 c = cells[t];
  uint k = uint(c.x);
  if (c.y == 1) d[k] = max(0.0f, c.z - h[k]);
  else if (c.y == 2) d[k] -= min(d[k], d[k] * sqrt(p.g * d[k]) * p.dt);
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
    d["summary"] = "Shallow-water flow: pouring, sources, outlets, draining; realtime ticks or baked to rest.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "weather.state", "planet.state"});
    d["writes"] = Json::list(std::vector<std::string>{"hydro.depth", "hydro.ports", "hydro.edges", "hydro.sea", "hydro.current", "hydro.rivers", "terrain.height (river beds)"});
    d["presents"] = true;
    d["gpu"] = "Metal or Vulkan compute for transport";
    Json& o = d["ops"];
    o["reset"] = op_spec("Remove all water, ports and falling drops.", Json());
    o["pour"] = op_spec("Drop a volume from above a point; it lands and flows.", Json::parse(R"({"x":"metres","z":"metres","amount":"cubic metres, default 4","height":"metres above the surface, default 10"})"));
    o["rain"] = op_spec("Add an even depth everywhere.", Json::parse(R"({"depth":"metres, default 0.05"})"));
    o["fill"] = op_spec("Fill every cell below a level that is connected to a point.", Json::parse(R"({"x":"metres","z":"metres","level":"water surface height"})"));
    o["port"] = op_spec("Place, change or remove a source or outlet (max 64).", Json::parse(R"({"x":"metres","z":"metres","kind":"source|outlet|none","rate":"cubic metres per second, 0.1..1000"})"));
    o["edge"] = op_spec("Open part of the map border: the sea beyond, an outflow to a virtual sea, or a virtual river coming in. Borders are walls by default.",
                        Json::parse(R"({"side":"north (z=0)|south (z=max)|west (x=0)|east (x=max)|all","kind":"sea|outflow|inflow|wall","from":"metres along the side, default 0","to":"metres along the side, default the whole side","rate":"inflow, cubic metres per second, 0.1..1000","level":"sea surface height; default planet.state sea_level (with tide), else 0"})"));
    o["river"] = op_spec("A river from a source: follows the land downhill to the map edge or the sea, carves its bed, fills the lakes on its way, and adds a source and an outflow.",
                         Json::parse(R"({"x":"source, metres","z":"source, metres","rate":"cubic metres per second, 0.1..1000, default 5","width":"half width of the bed, 0.5..30, default 2","depth":"bed depth, 0..10, default 1.2","lakes":"fill the hollows on the way, default true"})"));
    o["drain"] = op_spec("Empty the connected body of water at a point.", Json::parse(R"({"x":"metres","z":"metres"})"));
    o["simulate"] = op_spec("Advance time; bake until the water is at rest or for a fixed time.", Json::parse(R"({"seconds":"default 10","until":"time|settled; default time","max_seconds":"cap for settled, default 600"})"));
    o["features"] = op_spec("Waterfalls and surface currents for effects.", Json::parse(R"({"min_rate":"default 0.035"})"));
    o["stats"] = op_spec("Volume, wet area, deepest point, ports, activity.", Json());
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
      ctx.touch("hydro.depth");
      return r;
    }
    if (op == "features") return features(ctx, a.num("min_rate", .035));
    if (op == "stats") return stats(ctx);
    throw Error("hydro has no op '" + op + "'");
  }

  bool tick(Context& ctx, double dt) override {
    if (!ctx.find("terrain.height")) return false;
    // Rain from the weather engine falls evenly and wakes the water.
    auto w = ctx.records.find("weather.state");
    double rain = w != ctx.records.end() && w->second.is_object() ? w->second.num("rain_rate", 0) : 0;
    if (rain > 0) {
      prepare(ctx);
      float add = float(rain * std::min(dt, .25));
      // Thin films soak in: most of the rain, and at least 8 mm per game
      // hour, so only runoff that collects into streams and ponds stays.
      double scale = w->second.num("time_scale", 60);
      float soak = float(std::max(rain * .8, .008 / 3600 * scale) * std::min(dt, .25));
      for (float& v : ctx.channel("hydro.depth").data) {
        v += add;
        if (v < .03f) v = std::max(0.f, v - soak);
      }
      awake_ = true;
    }
    if (ctx.record("hydro.edges").size()) awake_ = true;  // the sea and rivers beyond keep moving
    if (!awake_) return false;
    prepare(ctx);
    clock_ += std::min(dt, .25);
    int steps = int(clock_ / kStep);
    clock_ -= steps * kStep;
    if (steps) run(ctx, steps * kStep, false);
    return awake_;
  }

  void present(Context& ctx, Scene& scene) override {
    const Channel* dc = ctx.find("hydro.depth");
    if (!dc) return;
    const int n = ctx.n;
    const auto& d = dc->data;
    const Channel* hc = ctx.find("terrain.height");
    std::vector<float> zero;
    if (!hc) zero.assign(d.size(), 0.f);
    const auto& h = hc ? hc->data : zero;
    // Wind waves on open water: a few deep-water bands, omega = sqrt(g k),
    // turned by the weather wind. Visual only; the flow ignores them.
    struct Band {
      double kx, kz, w, a;
    };
    std::vector<Band> bands;
    auto ws = ctx.records.find("weather.state");
    if (ws != ctx.records.end() && ws->second.is_object()) {
      double speed = ws->second.num("wind_speed", 0), dir = ws->second.num("wind_dir", 0);
      double scale = std::max(1e-6, ws->second.num("time_scale", 60)), t = ws->second.num("time", 0) / scale;
      double amp = std::min(.22, .0016 * speed * speed);
      const double lengths[3] = {9, 5.3, 3.1}, turn[3] = {0, .55, -.6}, share[3] = {.55, .3, .15};
      for (int i = 0; i < 3 && amp > .002; ++i) {
        double k = 2 * M_PI / lengths[i], w = std::sqrt(g_ * k);
        bands.push_back({k * std::cos(dir + turn[i]), k * std::sin(dir + turn[i]), w * t, amp * share[i]});
      }
    }
    auto wave = [&](int i, double depth) {
      if (bands.empty() || depth < .3) return 0.0;
      double x = i % n, z = i / n, y = 0;
      for (const auto& b : bands) y += b.a * std::sin(b.kx * x + b.kz * z - b.w);
      return y * std::min(1.0, depth / 2);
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
      remap[i] = int(m.positions.size() / 3);
      m.positions.insert(m.positions.end(), {float(i % n), float(level + .009 + wave(i, d[i])), float(i / n)});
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
    s["east"] = Json::list(east_);
    s["south"] = Json::list(south_);
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    awake_ = s.flag("awake", false);
    drops_.clear();
    for (const auto& p : s.get("drops").items()) drops_.push_back({p[0].number(), p[1].number(), p[2].number(), p[3].number(), p[4].number()});
    momentum(ctx, true);
    const auto& e = s.get("east").items();
    const auto& so = s.get("south").items();
    if (e.size() == east_.size() && so.size() == south_.size())
      for (size_t i = 0; i < e.size(); ++i) east_[i] = float(e[i].number()), south_[i] = float(so[i].number());
  }

 private:
  std::vector<float> east_, south_;
  std::vector<double> budget_, delta_;
  std::vector<Drop> drops_;
  bool awake_ = false;
  int rest_ = 0;
  double clock_ = 0;
  double g_ = 9.81;
  std::shared_ptr<gpu::Program> program_;

  void prepare(Context& ctx) {
    ctx.ensure_size();
    if (!ctx.find("hydro.depth")) ctx.channel("hydro.depth");
    ctx.record("hydro.ports");
    ctx.record("hydro.edges");
    momentum(ctx, false);
  }
  void momentum(Context& ctx, bool clear) {
    size_t cells = size_t(ctx.n) * ctx.n;
    if (clear || east_.size() != cells) {
      east_.assign(cells, 0.f), south_.assign(cells, 0.f);
      budget_.assign(cells, 0), delta_.assign(cells, 0);
    }
  }
  struct Port {
    int k;
    int kind;  // +1 source, -1 outlet
    double rate;
  };
  // Open border cells: 1 sea (value = surface height), 2 outflow, 3 inflow
  // (value = cubic metres per second for this cell).
  struct Border {
    int k, kind;
    double value;
  };
  std::vector<Border> border(Context& ctx) {
    std::vector<Border> out;
    const int n = ctx.n;
    double sea = 0;
    auto pl = ctx.records.find("planet.state");
    if (pl != ctx.records.end() && pl->second.is_object()) sea = pl->second.num("sea_level", 0);
    for (const auto& e : ctx.record("hydro.edges").items()) {
      std::string side = e.text("side", "north"), kind = e.text("kind", "sea");
      int from = std::max(0, int(std::lround(e.num("from", 0)))), to = std::min(n - 1, int(std::lround(e.num("to", n - 1))));
      if (to < from) continue;
      int code = kind == "sea" ? 1 : kind == "outflow" ? 2 : 3;
      double value = code == 1 ? e.num("level", sea) : code == 3 ? e.num("rate", 1) / (to - from + 1) : 0;
      for (int t = from; t <= to; ++t) {
        int k = side == "north" ? t : side == "south" ? (n - 1) * n + t : side == "west" ? t * n : t * n + n - 1;
        out.push_back({k, code, value});
      }
    }
    return out;
  }
  // Same rules as the boundary GPU kernel.
  double apply_border(const std::vector<float>& h, std::vector<float>& d, const std::vector<Border>& bs, double dt) {
    double peak = 0;
    for (const auto& b : bs) {
      float before = d[b.k];
      if (b.kind == 1) d[b.k] = float(std::max(0.0, b.value - h[b.k]));
      else if (b.kind == 2) d[b.k] -= float(std::min<double>(d[b.k], d[b.k] * std::sqrt(g_ * d[b.k]) * dt));
      else d[b.k] += float(b.value * dt);
      peak = std::max(peak, std::fabs(double(d[b.k]) - before));
    }
    return peak;
  }
  Json edge(Context& ctx, const Json& a) {
    const int n = ctx.n;
    std::string side = a.text("side", "north"), kind = a.text("kind", "sea");
    std::vector<std::string> sides = {"north", "south", "west", "east"};
    if (side != "all" && std::find(sides.begin(), sides.end(), side) == sides.end()) throw Error("side must be north, south, west, east or all");
    if (kind != "sea" && kind != "outflow" && kind != "inflow" && kind != "wall") throw Error("kind must be sea, outflow, inflow or wall");
    double from = a.num("from", 0), to = a.num("to", n - 1);
    if (from < 0 || to > n - 1 || to < from) throw Error("from and to must lie along the side, 0.." + std::to_string(n - 1));
    if (kind == "inflow") {
      double rate = a.num("rate", 10);
      if (rate < .1 || rate > 1000) throw Error("rate must be between 0.1 and 1000");
    }
    if (a.has("level") && !a.get("level").is_number()) throw Error("level must be a number");
    if (side != "all") sides = {side};
    Json next = Json::array();
    for (const auto& e : ctx.record("hydro.edges").items()) {
      bool same = std::find(sides.begin(), sides.end(), e.text("side", "")) != sides.end();
      if (same && e.num("from", 0) <= to && e.num("to", n - 1) >= from) continue;  // replaced
      next.push(e);
    }
    if (kind != "wall")
      for (const auto& sd : sides) {
        Json e = Json::object();
        e["side"] = sd, e["kind"] = kind, e["from"] = from, e["to"] = to;
        if (kind == "inflow") e["rate"] = a.num("rate", 10) / double(sides.size());
        if (a.has("level")) e["level"] = a.num("level", 0);
        next.push(e);
      }
    if (next.size() > 32) throw Error("at most 32 open edges");
    ctx.records["hydro.edges"] = next;
    currents(ctx);
    awake_ = true;
    Json r = stats(ctx);
    r["edges"] = next;
    return r;
  }

  // Priority flood from the map border: fill[] is the lowest level water must
  // reach at each cell to drain off the map; to[] is where that water goes.
  static void flood(const std::vector<float>& h, int n, std::vector<float>& fill, std::vector<int>& to) {
    const int count = n * n;
    fill = h, to.assign(count, -1);
    std::vector<uint8_t> seen(count, 0);
    using Item = std::pair<float, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
    for (int k = 0; k < count; ++k) {
      int x = k % n, z = k / n;
      if (x == 0 || z == 0 || x == n - 1 || z == n - 1) seen[k] = 1, open.push({h[k], k});
    }
    while (!open.empty()) {
      auto [f, k] = open.top();
      open.pop();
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

  Json river(Context& ctx, const Json& a) {
    const int n = ctx.n, count = n * n;
    if (!ctx.find("terrain.height")) throw Error("a river needs terrain.height");
    double sx = a.num("x", n / 2.0), sz = a.num("z", n / 2.0);
    if (sx < 0 || sz < 0 || sx > n - 1 || sz > n - 1) throw Error("the source is outside the map");
    double rate = a.num("rate", 5), width = a.num("width", 2), bed_depth = a.num("depth", 1.2);
    if (rate < .1 || rate > 1000) throw Error("rate must be between 0.1 and 1000");
    if (width < .5 || width > 30) throw Error("width must be 0.5..30");
    if (bed_depth < 0 || bed_depth > 10) throw Error("depth must be 0..10");
    auto& h = ctx.channel("terrain.height").data;
    auto& d = ctx.channel("hydro.depth").data;
    const Channel* sea = ctx.find("hydro.sea");
    std::vector<float> fill;
    std::vector<int> to;
    flood(h, n, fill, to);
    // Downstream from the source until the edge or the sea.
    std::vector<int> path;
    std::string exit = "edge";
    for (int k = ctx.index(sx, sz); k >= 0 && int(path.size()) < count; k = to[k]) {
      path.push_back(k);
      if (sea && sea->data[k] > 0 && d[k] > .3f) {
        exit = "sea";
        break;
      }
    }
    if (path.size() < 2) throw Error("the source is already at the map edge");
    // Carve a bed that never climbs, with a rounded cross-section.
    double bed = 1e30, reach = width + 1;
    for (int k : path) {
      bed = std::min<double>(bed, fill[k]);
      double floor = bed - bed_depth;
      int x = k % n, z = k / n, r = int(std::ceil(reach));
      for (int dz = -r; dz <= r; ++dz)
        for (int dx = -r; dx <= r; ++dx) {
          int jx = x + dx, jz = z + dz;
          double dist = std::hypot(dx, dz);
          if (jx < 0 || jz < 0 || jx >= n || jz >= n || dist > reach) continue;
          float& y = h[size_t(jz) * n + jx];
          y = float(std::min<double>(y, floor + bed_depth * std::pow(dist / reach, 2)));
        }
    }
    // Lakes: hollows the river passes through are filled to their spill level.
    int lakes = 0;
    if (a.flag("lakes", true)) {
      flood(h, n, fill, to);
      std::vector<uint8_t> done(count, 0);
      for (int k : path) {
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
    }
    // A source at the head, an outflow where it leaves the map.
    Json ports = Json::array();
    for (const auto& p : ctx.record("hydro.ports").items())
      if (p.integer("k", -1) != path[0]) ports.push(p);
    Json port = Json::object();
    port["k"] = path[0], port["x"] = path[0] % n, port["z"] = path[0] / n, port["kind"] = "source", port["rate"] = rate;
    ports.push(port);
    if (ports.size() > 64) throw Error("at most 64 ports");
    ctx.records["hydro.ports"] = ports;
    int last = path.back(), lx = last % n, lz = last / n;
    if (exit == "edge") {
      std::string side = lx == 0 ? "west" : lx == n - 1 ? "east" : lz == 0 ? "north" : "south";
      int t = side == "west" || side == "east" ? lz : lx;
      exit = side;
      bool open = false;
      for (const auto& e : ctx.record("hydro.edges").items())
        if (e.text("side", "") == side && e.text("kind", "") != "inflow" && e.num("from", 0) <= t && e.num("to", n - 1) >= t) open = true;
      if (!open) {
        Json e = Json::object();
        e["side"] = side, e["kind"] = "outflow", e["from"] = std::max(0, t - int(width) - 3), e["to"] = std::min(n - 1, t + int(width) + 3);
        ctx.record("hydro.edges").push(e);
        if (ctx.record("hydro.edges").size() > 32) throw Error("at most 32 open edges");
      }
    }
    Json info = Json::object(), line = Json::array();
    for (size_t i = 0; i < path.size(); i += 2) line.push(Json::list(std::vector<int>{path[i] % n, path[i] / n}));
    line.push(Json::list(std::vector<int>{lx, lz}));
    info["source"] = Json::list(std::vector<int>{path[0] % n, path[0] / n});
    info["rate"] = rate, info["width"] = width, info["exit"] = exit, info["length"] = int(path.size()), info["lakes"] = lakes;
    info["path"] = line;
    ctx.record("hydro.rivers").push(info);
    ctx.touch("terrain.height"), ctx.touch("hydro.depth");
    awake_ = true;
    Json r = stats(ctx);
    r["river"] = info;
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
      if (b.kind == 1 && d[b.k] > .05f && !sea.data[b.k]) sea.data[b.k] = 1, stack.push_back(b.k);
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
        u = .5 * (east_[i] + (x > 0 ? east_[i - 1] : 0)) / depth;
        v = .5 * (south_[i] + (i >= n ? south_[i - n] : 0)) / depth;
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
      for (auto& [k, w] : cells)
        if (w > 0) deposits.emplace_back(k, p.amount * w);
    }
    for (auto& [k, v] : deposits) d[k] += float(v);
    drops_ = std::move(keep);
  }

  // Returns the largest change in depth over the pass.
  double transport(const std::vector<float>& h, std::vector<float>& d, int n, const std::vector<Port>& ps, const std::vector<Border>& bs) {
    const double dt = kStep / 3;
    const int count = n * n;
    for (const auto& p : ps)
      if (p.kind > 0) d[p.k] += float(p.rate * dt);
    std::fill(budget_.begin(), budget_.end(), 0);
    std::fill(delta_.begin(), delta_.end(), 0);
    auto edge = [&](int i, int j, std::vector<float>& field) {
      if (!d[i] && !d[j]) { field[i] = 0; return; }
      double diff = h[i] + d[i] - h[j] - d[j], head = std::fabs(diff), wet = diff > 0 ? d[i] : d[j];
      // Use the exposed column above the sill, not the receiving pool's depth,
      // so a dry downhill front can accelerate off a cliff.
      double speed = std::min(18.0, std::sqrt(2 * g_ * (head + std::min(head * 6, 2.0))));
      double flux = (diff > 0 ? 1 : diff < 0 ? -1 : 0) * std::min(wet * speed, 24 * head);
      double carry = field[i] * diff > 0 ? .38 : 0;
      double q = flux * (1 - carry) + field[i] * carry;
      if (!wet || std::fabs(q) < .000005) q = 0;
      field[i] = float(q);
      budget_[q > 0 ? i : j] += std::fabs(q) * dt;
    };
    for (int i = 0; i < count; ++i) {
      if (i % n != n - 1) edge(i, i + 1, east_);
      else east_[i] = 0;
      if (i < count - n) edge(i, i + n, south_);
      else south_[i] = 0;
    }
    auto transfer = [&](int i, int j, std::vector<float>& field) {
      double q = field[i];
      int from = q > 0 ? i : j;
      double f = std::min(1.0, d[from] / budget_[from]);
      field[i] = float(q * f);
      double amount = q * f * dt;
      delta_[i] -= amount, delta_[j] += amount;
    };
    for (int i = 0; i < count; ++i) {
      if (east_[i]) transfer(i, i + 1, east_);
      if (south_[i]) transfer(i, i + n, south_);
    }
    double peak = 0;
    for (int i = 0; i < count; ++i) {
      d[i] = float(std::max(0.0, d[i] + delta_[i]));
      peak = std::max(peak, std::fabs(delta_[i]));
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
    auto pl = ctx.records.find("planet.state");
    g_ = pl != ctx.records.end() && pl->second.is_object() ? pl->second.num("gravity", 9.81) : 9.81;
    bool feeding = std::any_of(ps.begin(), ps.end(), [](const Port& p) { return p.kind > 0; }) ||
                   std::any_of(bs.begin(), bs.end(), [](const Border& b) { return b.kind == 3; });
    long steps = std::lround(seconds / kStep), done = 0;
    bool gpu_used = false;
    if (ctx.device == "gpu" && steps > 0) {
      try {
        done = run_gpu(ctx, h, d, ps, bs, steps, settle, feeding);
        gpu_used = true;
      } catch (const std::exception& e) {
        if (ctx.gpu_required) throw Error(std::string("hydro gpu failed: ") + e.what());
        ctx.notes.push_back(std::string("hydro gpu path failed, using cpu: ") + e.what());
      }
    }
    if (!gpu_used) {
      for (; done < steps && awake_; ++done) {
        if (!drops_.empty()) fall(h, d.data(), n);
        double peak = 0;
        for (int pass = 0; pass < 3; ++pass) peak = std::max(peak, transport(h, d, n, ps, bs));
        rest_ = !feeding && peak < .00002 && drops_.empty() ? rest_ + 1 : 0;
        if (settle && feeding && peak < .00002 && drops_.empty()) rest_ = 25;  // steady state with sources
        if (rest_ > 24) sleep();
      }
    }
    currents(ctx);
    Json r = stats(ctx);
    r["seconds"] = done * kStep;
    r["settled"] = !awake_;
    r["device"] = gpu_used ? "gpu" : "cpu";
    return r;
  }

  void sleep() {
    awake_ = false;
    rest_ = 0;
    std::fill(east_.begin(), east_.end(), 0.f);
    std::fill(south_.begin(), south_.end(), 0.f);
  }

  long run_gpu(Context& ctx, const std::vector<float>& h, std::vector<float>& d, const std::vector<Port>& ps, const std::vector<Border>& bs, long steps,
               bool settle, bool feeding) {
    const int n = ctx.n, count = n * n;
    if (!program_) {
      std::string err;
      program_ = gpu::compile(kMetal, &err, "hydro");
      if (!program_) throw Error(err);
    }
    size_t bytes = size_t(count) * 4;
    auto hb = gpu::buffer(bytes), db = gpu::buffer(bytes), eb = gpu::buffer(bytes), sb = gpu::buffer(bytes), bb = gpu::buffer(bytes);
    auto pb = gpu::buffer(std::max<size_t>(1, ps.size()) * 16), params = gpu::buffer(32);
    auto cb = gpu::buffer(std::max<size_t>(1, bs.size()) * 16);
    auto* cf = static_cast<float*>(cb->data);
    for (size_t i = 0; i < bs.size(); ++i) cf[i * 4] = float(bs[i].k), cf[i * 4 + 1] = float(bs[i].kind), cf[i * 4 + 2] = float(bs[i].value), cf[i * 4 + 3] = 0;
    std::memcpy(hb->data, h.data(), bytes);
    std::memcpy(db->data, d.data(), bytes);
    std::memcpy(eb->data, east_.data(), bytes);
    std::memcpy(sb->data, south_.data(), bytes);
    auto* pf = static_cast<float*>(pb->data);
    for (size_t i = 0; i < ps.size(); ++i) pf[i * 4] = float(ps[i].k), pf[i * 4 + 1] = float(ps[i].kind), pf[i * 4 + 2] = float(ps[i].rate);
    struct P {
      uint32_t n, count;
      float dt;
      uint32_t ports;
      float g;
      uint32_t cells;
    } p{uint32_t(n), uint32_t(count), float(kStep / 3), uint32_t(ps.size()), float(g_), uint32_t(bs.size())};
    std::memcpy(params->data, &p, sizeof p);
    float* dev = static_cast<float*>(db->data);
    std::vector<float> before(count);
    long done = 0;
    gpu::Batch batch;
    while (done < steps && awake_) {
      // Drops are resolved on the CPU between batches (shared memory).
      long chunk = drops_.empty() ? std::min<long>(40, steps - done) : 1;
      if (!drops_.empty()) fall(h, dev, n);
      std::memcpy(before.data(), dev, bytes);
      for (long s = 0; s < chunk; ++s)
        for (int pass = 0; pass < 3; ++pass) {
          batch.dispatch(*program_, "sources", {db.get(), pb.get(), params.get()}, ps.size());
          batch.dispatch(*program_, "edges", {hb.get(), db.get(), eb.get(), sb.get(), params.get()}, count);
          batch.dispatch(*program_, "budget", {eb.get(), sb.get(), bb.get(), params.get()}, count);
          batch.dispatch(*program_, "scale", {db.get(), bb.get(), eb.get(), sb.get(), params.get()}, count);
          batch.dispatch(*program_, "apply", {db.get(), eb.get(), sb.get(), params.get()}, count);
          batch.dispatch(*program_, "outlets", {db.get(), pb.get(), params.get()}, ps.size());
          if (!bs.empty()) batch.dispatch(*program_, "boundary", {db.get(), hb.get(), cb.get(), params.get()}, bs.size());
        }
      batch.run();
      done += chunk;
      double change = 0;
      for (int i = 0; i < count; ++i) change = std::max<double>(change, std::fabs(dev[i] - before[i]));
      bool still = change < .00002 * chunk * 3 && drops_.empty();
      if (still && (!feeding || settle)) sleep();
    }
    std::memcpy(d.data(), dev, bytes);
    if (awake_) {
      std::memcpy(east_.data(), eb->data, bytes);
      std::memcpy(south_.data(), sb->data, bytes);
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
    awake_ = true;
    Json r = stats(ctx);
    r["filled_cells"] = cells;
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
      if (east_[i]) edge(i, i + 1, east_[i]);
      if (south_[i]) edge(i, i + n, south_[i]);
    }
    Json r = Json::object();
    r["falls"] = falls;
    r["currents"] = currents;
    return r;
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
    r["falling_drops"] = drops_.size();
    r["active"] = awake_;
    return r;
  }
};

}  // namespace
TESSERA_ENGINE(Hydro, "hydro")
}  // namespace tessera
