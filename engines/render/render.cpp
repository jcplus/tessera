// Render engine: the one renderer every engine and host can share.
// It draws neutral render packets (meshes + instances) to images, on the
// CPU (deterministic software raster) or the GPU (Metal or Vulkan), headless.
// Hosts with their own renderer skip this engine and consume the packets,
// glTF or OBJ instead.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <tuple>

#include "around.hpp"
#include "clouds.hpp"
#include "coastal_appearance.hpp"
#include "coastal_sources.inc"
#include "dive.hpp"
#include "interior.hpp"
#include "lampshade.hpp"
#include "sheen.hpp"
#include "smoke.hpp"
#include "textures.hpp"
#include "tessera/kernel/shading.hpp"
#include "tessera/body/body.hpp"
#include "tessera/craft/craft.hpp"
#include "tessera/plant/plant.hpp"
#include "tessera/kernel.hpp"

namespace tessera {
namespace {

using render::Around;
using render::Clouds;
using render::Smoke;

// The laws of surface.inl for the CPU.
namespace laws {
using namespace shared;
#define constant const
#define device
#define SURFACE_LAWS(...) __VA_ARGS__
#include "surface.inl"
#undef SURFACE_LAWS
#define COAST_FN static inline
#define O3 float3
#define O4 float4
#define OPT_ARGS , device const float* optical
#define OPT_PASS , optical
#define OPTICS optical
#define OPT_RIPPLES ripples(optical,float2(p.x,p.z)*(4.f*model),.04f)
#define OPT_SKY sky_seen(optical,normalize(refl))
#include "coastal_appearance.inl"
#define O2 float2
#define ROOM_SKY(r) sky_seen(optical,r)
#include "interior.inl"
#undef ROOM_SKY
#undef O2
#undef OPT_RIPPLES
#undef OPT_SKY
#undef OPTICS
#undef OPT_PASS
#undef OPT_ARGS
#undef O4
#undef O3
#undef COAST_FN
#undef constant
#undef device
}  // namespace laws

// pos3 normal3 colour3 film1 material4 (see Material) per vertex.
constexpr size_t kVertex = 14, kTriangle = 3 * kVertex;  // floats

using M4 = std::array<double, 16>;  // column-major

M4 mul(const M4& a, const M4& b) {
  M4 r{};
  for (int c = 0; c < 4; ++c)
    for (int r0 = 0; r0 < 4; ++r0) {
      double s = 0;
      for (int k = 0; k < 4; ++k) s += a[k * 4 + r0] * b[c * 4 + k];
      r[c * 4 + r0] = s;
    }
  return r;
}
M4 look_at(const double e[3], const double t[3], const double up[3]) {
  double f[3] = {t[0] - e[0], t[1] - e[1], t[2] - e[2]};
  double fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
  for (double& v : f) v /= fl;
  double s[3] = {f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0]};
  double sl = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
  for (double& v : s) v /= sl;
  double u[3] = {s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0]};
  return {s[0], u[0], -f[0], 0, s[1], u[1], -f[1], 0, s[2], u[2], -f[2], 0,
          -(s[0] * e[0] + s[1] * e[1] + s[2] * e[2]), -(u[0] * e[0] + u[1] * e[1] + u[2] * e[2]), f[0] * e[0] + f[1] * e[1] + f[2] * e[2], 1};
}
M4 perspective(double fovy, double aspect, double near, double far) {
  double f = 1 / std::tan(fovy / 2);
  return {f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, (far + near) / (near - far), -1, 0, 0, 2 * far * near / (near - far), 0};
}
M4 ortho(double half_w, double half_h, double near, double far) {
  return {1 / half_w, 0, 0, 0, 0, 1 / half_h, 0, 0, 0, 0, -2 / (far - near), 0, 0, 0, -(far + near) / (far - near), 1};
}

struct Light {
  float sun[3], sky[3], ground[3], sun_color[3], fog[3], density;
  float eye[3];
  // The far air by direction: its light is fog where `clear` is 0, else it
  // follows the sun. even, gas, haze: see Sky::parts; rim: their mean as shown.
  float clear = 0, even[3] = {}, gas[3] = {}, haze[3] = {}, rim[3] = {};
  // Colour of the air along a view whose cosine with the sun is `along`.
  void air(double along, float out[3]) const {
    for (int i = 0; i < 3; ++i) out[i] = fog[i];
    if (clear <= 0) return;
    double g, h;
    air_lobes(along, g, h);
    for (int i = 0; i < 3; ++i) out[i] = std::max(0.f, out[i] + clear * float(1 - std::exp(-(even[i] + gas[i] * g + haze[i] * h)) - rim[i]));
  }
};
// Air takes blue light out of a view sooner than red, and puts it back sooner.
constexpr float kVeil[3] = {.78f, 1, 1.5f};

// Depth map of the scene seen along a direction. The rows give texel x, texel
// y and depth (0 nearest the light, 1 farthest) of a world point.
struct Map {
  float x[4], y[4], z[4];
  float size = 0;      // samples per side, 0: none
  float texel = 0;     // metres per sample
  float strength = 0;  // how dark a fully hidden sky gets
  float range = 0;     // metres from depth 0 to 1
  void project(const float* p, float out[3]) const {
    const float* rows[3] = {x, y, z};
    for (int i = 0; i < 3; ++i) out[i] = rows[i][0] * p[0] + rows[i][1] * p[1] + rows[i][2] * p[2] + rows[i][3];
  }
};
static_assert(sizeof(Map) == 64);

constexpr float kThin = 2;  // added to the roughness of thin meshes, whose normals are never turned round

constexpr float kReach[4] = {.5f, 1.3f, 3.2f, 8};  // metres at which the sky is probed

const std::string kMetal = std::string(R"(
#include <metal_stdlib>
using namespace metal;
)") +
#define SURFACE_LAWS(...) #__VA_ARGS__
#include "surface.inl"
#undef SURFACE_LAWS
+ R"(
#define COAST_FN static inline
#define O3 float3
#define O4 float4
#define OPT_ARGS , device const float* optical
#define OPT_PASS , optical
#define OPTICS optical
#define OPT_RIPPLES ripples(optical,float2(p.x,p.z)*(4.f*model),.04f)
#define OPT_SKY sky_seen(optical,normalize(refl))
)" + kCoastalAppearance + R"(
#define O2 float2
#define ROOM_SKY(r) sky_seen(optical,r)
)" + kInteriorLaws + R"(
struct Map { float4 x, y, z, info; };
struct Inst { float4 r0, r1, r2, r3; };
// eye.w: the gain of the exposure.
struct U { float4x4 vp; float4 eye; float4 sun; float4 sky; float4 ground; float4 sunc; float4 fog; Map open; float4 window; float4 slant; float4 even; float4 gas; float4 haze; float4 rim; };
struct V { float4 pos [[position]]; float3 n; float3 c; float3 w; float3 face [[flat]]; float film; float4 mat; };
// The slope an instance lies on, packed as in InstData.
static float2 rise(float slope) {
  if (slope <= 0.0) return float2(0);
  float a = floor(slope / 4096.0);
  return (float2(a, slope - a * 4096.0) - 2048.0) / 512.0;
}
// A tilted instance, told by r3.z below 0, holds a quaternion instead of the
// way it is turned and leans.
static float3 tilt(float3 p, Inst in) {
  float3 q = float3(in.r3.x, in.r1.w, in.r3.y);
  return p + 2.0 * cross(q, p * in.r0.w + cross(q, p));
}
static float3 world_pos(device const float* v, uint id, Inst in) {
  float3 p = float3(v[id * 14], v[id * 14 + 1], v[id * 14 + 2]) * in.r1.xyz;
  if (in.r3.z < 0.0) {
    p = tilt(p, in);
    return in.r0.xyz + float3(p.x, p.y + dot(rise(in.r3.w), p.xz), p.z);
  }
  float rx = in.r0.w * p.x + in.r1.w * p.z, rz = -in.r1.w * p.x + in.r0.w * p.z;
  p = float3(rx + in.r0.x, p.y + in.r0.y, rz + in.r0.z);
  float up = dot(rise(in.r3.w), float2(rx, rz));
  if (in.r3.z > 0.0 && p.y - in.r0.y > 0.0) {
    float lean = in.r3.x * in.r3.x + in.r3.y * in.r3.y;
    float u = min(1.0, (p.y - in.r0.y) / in.r3.z), bent = u * u * (1.5 - 0.5 * u);
    p.x += in.r3.x * bent; p.z += in.r3.y * bent; p.y -= 0.6 * lean * in.r3.z / (in.r3.z * in.r3.z + lean) * bent * bent / max(u, 0.05);
  }
  p.y += up;
  return p;
}
static float3 world_norm(device const float* v, uint id, Inst in) {
  float3 n = float3(v[id * 14 + 3], v[id * 14 + 4], v[id * 14 + 5]) / in.r1.xyz;
  if (in.r3.z < 0.0) {
    n = tilt(n, in);
    n.xz -= rise(in.r3.w) * n.y;
    return n;
  }
  float rnx = in.r0.w * n.x + in.r1.w * n.z, rnz = -in.r1.w * n.x + in.r0.w * n.z;
  n = float3(rnx, n.y, rnz);
  float py = v[id * 14 + 1] * in.r1.y;
  if (in.r3.z > 0.0 && py > 0.0) {
    float u = min(1.0, py / in.r3.z), by = (3.0 * u - 1.5 * u * u) / in.r3.z;
    n.y -= by * (n.x * in.r3.x + n.z * in.r3.y);
  }
  n.xz -= rise(in.r3.w) * n.y;
  return n;
}
static float3 project(constant Map& m, float3 p) { return float3(dot(m.x.xyz, p) + m.x.w, dot(m.y.xyz, p) + m.y.w, dot(m.z.xyz, p) + m.z.w); }
vertex float4 map_vs(uint id [[vertex_id]], uint iid [[instance_id]], device const float* v [[buffer(0)]], constant Map& m [[buffer(1)]], device const Inst* inst [[buffer(2)]]) {
  float3 q = project(m, world_pos(v, id, inst[iid]));
  return float4(q.x / m.info.x * 2 - 1, 1 - q.y / m.info.x * 2, q.z, 1);
}
vertex V vs(uint id [[vertex_id]], uint iid [[instance_id]], device const float* v [[buffer(0)]], constant U& u [[buffer(1)]], device const Inst* inst [[buffer(2)]]) {
  V o; device const float* p = v + id * 14; uint t = id / 3 * 3; Inst in = inst[iid];
  o.w = world_pos(v, id, in); o.n = world_norm(v, id, in);
  o.c = float3(p[6], p[7], p[8]) * in.r2.xyz; o.film = p[9] + in.r2.w;
  o.mat = float4(p[10], p[11], p[12], p[13]);
  float3 p0 = world_pos(v, t, in), p1 = world_pos(v, t + 1, in), p2 = world_pos(v, t + 2, in);
  o.face = cross(p1 - p0, p2 - p0);
  o.pos = u.vp * float4(o.w, 1);
  o.pos.z = (o.pos.z + o.pos.w) * .5;  // the matrix gives depth -1..1, this device clips to 0..1
  return o;
}
static float skylit(constant Map& m, device const float* depth, float3 p, float3 n) {
  int size = int(m.info.x);
  if (size == 0) return 1;
  const float reach[4] = {.5, 1.3, 3.2, 8};
  float hidden = 0;
  float3 q = project(m, p + n * (1.5 * m.info.y));
  for (int k = 0; k < 8; ++k) {
    float a = (k + .5) * .78539816, best = 0;
    float2 dir = float2(cos(a), sin(a));
    for (int s = 0; s < 4; ++s) {
      int2 c = int2(floor(q.xy + dir * reach[s] / m.info.y));
      if (c.x < 0 || c.y < 0 || c.x >= size || c.y >= size) continue;
      float rise = (q.z - depth[c.y * size + c.x]) * m.info.w;
      if (rise <= 0) continue;
      float3 w = float3(dir.x * reach[s], rise, dir.y * reach[s]);
      best = max(best, dot(w, n) / length(w) * (1 - reach[s] / 12) * min(1.0, rise / .3));
    }
    hidden += best;
  }
  return 1 - m.info.z * hidden / 8;
}
static float cloudlit(constant U& u, device const float* light, float3 p) {
  int n = int(u.window.w);
  if (n == 0) return 1;
  float2 q = clamp((p.xz + u.slant.yz * max(0.0, u.slant.x - p.y) - u.window.xy) / u.window.z, 0.0, n - 1.001);
  int2 c = int2(q);
  float2 t = q - float2(c);
  int k = c.y * n + c.x;
  return mix(mix(light[k], light[k + 1], t.x), mix(light[k + n], light[k + n + 1], t.x), t.y);
}
// The air between: its colour by direction, and how much of it lies there.
static float3 air(constant U& u, float3 view) {
  float nu = dot(view, u.sun.xyz), g = .6084;
  float gas = .05968310 * (1 + nu * nu), haze = 2 * gas * (1 - g) / ((2 + g) * pow(max(1e-6, 1 + g - 1.56 * nu), 1.5));
  return max(float3(0), u.fog.rgb + u.rim.w * (1 - exp(-(u.even.rgb + u.gas.rgb * gas + u.haze.rgb * haze)) - u.rim.rgb));
}
fragment float4 fs(V i [[stage_in]], constant U& u [[buffer(1)]], device const float* sunmap [[buffer(2)]],
                   device const float* open [[buffer(3)]], device const float* clouds [[buffer(4)]],
                   device const float* around [[buffer(5)]]) {
  float3 toEye = u.eye.xyz - i.w;
  float d = length(toEye) * u.fog.w;
  float3 f = 1 - exp(-d * d * mix(float3(1), float3(.78, 1, 1.5), u.rim.w)), far = air(u, -normalize(toEye));
  // Without a normal the colour is light given off, on top of the air before it.
  float4 fog = mist(around, u.eye.xyz, -normalize(toEye), length(toEye), u.sun.xyz);
  if (dot(i.n, i.n) < 1e-6) return float4(pow(clamp(((i.c + far * f) * fog.w + fog.rgb) * u.eye.w, 0.0, 1.0), float3(1 / 2.2)), 1);
  float3 n = normalize(i.n);
  if (i.mat.x > 3.5) {  // a window, see interior.hpp
    float3 room = pane_seen(int(i.mat.x - 3.5), i.w, -normalize(toEye), length(toEye), u.sky.rgb, around);
    return float4(pow(clamp((mix(room, far, f) * fog.w + fog.rgb) * u.eye.w, 0.0, 1.0), float3(1 / 2.2)), 1);
  }
  if (i.mat.x > 1.5) i.mat.x -= 2;  // thin, see kThin
  else if (dot(n, i.face) * dot(i.face, toEye) < 0) n = -n;
  float loose = min(-i.film * 2.5, 1.0), snow = 0;
  if (loose > .02) {
    snow = snowy(i.c);
    float4 fine = combed(around, i.w, n, normalize(toEye), length(toEye), loose, snow);
    n = fine.xyz, i.c *= 1 + fine.w;
  }
  float cloud = cloudlit(u, clouds, i.w), shade = dot(n, u.sun.xyz) > 0 ? sunlit(sunmap, i.w, n) : 0.0;
  // Light thrown back by the ground falls on what faces down and comes from
  // whatever hides the sky. In shadow only what the sky gave is left of it.
  float3 view = normalize(toEye);
  float4 optical(0);
  if (i.film >= 1.54 && around[32] != 0) {
    optical = coast_shade(i.w,n,view,i.film,u.sun.xyz,u.sunc.rgb*(shade*cloud),u.sky.rgb,around);
  }
  float3 c = optical.xyz;
  if (optical.w == 0) {
    float sees = skylit(u.open, open, i.w, n);
    float3 direct = u.sunc.rgb * (max(0.0, u.sun.y) * .95 * cloud), dim = u.sky.rgb * .434;
    float3 thrown = u.ground.rgb * (dim + direct * glow((constant float*)&u.open, open, sunmap, i.w, n)) / max(dim + direct, 1e-6);
    thrown *= min(.5 + .5 * i.c / float3(.27, .24, .20), 1.0);
    c = surface_light(around, i.c, i.mat, n, view, u.sun.xyz, u.sunc.rgb * (.95 * shade * cloud), u.sky.rgb, thrown, sees, lamplight(around, (constant float*)&u.open, open, i.w, n));
    float4 wet = shine(around, (constant float*)&u.open, open, i.w, n, view, length(toEye), i.film, u.sun.xyz, u.sunc.rgb * (shade * cloud), u.ground.rgb * .3 + direct * .06);
    c = c*wet.w+wet.xyz;
    if (loose > .02 && snow * shade > 0) c += u.sunc.rgb * (loose * snow * shade * cloud * glitter(around, i.w, n, view, u.sun.xyz, length(toEye), cloud));
  }
  c = (mix(c, far, f) * fog.w + fog.rgb) * u.eye.w;
  c = pow(clamp(c, 0.0, 1.0), float3(1 / 2.2));
  return float4(c, 1);
}
)";

class Render : public Engine {
 public:
  std::string name() const override { return "render"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "render";
    d["version"] = kVersion;
    d["summary"] = "Shared renderer: draws render packets from all engines to PNG, CPU or GPU.";
    d["reads"] = Json::list(std::vector<std::string>{"render packets from every presenting engine", "planet.state", "terrain.height", "terrain.cover", "sand.depth", "stone.face", "stone.instances", "hydro.depth", "hydro.surface", "hydro.foam", "weather.state", "weather.mist", "grime.worn", "grime.wear"});
    declare(d, R"J({
      "render.exposure":{"kind":"object","for":"internal","holds":{"stops":"gain the eye has adapted to","target":"gain asked for by the meter",
        "metered":"mean of the picture, stops"},"when":"render.image with exposure auto"},
      "render.interior":{"kind":"table","for":"host","holds":["red of a point of a photo, linear 0..1, times white the light of the scene","green","blue","metres from the opening into the room; points row by row from the top, the 25 photos in turn"],"when":"render.capture, the last room taken"},
      "render.interior_guide":{"kind":"table","for":"host","holds":["metres to the nearest surface of the room, negative inside it; cells across run fastest, then down, then into the room"],"when":"render.capture, the last room taken"},
      "render.lampshade":{"kind":"table","for":"host","holds":["for each of 128 distances, evenly to the reach of the lamp: metres its light has to rise for each metre along the ground to pass over what stands nearer, -1e6 for nothing","metres from the lamp at which that becomes what the next distance has, 1e6 for not before it"],"when":"render.lampshades"},
      "render.texture":{"kind":"table","for":"host","holds":["red, linear 0..1","green","blue","height, 0..1","slope along u","slope along v","roughness, 0..1","metal, 0..1"],"when":"render.texture, the last one asked for"}})J");
    d["presents"] = false;
    d["gpu"] = "Metal or Vulkan compute raster, four samples to a pixel";
    Json& o = d["ops"];
    o["image"] = op_spec("Render the current world (or submitted meshes) to an image. With the eye under water it shows what is seen from there: light lost with distance and depth, the window to the sky overhead, sunlight that waves gather; under_water gives how deep the eye is.", Json::parse(R"({
      "width":"default 1280","height":"default 800","yaw":"degrees around the target, default 20",
      "pitch":"degrees above the horizon, default 38","distance":"metres, default 1.2 x size",
      "target":"[x,y,z], default world centre","fov":"degrees, default 37","projection":"perspective|orthographic",
      "supersample":"cpu antialiasing factor 1..4, default 2","far_rooms":"bool: windows of far buildings show their rooms, default true","path":"write a PNG here",
      "metres_per_unit":"physical metres per world unit for optical depth, default 1","encode":"base64: inline PNG; rgb8: inline base64 of packed RGB bytes, no PNG compression","fog":"exp2 density per metre, default 0.55/(1.2 x size), the same from any camera distance, scaled by weather","shadows":"samples per side of each cascade of the sun's shadow, 256..8192, 0 for none, default 2048","cascades":"cascades of the sun's shadow, nearest first, 1..4, default 4; the last holds all in view","exposure":"stops of gain, -16..16, default 0; or \"auto\" to meter the picture","compensation":"auto: stops added to the metered gain, -16..16, default 0","limits":"auto: [least, most] stops of gain, default [-2, 1.5], so that night stays darker than day","low":"auto: share of the darkest pixels left out of the meter, default 0.1","high":"auto: share of pixels up to the brightest counted, default 0.9","seconds":"auto: since the last picture; the eye adapts from render.exposure towards the meter, 0 at once, default 0","brighter":"auto: rate per second at which the eye adapts to more light, default 3","darker":"auto: rate per second at which it adapts to less, default 1","occlusion":"0..1 darkening where the sky is hidden, default 0.75","cloud_scale":"pixels to a ray through the clouds, each way, 1..8, default 2","reuse_clouds":"reuse previous frame's cloud rays in consecutive views, default false","ignore_weather":"use the fixed daylight instead of weather.state, default false"})"));
    o["submit"] = op_spec("Add meshes or posed bodies for standalone use (no other engines needed).", Json::parse(R"J({"meshes":"[{name, positions[], colors[], indices[], material: {roughness, metal, sheen, specular} 0..1 each, default a plain matte surface}]","bodies":"[{body: preset name or {preset|archetype, params, colors, pattern}, x, y, z, yaw, pitch (nose up), roll (right side down) (degrees), clip, time (seconds), face: {movement: 0..1}, bipeds only, names under `face` in people.looks}]","plants":"[{plant: preset name or {preset|archetype, params, colors}, variant, x, y, z, yaw, pitch, roll (degrees), clip: calm|breeze|gale (sway, not for succulents), time (seconds)}]","crafts":"[{craft: preset name or {preset|archetype, params, colors}, x, y, z, yaw, pitch, roll (degrees), scale}]; the answer lists under `crafts` the size of each and its mounts in the world: {name: nozzle|wingtip|launch|wheel, at, way, radius}"})J"));
    o["texture"] = op_spec("Work out a surface that repeats without a seam, from how the stuff is made, into the table render.texture: poured concrete, a floor, painted steel, wood, what is under the skin of each, matted silk, knitted wool. As new; with worn the years that grime.wear has worked out lie over it. The live renderer draws with these; render.image does not yet.",
                           Json::parse(R"({"kind":"concrete | floor | aggregate | steel | rust | wood | raw_wood | silk | knit","worn":"bool: with the wear of the surface that grime.wear last laid out, over its whole square","size":"points to a side, 16..2048, default 512","seed":"default 1","list":"true to tell the kinds with their size in metres instead"})"));
    o["capture"] = op_spec("Photograph the room behind an opening, 25 times through it from outside, and keep it under a name for windows to show. The opening is the whole front wall of the room's box; what stands before it is left out. Light, lamps and shadows are those of render.image, without air. Gives past_back, the share of the photos that looks past the back wall, and fills the tables render.interior and render.interior_guide.",
                           Json::parse(R"J({"name":"of the room; one of the same name is replaced, at most 64","at":"[x,y,z], middle of the opening","yaw":"degrees, the way out of the room, 0 for +z, default 0","width":"metres of the opening, 0.1..100","height":"metres of the opening, 0.1..100","depth":"metres of the room behind it, 0.1..100","tile":"points across a photo, 32..480, default 240; up they follow the shape of the opening, 16..480","guide":"cells to a side of the distance field, 16..96, default 64","white":"brightness stored as white, 0.5..100, default 4"})J"));
    o["windows"] = op_spec("Set up windows that show captured rooms. Each is seen from its front only and casts no shadow. All are checked before any is taken.",
                           Json::parse(R"J({"windows":"[{room, at: [x,y,z] middle of the pane, yaw: degrees the way out, default 0, width, height (metres), part: [u0,v0,u1,v1] of the room's opening from its top left, default all of it, gain: of the colour, a number or [r,g,b] 0..100, default 1, day: share of the light of the sky added to the gain, 0..100, default 0, glass: 0..1 mirroring of the sky, default 1}]; added to those there are, at most 4096","clear":"drop those there are first"})J"));
    o["lampshades"] = op_spec("Work out what stands in the light of lamps that stay where they are, into the table render.lampshade, for a renderer of the host: 1024 directions from +x to +z of each lamp in turn. A point at a distance d along the ground from a lamp at height y is in shadow below y + d times the first value there, or the next one if d is past the second. What people, animals, aircraft and passing effects hide is left out, and what hangs clear of the ground. render.image works them out by itself. Asked again after something has moved, only the lamps near it are worked out anew: changed tells for each lamp whether its table is another than the last time.",
                              Json::parse(R"J({"lamps":"[{at: [x,y,z], reach: metres, 0.2..200}], default those of the scene that no body carries","most":"lamps at most, 1..256, default 32"})J"));
    o["crafts"] = op_spec("The crafts that submit takes, fighter, flying_wing and missile: params with ranges, colour regions.", Json());
    o["clear"] = op_spec("Drop submitted meshes, captured rooms and windows.", Json());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    if (op == "capture") return capture(ctx, a);
    if (op == "windows") return interiors_.set_windows(a);
    if (op == "reset" || op == "clear") {
      interiors_.clear();
      extra_.meshes.clear();
      extra_.instances.clear();
      return Json::object();
    }
    if (op == "submit") {
      if (a.flag("clear", false)) {
        extra_.meshes.clear();
        extra_.instances.clear();
      }
      // Where and how what is submitted stands.
      auto placed = [](const Json& e) {
        const double degree = M_PI / 180;
        Instance in;
        in.x = float(e.num("x", 0)), in.y = float(e.num("y", 0)), in.z = float(e.num("z", 0));
        in.yaw = float(e.num("yaw", 0) * degree), in.pitch = float(e.num("pitch", 0) * degree), in.roll = float(e.num("roll", 0) * degree);
        for (float v : {in.yaw, in.pitch, in.roll})
          if (!std::isfinite(v)) throw Error("yaw, pitch and roll must be finite");
        in.sx = in.sy = in.sz = float(e.num("scale", 1));
        return in;
      };
      std::map<const Mesh*, std::string> submitted;
      auto share = [&](const std::shared_ptr<const Mesh>& cached, const char* prefix) -> const std::string& {
        auto [it, added] = submitted.emplace(cached.get(), "");
        if (added) {
          Mesh mesh = *cached;
          mesh.name = std::string(prefix) + std::to_string(extra_.meshes.size());
          it->second = mesh.name;
          extra_.add(std::move(mesh));
        }
        return it->second;
      };
      for (const auto& m : a.get("meshes").items()) {
        Mesh mesh;
        mesh.name = m.text("name", "mesh" + std::to_string(extra_.meshes.size()));
        for (const auto& v : m.get("positions").items()) mesh.positions.push_back(float(v.number()));
        for (const auto& v : m.get("colors").items()) mesh.colors.push_back(float(v.number()));
        for (const auto& v : m.get("indices").items()) mesh.indices.push_back(uint32_t(v.number()));
        if (mesh.positions.size() % 3 || mesh.indices.size() % 3) throw Error("positions and indices must come in threes");
        for (uint32_t i : mesh.indices)
          if (i >= mesh.positions.size() / 3) throw Error("index out of range");
        if (mesh.colors.size() != mesh.positions.size()) mesh.colors.assign(mesh.positions.size(), .7f);
        if (const Json& mat = m.get("material"); !mat.is_null()) {
          if (!mat.is_object()) throw Error("material must be an object");
          float* to[4] = {&mesh.material.roughness, &mesh.material.metal, &mesh.material.sheen, &mesh.material.specular};
          const char* names[4] = {"roughness", "metal", "sheen", "specular"};
          for (int i = 0; i < 4; ++i) {
            const double v = mat.num(names[i], *to[i]);
            if (!(v >= 0 && v <= 1)) throw Error(std::string("material ") + names[i] + " must be 0..1");
            *to[i] = float(v);
          }
        }
        mesh.compute_normals();
        extra_.add(std::move(mesh));
      }
      for (const auto& e : a.get("bodies").items()) {
        Design d = body::read(e.has("body") ? e.get("body") : e);
        auto cached = body::cached(d);
        const std::string& name = share(cached, "body.");
        Instance in = placed(e);
        std::string clip = e.text("clip", "");
        if (!clip.empty() && (in.clip = cached->skin->clip(clip)) < 0) throw Error("no clip '" + clip + "' for this body");
        in.time = float(e.num("time", 0));
        in.foot_l = float(e.num("foot_l", 0)), in.foot_r = float(e.num("foot_r", 0));
        if (auto mix = cached->skin->mix(e.get("face")); !mix.empty()) in.mix = std::make_shared<const std::vector<float>>(std::move(mix));
        extra_.instances[name].push_back(in);
      }
      for (const auto& e : a.get("plants").items()) {
        Design d = plant::read(e.has("plant") ? e.get("plant") : e);
        auto cached = plant::cached(d, uint32_t(std::max(0, e.integer("variant", 0))));
        const std::string& name = share(cached, "plant.");
        Instance in = placed(e);
        std::string clip = e.text("clip", "");
        if (!clip.empty() && (!cached->skin || (in.clip = cached->skin->clip(clip)) < 0)) throw Error("no clip '" + clip + "' for this plant");
        in.time = float(e.num("time", 0));
        in.foot_l = float(e.num("foot_l", 0)), in.foot_r = float(e.num("foot_r", 0));
        extra_.instances[name].push_back(in);
      }
      Json crafts = Json::array();
      for (const auto& e : a.get("crafts").items()) {
        const Design d = craft::read(e.has("craft") ? e.get("craft") : e);
        const auto model = craft::cached(d);
        const std::string& name = share(std::shared_ptr<const Mesh>(model, &model->mesh), "craft.");
        const double size = e.num("scale", 1);
        if (!(size > 0 && size <= 1000)) throw Error("scale must be above 0 and at most 1000");
        const Instance in = placed(e);
        const Rotation turn = turned(in.yaw, in.pitch, in.roll);
        extra_.instances[name].push_back(in);
        auto list = [](double x, double y, double z) { return Json::list(std::vector<double>{x, y, z}); };
        Json told = Json::object(), mounts = Json::array();
        told["size"] = list((model->hi.x - model->lo.x) * size, (model->hi.y - model->lo.y) * size, (model->hi.z - model->lo.z) * size);
        for (const craft::Mount& m : model->mounts) {
          Json one = Json::object();
          one["name"] = m.name, one["radius"] = m.radius * size;
          const V3 at = turn.rotate(m.at * size), way = turn.rotate(m.way);
          one["at"] = list(in.x + at.x, in.y + at.y, in.z + at.z), one["way"] = list(way.x, way.y, way.z);
          mounts.push(one);
        }
        told["mounts"] = mounts;
        crafts.push(told);
      }
      Json r = Json::object();
      r["meshes"] = extra_.meshes.size();
      if (!crafts.items().empty()) r["crafts"] = crafts;
      return r;
    }
    if (op == "crafts") return craft::describe_archetypes();
    if (op == "texture") {
      if (a.flag("list", false)) return render::describe_textures();
      const std::string kind = a.text("kind", "");
      const int size = a.integer("size", 512);
      const uint32_t seed = uint32_t(a.num("seed", 1));
      render::Texture t;
      if (a.flag("worn", false)) {
        const Json* on = nullptr;
        for (const Json& j : std::as_const(ctx).record("grime.worn").items())
          if (j.flag("shown", false)) on = &j;
        const auto wear = ctx.tables.find("grime.wear");
        const int cells = on ? on->integer("cells", 0) : 0;
        if (!on || wear == ctx.tables.end() || wear->second.data.size() != size_t(cells) * size_t(cells) * 9) throw Error("nothing is worn; ask grime.wear first");
        t = render::worn_texture(kind, size, seed, wear->second.data, cells, on->num("size", 1));
      } else t = render::texture(kind, size, seed);
      Json r = Json::object();
      r["size"] = t.size, r["span"] = t.span, r["relief"] = t.relief;
      Table& to = ctx.tables["render.texture"];
      to.comps = render::kTexel, to.data = std::move(t.data);
      return r;
    }
    if (op == "image") return image(ctx, a);
    if (op == "lampshades") return lampshades(ctx, a);
    throw Error("render has no op '" + op + "'");
  }

  static std::function<double(double, double)> ground_of(const Context& ctx) {
    return [&ctx](double x, double z) { return double(ctx.height(x, z)); };
  }

  // The tables for a host that draws for itself.
  Json lampshades(Context& ctx, const Json& a) {
    ctx.ensure_size();
    Scene scene;
    if (ctx.gather) ctx.gather(scene);
    if (scene.meshes.empty()) present(ctx, scene);
    std::vector<Lamp> lamps;
    if (a.has("lamps")) {
      if (!a.get("lamps").is_array()) throw Error("lamps must be a list");
      for (const Json& o : a.get("lamps").items()) {
        Lamp l;
        const Json& at = o.get("at");
        if (!at.is_array() || at.size() != 3) throw Error("a lamp needs at: [x, y, z]");
        for (size_t i = 0; i < 3; ++i) l.at[i] = float(at[i].number());
        l.cast = 1, l.reach = float(o.num("reach", 0));
        if (!(std::isfinite(l.at[0]) && std::isfinite(l.at[1]) && std::isfinite(l.at[2]) && l.reach > .2f && l.reach <= 200)) throw Error("reach must be in (0.2, 200] metres and at finite");
        lamps.push_back(l);
      }
    } else
      for (const Lamp& l : scene.lamps)
        if (render::Lampshades::suits(l)) lamps.push_back(l);
    const size_t most = size_t(a.integer("most", render::Lampshades::kMost));
    if (most < 1 || most > 256) throw Error("most must be 1..256");
    if (a.has("lamps") && lamps.size() > most) throw Error("more lamps than most");
    if (lamps.size() > most) lamps.resize(most);
    const auto tables = told_shades_.of(scene, lamps, ground_of(ctx));
    Table& to = ctx.tables["render.lampshade"];
    // The same table in the same place as the last time is one the host has.
    const bool follows = told_.size() == tables.size();
    to.comps = 2, to.data.clear();
    Json list = Json::array();
    for (size_t i = 0; i < lamps.size(); ++i) {
      to.data.insert(to.data.end(), tables[i]->begin(), tables[i]->end());
      Json o = Json::object();
      o["at"] = Json::list<double>({lamps[i].at[0], lamps[i].at[1], lamps[i].at[2]}), o["reach"] = lamps[i].reach, o["changed"] = !follows || told_[i] != tables[i];
      list.push(std::move(o));
    }
    told_ = tables;
    Json r = Json::object();
    r["round"] = render::Lampshades::kRound, r["along"] = render::Lampshades::kAlong, r["lamps"] = std::move(list);
    return r;
  }

  void present(Context&, Scene& scene) override {
    interiors_.present(scene);
    for (const auto& m : extra_.meshes) scene.add(m);
    for (const auto& [name, list] : extra_.instances) {
      auto& to = scene.instances[name];
      to.insert(to.end(), list.begin(), list.end());
    }
  }

 private:
  Scene extra_;
  Clouds clouds_;
  Smoke smoke_;
  render::Interiors interiors_;
  std::shared_ptr<gpu::Buffer> around_;
  std::map<size_t, std::pair<uint64_t, size_t>> standing_;  // where in it: which block, how long
  size_t rooms_taken_ = 0;  // by the picture being drawn
  render::Lampshades shades_, told_shades_;  // for pictures, and for a host that draws for itself
  std::string mirror_sky_key_;
  std::vector<float> mirror_sky_;
  std::vector<render::Lampshades::Table> told_;  // what the host was last given, lamp by lamp
  ShowerField showers_;

  struct Frame {
    int w, h;
    M4 vp;
    Light light;
    // The sun's shadow, nearest cascade first; the last holds all in view.
    std::vector<Map> cascades;
    Map open;
    Clouds::Shade clouds;
    Around around;
    float gain = 1;  // of the exposure
    // The camera: where it is, where it looks, and how wide the view opens a
    // metre ahead (perspective) or how wide it is (parallel), each way.
    double eye[3] = {0, 0, 0}, look[3] = {0, 0, -1}, wide = 1, high = 1;
    bool parallel = false;
  };

  // Per-instance transform and tint (64 bytes, shared layout with Metal/Vulkan).
  struct InstData {
    float x = 0, y = 0, z = 0, c = 1;       // pos + cos(yaw)
    float sx = 1, sy = 1, sz = 1, sn = 0;   // scale + sin(yaw)
    float r = 1, g = 1, b = 1, film = 0;    // tint + extra film
    // `tall` is the height of the mesh if it leans, else 0. Below 0 it is
    // tilted: lean_x, sn, lean_z and c are then the quaternion of its turn.
    float lean_x = 0, lean_z = 0, tall = 0;
    // Slope along x and z in steps of 1/512, 12 bits each in a whole number; 0 for level.
    float slope = 0;
    void lie(float along_x, float along_z) {
      auto part = [](float v) { return std::floor(std::clamp(v, -3.9f, 3.9f) * 512 + 2048.5f); };
      slope = along_x == 0 && along_z == 0 ? 0 : part(along_x) * 4096 + part(along_z);
    }
    V3 tilt(V3 p) const { return Rotation{{lean_x, sn, lean_z}, c}.rotate(p); }
    float rise_x() const { return slope > 0 ? (std::floor(slope / 4096) - 2048) / 512 : 0; }
    float rise_z() const { return slope > 0 ? (slope - std::floor(slope / 4096) * 4096 - 2048) / 512 : 0; }
  };
  static_assert(sizeof(InstData) == 64);

  static inline void xform_pos(const float* src, const InstData& in, float out[3]) {
    float x = src[0] * in.sx, y = src[1] * in.sy, z = src[2] * in.sz;
    if (in.tall < 0) {
      const V3 to = in.tilt({x, y, z});
      out[0] = float(to.x) + in.x, out[1] = float(to.y + in.rise_x() * to.x + in.rise_z() * to.z) + in.y, out[2] = float(to.z) + in.z;
      return;
    }
    float rx = in.c * x + in.sn * z, rz = -in.sn * x + in.c * z;
    x = rx + in.x, y += in.y, z = rz + in.z;
    if (in.tall > 0 && y - in.y > 0) {
      const float lean = in.lean_x * in.lean_x + in.lean_z * in.lean_z;
      const float u = std::min(1.f, (y - in.y) / in.tall), bent = u * u * (1.5f - .5f * u);
      x += in.lean_x * bent, z += in.lean_z * bent, y -= .6f * lean * in.tall / (in.tall * in.tall + lean) * bent * bent / std::max(u, .05f);
    }
    out[0] = x, out[1] = y + in.rise_x() * rx + in.rise_z() * rz, out[2] = z;
  }
  static inline void xform_vertex(const float* src, const InstData& in, float dst[kVertex]) {
    float x = src[0] * in.sx, y = src[1] * in.sy, z = src[2] * in.sz;
    float nx = src[3] / in.sx, ny = src[4] / in.sy, nz = src[5] / in.sz;
    float rx = in.c * x + in.sn * z, rz = -in.sn * x + in.c * z;
    float rnx = in.c * nx + in.sn * nz, rnz = -in.sn * nx + in.c * nz;
    if (in.tall < 0) {
      const V3 to = in.tilt({x, y, z}), n = in.tilt({nx, ny, nz});
      rx = float(to.x), y = float(to.y), rz = float(to.z), rnx = float(n.x), ny = float(n.y), rnz = float(n.z);
    }
    x = rx + in.x, y += in.y, z = rz + in.z;
    nx = rnx, nz = rnz;
    if (in.tall > 0 && y - in.y > 0) {
      const float lean = in.lean_x * in.lean_x + in.lean_z * in.lean_z;
      const float u = std::min(1.f, (y - in.y) / in.tall), bent = u * u * (1.5f - .5f * u), by = (3 * u - 1.5f * u * u) / in.tall;
      x += in.lean_x * bent, z += in.lean_z * bent, y -= .6f * lean * in.tall / (in.tall * in.tall + lean) * bent * bent / std::max(u, .05f);
      ny -= by * (nx * in.lean_x + nz * in.lean_z);
    }
    const float up_x = in.rise_x(), up_z = in.rise_z();
    dst[0] = x, dst[1] = y + up_x * rx + up_z * rz, dst[2] = z;
    dst[3] = nx - up_x * ny, dst[4] = ny, dst[5] = nz - up_z * ny;
    dst[6] = src[6] * in.r, dst[7] = src[7] * in.g, dst[8] = src[8] * in.b;
    dst[9] = src[9] + in.film;
    dst[10] = src[10], dst[11] = src[11], dst[12] = src[12], dst[13] = src[13];
  }

  // Instanced scene geometry: each unique mesh (or unique posed skin bucket) is
  // stored once in local space in `vertices`, and drawn via `view_draws` and
  // `shadow_draws` referencing per-instance transforms in `instances`.
  class Triangles {
   public:
    struct Bounds {
      float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    };
    std::vector<float> vertices;         // unique local vertices, kVertex floats each
    std::vector<InstData> instances;     // [0] is identity for non-instanced meshes
    std::vector<gpu::Draw> view_draws;   // visible draws
    std::vector<gpu::Draw> shadow_draws; // visible + hidden shadow casters
    std::vector<Bounds> view_bounds;     // local AABB per view draw
    std::vector<Bounds> shadow_bounds;   // local AABB per shadow draw
    bool wet = false;                    // whether any drawn object has water on it

    size_t view_triangles() const {
      size_t n = 0;
      for (const auto& dr : view_draws) n += size_t(dr.vertex_count / 3) * dr.instance_count;
      return n;
    }
    size_t unique_triangles() const { return vertices.size() / kTriangle; }
    size_t view_instances() const {
      size_t n = 0;
      for (const auto& dr : view_draws) n += dr.instance_count;
      return n;
    }

    Triangles(const Scene& scene, const M4& vp) : vp_(vp) {
      instances.push_back(InstData{});  // identity instance at index 0
      for (bool casts : {false, true}) {
        for (const Mesh& m : scene.meshes) {
          if (m.casts_shadow != casts || m.indices.empty()) continue;
          auto it = scene.instances.find(m.name);
          if (it == scene.instances.end()) {
            const Slot slot = slot_of(m, {-1, 0, 0, 0, {}});
            gpu::Draw dr{slot.first_vertex, slot.vertex_count, 0, 1};
            view_draws.push_back(dr), view_bounds.push_back(slot.bounds);
            if (casts) shadow_draws.push_back(dr), shadow_bounds.push_back(slot.bounds);
            continue;
          }
          double reach = 0;  // farthest vertex from the instance's origin
          for (size_t i = 0; i + 2 < m.positions.size(); i += 3)
            reach = std::max(reach, std::hypot(double(m.positions[i]), double(m.positions[i + 1]), double(m.positions[i + 2])));
          std::map<PoseKey, std::vector<InstData>> buckets;
          for (const Instance& s : it->second) {
            double r = reach * std::max({s.sx, s.sy, s.sz}) * (1 + std::hypot(s.rise_x, s.rise_z)) + 1 + std::hypot(s.lean_x, s.lean_z);
            if (in_view(s, r)) buckets[pose_key(m, s)].push_back(pack_inst(m, s));
            else if (casts) hidden_.push_back({&m, &s, r});
          }
          for (auto& [key, list] : buckets) {
            const Slot slot = slot_of(m, key);
            const uint32_t first = uint32_t(instances.size()), count = uint32_t(list.size());
            instances.insert(instances.end(), list.begin(), list.end());
            gpu::Draw dr{slot.first_vertex, slot.vertex_count, first, count};
            view_draws.push_back(dr), view_bounds.push_back(slot.bounds);
            if (casts) shadow_draws.push_back(dr), shadow_bounds.push_back(slot.bounds);
          }
        }
      }
    }
    // Adds the casters outside the view for which the test holds.
    template <class Test>
    void add_hidden(Test test) {
      std::map<std::pair<const Mesh*, PoseKey>, std::vector<InstData>> buckets;
      for (const auto& h : hidden_)
        if (test(*h.s, h.r)) buckets[{h.m, pose_key(*h.m, *h.s)}].push_back(pack_inst(*h.m, *h.s));
      for (auto& [mp, list] : buckets) {
        const Slot slot = slot_of(*mp.first, mp.second);
        const uint32_t first = uint32_t(instances.size()), count = uint32_t(list.size());
        instances.insert(instances.end(), list.begin(), list.end());
        shadow_draws.push_back(gpu::Draw{slot.first_vertex, slot.vertex_count, first, count});
        shadow_bounds.push_back(slot.bounds);
      }
    }

   private:
    struct Hidden {
      const Mesh* m;
      const Instance* s;
      double r;
    };
    struct Slot {
      uint32_t first_vertex = 0, vertex_count = 0;
      Bounds bounds;
    };
    using PoseKey = std::tuple<int, int, int, int, std::string>;  // the last: weights of the morphs, a byte each
    using Posed = std::pair<std::vector<float>, std::vector<float>>;
    M4 vp_;
    std::vector<Hidden> hidden_;
    std::map<std::pair<const Mesh*, PoseKey>, Slot> slots_;
    std::map<const Mesh*, float> tops_;

    float top_of(const Mesh& m) {
      auto [it, added] = tops_.emplace(&m, 0.f);
      if (added)
        for (size_t i = 1; i < m.positions.size(); i += 3) it->second = std::max(it->second, m.positions[i]);
      return it->second;
    }

    bool in_view(const Instance& s, double r) const {
      double clip[4];
      for (int i = 0; i < 4; ++i) clip[i] = vp_[i] * s.x + vp_[4 + i] * s.y + vp_[8 + i] * s.z + vp_[12 + i];
      // The sphere about it against each side of the view, whatever the angle.
      auto beyond = [&](int row, double sign) {
        double d = clip[3], n2 = 0;
        if (row < 3) d += sign * clip[row];
        for (int c = 0; c < 3; ++c) {
          const double k = vp_[c * 4 + 3] + (row < 3 ? sign * vp_[c * 4 + row] : 0);
          n2 += k * k;
        }
        return d < -r * std::sqrt(n2);
      };
      return !(beyond(0, 1) || beyond(0, -1) || beyond(1, 1) || beyond(1, -1) || (vp_[3] != 0 || vp_[7] != 0 || vp_[11] != 0 ? beyond(3, 1) : false));
    }

    static PoseKey pose_key(const Mesh& m, const Instance& s) {
      if (!m.skin) return {-1, 0, 0, 0, {}};
      const bool has_clip = s.clip >= 0 && size_t(s.clip) < m.skin->clips.size();
      const bool has_ik = std::fabs(s.foot_l) > 1e-3f || std::fabs(s.foot_r) > 1e-3f;
      std::string mix;
      if (s.mix && s.mix->size() == m.skin->morphs.size())
        for (float w : *s.mix) mix.push_back(char(std::lround(std::clamp(w, 0.f, 1.f) * 64)));
      if (mix.find_first_not_of('\0') == std::string::npos) mix.clear();
      if (!has_clip && !has_ik && mix.empty()) return {-1, 0, 0, 0, {}};
      int step = 0;
      if (has_clip) {
        const Clip& c = m.skin->clips[size_t(s.clip)];
        double f = std::fmod(s.time / std::max(1e-3f, c.duration), 1.0);
        step = int(std::floor((f < 0 ? f + 1 : f) * 32)) % 32;
      }
      const int fl_bin = has_ik ? int(std::lround(s.foot_l * 50.f)) : 0;
      const int fr_bin = has_ik ? int(std::lround(s.foot_r * 50.f)) : 0;
      return {has_clip ? s.clip : -1, step, fl_bin, fr_bin, mix};
    }

    InstData pack_inst(const Mesh& m, const Instance& s) {
      InstData in;
      in.x = s.x, in.y = s.y, in.z = s.z, in.c = std::cos(s.yaw);
      in.sx = s.sx, in.sy = s.sy, in.sz = s.sz, in.sn = std::sin(s.yaw);
      in.r = s.r, in.g = s.g, in.b = s.b, in.film = s.film;
      in.lean_x = s.lean_x, in.lean_z = s.lean_z, in.lie(s.rise_x, s.rise_z);
      const float lean = s.lean_x * s.lean_x + s.lean_z * s.lean_z;
      in.tall = lean > 0 ? top_of(m) * s.sy : 0;
      if (s.tilted()) {
        const Rotation q = turned(s.yaw, s.pitch, s.roll);
        in.lean_x = float(q.v.x), in.sn = float(q.v.y), in.lean_z = float(q.v.z), in.c = float(q.w), in.tall = -1;
      }
      wet |= s.film > 0;
      return in;
    }

    Slot slot_of(const Mesh& m, const PoseKey& key) {
      auto it = slots_.find({&m, key});
      if (it != slots_.end()) return it->second;
      Posed pn;
      const bool use_pose = m.skin && (std::get<0>(key) >= 0 || std::get<2>(key) != 0 || std::get<3>(key) != 0 || !std::get<4>(key).empty());
      if (use_pose) {
        const int clip = std::get<0>(key), step = std::get<1>(key), fl_bin = std::get<2>(key), fr_bin = std::get<3>(key);
        double t_sample = clip >= 0 ? step / 32.0 * m.skin->clips[size_t(clip)].duration : 0.0;
        Pose pose = pose_of(*m.skin, clip, t_sample);
        if (fl_bin != 0 || fr_bin != 0) solve_foot_ik(*m.skin, pose, fl_bin * .02f, fr_bin * .02f);
        std::vector<float> mix;
        for (char w : std::get<4>(key)) mix.push_back(float(w) / 64);
        posed(m, pose, pn.first, pn.second, &mix);
      }
      const std::vector<float>& P = use_pose ? pn.first : m.positions;
      const std::vector<float>& N = use_pose ? pn.second : m.normals;
      const bool has_n = N.size() == P.size(), has_c = m.colors.size() == m.positions.size();
      const bool has_f = m.film.size() * 3 == m.positions.size(), has_m = m.materials.size() * 3 == m.positions.size() * 4;
      const bool has_e = m.charge.size() * 3 == m.positions.size() * 2;
      const float own[4] = {m.material.roughness, m.material.metal, m.material.sheen, m.material.specular};
      wet |= has_f && std::any_of(m.film.begin(), m.film.end(), [](float v) { return v > 0; });
      Slot slot;
      slot.first_vertex = uint32_t(vertices.size() / kVertex);
      slot.vertex_count = uint32_t(m.indices.size());
      vertices.reserve(vertices.size() + m.indices.size() * kVertex);
      for (uint32_t idx : m.indices) {
        float x = P[idx * 3], y = P[idx * 3 + 1], z = P[idx * 3 + 2];
        float nx = has_n ? N[idx * 3] : 0, ny = has_n ? N[idx * 3 + 1] : 1, nz = has_n ? N[idx * 3 + 2] : 0;
        float r = has_c ? m.colors[idx * 3] : .7f, g = has_c ? m.colors[idx * 3 + 1] : .7f, b = has_c ? m.colors[idx * 3 + 2] : .7f;
        if (m.glows) nx = ny = nz = 0;  // not lit, see shade()
        if (has_e && m.charge[size_t(idx) * 2] > 0) {
          // Light that runs through a body, at its mean over a breath.
          const float much = m.charge[size_t(idx) * 2] * 1.6f;
          nx = ny = nz = 0, r *= much, g *= much, b *= much;
        }
        const float* mat = has_m ? &m.materials[size_t(idx) * 4] : own;
        slot.bounds.lo[0] = std::min(slot.bounds.lo[0], x), slot.bounds.hi[0] = std::max(slot.bounds.hi[0], x);
        slot.bounds.lo[1] = std::min(slot.bounds.lo[1], y), slot.bounds.hi[1] = std::max(slot.bounds.hi[1], y);
        slot.bounds.lo[2] = std::min(slot.bounds.lo[2], z), slot.bounds.hi[2] = std::max(slot.bounds.hi[2], z);
        vertices.insert(vertices.end(), {x, y, z, nx, ny, nz, r, g, b, has_f ? m.film[idx] : 0.f, mat[0] + (m.thin ? kThin : 0), mat[1], mat[2], mat[3]});
      }
      slots_.emplace(std::make_pair(&m, key), slot);
      return slot;
    }
  };

  // Extent of the visible ground and objects along three axes.
  struct Extent {
    double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
    void add(const double axes[3][3], const float* p) {
      for (int i = 0; i < 3; ++i) {
        double d = axes[i][0] * p[0] + axes[i][1] * p[1] + axes[i][2] * p[2];
        lo[i] = std::min(lo[i], d), hi[i] = std::max(hi[i], d);
      }
    }
  };

  // Fits the sun's cascades and the sky map (straight down) to what the camera
  // sees, and collects every caster that reaches into them. The last cascade
  // holds all that is in view. The others each hold a slice of the view in
  // depth, as a ball about it, so that they keep their size as the camera
  // turns; they move by whole texels, so that the edges of shadows hold still.
  static void place_maps(Frame& fr, Triangles& tris, int shadow_size, int cascades, double occlusion, const std::vector<V3>* box = nullptr) {
    const float* s = fr.light.sun;
    double sl = std::sqrt(double(s[0]) * s[0] + s[1] * s[1] + s[2] * s[2]);
    double across = std::hypot(s[0], s[2]);
    double sun[3][3] = {{1, 0, 0}, {0, 0, 1}, {0, 1, 0}}, up[3][3] = {{1, 0, 0}, {0, 0, 1}, {0, 1, 0}};
    if (across > 1e-6) {
      double d[3] = {s[0] / sl, s[1] / sl, s[2] / sl}, r[3] = {s[2] / across, 0, -s[0] / across};
      for (int i = 0; i < 3; ++i) sun[0][i] = r[i], sun[2][i] = d[i];
      sun[1][0] = d[1] * r[2] - d[2] * r[1], sun[1][1] = d[2] * r[0] - d[0] * r[2], sun[1][2] = d[0] * r[1] - d[1] * r[0];
    }
    Extent along, above;
    double near = 1e30, far = 0;  // metres along the view to what is in it
    const M4& m = fr.vp;
    auto add_point = [&](const float p[3]) {
      along.add(sun, p), above.add(up, p);
      double d = 0;
      for (int i = 0; i < 3; ++i) d += (p[i] - fr.eye[i]) * fr.look[i];
      near = std::min(near, d), far = std::max(far, d);
    };
    if (box)  // the corners of what is to be covered, whatever looks at it
      for (const V3& c : *box) {
        const float p[3] = {float(c.x), float(c.y), float(c.z)};
        add_point(p);
      }
    for (size_t di = 0; !box && di < tris.view_draws.size(); ++di) {
      const gpu::Draw& dr = tris.view_draws[di];
      if (dr.instance_count == 1) {
        const InstData& in = tris.instances[dr.first_instance];
        for (uint32_t v0 = dr.first_vertex, end = dr.first_vertex + dr.vertex_count; v0 + 3 <= end; v0 += 3) {
          float p[3][3];
          int out = 31;
          for (int v = 0; v < 3; ++v) {
            xform_pos(&tris.vertices[size_t(v0 + v) * kVertex], in, p[v]);
            double x = m[0] * p[v][0] + m[4] * p[v][1] + m[8] * p[v][2] + m[12], y = m[1] * p[v][0] + m[5] * p[v][1] + m[9] * p[v][2] + m[13];
            double w = m[3] * p[v][0] + m[7] * p[v][1] + m[11] * p[v][2] + m[15];
            out &= (x < -w) | (x > w) << 1 | (y < -w) << 2 | (y > w) << 3 | (w <= 0) << 4;
          }
          if (out) continue;
          for (int v = 0; v < 3; ++v) add_point(p[v]);
        }
      } else {
        const Triangles::Bounds& b = tris.view_bounds[di];
        for (uint32_t ii = 0; ii < dr.instance_count; ++ii) {
          const InstData& in = tris.instances[dr.first_instance + ii];
          for (int c = 0; c < 8; ++c) {
            float loc[3] = {(c & 1) ? b.hi[0] : b.lo[0], (c & 2) ? b.hi[1] : b.lo[1], (c & 4) ? b.hi[2] : b.lo[2]}, p[3];
            xform_pos(loc, in, p);
            add_point(p);
          }
        }
      }
    }
    if (along.hi[0] < along.lo[0]) return;  // nothing in view
    const double rim = kReach[3];
    for (int i = 0; i < 2; ++i) above.lo[i] -= rim, above.hi[i] += rim;
    auto reaches = [](const Extent& e, const double axes[3][3], const Instance& in, double r) {
      double at[3];
      for (int i = 0; i < 3; ++i) at[i] = axes[i][0] * in.x + axes[i][1] * in.y + axes[i][2] * in.z;
      return at[0] + r > e.lo[0] && at[0] - r < e.hi[0] && at[1] + r > e.lo[1] && at[1] - r < e.hi[1] && at[2] + r > e.lo[2];
    };
    tris.add_hidden([&](const Instance& in, double r) {
      return (shadow_size && reaches(along, sun, in, r)) || (occlusion > 0 && reaches(above, up, in, r));
    });
    // Depth covers the casters as well.
    auto deepen = [&](Extent& e, const double axes[3][3]) {
      for (size_t di = 0; di < tris.shadow_draws.size(); ++di) {
        const gpu::Draw& dr = tris.shadow_draws[di];
        const Triangles::Bounds& b = tris.shadow_bounds[di];
        for (uint32_t ii = 0; ii < dr.instance_count; ++ii) {
          const InstData& in = tris.instances[dr.first_instance + ii];
          for (int c = 0; c < 8; ++c) {
            float loc[3] = {(c & 1) ? b.hi[0] : b.lo[0], (c & 2) ? b.hi[1] : b.lo[1], (c & 4) ? b.hi[2] : b.lo[2]}, p[3];
            xform_pos(loc, in, p);
            double d = axes[2][0] * p[0] + axes[2][1] * p[1] + axes[2][2] * p[2];
            e.lo[2] = std::min(e.lo[2], d), e.hi[2] = std::max(e.hi[2], d);
          }
        }
      }
    };
    // A map `side` metres across about (cx, cy) on the first two axes.
    auto square = [](const Extent& e, const double axes[3][3], int size, double cx, double cy, double texel, double strength) {
      Map map;
      double range = (e.hi[2] - e.lo[2]) * 1.01 + .1, top = e.hi[2] + range * .004;
      float* rows[2] = {map.x, map.y};
      const double centre[2] = {cx, cy};
      for (int i = 0; i < 2; ++i) {
        for (int j = 0; j < 3; ++j) rows[i][j] = float(axes[i][j] / texel);
        rows[i][3] = float(size / 2.0 - centre[i] / texel);
      }
      for (int j = 0; j < 3; ++j) map.z[j] = float(-axes[2][j] / range);
      map.z[3] = float(top / range);
      map.size = float(size), map.texel = float(texel), map.strength = float(strength), map.range = float(range);
      return map;
    };
    auto fit = [&](const Extent& e, const double axes[3][3], int size, double strength) {
      double side = std::max({e.hi[0] - e.lo[0], e.hi[1] - e.lo[1], 1.0}) * 1.01;
      const double texel = side / (size - 4);
      const double cx = std::round((e.lo[0] + e.hi[0]) * .5 / texel) * texel;
      const double cy = std::round((e.lo[1] + e.hi[1]) * .5 / texel) * texel;
      return square(e, axes, size, cx, cy, texel, strength);
    };
    if (shadow_size) {
      deepen(along, sun);
      const Map all = fit(along, sun, shadow_size, 1);
      // Slices split between even and growing steps, three to one.
      near = std::max(near, .5), far = std::max(far, near * 1.001);
      const double whole = all.texel * (shadow_size - 4);
      double from = near;
      for (int k = 1; k < cascades; ++k) {
        const double u = double(k) / cascades, to = .75 * near * std::pow(far / near, u) + .25 * (near + (far - near) * u);
        // The ball about the slice: its centre on the axis of the view.
        double centre, radius;
        if (fr.parallel) {
          centre = (from + to) / 2, radius = std::hypot((to - from) / 2, std::hypot(fr.wide, fr.high));
        } else {
          const double k2 = fr.wide * fr.wide + fr.high * fr.high;
          centre = std::min(to, (from + to) / 2 * (1 + k2));
          radius = std::sqrt(std::max((to - centre) * (to - centre) + k2 * to * to, (from - centre) * (from - centre) + k2 * from * from));
        }
        radius = std::exp2(std::ceil(std::log2(radius) * 2) / 2);  // coarse power-of-sqrt(2) steps reduce cascade jumping
        const double side = 2 * radius;
        if (side >= whole * .7) break;
        const double texel = side / (shadow_size - 16);
        double c[2];
        for (int i = 0; i < 2; ++i) {
          double at = 0;
          for (int j = 0; j < 3; ++j) at += sun[i][j] * (fr.eye[j] + fr.look[j] * centre);
          c[i] = std::round(at / texel) * texel;
        }
        fr.cascades.push_back(square(along, sun, shadow_size, c[0], c[1], texel, 1));
        from = to;
      }
      fr.cascades.push_back(all);
    }
    if (occlusion > 0) {
      deepen(above, up);
      fr.open = fit(above, up, 2048, occlusion);
    }
  }

  // The cascades and their depths, laid out as surface.inl reads them.
  static void sun_table(const Frame& fr, float* out) {
    out[0] = float(fr.cascades.size()), out[1] = fr.cascades.empty() ? 0 : fr.cascades[0].size, out[2] = .1f, out[3] = 0;
    for (size_t k = 0; k < 4; ++k) {
      float* c = out + 4 + 16 * k;
      if (k < fr.cascades.size()) std::memcpy(c, &fr.cascades[k], sizeof(Map)), c[14] = 0;
      else std::fill(c, c + 16, 0.f);
    }
  }
  static constexpr size_t kSunHead = 68;

  // Depth of the casters as the map sees them.
  static std::vector<float> draw_map(const Map& map, const Triangles& tris) {
    const int n = int(map.size);
    std::vector<float> depth(size_t(n) * n, 1.f);
    for (const gpu::Draw& dr : tris.shadow_draws)
      for (uint32_t ii = 0; ii < dr.instance_count; ++ii) {
        const InstData& in = tris.instances[dr.first_instance + ii];
        for (uint32_t v0 = dr.first_vertex, end = dr.first_vertex + dr.vertex_count; v0 + 3 <= end; v0 += 3) {
          float p[3], q[3][3];
          for (int v = 0; v < 3; ++v) xform_pos(&tris.vertices[size_t(v0 + v) * kVertex], in, p), map.project(p, q[v]);
          double area = double(q[1][0] - q[0][0]) * (q[2][1] - q[0][1]) - double(q[2][0] - q[0][0]) * (q[1][1] - q[0][1]);
          if (std::fabs(area) < 1e-12) continue;
          int x0 = int(std::ceil(std::max(0.f, std::min({q[0][0], q[1][0], q[2][0]})) - .5f)), x1 = int(std::min(n - 1.f, std::max({q[0][0], q[1][0], q[2][0]})));
          int y0 = int(std::ceil(std::max(0.f, std::min({q[0][1], q[1][1], q[2][1]})) - .5f)), y1 = int(std::min(n - 1.f, std::max({q[0][1], q[1][1], q[2][1]})));
          for (int y = std::max(0, y0); y <= y1; ++y)
            for (int x = std::max(0, x0); x <= x1; ++x) {
              double px = x + .5, py = y + .5;
              double w0 = ((q[1][0] - px) * (q[2][1] - py) - (q[2][0] - px) * (q[1][1] - py)) / area;
              double w1 = ((q[2][0] - px) * (q[0][1] - py) - (q[0][0] - px) * (q[2][1] - py)) / area;
              double w2 = 1 - w0 - w1;
              if (w0 < 0 || w1 < 0 || w2 < 0) continue;
              float& d = depth[size_t(y) * n + x];
              d = std::min(d, float(w0 * q[0][2] + w1 * q[1][2] + w2 * q[2][2]));
            }
        }
      }
    return depth;
  }

  // Share of the sky seen from a point: the horizon in eight directions, read
  // from the map of the scene from above.
  static float skylit(const Map& map, const std::vector<float>& depth, const float* p, const float* n) {
    const int size = int(map.size);
    if (!size) return 1;
    static const auto dirs = [] {
      std::array<std::array<float, 2>, 8> d;
      for (int k = 0; k < 8; ++k) d[size_t(k)] = {std::cos((k + .5f) * .78539816f), std::sin((k + .5f) * .78539816f)};
      return d;
    }();
    float at[3], q[3], hidden = 0;
    for (int i = 0; i < 3; ++i) at[i] = p[i] + n[i] * 1.5f * map.texel;
    map.project(at, q);
    for (const auto& dir : dirs) {
      float best = 0;
      for (float r : kReach) {
        int x = int(std::floor(q[0] + dir[0] * r / map.texel)), y = int(std::floor(q[1] + dir[1] * r / map.texel));
        if (x < 0 || y < 0 || x >= size || y >= size) continue;
        float rise = (q[2] - depth[size_t(y) * size + x]) * map.range;
        if (rise <= 0) continue;
        float facing = (dir[0] * r * n[0] + rise * n[1] + dir[1] * r * n[2]) / std::sqrt(r * r + rise * rise);
        best = std::max(best, facing * (1 - r / 12) * std::min(1.f, rise / .3f));
      }
      hidden += best;
    }
    return 1 - map.strength * hidden / 8;
  }

  // Colour of a point on the triangle at t, weighted q0, q1, q2.
  static void shade(const Frame& fr, const std::vector<float>& sunmap, const std::vector<float>& open, const float* t, float q0, float q1, float q2,
                    float out[3]) {
    light_of(fr, sunmap, open, t, q0, q1, q2, out);
    for (int i = 0; i < 3; ++i) out[i] = std::pow(std::clamp(out[i], 0.f, 1.f), 1 / 2.2f);
  }

  // The light of that point as it reaches the eye, linear, with the gain.
  static void light_of(const Frame& fr, const std::vector<float>& sunmap, const std::vector<float>& open, const float* t, float q0, float q1, float q2,
                       float out[3]) {
    using laws::float3;
    const Light& L = fr.light;
    float a[kVertex];
    for (size_t i = 0; i < kVertex; ++i) a[i] = q0 * t[i] + q1 * t[kVertex + i] + q2 * t[2 * kVertex + i];
    const float *p = a, *col = a + 6;
    float* n = a + 3;
    float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    const bool glows = len < 1e-3f;  // without a normal the colour is light given off, on top of the air before it
    if (!glows) n[0] /= len, n[1] /= len, n[2] /= len;
    float eye[3] = {L.eye[0] - p[0], L.eye[1] - p[1], L.eye[2] - p[2]};
    // Seen from behind: judged by the flat face, not the smooth normal, which
    // may lean away from the eye along a ridge.
    const float *t1 = t + kVertex, *t2 = t1 + kVertex;
    float u[3] = {t1[0] - t[0], t1[1] - t[1], t1[2] - t[2]}, v[3] = {t2[0] - t[0], t2[1] - t[1], t2[2] - t[2]};
    float face[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
    auto dot = [](const float* x, const float* y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
    const bool pane = a[10] > 3.5f;  // a window, see interior.hpp
    if (a[10] > 1.5f) a[10] -= kThin;
    else if (dot(n, face) * dot(face, eye) < 0) n[0] = -n[0], n[1] = -n[1], n[2] = -n[2];
    const float far = std::sqrt(dot(eye, eye)), d = far * L.density;
    float air[3];
    L.air(-dot(eye, L.sun) / std::max(far, 1e-6f), air);
    const float3 at(p[0], p[1], p[2]), way(-eye[0] / far, -eye[1] / far, -eye[2] / far), sunwards(L.sun[0], L.sun[1], L.sun[2]);
    const float3 sun_color(L.sun_color[0], L.sun_color[1], L.sun_color[2]);
    const float* q = fr.around.q.data();
    const laws::float4 fog = laws::mist(q, float3(L.eye[0], L.eye[1], L.eye[2]), way, far, sunwards);
    float3 lit(col[0], col[1], col[2]);
    const float loose = glows ? 0.f : std::min(-a[9] / kLoose, 1.f), snow = loose > .02f ? laws::snowy(lit) : 0.f;
    if (loose > .02f) {
      const laws::float4 fine = laws::combed(q, at, float3(n[0], n[1], n[2]), way * -1, far, loose, snow);
      n[0] = fine.x, n[1] = fine.y, n[2] = fine.z, lit = lit * (1 + fine.w);
    }
    const float3 normal(n[0], n[1], n[2]);
    laws::float4 wet(0, 0, 0, 1);
    if (pane) lit = laws::pane_seen(int(a[10] + kThin - 3.5f), at, way, far, float3(L.sky[0], L.sky[1], L.sky[2]), q);
    else if (!glows) {
      const float cloud = fr.clouds.at(p), shadow = dot(n, L.sun) > 0 ? laws::sunlit(sunmap.data(), at, normal) : 0;
      const float* open_map = reinterpret_cast<const float*>(&fr.open);
      // Light thrown back by the ground falls on what faces down and comes from
      // whatever hides the sky. In shadow only what the sky gave is left of it.
      const float sees = skylit(fr.open, open, p, n), bounce = laws::glow(open_map, open.data(), sunmap.data(), at, normal);
      static const float kEarth[3] = {.27f, .24f, .20f};
      float thrown[3];
      for (int i = 0; i < 3; ++i) {
        const float direct = L.sun_color[i] * std::max(0.f, L.sun[1]) * .95f * cloud, dim = L.sky[i] * .434f;
        thrown[i] = L.ground[i] * (dim + direct * bounce) / std::max(dim + direct, 1e-6f) * std::min(.5f + .5f * col[i] / kEarth[i], 1.f);
      }
      lit = laws::surface_light(q, lit, laws::float4(a[10], a[11], a[12], a[13]), normal, way * -1, sunwards, sun_color * (.95f * shadow * cloud),
                                float3(L.sky[0], L.sky[1], L.sky[2]), float3(thrown[0], thrown[1], thrown[2]), sees, laws::lamplight(q, open_map, open.data(), at, normal));
      if (a[9] > 0) {
        const float high = std::max(0.f, L.sun[1]) * .95f * cloud * .06f;
        wet = laws::shine(q, open_map, open.data(), at, normal, way * -1, far, a[9], sunwards, sun_color * (shadow * cloud),
                          float3(L.ground[0] * .3f + L.sun_color[0] * high, L.ground[1] * .3f + L.sun_color[1] * high, L.ground[2] * .3f + L.sun_color[2] * high));
      }
      if (loose > .02f && snow * shadow > 0) lit = lit + sun_color * (loose * snow * shadow * cloud * laws::glitter(q, at, normal, way * -1, sunwards, far, cloud));
      if (a[9] >= 1.54f && q[32] != 0) {
        const float3 view = way * -1.f;
        const auto optics = laws::coast_shade(at,normal,view,a[9],sunwards,sun_color*(shadow*cloud),
            float3(L.sky[0],L.sky[1],L.sky[2]),q);
        if (optics.w > 0) lit = float3(optics.x,optics.y,optics.z), wet = laws::float4(0,0,0,1);
      }
    }
    const float c3[3] = {lit.x, lit.y, lit.z}, mirrored[3] = {wet.x, wet.y, wet.z}, misty[3] = {fog.x, fog.y, fog.z};
    for (int i = 0; i < 3; ++i) {
      const float f = 1 - std::exp(-d * d * (1 + (kVeil[i] - 1) * L.clear));
      float c = glows ? c3[i] + air[i] * f : c3[i] * wet.w + mirrored[i] + (air[i] - c3[i] * wet.w - mirrored[i]) * f;
      out[i] = (c * fog.w + misty[i]) * fr.gain;
    }
  }

  // Visits every sample that a triangle in view covers: visit(sample, depth,
  // weights of the first two corners, first_vertex, instance_id). What lies
  // behind the eye is cut off first.
  template <class Visit>
  static void raster(const Triangles& all, const M4& m, int w, int h, Visit&& visit) {
    constexpr double kNear = 1e-3;
    struct Corner {
      double c[4], q[3];
    };
    for (const gpu::Draw& dr : all.view_draws)
      for (uint32_t ii = 0; ii < dr.instance_count; ++ii) {
        const uint32_t inst_id = dr.first_instance + ii;
        const InstData& in = all.instances[inst_id];
        for (uint32_t v0 = dr.first_vertex, end = dr.first_vertex + dr.vertex_count; v0 + 3 <= end; v0 += 3) {
          Corner in_c[3], cut[4];
          int kept = 0;
          for (uint32_t v = 0; v < 3; ++v) {
            float p[3];
            xform_pos(&all.vertices[size_t(v0 + v) * kVertex], in, p);
            for (size_t i = 0; i < 4; ++i) in_c[v].c[i] = m[i] * p[0] + m[4 + i] * p[1] + m[8 + i] * p[2] + m[12 + i];
            for (size_t i = 0; i < 3; ++i) in_c[v].q[i] = i == v;
          }
          for (size_t v = 0; v < 3; ++v) {
            const Corner &a = in_c[v], &b = in_c[(v + 1) % 3];
            if (a.c[3] > kNear) cut[kept++] = a;
            if ((a.c[3] > kNear) != (b.c[3] > kNear)) {
              const double k = (kNear - a.c[3]) / (b.c[3] - a.c[3]);
              Corner& o = cut[kept++];
              for (int i = 0; i < 4; ++i) o.c[i] = a.c[i] + k * (b.c[i] - a.c[i]);
              for (int i = 0; i < 3; ++i) o.q[i] = a.q[i] + k * (b.q[i] - a.q[i]);
            }
          }
          for (int part = 1; part + 1 < kept; ++part) {
            const Corner* c[3] = {&cut[0], &cut[part], &cut[part + 1]};
            double sx[3], sy[3], sz[3], iw[3];
            for (int v = 0; v < 3; ++v) iw[v] = 1 / c[v]->c[3], sx[v] = (c[v]->c[0] * iw[v] * .5 + .5) * w, sy[v] = (1 - (c[v]->c[1] * iw[v] * .5 + .5)) * h, sz[v] = c[v]->c[2] * iw[v];
            const double area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
            if (std::fabs(area) < 1e-12) continue;
            const int x0 = int(std::floor(clamp(std::min({sx[0], sx[1], sx[2]}), 0, w))), x1 = int(std::ceil(clamp(std::max({sx[0], sx[1], sx[2]}), -1, w - 1)));
            const int y0 = int(std::floor(clamp(std::min({sy[0], sy[1], sy[2]}), 0, h))), y1 = int(std::ceil(clamp(std::max({sy[0], sy[1], sy[2]}), -1, h - 1)));
            for (int y = y0; y <= y1; ++y)
              for (int x = x0; x <= x1; ++x) {
                const double px = x + .5, py = y + .5;
                const double w0 = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) / area, w1 = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) / area, w2 = 1 - w0 - w1;
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                const double z = w0 * sz[0] + w1 * sz[1] + w2 * sz[2];
                if (z < -1) continue;
                const double k[3] = {w0 * iw[0], w1 * iw[1], w2 * iw[2]}, all_k = k[0] + k[1] + k[2];
                double q[2] = {0, 0};
                for (int v = 0; v < 3; ++v)
                  for (int i = 0; i < 2; ++i) q[i] += k[v] / all_k * c[v]->q[i];
                visit(size_t(y) * size_t(w) + size_t(x), z, q[0], q[1], v0, inst_id);
              }
          }
        }
      }
  }

  // Depth maps of the sun's cascades, behind their table, and of the sky.
  static void draw_maps(const Frame& fr, const Triangles& all, std::vector<float>& sunmap, std::vector<float>& open) {
    sunmap.resize(kSunHead);
    sun_table(fr, sunmap.data());
    for (const Map& c : fr.cascades) {
      const std::vector<float> depth = draw_map(c, all);
      sunmap.insert(sunmap.end(), depth.begin(), depth.end());
    }
    if (fr.open.size > 0) open = draw_map(fr.open, all);
  }

  static void cpu(const Frame& fr, const Triangles& all, int ss, std::vector<float>& rgba) {
    std::vector<float> sunmap, open;
    draw_maps(fr, all, sunmap, open);
    const int W = fr.w * ss, H = fr.h * ss;
    // Nearest triangle per sample first, colour afterwards.
    struct Hit {
      float depth = 2, q0 = 0, q1 = 0;
      uint32_t first_v = ~0u, inst_id = 0;
    };
    std::vector<Hit> hits(size_t(W) * H);
    raster(all, fr.vp, W, H, [&](size_t at, double z, double q0, double q1, uint32_t first_v, uint32_t inst_id) {
      if (z < hits[at].depth) hits[at] = {float(z), float(q0), float(q1), first_v, inst_id};
    });
    rgba.assign(size_t(fr.w) * fr.h * 4, 0.f);
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const Hit& hit = hits[size_t(y) * W + x];
        if (hit.first_v == ~0u) continue;
        float tri[kTriangle];
        const InstData& in = all.instances[hit.inst_id];
        for (uint32_t v = 0; v < 3; ++v) xform_vertex(&all.vertices[size_t(hit.first_v + v) * kVertex], in, tri + v * kVertex);
        float c[3], *o = &rgba[(size_t(y / ss) * fr.w + x / ss) * 4];
        shade(fr, sunmap, open, tri, hit.q0, hit.q1, 1 - hit.q0 - hit.q1, c);
        o[0] += c[0], o[1] += c[1], o[2] += c[2], o[3] += 1;
      }
    for (float& v : rgba) v /= float(ss * ss);  // premultiplied coverage
  }

  // The table in a buffer of the device. The buffer is kept, and a block that
  // already stands at its place is not written again.
  std::shared_ptr<gpu::Buffer> table_of(const Around& a) {
    const size_t bytes = a.size() * 4;
    if (!around_ || around_->bytes < bytes) around_ = gpu::buffer(bytes + bytes / 4), standing_.clear();
    float* to = static_cast<float*>(around_->data);
    std::memcpy(to, a.q.data(), a.q.size() * 4);
    // Whatever is written over stands no more.
    const auto over = [&](size_t from, size_t until) {
      for (auto it = standing_.begin(); it != standing_.end();)
        it = it->first < until && it->first + it->second.second > from ? standing_.erase(it) : std::next(it);
    };
    over(0, a.q.size());
    for (const Around::Block& b : a.tail) {
      const auto it = standing_.find(b.at);
      if (it != standing_.end() && it->second.first == b.id) continue;
      over(b.at, b.at + b.data->size());
      std::memcpy(to + b.at, b.data->data(), b.data->size() * 4);
      standing_[b.at] = {b.id, b.data->size()};
    }
    return around_;
  }

  bool gpu(Context& ctx, const Frame& fr, const Triangles& all, std::vector<float>& rgba) {
    std::string err;
    static std::shared_ptr<gpu::Program> program;
    if (!program) program = gpu::compile(kMetal.c_str(), &err, "render");
    if (!program) throw Error(err);
    const size_t verts = all.vertices.size() / kVertex;
    if (verts > 0xFFFFFFFFu) throw Error("scene too large for one draw");
    auto vb = gpu::buffer(std::max<size_t>(all.vertices.size() * 4, 64));
    if (!all.vertices.empty()) std::memcpy(vb->data, all.vertices.data(), all.vertices.size() * 4);
    auto instb = gpu::buffer(std::max<size_t>(all.instances.size() * sizeof(InstData), 64));
    if (!all.instances.empty()) std::memcpy(instb->data, all.instances.data(), all.instances.size() * sizeof(InstData));
    auto draw = [&](const Map& map) {
      size_t n = size_t(map.size);
      auto out = gpu::buffer(std::max<size_t>(n * n * 4, 64));
      if (!n) return out;
      auto at = gpu::buffer(sizeof map);
      std::memcpy(at->data, &map, sizeof map);
      if (!gpu::depth_map(*program, "map_vs", *vb, *instb, all.shadow_draws, *at, int(n), *out, &err)) throw Error(err);
      return out;
    };
    auto open = draw(fr.open);
    const size_t side = fr.cascades.empty() ? 0 : size_t(fr.cascades[0].size);
    auto sunmap = gpu::buffer((kSunHead + fr.cascades.size() * side * side) * 4);
    float* table = static_cast<float*>(sunmap->data);
    sun_table(fr, table);
    for (size_t k = 0; k < fr.cascades.size(); ++k) {
      auto depth = draw(fr.cascades[k]);
      std::memcpy(table + kSunHead + k * side * side, depth->data, side * side * 4);
    }
    auto ub = gpu::buffer(16 * 4 + 6 * 16 + sizeof(Map) + 6 * 16);
    float* u = static_cast<float*>(ub->data);
    for (int i = 0; i < 16; ++i) u[i] = float(fr.vp[i]);
    const Light& L = fr.light;
    float rows[6][4] = {{L.eye[0], L.eye[1], L.eye[2], fr.gain}, {L.sun[0], L.sun[1], L.sun[2], 0}, {L.sky[0], L.sky[1], L.sky[2], 0},
                        {L.ground[0], L.ground[1], L.ground[2], 0}, {L.sun_color[0], L.sun_color[1], L.sun_color[2], 0},
                        {L.fog[0], L.fog[1], L.fog[2], L.density}};
    std::memcpy(u + 16, rows, sizeof rows);
    std::memcpy(u + 40, &fr.open, sizeof(Map));
    std::memcpy(u + 56, fr.clouds.window, 16), std::memcpy(u + 60, fr.clouds.slant, 16);
    const float air[4][4] = {{L.even[0], L.even[1], L.even[2], 0}, {L.gas[0], L.gas[1], L.gas[2], 0}, {L.haze[0], L.haze[1], L.haze[2], 0}, {L.rim[0], L.rim[1], L.rim[2], L.clear}};
    std::memcpy(u + 64, air, sizeof air);
    auto shade = gpu::buffer(std::max<size_t>(fr.clouds.light.size() * 4, 64));
    std::memcpy(shade->data, fr.clouds.light.data(), fr.clouds.light.size() * 4);
    const auto around = table_of(fr.around);
    const float clear[4] = {0, 0, 0, 0};
    std::vector<uint8_t> px;
    if (!gpu::raster(*program, "vs", "fs", *vb, *instb, all.view_draws, *ub, fr.w, fr.h, clear, px, &err, {sunmap.get(), open.get(), shade.get(), around.get()})) {
      ctx.notes.push_back("render gpu failed: " + err);
      return false;
    }
    rgba.resize(px.size());
    for (size_t i = 0; i < px.size(); ++i) rgba[i] = px[i] / 255.f;
    return true;
  }

  // What lies behind the clouds.
  struct Heaven {
    double sun[3] = {0, 1, 0}, moon[3] = {0, -1, 0}, moon_light = 0;
    double open = 1;  // how much of it shows through overcast and fog
    double pole[3] = {0, 1, 0}, spring[3] = {1, 0, 0};  // how the stars have turned
    bool stars = false;
    double ice = 0, drift = 0;  // crystals of ice in the air, 0..1; how far the high streaks have moved
  };
  // The sky: air lit by the sun and, at night, by the moon, with their discs;
  // towards the ground it passes into the fog.
  class Firmament {
   public:
    Firmament(const Heaven& o, const Light& L) : o_(o), L_(L), light_(daylight_at(o.sun[1])), day_(o.sun[1]), night_(std::max(0.0, o.moon[1])) {
      // Moonlight looks blue to the eye.
      moon_glow_ = o.moon[1] > 0 ? 2.2 * o.moon_light * (1 - light_.day) * clamp(o.moon[1] * 8, 0, 1) : 0;
      sunbeam(std::max(0.0, o.sun[1]), beam_);
      starry_ = o.stars && o.open > 0 ? (1 - eased((o.sun[1] + .28) / .22)) * (1 - .6 * clamp(moon_glow_ / 2.2, 0, 1)) : 0;
      for (int i = 0; i < 3; ++i) third_[i] = o.pole[(i + 1) % 3] * o.spring[(i + 2) % 3] - o.pole[(i + 2) % 3] * o.spring[(i + 1) % 3];
    }
    // `pixel` is how wide one is in radians; 0 leaves the discs out.
    void at(const double d[3], double pixel, float out[3]) const {
      double s = 0, m = 0;
      for (int i = 0; i < 3; ++i) s += d[i] * o_.sun[i], m += d[i] * o_.moon[i];
      auto disc = [pixel](double along, double radius) { return clamp((radius - std::acos(clamp(along, -1, 1))) / pixel + .5, 0, 1); };
      const double up = std::max(0.0, d[1]), veil = d[1] < 0 ? 1 - .7 * std::exp(d[1] / .12) : .3 * std::exp(-up / .035);
      double c[3] = {0, 0, 0}, pale[3] = {0, 0, 0};
      if (o_.open > 0) {
        day_.at(up, s, c);
        if (moon_glow_ > 0) night_.at(up, m, pale);
      }
      const double sun = pixel > 0 && d[1] > 0 ? disc(s, .00465) : 0, full = pixel > 0 && d[1] > 0 && moon_glow_ > 0 ? disc(m, .0052) : 0;
      double lit = 0;
      if (full > 0) {
        // A ball lit by the sun: the side turned to it is bright.
        double out_of = 0, back = std::sqrt(std::max(0.0, 1 - (1 - m * m) / (.0052 * .0052)));
        for (int i = 0; i < 3; ++i) out_of += ((d[i] - o_.moon[i] * m) / .0052 - o_.moon[i] * back) * o_.sun[i];
        lit = full * clamp(out_of * 3, 0, 1);
      }
      double star[3] = {0, 0, 0};
      if (pixel > 0 && starry_ > 0 && d[1] > 0) stars(d, pixel, starry_ * (1 - full) * std::exp(-.22 / (up + .04)), star);
      double ring[3] = {0, 0, 0};
      if (o_.ice > 0 && o_.open > 0 && light_.day > 0 && d[1] > 0) crystals(d, s, ring);
      float far[3];
      L_.air(s, far);
      for (int i = 0; i < 3; ++i) {
        const double dark = .5 * L_.sky[i] * (1 - light_.day);
        double v = 1 - std::exp(-(c[i] * light_.glow + pale[i] * moon_glow_ * (.55 + .3 * i) + beam_[i] * (sun * 40 + ring[i]) * light_.glow));
        v += dark + lit * .9 * (1 - .06 * i) + star[i];
        const double cover = L_.fog[i] + (L_.sky[i] / 1.1 - L_.fog[i]) * eased(up * 2.5);
        v = cover + (v - cover) * o_.open;
        out[i] = float(v + (far[i] - v) * veil);
      }
    }

   private:
    // Six-sided crystals of ice bend light by at least 22 degrees: a ring with
    // a rusty inner edge, a bright spot to either side of the sun and a pillar
    // over it; and streaks of the same ice high up, combed by the wind.
    void crystals(const double d[3], double along, double out[3]) const {
      const double apart = std::acos(clamp(along, -1, 1)) * 180 / M_PI, high = std::asin(clamp(d[1], -1, 1)) * 180 / M_PI, sun = std::asin(clamp(o_.sun[1], -1, 1)) * 180 / M_PI;
      const double flat = std::max(1e-6, std::hypot(d[0], d[2]) * std::hypot(o_.sun[0], o_.sun[2]));
      const double around = std::acos(clamp((d[0] * o_.sun[0] + d[2] * o_.sun[2]) / flat, -1, 1)) * 180 / M_PI, height = high - sun;
      const double side = std::atan2(height, d[0] * o_.sun[2] - d[2] * o_.sun[0] < 0 ? -around : around), patchy = .74 + .22 * std::sin(side * 2.3 + 1) + .16 * std::sin(side * 5.1);
      const double starts[3] = {21.6, 21.85, 22.15}, spots[3] = {21.5, 22.1, 22.9}, fades[3] = {.8, .62, .55}, wide = 1 / std::max(.4, std::sqrt(std::max(0., 1 - o_.sun[1] * o_.sun[1])));
      double ring[3], mean = 0;
      for (int i = 0; i < 3; ++i) {
        const double past = apart - starts[i];
        ring[i] = eased((past + .35) / .65) * std::exp(-.85 * std::max(0., past)), mean += .34 * ring[i];
      }
      const double pillar = std::exp(-around * around / .36) * std::exp(-.3 * std::fabs(height)) * eased((height + 1.5) / 2.5);
      const double x = d[0] / (d[1] + .1), z = d[2] / (d[1] + .1), p = .86 * x - .51 * z + o_.drift, q = .51 * x + .86 * z, bend = layers(p * .55 + 3, q * .55 + 3, 3);
      const double streaks = eased((layers(p * .42 + bend * .8, q * 1.9 + bend * 1.3, 5) + .34 * layers(p * 1.6 + bend * 2, q * 9, 4) - .02) / .6) * eased((d[1] - .02) / .14);
      const double toward = std::max(0., along);
      for (int i = 0; i < 3; ++i) {
        const double beyond = around - spots[i] * wide;
        const double dogs = eased((beyond + .45) / .8) * std::exp(-fades[i] * std::max(0., beyond)) * std::exp(-height * height / .9);
        out[i] = o_.ice * ((mean + (ring[i] - mean) * .62) * .5 * patchy + .5 * dogs + .1 * pillar + .018 * std::exp(-.035 * apart) + .6 * streaks * (.03 + .085 * toward * toward * toward + .5 * std::pow(toward, 60)));
      }
    }
    // Stars, at most one to a cell of a cube about the eye. Their light is
    // what it is: the finer the picture, the brighter its few pixels.
    void stars(const double d[3], double pixel, double seen, double out[3]) const {
      constexpr int kCells = 72;
      const double* axes[3] = {o_.spring, third_, o_.pole};
      double q[3] = {0, 0, 0};
      for (int a = 0; a < 3; ++a)
        for (int i = 0; i < 3; ++i) q[a] += d[i] * axes[a][i];
      const int major = std::fabs(q[0]) > std::fabs(q[1]) ? (std::fabs(q[0]) > std::fabs(q[2]) ? 0 : 2) : (std::fabs(q[1]) > std::fabs(q[2]) ? 1 : 2);
      const double along = std::fabs(q[major]), u = (q[(major + 1) % 3] / along + 1) / 2 * kCells, v = (q[(major + 2) % 3] / along + 1) / 2 * kCells;
      const uint32_t face = uint32_t(major * 2 + (q[major] < 0));
      const double wide = .62 * pixel;  // spread of a star over the picture
      for (int k = 0; k < 4; ++k) {
        const int x = int(std::floor(u - .5)) + (k & 1), y = int(std::floor(v - .5)) + (k >> 1);
        if (x < 0 || y < 0 || x >= kCells || y >= kCells) continue;
        uint32_t h = (face * kCells + uint32_t(y)) * kCells + uint32_t(x) + 1;
        auto draw = [&h] {
          h = h * 747796405u + 2891336453u;
          const uint32_t w = ((h >> ((h >> 28) + 4)) ^ h) * 277803737u;
          return double((w >> 22) ^ w) / 4294967296.0;
        };
        if (draw() > .34) continue;
        double at[3];
        at[major] = q[major] < 0 ? -1 : 1, at[(major + 1) % 3] = (x + draw()) / kCells * 2 - 1, at[(major + 2) % 3] = (y + draw()) / kCells * 2 - 1;
        const double l = std::sqrt(at[0] * at[0] + at[1] * at[1] + at[2] * at[2]);
        double off = 0;
        for (int i = 0; i < 3; ++i) off += (q[i] - at[i] / l) * (q[i] - at[i] / l);
        // Four times as many for every step of two and a half in brightness.
        const double power = std::min(120.0, std::pow(std::max(1e-6, draw()), -.667)), tint = draw();
        const double light = seen * power * 1.1e-7 / (wide * wide) * std::exp(-off / (2 * wide * wide));
        if (light < 1e-4) continue;
        out[0] += light * (1.05 - .35 * tint), out[1] += light * (.95 - .08 * tint), out[2] += light * (.72 + .42 * tint);
      }
    }
    const Heaven& o_;
    const Light& L_;
    Daylight light_;
    Sky day_, night_;
    double moon_glow_ = 0, beam_[3], starry_ = 0, third_[3];
  };
  // Direction of the view through a point of a picture w x h.
  static void aimed(const double look[3], const double side[3], const double rise[3], double x, double y, int w, int h, double d[3]) {
    const double px = x / w * 2 - 1, py = 1 - y / h * 2;
    double l = 0;
    for (int i = 0; i < 3; ++i) d[i] = look[i] + side[i] * px + rise[i] * py, l += d[i] * d[i];
    l = std::sqrt(l);
    for (int i = 0; i < 3; ++i) d[i] /= l;
  }
  // The sky of every pixel not covered.
  // From above the air: the sky goes dark, and about the planet lies a thin
  // bright rim where a ray passes through its air.
  static void orbit(double R, double high, double space, const double sun[3], const Light& L, const double eye[3], const double look[3], const double side[3], const double rise[3], int n, int w,
                    int h, const std::vector<float>& rgba, std::vector<float>& behind) {
    const double mid = (n - 1) / 2., from[3] = {eye[0] - mid, eye[1] + R, eye[2] - mid};
    static const double kLoss[3] = {.35, .8, 1.9};  // about what the air of a level view takes, by colour
    double d[3];
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const size_t at = size_t(y) * w + x;
        if (rgba[at * 4 + 3] >= 1) continue;
        aimed(look, side, rise, x + .5, y + .5, w, h, d);
        const double ahead = std::max(0., -(from[0] * d[0] + from[1] * d[1] + from[2] * d[2]));
        double p[3], r = 0;
        for (int i = 0; i < 3; ++i) p[i] = from[i] + d[i] * ahead, r += p[i] * p[i];
        r = std::sqrt(r);
        // Air along a ray that is nearest to the ground at height r - R falls
        // off with that height; where the sun is down it stays dark.
        const double thick = std::exp(-std::max(0., r - R) / high), up = (p[0] * sun[0] + p[1] * sun[1] + p[2] * sun[2]) / r, lit = eased((up + .12) / .35);
        const double mu = d[0] * sun[0] + d[1] * sun[1] + d[2] * sun[2], lobe = .75 * (1 + mu * mu);
        for (int i = 0; i < 3; ++i) {
          const double glow = (1 - std::exp(-thick * kLoss[i])) * lit * lobe * L.sun_color[i] * .8;
          behind[at * 3 + size_t(i)] = float(behind[at * 3 + size_t(i)] * (1 - space) + glow * space);
        }
      }
  }

  static void heaven(const Firmament& sky, const double look[3], const double side[3], const double rise[3], double pixel, int w, int h, const std::vector<float>& rgba,
                     std::vector<float>& behind) {
    double d[3];
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const size_t at = size_t(y) * w + x;
        if (rgba[at * 4 + 3] >= 1) continue;
        aimed(look, side, rise, x + .5, y + .5, w, h, d);
        sky.at(d, pixel, &behind[at * 3]);
      }
  }

  // The sky with its clouds all round, for water to mirror.
  void fill_sky(Around& a, const Firmament& sky, const double eye[3], bool cloudy) const {
    constexpr int kFace = 64;
    static const double kFaces[5][3][3] = {
        {{1, 0, 0}, {0, 0, 1}, {0, 1, 0}}, {{-1, 0, 0}, {0, 0, -1}, {0, 1, 0}}, {{0, 0, 1}, {-1, 0, 0}, {0, 1, 0}}, {{0, 0, -1}, {1, 0, 0}, {0, 1, 0}}, {{0, 1, 0}, {1, 0, 0}, {0, 0, 1}}};
    std::vector<float> faces[5];
    if (cloudy)
      for (int f = 0; f < 5; ++f) {
        const auto& to = kFaces[f];
        const std::vector<float> nothing(size_t(kFace) * kFace * 4, 0.f);
        faces[f].resize(size_t(kFace) * kFace * 3);
        heaven(sky, to[0], to[1], to[2], 0, kFace, kFace, nothing, faces[f]);
        clouds_.over({eye, to[0], to[1], to[2], kFace, kFace, 1}, nothing, faces[f], false);
      }
    a.q[0] = 1, a.q[1] = Around::kWide, a.q[2] = Around::kHigh, a.q[3] = float(a.q.size());
    a.q.resize(a.q.size() + size_t(Around::kWide) * Around::kHigh * 3);
    float* out = &a.q[size_t(a.q[3])];
    for (int j = 0; j < Around::kHigh; ++j)
      for (int i = 0; i < Around::kWide; ++i, out += 3) {
        const double up = double(j) * j / ((Around::kHigh - 1) * (Around::kHigh - 1)), across = std::sqrt(1 - up * up), turn = 2 * M_PI * i / Around::kWide;
        const double d[3] = {across * std::cos(turn), std::max(up, .002), across * std::sin(turn)};
        if (!cloudy) {
          sky.at(d, 0, out);
          continue;
        }
        int f = 4;
        if (d[1] < std::max(std::fabs(d[0]), std::fabs(d[2]))) f = std::fabs(d[0]) > std::fabs(d[2]) ? (d[0] > 0 ? 0 : 1) : (d[2] > 0 ? 2 : 3);
        double at[3] = {0, 0, 0};
        for (int k = 0; k < 3; ++k) at[0] += d[k] * kFaces[f][0][k], at[1] += d[k] * kFaces[f][1][k], at[2] += d[k] * kFaces[f][2][k];
        const double x = clamp((at[1] / at[0] + 1) * kFace / 2 - .5, 0, kFace - 1.001), y = clamp((1 - at[2] / at[0]) * kFace / 2 - .5, 0, kFace - 1.001);
        const int x0 = int(x), y0 = int(y);
        for (int k = 0; k < 3; ++k) {
          auto v = [&](int u, int w) { return double(faces[f][(size_t(y0 + w) * kFace + size_t(x0 + u)) * 3 + size_t(k)]); };
          out[k] = float((v(0, 0) * (1 - x + x0) + v(1, 0) * (x - x0)) * (1 - y + y0) + (v(0, 1) * (1 - x + x0) + v(1, 1) * (x - x0)) * (y - y0));
        }
      }
  }

  // The mist of weather.mist, with the sun that gets to its upper side.
  static void fill_mist(const Context& ctx, Around& a, const Light& L, const Json& weather) {
    const Channel* c = ctx.find("weather.mist");
    if (!c || c->comps != 2 || c->n != ctx.n || !weather.get("mist").is_object()) return;
    const int n = ctx.n, m = std::min(n, 129);
    const double step = double(n - 1) / (m - 1);
    a.q[4] = float(m), a.q[5] = float(step), a.q[6] = -1e9f, a.q[7] = float(a.q.size());
    a.q.resize(a.q.size() + size_t(m) * m * 4);
    float* out = &a.q[size_t(a.q[7])];
    for (int z = 0; z < m; ++z)
      for (int x = 0; x < m; ++x, out += 4) {
        const double px = x * step, pz = z * step;
        const float* at = c->cell(int(std::lround(pz)) * n + int(std::lround(px)));
        out[0] = at[0], out[1] = at[1], a.q[6] = std::max(a.q[6], at[0]);
        double lit = 1;
        for (double t = 3; t < 400 && lit > 0; t *= 1.3) {  // hills stand in the way
          const double qx = px + L.sun[0] * t, qz = pz + L.sun[2] * t;
          if (qx < 0 || qz < 0 || qx > n - 1 || qz > n - 1) break;
          lit = std::min(lit, clamp(.5 + (at[0] + L.sun[1] * t - ctx.height(qx, qz)) / (1 + .1 * t), 0, 1));
        }
        out[2] = float(lit), out[3] = float(ctx.height(px, pz));
      }
    const Json& gone = weather.get("clouds").get("offset");
    for (int i = 0; i < 3; ++i) a.q[size_t(8 + i)] = .42f * L.sky[i] + .2f * L.fog[i], a.q[size_t(24 + i)] = L.sun_color[i] * std::min(1.f, .35f + 2 * L.sun[1]);
    // It creeps along far behind the clouds.
    if (gone.size() == 2) a.q[11] = float(std::fmod(gone[0].number() * .2, 20000)), a.q[12] = float(std::fmod(gone[1].number() * .2, 20000));
  }

  // Mist before the sky, one ray for every block of pixels.
  static void mist_over(const Around& a, const Light& L, const double look[3], const double side[3], const double rise[3], int w, int h, const std::vector<float>& rgba,
                        std::vector<float>& behind) {
    if (!(a.q[4] > 0)) return;
    constexpr int kBlock = 4;
    const int bw = w / kBlock + 2, bh = h / kBlock + 2;
    std::vector<laws::float4> seen(size_t(bw) * bh, laws::float4(0, 0, 0, 1));
    double d[3];
    for (int y = 0; y < bh; ++y)
      for (int x = 0; x < bw; ++x) {
        aimed(look, side, rise, double(x) * kBlock, double(y) * kBlock, w, h, d);
        seen[size_t(y) * bw + size_t(x)] = laws::mist(a.q.data(), {L.eye[0], L.eye[1], L.eye[2]}, {float(d[0]), float(d[1]), float(d[2])}, 2000, {L.sun[0], L.sun[1], L.sun[2]});
      }
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const size_t at = size_t(y) * w + x;
        if (rgba[at * 4 + 3] >= 1) continue;
        const float u = (x % kBlock + .5f) / kBlock, v = (y % kBlock + .5f) / kBlock;
        const laws::float4* q = &seen[size_t(y / kBlock) * bw + size_t(x / kBlock)];
        const laws::float4 m = (q[0] * (1 - u) + q[1] * u) * (1 - v) + (q[bw] * (1 - u) + q[bw + 1] * u) * v;
        const float add[3] = {m.x, m.y, m.z};
        for (size_t i = 0; i < 3; ++i) behind[at * 3 + i] = behind[at * 3 + i] * m.w + add[i];
      }
  }

  // Lamps as faces that glow. One smaller than a pixel is drawn as large as a
  // pixel and dimmer by as much, so that far towns neither flicker nor fade.
  static void show_lamps(Scene& scene, const Light& L, double pixel, double flat) {
    if (scene.lamps.empty()) return;
    Mesh m;
    m.name = "render.lamps", m.double_sided = true, m.casts_shadow = false, m.glows = true;
    for (const Lamp& l : scene.lamps) {
      if (l.half_w <= 0) continue;  // only casts light
      double to[3], far = 0;
      for (int i = 0; i < 3; ++i) to[i] = L.eye[i] - l.at[i], far += to[i] * to[i];
      far = std::max(1e-3, std::sqrt(far));
      for (double& v : to) v /= far;
      const bool pane = l.face[0] != 0 || l.face[2] != 0;
      if (pane && l.face[0] * to[0] + l.face[2] * to[2] < .03) continue;
      const double least = .55 * (flat > 0 ? flat : far * pixel), w = std::max(double(l.half_w), least), h = std::max(double(l.half_h), least);
      const double share = l.half_w * l.half_h / (w * h), d = far * L.density, off = .004 + .0003 * far;
      double side[3] = {l.face[2], 0, -l.face[0]}, up[3] = {0, 1, 0};
      if (!pane) {
        const double across = std::max(1e-6, std::hypot(to[0], to[2]));
        side[0] = to[2] / across, side[2] = -to[0] / across;
        up[0] = -to[1] * to[0] / across, up[1] = across, up[2] = -to[1] * to[2] / across;
      }
      const uint32_t first = uint32_t(m.positions.size() / 3);
      for (int k = 0; k < 4; ++k) {
        const double u = (k == 0 || k == 3 ? -w : w), v = k < 2 ? -h : h;
        for (int i = 0; i < 3; ++i) {
          m.positions.push_back(float(l.at[i] + to[i] * off + side[i] * u + up[i] * v));
          // Rooms are lit from above; behind a small light the wall shows.
          const double light = l.color[i] * (pane ? k < 2 ? .75 : 1.2 : 1) * share + .1 * L.sky[i] * (1 - share);
          m.colors.push_back(float(light * std::exp(-d * d * (1 + (kVeil[i] - 1) * L.clear))));
        }
      }
      m.indices.insert(m.indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
    }
    if (!m.indices.empty()) scene.add(std::move(m));
  }

  // The lamps that light the land, listed by the cells they reach.
  static void fill_lamps(Around& a, const std::vector<Lamp>& lamps, const std::vector<render::Lampshades::Table>& shades, int n) {
    constexpr double kCell = 8;
    const int wide = int((n - 1) / kCell) + 1;
    std::vector<std::vector<std::pair<float, float>>> cells;  // strength, and where the lamp begins
    const size_t start = a.q.size();
    size_t next = start + size_t(wide) * wide * Around::kLamps;
    std::vector<std::pair<size_t, size_t>> shaded;  // which lamp, and where it is told where its table begins
    for (size_t lamp = 0; lamp < lamps.size(); ++lamp) {
      const Lamp& l = lamps[lamp];
      if (l.cast <= 0 || l.reach <= 0) continue;
      if (cells.empty()) cells.resize(size_t(wide) * wide), a.q.resize(next, 0.f);
      a.q.insert(a.q.end(), {l.at[0], l.at[1], l.at[2], l.reach, l.color[0] * l.cast, l.color[1] * l.cast, l.color[2] * l.cast, l.face[0], l.face[1], l.face[2], l.way[0], l.way[1], l.way[2], l.hot, l.spill});
      a.q.insert(a.q.end(), l.within, l.within + 8);
      if (shades[lamp]) shaded.push_back({lamp, a.q.size()});
      a.q.push_back(0);
      auto cell = [&](double v) { return std::clamp(int(std::floor(v / kCell)), 0, wide - 1); };
      for (int z = cell(l.at[2] - l.reach); z <= cell(l.at[2] + l.reach); ++z)
        for (int x = cell(l.at[0] - l.reach); x <= cell(l.at[0] + l.reach); ++x) {
          const double dx = std::max(0.0, std::fabs(l.at[0] - (x + .5) * kCell) - kCell / 2), dz = std::max(0.0, std::fabs(l.at[2] - (z + .5) * kCell) - kCell / 2);
          if (dx * dx + dz * dz < l.reach * l.reach) cells[size_t(z) * wide + size_t(x)].push_back({float(l.cast * l.color[0] / (dx * dx + dz * dz + 1)), float(next)});
        }
      next += 24;
    }
    if (cells.empty()) return;
    std::map<const void*, size_t> laid;  // lamps in one place share a table
    for (const auto& [lamp, at] : shaded) {
      auto [it, added] = laid.emplace(shades[lamp].get(), a.q.size());
      if (added) a.q.insert(a.q.end(), shades[lamp]->begin(), shades[lamp]->end());
      a.q[at] = float(it->second);
    }
    for (size_t i = 0; i < cells.size(); ++i) {
      std::stable_sort(cells[i].begin(), cells[i].end(), [](const auto& x, const auto& y) { return x.first > y.first; });
      for (size_t k = 0; k < std::min<size_t>(cells[i].size(), Around::kLamps); ++k) a.q[start + i * Around::kLamps + k] = cells[i][k].second;
    }
    a.q[29] = float(wide), a.q[30] = float(kCell), a.q[31] = float(start);
  }

  // The small waves of the moment.
  static void fill_waves(Around& a, const Json& weather, double pixel) {
    const double speed = weather.is_object() ? weather.num("wind_speed", 0) : 2, t = weather.is_object() ? weather.num("time", 0) / std::max(1e-6, weather.num("time_scale", 60)) : 0;
    a.q[14] = float(speed), a.q[15] = float(weather.is_object() ? weather.num("wind_dir", 0) : 0);
    double k = 2.1;
    for (size_t i = 0; i < 7; ++i, k *= 1.6) a.q[16 + i] = float(std::fmod(std::sqrt(9.81 * k + .000074 * k * k * k) * t + 1.9 * double(i * i), 2 * M_PI));
    a.q[23] = weather.is_object() ? float(clamp(weather.num("rain_mm_per_hour", 0) / 12, 0, 1)) : 0, a.q[27] = float(pixel), a.q[28] = float(std::fmod(t, 1000));
  }

  // Shafts of rain under the clouds, seen against the sky, one ray for every
  // block of pixels.
  static void curtains(const ShowerField& rain, const Clouds& clouds, const Json& weather, const double sun[3], const Light& L, const double eye[3], const double look[3],
                       const double side[3], const double rise[3], int w, int h, const std::vector<float>& rgba, std::vector<float>& behind) {
    constexpr int kBlock = 5, kSteps = 36, kOf = 3;
    const double mm = weather.get("showers").num("mm_per_hour", 0), dry = .8 * (1 - clamp((weather.num("humidity", .8) - .5) / .4, 0, 1));
    const Json &flash = weather.get("flash"), &top = flash.get("top");
    const double struck = top.size() == 3 ? .8 * flash.num("cloud", 0) : 0;
    const int bw = w / kBlock + 2, bh = h / kBlock + 2;
    std::vector<float> seen(size_t(bw) * bh * kOf);  // how much hides the sky, how far off it is, and the sunlight it sends on
    std::vector<float> glare(struck > 0 ? size_t(bw) * bh : 0);
    for (int by = 0; by < bh; ++by)
      for (int bx = 0; bx < bw; ++bx) {
        const double px = double(bx) * kBlock / w * 2 - 1, py = 1 - double(by) * kBlock / h * 2;
        double d[3], l = 0;
        for (int i = 0; i < 3; ++i) d[i] = look[i] + side[i] * px + rise[i] * py, l += d[i] * d[i];
        l = std::sqrt(l);
        for (double& v : d) v /= l;
        const double up = std::max(0.0, d[1]), end = std::min(16000.0, (rain.base - eye[1]) / std::max(1e-6, up));
        if (end <= 0) continue;
        const double mu = d[0] * sun[0] + d[1] * sun[1] + d[2] * sun[2], ahead = std::min(3., .14 * .64 / std::pow(std::max(1.36 - 1.2 * mu, 1e-3), 1.5));
        double left = 1, far = 0, lit = 0, flashed = 0;
        for (int i = 0; i < kSteps; ++i) {
          const double u = (i + .5) / kSteps, t = end * u * u, step = end * 2 * u / kSteps;
          const double x = eye[0] + d[0] * t, y = eye[1] + up * t, z = eye[2] + d[2] * t;
          double fell = mm * rain.at(x, y, z);
          if (fell < .05) continue;
          // Folds and finer streamers trail from the cloud and spread out on
          // the way down; the thin ends of a shower dry up in dry air.
          const double drop = std::max(0., rain.base - y), depth = std::min(1., drop / std::max(1., rain.base));
          const double sx = x - rain.lean_x * drop - rain.sail_x, sz = z - rain.lean_z * drop - rain.sail_z;
          double fold = .6 * knolls({sx / 1500, drop / 9000, sz / 1500}).value;
          if (t < 7000) fold += .5 * (1 - t / 7000) * (1 - .5 * depth) * knolls({sx / 330, drop / 5200, sz / 330}).value;
          fell *= 1 + 1.6 * (eased(fold / .8 + .5) - .5);
          fell *= 1 - dry * eased((depth - .15 - fell / (2 * mm + 1e-9)) / .6);
          const double part = left * (1 - std::exp(-.000365 * std::pow(std::max(fell, 0.), .63) * step));  // what rain takes from a beam of light
          far += part * (1 - std::exp(-t / 9000)), left -= part;
          lit += part * clamp(.35 + clouds.beam(x, y, z), 0, 1) * (.06 + ahead);
          if (struck > 0) {
            const double off = (x - top[0].number()) * (x - top[0].number()) + (y - top[1].number()) * (y - top[1].number()) + (z - top[2].number()) * (z - top[2].number());
            flashed += part * struck / (1 + off / 640000);
          }
        }
        float* to = &seen[(size_t(by) * bw + size_t(bx)) * kOf];
        const double low = d[1] < 0 ? std::exp(d[1] / .12) : 1;
        to[0] = float((1 - left) * low), to[1] = float(far / std::max(1e-9, 1 - left)), to[2] = float(lit * low);
        if (struck > 0) glare[size_t(by) * bw + size_t(bx)] = float(flashed * low);
      }
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const size_t at = size_t(y) * w + x, block = size_t(y / kBlock) * bw + size_t(x / kBlock);
        if (rgba[at * 4 + 3] >= 1) continue;
        const double u = (x % kBlock + .5) / kBlock, v = (y % kBlock + .5) / kBlock;
        auto mix = [&](const float* a, int of) { return (a[0] * (1 - u) + a[of] * u) * (1 - v) + (a[bw * of] * (1 - u) + a[bw * of + of] * u) * v; };
        const double hides = mix(&seen[block * kOf], kOf), far = mix(&seen[block * kOf + 1], kOf), lit = mix(&seen[block * kOf + 2], kOf), bolt = struck > 0 ? mix(&glare[block], 1) : 0;
        static const double kBolt[3] = {.75, .85, 1};
        for (int i = 0; i < 3; ++i) {
          const double grey = .27 * L.sky[i] + .2 * L.fog[i], c = grey + (L.fog[i] - grey) * far;
          behind[at * 3 + size_t(i)] += float((c - behind[at * 3 + size_t(i)]) * hides + L.sun_color[i] * lit + kBolt[i] * bolt);
        }
      }
  }

  // Shafts of sunlight between the clouds: along a view the air shines more
  // where the sun gets to it and less where a cloud shades it. The sky as
  // drawn is the mean of both.
  static void shafts(const Clouds& clouds, const double sun[3], double haze, const Light& L, const double eye[3], const double look[3], const double side[3], const double rise[3],
                     int w, int h, const std::vector<float>& rgba, std::vector<float>& behind) {
    constexpr int kBlock = 4, kSteps = 40;
    const int bw = w / kBlock + 2, bh = h / kBlock + 2;
    std::vector<float> seen(size_t(bw) * bh);
    for (int y = 0; y < bh; ++y)
      for (int x = 0; x < bw; ++x) {
        double d[3], mu = 0, sum = 0;
        aimed(look, side, rise, double(x) * kBlock, double(y) * kBlock, w, h, d);
        for (int i = 0; i < 3; ++i) mu += d[i] * sun[i];
        const double up = std::max(0.0, d[1]), end = std::min(26000.0, (clouds.base() - eye[1]) / std::max(1e-6, up));
        if (end <= 0) continue;
        const double turned = std::max(0.0, mu), phase = .19 + 1.34 * std::pow(turned, 7) + 3.08 * std::pow(turned, 34);
        for (int i = 0; i < kSteps; ++i) {
          const double u = (i + .5) / kSteps, t = end * std::pow(u, 1.5), step = end * 1.5 * std::sqrt(u) / kSteps;
          sum += clouds.beam(eye[0] + d[0] * t, eye[1] + up * t, eye[2] + d[2] * t) * std::exp(-haze * t) * step;
        }
        seen[size_t(y) * bw + size_t(x)] = float(sum * haze * phase * (d[1] < 0 ? std::exp(d[1] / .03) : 1));
      }
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const size_t at = size_t(y) * w + x;
        if (rgba[at * 4 + 3] >= 1) continue;
        const float u = (x % kBlock + .5f) / kBlock, v = (y % kBlock + .5f) / kBlock, *q = &seen[size_t(y / kBlock) * bw + size_t(x / kBlock)];
        const float light = (q[0] * (1 - u) + q[1] * u) * (1 - v) + (q[bw] * (1 - u) + q[bw + 1] * u) * v;
        for (size_t i = 0; i < 3; ++i) {
          float& c = behind[at * 3 + i];
          const float add = light * L.sun_color[i];
          c = add > 0 ? c + .3f * (1 - std::exp(-add / .3f)) : c * (.35f + .65f * std::exp(add / .5f));
        }
      }
  }

  // Light of a lightning channel scattered by the air and rain about it.
  static void halo(const Json& flash, const double eye[3], const double look[3], const double side[3], const double rise[3], int w, int h, const std::vector<float>& rgba,
                   std::vector<float>& behind) {
    std::vector<std::array<double, 3>> line;  // pixels, and pixels to a metre
    double sl = 0, rl = 0;
    for (int i = 0; i < 3; ++i) sl += side[i] * side[i], rl += rise[i] * rise[i];
    for (const Json& p : flash.get("trunk").items()) {
      double f = 0, r = 0, u = 0;
      for (size_t i = 0; i < 3; ++i) {
        const double d = p[i].number() - eye[i];
        f += d * look[i], r += d * side[i], u += d * rise[i];
      }
      if (f < 1) line.push_back({0, 0, 0});  // behind the eye
      else line.push_back({(r / sl / f + 1) * w / 2, (1 - u / rl / f) * h / 2, h / (2 * std::sqrt(rl) * f)});
    }
    if (line.size() < 2) return;
    const double power = flash.num("channel", 0);
    constexpr int kBlock = 4;
    for (int y = 0; y < h; y += kBlock)
      for (int x = 0; x < w; x += kBlock) {
        double near = 1e18, scale = 1;
        for (size_t i = 0; i + 1 < line.size(); ++i) {
          if (line[i][2] <= 0 || line[i + 1][2] <= 0) continue;
          const double dx = line[i + 1][0] - line[i][0], dy = line[i + 1][1] - line[i][1], ox = x + 2 - line[i][0], oy = y + 2 - line[i][1];
          const double t = clamp((ox * dx + oy * dy) / std::max(1e-9, dx * dx + dy * dy), 0, 1), q = (ox - t * dx) * (ox - t * dx) + (oy - t * dy) * (oy - t * dy);
          if (q < near) near = q, scale = line[i][2] + (line[i + 1][2] - line[i][2]) * t;
        }
        if (near >= 1e18) continue;
        const double metres = std::sqrt(near) / scale, away = h / (2 * std::sqrt(rl) * scale);
        // The less air lies between, the less of it shines.
        const double glow = power * std::min(1.0, away / 700) * (.5 / (1 + metres * metres / 500) + .16 * std::exp(-metres / 160));
        if (glow < .002) continue;
        for (int j = y; j < std::min(h, y + kBlock); ++j)
          for (int i = x; i < std::min(w, x + kBlock); ++i) {
            const size_t at = size_t(j) * w + i;
            if (rgba[at * 4 + 3] >= 1) continue;
            behind[at * 3] += float(.55 * glow), behind[at * 3 + 1] += float(.65 * glow), behind[at * 3 + 2] += float(glow);
          }
      }
  }

  // Metres along `look` to the first triangle in each pixel.
  static std::vector<float> distances(const Triangles& all, const M4& m, const double eye[3], const double look[3], int w, int h) {
    std::vector<float> far(size_t(w) * h, 1e9f);
    raster(all, m, w, h, [&](size_t at, double, double q0, double q1, uint32_t first_v, uint32_t inst_id) {
      const double q[3] = {q0, q1, 1 - q0 - q1};
      const InstData& in = all.instances[inst_id];
      double d = 0;
      for (uint32_t v = 0; v < 3; ++v) {
        float p[3];
        xform_pos(&all.vertices[size_t(first_v + v) * kVertex], in, p);
        for (size_t i = 0; i < 3; ++i) d += q[v] * (p[i] - eye[i]) * look[i];
      }
      far[at] = std::min(far[at], float(d));
    });
    return far;
  }

  // The exposure: a gain on all light before it is shown. Fixed, it is two to
  // the power of `exposure`. Automatic, a small picture is drawn first and the
  // mean of the logarithm of its luminance, leaving out the darkest and the
  // brightest pixels, is brought to kKey. With `seconds` since the last picture
  // the eye adapts towards that from where it was, faster to more light than
  // to less; without, it is there at once.
  static constexpr double kKey = .47;  // luminance the mean is brought to: a day as the lights of weather.state are set
  Json image(Context& ctx, const Json& a) {
    rooms_taken_ = 0;
    const Json& how = a.get("exposure");
    if (how.is_null() || how.is_number()) {
      const double stops = how.is_number() ? how.number() : 0;
      if (!(stops >= -16 && stops <= 16)) throw Error("exposure must be -16..16 stops or \"auto\"");
      Json r = draw(ctx, a, float(std::exp2(stops)), nullptr);
      r["exposure"] = stops;
      return r;
    }
    if (!how.is_string() || how.string() != "auto") throw Error("exposure must be -16..16 stops or \"auto\"");
    const double low = a.num("low", .1), high = a.num("high", .9), compensation = a.num("compensation", 0), seconds = a.num("seconds", 0);
    if (!(low >= 0 && high <= 1 && high - low >= .01)) throw Error("low and high must lie in 0..1, at least 0.01 apart");
    if (!(compensation >= -16 && compensation <= 16)) throw Error("compensation must be -16..16 stops");
    if (!(seconds >= 0 && seconds <= 86400)) throw Error("seconds must be 0..86400");
    double least = -2, most = 1.5;
    if (const Json& lim = a.get("limits"); !lim.is_null()) {
      if (lim.size() != 2) throw Error("limits must be [least, most] stops");
      least = lim[0].number(), most = lim[1].number();
    }
    if (!(least >= -16 && most <= 16 && least <= most)) throw Error("limits must be [least, most] stops, -16..16, in order");
    // The meter: an eighth of the picture each way, at least 48 pixels across,
    // drawn sixteen times dimmer so that bright light is not cut off.
    Json m = Json::object();
    for (const auto& [k, v] : a.members())
      if (k != "path" && k != "encode") m[k] = v;
    const double w = std::clamp(a.integer("width", 1280), 16, 8192), h = std::clamp(a.integer("height", 800), 16, 8192);
    const double shrink = std::max(1.0, std::min(8.0, std::min(w, h) / 48));
    m["width"] = int(std::max(16.0, std::round(w / shrink))), m["height"] = int(std::max(16.0, std::round(h / shrink))), m["supersample"] = 1;
    m["shadows"] = std::min(a.integer("shadows", 2048), 1024);
    std::vector<float> light;
    draw(ctx, m, 1 / 16.f, &light);
    std::vector<float> logs;
    for (size_t i = 0; i + 2 < light.size(); i += 3) {
      const double y = .2126 * light[i] + .7152 * light[i + 1] + .0722 * light[i + 2];
      if (y > std::exp2(-20)) logs.push_back(std::log2(y));
    }
    double metered = std::log2(kKey);
    if (!logs.empty()) {
      std::sort(logs.begin(), logs.end());
      const size_t from = size_t(std::floor(low * logs.size())), to = std::max(from + 1, size_t(std::ceil(high * logs.size())));
      double sum = 0;
      for (size_t i = from; i < std::min(to, logs.size()); ++i) sum += logs[i];
      metered = sum / double(std::min(to, logs.size()) - from);
    }
    const double target = std::clamp(std::log2(kKey) - metered, least, most) + compensation;
    double stops = target;
    auto was = ctx.records.find("render.exposure");
    if (seconds > 0 && was != ctx.records.end() && was->second.get("stops").is_number()) {
      const double from = was->second.num("stops", 0), rate = target < from ? a.num("brighter", 3) : a.num("darker", 1);
      if (!(rate > 0 && rate <= 1000)) throw Error("brighter and darker must be rates in (0, 1000] per second");
      stops = from + (target - from) * (1 - std::exp(-seconds * rate));
    }
    Json r = draw(ctx, a, float(std::exp2(stops)), nullptr);
    Json state = Json::object();
    state["stops"] = stops, state["target"] = target, state["metered"] = metered;
    ctx.records["render.exposure"] = state;
    r["exposure"] = stops, r["metered"] = metered;
    return r;
  }

  // The light of the moment, from the fixed daylight or the weather.
  struct Lighting {
    Heaven over;
    Json weather;
    bool cloudy = false;
    const Json* flash = nullptr;
    double space = 0, air_high = 1;  // on a real planet: how far out of its air the eye is
  };
  Lighting daylight(Context& ctx, const Json& a, Light& L, double globe, double out, bool ortho_view) {
    Lighting lit;
    bool& cloudy = lit.cloudy;
    const Json*& flash = lit.flash;
    Json& weather = lit.weather;
    Heaven& over = lit.over;
    double& space = lit.space;
    double& air_high = lit.air_high;
    const int n = ctx.n;
    auto srgb = [](uint32_t hex, float k, float out[3]) {
      for (int i = 0; i < 3; ++i) out[i] = std::pow(((hex >> (16 - 8 * i)) & 255) / 255.f, 2.2f) * k;
    };
    double sl = std::sqrt(58.0 * 58 + 92 * 92 + 38 * 38);
    L.sun[0] = float(-58 / sl), L.sun[1] = float(92 / sl), L.sun[2] = float(38 / sl);
    srgb(0xcce3ff, 1.1f, L.sky), srgb(0xb0ae9c, 1.1f, L.ground), srgb(0xffedcf, 1.05f, L.sun_color), srgb(0xd6ebec, 1, L.fog);
    // Haze belongs to the air, not to the camera: its default follows the size of the map
    // and the barometric air density from planet.state.atmosphere when present.
    double air_density = 1.0;
    if (auto ps = ctx.records.find("planet.state"); ps != ctx.records.end() && ps->second.is_object()) {
      const Json& at = ps->second.get("atmosphere");
      if (at.is_object()) air_density = clamp(at.num("pressure_hpa", 1013.25) / 1013.25, .2, 1.5);
    }
    // On a real planet the haze follows its size, and thins out as the eye
    // leaves the air; what is left above is space.
    if (globe > 0) {
      air_high = clamp(.02 * globe, 10, 8000);
      space = 1 - std::exp(-std::max(0., out - air_high) / (4 * air_high));
      L.density = float(.55 / std::min(.6 * globe, 40000.) * (.45 + .55 * air_density) * std::min(1., 3 * air_high / std::max(out, 1.)));
      if (a.has("fog")) L.density = float(a.num("fog", 0));
    } else L.density = float(ortho_view ? 0 : a.num("fog", .55 / (n * 1.2) * (.45 + .55 * air_density)));
    for (int i = 0; i < 3; ++i) over.sun[i] = L.sun[i];
    auto ws = ctx.records.find("weather.state");
    if (ws != ctx.records.end() && ws->second.is_object() && ws->second.get("light").is_object() && !a.flag("ignore_weather", false)) {
      weather = ws->second;
      const Json& lt = ws->second.get("light");
      auto read3 = [&](const char* key, float out[3]) {
        const Json& v = lt.get(key);
        if (v.is_array() && v.size() >= 3)
          for (int i = 0; i < 3; ++i) out[i] = float(v[i].number());
      };
      if (lt.num("clear", 0) > 0 && ws->second.get("sun").size() == 3) {
        const double sun_up = ws->second.get("sun")[1].number();
        const Daylight now = daylight_at(sun_up);
        double part[3][3];
        Sky(sun_up, 16, 8, 24).parts(.03, part[0], part[1], part[2]);
        L.clear = float(clamp(lt.num("clear", 0), 0, 1));
        for (int i = 0; i < 3; ++i) L.even[i] = float(part[0][i] * now.glow), L.gas[i] = float(part[1][i] * now.glow), L.haze[i] = float(part[2][i] * now.glow), L.rim[i] = float(now.horizon[i]);
      }
      read3("sun", L.sun), read3("sun_color", L.sun_color), read3("sky", L.sky), read3("ground", L.ground), read3("fog", L.fog);
      if (!a.has("fog")) L.density = float(L.density * lt.num("fog_scale", 1));
      auto aim = [&](const char* key, double out[3]) {
        const Json& v = ws->second.get(key);
        if (v.size() == 3)
          for (size_t i = 0; i < 3; ++i) out[i] = v[i].number();
      };
      aim("sun", over.sun), aim("moon", over.moon);
      over.moon_light = ws->second.num("moon_light", 0), over.ice = ws->second.num("ice", 0);
      over.drift = ws->second.get("gusts").num("gone", 0) * 1e-5;
      if (const Json& stars = ws->second.get("stars"); stars.get("pole").size() == 3 && stars.get("spring").size() == 3) {
        over.stars = true;
        for (size_t i = 0; i < 3; ++i) over.pole[i] = stars.get("pole")[i].number(), over.spring[i] = stars.get("spring")[i].number();
      }
      // Overcast and fog hide the open sky.
      over.open = (1 - ws->second.get("light").num("overall_fog", ws->second.num("fog", 0))) * (1 - eased((ws->second.num("cloud", 0) - .6) / .4));
      // Where there are clouds to cast shadows, the sun between them is bright.
      float between[3] = {L.sun_color[0], L.sun_color[1], L.sun_color[2]};
      read3("sun_between_clouds", between);
      clouds_.prepare(ctx, L.sun, between, L.sky, L.ground);
      cloudy = clouds_.on();
      if (cloudy) std::copy(between, between + 3, L.sun_color);
      flash = &ws->second.get("flash");
    }
    return lit;
  }

  // The shadows of the clouds over what is drawn, and a stroke of lightning.
  void overhead(Frame& fr, const Lighting& sky, const Triangles& tris) {
    Light& L = fr.light;
    const Json* flash = sky.flash;
    if (sky.cloudy) {
      double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
      for (size_t di = 0; di < tris.view_draws.size(); ++di) {
        const gpu::Draw& dr = tris.view_draws[di];
        const Triangles::Bounds& b = tris.view_bounds[di];
        for (uint32_t ii = 0; ii < dr.instance_count; ++ii) {
          const InstData& in = tris.instances[dr.first_instance + ii];
          for (int c = 0; c < 8; ++c) {
            float loc[3] = {(c & 1) ? b.hi[0] : b.lo[0], (c & 2) ? b.hi[1] : b.lo[1], (c & 4) ? b.hi[2] : b.lo[2]}, p[3];
            xform_pos(loc, in, p);
            for (int i = 0; i < 3; ++i) lo[i] = std::min<double>(lo[i], p[i]), hi[i] = std::max<double>(hi[i], p[i]);
          }
        }
      }
      fr.clouds = clouds_.shade(lo, hi);
    }
    if (flash && flash->is_object()) {
      // The channel takes the place of the sun while it is the brighter one.
      const Json &beam = flash->get("beam"), &way = flash->get("direction"), &spread = flash->get("spread");
      const double middle = fr.clouds.at(L.eye);  // what the clouds leave of the sun
      if (beam.size() == 3 && way.size() == 3 && beam[1].number() > L.sun_color[1] * middle) {
        fr.clouds = Clouds::Shade();
        for (size_t i = 0; i < 3; ++i) L.sun[i] = float(way[i].number()), L.sky[i] += float(L.sun_color[i] * middle * .3), L.sun_color[i] = float(beam[i].number());
      }
      for (size_t i = 0; i < 3 && spread.size() == 3; ++i) L.sky[i] += float(spread[i].number()), L.ground[i] += float(.5 * spread[i].number()), L.fog[i] += float(.35 * spread[i].number());
    }
  }

  // The lamps listed by what they reach, and the table of sheen.
  void light_lamps(Context& ctx, Around& around, const Scene& scene, const Triangles& tris, const double eye[3], const double target[3], int shadow_size) {
    const int n = ctx.n;
    // Tables of what stands in their light for the lamps that reach nearest to
    // the eye and what it looks at.
    std::vector<Lamp> near = scene.lamps;
    std::vector<std::pair<double, size_t>> order;
    for (size_t i = 0; i < near.size(); ++i) {
      const Lamp& l = near[i];
      if (render::Lampshades::suits(l)) order.push_back({std::min(std::hypot(l.at[0] - eye[0], l.at[1] - eye[1], l.at[2] - eye[2]), std::hypot(l.at[0] - target[0], l.at[1] - target[1], l.at[2] - target[2])) - l.reach, i});
    }
    std::sort(order.begin(), order.end());
    for (size_t i = shadow_size ? size_t(render::Lampshades::kMost) : 0; i < order.size(); ++i) near[order[i].second].cast = 0;
    fill_lamps(around, scene.lamps, shades_.of(scene, near, ground_of(ctx)), n);
    for (size_t k = 12; k < tris.vertices.size(); k += kVertex)
      if (tris.vertices[k] > 0) {  // some sheen
        around.q[13] = float(around.q.size());
        around.q.insert(around.q.end(), render::kSheenAlbedo, render::kSheenAlbedo + 1024);
        break;
      }
  }

  // What 25 cameras see through an opening, about `at` with `out` the way out
  // of the room: they stand a depth of the room outside it and share the
  // opening as their film. `fr` holds the light, `miss` gives what a view
  // meets that meets nothing; `past` counts the points beyond the back wall.
  template <class Miss>
  static std::vector<render::Interiors::Photo> photograph(Frame& fr, const Triangles& tris, const render::Interiors::Shape& shape, const V3& at, const V3& out, Miss&& miss, bool shaded,
                                                          size_t& past) {
    constexpr int kSamples = 2;
    fr.w = shape.across * kSamples, fr.h = shape.up * kSamples;
    const double wide = shape.width, high = shape.height, deep = shape.depth, range = deep + .02;
    const V3 right{out.z, 0, -out.x}, up{0, 1, 0}, corner = at - right * (wide / 2) + up * (high / 2);
    Light& L = fr.light;
    std::vector<float> sunmap, open;
    draw_maps(fr, tris, sunmap, open);
    std::vector<render::Interiors::Photo> photos(render::Interiors::kPhotos);
    struct Hit {
      float depth = 2, q0 = 0, q1 = 0;
      uint32_t first_v = ~0u, inst_id = 0;
    };
    for (int k = 0; k < render::Interiors::kPhotos; ++k) {
      const double kx = render::Interiors::kAcross[k % 5], ky = render::Interiors::kUp[k / 5];
      const V3 from = corner + right * ((.5 - kx) * wide) - up * ((.5 - ky) * high) + out * deep;
      for (int i = 0; i < 3; ++i) L.eye[i] = float(i == 0 ? from.x : i == 1 ? from.y : from.z);
      // Off axis: the near plane is the opening and the film exactly fills it.
      const double near = deep - 1e-4, far = 11 * deep + 100;
      M4 vp;
      for (int j = 0; j < 4; ++j) {
        const V3 axis = j == 0 ? V3{1, 0, 0} : j == 1 ? V3{0, 1, 0} : j == 2 ? V3{0, 0, 1} : V3{0, 0, 0};
        const V3 rel = j == 3 ? corner * -1 : axis;  // what column j adds to a point as seen from the corner
        const double u = dot(rel, right) / wide, v = -dot(rel, up) / high, z = -dot(rel, out), one = j == 3;
        const double w = z + deep * one;
        vp[j * 4 + 0] = 2 * deep * u - 2 * kx * z - deep * one;
        vp[j * 4 + 1] = deep * one - 2 * deep * v + 2 * ky * z;
        vp[j * 4 + 2] = (w * (far + near) - 2 * far * near * one) / (far - near);
        vp[j * 4 + 3] = w;
      }
      std::vector<Hit> hits(size_t(fr.w) * fr.h);
      raster(tris, vp, fr.w, fr.h, [&](size_t i, double z, double q0, double q1, uint32_t first_v, uint32_t inst_id) {
        if (z < hits[i].depth) hits[i] = {float(z), float(q0), float(q1), first_v, inst_id};
      });
      render::Interiors::Photo& photo = photos[size_t(k)];
      photo.light.assign(size_t(shape.across) * shape.up * 3, 0.f);
      photo.depth.assign(size_t(shape.across) * shape.up, 0.f);
      for (int y = 0; y < shape.up; ++y)
        for (int x = 0; x < shape.across; ++x) {
          const size_t to = size_t(y) * shape.across + x;
          float depths[kSamples * kSamples];
          for (int s = 0; s < kSamples * kSamples; ++s) {
            const int sx = x * kSamples + s % kSamples, sy = y * kSamples + s / kSamples;
            const Hit& hit = hits[size_t(sy) * fr.w + sx];
            float c[3];
            if (hit.first_v == ~0u) {
              V3 d = corner + right * ((sx + .5) / fr.w * wide) - up * ((sy + .5) / fr.h * high) - from;
              d = unit(d);
              const double way[3] = {d.x, d.y, d.z};
              miss(way, c);
              depths[s] = 1e9f;
            } else {
              float tri[kTriangle];
              const InstData& in = tris.instances[hit.inst_id];
              for (uint32_t v = 0; v < 3; ++v) xform_vertex(&tris.vertices[size_t(hit.first_v + v) * kVertex], in, tri + v * kVertex);
              const float q[3] = {hit.q0, hit.q1, 1 - hit.q0 - hit.q1};
              light_of(fr, sunmap, open, tri, q[0], q[1], q[2], c);
              V3 p{0, 0, 0};
              for (int v = 0; v < 3; ++v) p = p + V3{tri[v * kVertex], tri[v * kVertex + 1], tri[v * kVertex + 2]} * q[v];
              depths[s] = float(-dot(p - at, out));
              if (shaded) {  // under even light, faces are told apart by the way they look
                V3 m{0, 0, 0};
                for (int v = 0; v < 3; ++v) m = m + V3{tri[v * kVertex + 3], tri[v * kVertex + 4], tri[v * kVertex + 5]} * q[v];
                if (dot(m, m) > 1e-6) {
                  m = unit(m);
                  if (dot(m, from - p) < 0) m = m * -1;
                  const double by = .72 + .16 * m.y + .12 * std::fabs(dot(m, right));
                  for (float& v : c) v = float(v * by);
                }
              }
            }
            for (int i = 0; i < 3; ++i) photo.light[to * 3 + i] += std::max(0.f, c[i]) / (kSamples * kSamples);
          }
          // A depth that was measured, never a mean of several.
          std::sort(depths, depths + kSamples * kSamples);
          const float d = depths[(kSamples * kSamples - 1) / 2];
          past += d > range + .01;
          photo.depth[to] = float(std::clamp<double>(d, 1e-4, range));
        }
    }
    return photos;
  }

  // The rooms that windows in view ask for and that are not yet held: each is
  // taken of its building alone, under even light from all round and none from
  // sun or lamps, so that it serves at any hour.
  void take_rooms(Context& ctx, const Scene& scene, const std::vector<const Window*>& windows) {
    struct Job {
      const std::string* name;
      const RoomView* view;
      std::shared_ptr<render::Interiors::Room> room;
    };
    std::vector<Job> jobs;
    std::set<std::string> asked;
    for (const Window* w : windows) {
      const auto it = scene.rooms.find(w->room);
      if (interiors_.has(w->room) || it == scene.rooms.end() || !it->second.mesh || !asked.insert(w->room).second) continue;
      jobs.push_back({&it->first, &it->second, nullptr});
    }
    share_out(int(jobs.size()), 1, [&](int from, int to) {
      for (int j = from; j < to; ++j) jobs[size_t(j)].room = take_room(*jobs[size_t(j)].view);
    });
    for (Job& job : jobs) interiors_.keep_own(*job.name, std::move(job.room));
    rooms_taken_ += jobs.size();
  }

  static std::shared_ptr<render::Interiors::Room> take_room(const RoomView& view) {
    render::Interiors::Shape shape;
    shape.width = std::clamp<double>(view.width, .1, 100), shape.height = std::clamp<double>(view.height, .1, 100), shape.depth = std::clamp<double>(view.depth, .1, 100);
    shape.across = 96, shape.guide = 32, shape.white = 4;
    shape.up = 2 * int(std::clamp(std::round(shape.across * shape.height / shape.width / 2), 8., 96.));
    const V3 at{view.at[0], view.at[1], view.at[2]}, out{view.face[0], 0, view.face[2]};
    Scene alone;
    alone.meshes.push_back(within_sight(*view.mesh, shape, at, out));
    M4 every{};
    every[15] = 1;
    const Triangles tris(alone, every);
    Frame fr;
    Light& L = fr.light;
    L.sun[0] = 0, L.sun[1] = 1, L.sun[2] = 0, L.density = 0;
    for (int i = 0; i < 3; ++i) L.sun_color[i] = 0, L.sky[i] = L.ground[i] = L.fog[i] = 1;
    size_t past = 0;
    const auto photos = photograph(fr, tris, shape, at, out, [](const double[3], float c[3]) { c[0] = c[1] = c[2] = .6f; }, true, past);
    return render::Interiors::pack(shape, photos);
  }

  // The triangles of a building that some camera of the room can see: those
  // that do not lie wholly before the opening, or wholly beyond one side of all
  // that is seen through it. The photos are the same as of the whole building.
  static Mesh within_sight(const Mesh& m, const render::Interiors::Shape& shape, const V3& at, const V3& out) {
    const V3 right{out.z, 0, -out.x};
    const double wide = shape.width, high = shape.height, deep = shape.depth;
    const double across = 2 * render::Interiors::kAcross[4] * wide / 2 + wide / 2, upward = 2 * render::Interiors::kUp[4] * high / 2 + high / 2;
    std::vector<uint8_t> beyond(m.positions.size() / 3);
    for (size_t v = 0; v < beyond.size(); ++v) {
      const V3 p = V3{m.positions[v * 3], m.positions[v * 3 + 1], m.positions[v * 3 + 2]} - at;
      const double x = dot(p, right), y = p.y, z = -dot(p, out);
      // A cut through the sight of the outermost camera widens by this a metre of depth.
      const double wider = z / deep, a = wide / 2 + (across - wide / 2) * wider, b = high / 2 + (upward - high / 2) * wider;
      beyond[v] = (z < -.05) | (x > a + .05) << 1 | (x < -a - .05) << 2 | (y > b + .05) << 3 | (y < -b - .05) << 4;
    }
    Mesh out_;
    out_.name = m.name, out_.material = m.material, out_.double_sided = m.double_sided, out_.casts_shadow = m.casts_shadow, out_.glows = m.glows, out_.thin = m.thin;
    std::vector<uint32_t> to(beyond.size(), ~0u);
    const auto copy = [](std::vector<float>& into, const std::vector<float>& from, size_t v, size_t n) {
      if (!from.empty()) into.insert(into.end(), from.begin() + v * n, from.begin() + (v + 1) * n);
    };
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
      if (beyond[m.indices[t]] & beyond[m.indices[t + 1]] & beyond[m.indices[t + 2]]) continue;
      for (int k = 0; k < 3; ++k) {
        const uint32_t v = m.indices[t + k];
        if (to[v] == ~0u) {
          to[v] = uint32_t(out_.positions.size() / 3);
          copy(out_.positions, m.positions, v, 3), copy(out_.normals, m.normals, v, 3), copy(out_.colors, m.colors, v, 3);
          copy(out_.film, m.film, v, 1), copy(out_.materials, m.materials, v, 4), copy(out_.charge, m.charge, v, 2), copy(out_.tangents, m.tangents, v, 3);
        }
        out_.indices.push_back(to[v]);
      }
    }
    return out_;
  }

  // A room photographed through its opening by 25 cameras that stand a depth of
  // the room outside it and share the opening as their film.
  Json capture(Context& ctx, const Json& a) {
    const std::string name = a.text("name", "");
    if (name.empty()) throw Error("a room needs a name");
    const render::Interiors::Shape shape = render::Interiors::read(a);
    const Json& where = a.get("at");
    if (!where.is_array() || where.size() != 3) throw Error("a room needs at: [x, y, z], the middle of its opening");
    V3 at{where[0].number(), where[1].number(), where[2].number()};
    const double yaw = a.num("yaw", 0) * M_PI / 180;
    for (double v : {at.x, at.y, at.z, yaw})
      if (!std::isfinite(v)) throw Error("at and yaw must be finite");
    if (!interiors_.room_for(name)) throw Error("at most 64 rooms");
    ctx.ensure_size();
    const double wide = shape.width, high = shape.height, deep = shape.depth;
    const V3 out{std::sin(yaw), 0, std::cos(yaw)}, right{out.z, 0, -out.x}, up{0, 1, 0};
    const V3 middle = at + out * deep, beyond = at - out * (deep / 2);
    const double eye[3] = {middle.x, middle.y, middle.z}, target[3] = {beyond.x, beyond.y, beyond.z};
    Frame fr;
    Scene scene;
    scene.has_eye = true, std::copy(eye, eye + 3, scene.eye);
    if (ctx.gather) ctx.gather(scene);
    if (scene.meshes.empty() && scene.windows.empty()) present(ctx, scene);
    Light& L = fr.light;
    Lighting sky = daylight(ctx, a, L, 0, 0, false);
    L.density = 0;  // the air comes in when the window is drawn
    for (int i = 0; i < 3; ++i) L.eye[i] = float(eye[i]);
    show_lamps(scene, L, wide / (shape.across * deep), 0);
    M4 every{};
    every[15] = 1;  // nothing is left out of view
    Triangles tris(scene, every);
    overhead(fr, sky, tris);
    for (int i = 0; i < 3; ++i) fr.eye[i] = eye[i];
    fr.look[0] = -out.x, fr.look[1] = 0, fr.look[2] = -out.z;
    fr.wide = wide / 2 / deep, fr.high = high / 2 / deep;
    std::vector<V3> box;
    for (int c = 0; c < 8; ++c)
      box.push_back(at + right * ((c & 1 ? .5 : -.5) * wide) + up * ((c & 2 ? .5 : -.5) * high) + out * (c & 4 ? .05 : -deep - .05));
    place_maps(fr, tris, 2048, 1, .75, &box);
    light_lamps(ctx, fr.around, scene, tris, eye, target, 2048);
    const Firmament firmament(sky.over, L);
    size_t past = 0;
    const auto photos = photograph(fr, tris, shape, at, out, [&](const double way[3], float c[3]) { firmament.at(way, 0, c); }, false, past);
    const size_t bytes = interiors_.keep(name, shape, photos, &ctx.tables["render.interior"], &ctx.tables["render.interior_guide"]);
    const double beyond_back = double(past) / (double(render::Interiors::kPhotos) * shape.across * shape.up);
    Json r = Json::object();
    r["name"] = name, r["width"] = wide, r["height"] = high, r["depth"] = deep, r["white"] = shape.white;
    r["tile"] = shape.across, r["tile_height"] = shape.up, r["guide"] = shape.guide, r["bytes"] = double(bytes), r["past_back"] = beyond_back;
    if (beyond_back > .002) r["note"] = "the cameras look past the back wall: is depth right, and is the room closed?";
    return r;
  }

  // The image as the op asks, with the gain of its exposure. With `meter` the
  // picture is drawn on the CPU and its light, before the gain, goes there
  // instead of into a PNG.
  Json draw(Context& ctx, const Json& a, float gain, std::vector<float>* meter) {
    ctx.ensure_size();
    const int n = ctx.n;
    Frame fr;
    fr.w = std::clamp(a.integer("width", 1280), 16, 8192);
    fr.h = std::clamp(a.integer("height", 800), 16, 8192);
    int ss = std::clamp(a.integer("supersample", 2), 1, 4);
    int shadow_size = a.integer("shadows", 2048);
    if (shadow_size && (shadow_size < 256 || shadow_size > 8192)) throw Error("shadows must be 0 or 256..8192");
    const int cascades = a.integer("cascades", 4);
    if (cascades < 1 || cascades > 4) throw Error("cascades must be 1..4");
    int cloud_scale = a.integer("cloud_scale", 2);
    if (cloud_scale < 1 || cloud_scale > 8) throw Error("cloud_scale must be 1..8");
    const float water_units = float(a.num("metres_per_unit", 1.0));
    if (!(water_units > 0 && water_units <= 1000)) throw Error("metres_per_unit must be in (0,1000]");
    double occlusion = a.num("occlusion", .75);
    if (!(occlusion >= 0 && occlusion <= 1)) throw Error("occlusion must be 0..1");
    double centre = (n - 1) / 2.0, mean = 0;
    if (const Channel* h = ctx.find("terrain.height")) {
      for (float v : h->data) mean += v;
      mean /= h->data.size();
    }
    double target[3] = {centre, mean, centre};
    if (a.get("target").is_array()) {
      const Json& t = a.get("target");
      for (int i = 0; i < 3; ++i) target[i] = t[i].number();
    }
    double yaw = a.num("yaw", 20) * M_PI / 180, pitch = clamp(a.num("pitch", 38), -89.9, 90) * M_PI / 180;
    double dist = a.num("distance", n * 1.2), aspect = double(fr.w) / fr.h;
    bool ortho_view = a.text("projection", "perspective") == "orthographic";
    double eye[3] = {target[0] + dist * std::cos(pitch) * std::sin(yaw), target[1] + dist * std::sin(pitch), target[2] + dist * std::cos(pitch) * std::cos(yaw)};
    Scene scene;
    scene.has_eye = true, std::copy(eye, eye + 3, scene.eye);
    scene.sees_rooms = a.flag("far_rooms", true);
    if (!ortho_view) {  // a cone about the corners of the view
      const double tall = std::tan(a.num("fov", 37) * M_PI / 360);
      double len = 0;
      for (int i = 0; i < 3; ++i) len += (target[i] - eye[i]) * (target[i] - eye[i]);
      for (int i = 0; i < 3; ++i) scene.look[i] = (target[i] - eye[i]) / std::sqrt(len);
      scene.cone = 1 / std::sqrt(1 + tall * tall * (1 + aspect * aspect));
    }
    if (ctx.gather) ctx.gather(scene);
    if (scene.meshes.empty() && scene.windows.empty()) present(ctx, scene);
    double up[3] = {0, 1, 0};
    if (std::fabs(pitch) > 89.5 * M_PI / 180) up[0] = 0, up[1] = 0, up[2] = -1;
    M4 view = look_at(eye, target, up);
    // On a real planet the view reaches the mountains behind the horizon, and
    // starts where the first of them can be.
    double nearest = .5, farthest = dist * 6 + 1200, globe = 0, out = 0;
    if (auto ps = ctx.records.find("planet.state"); ps != ctx.records.end() && ps->second.is_object() && ps->second.text("mode", "") == "real" && !ortho_view) {
      globe = ps->second.num("radius", 0);
      const double mid = (n - 1) / 2., tall = 1.6 * ps->second.num("relief", 0);
      out = std::max(0., std::sqrt((eye[0] - mid) * (eye[0] - mid) + (eye[1] + globe) * (eye[1] + globe) + (eye[2] - mid) * (eye[2] - mid)) - globe);
      nearest = std::max(clamp(.02 * dist, .5, 2), .6 * (out - tall));
      farthest = std::max(farthest, std::sqrt(out * (out + 2 * globe)) + std::sqrt(tall * (tall + 2 * globe)));
    }
    M4 proj = ortho_view ? ortho(n / 2.0 * std::max(1.0, aspect), n / 2.0 * std::max(1.0, 1 / aspect), .1, dist * 4 + 1000)
                         : perspective(a.num("fov", 37) * M_PI / 180, aspect, nearest, farthest);
    fr.vp = mul(proj, view);
    Light& L = fr.light;
    Lighting sky = daylight(ctx, a, L, globe, out, ortho_view);
    Heaven& over = sky.over;
    Json& weather = sky.weather;
    const bool cloudy = sky.cloudy, lightning = sky.flash && sky.flash->is_object();
    const Json* flash = sky.flash;
    const double space = sky.space, air_high = sky.air_high;
    for (int i = 0; i < 3; ++i) L.eye[i] = float(eye[i]);
    const double tall = std::tan(a.num("fov", 37) * M_PI / 360);
    show_lamps(scene, L, 2 * tall / fr.h, ortho_view ? n * std::max(1.0, 1 / aspect) / fr.h : 0);
    const render::Dive dive(ctx, eye, !ortho_view);
    if (dive.depth() > 0)  // the light that comes through the surface is worked out afterwards
      for (Mesh& m : scene.meshes)
        if (m.name == "water" || m.name.rfind("water.", 0) == 0) m.casts_shadow = false;
    double ahead[3];
    for (int i = 0; i < 3; ++i) ahead[i] = -view[i * 4 + 2];
    Mesh panes;
    const auto windows = interiors_.seen(scene, fr.vp.data(), eye, ahead, ortho_view, panes);
    if (!windows.empty()) scene.add(std::move(panes));
    take_rooms(ctx, scene, windows);
    Triangles tris(scene, fr.vp);
    overhead(fr, sky, tris);
    for (int i = 0; i < 3; ++i) fr.eye[i] = eye[i], fr.look[i] = -view[i * 4 + 2];
    fr.parallel = ortho_view;
    fr.wide = ortho_view ? n / 2.0 * std::max(1.0, aspect) : tall * aspect, fr.high = ortho_view ? n / 2.0 * std::max(1.0, 1 / aspect) : tall;
    fr.gain = gain;
    place_maps(fr, tris, shadow_size, cascades, occlusion);
    const Firmament firmament(over, L);
    const bool reuse_clouds = a.flag("reuse_clouds", false);
    if (tris.wet && !ortho_view) {
      if (reuse_clouds) {
        // Reuse the environment only when weather and viewpoint are unchanged.
        const std::string key = weather.dump() + ctx.record("planet.state").dump() +
            Json::list(std::vector<double>{eye[0],eye[1],eye[2]}).dump();
        if (key != mirror_sky_key_ || mirror_sky_.empty()) {
          fill_sky(fr.around, firmament, eye, cloudy);
          mirror_sky_key_ = key;
          mirror_sky_.assign(fr.around.q.begin() + Around::kHead, fr.around.q.end());
        } else {
          auto& q = fr.around.q;
          q[0] = 1; q[1] = Around::kWide; q[2] = Around::kHigh; q[3] = float(q.size());
          q.insert(q.end(),mirror_sky_.begin(),mirror_sky_.end());
        }
      } else fill_sky(fr.around, firmament, eye, cloudy);
      fill_waves(fr.around, weather, 2 * tall / fr.h);
    } else if (!tris.wet && std::any_of(windows.begin(), windows.end(), [](const Window* w) { return w->glass > 0; }))
      fill_sky(fr.around, firmament, eye, cloudy);  // for the panes to mirror
    if (!ortho_view) fill_mist(ctx, fr.around, L, weather);
    light_lamps(ctx, fr.around, scene, tris, eye, target, shadow_size);
    bool optics_gpu = false;
    const auto water = std::find_if(scene.meshes.begin(), scene.meshes.end(), [](const Mesh& m) { return m.name == "water"; });
    if (tris.wet && dive.depth() <= 0 && water != scene.meshes.end()) {
      bool ready = false;
      if (ctx.device == "gpu" && !meter) {
        try {
          ready = optics_gpu = render::coastal_appearance(ctx, *water, fr.around, water_units, true);
        } catch (const std::exception& e) {
          if (ctx.gpu_required) throw Error(std::string("caustics gpu failed: ") + e.what());
          ctx.notes.push_back(std::string("caustics gpu unavailable: ") + e.what());
        }
      }
      if (!ready) render::coastal_appearance(ctx, *water, fr.around, water_units, false);
    }
    if (!windows.empty()) {  // last, so that what is told by its place in the table stays small
      auto& q = fr.around.q;
      q[38] = ortho_view ? 0.f : float(2 * tall / fr.h), q[39] = ortho_view ? float(2 * fr.high / fr.h) : 0.f;
      for (int i = 0; i < 3; ++i) q[size_t(40 + i)] = float(ahead[i]);
      interiors_.lay(fr.around, windows, L.sky);
    }
    std::vector<float> rgba;
    std::string device = "cpu";
    if (ctx.device == "gpu" && !meter) {
      try {
        if (gpu(ctx, fr, tris, rgba)) device = "gpu";
        else if (ctx.gpu_required) throw Error(ctx.notes.empty() ? "raster failed" : ctx.notes.back());
      } catch (const std::exception& e) {
        if (ctx.gpu_required) throw Error(std::string("render gpu failed: ") + e.what());
        ctx.notes.push_back(std::string("render gpu unavailable: ") + e.what());
      }
    }
    if (device == "cpu") fr.around.settle(), cpu(fr, tris, ss, rgba);
    // Sky behind uncovered pixels, in linear light while clouds are laid over it.
    std::vector<float> behind(size_t(fr.w) * fr.h * 3);
    double look[3], side[3], rise[3];  // the rows of the view matrix
    for (int i = 0; i < 3; ++i) look[i] = -view[i * 4 + 2], side[i] = view[i * 4] * tall * aspect, rise[i] = view[i * 4 + 1] * tall;
    if (ortho_view) {
      const float plain[3] = {.029f, .036f, .029f};
      for (size_t i = 0; i < behind.size(); ++i) behind[i] = plain[i % 3];
    } else heaven(firmament, look, side, rise, 2 * tall / fr.h, fr.w, fr.h, rgba, behind);
    if (space > 0) orbit(globe, air_high, space, over.sun, L, eye, look, side, rise, n, fr.w, fr.h, rgba, behind);
    size_t rays = 0;
    bool cloud_gpu = false;
    if (cloudy && !ortho_view && space < .5) {
      const Clouds::View from{eye, look, side, rise, fr.w, fr.h, cloud_scale};
      cloud_gpu = device == "gpu";
      if (cloud_gpu) {
        try {
          rays = clouds_.over(from, rgba, behind, true, reuse_clouds);
        } catch (const std::exception& e) {
          if (ctx.gpu_required) throw Error(std::string("cloud gpu failed: ") + e.what());
          ctx.notes.push_back(std::string("cloud gpu unavailable: ") + e.what());
          cloud_gpu = false;
        }
      }
      if (!cloud_gpu) rays = clouds_.over(from, rgba, behind, false, reuse_clouds);
    }
    if (cloudy && !ortho_view && !lightning && over.sun[1] > .02) {
      const double fog = weather.get("light").num("overall_fog", weather.num("fog", 0)), damp = weather.num("humidity", .5);
      const double haze = (.4 + .9 * damp * damp) / 7500 * eased((over.sun[1] - .02) / .08) * (1 - clamp(fog, 0, 1));
      shafts(clouds_, over.sun, haze, L, eye, look, side, rise, fr.w, fr.h, rgba, behind);
    }
    if (!ortho_view && showers_.follow(weather))
      curtains(showers_, clouds_, weather, over.sun, L, eye, look, side, rise, fr.w, fr.h, rgba, behind);
    if (lightning && !ortho_view) halo(*flash, eye, look, side, rise, fr.w, fr.h, rgba, behind);
    if (!ortho_view) mist_over(fr.around, L, look, side, rise, fr.w, fr.h, rgba, behind);
    // Composited with premultiplied coverage.
    std::vector<float>& shown = behind;
    for (size_t k = 0; k < shown.size() / 3; ++k) {
      const float* c = &rgba[k * 4];
      for (int i = 0; i < 3; ++i) {
        const double bg = c[3] < 1 ? std::pow(clamp(behind[k * 3 + i] * gain, 0, 1), 1 / 2.2) : 0;
        shown[k * 3 + i] = float(clamp(c[i] + bg * (1 - c[3]), 0, 1));
      }
    }
    size_t smoke_rays = 0;
    bool smoke_gpu = false;
    if (!scene.volumes.empty()) {
      // Laid over the rest in linear light.
      for (float& v : shown) v = std::pow(v, 2.2f) / gain;
      Smoke::Lit lit;
      double day = 1;
      if (weather.is_object() && weather.get("sun").size() == 3) day = daylight_at(weather.get("sun")[1].number()).day;
      for (int i = 0; i < 3; ++i) lit.sun[i] = L.sun[i], lit.sun_color[i] = L.sun_color[i], lit.sky[i] = L.sky[i], lit.ground[i] = L.ground[i];
      lit.day = day;
      double wide[3], high[3];  // parallel views reach the rims of the land instead
      for (int i = 0; i < 3; ++i) {
        wide[i] = ortho_view ? view[i * 4] * n / 2.0 * std::max(1.0, aspect) : side[i];
        high[i] = ortho_view ? view[i * 4 + 1] * n / 2.0 * std::max(1.0, 1 / aspect) : rise[i];
      }
      const Smoke::View from{eye, look, wide, high, ortho_view, fr.w, fr.h};
      auto air = [&](const float p[3]) {
        Smoke::Veil v;
        double far = 0, along = 0;
        for (int i = 0; i < 3; ++i) far += (p[i] - eye[i]) * (p[i] - eye[i]), along += (p[i] - eye[i]) * L.sun[i];
        far = std::sqrt(far);
        L.air(along / std::max(far, 1e-6), v.color);
        const double d = far * L.density;
        for (int i = 0; i < 3; ++i) v.share[i] = float(1 - std::exp(-d * d * (1 + (kVeil[i] - 1) * L.clear)));
        return v;
      };
      auto see = [&] { return distances(tris, fr.vp, eye, look, fr.w, fr.h); };
      smoke_gpu = device == "gpu";
      const std::vector<float> before = smoke_gpu ? shown : std::vector<float>();
      if (smoke_gpu) {
        try {
          smoke_rays = smoke_.over(scene.volumes, from, lit, air, see, shown, true);
        } catch (const std::exception& e) {
          if (ctx.gpu_required) throw Error(std::string("smoke gpu failed: ") + e.what());
          ctx.notes.push_back(std::string("smoke gpu unavailable: ") + e.what());
          shown = before, smoke_gpu = false;
        }
      }
      if (!smoke_gpu) smoke_rays = smoke_.over(scene.volumes, from, lit, air, see, shown, false);
      for (float& v : shown) v = std::pow(std::clamp(v * gain, 0.f, 1.f), 1 / 2.2f);
    }
    if (dive.depth() > 0) {
      for (float& v : shown) v = std::pow(v, 2.2f) / gain;
      render::Dive::Lit lit;
      const float beam = fr.clouds.at(L.eye);
      for (int i = 0; i < 3; ++i) lit.sun[i] = L.sun[i], lit.sun_color[i] = L.sun_color[i] * beam, lit.sky[i] = L.sky[i];
      dive.over({eye, look, side, rise, fr.w, fr.h}, lit, fr.around, distances(tris, fr.vp, eye, look, fr.w, fr.h), shown);
      for (float& v : shown) v = std::pow(std::clamp(v * gain, 0.f, 1.f), 1 / 2.2f);
    }
    if (meter) {
      meter->resize(shown.size());
      for (size_t k = 0; k < shown.size(); ++k) (*meter)[k] = std::pow(shown[k], 2.2f) / gain;
      return Json::object();
    }
    std::vector<uint8_t> px(shown.size());
    for (size_t k = 0; k < px.size(); ++k) px[k] = uint8_t(std::lround(clamp(shown[k], 0, 1) * 255));
    const std::string encode = a.text("encode", "");
    std::vector<uint8_t> png;
    if (a.has("path") || encode == "base64") png = io::png(fr.w, fr.h, 3, 8, px);
    Json r = Json::object();
    r["width"] = fr.w, r["height"] = fr.h, r["device"] = device, r["triangles"] = tris.view_triangles();
    r["unique_triangles"] = tris.unique_triangles(), r["instances"] = tris.view_instances(), r["draws"] = tris.view_draws.size();
    if (fr.around.q[32] != 0) {
      r["water_optics"] = "coastal";
      r["caustic_device"] = optics_gpu ? "gpu" : "cpu";
    }
    if (!windows.empty()) r["windows"] = windows.size(), r["rooms_taken"] = rooms_taken_;
    r["cloud_rays"] = double(rays);
    if (rays) r["cloud_device"] = cloud_gpu ? "gpu" : "cpu";
    if (dive.depth() > 0) r["under_water"] = dive.depth();
    if (smoke_rays) r["smoke_rays"] = double(smoke_rays), r["smoke_device"] = smoke_gpu ? "gpu" : "cpu";
    if (a.has("path")) {
      std::string path = a.text("path", "");
      std::ofstream f(path, std::ios::binary);
      if (!f) throw Error("cannot write " + path);
      f.write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
      r["path"] = path;
    }
    if (encode == "base64") r["png_base64"] = io::base64(png.data(), png.size());
    if (encode == "rgb8") r["rgb8_base64"] = io::base64(px.data(), px.size());
    return r;
  }
};

}  // namespace
TESSERA_ENGINE(Render, "render")
}  // namespace tessera
