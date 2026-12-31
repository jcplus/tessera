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
// runs up the shore as part of the flow; the wind sea moves the surface alone.
// hydro.surface holds what takes the surface away from ground plus depth, and
// the kernel puts the three together for drawing, floating and rays.
//
// Water that leaves the ground at a fall (hydro.falls) is worked as particles
// in a box of air about it (spray.cpp) and joins the flow where it lands.
//
// Channels: reads terrain.height and terrain.inflow, writes hydro.depth,
// hydro.spring and hydro.foam. The transport runs on the CPU or, with device gpu, as Metal or
// Vulkan compute.
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <queue>

#include "coastal.hpp"
#include "ripples.hpp"
#include "deep.hpp"
#include "sea.hpp"
#include "spray.hpp"
#include "surf.hpp"
#include "tessera/kernel.hpp"

namespace tessera {
namespace {

constexpr double kStep = 1.0 / 40;  // 40 Hz; each step takes as many passes as the waves need
constexpr int kWatch = 5;           // steps between looks at the fastest wave
constexpr double kStill = 6e-5;     // metres of change in a step below which water counts as at rest
constexpr int kRows = 12;           // so few rows of cells are not worth a thread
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
                   float in, float out, float left, float right, float from_left, float to_right, float rough, float wall, float ease, constant P& p) {
  float zi = hi + di, zj = hj + dj, deep = max(zi, zj) - max(max(hi, hj), wall);
  if (deep < 0.0001f) return 0;
  float mean = max(0.5f * (di + dj), 0.001f), most = 0.90f / p.dt, bed = hj - hi;
  float u0 = u;
  if (dj < 0.18f && zi > zj && before > u0) u0 = mix(u0, before, 1.0f - dj / 0.18f);
  if (di < 0.18f && zj > zi && after < u0) u0 = mix(u0, after, 1.0f - di / 0.18f);
  float adv_in = min(max(in, 0.0f) / mean, most);
  if (u0 > before) adv_in = min(adv_in, max(u0, 0.0f));
  float adv_out = max(min(out, 0.0f) / mean, -most);
  if (u0 < after) adv_out = max(adv_out, min(u0, 0.0f));
  float carried = adv_in * (u0 - before) + adv_out * (after - u0)
                + min(max(from_left, 0.0f) / mean, most) * (u0 - left) + max(min(to_right, 0.0f) / mean, -most) * (right - u0);
  float v = u0 - p.dt * (carried + p.g * (max(zj, wall) - max(zi, wall) + ease) / sqrt(1 + bed * bed));
  float drag = p.dt * p.g * rough * rough / pow(max(deep, 0.001f), 4.0f / 3.0f);
  v = 2 * v / (1 + sqrt(1 + 4 * drag * fabs(v)));
  v /= 1 + p.dt * 0.3f / (1 + 0.25f * deep * deep) * max(0.0f, 1 - fabs(v) / 0.1f);
  return fabs(v) < 0.00001f ? 0 : clamp(v, -p.cap, p.cap);
}
kernel void momentum(device const float* h [[buffer(0)]], device const float* d [[buffer(1)]],
                     device const float2* v [[buffer(2)]], device const float2* q [[buffer(3)]],
                     device float2* next [[buffer(4)]], constant P& p [[buffer(5)]],
                     device const float* rm [[buffer(6)]], device const float2* wall [[buffer(7)]],
                     device const float4* deep [[buffer(8)]], uint i [[thread_position_in_grid]]) {
  if (i >= p.count) return;
  uint n = p.n, x = i % n, z = i / n;
  bool w = x > 0, a = z > 0, e = x < n - 1, b = z < n - 1;
  float2 o = 0;
  if (e && (d[i] > 0 || d[i + 1] > 0)) {
    uint j = i + 1;
    o.x = speed(h[i], d[i], h[j], d[j], v[i].x, w ? v[i - 1].x : 0, v[j].x,
                0.5f * ((w ? q[i - 1].x : 0) + q[i].x), 0.5f * (q[i].x + q[j].x),
                a ? v[i - n].x : 0, b ? v[i + n].x : 0, a ? 0.5f * (q[i - n].y + q[j - n].y) : 0, 0.5f * (q[i].y + q[j].y),
                0.5f * (rm[i] + rm[j]), wall[i].x, deep[i].x, p);
  }
  if (b && (d[i] > 0 || d[i + n] > 0)) {
    uint j = i + n;
    o.y = speed(h[i], d[i], h[j], d[j], v[i].y, a ? v[i - n].y : 0, v[j].y,
                0.5f * ((a ? q[i - n].y : 0) + q[i].y), 0.5f * (q[i].y + q[j].y),
                w ? v[i - 1].y : 0, e ? v[i + 1].y : 0, w ? 0.5f * (q[i - 1].x + q[j - 1].x) : 0, 0.5f * (q[i].x + q[j].x),
                0.5f * (rm[i] + rm[j]), wall[i].y, deep[i].y, p);
  }
  next[i] = o;
}
static float minmod(float a, float b) {
  return (a * b > 0.0f) ? (a > 0.0f ? min(a, b) : max(a, b)) : 0.0f;
}
static float moved(float hi, float di, float hj, float dj, float z_prev, float z_next, float u, float wall) {
  if (u == 0) return 0;
  float zi = hi + di, zj = hj + dj;
  float w = clamp((min(di, dj) - 0.04f) * 25.0f, 0.0f, 1.0f);
  float slope = w > 0.0f ? w * (u > 0 ? minmod(zi - z_prev, zj - zi) : minmod(zj - z_next, zi - zj)) : 0.0f;
  float z_face = u > 0 ? zi + 0.5f * slope : zj + 0.5f * slope;
  return u * max(0.0f, z_face - max(max(hi, hj), wall));
}
kernel void flow(device const float* h [[buffer(0)]], device const float* d [[buffer(1)]],
                 device const float2* next [[buffer(2)]], device float2* v [[buffer(3)]],
                 device float2* q [[buffer(4)]], constant P& p [[buffer(5)]],
                 device const float2* wall [[buffer(6)]], device const float4* deep [[buffer(7)]], uint i [[thread_position_in_grid]]) {
  if (i >= p.count) return;
  uint n = p.n, x = i % n, z = i / n;
  float2 u = next[i];
  v[i] = u;
  float qx = u.x == 0 ? 0 : moved(h[i], d[i], h[i + 1], d[i + 1], x > 0 ? h[i - 1] + d[i - 1] : h[i] + d[i], x + 2 < n ? h[i + 2] + d[i + 2] : h[i + 1] + d[i + 1], u.x, wall[i].x);
  float qy = u.y == 0 ? 0 : moved(h[i], d[i], h[i + n], d[i + n], z > 0 ? h[i - n] + d[i - n] : h[i] + d[i], z + 2 < n ? h[i + 2 * n] + d[i + 2 * n] : h[i + n] + d[i + n], u.y, wall[i].y);
  // The shortest waves over deep water spill and are gone.
  q[i] = float2(qx + deep[i].z, qy + deep[i].w);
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
  if (c.y >= 1 && c.y < 2) {
    uint x = k % p.n, z = k / p.n, in = k + (x == 0) - (x == p.n - 1) + ((z == 0) - (z == p.n - 1)) * p.n;
    float off = h[k] + d[k] - (c.w > 0 ? c.z + (max(h[in] + d[in], h[k]) - c.z) * c.w : c.z), pull = (2 - c.y) * sqrt(p.g * max(max(d[k], c.z - h[k]), 0.0f)) * p.dt; d[k] = max(0.0f, d[k] - off * pull / (1 + pull));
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
    d["summary"] = "Shallow-water flow with momentum and bed friction: rivers from beyond the map, springs, pouring, outlets; the border is open. Swell that breaks on the shore, steep fronts whose crests curl over, foam, hulls that press the water aside, and a wind sea on open water. Realtime ticks or baked to rest.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "terrain.cover", "terrain.inflow", "terrain.rivers", "stone.instances", "stone.face", "settlement.solid", "settlement.roof", "weather.state", "weather.rain", "planet.state", "physics.hull", "physics.splash", "physics.poses", "physics.bodies", "sand.depth (display only)"});
    declare(d, R"J({
      "hydro.depth":{"kind":"channel","for":"engines","holds":["depth of water over the ground, m; its surface is terrain.height plus this"],"range":[0,null],
        "when":"every tick while water moves"},
      "hydro.current":{"kind":"channel","for":"engines","holds":["speed along x, m/s","speed along z, m/s"],"when":"with hydro.depth"},
      "hydro.sea":{"kind":"channel","for":"engines","holds":["1 where the water joins an open sea border, else 0"],"range":[0,1],"when":"with hydro.depth"},
      "hydro.wetness":{"kind":"channel","for":"engines","holds":["1 under water, less with distance and rise along the banks; on ground the water has left, at least how full its pores are"],"range":[0,1],"when":"with hydro.depth"},
      "hydro.shore":{"kind":"channel","for":"engines","holds":["film of water that still shines on ground just left, 1 under water","how full the pores of the uppermost grains are","foam left lying, 1 covers the ground"],"range":[0,1],
        "when":"while water moves and until the film and the foam are gone"},
      "hydro.edges":{"kind":"list","for":"engines","holds":{"side":"north (z=0) | south | west (x=0) | east","kind":"outflow | sea | lake | inflow | wall",
        "from":"first cell along the side","to":"last cell","level?":"height of the water beyond, m","rate?":"m3/s that comes in"},"when":"hydro.edge and hydro.rivers"},
      "hydro.foam":{"kind":"channel","for":"engines","holds":["foam on the surface, 1 covers it, more lies thick","air mixed into the water below"],"range":[0,null],
        "when":"with hydro.depth"},
      "hydro.surface":{"kind":"channel","for":"engines","holds":["shift of the surface along x, m","up, m, from terrain.height plus hydro.depth","along z, m","white of whitecaps, 0..1"],
        "when":"with hydro.depth and with the wind; only while something shifts it: crests that go over, the wind sea, hulls, over which it closes"},
      "hydro.still":{"kind":"channel","for":"host","holds":["height of the water at rest, m, carried on past its rim, where it sinks below the bed; -1e6 where there is none near"],"when":"twice a second while hydro.ripples is on"},
      "hydro.ripples":{"kind":"table","for":"host","holds":["shift of the surface up, m","depth of the water at rest, m"],"when":"each tick while hydro.ripples is on, x running fastest"},
      "hydro.window":{"kind":"table","for":"host","holds":["least x of hydro.ripples, m","least z, m","size of its cells, m","cells to a side"],"when":"with hydro.ripples"},
      "hydro.drops":{"kind":"table","for":"host","holds":["x, m","y, m","z, m","speed along x, m/s","up, m/s","along z, m/s","radius, m"],"when":"with hydro.ripples; the drops in the air"},
      "hydro.gleam":{"kind":"table","for":"host","holds":["sunlight that the waves of the cell gather on the bed, 1 under flat water; it falls where the sun through flat water would","foam, 1 covers the cell"],"range":[0,null],"when":"with hydro.ripples, cell by cell"},
      "hydro.film":{"kind":"table","for":"host","holds":["x of a sheet of water in the air, m","y, m","z, m","normal along x","up","along z","what is left of its strength; torn where it is 0 or less"],
        "when":"with hydro.ripples; at most 6 sheets of 17 rows of 192, a row closed to a ring, the lip first"},
      "hydro.breakers":{"kind":"rows","for":"host","holds":["x of a lip that goes over, m","y, m","z, m","speed along x, m/s","up, m/s","along z, m/s","water it throws, m3/s"],
        "when":"with hydro.surface; only while waves break"},
      "hydro.washes":{"kind":"list","for":"engines","holds":{"body":"id in physics.bodies","x":"middle of the water on top of it, m","z":"m","volume":"m3 that stand over its deck; water beside a leaning side is not counted","depth":"the most, m"},
        "when":"with hydro.surface; only while water stands over a hull"},
      "hydro.rivers":{"kind":"list","for":"host","holds":{"source":"[x,z] of its first cell","enters":"side it comes in over, or spring",
        "exit":"side it leaves by, or sea","rate":"m3/s at the mouth","width":"m at the mouth","length":"m","lakes":"lakes on its way",
        "path":"[[x,z],...] downstream"},"when":"hydro.river and hydro.rivers"},
      "hydro.falls":{"kind":"list","for":"internal","holds":{"x":"middle of the lip, m","y":"height of the lip, m","z":"m","direction":"way the water leaves, radians",
        "speed":"m/s","rate":"m3/s","width":"m","viscosity":"m2/s","cell":"m","particles":"at most"},"when":"hydro.fall"},
      "hydro.spring":{"kind":"channel","for":"internal","holds":["water that rises in the cell, m3/s"],"range":[0,null],"when":"hydro.rivers"},
      "hydro.ports":{"kind":"list","for":"internal","holds":{"k":"cell, z * size + x","x":"m","z":"m","kind":"source | outlet","rate":"m3/s"},
        "when":"hydro.port and hydro.river"},
      "hydro.bed":{"kind":"object","for":"internal","holds":{"roughness":"Manning's n of bare ground"},"when":"hydro.bed"},
      "hydro.swell":{"kind":"object","for":"internal","holds":{"height":"crest to trough, m","period":"s","regular":"0 mixed .. 1 even",
        "crossing":"spread of directions, radians","direction?":"way it runs, radians; without it straight in from the sea"},
        "when":"hydro.swell"}})J", {"terrain.height (river beds)"});
    d["presents"] = true;
    d["gpu"] = "Metal or Vulkan compute for transport and falling water";
    Json& o = d["ops"];
    o["solver"] = op_spec("Inspect or select the transport solver. The default follows the shallow-water laws with dispersion; the learned flux model is an alternative.",
                           Json::parse(R"({"kind":"default|native|coastal, omit to inspect","layers":"with coastal, three {i,o,w,b} layers of widths 18, 28, 28, 6; input-major weights; without them the model packaged in a local build"})"));
    o["reset"] = op_spec("Remove all water, ports, springs, edges and falling drops.", Json());
    o["pour"] = op_spec("Drop a volume from above a point; it lands and flows.", Json::parse(R"({"x":"metres","z":"metres","amount":"cubic metres, default 4","height":"metres above the surface, default 10"})"));
    o["rain"] = op_spec("Add an even depth everywhere under the open sky.", Json::parse(R"({"depth":"metres, default 0.05"})"));
    o["fill"] = op_spec("Fill every cell below a level that is connected to a point. A lake that reaches the border goes on outside at the same level.", Json::parse(R"({"x":"metres","z":"metres","level":"water surface height","rivers":"true instead: the beds of terrain.river and their old loops, each to its own height; hydro.river then keeps them running"})"));
    o["port"] = op_spec("Place, change or remove a source or outlet (max 64).", Json::parse(R"({"x":"metres","z":"metres","kind":"source|outlet|none","rate":"cubic metres per second, 0.1..1000"})"));
    o["edge"] = op_spec("What lies beyond a part of the map border. By default water runs on out of the map (outflow). The sea and a lake hold their level, give or take water and go on along the border wherever the ground lies lower; a river comes in; a wall stops everything.",
                        Json::parse(R"({"side":"north (z=0)|south (z=max)|west (x=0)|east (x=max)|all","kind":"outflow|sea|lake|inflow|wall","from":"metres along the side, default 0","to":"metres along the side, default the whole side","rate":"inflow, cubic metres per second, 0.1..1000","level":"surface height; a lake needs one, the sea defaults to planet.state sea_level with tide, else 0"})"));
    o["river"] = op_spec("One river: follows the land downhill to the map edge or the sea, carves its bed and fills the lakes on its way. Started on the border it comes in from outside, elsewhere it rises from a spring.",
                         Json::parse(R"({"x":"start, metres","z":"start, metres","rate":"cubic metres per second, 0.1..1000, default 5","width":"half width of the bed, 0.5..30, default by rate","depth":"bed depth, 0..10, default by rate and slope","lakes":"fill the hollows on the way, default true"})"));
    o["rivers"] = op_spec("The rivers the land itself calls for: every valley that drains enough land gets water by its share, rivers from beyond the map (terrain.inflow) come in over the border, and all leave at the edge or in the sea. Replaces earlier springs and inflows.",
                          Json::parse(R"({"rate":"cubic metres per second of the largest river, 0.1..1000, default by the land it drains","min_rate":"smallest stream drawn, default a 25th of rate","carve":"cut beds that fit the water, default true","lakes":"fill the hollows on the way, default true"})"));
    o["ripples"] = op_spec("Work out shallow water finely about a place or a body: whoever walks through it raises waves by every step that run over the true depth and turn back at the rim, and throws up drops. What falls in raises a crown whose sheet spreads, thins and tears into drops, and leaves foam; the waves gather sunlight on the bed. The rim follows the small unevenness of the ground and not the grid. One window at a time; set anew it starts calm.",
                           Json::parse(R"({"follow":"body of physics.poses to stay with","x":"middle, metres; required without follow","z":"metres","size":"metres to a side, 2..64, default 14","cell":"metres, 0.03..0.5, default 0.08; at most 512 to a side","shore_spray":"boolean; emit hydro.drops at rising waves striking dry edges, default false","shore_foam_gain":"foam and aeration from each shore impact, 0..4, default 1; does not change the waves or airborne drops","remove":"true to stop"})"));
    o["bed"] = op_spec("Roughness of the bed, Manning's n: about 0.03 for a clean stream, 0.1 for dense growth, 0 for none.", Json::parse(R"({"roughness":"0..0.3, default 0.035"})"));
    o["swell"] = op_spec("Swell that comes in over the sea border, steepens over the shallows, breaks and runs up the shore: a long groundswell crossed by a weaker, shorter one, so that waves come in sets. Baking to rest leaves it out.",
                         Json::parse(R"({"height":"significant height at the border, metres, 0..6; 0 for a calm sea","period":"seconds between crests, 4..25, default 8","direction":"way the waves travel, radians in map axes, default straight in over the sea border","regular":"share of the energy in the groundswell, 0.5..1, default 0.9","crossing":"angle between the two, radians, 0..1.2, default 0.785"})"));
    o["fall"] = op_spec("Water that leaves a lip as a sheet, falls, breaks up and splashes as particles in a box of air about it, and joins the flow where it comes to rest or sinks into it (at most 4). Baking to rest leaves it out.",
                        Json::parse(R"({"x":"middle of the lip, metres","z":"metres","height":"lip over the ground there, metres, 0..100, default 6","y":"height of the lip instead, metres","direction":"way the water leaves, radians in map axes, default 0","speed":"m/s over the lip, 0..30, default 2","rate":"cubic metres per second, 0.01..100, default 2; 0 removes the fall nearest the point","width":"metres across, 0.1..30, default 2","viscosity":"m2/s, 0..1, default 1e-6 (water); about 0.4 for lava","cell":"metres, 0.05..1, default 0.15","particles":"at most, 1000..4194304, default 262144"})"));
    o["drain"] = op_spec("Empty the connected body of water at a point.", Json::parse(R"({"x":"metres","z":"metres"})"));
    o["simulate"] = op_spec("Advance time; bake until the water is at rest or for a fixed time.", Json::parse(R"({"seconds":"default 10","until":"time|settled; default time","max_seconds":"cap for settled, default 600"})"));
    o["surface"] = op_spec("Bring hydro.surface up to the present and tell how rough it is.", Json());
    o["features"] = op_spec("Waterfalls and surface currents for effects.", Json::parse(R"({"min_rate":"default 0.035"})"));
    o["stats"] = op_spec("Volume, wet area, deepest point, ports, activity, and the water coming in and going out per second.", Json());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    prepare(ctx);
    const int n = ctx.n;
    auto& d = ctx.channel("hydro.depth").data;
    if (op == "solver") {
      if (a.has("kind")) {
        const std::string kind = a.text("kind", "");
        std::unique_ptr<hydro::Coastal> next;
        if (kind == "coastal") {
          next = learned(a.get("layers"));
        } else if (kind != "native" && kind != "default") throw Error("hydro solver kind must be default, native or coastal");
        momentum(ctx, true);
        coastal_ = std::move(next);
        solver_mode_ = kind;
        rest_ = 0;
        awake_ = true;
        currents(ctx);
      }
      Json r = Json::object();
      r["kind"] = coastal_ ? "coastal" : "native";
      r["device"] = ctx.device;
      r["selection"] = solver_mode_;
      return r;
    }
    if (op == "reset") {
      ripples_.clear(ctx);
      std::fill(d.begin(), d.end(), 0.f);
      ctx.records["hydro.ports"] = Json::array();
      ctx.records["hydro.edges"] = Json::array();
      ctx.records["hydro.rivers"] = Json::array();
      ctx.records.erase("hydro.swell");
      ctx.records.erase("hydro.falls");
      sprays_.clear(), falls_seen_.clear();
      ctx.channels.erase("hydro.spring"), ctx.channels.erase("hydro.foam"), ctx.channels.erase("hydro.shore"), ctx.channels.erase("hydro.surface");
      ctx.records.erase("hydro.breakers"), ctx.records.erase("hydro.washes");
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
      const Channel* roof = ctx.find("settlement.roof");
      for (size_t k = 0; k < d.size(); ++k)
        if (!roof || !(roof->data[k] > 0)) d[k] += float(depth);
      awake_ = true;
      return stats(ctx);
    }
    if (op == "fill") return a.flag("rivers", false) ? fill_beds(ctx) : fill(ctx, a);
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
    if (op == "ripples") {
      if (a.flag("remove", false)) {
        ripples_.clear(ctx);
        Json r = Json::object();
        r["removed"] = true;
        return r;
      }
      return ripples_.set(ctx, a);
    }
    if (op == "drain") {
      const std::vector<Pair> walls = barriers(ctx);
      const Channel* ground = ctx.find("terrain.height");
      std::vector<int> stack = {ctx.index(a.num("x", n / 2.0), a.num("z", n / 2.0))};
      while (!stack.empty()) {
        const int i = stack.back(), x = i % n;
        stack.pop_back();
        if (!d[i]) continue;
        const float level = (ground ? ground->data[size_t(i)] : 0) + d[i];
        d[i] = 0;
        if (x > 0 && d[i - 1] > 1e-4f && walls[size_t(i - 1)].x < level) stack.push_back(i - 1);
        if (x < n - 1 && d[i + 1] > 1e-4f && walls[size_t(i)].x < level) stack.push_back(i + 1);
        if (i >= n && d[i - n] > 1e-4f && walls[size_t(i - n)].z < level) stack.push_back(i - n);
        if (i < n * n - n && d[i + n] > 1e-4f && walls[size_t(i)].z < level) stack.push_back(i + n);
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
    if (op == "surface") {
      surface(ctx);
      Json r = Json::object();
      const Channel* s = ctx.find("hydro.surface");
      double up = 0, down = 0;
      if (s)
        for (size_t k = 1; k < s->data.size(); k += 4) up = std::max<double>(up, s->data[k]), down = std::min<double>(down, s->data[k]);
      r["highest"] = up, r["lowest"] = down, r["breakers"] = ctx.records.count("hydro.breakers") ? ctx.records.at("hydro.breakers").size() : size_t(0);
      return r;
    }
    if (op == "features") return features(ctx, a.num("min_rate", .035));
    if (op == "stats") return stats(ctx);
    throw Error("hydro has no op '" + op + "'");
  }

  hydro::Ripples ripples_;
  bool tick(Context& ctx, double dt) override {
    const bool on = flow(ctx, dt);
    ripples_.step(ctx, dt);
    return on || ripples_.on();
  }
  bool flow(Context& ctx, double dt) {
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
    if (std::as_const(ctx).record("physics.splash").size()) prepare(ctx), awake_ |= splash(ctx);
    if (!awake_) awake_ = pressed(ctx) != hull_ || solid(ctx) != walls_;  // a hull has moved, come or gone; walls went up or down
    if (!awake_) {
      dry(ctx, dt);
      surface(ctx);
      return false;
    }
    prepare(ctx);
    clock_ += std::min(dt, .25);
    int steps = int(clock_ / kStep);
    clock_ -= steps * kStep;
    if (steps) run(ctx, steps * kStep, false, false), falling(ctx, steps * kStep);
    surface(ctx);
    return awake_;
  }

  void present(Context& ctx, Scene& scene) override {
    const Channel* dc = ctx.find("hydro.depth");
    if (!dc) return;
    for (size_t i = 0; i < sprays_.size(); ++i) sprays_[i]->draw(scene, "water.fall" + std::to_string(i));
    ripples_.draw(scene);
    const int n = ctx.n;
    const auto& d = dc->data;
    const Channel* hc = ctx.find("terrain.height");
    std::vector<float> zero;
    if (!hc) zero.assign(d.size(), 0.f);
    const auto& h = hc ? hc->data : zero;
    surface(ctx);
    if (const Channel* shore = ctx.find("hydro.shore"); shore && scene.wants("water.suds")) {
      Mesh suds;
      suds.name = "water.suds";
      hydro::lace(suds, n, h.data(), *shore, d.data(), scene.has_eye ? scene.eye : nullptr);
      if (!suds.indices.empty()) scene.add(std::move(suds));
    }
    if (!scene.wants("water")) return;
    const WaterSurface top = water_surface(ctx);
    if (!top.any()) return;
    const Channel *foam = ctx.find("hydro.foam"), *lay = ctx.find("hydro.surface"), *cover = ctx.find("terrain.cover"), *sand = ctx.find("sand.depth");
    Mesh m;
    m.name = "water";
    m.double_sided = true;
    std::vector<int> remap(d.size(), -1);
    auto vertex = [&](int i) {
      if (remap[i] >= 0) return uint32_t(remap[i]);
      const V3 at = top.sheet.point(i % n, i / n);
      const double level = h[i] + d[i];
      const double dp = std::max(0.0, level - h[i]);
      // Beer-Lambert spectral absorption over the submerged bed colour:
      // shallow water reveals sandy/rocky/painted beds, deepening smoothly to blue.
      double bed_c[3] = {.40, .42, .37};
      if (sand && sand->data[size_t(i)] > .02f) {
        const double sf = clamp(sand->data[size_t(i)] / .15, 0.0, 1.0);
        bed_c[0] += (.82 - bed_c[0]) * sf, bed_c[1] += (.71 - bed_c[1]) * sf, bed_c[2] += (.49 - bed_c[2]) * sf;
      } else if (cover && cover->comps >= 4) {
        const float* cv = &cover->data[size_t(i) * size_t(cover->comps)];
        const double a = clamp(double(cv[3]), 0.0, 1.0);
        bed_c[0] += (cv[0] - bed_c[0]) * a, bed_c[1] += (cv[1] - bed_c[1]) * a, bed_c[2] += (cv[2] - bed_c[2]) * a;
      }
      const double soaked = 1 - .32 * std::exp(-dp / .3);  // as dark at the edge as the wet ground beside it
      for (double& v : bed_c) v *= soaked;
      const double deep_c[3] = {.055, .445, .655}, absorb[3] = {1.45, .55, .28};
      double c[3];
      for (int ch = 0; ch < 3; ++ch) {
        const double tr = std::exp(-dp * absorb[ch]);
        c[ch] = bed_c[ch] * tr + deep_c[ch] * (1.0 - tr);
      }
      double white = lay ? lay->cell(i)[3] : 0;
      if (foam && foam->comps == 2) {
        const float* f = foam->cell(i);
        for (double& v : c) v += (.80 - v) * .6 * clamp(f[1], 0, 1);  // air in the water makes it milky
        white = std::max(white, clamp(f[0], 0, 1));
      }
      for (double& v : c) v += (.97 - v) * white;
      m.film.push_back(float(kOpenWater - .45 * white));
      remap[i] = int(m.positions.size() / 3);
      m.ids.push_back(uint32_t(i));
      m.positions.insert(m.positions.end(), {float(at.x), float(at.y), float(at.z)});
      for (double v : c) m.colors.push_back(float(std::pow(v, 2.2)));
      return uint32_t(remap[i]);
    };
    for (int z = 0, k = 0; z + 1 < n; ++z)
      for (int x = 0; x + 1 < n; ++x, ++k) {
        const int a = z * n + x, b = a + 1, c = a + n, e = c + 1;
        if (top.sheet.drawn[size_t(k)] & 1) m.indices.insert(m.indices.end(), {vertex(a), vertex(c), vertex(b)});
        if (top.sheet.drawn[size_t(k)] & 2) m.indices.insert(m.indices.end(), {vertex(b), vertex(c), vertex(e)});
      }
    if (m.indices.empty()) return;
    m.compute_normals();
    hydro::part(m, afloat(ctx, 1));
    if (!m.indices.empty()) scene.add(std::move(m));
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
    if (deep_.on()) s["easing"] = Json::list(deep_.state());
    if (ripples_.on()) s["ripples"] = ripples_.save();
    if (solver_mode_ != "default") s["solver_mode"] = solver_mode_;
    if (coastal_) s["coastal"] = coastal_->save(!packaged_);
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    const Json& state = s.get("coastal");
    const bool custom = !state.get("layers").is_null();
    const std::string mode = s.text("solver_mode", custom ? "coastal" : "default");
    std::unique_ptr<hydro::Coastal> next;
    if (mode == "coastal")
      next = learned(state.get("layers"));
    else if (mode != "native" && mode != "default")
      throw Error("invalid hydro solver selection");
    if (next && !state.is_null())
      next->load(state.get("momentum"), size_t(ctx.n) * ctx.n);
    awake_ = s.flag("awake", false);
    sea_time_ = s.num("sea_time", 0);
    ripples_.load(ctx, s.get("ripples"));
    drops_.clear();
    for (const auto& p : s.get("drops").items()) drops_.push_back({p[0].number(), p[1].number(), p[2].number(), p[3].number(), p[4].number()});
    momentum(ctx, true);
    coastal_ = std::move(next);
    solver_mode_ = mode;
    if (const Json& e = s.get("easing"); e.size() == speed_.size() * 6) {
      const auto& d = ctx.channel("hydro.depth").data;
      std::vector<float> state;
      for (const Json& v : e.items()) state.push_back(float(v.number()));
      if (deep_.plan(ctx.n, *std::max_element(d.begin(), d.end()))) deep_.state(state);
    }
    hull_ = pressed(ctx), walls_ = solid(ctx);
    const auto& e = s.get("motion").items();
    if (e.size() != speed_.size() * 4) return;
    size_t i = 0;
    for (auto* list : {&speed_, &flow_})
      for (Pair& v : *list) v.x = float(e[i].number()), v.z = float(e[i + 1].number()), i += 2;
    if (coastal_ && state.is_null()) {
      const Channel* d = ctx.find("hydro.depth");
      const auto pl = ctx.records.find("planet.state");
      const float gravity = pl != ctx.records.end() ? float(pl->second.num("gravity", 9.81)) : 9.81f;
      if (d && d->data.size() == speed_.size())
        coastal_->seed(ctx.n, gravity, d->data, speed_);
    }
  }

 private:
  hydro::Deep deep_;
  // The learned flux model: with layers of its own, or the one a local build carries.
  std::unique_ptr<hydro::Coastal> learned(const Json& layers) {
    auto next = layers.is_null() ? hydro::Coastal::make_default() : std::make_unique<hydro::Coastal>(layers);
    if (!next) throw Error("this build carries no learned flux model; pass its layers");
    packaged_ = layers.is_null();
    return next;
  }
  std::unique_ptr<hydro::Coastal> coastal_;
  bool packaged_ = false;  // coastal_ came with the build, so a save need not hold it
  std::string solver_mode_ = "default";
  std::vector<Pair> speed_, flow_;  // velocity, discharge per metre of edge
  // Both parts by themselves, as whole rows are worked.
  struct Apart {
    std::vector<float> x, z;
    void take(const std::vector<Pair>& from) {
      x.resize(from.size()), z.resize(from.size());
      float *a = x.data(), *b = z.data();
      const Pair* p = from.data();
      ALL_AT_ONCE for (size_t i = 0; i < from.size(); ++i) a[i] = p[i].x, b[i] = p[i].z;
    }
    void give(std::vector<Pair>& to) const {
      const float *a = x.data(), *b = z.data();
      Pair* p = to.data();
      ALL_AT_ONCE for (size_t i = 0; i < to.size(); ++i) p[i].x = a[i], p[i].z = b[i];
    }
  };
  Apart speeds_, flows_, nexts_, stops_;  // speed_, flow_, what comes next and the walls, while they are worked on
  Apart lie_;                   // see lay()
  std::vector<float> lie_of_;  // the bed it was worked out for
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
    if (clear || speed_.size() != cells) {
      speed_.assign(cells, {});
      flow_ = speed_;
      deep_.clear();
      if (coastal_) coastal_->clear();
    }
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
    double pace = 1;   // speed of the waves it lets out against that of long ones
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
  // The border as it was laid out last, as long as the ground and the settings it comes from stay.
  struct Laid {
    std::vector<float> ground;
    std::string from;
    std::vector<Border> cells;
    uint64_t times = 0;
  } laid_out_;
  const std::vector<Border>& border(Context& ctx) {
    const int n = ctx.n, reach = std::min(6, n - 1);
    const auto& h = ctx.channel("terrain.height").data;
    std::vector<float> ground;
    ground.reserve(size_t(n) * 8);
    for (int side = 0; side < 4; ++side)
      for (int t = 0; t < n; ++t)
        for (int in : {0, reach}) ground.push_back(h[size_t(side == 0 ? in * n + t : side == 1 ? (n - 1 - in) * n + t : side == 2 ? t * n + in : t * n + n - 1 - in)]);
    auto pl = ctx.records.find("planet.state");
    const double sea = pl != ctx.records.end() && pl->second.is_object() ? pl->second.num("sea_level", 0) : 0;
    std::string from = ctx.record("hydro.edges").dump() + " " + std::to_string(rough_) + " " + std::to_string(sea);
    if (!laid_out_.times || ground != laid_out_.ground || from != laid_out_.from) {
      laid_out_.cells = lay_border(ctx, sea);
      laid_out_.ground = std::move(ground), laid_out_.from = std::move(from), ++laid_out_.times;
    }
    return laid_out_.cells;
  }
  std::vector<Border> lay_border(Context& ctx, double sea) {
    const int n = ctx.n;
    const auto& h = ctx.channel("terrain.height").data;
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
    hydro::Swell::Front front;
    void move(std::vector<Border>& bs, double t) {
      const double grown = eased(t / (2 * period));
      const std::vector<double>& drive = front.drive(t);
      for (size_t i = 0; i < cells.size(); ++i) bs[cells[i].at].value = cells[i].still + grown * cells[i].share * drive[i];
    }
  };
  // The swell with the border that it comes in over, kept like the border.
  struct Rolls {
    uint64_t border = 0;
    std::string from;
    Surge surge;
    std::vector<Border> cells;
  } rolls_;
  Surge& surge(Context& ctx, std::vector<Border>& bs) {
    auto it = ctx.records.find("hydro.swell");
    std::string from = (it == ctx.records.end() ? "" : it->second.dump()) + " " + std::to_string(g_);
    if (rolls_.border != laid_out_.times || rolls_.from != from) {
      rolls_.surge = roll(ctx, bs);
      rolls_.cells = bs, rolls_.border = laid_out_.times, rolls_.from = std::move(from);
    }
    bs = rolls_.cells;
    return rolls_.surge;
  }
  Surge roll(Context& ctx, std::vector<Border>& bs) {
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
      bs[i].along = out.swell.along(nx, nz), bs[i].pace = out.swell.pace();
      out.cells.push_back({i, bs[i].value, nx, nz, share});
      out.front.add(out.swell, bs[i].k % n, bs[i].k / n, nx, nz);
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
        double off = h[b.k] + before - held, pull = std::sqrt(g_ * std::max<double>({before, b.value - h[b.k], 0})) * b.pace * dt;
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
    write_wetness(ctx, ctx.channel("terrain.height").data, ctx.channel("hydro.depth").data);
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
  // `lie` is 1 on level ground and less the steeper the bed runs along the edge.
  INLINE_ALWAYS float edge_speed(float hi, float di, float hj, float dj, float u, float before, float after, float in, float out, float left, float right,
                   float from_left, float to_right, float rough, float wall, float ease, float lie, float dt, float cap, float g) {
    float zi = hi + di, zj = hj + dj, deep = std::max(zi, zj) - std::max({hi, hj, wall});
    const float each = 1 / std::max(.5f * (di + dj), .001f), most = .90f / dt;
    constexpr float kShare = 1 / .18f;
    float u0 = u;
    u0 += ((dj < .18f) & (zi > zj) & (before > u0)) ? (before - u0) * (1.f - dj * kShare) : 0.f;
    u0 += ((di < .18f) & (zj > zi) & (after < u0)) ? (after - u0) * (1.f - di * kShare) : 0.f;
    float adv_in = std::min(std::max(in, 0.f) * each, most);
    adv_in = u0 > before ? std::min(adv_in, std::max(u0, 0.f)) : adv_in;
    float adv_out = std::max(std::min(out, 0.f) * each, -most);
    adv_out = u0 < after ? std::max(adv_out, std::min(u0, 0.f)) : adv_out;
    float carried = adv_in * (u0 - before) + adv_out * (after - u0) +
                    std::min(std::max(from_left, 0.f) * each, most) * (u0 - left) + std::max(std::min(to_right, 0.f) * each, -most) * (right - u0);
    float v = u0 - dt * (carried + g * (std::max(zj, wall) - std::max(zi, wall) + ease) * lie);
    // Manning's law, solved for the new speed.
    const float root = over_cube_root(std::max(deep, .001f)), drag = dt * g * rough * rough * (root * root) * (root * root);
    v = 2 * v / (1 + std::sqrt(1 + 4 * drag * std::fabs(v)));
    // Slow water comes to rest, the sooner the thinner.
    const float thick = 1 + .25f * deep * deep;
    v *= thick / (thick + dt * .3f * std::max(0.f, 1 - std::fabs(v) * 10));
    v = std::max(-cap, std::min(v, cap));
    return ((deep < kThin) | (std::fabs(v) < 1e-5f)) ? 0.f : v;
  }
  // One over the cube root, without a division, so that a whole row can be worked at once.
  INLINE_ALWAYS float over_cube_root(float v) {
    float r = std::bit_cast<float>(0x54a2fa8c - int32_t(float(std::bit_cast<int32_t>(v)) * (1 / 3.f)));
    for (int i = 0; i < 2; ++i) {
      const float off = 1 - v * r * r * r;
      r += r * off * (1 / 3.f + off * (2 / 9.f));
    }
    return r;
  }
  // How the bed lies along the edges to the east and the south; kept while it stays as it is.
  void lay(const std::vector<float>& h, int n) {
    if (lie_of_ == h) return;
    lie_of_ = h, lie_.x.assign(h.size(), 1), lie_.z.assign(h.size(), 1);
    const auto lie = [&](size_t i, size_t j) { return 1 / std::sqrt(1 + (h[j] - h[i]) * (h[j] - h[i])); };
    for (size_t z = 0, i = 0; z < size_t(n); ++z)
      for (size_t x = 0; x < size_t(n); ++x, ++i) {
        if (x + 1 < size_t(n)) lie_.x[i] = lie(i, i + 1);
        if (z + 1 < size_t(n)) lie_.z[i] = lie(i, i + size_t(n));
      }
  }
  INLINE_ALWAYS float minmod(float a, float b) {
    return std::max(0.f, std::min(a, b)) + std::min(0.f, std::max(a, b));
  }
  INLINE_ALWAYS float moved(float hi, float di, float hj, float dj, float z_prev, float z_next, float u, float wall) {
    const float zi = hi + di, zj = hj + dj;
    const float w = std::max(0.f, std::min((std::min(di, dj) - 0.04f) * 25.f, 1.f));
    // Both ways, and then the one it runs: so a whole row can be worked at once.
    const float on = zi + .5f * w * minmod(zi - z_prev, zj - zi), back = zj + .5f * w * minmod(zj - z_next, zi - zj);
    return u * std::max(0.f, (u > 0 ? on : back) - std::max(std::max(hi, hj), wall));
  }

  // Passes per step so that the fastest wave crosses a third of a cell.
  int passes(const float* d, const Pair* v, int count) {
    double fastest = 0;
    deep_.plan(int(std::lround(std::sqrt(double(count)))), *std::max_element(d, d + count));
    for (int i = 0; i < count; ++i)
      if (d[i] > 0) fastest = std::max(fastest, std::max(std::fabs(v[i].x), std::fabs(v[i].z)) + std::sqrt(g_ * d[i]));
    return std::clamp(int(std::ceil(kStep * fastest / .35)), 1, 32);
  }

  // Metres by which large boulders (>= 0.8 m) and overhanging rock faces
  // (stone.face) raise the bed, so that water flows around and over them without
  // a change to terrain.height. Empty where there are none.
  static std::vector<float> rock_lift(const Context& ctx) {
    auto it = ctx.records.find("stone.instances");
    const Channel* face = ctx.find("stone.face");
    const bool has_stones = it != ctx.records.end() && it->second.size() > 0;
    const bool has_face = face && face->comps >= 2 && face->data.size() >= size_t(ctx.n) * ctx.n * size_t(face->comps);
    if (!has_stones && !has_face) return {};
    std::vector<float> lift(size_t(ctx.n) * ctx.n, 0.f);
    bool any = false;
    const int n = ctx.n;
    if (has_stones) {
      for (const auto& s : it->second.items()) {
        const double sz = s.size() > 3 ? s[3].number() : 0;
        if (sz < .8) continue;
        const double cx = s[1].number(), cz = s[2].number(), r = sz * .5;
        const int x0 = std::max(0, int(std::floor(cx - r))), x1 = std::min(n - 1, int(std::ceil(cx + r)));
        const int z0 = std::max(0, int(std::floor(cz - r))), z1 = std::min(n - 1, int(std::ceil(cz + r)));
        for (int z = z0; z <= z1; ++z)
          for (int x = x0; x <= x1; ++x) {
            const double dist = std::hypot(x - cx, z - cz);
            if (dist >= r) continue;
            const float dome = float(std::sqrt(std::max(0.0, 1.0 - (dist / r) * (dist / r))) * sz * .55);
            const size_t k = size_t(z) * size_t(n) + size_t(x);
            if (dome >= kLeastLift) lift[k] = std::max(lift[k], dome), any = true;
          }
      }
    }
    if (has_face) {
      for (size_t k = 0; k < lift.size(); ++k) {
        const float rel = face->data[k * size_t(face->comps)];
        if (rel * .65f >= kLeastLift) lift[k] = std::max(lift[k], rel * .65f), any = true;
      }
    }
    return any ? lift : std::vector<float>();
  }

  // hydro.depth reaches from terrain.height to the surface, rock under water
  // included, so that ground + depth is the surface for every reader. The flow
  // works on the water above the rock alone. A film that wets rock standing out
  // of the water is kept as it is; as every lift exceeds a film, each depth can
  // be told apart and turned back.
  static constexpr float kFilm = .05f, kLeastLift = .15f;
  static float above_rock(float depth, float lift) { return lift > 0 && depth > lift ? depth - lift : depth; }
  static float to_ground(float water, float lift) { return lift > 0 && water >= kFilm ? water + lift : water; }

  // The height below which no water passes from a cell to the ones in the east
  // and the south: the walls of houses, ramparts, the piers of bridges.
  static std::vector<float> solid(const Context& ctx) {
    const Channel* c = ctx.find("settlement.solid");
    return c && c->comps == 2 ? c->data : std::vector<float>();
  }
  static std::vector<Pair> barriers(const Context& ctx) {
    const int n = ctx.n;
    std::vector<Pair> out(size_t(n) * n, Pair{-1e9f, -1e9f});
    const Channel *c = ctx.find("settlement.solid"), *h = ctx.find("terrain.height");
    if (!c || c->comps != 2 || !h) return out;
    for (int k = 0; k < n * n; ++k) {
      const float* up = c->cell(k);
      if (up[0] > 0 && k % n < n - 1) out[size_t(k)].x = std::max(h->data[size_t(k)], h->data[size_t(k) + 1]) + up[0];
      if (up[1] > 0 && k < n * n - n) out[size_t(k)].z = std::max(h->data[size_t(k)], h->data[size_t(k + n)]) + up[1];
    }
    return out;
  }
  // Marks where no wall stands but a hull shoves the water about, under it and
  // around: the steps it makes there break and are no waves, see deep.inl. Taken
  // for waves they would go along with it, tower up astern and push it on.
  static void beside(const std::vector<float>& hull, int n, std::vector<Pair>& walls) {
    constexpr int kAbout = 16, kFade = 16;  // m of it in full and fading; its waves are the same with more
    if (std::none_of(hull.begin(), hull.end(), [](float v) { return v > 0; })) return;
    // How far each cell lies from the nearest of them, at most kFar.
    const int kFar = kAbout + kFade;
    std::vector<int> far(hull.size(), kFar);
    for (size_t k = 0; k < far.size(); ++k) {
      if (hull[k] > 0) far[k] = 0;
      if (k % size_t(n)) far[k] = std::min(far[k], far[k - 1] + 1);
      if (k >= size_t(n)) far[k] = std::min(far[k], far[k - size_t(n)] + 1);
    }
    for (size_t k = far.size(); k-- > 0;) {
      if (k % size_t(n) + 1 < size_t(n)) far[k] = std::min(far[k], far[k + 1] + 1);
      if (k + size_t(n) < far.size()) far[k] = std::min(far[k], far[k + size_t(n)] + 1);
      if (far[k] == kFar) continue;
      const float mark = float(-1e9 * (1 + clamp(double(kFar - far[k]) / kFade, 0, 1)));
      for (float* w : {&walls[k].x, &walls[k].z})
        if (*w < -1e8f) *w = mark;
    }
  }
  std::vector<float> walls_;  // as the flow last found them

  // Per-cell Manning's n from terrain.cover unless an explicit hydro.bed override is set.
  std::vector<float> roughness_map(const Context& ctx) const {
    const size_t count = size_t(ctx.n) * size_t(ctx.n);
    std::vector<float> rm(count, rough_);
    if (ctx.records.count("hydro.bed")) return rm;
    const Channel* cover = ctx.find("terrain.cover");
    if (!cover || cover->comps < 4 || cover->data.size() < count * 4) return rm;
    static constexpr float kRgb[5][3] = {
        {0x98 / 255.f, 0xbf / 255.f, 0x57 / 255.f},  // grass
        {0x86 / 255.f, 0x70 / 255.f, 0x5a / 255.f},  // dirt
        {0xec / 255.f, 0xc7 / 255.f, 0x80 / 255.f},  // sand
        {0x88 / 255.f, 0x83 / 255.f, 0x7b / 255.f},  // rock
        {0xea / 255.f, 0xf5 / 255.f, 0xff / 255.f},  // snow
    };
    static constexpr float kN[5] = {.045f, .030f, .025f, .040f, .025f};
    for (size_t i = 0; i < count; ++i) {
      const float* c = &cover->data[i * 4];
      const float a = std::clamp(c[3], 0.f, 1.f);
      if (a < .05f) continue;
      int best = 0;
      float best_d = 1e9f;
      for (int k = 0; k < 5; ++k) {
        const float dr = c[0] - kRgb[k][0], dg = c[1] - kRgb[k][1], db = c[2] - kRgb[k][2];
        const float d2 = dr * dr + dg * dg + db * db;
        if (d2 < best_d) best_d = d2, best = k;
      }
      rm[i] = rough_ * (1.f - a) + kN[best] * a;
    }
    return rm;
  }

  // Shore wetness channel (0..1): 1 under water, decaying across adjacent banks by distance and rise.
  static void write_wetness(Context& ctx, const std::vector<float>& h, const std::vector<float>& d) {
    const int n = ctx.n;
    const size_t count = size_t(n) * size_t(n);
    auto& w = ctx.channel("hydro.wetness").data;
    w.assign(count, 0.f);
    std::vector<float> surf(count, -1e9f);
    std::vector<int> q;
    q.reserve(count / 8);
    for (size_t i = 0; i < count; ++i)
      if (d[i] > .015f) w[i] = 1.f, surf[i] = h[i] + d[i];
    // It spreads from the shore; amid water there is nothing to wet.
    for (int z = 0, i = 0; z < n; ++z)
      for (int x = 0; x < n; ++x, ++i)
        if (w[size_t(i)] >= 1.f && ((x && w[size_t(i - 1)] < 1.f) || (x < n - 1 && w[size_t(i + 1)] < 1.f) || (z && w[size_t(i - n)] < 1.f) || (z < n - 1 && w[size_t(i + n)] < 1.f))) q.push_back(i);
    static constexpr int dx[4] = {-1, 1, 0, 0}, dz[4] = {0, 0, -1, 1};
    for (size_t head = 0; head < q.size(); ++head) {
      const int k = q[head], x = k % n, z = k / n;
      const float wk = w[size_t(k)], sk = surf[size_t(k)];
      if (wk <= .18f) continue;
      for (int dir = 0; dir < 4; ++dir) {
        const int nx = x + dx[dir], nz = z + dz[dir];
        if (nx < 0 || nz < 0 || nx >= n || nz >= n) continue;
        const size_t nk = size_t(nz) * size_t(n) + size_t(nx);
        const float rise = std::max(0.f, h[nk] - sk);
        const float cand = wk - (.20f + .55f * rise);
        if (cand > w[nk] + 1e-3f) w[nk] = cand, surf[nk] = sk, q.push_back(int(nk));
      }
    }
    if (const Channel* shore = ctx.find("hydro.shore"))
      for (size_t i = 0; i < count; ++i) w[i] = std::max(w[i], shore->data[i * 3 + 1]);
    ctx.touch("hydro.wetness");
  }

  // Returns the largest change in depth over the pass.
  double transport(const std::vector<float>& h, std::vector<float>& d, const std::vector<float>& rm, const std::vector<Pair>& walls, int n, const std::vector<Port>& ps, const std::vector<Border>& bs, float dt) {
    const int count = n * n;
    const float g = float(g_), cap = .34f / dt;
    for (const auto& p : ps)
      if (p.kind > 0) d[p.k] += float(p.rate * dt);
    deep_.solve(h.data(), d.data(), &walls[0].x);
    const float* deep = deep_.on() ? deep_.told() : nullptr;
    // The inside of the map in whole rows, then its rim with what is missing there.
    using At = std::ptrdiff_t;
    const float *vx = speeds_.x.data(), *vz = speeds_.z.data(), *qx = flows_.x.data(), *qz = flows_.z.data(), *wx = stops_.x.data(), *wz = stops_.z.data(), *lx = lie_.x.data(), *lz = lie_.z.data();
    float *nx = nexts_.x.data(), *nz = nexts_.z.data();
    const float *hh = h.data(), *dd = d.data(), *rr = rm.data();
    auto east = [=]<bool Deep>(At i, bool w, bool a, bool b) INLINE_THIS {
      const At j = i + 1, up = a ? n : 0, down = b ? n : 0, back = w ? 1 : 0;
      return edge_speed(hh[i], dd[i], hh[j], dd[j], vx[i], w ? vx[i - back] : 0, vx[j], .5f * ((w ? qx[i - back] : 0) + qx[i]), .5f * (qx[i] + qx[j]),
                        a ? vx[i - up] : 0, b ? vx[i + down] : 0, a ? .5f * (qz[i - up] + qz[j - up]) : 0, .5f * (qz[i] + qz[j]),
                        .5f * (rr[i] + rr[j]), wx[i], Deep ? deep[i * 4] : 0, lx[i], dt, cap, g);
    };
    auto south = [=]<bool Deep>(At i, bool w, bool a, bool e) INLINE_THIS {
      const At j = i + n, up = a ? n : 0, back = w ? 1 : 0, on = e ? 1 : 0;
      return edge_speed(hh[i], dd[i], hh[j], dd[j], vz[i], a ? vz[i - up] : 0, vz[j], .5f * ((a ? qz[i - up] : 0) + qz[i]), .5f * (qz[i] + qz[j]),
                        w ? vz[i - back] : 0, e ? vz[i + on] : 0, w ? .5f * (qx[i - back] + qx[j - back]) : 0, .5f * (qx[i] + qx[j]),
                        .5f * (rr[i] + rr[j]), wz[i], Deep ? deep[i * 4 + 1] : 0, lz[i], dt, cap, g);
    };
    auto rim = [&]<bool Deep>(int x, int z) {
      const At i = At(z) * n + x;
      const bool w = x > 0, a = z > 0, e = x < n - 1, b = z < n - 1;
      nx[i] = e ? east.template operator()<Deep>(i, w, a, b) : 0, nz[i] = b ? south.template operator()<Deep>(i, w, a, e) : 0;
    };
    auto fresh = [&]<bool Deep>(int z0, int z1) {
      for (int z = z0; z < z1; ++z) {
        if (z == 0 || z == n - 1) {
          for (int x = 0; x < n; ++x) rim.template operator()<Deep>(x, z);
          continue;
        }
        const At from = At(z) * n + 1, to = At(z + 1) * n - 1;
        if (std::all_of(dd + from - 1 - n, dd + to + 1 + n, [](float v) { return v <= 0; })) {
          std::fill(nx + from - 1, nx + to + 1, 0.f), std::fill(nz + from - 1, nz + to + 1, 0.f);
          continue;
        }
        ALL_AT_ONCE for (At i = from; i < to; ++i) nx[i] = east.template operator()<Deep>(i, true, true, true);
        ALL_AT_ONCE for (At i = from; i < to; ++i) nz[i] = south.template operator()<Deep>(i, true, true, true);
        rim.template operator()<Deep>(0, z), rim.template operator()<Deep>(n - 1, z);
      }
    };
    share_out(n, kRows, [&](int z0, int z1) { deep ? fresh.template operator()<true>(z0, z1) : fresh.template operator()<false>(z0, z1); });
    speeds_.x.swap(nexts_.x), speeds_.z.swap(nexts_.z);
    // What goes over the edges; near the rim there is no cell farther on to tell the slope by.
    vx = speeds_.x.data(), vz = speeds_.z.data();
    float *ox = flows_.x.data(), *oz = flows_.z.data();
    auto level = [=](At i) INLINE_THIS { return hh[i] + dd[i]; };
    auto row = [&]<bool Deep>(int z) {
      const At from = At(z) * n, up = z > 0 ? n : 0, down = z + 2 < n ? 2 * n : n;
      if (z + 1 < n) {
        ALL_AT_ONCE for (At i = from; i < from + n; ++i)
          oz[i] = moved(hh[i], dd[i], hh[i + n], dd[i + n], level(i - up), level(i + down), vz[i], wz[i]) + (Deep ? deep[i * 4 + 3] : 0);
      } else
        for (At i = from; i < from + n; ++i) oz[i] = Deep ? deep[i * 4 + 3] : 0;
      auto east = [=](At i, At back, At on) INLINE_THIS {
        return moved(hh[i], dd[i], hh[i + 1], dd[i + 1], level(i - back), level(i + on), vx[i], wx[i]) + (Deep ? deep[i * 4 + 2] : 0);
      };
      const At last = from + n - 1;
      ox[from] = east(from, 0, n > 2 ? 2 : 1);
      ALL_AT_ONCE for (At i = from + 1; i < last - 1; ++i) ox[i] = east(i, 1, 2);
      if (n > 2) ox[last - 1] = east(last - 1, 1, 1);
      ox[last] = Deep ? deep[last * 4 + 2] : 0;
    };
    share_out(n, kRows, [&](int z0, int z1) {
      for (int z = z0; z < z1; ++z) deep ? row.template operator()<true>(z) : row.template operator()<false>(z);
    });
    float* to = d.data();
    std::atomic<float> highest{0};
    share_out(n, kRows, [&](int z0, int z1) {
      float peaks[8] = {};
      for (int z = z0; z < z1; ++z) {
        const At from = At(z) * n;
        auto apply = [=](At i, float west, float north) INLINE_THIS {
          const float change = (-ox[i] - oz[i] + west + north) * dt;
          to[i] = std::max(0.f, to[i] + change);
          return std::fabs(change);
        };
        const float* above = z ? oz - n : nullptr;
        peaks[0] = std::max(peaks[0], apply(from, 0, z ? above[from] : 0));
        At i = from + 1;
        for (; i + 8 <= from + n; i += 8)
          ALL_AT_ONCE for (int k = 0; k < 8; ++k) {
            const float change = apply(i + k, ox[i + k - 1], above ? above[i + k] : 0);
            peaks[k] = peaks[k] < change ? change : peaks[k];
          }
        for (; i < from + n; ++i) peaks[0] = std::max(peaks[0], apply(i, ox[i - 1], above ? above[i] : 0));
      }
      const float own = *std::max_element(peaks, peaks + 8);
      for (float was = highest; was < own && !highest.compare_exchange_weak(was, own);) {}
    });
    double peak = highest;
    for (const auto& p : ps)
      if (p.kind < 0) {
        double out = std::min<double>(d[p.k], p.rate * dt);
        d[p.k] -= float(out), peak = std::max(peak, out);
      }
    return std::max(peak, apply_border(h, d, bs, dt));
  }

  Json run(Context& ctx, double seconds, bool settle, bool told = true) {
    const int n = ctx.n;
    const auto& raw_h = ctx.channel("terrain.height").data;
    const std::vector<float> lift = rock_lift(ctx);
    std::vector<float> h = raw_h;
    const std::vector<float> rm = roughness_map(ctx);
    std::vector<Pair> walls = barriers(ctx);
    walls_ = solid(ctx);
    auto& d = ctx.channel("hydro.depth").data;
    for (size_t k = 0; k < lift.size(); ++k) h[k] += lift[k], d[k] = above_rock(d[k], lift[k]);
    // A hull presses the water under it down by its draught. The flow only knows
    // how thick the water is, so that is the same as a bed raised by as much.
    const std::vector<float> hull = pressed(ctx);
    for (size_t k = 0; k < hull.size(); ++k) h[k] += hull[k];
    beside(hull, n, walls);
    auto ps = ports(ctx);
    auto bs = border(ctx);
    Surge none;
    Surge& waves = settle ? none : surge(ctx, bs);
    const bool rolling = waves.swell.on();
    std::vector<hydro::Deep::Gate> gates;
    for (const auto& c : waves.cells) gates.push_back({bs[c.at].k, c.still, c.still - h[bs[c.at].k]});
    deep_.gates(gates, waves.swell.on() ? waves.swell.number() : 0);
    bool feeding = std::any_of(ps.begin(), ps.end(), [](const Port& p) { return p.kind > 0; }) ||
                   std::any_of(bs.begin(), bs.end(), [](const Border& b) { return b.kind == kComesIn; }) || rolling;
    long steps = std::lround(seconds / kStep), done = 0;
    bool gpu_used = false;
    if (!coastal_ && ctx.device == "gpu" && steps > 0) {
      try {
        done = run_gpu(ctx, h, d, rm, walls, ps, bs, waves, steps, settle, feeding);
        gpu_used = true;
      } catch (const std::exception& e) {
        if (ctx.gpu_required) {
          for (size_t k = 0; k < lift.size(); ++k) d[k] = to_ground(d[k], lift[k]);
          throw Error(std::string("hydro gpu failed: ") + e.what());
        }
        ctx.notes.push_back(std::string("hydro gpu path failed, using cpu: ") + e.what());
      }
    }
    if (coastal_) {
      const auto& planet = std::as_const(ctx).record("planet.state");
      coastal_->sea_level(float(planet.num("sea_level", 0)));
      bool device_coast = ctx.device == "gpu";
      auto& foam = ctx.channel("hydro.foam", 2).data;
      pass_ = kStep;
      for (; done < steps && awake_; ++done) {
        if (!drops_.empty())
          fall(h, d.data(), n);
        for (const auto& p : ps)
          if (p.kind > 0)
            d[p.k] += float(p.rate * kStep);
        if (rolling)
          waves.move(bs, sea_time_);
        sea_time_ += kStep;
        double peak = 0;
        if (device_coast) {
          try {
            peak = coastal_->advance_gpu(n, float(g_), float(kStep), h, walls, d, flow_, speed_, foam);
          } catch (const std::exception& e) {
            if (ctx.gpu_required) {
              for (size_t k = 0; k < lift.size(); ++k) d[k] = to_ground(d[k], lift[k]);
              throw Error(std::string("coastal GPU failed: ") + e.what());
            }
            ctx.notes.push_back(std::string("coastal GPU unavailable: ") + e.what());
            device_coast = false;
          }
        }
        if (!device_coast)
          peak = coastal_->advance(n, float(g_), float(kStep), h, walls, d, flow_, speed_, foam);
        gpu_used = device_coast;
        for (const auto& p : ps) {
          if (p.kind >= 0)
            continue;
          const double out = std::min<double>(d[p.k], p.rate * kStep);
          d[p.k] -= float(out);
          peak = std::max(peak, out);
        }
        peak = std::max(peak, apply_border(h, d, bs, kStep));
        const bool still = peak < kStill && drops_.empty();
        rest_ = !feeding && still ? rest_ + 1 : 0;
        if (settle && feeding && still)
          rest_ = 25;
        if (rest_ > 24)
          sleep();
        foam_time_ += kStep;
        if (done % kWatch == kWatch - 1 || done + 1 == steps || !awake_) {
          dry(ctx, foam_time_, h.data(), d.data());
          foam_time_ = 0;
        }
      }
    } else if (!gpu_used) {
      lay(h, n);
      speeds_.take(speed_), flows_.take(flow_), stops_.take(walls), nexts_ = speeds_;
      for (int each = 1; done < steps && awake_; ++done) {
        if (!drops_.empty()) fall(h, d.data(), n);
        if (done % kWatch == 0 || !drops_.empty()) each = passes(d.data(), speed_.data(), n * n);
        pass_ = kStep / each;
        if (rolling) waves.move(bs, sea_time_);
        sea_time_ += kStep;
        double peak = 0;
        for (int pass = 0; pass < each; ++pass) peak = std::max(peak, transport(h, d, rm, walls, n, ps, bs, float(kStep / each)) * each);
        bool still = peak < kStill && drops_.empty();
        rest_ = !feeding && still ? rest_ + 1 : 0;
        if (settle && feeding && still) rest_ = 25;  // steady state with sources
        const bool look = done % kWatch == kWatch - 1 || done + 1 == steps;
        if (look || rest_ > 24 || !drops_.empty()) speeds_.give(speed_), flows_.give(flow_);
        if (rest_ > 24) sleep();
        foam_time_ += kStep;
        if (look) whiten(ctx, h.data(), d.data(), flow_.data());
      }
    }
    churn(ctx, hull, done * kStep);
    currents(ctx);
    for (size_t k = 0; k < lift.size(); ++k) d[k] = to_ground(d[k], lift[k]);
    write_wetness(ctx, raw_h, d);
    if (!told) return Json();
    Json r = stats(ctx);
    r["seconds"] = done * kStep;
    r["settled"] = !awake_;
    r["device"] = gpu_used ? "gpu" : "cpu";
    if (coastal_) r["solver"] = "coastal";
    return r;
  }

  // What fell in shoves water out of a hollow into a rim around it, as much as
  // the body takes up and as its momentum moves along with waves of that
  // depth. What leaves the hollow is in the rim to the last drop.
  bool splash(Context& ctx) {
    const int n = ctx.n;
    auto& d = ctx.channel("hydro.depth").data;
    auto& foam = ctx.channel("hydro.foam", 2).data;
    bool any = false;
    std::vector<std::pair<size_t, double>> hollow, rim;
    for (const Json& s : std::as_const(ctx).record("physics.splash").items()) {
      const double x = s[1].number(), z = s[2].number();
      const double deep = ctx.depth(x, z);
      if (x < 0 || z < 0 || x > n - 1 || z > n - 1 || deep < .05) continue;
      const double moved = s[4].number() + .5 * s[5].number() / (1000 * std::sqrt(g_ * deep));
      // Wide enough for the hollow to stay above the bed.
      const double r = std::max({1.5, s[3].number() + .5, 1.2 * std::cbrt(moved), std::sqrt(moved / (.9 * deep))});
      hollow.clear(), rim.clear();
      double in = 0, out = 0;
      for (int j = std::max(0, int(std::ceil(z - 2 * r))); j <= std::min<double>(n - 1, z + 2 * r); ++j)
        for (int i = std::max(0, int(std::ceil(x - 2 * r))); i <= std::min<double>(n - 1, x + 2 * r); ++i) {
          const size_t k = size_t(j) * n + i;
          const double at = std::hypot(i - x, j - z) / r;
          if (d[k] < .05f || at >= 2) continue;
          if (at < 1) hollow.push_back({k, 1 - at * at}), in += 1 - at * at;
          else rim.push_back({k, (at - 1) * (2 - at)}), out += (at - 1) * (2 - at);
        }
      if (in <= 0 || out <= 0) continue;
      double taken = 0;
      for (const auto& [k, w] : hollow) {
        const float left = float(d[k] - std::min(moved * w / in, .6 * d[k]));
        taken += double(d[k]) - left, d[k] = left;
      }
      for (const auto& [k, w] : rim) d[k] = float(d[k] + taken * w / out);
      const double white = hydro::ramp(.02, .3, taken / (r * r));
      for (const auto& [k, w] : hollow) foam[k * 2] = std::max(foam[k * 2], float(white * std::min(1.0, 2 * w))), foam[k * 2 + 1] = std::max(foam[k * 2 + 1], float(.6 * white * w));
      any |= taken > 1e-4;
    }
    return any;
  }

  // The draught of the hulls afloat, cell by cell; empty when there are none.
  static std::vector<float> pressed(const Context& ctx) {
    const Channel* c = ctx.find("physics.hull");
    if (!c || c->comps != 2) return {};
    std::vector<float> out(size_t(ctx.n) * ctx.n);
    for (size_t k = 0; k < out.size(); ++k) out[k] = c->data[k * 2];
    return out;
  }
  // Water that a hull shoulders aside or that falls in behind it turns white.
  std::vector<float> hull_;
  void churn(Context& ctx, const std::vector<float>& hull, double seconds) {
    if (hull.empty() && hull_.empty()) return;
    if (hull.size() == hull_.size() && seconds > 0) {
      auto& foam = ctx.channel("hydro.foam", 2).data;
      for (size_t k = 0; k < hull.size(); ++k) {
        const double rate = (hull[k] - hull_[k]) / seconds;
        if (std::fabs(rate) < 1) continue;
        const double white = hydro::ramp(1, 9, std::fabs(rate));
        foam[k * 2] = std::max(foam[k * 2], float(.95 * white));
        if (rate < 0) foam[k * 2 + 1] = std::max(foam[k * 2 + 1], float(.7 * white));
      }
    }
    hull_ = hull;
  }
  // Bodies with at least so many square metres seen from above; `loose`: without
  // those that are pinned and so never float.
  static std::vector<Solid> afloat(const Context& ctx, double least, std::vector<int>* ids = nullptr, bool loose = false) {
    std::vector<Solid> out;
    if (auto it = ctx.records.find("physics.bodies"); it != ctx.records.end())
      for (const Json& b : it->second.items()) {
        if (loose && b.flag("pinned", false)) continue;
        Solid s = solid_of(b);
        if (4 * s.extent({1, 0, 0}) * s.extent({0, 0, 1}) < least) continue;
        if (ids) ids->push_back(b.integer("id", 0));
        out.push_back(std::move(s));
      }
    return out;
  }

  // Lays out hydro.surface: everything that takes the water's surface away
  // from ground plus depth. Done anew only when something it hangs on changed.
  uint64_t laid_ = 0;
  void surface(Context& ctx) {
    const Channel *dc = ctx.find("hydro.depth"), *hc = ctx.find("terrain.height"), *sea = ctx.find("hydro.sea");
    if (!dc) return;
    const int n = ctx.n;
    const auto& d = dc->data;
    std::vector<float> zero;
    if (!hc) zero.assign(d.size(), 0.f);
    const auto& h = hc ? hc->data : zero;
    double speed = 0, toward = 0, time = 0;
    if (auto ws = ctx.records.find("weather.state"); ws != ctx.records.end() && ws->second.is_object()) {
      speed = ws->second.num("wind_speed", 0), toward = ws->second.num("wind_dir", 0);
      time = ws->second.num("time", 0) / std::max(1e-6, ws->second.num("time_scale", 60));
    }
    if (speed <= 1) speed = toward = time = 0;
    uint64_t key = 1469598103934665603ull ^ uint64_t(n);
    auto feed = [&](const void* p, size_t bytes) {
      for (size_t i = 0; i + 8 <= bytes; i += 8) {
        uint64_t v;
        std::memcpy(&v, static_cast<const char*>(p) + i, 8);
        key = (key ^ v) * 1099511628211ull, key ^= key >> 29;
      }
    };
    const double air[3] = {speed, toward, time};
    feed(air, sizeof air), feed(d.data(), d.size() * 4), feed(h.data(), h.size() * 4), feed(hull_.data(), hull_.size() * 4);
    if (key == laid_) return;
    laid_ = key;
    Channel& to = ctx.channel("hydro.surface", 4);
    std::fill(to.data.begin(), to.data.end(), 0.f);
    bool moved = false;

    // Crests that go over.
    std::vector<hydro::Lip> lips;
    // The learned update has already resolved and aerated this front. Applying
    // the staggered solver's overturning displacement again folds the mesh.
    if (!coastal_)
      hydro::curl(n, h.data(), d.data(), hull_, g_, to.data, lips);
    // No crest goes over beneath a hull.
    for (size_t k = 0; k < hull_.size() && k < d.size(); ++k)
      if (hull_[k] > 0) std::fill_n(to.cell(int(k)), 4, 0.f);
    Json rows = Json::array();
    for (const hydro::Lip& l : lips) rows.push(Json::list<double>({l.x, l.y, l.z, l.vx, l.vy, l.vz, l.rate}));
    moved |= !lips.empty();
    if (lips.empty()) ctx.records.erase("hydro.breakers");
    else ctx.records["hydro.breakers"] = std::move(rows);

    // The wind sea rides on open water and dies out in the shallows.
    const hydro::WindSea* wind[2] = {nullptr, nullptr};  // on inland water, on the sea
    if (speed > 1) {
      double cells[2] = {0, 0}, deep[2] = {0, 0};
      for (size_t i = 0; i < d.size(); ++i)
        if (d[i] > .3f) ++cells[sea && sea->data[i] > 0], deep[sea && sea->data[i] > 0] += d[i];
      // Over a lake the wind has only the water upwind to raise waves; a coast
      // or an island shelters what lies behind it.
      const double open = hydro::typical_fetch(speed), beyond[2] = {std::min(std::sqrt(cells[0]), open), open};
      const hydro::WindReach reach = hydro::wind_reach(n, d, sea ? &sea->data : nullptr, toward, beyond);
      double raised[2] = {1, 1};
      for (int k = 0; k < 2; ++k) {
        if (!cells[k]) continue;
        const double fetch = clamp(reach.most[k], 10, open);
        raised[k] = fetch;
        wind[k] = &wind_sea(k, speed, toward, fetch, std::max(2.0, deep[k] / cells[k]), ctx.seed);
        winds_[k].sea->advance(time);
        moved = true;
      }
      share_out(int(d.size()), kRows * n, [&](int first, int last) {
        for (size_t i = size_t(first); i < size_t(last); ++i) {
          const int kind = sea && sea->data[i] > 0;
          const hydro::WindSea* from = wind[kind];
          if (!from || d[i] < .3f) continue;
          const double x = double(i % size_t(n)), z = double(i / size_t(n));
          const auto w = from->at(x, z);
          // The energy of waves grows with the water they have run over.
          const double grown = std::sqrt(std::min(1.0, reach.at(x, z) / raised[kind]));
          // No higher than the depth lets waves stand.
          const float keep = float(std::min(grown, .5 * (d[i] - .3) / std::max(from->height(), .05)));
          float* f = to.cell(int(i));
          f[0] += w.x * keep, f[1] += w.y * keep, f[2] += w.z * keep, f[3] = w.white * keep;
        }
      });
    }
    std::vector<double> level(d.size());
    for (size_t k = 0; k < d.size(); ++k) level[k] = double(h[k]) + d[k] + to.data[k * 4 + 1];
    if (hull_.size() == d.size()) moved |= close(h, d, level, to);
    wash(ctx, d, level);
    if (!moved) ctx.channels.erase("hydro.surface");
  }

  // Where a hull presses the water down the surface goes on as it stands around
  // it, from the sides inwards. What shifts it otherwise, as the wind sea does,
  // goes over into that as the hull presses down, so that nothing jumps.
  bool close(const std::vector<float>& h, const std::vector<float>& d, std::vector<double>& level, Channel& to) {
    const int n = to.n;
    std::vector<uint8_t> known(d.size());
    std::vector<int> under, ring;
    for (size_t k = 0; k < d.size(); ++k) {
      known[k] = !(hull_[k] > 0);
      if (!known[k]) under.push_back(int(k));
    }
    if (under.empty()) return false;
    for (std::vector<int> left = under, rest; !left.empty(); left.swap(rest)) {
      rest.clear(), ring.clear();
      for (int k : left) {
        double sum = 0, weight = 0;
        for (int j = -1; j <= 1; ++j)
          for (int i = -1; i <= 1; ++i) {
            const int x = k % n + i, z = k / n + j;
            if (x < 0 || z < 0 || x >= n || z >= n || !known[size_t(z) * n + x] || d[size_t(z) * n + x] < .02f) continue;
            const double w = i && j ? .5 : 1;
            sum += w * level[size_t(z) * n + x], weight += w;
          }
        if (weight > 0) level[size_t(k)] = sum / weight, ring.push_back(k);
        else rest.push_back(k);
      }
      if (ring.empty()) {  // no water around it
        for (int k : rest) level[size_t(k)] = double(h[size_t(k)]) + d[size_t(k)];
        break;
      }
      for (int k : ring) known[size_t(k)] = 1;
    }
    for (int k : under) {
      // Under what lies lightly on it the water keeps the shape the flow gives it.
      const double own = double(h[size_t(k)]) + d[size_t(k)] + hull_[size_t(k)] + to.cell(k)[1], closed = clamp(hull_[size_t(k)] / .5, 0, 1);
      level[size_t(k)] = own + (level[size_t(k)] - own) * closed;
      for (int c : {0, 2, 3}) to.cell(k)[c] *= float(1 - closed);
      to.cell(k)[1] = float(level[size_t(k)] - h[size_t(k)] - d[size_t(k)]);
    }
    return true;
  }

  // Water that stands over the deck of a hull has come aboard, also of one set
  // on the water so lately that it does not press it down yet, or that a wave
  // covers from end to end. What has sunk below its own height is gone.
  void wash(Context& ctx, const std::vector<float>& d, const std::vector<double>& level) {
    const int n = ctx.n;
    std::vector<int> ids;
    const std::vector<Solid> hulls = afloat(ctx, 6, &ids, true);
    Json washes = Json::array();
    // The highest that water stands anywhere in a cell with some in it.
    std::vector<double> stands;
    if (!hulls.empty()) {
      stands.assign(level.size(), -1e9);
      for (int z = 0; z + 1 < n; ++z)
        for (size_t k = size_t(z) * n, end = k + n - 1; k < end; ++k)
          if (d[k] >= .02f) stands[k] = std::max({level[k], level[k + 1], level[k + n], level[k + n + 1]});
    }
    for (size_t i = 0; i < hulls.size(); ++i) {
      // Closer than the grid, or a corner of the deck would be missed. Water
      // beside a wall that leans is not aboard: it lies over no deck.
      constexpr double step = .25;
      const Solid& s = hulls[i];
      const V3 lo = s.least(), hi = s.most();
      const double from = std::max(0., std::ceil(lo.x / step) * step), to = std::min(n - 1., hi.x);
      const double front = std::max(0., std::ceil(lo.z / step) * step), back = std::min(n - 1., hi.z);
      // No water about it stands as high as it hangs, as mostly: no need to look closer.
      double highest = -1e9;
      if (from <= to && front <= back)
        for (int b = std::min(int(front), n - 2); b <= std::min(int(back), n - 2); ++b)
          for (int a = std::min(int(from), n - 2); a <= std::min(int(to), n - 2); ++a) highest = std::max(highest, stands[size_t(b) * n + a]);
      if (lo.y >= highest) continue;
      const Columns through(s);
      double volume = 0, most = 0, x = 0, z = 0, least = 1e9;
      // Where it may stand over the deck first; how deep all of it lies only if some does.
      for (const bool rest : {false, true}) {
        if (rest && (volume <= 0 || least <= hi.y - lo.y)) break;
        for (double v = front; v <= back; v += step)
          for (double u = from; u <= to; u += step) {
            const int a = std::min(int(u), n - 2), b = std::min(int(v), n - 2);
            const size_t k = size_t(b) * n + a;
            if ((stands[k] <= lo.y) != rest) continue;
            // As it is drawn: two triangles to a cell.
            const double fx = u - a, fz = v - b, across = fx + fz;
            const double top = across <= 1 ? level[k] * (1 - across) + level[k + 1] * fx + level[k + n] * fz
                                           : level[k + n + 1] * (across - 1) + level[k + 1] * (1 - fz) + level[k + n] * (1 - fx);
            double low, high, up;
            if (!through.at(u, v, low, high, &up)) continue;
            const double over = top - high;
            least = std::min(least, over);
            if (over <= 0 || d[k] < .02f || up < .6) continue;
            volume += over * step * step, most = std::max(most, over), x += over * step * step * u, z += over * step * step * v;
          }
      }
      if (volume <= 0 || least > hi.y - lo.y) continue;
      Json w = Json::object();
      w["body"] = ids[i], w["x"] = x / volume, w["z"] = z / volume, w["volume"] = volume, w["depth"] = most;
      washes.push(w);
    }
    if (washes.size()) ctx.records["hydro.washes"] = std::move(washes);
    else ctx.records.erase("hydro.washes");
  }

  // Goes on after the water has come to rest.
  void dry(Context& ctx, double dt, const float* h = nullptr, const float* d = nullptr) {
    if (!d && !drying_) return;
    if (!d) h = ctx.channel("terrain.height").data.data(), d = ctx.channel("hydro.depth").data.data();
    auto& foam = ctx.channel("hydro.foam", 2).data;
    drying_ = hydro::drain(ctx.n, h, d, foam.data(), ctx.find("stone.face"), dt, ctx.channel("hydro.shore", 3).data);
  }

  bool drying_ = true;
  double foam_time_ = 0;
  void whiten(Context& ctx, const float* h, const float* d, const Pair* flow) {
    Channel& foam = ctx.channel("hydro.foam", 2);
    dry(ctx, foam_time_, h, d);
    const bool left = hydro::whiten(ctx.n, h, d, flow, g_, foam_time_, foam.data, ripples_.coastal_froth());
    foam_time_ = 0;
    if (!left && !awake_) std::fill(foam.data.begin(), foam.data.end(), 0.f);
  }

  void sleep() {
    awake_ = false;
    rest_ = 0;
    std::fill(speed_.begin(), speed_.end(), Pair{});
    std::fill(flow_.begin(), flow_.end(), Pair{});
    deep_.clear();
    if (coastal_) coastal_->clear();
  }

  long run_gpu(Context& ctx, const std::vector<float>& h, std::vector<float>& d, const std::vector<float>& rm, const std::vector<Pair>& walls, const std::vector<Port>& ps, std::vector<Border> bs, Surge& waves, long steps,
               bool settle, bool feeding) {
    const int n = ctx.n, count = n * n;
    if (!program_) {
      std::string err;
      program_ = gpu::compile(kMetal, &err, "hydro");
      if (!program_) throw Error(err);
    }
    const size_t bytes = size_t(count) * 4, pairs = size_t(count) * sizeof(Pair);
    auto hb = gpu::buffer(bytes), db = gpu::buffer(bytes), rmb = gpu::buffer(bytes), vb = gpu::buffer(pairs), qb = gpu::buffer(pairs), nb = gpu::buffer(pairs), wb = gpu::buffer(pairs);
    auto pb = gpu::buffer(std::max<size_t>(1, ps.size()) * 16), params = gpu::buffer(32);
    // With swell the border moves with every step of a batch.
    std::vector<std::shared_ptr<gpu::Buffer>> cbs;
    for (int i = 0; i < (waves.swell.on() ? kWatch : 1); ++i) cbs.push_back(gpu::buffer(std::max<size_t>(1, bs.size()) * 16));
    auto lay = [&](gpu::Buffer& to) {
      auto* cf = static_cast<float*>(to.data);
      for (size_t i = 0; i < bs.size(); ++i) cf[i * 4] = float(bs[i].k), cf[i * 4 + 1] = float(bs[i].kind + (bs[i].kind == kLevel ? 1 - bs[i].pace : 0)), cf[i * 4 + 2] = float(bs[i].value), cf[i * 4 + 3] = float(bs[i].along);
    };
    lay(*cbs[0]);
    std::memcpy(hb->data, h.data(), bytes);
    std::memcpy(db->data, d.data(), bytes);
    std::memcpy(rmb->data, rm.data(), bytes);
    std::memcpy(wb->data, walls.data(), pairs);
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
    passes(d.data(), speed_.data(), count);
    bool lent = deep_.on();
    deep_.lend();
    while (done < steps && awake_) {
      // Drops are resolved on the CPU between batches (shared memory).
      long chunk = drops_.empty() ? std::min<long>(kWatch, steps - done) : 1;
      if (!drops_.empty()) fall(h, dev, n);
      const int each = passes(dev, static_cast<const Pair*>(vb->data), count);
      if (deep_.on() != lent) deep_.lend(), lent = deep_.on();
      // As many steps as one batch of commands holds.
      chunk = std::min(chunk, std::max(1l, 1000 / (long(deep_.calls() + 6) * each)));
      pass_ = kStep / each, p.dt = float(pass_), p.cap = .34f / p.dt;
      std::memcpy(params->data, &p, sizeof p);
      std::memcpy(before.data(), dev, bytes);
      if (waves.swell.on())
        for (long i = 0; i < chunk; ++i) waves.move(bs, sea_time_ + double(i) * kStep), lay(*cbs[size_t(i)]);
      sea_time_ += double(chunk) * kStep;
      for (long pass = 0; pass < chunk * each; ++pass) {
        if (!ps.empty()) batch.dispatch(*program_, "sources", {db.get(), pb.get(), params.get()}, ps.size());
        deep_.solve(batch, *hb, *db, *wb);
        batch.dispatch(*program_, "momentum", {hb.get(), db.get(), vb.get(), qb.get(), nb.get(), params.get(), rmb.get(), wb.get(), deep_.shared()}, count);
        batch.dispatch(*program_, "flow", {hb.get(), db.get(), nb.get(), vb.get(), qb.get(), params.get(), wb.get(), deep_.shared()}, count);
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
      deep_.take();
      std::memcpy(speed_.data(), vb->data, pairs);
      std::memcpy(flow_.data(), qb->data, pairs);
    }
    return done;
  }

  // Beds that terrain.river cut, filled to the height it gave their water.
  Json fill_beds(Context& ctx) {
    const int n = ctx.n;
    const auto it = ctx.records.find("terrain.rivers");
    if (it == ctx.records.end() || !it->second.size()) throw Error("no rivers: terrain.river cuts them");
    if (!ctx.find("terrain.height")) throw Error("rivers need terrain.height");
    const auto& h = ctx.channel("terrain.height").data;
    auto& d = ctx.channel("hydro.depth").data;
    std::vector<float> near(h.size(), 1e9f), level(h.size(), 0);
    for (const Json& row : it->second.items()) {
      const double px = row[1].number(), pz = row[2].number(), reach = .75 * row[4].number() + 1;
      for (int z = std::max(0, int(pz - reach)); z <= std::min(n - 1, int(pz + reach) + 1); ++z)
        for (int x = std::max(0, int(px - reach)); x <= std::min(n - 1, int(px + reach) + 1); ++x) {
          const size_t k = size_t(z) * n + x;
          const float away = float(std::hypot(x - px, z - pz));
          if (away <= reach && away < near[k]) near[k] = away, level[k] = float(row[3].number());
        }
    }
    for (size_t k = 0; k < h.size(); ++k)
      if (near[k] < 1e8f) d[k] = std::max(d[k], level[k] - h[k]);
    ctx.touch("hydro.depth");
    awake_ = true;
    return stats(ctx);
  }
  Json fill(Context& ctx, const Json& a) {
    const int n = ctx.n;
    const auto& h = ctx.channel("terrain.height").data;
    auto& d = ctx.channel("hydro.depth").data;
    double level = a.num("level", 0);
    int start = ctx.index(a.num("x", n / 2.0), a.num("z", n / 2.0));
    std::vector<uint8_t> seen(d.size(), 0);
    std::vector<int> stack = {start};
    const std::vector<Pair> walls = barriers(ctx);
    int cells = 0;
    while (!stack.empty()) {
      int i = stack.back();
      stack.pop_back();
      if (seen[i] || h[i] >= level) continue;
      seen[i] = 1;
      d[i] = float(std::max<double>(d[i], level - h[i])), ++cells;
      int x = i % n;
      if (x > 0 && walls[size_t(i - 1)].x < level) stack.push_back(i - 1);
      if (x < n - 1 && walls[size_t(i)].x < level) stack.push_back(i + 1);
      if (i >= n && walls[size_t(i - n)].z < level) stack.push_back(i - n);
      if (i < n * n - n && walls[size_t(i)].z < level) stack.push_back(i + n);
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
    write_wetness(ctx, ctx.channel("terrain.height").data, ctx.channel("hydro.depth").data);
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
    // Water alone, without the rock that stands in it.
    std::vector<float> d = ctx.channel("hydro.depth").data, h = ctx.channel("terrain.height").data;
    const std::vector<float> lift = rock_lift(ctx);
    for (size_t k = 0; k < lift.size(); ++k) h[k] += lift[k], d[k] = above_rock(d[k], lift[k]);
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
