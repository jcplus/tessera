#include "settlement.hpp"

#ifdef TESSERA_WITH_MANIFOLD
#include "solid.hpp"
#endif

namespace tessera::settlement {

void walls(Kit& kit, const Faces& faces, const Plan& plan, double bottom, double top, uint32_t color) {
  const double w = faces.w, d = faces.d, height = top-bottom;
#ifdef TESSERA_WITH_MANIFOLD
  using Solid = manifold::Manifold;
  constexpr double thickness = .22;
  double mid = (bottom+top)*.5;
  std::vector<Solid> parts;
  parts.reserve(plan.open.size()+2);
  parts.push_back(Solid::Cube({w,height,d},true).Translate({faces.cx,mid,faces.cz}));
  parts.push_back(Solid::Cube({w-2*thickness,height+.1,d-2*thickness},true).Translate({faces.cx,mid,faces.cz}));
  for (const auto& o : plan.open) {
    if (o.y >= top || o.y+o.h <= bottom) continue;
    double sill = o.y <= bottom ? bottom-.05 : o.y;
    double lintel = o.y+o.h;
    auto center = faces.at(o.face,o.u,(sill+lintel)*.5,-thickness*.5);
    double span = thickness+.1;
    double x    = o.face < 2 ? o.w : span;
    double z    = o.face < 2 ? span : o.w;
    parts.push_back(Solid::Cube({x,lintel-sill,z},true).Translate({center[0],center[1],center[2]}));
  }
  auto shell = Solid::BatchBoolean(parts,manifold::OpType::Subtract);
  if (shell.Status() != Solid::Error::NoError || shell.IsEmpty()) throw Error("invalid facade solid");
  if (kit.solid) {
    kit.solid->pieces.push_back(std::move(shell));
    return;
  }
  auto mesh = shell.GetMeshGL();
  auto point = [&](size_t i) {
    auto p = mesh.GetVertPos(i);
    return P3{p[0],p[1],p[2]};
  };
  for (size_t i = 0; i < mesh.NumTri(); ++i) {
    auto tri = mesh.GetTriVerts(i);
    kit.tri(point(tri[0]),point(tri[1]),point(tri[2]),color);
  }
#else
  kit.box(faces.cx,bottom,faces.cz,w,height,d,color,MeshBuilder::kNoTop|MeshBuilder::kNoBottom);  // closed by the foundation and the roof
#endif
}

}  // namespace tessera::settlement
