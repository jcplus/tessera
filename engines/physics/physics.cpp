#include "physics.hpp"

namespace tessera::physics {

static constexpr char key[] = "physics.bodies";

static Json xyz(V v) { return Json::list<double>({v.x,v.y,v.z}); }

V vectorArg(const Json& j) {
  if (!j.is_array() || j.size() != 3) throw Error("expected [x,y,z]");
  for (const Json& x : j.items())
    if (!x.is_number()) throw Error("expected numeric components");
  V v{j[0].number(),j[1].number(),j[2].number()};
  if (!(length(v) <= 1e12)) throw Error("vector out of range");
  return v;
}

static Body makeBody(const Json& a, int id) {
  Body b;
  b.id = id;
  auto material = a.text("material","wood");
  auto shape    = a.text("shape","box");
  auto found    = std::find_if(std::begin(materials),std::end(materials),
                               [&](Material m) { return m.name == material; });
  if (found == std::end(materials)) throw Error("unknown physics material");
  if (shape != "sphere" && shape != "box") throw Error("expected box or sphere");
  b.mat    = *found;
  b.sphere = shape == "sphere";
  b.ccd    = a.flag("ccd",true);
  b.p      = vectorArg(a.get("position"));
  if (a.has("velocity")) b.velocity = vectorArg(a.get("velocity"));
  if (a.has("spin")) b.spin = vectorArg(a.get("spin"));
  if (a.has("rotation")) {
    const Json& q = a.get("rotation");
    if (!q.is_array() || q.size() != 4) throw Error("expected quaternion [x,y,z,w]");
    for (const Json& x : q.items())
      if (!x.is_number()) throw Error("expected numeric quaternion");
    b.q = {{q[0].number(),q[1].number(),q[2].number()},q[3].number()};
    if (!(std::abs(dot(b.q.v,b.q.v)+b.q.w*b.q.w-1) < 1e-5)) throw Error("expected unit quaternion");
  }
  double r = a.num("radius",.5);
  b.half   = b.sphere ? V{r,r,r} : (a.has("size") ? vectorArg(a.get("size"))*.5 : V{.5,.5,.5});
  auto [x,y,z] = b.half;
  if (!(std::min({x,y,z}) >= .025 && std::max({x,y,z}) <= 500)) throw Error("invalid body dimensions");
  double volume = b.sphere ? 4*std::numbers::pi*r*r*r/3 : 8*x*y*z;
  b.inverseMass = 1/(volume*b.mat.density);
  if (b.sphere)
    b.inverseInertia = V{1,1,1}*(2.5*b.inverseMass/(r*r));
  else
    b.inverseInertia = V{3/(y*y+z*z),3/(x*x+z*z),3/(x*x+y*y)}*b.inverseMass;
  return b;
}

static Json encode(const Body& b) {
  Json j        = Json::object();
  j["id"]       = b.id;
  j["shape"]    = b.sphere ? "sphere" : "box";
  j["material"] = b.mat.name;
  j["ccd"]      = b.ccd;
  j["mass"]     = 1/b.inverseMass;
  if (b.sphere) j["radius"] = b.half.x;
  else j["size"] = xyz(b.half*2);
  j["position"] = xyz(b.p);
  j["velocity"] = xyz(b.velocity);
  j["spin"]     = xyz(b.spin);
  j["rotation"] = xyz(b.q.v);
  j["rotation"].push(b.q.w);
  j["quiet"]    = b.quiet;
  j["sleeping"] = b.sleeping();
  return j;
}

Bodies read(const Context& ctx) {
  Bodies bodies;
  auto it = ctx.records.find(key);
  if (it == ctx.records.end()) return bodies;
  for (const Json& j : it->second.items()) {
    Body b  = makeBody(j,j.integer("id",0));
    b.quiet = j.num("quiet",0);
    bodies.push_back(b);
  }
  return bodies;
}

static void write(Context& ctx, const Bodies& bodies) {
  Json data = Json::array();
  for (const Body& b : bodies) {
    if (!(length(b.p) <= 1e12 && length(b.velocity) <= 1e12 && length(b.spin) <= 1e12))
      throw Error("physics state out of range");
    data.push(encode(b));
  }
  ctx.records[key] = std::move(data);
  ctx.touch(key);
}

class Physics : public Engine {
#ifdef TESSERA_WITH_JOLT
  std::shared_ptr<Dynamics> world;
  void load(Context&, const Json&) override { world.reset(); }
#endif
 public:
  std::string name() const override { return "physics"; }
  Json describe() const override {
    Json d        = Json::object();
    d["name"]     = name();
    d["version"]  = kVersion;
    d["summary"]  = "Rigid bodies with friction, terrain and building contacts, buoyancy and currents.";
    d["reads"]    = Json::list<std::string>({"planet.state","terrain.height","hydro.depth","hydro.current","settlement.sites",key,joints});
    d["writes"]   = Json::list<std::string>({key,joints});
#ifdef TESSERA_MESH_COLLISION
    d["reads"].push("settlement.colliders");
    d["building_collision"] = "mesh";
#else
    d["building_collision"] = "box";
#endif
    d["presents"] = true;
#ifdef TESSERA_WITH_JOLT
    d["contacts"] = "jolt";
    d["dynamics"] = "jolt";
#else
    d["contacts"] = "builtin";
    d["dynamics"] = "builtin";
#endif
    Json& o       = d["ops"];
    o["add"]      = op_spec("Create a body and return its state.",Json::parse(R"({
      "position":"centre [x,y,z] in metres","shape":"box (default) or sphere","size":"full box [x,y,z], each 0.05..1000, default [1,1,1]",
      "radius":"sphere 0.025..500, default 0.5","material":"wood (default), stone, metal, rubber or ice",
      "ccd":"Jolt linear cast + adaptive rotational substeps for boxes, default true; builtin uses discrete contacts","velocity":"[x,y,z] m/s","spin":"[x,y,z] rad/s","rotation":"unit quaternion [x,y,z,w]"})"));
    o["remove"]   = op_spec("Remove one body.",Json::parse(R"({"id":"body id"})"));
    o["impulse"]  = op_spec("Apply an impulse and wake a body.",Json::parse(R"({"id":"body id","impulse":"[x,y,z] N s","point":"world [x,y,z], default centre"})"));
    o["blast"]    = op_spec("Radial impulse with linear falloff.",Json::parse(R"({"center":"[x,y,z]","radius":"positive metres","strength":"peak impulse in N s"})"));
    o["raycast"]  = op_spec("Nearest rigid body on a ray.",Json::parse(R"({"origin":"[x,y,z]","direction":"nonzero [x,y,z]","max_distance":"positive metres, default 10000"})"));
    o["stats"]    = op_spec("Count total, active and sleeping bodies.",Json::object());
    o["constrain"] = op_spec("Jolt: attach two bodies or pin one to the world.",Json::parse(R"({
      "type":"fixed | point | hinge | distance","a":"body id","b":"second body id; 0 or omitted = world",
      "anchor":"world [x,y,z], defaults to centre of a","axis":"hinge world direction",
      "anchor_b":"distance only: world [x,y,z], defaults to centre of b; required for world",
      "length":"distance only: positive metres, default initial distance"})"));
    o["unconstrain"] = op_spec("Remove a constraint and wake its bodies.",Json::parse(R"({"id":"constraint id"})"));
    o["reset"]       = op_spec("Clear bodies and constraints.",Json::object());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    Json out = Json::object();
    if (op == "reset") {
#ifdef TESSERA_WITH_JOLT
      world.reset();
#endif
      ctx.records.erase(joints);
      ctx.touch(joints);
      write(ctx,{});
      return out;
    }
    Bodies bodies = read(ctx);
    if (op == "constrain" || op == "unconstrain") {
#ifdef TESSERA_WITH_JOLT
      if (op == "constrain") out = constrain(ctx,bodies,a);
      else {
        int id = a.integer("id",0);
        detach(ctx,id,false);
        out["removed"] = id;
      }
      world.reset();
      for (auto& b : bodies) b.quiet = 0;
      write(ctx,bodies);
      return out;
#else
      throw Error("constraints require a Jolt build");
#endif
    }
    if (op == "stats") {
      size_t asleep   = std::count_if(bodies.begin(),bodies.end(),[](const Body& b) { return b.sleeping(); });
      out["total"]    = bodies.size();
      out["sleeping"] = asleep;
      out["active"]   = bodies.size()-asleep;
      return out;
    }
    if (op == "raycast") {
      V p         = vectorArg(a.get("origin")), d = vectorArg(a.get("direction"));
      double best = a.num("max_distance",10000);
      if (!(best > 0 && length(d) > 1e-12)) throw Error("invalid ray");
      d          = d*(1/length(d));
      out["hit"] = false;
      for (const Body& b : bodies) {
        double t = ray(b,p,d);
        if (t > best) continue;
        best            = t;
        out["hit"]      = true;
        out["id"]       = b.id;
        out["distance"] = t;
        out["point"]    = xyz(p+d*t);
      }
      return out;
    }
    auto kick = [&](Body& b, V force, V arm) {
#ifdef TESSERA_WITH_JOLT
      impulse(world,ctx,bodies,b,force,arm);
#else
      b.kick(force,arm);
#endif
      b.quiet = 0;
    };
    if (op == "add") {
      int id = bodies.empty() ? 1 : bodies.back().id+1;
      bodies.push_back(makeBody(a,id));
      out = encode(bodies.back());
    } else if (op == "remove" || op == "impulse") {
      double id = a.num("id",-1);
      auto it   = std::find_if(bodies.begin(),bodies.end(),[&](const Body& b) { return b.id == id; });
      if (it == bodies.end()) throw Error("unknown body id");
      if (op == "remove") {
#ifdef TESSERA_WITH_JOLT
        detach(ctx,it->id,true);
#endif
        bodies.erase(it);
        for (auto& b : bodies) b.quiet = 0;
        out["removed"] = id;
      } else {
        V arm = a.has("point") ? vectorArg(a.get("point"))-it->p : V{};
        kick(*it,vectorArg(a.get("impulse")),arm);
        out       = encode(*it);
      }
    } else if (op == "blast") {
      V p      = vectorArg(a.get("center"));
      double r = a.num("radius",0), strength = a.num("strength",0);
      if (!(r > 0 && strength > 0 && strength <= 1e12)) throw Error("invalid blast");
      int count = 0;
      for (Body& b : bodies) {
        double d = length(b.p-p);
        if (d >= r) continue;
        V dir = d > 0 ? (b.p-p)*(1/d) : V{0,1,0};
        kick(b,dir*(strength*(1-d/r)),{});
        ++count;
      }
      out["affected"] = count;
    } else throw Error("unknown physics op: "+op);
    write(ctx,bodies);
#ifdef TESSERA_WITH_JOLT
    if (op == "add" || op == "remove") world.reset();
#endif
    return out;
  }

  bool tick(Context& ctx, double dt) override {
    Bodies bodies = read(ctx);
    if (bodies.empty()) return false;
    bool resting = std::all_of(bodies.begin(),bodies.end(),[](const Body& b) { return b.sleeping(); });
#ifdef TESSERA_WITH_JOLT
    bool active  = advance(world,ctx,bodies,dt);
#else
    if (ctx.records.count(joints) && ctx.records.at(joints).size()) throw Error("constraints require a Jolt build");
    bool active  = simulate(ctx,bodies,dt);
#endif
    if (active || !resting) write(ctx,bodies);
    return active;
  }
  void present(Context& ctx, Scene& scene) override { presentBodies(read(ctx),scene); }
};

TESSERA_ENGINE(Physics, "physics")
}  // namespace tessera::physics
