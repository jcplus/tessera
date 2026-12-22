#include "physics.hpp"

namespace tessera::physics {

static tessera::Material render_material(const Material& m) {
  std::string name = m.name;
  if (name == "metal")  return {.28f, .90f, 0, .6f};
  if (name == "ice")    return {.12f, 0, 0, .95f};
  if (name == "rubber") return {.85f, 0, .25f, .15f};
  if (name == "stone")  return {.80f, 0, 0, .30f};
  return {.72f, 0, 0, .28f};  // wood
}

void presentBodies(const Bodies& bodies, Scene& scene) {
  if (bodies.empty()) return;
  MeshBuilder mesh;
  for (const Body& b : bodies) {
    auto& p = mesh.m.positions;
    size_t start = p.size();
    double color[3];
    MeshBuilder::rgb(b.mat.color,1,color);
    if (b.shape == Shape::Box) {
      mesh.box(0,0,0,2*b.half.x,2*b.half.y,2*b.half.z,b.mat.color);
    } else if (b.shape == Shape::Sphere) {
      constexpr int slices = 16, rings = 8;
      for (int j = 0; j <= rings; ++j) {
        double angle = j*std::numbers::pi/rings;
        double r     = b.half.x*std::sin(angle);
        for (int i = 0; i < slices; ++i) {
          double a   = i*2*std::numbers::pi/slices;
          uint32_t k = uint32_t(p.size()/3), l = i+1 == slices ? k+1-slices : k+1;
          mesh.vertex(r*std::cos(a),b.half.x*std::cos(angle),r*std::sin(a),color);
          if (j < rings-1) mesh.m.indices.insert(mesh.m.indices.end(),{k,l+slices,k+slices});
          if (j > 0 && j < rings) mesh.m.indices.insert(mesh.m.indices.end(),{k,l,l+slices});
        }
      }
    } else if (b.shape == Shape::Capsule) {
      constexpr int slices = 16, hemi = 4;
      const double rad = b.half.x, hh = b.half.y;
      const int rings = 2 * hemi + 1;
      for (int j = 0; j <= rings; ++j) {
        double y = 0, r = 0;
        if (j <= hemi) {
          double ang = j * (std::numbers::pi * .5) / hemi;
          y = hh + rad * std::cos(ang), r = rad * std::sin(ang);
        } else {
          double ang = (j - hemi - 1) * (std::numbers::pi * .5) / hemi;
          y = -hh - rad * std::sin(ang), r = rad * std::cos(ang);
        }
        for (int i = 0; i < slices; ++i) {
          double a = i * 2 * std::numbers::pi / slices;
          uint32_t k = uint32_t(p.size() / 3), l = i + 1 == slices ? k + 1 - slices : k + 1;
          mesh.vertex(r * std::cos(a), y, r * std::sin(a), color);
          if (j < rings) {
            if (j > 0) mesh.m.indices.insert(mesh.m.indices.end(), {k, l, l + slices});
            if (j < rings - 1) mesh.m.indices.insert(mesh.m.indices.end(), {k, l + slices, k + slices});
          }
        }
      }
    } else if (b.shape == Shape::Convex) {
      for (const HullFace& f : b.faces) {
        uint32_t base = uint32_t(p.size() / 3);
        for (uint16_t id : {f.a, f.b, f.c}) {
          const V& v = b.hull[id];
          mesh.vertex(v.x, v.y, v.z, color);
        }
        mesh.m.indices.insert(mesh.m.indices.end(), {base, base + 1, base + 2});
      }
    }
    tessera::Material rm = render_material(b.mat);
    size_t v_from = start / 3, v_to = p.size() / 3;
    mesh.m.materials.reserve(v_to * 4);
    for (size_t v = v_from; v < v_to; ++v)
      mesh.m.materials.insert(mesh.m.materials.end(), {rm.roughness, rm.metal, rm.sheen, rm.specular});
    for (size_t i = start; i < p.size(); i += 3) {
      V v    = b.p+b.q.rotate({p[i],p[i+1],p[i+2]});
      p[i]   = float(v.x);
      p[i+1] = float(v.y);
      p[i+2] = float(v.z);
    }
  }
  scene.add(mesh.done("physics"));
}

void presentLamps(const Bodies& bodies, double dark, Scene& scene) {
  for (const Body& b : bodies)
    for (const Lantern& a : b.lamps) {
      if (a.when == Lantern::Never || (a.when == Lantern::Dusk && dark < .4)) continue;
      const V p = b.p+b.q.rotate(a.at);
      Lamp l;
      l.at[0] = float(p.x), l.at[1] = float(p.y), l.at[2] = float(p.z);
      for (int i = 0; i < 3; ++i) l.color[i] = float(a.color[i]*a.bright);
      l.half_w = float(a.size[0]/2), l.half_h = float(a.size[1]/2);
      l.cast   = float(a.cast), l.reach = float(a.reach), l.body = b.id;
      scene.shine(l);
    }
}

}  // namespace tessera::physics
