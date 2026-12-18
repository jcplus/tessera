#ifdef TESSERA_WITH_MANIFOLD
#include "settlement.hpp"
#include "solid.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace tessera::settlement {
using Solid = manifold::Manifold;
using Op    = manifold::OpType;

void solid_box(SolidParts& parts, P3 center, P3 size) {
  parts.pieces.push_back(Solid::Cube({size[0],size[1],size[2]},true)
                         .Translate({center[0],center[1],center[2]}));
}

// Give render-only faces physical thickness before joining the components.
void solid_panel(SolidParts& parts, std::initializer_list<P3> points) {
  std::vector<manifold::vec3> prism;
  for (auto p : points) prism.push_back({p[0],p[1],p[2]});
  auto n = manifold::la::cross(prism[1]-prism[0],prism[2]-prism[0]);
  if (manifold::la::dot(n,n) < 1e-18) return;
  auto offset = n*(.025/std::sqrt(manifold::la::dot(n,n)));
  for (size_t i = 0; i < points.size(); ++i) {
    prism.push_back(prism[i]+offset);
    prism[i] -= offset;
  }
  parts.pieces.push_back(Solid::Hull(prism));
}

static void validate(const Solid& s) {
  if (s.Status() != Solid::Error::NoError || s.IsEmpty() || !(s.Volume() > 0))
    throw Error("empty or invalid solid");
}

// The top uses exactly the terrain mesh diagonal. Close its perimeter and
// bottom below both the foundation and the lowest sample in the patch.
static Solid patch(const Context& ctx, const manifold::Box& box, double margin) {
  const auto* h = ctx.find("terrain.height");
  if (!h || ctx.n < 2) throw Error("terrain boolean requires terrain.height");
  int x0 = std::max(0,int(std::floor(box.min.x-margin)));
  int z0 = std::max(0,int(std::floor(box.min.z-margin)));
  int x1 = std::min(ctx.n-1,int(std::ceil(box.max.x+margin)));
  int z1 = std::min(ctx.n-1,int(std::ceil(box.max.z+margin)));
  if (x0 >= x1 || z0 >= z1) throw Error("building outside terrain");
  manifold::MeshGL64 m;
  double low = box.min.y;
  for (int z = z0; z <= z1; ++z)
    for (int x = x0; x <= x1; ++x) {
      double y = h->data[z*ctx.n+x];
      low      = std::min(low,y);
      m.vertProperties.insert(m.vertProperties.end(),{double(x),y,double(z)});
    }
  size_t count = m.NumVert(), stride = x1-x0+1;
  for (int z = z0; z <= z1; ++z)
    for (int x = x0; x <= x1; ++x)
      m.vertProperties.insert(m.vertProperties.end(),{double(x),low-1,double(z)});
  auto side = [&](size_t a, size_t b) {
    m.triVerts.insert(m.triVerts.end(),{b,a,a+count,b,a+count,b+count});
  };
  for (int z = z0; z < z1; ++z)
    for (int x = x0; x < x1; ++x) {
      size_t a = (z-z0)*stride+x-x0, b = a+1, c = a+stride, d = c+1;
      m.triVerts.insert(m.triVerts.end(),{a,c,b,b,c,d,a+count,b+count,c+count,b+count,d+count,c+count});
      if (x == x0) side(a,c);
      if (x+1 == x1) side(d,b);
      if (z == z0) side(b,a);
      if (z+1 == z1) side(c,d);
    }
  Solid terrain(m);
  validate(terrain);
  return terrain;
}

static Solid local_solid(const Site& site, bool collision) {
  SolidParts parts;
  parts.collision = collision;
  if (is_fort(site.type)) fortification(site,&parts);
  else if (kind_of(site.type)) building(site,&parts);
  else throw Error("unknown building type");
  auto result = Solid::BatchBoolean(parts.pieces,Op::Add);
  validate(result);
  return result;
}

#ifdef TESSERA_MESH_COLLISION
Json collision_mesh(const Site& site) {
  auto solid = local_solid(site,true).Simplify(1e-5);
  validate(solid);
  auto mesh = solid.GetMeshGL();
  Json out = Json::object();
  out["positions"] = Json::list(mesh.vertProperties);
  out["indices"]   = Json::list(mesh.triVerts);
  return out;
}
#endif

Json solid_mesh(const Context& ctx, const Site& site, const Json& args) {
  auto op       = args.text("operation","building");
  auto format   = args.text("format","mesh");
  double margin = args.num("margin",2);
  if (margin < 0 || margin > 64) throw Error("margin must be 0..64");
  if (format != "mesh" && format != "obj" && format != "glb") throw Error("invalid solid format");
  if (op != "building" && op != "above" && op != "cut" && op != "union" && op != "intersection")
    throw Error("unknown terrain boolean");
  auto result = local_solid(site,false).Rotate(0,site.yaw*180/std::numbers::pi,0)
                                       .Translate({site.x,ctx.height(site.x,site.z),site.z});
  Json out = Json::object();
  out["building_volume"] = result.Volume();
  if (op != "building") {
    auto terrain = patch(ctx,result.BoundingBox(),margin);
    out["terrain_volume"] = terrain.Volume();
    if (op == "cut") result = terrain-result;
    else if (op == "above") result = result-terrain;
    else result = result.Boolean(terrain,op == "union" ? Op::Add : Op::Intersect);
  }
  result = result.Simplify(1e-5);
  validate(result);
  auto data = result.GetMeshGL();
  // Check the actual single-precision output, including the directed edge pairs.
  std::map<std::pair<uint32_t,uint32_t>,int> edges;
  for (size_t i = 0; i < data.NumTri(); ++i) {
    auto t = data.GetTriVerts(i);
    auto a = data.GetVertPos(t[0]), b = data.GetVertPos(t[1]), c = data.GetVertPos(t[2]);
    auto n = manifold::la::cross(b-a,c-a);
    if (!(manifold::la::dot(n,n) > 0)) throw Error("solid triangle lost precision");
    for (int k = 0; k < 3; ++k) {
      uint32_t u = t[k], v = t[(k+1)%3];
      int& mask  = edges[std::minmax(u,v)];
      int bit    = u < v ? 1 : 2;
      if (mask & bit) throw Error("non-manifold solid edge");
      mask |= bit;
    }
  }
  for (const auto& [edge,mask] : edges)
    if (mask != 3) throw Error("open solid edge");
  Mesh mesh;
  mesh.name      = "settlement.solid";
  mesh.positions = std::move(data.vertProperties);
  mesh.indices   = std::move(data.triVerts);
  out["format"]     = format;
  out["operation"]  = op;
  out["volume"]     = result.Volume();
  out["vertices"]   = mesh.positions.size()/3;
  out["triangles"]  = mesh.indices.size()/3;
  out["watertight"] = true;
  if (format == "mesh") {
    out["positions"] = Json::list(mesh.positions);
    out["indices"]   = Json::list(mesh.indices);
  } else {
    Scene scene;
    mesh.compute_normals();
    mesh.colors.assign(mesh.positions.size(),.75f);
    scene.add(std::move(mesh));
    if (format == "glb") {
      auto bytes = io::glb(scene,Json::object());
      out["base64"] = io::base64(bytes.data(),bytes.size());
    } else {
      auto text = io::obj(scene,Json::object());
      out["base64"] = io::base64(reinterpret_cast<const uint8_t*>(text.data()),text.size());
    }
  }
  return out;
}
}  // namespace tessera::settlement
#endif
