// Meshes, scenes, areas and paths on the grid.
#include <algorithm>
#include <cmath>
#include <cstring>

#include "tessera/kernel/grid.hpp"
#include "tessera/kernel/scene.hpp"

namespace tessera {

// ---------------------------------------------------------------- packets
void Mesh::compute_normals() {
  normals.assign(positions.size(), 0.f);
  for (size_t t = 0; t + 2 < indices.size(); t += 3) {
    const float* a = &positions[indices[t] * 3];
    const float* b = &positions[indices[t + 1] * 3];
    const float* c = &positions[indices[t + 2] * 3];
    float u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    float nx = u[1] * v[2] - u[2] * v[1], ny = u[2] * v[0] - u[0] * v[2], nz = u[0] * v[1] - u[1] * v[0];
    for (int k = 0; k < 3; ++k) {
      float* nn = &normals[indices[t + k] * 3];
      nn[0] += nx, nn[1] += ny, nn[2] += nz;
    }
  }
  for (size_t i = 0; i < normals.size(); i += 3) {
    float l = std::sqrt(normals[i] * normals[i] + normals[i + 1] * normals[i + 1] + normals[i + 2] * normals[i + 2]);
    if (l > 0) normals[i] /= l, normals[i + 1] /= l, normals[i + 2] /= l;
    else normals[i + 1] = 1;
  }
}
Mesh lamp_mesh(const std::vector<Lamp>& lamps) {
  MeshBuilder b;
  for (const Lamp& l : lamps) {
    if (l.half_w <= 0) continue;
    const double c[3] = {l.color[0], l.color[1], l.color[2]};
    const float* f = l.face;
    const uint32_t i = uint32_t(b.m.positions.size() / 3);
    if (f[0] == 0 && f[2] == 0) {
      b.box(l.at[0], l.at[1], l.at[2], 2 * l.half_w, 2 * l.half_h, 2 * l.half_w, 0xffffff);
      for (size_t k = size_t(i) * 3; k < b.m.colors.size(); ++k) b.m.colors[k] = l.color[k % 3];
      continue;
    }
    for (int k = 0; k < 4; ++k) {
      const double u = (k == 0 || k == 3 ? -1 : 1) * l.half_w, v = (k < 2 ? -1 : 1) * l.half_h;
      b.vertex(l.at[0] + f[0] * .004 + f[2] * u, l.at[1] + v, l.at[2] + f[2] * .004 - f[0] * u, c);
    }
    b.m.indices.insert(b.m.indices.end(), {i, i + 1, i + 2, i, i + 2, i + 3});
  }
  Mesh m = b.done("lamps");
  m.casts_shadow = false, m.glows = true;
  return m;
}

const Mesh* Scene::find(const std::string& name) const {
  for (const auto& m : meshes)
    if (m.name == name) return &m;
  return nullptr;
}

std::vector<Vec2> read_path(const Json& j) {
  std::vector<Vec2> out;
  if (!j.is_array()) throw Error("path must be an array of [x,z] points");
  for (const auto& p : j.items()) {
    if (p.is_array() && p.size() >= 2) out.push_back({p[0].number(), p[p.size() == 3 ? 2 : 1].number()});
    else if (p.is_object()) out.push_back({p.num("x", 0), p.num("z", 0)});
    else throw Error("path point must be [x,z] or {x,z}");
    if (!std::isfinite(out.back().x) || !std::isfinite(out.back().z)) throw Error("path point is not finite");
  }
  return out;
}
std::vector<Vec2> circle_path(double x, double z, double r, int segments) {
  std::vector<Vec2> out;
  for (int i = 0; i < segments; ++i) {
    double a = 2 * M_PI * i / segments;
    out.push_back({x + r * std::cos(a), z + r * std::sin(a)});
  }
  return out;
}
std::vector<Area> fill_polygon(int n, const std::vector<Vec2>& path) {
  std::vector<Area> out;
  if (path.size() < 3) return out;
  for (int z = 0; z < n; ++z) {
    std::vector<double> xs;
    for (size_t i = 0; i < path.size(); ++i) {
      const Vec2 &p = path[i], &q = path[(i + 1) % path.size()];
      if ((p.z > z) != (q.z > z)) xs.push_back(p.x + (q.x - p.x) * (z - p.z) / (q.z - p.z));
    }
    std::sort(xs.begin(), xs.end());
    for (size_t j = 0; j + 1 < xs.size(); j += 2)
      for (int x = std::max(0, int(std::ceil(xs[j]))); x < std::min<double>(n, xs[j + 1]); ++x) {
        double d = 1e30;
        for (size_t i = 0; i < path.size(); ++i) {
          const Vec2 &p = path[i], &q = path[(i + 1) % path.size()];
          double u = q.x - p.x, v = q.z - p.z, len = u * u + v * v;
          double t = clamp(((x - p.x) * u + (z - p.z) * v) / (len ? len : 1), 0, 1);
          d = std::min(d, (x - p.x - t * u) * (x - p.x - t * u) + (z - p.z - t * v) * (z - p.z - t * v));
        }
        out.push_back({x, z, z * n + x, std::sqrt(d)});
      }
  }
  return out;
}
std::vector<Area> fill_band(int n, const std::vector<Vec2>& path, double r) {
  std::map<int, Area> cells;
  for (size_t j = 0; j < path.size(); ++j) {
    const Vec2& b = path[j];
    const Vec2& a = j ? path[j - 1] : b;
    double dx = b.x - a.x, dz = b.z - a.z;
    int z0 = std::max(1, int(std::floor(std::min(a.z, b.z) - r))), z1 = std::min(n - 2, int(std::ceil(std::max(a.z, b.z) + r)));
    int x0 = std::max(1, int(std::floor(std::min(a.x, b.x) - r))), x1 = std::min(n - 2, int(std::ceil(std::max(a.x, b.x) + r)));
    for (int z = z0; z <= z1; ++z)
      for (int x = x0; x <= x1; ++x) {
        double len = dx * dx + dz * dz;
        double t = clamp(((x - a.x) * dx + (z - a.z) * dz) / (len ? len : 1), 0, 1);
        double d = r - std::hypot(x - a.x - t * dx, z - a.z - t * dz);
        int k = z * n + x;
        auto it = cells.find(k);
        if (d > 0 && (it == cells.end() || it->second.d < d)) cells[k] = {x, z, k, d};
      }
  }
  std::vector<Area> out;
  for (auto& [k, c] : cells) out.push_back(c);
  return out;
}
std::vector<Area> read_area(int n, const Json& a, double default_radius) {
  if (a.has("circle")) {
    const Json& c = a.get("circle");
    return fill_polygon(n, circle_path(c.num("x", n / 2.0), c.num("z", n / 2.0), std::max(1.0, c.num("r", 10))));
  }
  auto path = read_path(a.get("path"));
  if (a.has("radius") || path.size() < 3) return fill_band(n, path, a.num("radius", default_radius));
  return fill_polygon(n, path);
}

Json op_spec(const char* summary, Json params) {
  Json o = Json::object();
  o["summary"] = summary;
  o["params"] = params.is_null() ? Json::object() : std::move(params);
  return o;
}

bool Scene::from_engine(const std::string& id) const { return engines.empty() || std::find(engines.begin(), engines.end(), id) != engines.end(); }
bool Scene::wants(const std::string& name) const {
  return names.empty() || std::any_of(names.begin(), names.end(), [&](const std::string& w) {
    return !w.empty() && w.back() == '*' ? name.compare(0, w.size() - 1, w, 0, w.size() - 1) == 0 : name == w;
  });
}

void declare(Json& d, const char* outputs, const std::vector<std::string>& also) {
  d["outputs"] = Json::parse(outputs);
  Json writes = Json::array();
  for (const auto& [name, spec] : d["outputs"].members()) writes.push(name);
  for (const auto& name : also) writes.push(name);
  d["writes"] = writes;
}

}  // namespace tessera
