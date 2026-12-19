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

#include "tessera/body/body.hpp"
#include "tessera/plant/plant.hpp"
#include "tessera/kernel.hpp"

namespace tessera {
namespace {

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

const char* kMetal = R"(
#include <metal_stdlib>
using namespace metal;
struct U { float4x4 vp; float4 eye; float4 sun; float4 sky; float4 ground; float4 sunc; float4 fog; };
struct V { float4 pos [[position]]; float3 n; float3 c; float3 w; };
vertex V vs(uint id [[vertex_id]], device const float* v [[buffer(0)]], constant U& u [[buffer(1)]]) {
  V o; device const float* p = v + id * 9;
  o.w = float3(p[0], p[1], p[2]); o.n = float3(p[3], p[4], p[5]); o.c = float3(p[6], p[7], p[8]);
  o.pos = u.vp * float4(o.w, 1); return o;
}
fragment float4 fs(V i [[stage_in]], constant U& u [[buffer(1)]]) {
  float3 n = normalize(i.n), toEye = u.eye.xyz - i.w;
  if (dot(n, toEye) < 0) n = -n;
  float3 hemi = mix(u.ground.rgb, u.sky.rgb, n.y * .5 + .5);
  float3 c = i.c * (hemi * .62 + u.sunc.rgb * max(0.0, dot(n, u.sun.xyz)) * .95);
  float d = length(toEye) * u.fog.w, f = 1 - exp(-d * d);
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
      "encode":"base64 to return the PNG inline","fog":"exp2 density, default 0.55/distance, scaled by weather","ignore_weather":"use the fixed daylight instead of weather.state, default false"})"));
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

  struct Frame {
    int w, h;
    M4 vp;
    Light light;
  };

  // Expands instances into world-space triangles: pos3 normal3 colour3.
  static std::vector<float> flatten(const Scene& scene, const M4& vp, size_t& triangles) {
    std::vector<float> out;
    // Rigged meshes are posed per instance; poses are shared within one of
    // 32 steps of a clip.
    std::map<std::tuple<const Mesh*, int, int>, std::pair<std::vector<float>, std::vector<float>>> poses;
    auto posed_of = [&](const Mesh& m, const Instance* s) -> const std::pair<std::vector<float>, std::vector<float>>* {
      if (!m.skin || !s || s->clip < 0 || size_t(s->clip) >= m.skin->clips.size()) return nullptr;
      const Clip& c = m.skin->clips[size_t(s->clip)];
      double f = std::fmod(s->time / std::max(1e-3f, c.duration), 1.0);
      int step = int(std::floor((f < 0 ? f + 1 : f) * 32)) % 32;
      auto key = std::make_tuple(&m, s->clip, step);
      auto it = poses.find(key);
      if (it == poses.end()) {
        std::pair<std::vector<float>, std::vector<float>> pn;
        posed(m, pose_of(*m.skin, s->clip, step / 32.0 * c.duration), pn.first, pn.second);
        it = poses.emplace(key, std::move(pn)).first;
      }
      return &it->second;
    };
    auto emit = [&](const Mesh& m, const Instance* s, double reach) {
      float c = s ? std::cos(s->yaw) : 1, sn = s ? std::sin(s->yaw) : 0;
      if (s) {  // cull whole instances outside the view
        double cx = s->x, cy = s->y, cz = s->z, r = reach * std::max({s->sx, s->sy, s->sz}) + 1;
        double clip[4];
        for (int i = 0; i < 4; ++i) clip[i] = vp[i] * cx + vp[4 + i] * cy + vp[8 + i] * cz + vp[12 + i];
        double w = clip[3];
        if (w < -r || clip[0] < -w - r * 2 || clip[0] > w + r * 2 || clip[1] < -w - r * 2 || clip[1] > w + r * 2) return;
      }
      bool has_n = m.normals.size() == m.positions.size(), has_c = m.colors.size() == m.positions.size();
      const auto* pn = posed_of(m, s);
      const std::vector<float>& P = pn ? pn->first : m.positions;
      const std::vector<float>& N = pn ? pn->second : m.normals;
      for (uint32_t idx : m.indices) {
        float x = P[idx * 3], y = P[idx * 3 + 1], z = P[idx * 3 + 2];
        float nx = has_n ? N[idx * 3] : 0, ny = has_n ? N[idx * 3 + 1] : 1, nz = has_n ? N[idx * 3 + 2] : 0;
        float r = has_c ? m.colors[idx * 3] : .7f, g = has_c ? m.colors[idx * 3 + 1] : .7f, b = has_c ? m.colors[idx * 3 + 2] : .7f;
        if (s) {
          x *= s->sx, y *= s->sy, z *= s->sz;
          nx /= s->sx, ny /= s->sy, nz /= s->sz;
          float rx = c * x + sn * z, rz = -sn * x + c * z, rnx = c * nx + sn * nz, rnz = -sn * nx + c * nz;
          x = rx + s->x, y += s->y, z = rz + s->z, nx = rnx, nz = rnz;
          r *= s->r, g *= s->g, b *= s->b;
        }
        out.insert(out.end(), {x, y, z, nx, ny, nz, r, g, b});
      }
      triangles += m.indices.size() / 3;
    };
    for (const Mesh& m : scene.meshes) {
      auto it = scene.instances.find(m.name);
      if (it == scene.instances.end()) emit(m, nullptr, 0);
      else {
        double reach = 0;  // farthest vertex from the instance's origin
        for (size_t i = 0; i + 2 < m.positions.size(); i += 3)
          reach = std::max(reach, std::hypot(double(m.positions[i]), double(m.positions[i + 1]), double(m.positions[i + 2])));
        for (const Instance& s : it->second) emit(m, &s, reach);
      }
    }
    return out;
  }

  static void shade(const Light& L, const float* p, float nx, float ny, float nz, const float* col, float out[3]) {
    float len = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (len > 0) nx /= len, ny /= len, nz /= len;
    float tx = L.eye[0] - p[0], ty = L.eye[1] - p[1], tz = L.eye[2] - p[2];
    if (nx * tx + ny * ty + nz * tz < 0) nx = -nx, ny = -ny, nz = -nz;
    float t = ny * .5f + .5f, ndl = std::max(0.f, nx * L.sun[0] + ny * L.sun[1] + nz * L.sun[2]);
    float d = std::sqrt(tx * tx + ty * ty + tz * tz) * L.density, f = 1 - std::exp(-d * d);
    for (int i = 0; i < 3; ++i) {
      float hemi = L.ground[i] + (L.sky[i] - L.ground[i]) * t;
      float c = col[i] * (hemi * .62f + L.sun_color[i] * ndl * .95f);
      c = c + (L.fog[i] - c) * f;
      out[i] = std::pow(std::clamp(c, 0.f, 1.f), 1 / 2.2f);
    }
  }

  static void cpu(const Frame& fr, const std::vector<float>& tris, int ss, std::vector<float>& rgba) {
    const int W = fr.w * ss, H = fr.h * ss;
    std::vector<float> color(size_t(W) * H * 3, 0.f), depth(size_t(W) * H, 2.f);
    std::vector<uint8_t> hit(size_t(W) * H, 0);
    const M4& m = fr.vp;
    for (size_t t = 0; t + 27 <= tris.size(); t += 27) {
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
          size_t k = size_t(y) * W + x;
          if (z < -1 || z >= depth[k]) continue;
          depth[k] = float(z);
          double q0 = w0 * iw[0], q1 = w1 * iw[1], q2 = w2 * iw[2], qs = q0 + q1 + q2;
          q0 /= qs, q1 /= qs, q2 /= qs;
          float attr[9];
          for (int i = 0; i < 9; ++i) attr[i] = float(q0 * tris[t + i] + q1 * tris[t + 9 + i] + q2 * tris[t + 18 + i]);
          shade(fr.light, attr, attr[3], attr[4], attr[5], attr + 6, &color[k * 3]);
          hit[k] = 1;
        }
    }
    rgba.assign(size_t(fr.w) * fr.h * 4, 0.f);
    for (int y = 0; y < fr.h; ++y)
      for (int x = 0; x < fr.w; ++x) {
        float* o = &rgba[(size_t(y) * fr.w + x) * 4];
        for (int j = 0; j < ss; ++j)
          for (int i = 0; i < ss; ++i) {
            size_t k = size_t(y * ss + j) * W + x * ss + i;
            if (!hit[k]) continue;
            o[0] += color[k * 3], o[1] += color[k * 3 + 1], o[2] += color[k * 3 + 2], o[3] += 1;
          }
        for (int c = 0; c < 4; ++c) o[c] /= ss * ss;  // premultiplied coverage
      }
  }

  bool gpu(Context& ctx, const Frame& fr, const std::vector<float>& tris, std::vector<float>& rgba) {
    std::string err;
    static std::shared_ptr<gpu::Program> program;
    if (!program) program = gpu::compile(kMetal, &err, "render");
    if (!program) throw Error(err);
    size_t verts = tris.size() / 9;
    if (verts > 0xFFFFFFFFu) throw Error("scene too large for one draw");
    auto vb = gpu::buffer(std::max<size_t>(tris.size() * 4, 64));
    std::memcpy(vb->data, tris.data(), tris.size() * 4);
    auto ib = gpu::buffer(std::max<size_t>(verts * 4, 64));
    auto* ix = static_cast<uint32_t*>(ib->data);
    for (size_t i = 0; i < verts; ++i) ix[i] = uint32_t(i);
    auto ub = gpu::buffer(16 * 4 + 7 * 16);
    float* u = static_cast<float*>(ub->data);
    for (int i = 0; i < 16; ++i) u[i] = float(fr.vp[i]);
    const Light& L = fr.light;
    float rows[7][4] = {{L.eye[0], L.eye[1], L.eye[2], 0}, {L.sun[0], L.sun[1], L.sun[2], 0}, {L.sky[0], L.sky[1], L.sky[2], 0},
                        {L.ground[0], L.ground[1], L.ground[2], 0}, {L.sun_color[0], L.sun_color[1], L.sun_color[2], 0},
                        {L.fog[0], L.fog[1], L.fog[2], L.density}, {0, 0, 0, 0}};
    std::memcpy(u + 16, rows, sizeof rows);
    const float clear[4] = {0, 0, 0, 0};
    std::vector<uint8_t> px;
    if (!gpu::raster(*program, "vs", "fs", *vb, *ib, uint32_t(verts), *ub, fr.w, fr.h, clear, px, &err)) {
      ctx.notes.push_back("render gpu failed: " + err);
      return false;
    }
    rgba.resize(px.size());
    for (size_t i = 0; i < px.size(); ++i) rgba[i] = px[i] / 255.f;
    return true;
  }

  Json image(Context& ctx, const Json& a) {
    ctx.ensure_size();
    const int n = ctx.n;
    Frame fr;
    fr.w = std::clamp(a.integer("width", 1280), 16, 8192);
    fr.h = std::clamp(a.integer("height", 800), 16, 8192);
    int ss = std::clamp(a.integer("supersample", 2), 1, 4);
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
    double bg_top[3] = {.22, .63, .93}, bg_low[3] = {.89, .95, .90};
    auto ws = ctx.records.find("weather.state");
    if (ws != ctx.records.end() && ws->second.is_object() && ws->second.get("light").is_object() && !a.flag("ignore_weather", false)) {
      const Json& lt = ws->second.get("light");
      auto read3 = [&](const char* key, float out[3]) {
        const Json& v = lt.get(key);
        if (v.is_array() && v.size() >= 3)
          for (int i = 0; i < 3; ++i) out[i] = float(v[i].number());
      };
      read3("sun", L.sun), read3("sun_color", L.sun_color), read3("sky", L.sky), read3("ground", L.ground), read3("fog", L.fog);
      if (!a.has("fog")) L.density = float(L.density * lt.num("fog_scale", 1));
      for (int i = 0; i < 3; ++i) bg_top[i] = std::pow(L.sky[i] / 1.1, 1 / 2.2), bg_low[i] = std::pow(std::min(1.f, L.fog[i]), 1 / 2.2);
    }
    for (int i = 0; i < 3; ++i) L.eye[i] = float(eye[i]);
    size_t triangles = 0;
    auto tris = flatten(scene, fr.vp, triangles);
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
    // Sky behind uncovered pixels, composited with premultiplied coverage.
    std::vector<uint8_t> px(size_t(fr.w) * fr.h * 3);
    for (int y = 0; y < fr.h; ++y) {
      double t = eased(1 - double(y) / fr.h * 1.6);
      double bg[3] = {bg_low[0] + (bg_top[0] - bg_low[0]) * t, bg_low[1] + (bg_top[1] - bg_low[1]) * t, bg_low[2] + (bg_top[2] - bg_low[2]) * t};
      if (ortho_view) bg[0] = .2, bg[1] = .22, bg[2] = .2;
      for (int x = 0; x < fr.w; ++x) {
        const float* c = &rgba[(size_t(y) * fr.w + x) * 4];
        for (int i = 0; i < 3; ++i) px[(size_t(y) * fr.w + x) * 3 + i] = uint8_t(std::lround(clamp(c[i] + bg[i] * (1 - c[3]), 0, 1) * 255));
      }
    }
    auto png = io::png(fr.w, fr.h, 3, 8, px);
    Json r = Json::object();
    r["width"] = fr.w, r["height"] = fr.h, r["device"] = device, r["triangles"] = triangles;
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
