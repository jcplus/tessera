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
#include <tuple>

#include "clouds.hpp"
#include "tessera/body/body.hpp"
#include "tessera/plant/plant.hpp"
#include "tessera/kernel.hpp"

namespace tessera {
namespace {

using render::Clouds;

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
};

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

constexpr float kReach[4] = {.5f, 1.3f, 3.2f, 8};  // metres at which the sky is probed

const char* kMetal = R"(
#include <metal_stdlib>
using namespace metal;
struct Map { float4 x, y, z, info; };
struct U { float4x4 vp; float4 eye; float4 sun; float4 sky; float4 ground; float4 sunc; float4 fog; Map shadow; Map open; float4 window; float4 slant; };
struct V { float4 pos [[position]]; float3 n; float3 c; float3 w; float3 face [[flat]]; };
static float3 at(device const float* v, uint id) { return float3(v[id * 9], v[id * 9 + 1], v[id * 9 + 2]); }
static float3 project(constant Map& m, float3 p) { return float3(dot(m.x.xyz, p) + m.x.w, dot(m.y.xyz, p) + m.y.w, dot(m.z.xyz, p) + m.z.w); }
vertex float4 map_vs(uint id [[vertex_id]], device const float* v [[buffer(0)]], constant Map& m [[buffer(1)]]) {
  float3 q = project(m, at(v, id));
  return float4(q.x / m.info.x * 2 - 1, 1 - q.y / m.info.x * 2, q.z, 1);
}
vertex V vs(uint id [[vertex_id]], device const float* v [[buffer(0)]], constant U& u [[buffer(1)]]) {
  V o; device const float* p = v + id * 9; uint t = id / 3 * 3;
  o.w = float3(p[0], p[1], p[2]); o.n = float3(p[3], p[4], p[5]); o.c = float3(p[6], p[7], p[8]);
  o.face = cross(at(v, t + 1) - at(v, t), at(v, t + 2) - at(v, t));
  o.pos = u.vp * float4(o.w, 1);
  o.pos.z = (o.pos.z + o.pos.w) * .5;  // the matrix gives depth -1..1, this device clips to 0..1
  return o;
}
static float sunlit(constant Map& m, device const float* depth, float3 p, float3 n) {
  int size = int(m.info.x);
  if (size == 0) return 1;
  float3 q = project(m, p + n * (2 * m.info.y));
  float2 g = floor(q.xy - .5), t = q.xy - .5 - g;
  float4 wx = float4(1 - t.x, 1, 1, t.x), wy = float4(1 - t.y, 1, 1, t.y);
  float lit = 0;
  for (int j = 0; j < 4; ++j)
    for (int i = 0; i < 4; ++i) {
      int x = int(g.x) + i - 1, y = int(g.y) + j - 1;
      if (x < 0 || y < 0 || x >= size || y >= size || q.z <= depth[y * size + x]) lit += wx[i] * wy[j];
    }
  return lit / 9;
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
fragment float4 fs(V i [[stage_in]], constant U& u [[buffer(1)]], device const float* shadow [[buffer(2)]],
                   device const float* open [[buffer(3)]], device const float* clouds [[buffer(4)]]) {
  float3 toEye = u.eye.xyz - i.w;
  float d = length(toEye) * u.fog.w, f = 1 - exp(-d * d);
  // Without a normal the colour is light given off, on top of the air before it.
  if (dot(i.n, i.n) < 1e-6) return float4(pow(clamp(i.c + u.fog.rgb * f, 0.0, 1.0), float3(1 / 2.2)), 1);
  float3 n = normalize(i.n);
  if (dot(n, i.face) * dot(i.face, toEye) < 0) n = -n;
  float3 hemi = mix(u.ground.rgb, u.sky.rgb, n.y * .5 + .5);
  float sun = max(0.0, dot(n, u.sun.xyz)) * .95;
  if (sun > 0) sun *= sunlit(u.shadow, shadow, i.w, n) * cloudlit(u, clouds, i.w);
  float3 c = i.c * (hemi * .62 * skylit(u.open, open, i.w, n) + u.sunc.rgb * sun);
  c = mix(c, u.fog.rgb, f);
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
    d["reads"] = Json::list(std::vector<std::string>{"render packets from every presenting engine", "weather.state"});
    d["writes"] = Json::array();
    d["presents"] = false;
    d["gpu"] = "Metal 4x MSAA or Vulkan compute raster";
    Json& o = d["ops"];
    o["image"] = op_spec("Render the current world (or submitted meshes) to an image.", Json::parse(R"({
      "width":"default 1280","height":"default 800","yaw":"degrees around the target, default 20",
      "pitch":"degrees above the horizon, default 38","distance":"metres, default 1.2 x size",
      "target":"[x,y,z], default world centre","fov":"degrees, default 37","projection":"perspective|orthographic",
      "supersample":"cpu antialiasing factor 1..4, default 2","path":"write a PNG here",
      "encode":"base64 to return the PNG inline","fog":"exp2 density, default 0.55/distance, scaled by weather","shadows":"shadow map samples per side, 256..8192, 0 for none, default 4096","occlusion":"0..1 darkening where the sky is hidden, default 0.75","cloud_scale":"pixels to a ray through the clouds, each way, 1..8, default 2","ignore_weather":"use the fixed daylight instead of weather.state, default false"})"));
    o["submit"] = op_spec("Add meshes or posed bodies for standalone use (no other engines needed).", Json::parse(R"J({"meshes":"[{name, positions[], colors[], indices[]}]","bodies":"[{body: preset name or {preset|archetype, params, colors, pattern}, x, y, z, yaw (degrees), clip, time (seconds)}]","plants":"[{plant: preset name or {preset|archetype, params, colors}, variant, x, y, z, yaw (degrees), clip: calm|breeze|gale (sway, not for succulents), time (seconds)}]"})J"));
    o["clear"] = op_spec("Drop submitted meshes.", Json());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    if (op == "reset" || op == "clear") {
      extra_.meshes.clear();
      extra_.instances.clear();
      return Json::object();
    }
    if (op == "submit") {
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
        mesh.compute_normals();
        extra_.add(std::move(mesh));
      }
      for (const auto& e : a.get("bodies").items()) {
        Design d = body::read(e.has("body") ? e.get("body") : e);
        Mesh mesh = *body::cached(d);
        mesh.name = "body." + std::to_string(extra_.meshes.size());
        Instance in;
        in.x = float(e.num("x", 0)), in.z = float(e.num("z", 0)), in.y = float(e.num("y", 0));
        in.yaw = float(e.num("yaw", 0) * 3.14159265358979 / 180);
        std::string clip = e.text("clip", "");
        if (!clip.empty() && (in.clip = mesh.skin->clip(clip)) < 0) throw Error("no clip '" + clip + "' for this body");
        in.time = float(e.num("time", 0));
        extra_.instances[mesh.name].push_back(in);
        extra_.add(std::move(mesh));
      }
      for (const auto& e : a.get("plants").items()) {
        Design d = plant::read(e.has("plant") ? e.get("plant") : e);
        Mesh mesh = *plant::cached(d, uint32_t(std::max(0, e.integer("variant", 0))));
        mesh.name = "plant." + std::to_string(extra_.meshes.size());
        Instance in;
        in.x = float(e.num("x", 0)), in.z = float(e.num("z", 0)), in.y = float(e.num("y", 0));
        in.yaw = float(e.num("yaw", 0) * 3.14159265358979 / 180);
        std::string clip = e.text("clip", "");
        if (!clip.empty() && (!mesh.skin || (in.clip = mesh.skin->clip(clip)) < 0)) throw Error("no clip '" + clip + "' for this plant");
        in.time = float(e.num("time", 0));
        extra_.instances[mesh.name].push_back(in);
        extra_.add(std::move(mesh));
      }
      Json r = Json::object();
      r["meshes"] = extra_.meshes.size();
      return r;
    }
    if (op == "image") return image(ctx, a);
    throw Error("render has no op '" + op + "'");
  }

  void present(Context&, Scene& scene) override {
    for (const auto& m : extra_.meshes) scene.meshes.push_back(m);
    for (const auto& [name, list] : extra_.instances) {
      auto& to = scene.instances[name];
      to.insert(to.end(), list.begin(), list.end());
    }
  }

 private:
  Scene extra_;
  Clouds clouds_;
  ShowerField showers_;

  struct Frame {
    int w, h;
    M4 vp;
    Light light;
    Map shadow, open;
    Clouds::Shade clouds;
  };

  // World-space triangles, pos3 normal3 colour3 per vertex, in three runs:
  // in view without a shadow, in view casting one, and out of view casting
  // one into it.
  class Triangles {
   public:
    std::vector<float> data;
    size_t plain = 0, seen = 0;  // where the first and second run end, in floats

    Triangles(const Scene& scene, const M4& vp) : vp_(vp) {
      for (bool casts : {false, true}) {
        for (const Mesh& m : scene.meshes) {
          if (m.casts_shadow != casts) continue;
          auto it = scene.instances.find(m.name);
          if (it == scene.instances.end()) {
            emit(m, nullptr);
            continue;
          }
          double reach = 0;  // farthest vertex from the instance's origin
          for (size_t i = 0; i + 2 < m.positions.size(); i += 3)
            reach = std::max(reach, std::hypot(double(m.positions[i]), double(m.positions[i + 1]), double(m.positions[i + 2])));
          for (const Instance& s : it->second) {
            double r = reach * std::max({s.sx, s.sy, s.sz}) + 1;
            if (in_view(s, r)) emit(m, &s);
            else if (casts) hidden_.push_back({&m, &s, r});
          }
        }
        (casts ? seen : plain) = data.size();
      }
    }
    // Adds the casters outside the view for which the test holds.
    template <class Test>
    void add_hidden(Test test) {
      for (const auto& h : hidden_)
        if (test(*h.s, h.r)) emit(*h.m, h.s);
    }

   private:
    struct Hidden {
      const Mesh* m;
      const Instance* s;
      double r;
    };
    using Posed = std::pair<std::vector<float>, std::vector<float>>;
    M4 vp_;
    std::vector<Hidden> hidden_;
    // Rigged meshes are posed per instance; poses are shared within one of
    // 32 steps of a clip.
    std::map<std::tuple<const Mesh*, int, int>, Posed> poses_;

    bool in_view(const Instance& s, double r) const {
      double clip[4];
      for (int i = 0; i < 4; ++i) clip[i] = vp_[i] * s.x + vp_[4 + i] * s.y + vp_[8 + i] * s.z + vp_[12 + i];
      double w = clip[3];
      return !(w < -r || clip[0] < -w - r * 2 || clip[0] > w + r * 2 || clip[1] < -w - r * 2 || clip[1] > w + r * 2);
    }
    const Posed* posed_of(const Mesh& m, const Instance* s) {
      if (!m.skin || !s || s->clip < 0 || size_t(s->clip) >= m.skin->clips.size()) return nullptr;
      const Clip& c = m.skin->clips[size_t(s->clip)];
      double f = std::fmod(s->time / std::max(1e-3f, c.duration), 1.0);
      int step = int(std::floor((f < 0 ? f + 1 : f) * 32)) % 32;
      auto key = std::make_tuple(&m, s->clip, step);
      auto it = poses_.find(key);
      if (it == poses_.end()) {
        Posed pn;
        posed(m, pose_of(*m.skin, s->clip, step / 32.0 * c.duration), pn.first, pn.second);
        it = poses_.emplace(key, std::move(pn)).first;
      }
      return &it->second;
    }
    void emit(const Mesh& m, const Instance* s) {
      float c = s ? std::cos(s->yaw) : 1, sn = s ? std::sin(s->yaw) : 0;
      bool has_n = m.normals.size() == m.positions.size(), has_c = m.colors.size() == m.positions.size();
      const Posed* pn = posed_of(m, s);
      const std::vector<float>& P = pn ? pn->first : m.positions;
      const std::vector<float>& N = pn ? pn->second : m.normals;
      for (uint32_t idx : m.indices) {
        float x = P[idx * 3], y = P[idx * 3 + 1], z = P[idx * 3 + 2];
        float nx = has_n ? N[idx * 3] : 0, ny = has_n ? N[idx * 3 + 1] : 1, nz = has_n ? N[idx * 3 + 2] : 0;
        float r = has_c ? m.colors[idx * 3] : .7f, g = has_c ? m.colors[idx * 3 + 1] : .7f, b = has_c ? m.colors[idx * 3 + 2] : .7f;
        if (m.glows) nx = ny = nz = 0;  // not lit, see shade()
        if (s) {
          x *= s->sx, y *= s->sy, z *= s->sz;
          nx /= s->sx, ny /= s->sy, nz /= s->sz;
          float rx = c * x + sn * z, rz = -sn * x + c * z, rnx = c * nx + sn * nz, rnz = -sn * nx + c * nz;
          x = rx + s->x, y += s->y, z = rz + s->z, nx = rnx, nz = rnz;
          r *= s->r, g *= s->g, b *= s->b;
        }
        data.insert(data.end(), {x, y, z, nx, ny, nz, r, g, b});
      }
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

  // Fits the shadow map (along the sun) and the sky map (straight down) to
  // what the camera sees, and collects every caster that reaches into them.
  static void place_maps(Frame& fr, Triangles& tris, int shadow_size, double occlusion) {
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
    const M4& m = fr.vp;
    for (size_t t = 0; t + 27 <= tris.seen; t += 27) {
      int out = 31;  // sides of the view all three corners lie beyond
      for (int v = 0; v < 3; ++v) {
        const float* p = &tris.data[t + v * 9];
        double x = m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12], y = m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13];
        double w = m[3] * p[0] + m[7] * p[1] + m[11] * p[2] + m[15];
        out &= (x < -w) | (x > w) << 1 | (y < -w) << 2 | (y > w) << 3 | (w <= 0) << 4;
      }
      if (out) continue;
      for (int v = 0; v < 3; ++v) along.add(sun, &tris.data[t + v * 9]), above.add(up, &tris.data[t + v * 9]);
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
    auto fit = [&](Extent e, const double axes[3][3], int size, double strength) {
      for (size_t k = 0; k < tris.data.size(); k += 9) {  // depth covers the casters as well
        const float* p = &tris.data[k];
        double d = axes[2][0] * p[0] + axes[2][1] * p[1] + axes[2][2] * p[2];
        e.lo[2] = std::min(e.lo[2], d), e.hi[2] = std::max(e.hi[2], d);
      }
      Map map;
      double side = std::max({e.hi[0] - e.lo[0], e.hi[1] - e.lo[1], 1.0}) * 1.01, texel = side / (size - 4);
      double range = (e.hi[2] - e.lo[2]) * 1.01 + .1, top = e.hi[2] + range * .004;
      float* rows[2] = {map.x, map.y};
      for (int i = 0; i < 2; ++i) {
        for (int j = 0; j < 3; ++j) rows[i][j] = float(axes[i][j] / texel);
        rows[i][3] = float(size / 2.0 - (e.lo[i] + e.hi[i]) / 2 / texel);
      }
      for (int j = 0; j < 3; ++j) map.z[j] = float(-axes[2][j] / range);
      map.z[3] = float(top / range);
      map.size = float(size), map.texel = float(texel), map.strength = float(strength), map.range = float(range);
      return map;
    };
    if (shadow_size) fr.shadow = fit(along, sun, shadow_size, 1);
    if (occlusion > 0) fr.open = fit(above, up, 2048, occlusion);
  }

  // Depth of the casters as the map sees them.
  static std::vector<float> draw_map(const Map& map, const Triangles& tris) {
    const int n = int(map.size);
    std::vector<float> depth(size_t(n) * n, 1.f);
    for (size_t t = tris.plain; t + 27 <= tris.data.size(); t += 27) {
      float q[3][3];
      for (int v = 0; v < 3; ++v) map.project(&tris.data[t + v * 9], q[v]);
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
    return depth;
  }

  // Share of the sun reaching a point: 16 depth tests, smoothed over three texels.
  static float sunlit(const Map& map, const std::vector<float>& depth, const float* p, const float* n) {
    const int size = int(map.size);
    if (!size) return 1;
    float at[3], q[3];
    for (int i = 0; i < 3; ++i) at[i] = p[i] + n[i] * 2 * map.texel;
    map.project(at, q);
    float gx = std::floor(q[0] - .5f), gy = std::floor(q[1] - .5f), tx = q[0] - .5f - gx, ty = q[1] - .5f - gy;
    const float wx[4] = {1 - tx, 1, 1, tx}, wy[4] = {1 - ty, 1, 1, ty};
    float lit = 0;
    for (int j = 0; j < 4; ++j)
      for (int i = 0; i < 4; ++i) {
        int x = int(gx) + i - 1, y = int(gy) + j - 1;
        if (x < 0 || y < 0 || x >= size || y >= size || q[2] <= depth[size_t(y) * size + x]) lit += wx[i] * wy[j];
      }
    return lit / 9;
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
  static void shade(const Frame& fr, const std::vector<float>& shadow, const std::vector<float>& open, const float* t, float q0, float q1, float q2,
                    float out[3]) {
    const Light& L = fr.light;
    float a[9];
    for (int i = 0; i < 9; ++i) a[i] = q0 * t[i] + q1 * t[9 + i] + q2 * t[18 + i];
    const float *p = a, *col = a + 6;
    float* n = a + 3;
    float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    const bool glows = len < 1e-3f;  // without a normal the colour is light given off, on top of the air before it
    if (!glows) n[0] /= len, n[1] /= len, n[2] /= len;
    float eye[3] = {L.eye[0] - p[0], L.eye[1] - p[1], L.eye[2] - p[2]};
    // Seen from behind: judged by the flat face, not the smooth normal, which
    // may lean away from the eye along a ridge.
    float u[3] = {t[9] - t[0], t[10] - t[1], t[11] - t[2]}, v[3] = {t[18] - t[0], t[19] - t[1], t[20] - t[2]};
    float face[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
    auto dot = [](const float* x, const float* y) { return x[0] * y[0] + x[1] * y[1] + x[2] * y[2]; };
    if (dot(n, face) * dot(face, eye) < 0) n[0] = -n[0], n[1] = -n[1], n[2] = -n[2];
    float up = n[1] * .5f + .5f, sun = std::max(0.f, dot(n, L.sun)) * .95f;
    if (sun > 0) sun *= sunlit(fr.shadow, shadow, p, n) * fr.clouds.at(p);
    float sky = glows ? 0 : .62f * skylit(fr.open, open, p, n);
    float d = std::sqrt(dot(eye, eye)) * L.density, f = 1 - std::exp(-d * d);
    for (int i = 0; i < 3; ++i) {
      float hemi = L.ground[i] + (L.sky[i] - L.ground[i]) * up;
      float c = glows ? col[i] : col[i] * (hemi * sky + L.sun_color[i] * sun);
      c = glows ? c + L.fog[i] * f : c + (L.fog[i] - c) * f;
      out[i] = std::pow(std::clamp(c, 0.f, 1.f), 1 / 2.2f);
    }
  }

  static void cpu(const Frame& fr, const Triangles& all, int ss, std::vector<float>& rgba) {
    const std::vector<float>& tris = all.data;
    std::vector<float> shadow, open;
    if (fr.shadow.size > 0) shadow = draw_map(fr.shadow, all);
    if (fr.open.size > 0) open = draw_map(fr.open, all);
    const int W = fr.w * ss, H = fr.h * ss;
    // Nearest triangle per sample first, colour afterwards.
    struct Hit {
      float depth = 2, q0 = 0, q1 = 0;
      uint32_t tri = ~0u;
    };
    std::vector<Hit> hits(size_t(W) * H);
    const M4& m = fr.vp;
    for (size_t t = 0; t + 27 <= all.seen; t += 27) {
      double sx[3], sy[3], sz[3], iw[3];
      bool skip = false;
      for (int v = 0; v < 3; ++v) {
        const float* p = &tris[t + v * 9];
        double cx = m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12], cy = m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13];
        double cz = m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14], cw = m[3] * p[0] + m[7] * p[1] + m[11] * p[2] + m[15];
        if (cw <= 1e-4) { skip = true; break; }
        iw[v] = 1 / cw;
        sx[v] = (cx * iw[v] * .5 + .5) * W, sy[v] = (1 - (cy * iw[v] * .5 + .5)) * H, sz[v] = cz * iw[v];
      }
      if (skip) continue;
      double area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
      if (std::fabs(area) < 1e-12) continue;
      int x0 = std::max(0, int(std::floor(std::min({sx[0], sx[1], sx[2]})))), x1 = std::min(W - 1, int(std::ceil(std::max({sx[0], sx[1], sx[2]}))));
      int y0 = std::max(0, int(std::floor(std::min({sy[0], sy[1], sy[2]})))), y1 = std::min(H - 1, int(std::ceil(std::max({sy[0], sy[1], sy[2]}))));
      if (x0 > x1 || y0 > y1) continue;
      for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
          double px = x + .5, py = y + .5;
          double w0 = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) / area;
          double w1 = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) / area;
          double w2 = 1 - w0 - w1;
          if (w0 < 0 || w1 < 0 || w2 < 0) continue;
          double z = w0 * sz[0] + w1 * sz[1] + w2 * sz[2];
          Hit& hit = hits[size_t(y) * W + x];
          if (z < -1 || z >= hit.depth) continue;
          double q0 = w0 * iw[0], q1 = w1 * iw[1], qs = q0 + q1 + w2 * iw[2];
          hit = {float(z), float(q0 / qs), float(q1 / qs), uint32_t(t / 27)};
        }
    }
    rgba.assign(size_t(fr.w) * fr.h * 4, 0.f);
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const Hit& hit = hits[size_t(y) * W + x];
        if (hit.tri == ~0u) continue;
        float c[3], *o = &rgba[(size_t(y / ss) * fr.w + x / ss) * 4];
        shade(fr, shadow, open, &tris[size_t(hit.tri) * 27], hit.q0, hit.q1, 1 - hit.q0 - hit.q1, c);
        o[0] += c[0], o[1] += c[1], o[2] += c[2], o[3] += 1;
      }
    for (float& v : rgba) v /= float(ss * ss);  // premultiplied coverage
  }

  bool gpu(Context& ctx, const Frame& fr, const Triangles& all, std::vector<float>& rgba) {
    std::string err;
    static std::shared_ptr<gpu::Program> program;
    if (!program) program = gpu::compile(kMetal, &err, "render");
    if (!program) throw Error(err);
    const std::vector<float>& tris = all.data;
    size_t verts = tris.size() / 9, plain = all.plain / 9, seen = all.seen / 9;
    if (verts > 0xFFFFFFFFu) throw Error("scene too large for one draw");
    auto vb = gpu::buffer(std::max<size_t>(tris.size() * 4, 64));
    std::memcpy(vb->data, tris.data(), tris.size() * 4);
    auto run = [](size_t from, size_t to) {
      auto b = gpu::buffer(std::max<size_t>((to - from) * 4, 64));
      auto* ix = static_cast<uint32_t*>(b->data);
      for (size_t i = from; i < to; ++i) ix[i - from] = uint32_t(i);
      return b;
    };
    auto ib = run(0, seen), casters = run(plain, verts);
    auto draw = [&](const Map& map) {
      size_t n = size_t(map.size);
      auto out = gpu::buffer(std::max<size_t>(n * n * 4, 64));
      if (!n) return out;
      auto at = gpu::buffer(sizeof map);
      std::memcpy(at->data, &map, sizeof map);
      if (!gpu::depth_map(*program, "map_vs", *vb, *casters, uint32_t(verts - plain), *at, int(n), *out, &err)) throw Error(err);
      return out;
    };
    auto shadow = draw(fr.shadow), open = draw(fr.open);
    auto ub = gpu::buffer(16 * 4 + 6 * 16 + 2 * sizeof(Map) + 2 * 16);
    float* u = static_cast<float*>(ub->data);
    for (int i = 0; i < 16; ++i) u[i] = float(fr.vp[i]);
    const Light& L = fr.light;
    float rows[6][4] = {{L.eye[0], L.eye[1], L.eye[2], 0}, {L.sun[0], L.sun[1], L.sun[2], 0}, {L.sky[0], L.sky[1], L.sky[2], 0},
                        {L.ground[0], L.ground[1], L.ground[2], 0}, {L.sun_color[0], L.sun_color[1], L.sun_color[2], 0},
                        {L.fog[0], L.fog[1], L.fog[2], L.density}};
    std::memcpy(u + 16, rows, sizeof rows);
    std::memcpy(u + 40, &fr.shadow, sizeof(Map));
    std::memcpy(u + 56, &fr.open, sizeof(Map));
    std::memcpy(u + 72, fr.clouds.window, 16), std::memcpy(u + 76, fr.clouds.slant, 16);
    auto shade = gpu::buffer(std::max<size_t>(fr.clouds.light.size() * 4, 64));
    std::memcpy(shade->data, fr.clouds.light.data(), fr.clouds.light.size() * 4);
    const float clear[4] = {0, 0, 0, 0};
    std::vector<uint8_t> px;
    if (!gpu::raster(*program, "vs", "fs", *vb, *ib, uint32_t(seen), *ub, fr.w, fr.h, clear, px, &err, {shadow.get(), open.get(), shade.get()})) {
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
  };
  // The sky of every pixel not covered: air lit by the sun and, at night, by
  // the moon, with their discs; towards the ground it passes into the fog.
  static void heaven(const Heaven& o, const Light& L, const double look[3], const double side[3], const double rise[3], double pixel, int w, int h,
                     const std::vector<float>& rgba, std::vector<float>& behind) {
    const Daylight light = daylight_at(o.sun[1]);
    const Sky day(o.sun[1]), night(std::max(0.0, o.moon[1]));
    // Moonlight looks blue to the eye.
    const double moon_glow = o.moon[1] > 0 ? 2.2 * o.moon_light * (1 - light.day) * clamp(o.moon[1] * 8, 0, 1) : 0;
    auto disc = [pixel](double along, double radius) { return clamp((radius - std::acos(clamp(along, -1, 1))) / pixel + .5, 0, 1); };
    double beam[3];
    sunbeam(std::max(0.0, o.sun[1]), beam);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const size_t at = size_t(y) * w + x;
        if (rgba[at * 4 + 3] >= 1) continue;
        const double px = (x + .5) / w * 2 - 1, py = 1 - (y + .5) / h * 2;
        double d[3], l = 0, s = 0, m = 0;
        for (int i = 0; i < 3; ++i) d[i] = look[i] + side[i] * px + rise[i] * py, l += d[i] * d[i];
        l = std::sqrt(l);
        for (int i = 0; i < 3; ++i) d[i] /= l, s += d[i] * o.sun[i], m += d[i] * o.moon[i];
        const double up = std::max(0.0, d[1]), veil = d[1] < 0 ? 1 - .7 * std::exp(d[1] / .12) : .3 * std::exp(-up / .035);
        double c[3] = {0, 0, 0}, pale[3] = {0, 0, 0};
        if (o.open > 0) {
          day.at(up, s, c);
          if (moon_glow > 0) night.at(up, m, pale);
        }
        const double sun = d[1] > 0 ? disc(s, .00465) : 0, full = d[1] > 0 && moon_glow > 0 ? disc(m, .0052) : 0;
        double lit = 0;
        if (full > 0) {
          // A ball lit by the sun: the side turned to it is bright.
          double out = 0, back = std::sqrt(std::max(0.0, 1 - (1 - m * m) / (.0052 * .0052)));
          for (int i = 0; i < 3; ++i) out += ((d[i] - o.moon[i] * m) / .0052 - o.moon[i] * back) * o.sun[i];
          lit = full * clamp(out * 3, 0, 1);
        }
        for (int i = 0; i < 3; ++i) {
          const double dark = .5 * L.sky[i] * (1 - light.day);
          double v = 1 - std::exp(-(c[i] * light.glow + pale[i] * moon_glow * (.55 + .3 * i) + beam[i] * sun * 40 * light.glow));
          v += dark + lit * .9 * (1 - .06 * i);
          const double cover = L.fog[i] + (L.sky[i] / 1.1 - L.fog[i]) * eased(up * 2.5);
          v = cover + (v - cover) * o.open;
          behind[at * 3 + size_t(i)] = float(v + (L.fog[i] - v) * veil);
        }
      }
  }

  // Shafts of rain under the clouds, seen against the sky, one ray for every
  // block of pixels.
  static void curtains(const ShowerField& rain, double mm, const Light& L, const double eye[3], const double look[3], const double side[3], const double rise[3], int w, int h,
                       const std::vector<float>& rgba, std::vector<float>& behind) {
    constexpr int kBlock = 8, kSteps = 48;
    const int bw = w / kBlock + 2, bh = h / kBlock + 2;
    std::vector<float> seen(size_t(bw) * bh * 2);  // how much hides the sky, and how far off it is
    for (int by = 0; by < bh; ++by)
      for (int bx = 0; bx < bw; ++bx) {
        const double px = double(bx) * kBlock / w * 2 - 1, py = 1 - double(by) * kBlock / h * 2;
        double d[3], l = 0;
        for (int i = 0; i < 3; ++i) d[i] = look[i] + side[i] * px + rise[i] * py, l += d[i] * d[i];
        l = std::sqrt(l);
        for (double& v : d) v /= l;
        const double up = std::max(0.0, d[1]), end = std::min(16000.0, (rain.base - eye[1]) / std::max(1e-6, up));
        if (end <= 0) continue;
        double left = 1, far = 0;
        for (int i = 0; i < kSteps; ++i) {
          const double u = (i + .5) / kSteps, t = end * u * u, step = end * 2 * u / kSteps;
          const double fell = mm * rain.at(eye[0] + d[0] * t, eye[1] + up * t, eye[2] + d[2] * t);
          if (fell < .05) continue;
          const double part = left * (1 - std::exp(-.000365 * std::pow(fell, .63) * step));  // what rain takes from a beam of light
          far += part * (1 - std::exp(-t / 9000)), left -= part;
        }
        float* to = &seen[(size_t(by) * bw + size_t(bx)) * 2];
        to[0] = float((1 - left) * (d[1] < 0 ? std::exp(d[1] / .12) : 1)), to[1] = float(far / std::max(1e-9, 1 - left));
      }
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const size_t at = size_t(y) * w + x;
        if (rgba[at * 4 + 3] >= 1) continue;
        const double u = (x % kBlock + .5) / kBlock, v = (y % kBlock + .5) / kBlock;
        const float* a = &seen[(size_t(y / kBlock) * bw + size_t(x / kBlock)) * 2];
        auto mix = [&](int i) { return (a[i] * (1 - u) + a[i + 2] * u) * (1 - v) + (a[bw * 2 + i] * (1 - u) + a[bw * 2 + i + 2] * u) * v; };
        const double hides = mix(0), far = mix(1);
        for (int i = 0; i < 3; ++i) {
          const double grey = .27 * L.sky[i] + .2 * L.fog[i], c = grey + (L.fog[i] - grey) * far;
          behind[at * 3 + size_t(i)] += float((c - behind[at * 3 + size_t(i)]) * hides);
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

  Json image(Context& ctx, const Json& a) {
    ctx.ensure_size();
    const int n = ctx.n;
    Frame fr;
    fr.w = std::clamp(a.integer("width", 1280), 16, 8192);
    fr.h = std::clamp(a.integer("height", 800), 16, 8192);
    int ss = std::clamp(a.integer("supersample", 2), 1, 4);
    int shadow_size = a.integer("shadows", 4096);
    if (shadow_size && (shadow_size < 256 || shadow_size > 8192)) throw Error("shadows must be 0 or 256..8192");
    int cloud_scale = a.integer("cloud_scale", 2);
    if (cloud_scale < 1 || cloud_scale > 8) throw Error("cloud_scale must be 1..8");
    double occlusion = a.num("occlusion", .75);
    if (!(occlusion >= 0 && occlusion <= 1)) throw Error("occlusion must be 0..1");
    Scene scene;
    if (ctx.gather) ctx.gather(scene);
    if (scene.meshes.empty()) present(ctx, scene);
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
    double up[3] = {0, 1, 0};
    if (std::fabs(pitch) > 89.5 * M_PI / 180) up[0] = 0, up[1] = 0, up[2] = -1;
    M4 view = look_at(eye, target, up);
    M4 proj = ortho_view ? ortho(n / 2.0 * std::max(1.0, aspect), n / 2.0 * std::max(1.0, 1 / aspect), .1, dist * 4 + 1000)
                         : perspective(a.num("fov", 37) * M_PI / 180, aspect, .5, dist * 6 + 1200);
    fr.vp = mul(proj, view);
    auto srgb = [](uint32_t hex, float k, float out[3]) {
      for (int i = 0; i < 3; ++i) out[i] = std::pow(((hex >> (16 - 8 * i)) & 255) / 255.f, 2.2f) * k;
    };
    Light& L = fr.light;
    double sl = std::sqrt(58.0 * 58 + 92 * 92 + 38 * 38);
    L.sun[0] = float(-58 / sl), L.sun[1] = float(92 / sl), L.sun[2] = float(38 / sl);
    srgb(0xcce3ff, 1.1f, L.sky), srgb(0xb0ae9c, 1.1f, L.ground), srgb(0xffedcf, 1.05f, L.sun_color), srgb(0xd6ebec, 1, L.fog);
    L.density = float(ortho_view ? 0 : a.num("fog", .55 / dist));
    bool cloudy = false;
    const Json* flash = nullptr;
    Json weather;
    Heaven over;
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
      read3("sun", L.sun), read3("sun_color", L.sun_color), read3("sky", L.sky), read3("ground", L.ground), read3("fog", L.fog);
      if (!a.has("fog")) L.density = float(L.density * lt.num("fog_scale", 1));
      auto aim = [&](const char* key, double out[3]) {
        const Json& v = ws->second.get(key);
        if (v.size() == 3)
          for (size_t i = 0; i < 3; ++i) out[i] = v[i].number();
      };
      aim("sun", over.sun), aim("moon", over.moon);
      over.moon_light = ws->second.num("moon_light", 0);
      // Overcast and fog hide the open sky.
      over.open = (1 - ws->second.num("fog", 0)) * (1 - eased((ws->second.num("cloud", 0) - .6) / .4));
      // Where there are clouds to cast shadows, the sun between them is bright.
      float between[3] = {L.sun_color[0], L.sun_color[1], L.sun_color[2]};
      read3("sun_between_clouds", between);
      clouds_.prepare(ctx, L.sun, between, L.sky, L.ground);
      cloudy = clouds_.on();
      if (cloudy) std::copy(between, between + 3, L.sun_color);
      flash = &ws->second.get("flash");
    }
    const bool lightning = flash && flash->is_object();
    for (int i = 0; i < 3; ++i) L.eye[i] = float(eye[i]);
    Triangles tris(scene, fr.vp);
    if (cloudy) {
      double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
      for (size_t k = 0; k + 9 <= tris.seen; k += 9)
        for (int i = 0; i < 3; ++i) lo[i] = std::min<double>(lo[i], tris.data[k + i]), hi[i] = std::max<double>(hi[i], tris.data[k + i]);
      fr.clouds = clouds_.shade(lo, hi);
    }
    if (lightning) {
      // The channel takes the place of the sun while it is the brighter one.
      const Json &beam = flash->get("beam"), &way = flash->get("direction"), &spread = flash->get("spread");
      const double middle = fr.clouds.at(L.eye);  // what the clouds leave of the sun
      if (beam.size() == 3 && way.size() == 3 && beam[1].number() > L.sun_color[1] * middle) {
        fr.clouds = Clouds::Shade();
        for (size_t i = 0; i < 3; ++i) L.sun[i] = float(way[i].number()), L.sky[i] += float(L.sun_color[i] * middle * .3), L.sun_color[i] = float(beam[i].number());
      }
      for (size_t i = 0; i < 3 && spread.size() == 3; ++i) L.sky[i] += float(spread[i].number()), L.ground[i] += float(.5 * spread[i].number()), L.fog[i] += float(.35 * spread[i].number());
    }
    place_maps(fr, tris, shadow_size, occlusion);
    std::vector<float> rgba;
    std::string device = "cpu";
    if (ctx.device == "gpu") {
      try {
        if (gpu(ctx, fr, tris, rgba)) device = "gpu";
        else if (ctx.gpu_required) throw Error(ctx.notes.empty() ? "raster failed" : ctx.notes.back());
      } catch (const std::exception& e) {
        if (ctx.gpu_required) throw Error(std::string("render gpu failed: ") + e.what());
        ctx.notes.push_back(std::string("render gpu unavailable: ") + e.what());
      }
    }
    if (device == "cpu") cpu(fr, tris, ss, rgba);
    // Sky behind uncovered pixels, in linear light while clouds are laid over it.
    std::vector<float> behind(size_t(fr.w) * fr.h * 3);
    const double tall = std::tan(a.num("fov", 37) * M_PI / 360);
    double look[3], side[3], rise[3];  // the rows of the view matrix
    for (int i = 0; i < 3; ++i) look[i] = -view[i * 4 + 2], side[i] = view[i * 4] * tall * aspect, rise[i] = view[i * 4 + 1] * tall;
    if (ortho_view) {
      const float plain[3] = {.029f, .036f, .029f};
      for (size_t i = 0; i < behind.size(); ++i) behind[i] = plain[i % 3];
    } else heaven(over, L, look, side, rise, 2 * tall / fr.h, fr.w, fr.h, rgba, behind);
    size_t rays = 0;
    bool cloud_gpu = false;
    if (cloudy && !ortho_view) {
      const Clouds::View from{eye, look, side, rise, fr.w, fr.h, cloud_scale};
      cloud_gpu = device == "gpu";
      if (cloud_gpu) {
        try {
          rays = clouds_.over(from, rgba, behind, true);
        } catch (const std::exception& e) {
          if (ctx.gpu_required) throw Error(std::string("cloud gpu failed: ") + e.what());
          ctx.notes.push_back(std::string("cloud gpu unavailable: ") + e.what());
          cloud_gpu = false;
        }
      }
      if (!cloud_gpu) rays = clouds_.over(from, rgba, behind, false);
    }
    if (const Json& showers = weather.get("showers"); !ortho_view && showers_.follow(weather))
      curtains(showers_, showers.num("mm_per_hour", 0), L, eye, look, side, rise, fr.w, fr.h, rgba, behind);
    if (lightning && !ortho_view) halo(*flash, eye, look, side, rise, fr.w, fr.h, rgba, behind);
    // Composited with premultiplied coverage.
    std::vector<uint8_t> px(size_t(fr.w) * fr.h * 3);
    for (size_t k = 0; k < px.size() / 3; ++k) {
      const float* c = &rgba[k * 4];
      for (int i = 0; i < 3; ++i) {
        const double bg = c[3] < 1 ? std::pow(clamp(behind[k * 3 + i], 0, 1), 1 / 2.2) : 0;
        px[k * 3 + i] = uint8_t(std::lround(clamp(c[i] + bg * (1 - c[3]), 0, 1) * 255));
      }
    }
    auto png = io::png(fr.w, fr.h, 3, 8, px);
    Json r = Json::object();
    r["width"] = fr.w, r["height"] = fr.h, r["device"] = device, r["triangles"] = tris.seen / 27, r["cloud_rays"] = double(rays);
    if (rays) r["cloud_device"] = cloud_gpu ? "gpu" : "cpu";
    if (a.has("path")) {
      std::string path = a.text("path", "");
      std::ofstream f(path, std::ios::binary);
      if (!f) throw Error("cannot write " + path);
      f.write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
      r["path"] = path;
    }
    if (a.text("encode", "") == "base64") r["png_base64"] = io::base64(png.data(), png.size());
    return r;
  }
};

}  // namespace
TESSERA_ENGINE(Render, "render")
}  // namespace tessera
