#ifdef TESSERA_WITH_JOLT
#include "physics.hpp"
#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayerInterfaceTable.h>
#include <Jolt/Physics/Collision/BroadPhase/ObjectVsBroadPhaseLayerFilterTable.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/PlaneShape.h>
#ifdef TESSERA_MESH_COLLISION
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#endif
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>

namespace tessera::physics {
namespace {
using namespace JPH;
struct Runtime {
  JPH::Factory factory;
  Runtime() {
    JPH::Factory::sInstance = &factory;
    RegisterTypes();
  }
  ~Runtime() {
    UnregisterTypes();
    JPH::Factory::sInstance = nullptr;
  }
};

Vec3 vec(V v) { return Vec3(float(v.x),float(v.y),float(v.z)); }
V vec(Vec3 v) { return {v.GetX(),v.GetY(),v.GetZ()}; }

const Json& record(const Context& ctx, const char* key) {
  static const Json empty = Json::array();
  auto it = ctx.records.find(key);
  return it == ctx.records.end() ? empty : it->second;
}

struct Layers {
  BroadPhaseLayerInterfaceTable broad{2,2};
  ObjectLayerPairFilterTable pairs{2};
  Layers() {
    broad.MapObjectToBroadPhaseLayer(0,BroadPhaseLayer(0));
    broad.MapObjectToBroadPhaseLayer(1,BroadPhaseLayer(1));
    pairs.EnableCollision(0,1);
    pairs.EnableCollision(1,1);
  }
};

BodyCreationSettings settings(const Body& b) {
  bool moving = b.id != 0;
  RefConst<Shape> shape;
  if (b.sphere) shape = new SphereShape(float(b.half.x));
  else shape = new BoxShape(vec(b.half),0);
  auto v = b.q.v;
  Quat q(float(v.x),float(v.y),float(v.z),float(b.q.w));
  BodyCreationSettings s(shape,vec(b.p),q.Normalized(),moving ? EMotionType::Dynamic : EMotionType::Static,moving ? 1 : 0);
  s.mFriction    = float(b.mat.friction);
  s.mRestitution = float(b.mat.bounce);
  if (moving) {
    s.mMotionQuality           = b.ccd ? EMotionQuality::LinearCast : EMotionQuality::Discrete;
    s.mOverrideMassProperties  = EOverrideMassProperties::CalculateInertia;
    s.mMassPropertiesOverride.mMass = float(1/b.inverseMass);
    s.mLinearVelocity          = vec(b.velocity);
    s.mAngularVelocity         = vec(b.spin);
    s.mLinearDamping           = 0;
    s.mAngularDamping          = .25f;
    s.mMaxLinearVelocity       = 100000;
    s.mMaxAngularVelocity      = 10000;
  }
  return s;
}

#ifdef TESSERA_MESH_COLLISION
RefConst<Shape> mesh_shape(const Json& mesh) {
  const auto& p = mesh.get("positions").items();
  const auto& t = mesh.get("indices").items();
  if (p.empty() || t.empty() || p.size()%3 || t.size()%3) throw Error("invalid building mesh");
  VertexList vertices;
  IndexedTriangleList triangles;
  vertices.reserve(p.size()/3);
  triangles.reserve(t.size()/3);
  for (size_t i = 0; i < p.size(); i += 3)
    vertices.emplace_back(float(p[i].number()),float(p[i+1].number()),float(p[i+2].number()));
  auto index = [&](size_t i) {
    double x = t[i].number();
    if (!(x >= 0 && x < vertices.size() && x == std::floor(x))) throw Error("invalid building mesh index");
    return uint32_t(x);
  };
  for (size_t i = 0; i < t.size(); i += 3)
    triangles.emplace_back(index(i),index(i+1),index(i+2),0);
  MeshShapeSettings meshSettings(std::move(vertices),std::move(triangles));
  auto shape = meshSettings.Create();
  if (shape.HasError()) throw Error(shape.GetError().c_str());
  return shape.Get();
}

std::vector<BodyCreationSettings> structures(const Context& ctx) {
  std::vector<BodyCreationSettings> result;
  const auto& sites = record(ctx,"settlement.sites").items();
  const auto& data  = record(ctx,"settlement.colliders");
  // An impulse can be applied before settlement publishes its first tick.
  if (sites.empty() || !data.has("meshes")) return result;
  const auto& refs = data.get("refs").items();
  if (refs.size() != sites.size()) throw Error("building collider count mismatch");
  std::vector<RefConst<Shape>> shapes;
  for (const auto& mesh : data.get("meshes").items()) shapes.push_back(mesh_shape(mesh));
  for (size_t i = 0; i < sites.size(); ++i) {
    auto& site = sites[i];
    double id  = refs[i].number();
    if (!(id >= 0 && id < shapes.size() && id == std::floor(id))) throw Error("invalid building collider");
    double x   = site.num("x",0), z = site.num("z",0);
    Vec3 pos(float(x),float(ctx.height(x,z)),float(z));
    auto yaw = Quat::sRotation(Vec3::sAxisY(),float(site.num("yaw",0)));
    result.emplace_back(shapes[size_t(id)],pos,yaw,EMotionType::Static,0);
    result.back().mFriction = .75f;
  }
  return result;
}
#endif

// LinearCast sweeps the centre alone. Limit each rotating corner's arc
// to half the smallest half-extent, even for a stationary centre.
double angular_step(const Bodies& bodies, double limit) {
  for (const auto& b : bodies) {
    if (!b.ccd || b.sphere || b.sleeping()) continue;
    double speed = length(b.spin)*length(b.half);
    double width = std::min({b.half.x,b.half.y,b.half.z});
    if (speed*limit > .5*width) limit = .5*width/speed;
  }
  return limit;
}

BodyCreationSettings ground(const Context& ctx) {
  auto* h = ctx.find("terrain.height");
  if (!h || std::all_of(h->data.begin(),h->data.end(),[&](float x) { return x == h->data.front(); })) {
    auto plane = new PlaneShape(Plane(Vec3::sAxisY(),0),nullptr,100000);
    return BodyCreationSettings(plane,Vec3(0,float(ctx.height(0,0)),0),Quat::sIdentity(),EMotionType::Static,0);
  }
  // A quarter turn maps the heightfield diagonal to the terrain mesh split.
  int n = ctx.n;
  std::vector<float> samples(size_t(n)*n);
  for (int z = 0; z < n; ++z)
    for (int x = 0; x < n; ++x) samples[x*n+n-1-z] = h->data[z*n+x];
  HeightFieldShapeSettings hf(samples.data(),Vec3::sZero(),Vec3::sReplicate(1),n);
  auto result = hf.Create();
  if (result.HasError()) throw Error(result.GetError().c_str());
  return BodyCreationSettings(result.Get(),Vec3(0,0,float(n-1)),Quat::sRotation(Vec3::sAxisY(),.5f*JPH_PI),
                              EMotionType::Static,0);
}
}  // namespace

struct Dynamics {
  Layers layers;
  ObjectVsBroadPhaseLayerFilterTable filter{layers.broad,2,layers.pairs,2};
  JobSystemSingleThreaded jobs{cMaxPhysicsJobs};
  TempAllocatorMalloc temp;
  PhysicsSystem system;
  std::map<int,BodyID> ids;
  std::vector<float> terrain;
  std::string sites;
#ifdef TESSERA_MESH_COLLISION
  bool meshesReady = false;
#endif

  void attach(const Json& j) {
    int a = j.integer("a",0), b = j.integer("b",0);
    if (!a || a == b || !ids.count(a) || (b && !ids.count(b))) throw Error("invalid constraint bodies");
    auto v = [&](const char* key) { return vec(vectorArg(j.get(key))); };
    auto add = [&](auto& s) {
      s.mSpace  = EConstraintSpace::LocalToBodyCOM;
      s.mPoint1 = v("pa");
      s.mPoint2 = v("pb");
      auto* joint = system.GetBodyInterface().CreateConstraint(&s,ids.at(a),b ? ids.at(b) : BodyID());
      system.AddConstraint(joint);
    };
    auto type = j.text("type","");
    if (type == "point") {
      PointConstraintSettings s;
      add(s);
    } else if (type == "distance") {
      DistanceConstraintSettings s;
      s.mMinDistance = s.mMaxDistance = float(j.num("length",0));
      if (!(s.mMinDistance > 0)) throw Error("invalid distance");
      add(s);
    } else if (type == "fixed") {
      FixedConstraintSettings s;
      s.mAxisX1 = v("xa"), s.mAxisY1 = v("ya");
      s.mAxisX2 = v("xb"), s.mAxisY2 = v("yb");
      add(s);
    } else if (type == "hinge") {
      HingeConstraintSettings s;
      s.mHingeAxis1 = v("xa"), s.mNormalAxis1 = v("ya");
      s.mHingeAxis2 = v("xb"), s.mNormalAxis2 = v("yb");
      add(s);
    } else throw Error("unknown saved constraint");
  }

  Dynamics(const Context& ctx, const Bodies& bodies, bool wake) {
#ifdef TESSERA_MESH_COLLISION
    auto walls  = structures(ctx);
    meshesReady = !walls.empty();
#else
    auto walls = buildings(ctx);
#endif
    sites      = record(ctx,"settlement.sites").dump();
    if (auto h = ctx.find("terrain.height")) terrain = h->data;
    uint32_t capacity = uint32_t(bodies.size()+walls.size()+1);
    system.Init(std::max(128u,capacity),0,std::max(4096u,capacity*8),std::max(1024u,capacity*4),
                layers.broad,filter,layers.pairs);
    auto config = system.GetPhysicsSettings();
    config.mPenetrationSlop = 0;
    config.mBaumgarte       = .5f;
    system.SetPhysicsSettings(config);
    auto create = [&](const BodyCreationSettings& s, bool active) {
      auto id = system.GetBodyInterface().CreateAndAddBody(s,active ? EActivation::Activate : EActivation::DontActivate);
      if (id.IsInvalid()) throw Error("could not allocate rigid body");
      return id;
    };
    create(ground(ctx),false);
#ifdef TESSERA_MESH_COLLISION
    for (auto& wall : walls) create(wall,false);
#else
    for (auto& b : walls) create(settings(b),false);
#endif
    for (auto& b : bodies) {
      if (b.id <= 0 || ids.count(b.id)) throw Error("invalid rigid body id");
      ids[b.id] = create(settings(b),wake || !b.sleeping());
    }
    for (auto& j : record(ctx,joints).items()) attach(j);
    system.OptimizeBroadPhase();
  }

  bool changed(const Context& ctx) const {
#ifdef TESSERA_MESH_COLLISION
    if (meshesReady != record(ctx,"settlement.colliders").has("meshes")) return true;
#endif
    auto h = ctx.find("terrain.height");
    return (h ? h->data != terrain : !terrain.empty()) || sites != record(ctx,"settlement.sites").dump();
  }

  void sync(Body& b) {
    auto& api = system.GetBodyInterface();
    BodyID id = ids.at(b.id);
    Vec3 p, v, w;
    Quat q;
    api.GetPositionAndRotation(id,p,q);
    api.GetLinearAndAngularVelocity(id,v,w);
    b.p        = vec(p);
    b.velocity = vec(v);
    b.spin     = vec(w);
    b.q        = {vec(q.GetXYZ()),q.GetW()};
    b.quiet    = api.IsActive(id) ? 0 : .5;
  }

  bool step(const Context& ctx, Bodies& bodies, double dt) {
#ifdef TESSERA_MESH_COLLISION
    if (!meshesReady && record(ctx,"settlement.sites").size()) throw Error("missing settlement.colliders");
#endif
    auto& api = system.GetBodyInterface();
    double g  = record(ctx,"planet.state").num("gravity",9.81);
    system.SetGravity(Vec3(0,float(-g),0));
    double remaining = dt, base = dt/std::ceil(dt*120);
    for (int i = 0; remaining > 1e-12; ++i) {
      if (i >= 16384) throw Error("rotational CCD step budget exceeded; reduce tick duration");
      // Re-evaluate after every solve: impacts and hinges can change angular speed.
      dt = angular_step(bodies,std::min(base,remaining));
      remaining -= dt;
      for (auto& b : bodies) {
        BodyID id = ids.at(b.id);
        Body wet  = b;
        if (water(ctx,wet,g,dt) == 0) continue;
        if (!api.IsActive(id) && !stirs(wet.velocity,dt) && length(wet.velocity-V{0,g*dt,0}) < .01) continue;
        api.SetLinearAndAngularVelocity(id,vec(wet.velocity),vec(wet.spin));
      }
      if (system.Update(float(dt),1,&temp,&jobs) != EPhysicsUpdateError::None)
        throw Error("rigid body contact capacity exceeded");
      for (auto& b : bodies) sync(b);
      if (!system.GetNumActiveBodies(EBodyType::RigidBody)) return false;
    }
    return true;
  }
};

static void prepare(std::shared_ptr<Dynamics>& world, const Context& ctx, const Bodies& bodies) {
  static Runtime runtime;
  if (!world || world->changed(ctx)) world = std::make_shared<Dynamics>(ctx,bodies,bool(world));
}

void impulse(std::shared_ptr<Dynamics>& world, const Context& ctx, const Bodies& bodies, Body& b, V force, V arm) {
  if (!world) prepare(world,ctx,bodies);
  auto& api = world->system.GetBodyInterface();
  api.AddImpulse(world->ids.at(b.id),vec(force),vec(b.p+arm));
  world->sync(b);
}

bool advance(std::shared_ptr<Dynamics>& world, Context& ctx, Bodies& bodies, double dt) {
  if (!std::isfinite(dt) || dt <= 0 || dt > 60) throw Error("physics tick must be in (0,60] seconds");
  try {
    prepare(world,ctx,bodies);
    return world->step(ctx,bodies,dt);
  } catch (...) {
    world.reset();
    throw;
  }
}
}  // namespace tessera::physics
#endif
