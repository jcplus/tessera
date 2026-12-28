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
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/EstimateCollisionResponse.h>
#include <Jolt/Physics/Collision/ObjectLayerPairFilterTable.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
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

// Who a body of the solver is: its id, or what stands there and its place.
uint64_t card(const Body& b) { return uint64_t(b.kind)<<32 | uint32_t(b.id ? b.id : b.of); }

struct Listener final : ContactListener {
  Meetings* meetings = nullptr;

  void tell(const JPH::Body& one, const JPH::Body& two, const ContactManifold& m, const ContactSettings& s, bool fresh) {
    auto who = [](const JPH::Body& j) {
      Body b;
      b.kind = With(j.GetUserData()>>32), b.of = int(uint32_t(j.GetUserData()));
      if (b.kind == With::Body) b.id = b.of;
      return b;
    };
    const Vec3 n = m.mWorldSpaceNormal, at = m.GetWorldSpaceContactPointOn1(0);
    Meetings::Blow blow{vec(at),vec(-n)};
    if (fresh) {
      CollisionEstimationResult r;
      EstimateCollisionResponse(one,two,m,r,s.mCombinedFriction,s.mCombinedRestitution);
      for (const auto& i : r.mImpulses) blow.impulse += i.mContactImpulse;
      blow.speed = std::max(0.f,(one.GetPointVelocity(at)-two.GetPointVelocity(at)).Dot(n));
    }
    meetings->meet(who(one),who(two),blow);
  }
  void OnContactAdded(const JPH::Body& a, const JPH::Body& b, const ContactManifold& m, ContactSettings& s) override { tell(a,b,m,s,true); }
  void OnContactPersisted(const JPH::Body& a, const JPH::Body& b, const ContactManifold& m, ContactSettings& s) override { tell(a,b,m,s,false); }
};

BodyCreationSettings settings(const Body& b) {
  bool moving = b.id != 0 && !b.pinned;
  RefConst<JPH::Shape> shape;
  if (b.shape == tessera::physics::Shape::Sphere) shape = new SphereShape(float(b.half.x));
  else if (b.shape == tessera::physics::Shape::Capsule) shape = new CapsuleShape(float(b.half.y), float(b.half.x));
  else if (b.shape == tessera::physics::Shape::Convex) {
    Array<Vec3> pts;
    pts.reserve(b.hull.size());
    for (const V& v : b.hull) pts.push_back(vec(v));
    ConvexHullShapeSettings ch(pts);
    auto res = ch.Create();
    if (res.HasError()) throw Error(res.GetError().c_str());
    shape = res.Get();
  } else shape = new BoxShape(vec(b.half),0);
  auto v = b.q.v;
  Quat q(float(v.x),float(v.y),float(v.z),float(b.q.w));
  BodyCreationSettings s(shape,vec(b.p),q.Normalized(),moving ? EMotionType::Dynamic : EMotionType::Static,moving ? 1 : 0);
  s.mUserData    = card(b);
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
RefConst<JPH::Shape> mesh_shape(const Json& mesh) {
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
  std::vector<RefConst<JPH::Shape>> shapes;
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
    result.back().mUserData = uint64_t(With::Building)<<32 | uint32_t(i);
  }
  return result;
}
#endif

// LinearCast sweeps the centre alone. Limit each rotating corner's arc
// to half the smallest half-extent, even for a stationary centre.
double angular_step(const Bodies& bodies, double limit) {
  for (const auto& b : bodies) {
    if (b.pinned || !b.ccd || b.shape == tessera::physics::Shape::Sphere || b.sleeping()) continue;
    double speed = length(b.spin)*length(b.half);
    double width = std::min({b.half.x,b.half.y,b.half.z});
    if (speed*limit > .5*width) limit = .5*width/speed;
  }
  return limit;
}

BodyCreationSettings ground(const Context& ctx) {
  auto* h = land_of(ctx);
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

constexpr size_t kNear = 1024;  // people and animals at a time

struct Dynamics {
  Layers layers;
  ObjectVsBroadPhaseLayerFilterTable filter{layers.broad,2,layers.pairs,2};
  JobSystemSingleThreaded jobs{cMaxPhysicsJobs};
  TempAllocatorMalloc temp;
  PhysicsSystem system;
  std::map<int,BodyID> ids;
  std::map<uint64_t,BodyID> living;  // people, animals and aircraft near a body
  Listener listener;
  std::vector<float> terrain, face;
  std::string sites, stones;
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
    } else if (type == "rope") {
      DistanceConstraintSettings s;
      s.mMinDistance = 0, s.mMaxDistance = float(j.num("length",0));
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
    auto walls = standing(buildings(ctx));
#endif
    sites      = record(ctx,"settlement.sites").dump();
    stones     = record(ctx,"stone.instances").dump();
    if (auto h = land_of(ctx)) terrain = h->data;
    if (auto fc = ctx.find("stone.face")) face = fc->data;
    const Bodies rocks = standing(boulders(ctx));
    uint32_t capacity = uint32_t(bodies.size()+walls.size()+rocks.size()+1+kNear);
    system.Init(std::max(128u,capacity),0,std::max(4096u,capacity*8),std::max(1024u,capacity*4),
                layers.broad,filter,layers.pairs);
    auto config = system.GetPhysicsSettings();
    config.mPenetrationSlop = 0;
    config.mBaumgarte       = .5f;
    system.SetPhysicsSettings(config);
    system.SetContactListener(&listener);
    auto create = [&](const BodyCreationSettings& s, bool active) {
      auto id = system.GetBodyInterface().CreateAndAddBody(s,active ? EActivation::Activate : EActivation::DontActivate);
      if (id.IsInvalid()) throw Error("could not allocate rigid body");
      return id;
    };
    auto floor = ground(ctx);
    floor.mUserData = uint64_t(With::Ground)<<32 | uint32_t(-1);
    create(floor,false);
#ifdef TESSERA_MESH_COLLISION
    for (auto& wall : walls) create(wall,false);
#else
    for (auto& b : walls) create(settings(b),false);
#endif
    for (auto& b : rocks) create(settings(b),false);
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
    auto h = land_of(ctx), fc = ctx.find("stone.face");
    return (h ? h->data != terrain : !terrain.empty()) || (fc ? fc->data != face : !face.empty()) || sites != record(ctx,"settlement.sites").dump() || stones != record(ctx,"stone.instances").dump();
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

  // Brings the people, animals and aircraft near the bodies to where they are now.
  void gather(const Context& ctx, const Bodies& bodies, double dt) {
    auto& api = system.GetBodyInterface();
    std::map<uint64_t,BodyID> next;
    for (const Body& b : bystanders(ctx,bodies,dt)) {
      if (next.size() == kNear) break;
      auto it = living.find(card(b));
      if (it == living.end()) {
        const auto id = api.CreateAndAddBody(settings(b),EActivation::DontActivate);
        if (id.IsInvalid()) throw Error("could not allocate rigid body");
        next[card(b)] = id;
        continue;
      }
      const BodyCreationSettings s = settings(b);
      api.SetPositionAndRotationWhenChanged(it->second,s.mPosition,s.mRotation,EActivation::DontActivate);
      next[card(b)] = it->second;
      living.erase(it);
    }
    for (const auto& [who,id] : living) api.RemoveBody(id), api.DestroyBody(id);
    living = std::move(next);
  }

  bool step(const Context& ctx, const WaterSurface& top, Bodies& bodies, double dt, Meetings& meetings, Splashes& splashes) {
    listener.meetings = &meetings;
    gather(ctx,bodies,dt);
#ifdef TESSERA_MESH_COLLISION
    if (!meshesReady && record(ctx,"settlement.sites").size()) throw Error("missing settlement.colliders");
#endif
    auto& api = system.GetBodyInterface();
    double g  = record(ctx,"planet.state").num("gravity",9.81);
    system.SetGravity(Vec3(0,float(-g),0));
    // What gets along by itself holds the ground by its own steps.
    for (const Body& b : bodies)
      if (!b.pinned) api.SetFriction(ids.at(b.id),b.going ? 0.f : float(b.mat.friction));
    const Air air    = air_of(ctx);
    double remaining = dt, base = dt/std::ceil(dt*120);
    for (int i = 0; remaining > 1e-12; ++i) {
      if (i >= 16384) throw Error("rotational CCD step budget exceeded; reduce tick duration");
      // Re-evaluate after every solve: impacts and hinges can change angular speed.
      dt = angular_step(bodies,std::min(base,remaining));
      remaining -= dt;
      for (auto& b : bodies) {
        if (b.pinned) continue;
        BodyID id = ids.at(b.id);
        Body wet  = b;
        const bool pushed = push(ctx,top,air,wet,g,dt);
        b.sail.boom = wet.sail.boom;
        if (b.going) strive(wet,dt);
        else if (!pushed) continue;
        if (!b.going && !api.IsActive(id) && !stirs(wet,wet.velocity,dt) && length(wet.velocity-V{0,g*dt,0}) < .01) continue;
        api.SetLinearAndAngularVelocity(id,vec(wet.velocity),vec(wet.spin));
        if (b.afloat > 0 && stirs(wet,wet.velocity-b.velocity,dt)) api.ResetSleepTimer(id);
      }
      if (system.Update(float(dt),1,&temp,&jobs) != EPhysicsUpdateError::None)
        throw Error("rigid body contact capacity exceeded");
      for (auto& b : bodies) {
        if (b.pinned) continue;
        const Body was = b;
        sync(b);
        wade(ctx,top,b,was,dt,meetings,splashes);
      }
      meetings.step(bodies,dt);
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
  if (b.pinned) return;
  if (!world) prepare(world,ctx,bodies);
  auto& api = world->system.GetBodyInterface();
  api.AddImpulse(world->ids.at(b.id),vec(force),vec(b.p+arm));
  world->sync(b);
}

bool advance(std::shared_ptr<Dynamics>& world, Context& ctx, const WaterSurface& top, Bodies& bodies, double dt, Meetings& meetings, Splashes& splashes) {
  if (!std::isfinite(dt) || dt <= 0 || dt > 60) throw Error("physics tick must be in (0,60] seconds");
  try {
    prepare(world,ctx,bodies);
    return world->step(ctx,top,bodies,dt,meetings,splashes);
  } catch (...) {
    world.reset();
    throw;
  }
}
}  // namespace tessera::physics
#endif
