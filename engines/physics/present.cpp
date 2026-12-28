#include <map>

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

namespace {
// Cuts each side of the triangles from `first` on in two, so that they can bend.
void finer(Mesh& m, size_t first, size_t first_index) {
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> between;
  std::vector<uint32_t> out;
  const auto half = [&](uint32_t a, uint32_t b) {
    const auto [it, fresh] = between.emplace(std::minmax(a, b), uint32_t(m.positions.size() / 3));
    if (fresh)
      for (size_t k = 0; k < 3; ++k) m.positions.push_back((m.positions[a * 3 + k] + m.positions[b * 3 + k]) / 2), m.colors.push_back(m.colors[first * 3 + k]);
    return it->second;
  };
  for (size_t i = first_index; i + 2 < m.indices.size(); i += 3) {
    const uint32_t a = m.indices[i], b = m.indices[i + 1], c = m.indices[i + 2], ab = half(a, b), bc = half(b, c), ca = half(c, a);
    out.insert(out.end(), {a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca});
  }
  m.indices.resize(first_index), m.indices.insert(m.indices.end(), out.begin(), out.end());
}

// What is under the middle of a body: the ground or another body; -1 when it is in the air.
double under(const Context& ctx, const Bodies& all, const Body& b) {
  const double low = b.extent({0, -1, 0});
  double best = ctx.find("terrain.height") ? b.p.y - ctx.height(b.p.x, b.p.z) : 1e30;
  for (const Body& o : all)
    if (&o != &b)
      if (const double d = ray(o, b.p, {0, -1, 0}); d > 0) best = std::min(best, d);
  return best < low * 1.15 + .02 ? std::max(best, low * .5) : -1;
}
}  // namespace

void presentBodies(const Context& ctx, const Bodies& bodies, Scene& scene) {
  if (bodies.empty()) return;
  MeshBuilder mesh;
  for (const Body& b : bodies) {
    auto& p = mesh.m.positions;
    size_t start = p.size();
    const size_t from_index = mesh.m.indices.size();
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
    if (const double floor = b.firm > 0 ? under(ctx, bodies, b) : -1; floor > 0) {
      for (int k = 0; k < (b.shape == Shape::Box ? 4 : b.shape == Shape::Convex ? 2 : 1); ++k) finer(mesh.m, start / 3, from_index);
      Slump s;
      s.down = b.q.inv_rotate({0, -1, 0}), s.floor = floor;
      s.axis = b.half.x > b.half.y && b.half.x > b.half.z ? V{1, 0, 0} : b.half.y > b.half.z ? V{0, 1, 0} : V{0, 0, 1};
      s.share = slump_share(b.mat.density, floor * 2, b.firm);
      std::vector<float> part(p.begin() + long(start), p.end());
      slump(part, s), std::copy(part.begin(), part.end(), p.begin() + long(start));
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

// Now and then the contact goes: it stutters for a second or two, is dark for a
// moment, and comes back. In between it only wavers.
double burning(double fault, int seed, double t) {
  if (!(fault > 0)) return 1;
  const auto dice = [&](double a, double b) { const double v = std::sin(a*127.1+b*311.7+seed*74.7)*43758.5453; return v-std::floor(v); };
	// Poor contacts break more often, with shorter blackouts.
	const double rate  = 1 + 8 * std::max(0., fault - .5);
	const double kSlot = 6 / rate;
  const double slot = std::floor(t/kSlot), into = (t-slot*kSlot)*rate, wavers = 1-.05*fault*dice(std::floor(t*17),3);
  if (dice(slot,1) > fault) return wavers;
  const double from = 1+2*dice(slot,2), lasts = .5+1.8*dice(slot,4), at = into-from;
  if (at < 0 || at > lasts) return wavers;
  if (at > lasts*.55 && at < lasts*.55+.15+.5*dice(slot,5)) return 0;  // out altogether
  const double v = dice(std::floor(t*rate/.07),6);
  return v < .45 ? .03+.12*v : v < .7 ? .4 : wavers;
}

void presentLamps(const Bodies& bodies, double dark, double t, Scene& scene) {
  for (const Body& b : bodies)
    for (const Lantern& a : b.lamps) {
      if (a.when == Lantern::Never || (a.when == Lantern::Dusk && dark < .4)) continue;
      const V p = b.p+b.q.rotate(a.at);
      const double burns = burning(a.fault,b.id*16+int(&a-b.lamps.data()),t);
      Lamp l;
      l.at[0] = float(p.x), l.at[1] = float(p.y), l.at[2] = float(p.z);
      for (int i = 0; i < 3; ++i) l.color[i] = float(a.color[i]*a.bright*burns);
      l.half_w = float(a.size[0]/2), l.half_h = float(a.size[1]/2);
      l.cast   = float(a.cast), l.reach = float(a.reach), l.body = b.id, l.still = b.pinned;
      const double p0[3] = {b.p.x, b.p.y, b.p.z};
      const V ax = b.q.rotate({b.half.x, 0, 0}), ay = b.q.rotate({0, b.half.y + (b.shape == Shape::Capsule ? b.half.x : 0), 0}), az = b.q.rotate({0, 0, b.half.z});
      const double out[3] = {std::fabs(ax.x) + std::fabs(ay.x) + std::fabs(az.x), std::fabs(ax.y) + std::fabs(ay.y) + std::fabs(az.y), std::fabs(ax.z) + std::fabs(ay.z) + std::fabs(az.z)};
      for (int i = 0; i < 3; ++i) l.mount[i] = float(p0[i] - out[i] - .01), l.mount[i + 3] = float(p0[i] + out[i] + .01);
      if (a.beam[1] > 0) {
        const V way = b.q.rotate(a.way);
        l.way[0] = float(way.x), l.way[1] = float(way.y), l.way[2] = float(way.z), l.hot = float(a.beam[0]*M_PI/180), l.spill = float(a.beam[1]*M_PI/180);
      }
      scene.shine(l);
    }
}

}  // namespace tessera::physics
