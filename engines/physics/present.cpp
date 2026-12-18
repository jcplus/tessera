#include "physics.hpp"

namespace tessera::physics {

void presentBodies(const Bodies& bodies, Scene& scene) {
  if (bodies.empty()) return;
  MeshBuilder mesh;
  for (const Body& b : bodies) {
    auto& p = mesh.m.positions;
    size_t start = p.size();
    if (!b.sphere)
      mesh.box(0,0,0,2*b.half.x,2*b.half.y,2*b.half.z,b.mat.color);
    else {
      double color[3];
      MeshBuilder::rgb(b.mat.color,1,color);
      constexpr int slices = 16, rings = 8;
      for (int j = 0; j <= rings; ++j) {
        double angle = j*std::numbers::pi/rings;
        double r     = b.half.x*std::sin(angle);
        for (int i = 0; i < slices; ++i) {
          double a   = i*2*std::numbers::pi/slices;
          uint32_t k = p.size()/3, l = i+1 == slices ? k+1-slices : k+1;
          mesh.vertex(r*std::cos(a),b.half.x*std::cos(angle),r*std::sin(a),color);
          if (j < rings-1) mesh.m.indices.insert(mesh.m.indices.end(),{k,l+slices,k+slices});
          if (j > 0 && j < rings) mesh.m.indices.insert(mesh.m.indices.end(),{k,l,l+slices});
        }
      }
    }
    for (size_t i = start; i < p.size(); i += 3) {
      V v    = b.p+b.q.rotate({p[i],p[i+1],p[i+2]});
      p[i]   = v.x;
      p[i+1] = v.y;
      p[i+2] = v.z;
    }
  }
  scene.add(mesh.done("physics"));
}

}  // namespace tessera::physics
