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

// The share of a body that a blast at `from` sees: land, buildings, boulders and
// bodies at least twice as heavy are in the way.
static double open_to(const Context& ctx, const Bodies& walls, const Bodies& bodies, V from, const Body& b) {
  from.y = std::max(from.y,ctx.height(from.x,from.z)+.2);
  const V flat{b.p.z-from.z,0,from.x-b.p.x};
  const V side = length(flat) > 1e-9 ? flat*(1/length(flat)) : V{1,0,0};
  const double wide = .8*b.extent(side), tall = .8*b.extent({0,1,0});
  int seen = 0;
  for (const V at : {b.p, b.p+side*wide, b.p-side*wide, b.p+V{0,tall,0}, b.p-V{0,.5*tall,0}}) {
    const double far = length(at-from);
    if (far < 1e-6) { ++seen; continue; }
    const V way = (at-from)*(1/far);
    bool open = true;
    for (double s = .5; open && s < far-.5; s += .5) {
      const V q = from+way*s;
      open = q.y >= ctx.height(q.x,q.z);
    }
    const auto stops = [&](const Body& o) {
      V n;
      const double t = ray(o,from,way,&n);
      return t > 1e-6 && t < far-1e-6;
    };
    for (size_t i = 0; open && i < walls.size(); ++i) open = !stops(walls[i]);
    for (size_t i = 0; open && i < bodies.size(); ++i)
      if (const Body& o = bodies[i]; o.id != b.id && o.inverseMass <= .5*b.inverseMass) open = !stops(o);
    seen += open;
  }
  return seen/5.;
}

static const char* shapeName(Shape s) {
  switch (s) {
    case Shape::Sphere: return "sphere";
    case Shape::Capsule: return "capsule";
    case Shape::Convex: return "convex";
    default: return "box";
  }
}

static double within(const Json& a, const char* what, double fallback, double least, double most) {
  const double v = a.num(what,fallback);
  if (!(v >= least && v <= most)) throw Error(std::string(what)+" out of range");
  return v;
}

// What is not given stays as it is.
static void rig(Body& b, const Json& a) {
  Sail s = b.sail;
  s.area = within(a,"area",s.area,0,1e5);
  if (a.has("at")) s.at = vectorArg(a.get("at"));
  else if (b.sail.area == 0) s.at = {0,b.half.y+.5*std::sqrt(s.area),0};
  if (a.has("trim")) s.trim = a.get("trim").is_string() && a.get("trim").string() == "auto" ? -1 : within(a,"trim",0,0,std::numbers::pi/2);
  b.sail = s;
}
static void steer(Body& b, const Json& a) {
  Rudder r = b.rudder;
  r.area  = within(a,"area",r.area,0,1e4);
  r.angle = within(a,"angle",r.angle,-std::numbers::pi/2,std::numbers::pi/2);
  if (a.has("at")) r.at = vectorArg(a.get("at"));
  else if (b.rudder.area == 0) r.at = b.half.x > b.half.z ? V{-b.half.x,-.5*b.half.y,0} : V{0,-.5*b.half.y,-b.half.z};
  b.rudder = r;
}
static void drive(Body& b, const Json& a) {
  Force f{a.text("name",""),vectorArg(a.get("force")),{},a.flag("turns",false)};
  if (a.has("at")) f.at = vectorArg(a.get("at"));
  auto it = std::find_if(b.forces.begin(),b.forces.end(),[&](const Force& o) { return o.name == f.name; });
  if (length(f.newton) == 0) {
    if (it != b.forces.end()) b.forces.erase(it);
  } else if (it != b.forces.end()) *it = f;
  else if (b.forces.size() >= 16) throw Error("a body takes 16 forces at most");
  else b.forces.push_back(f);
}

// Text for when a lamp burns, in the order of Lantern::When.
static constexpr const char* whens[] = {"always","dusk","never"};
static void hang(Body& b, const Json& a) {
  const std::string name = a.text("name","");
  auto it = std::find_if(b.lamps.begin(),b.lamps.end(),[&](const Lantern& o) { return o.name == name; });
  if (a.flag("remove",false)) {
    if (it != b.lamps.end()) b.lamps.erase(it);
    return;
  }
  if (it == b.lamps.end() && b.lamps.size() >= 16) throw Error("a body takes 16 lamps at most");
  Lantern l;
  if (it != b.lamps.end()) l = *it;
  else {
    double top = b.half.y+(b.shape == Shape::Capsule ? b.half.x : 0);
    if (b.shape == Shape::Convex) {
      top = b.hull[0].y;
      for (const V& v : b.hull) top = std::max(top,v.y);
    }
    l.name = name, l.at = {0,top+.5,0};
  }
  if (a.has("at")) l.at = vectorArg(a.get("at"));
  const auto numbers = [&](const char* what, double* to, size_t count, double most) {
    if (!a.has(what)) return;
    const Json& v = a.get(what);
    if (!v.is_array() || v.size() != count) throw Error(std::string(what)+" takes "+std::to_string(count)+" numbers");
    for (size_t i = 0; i < count; ++i) {
      if (!v[i].is_number() || !(v[i].number() >= 0 && v[i].number() <= most)) throw Error(std::string(what)+" out of range");
      to[i] = v[i].number();
    }
  };
  numbers("color",l.color,3,1), numbers("size",l.size,2,20);
  l.bright = within(a,"bright",l.bright,0,1000);
  l.cast   = within(a,"cast",l.cast,0,1000);
  l.reach  = within(a,"reach",l.reach,0,200);
  l.fault  = within(a,"fault",l.fault,0,1);
  numbers("beam",l.beam,2,89);
  if (a.has("way")) {
    l.way = vectorArg(a.get("way"));
    if (!(length(l.way) > 1e-6)) throw Error("way must have a length");
    l.way = l.way*(1/length(l.way));
  }
  if (l.beam[1] > 0 && !(l.beam[0] > 0 && l.beam[0] <= l.beam[1])) throw Error("beam is [middle, whole], the middle not the wider");
  if (l.beam[1] > 0 && !(length(l.way) > 0)) l.way = {0,0,1};
  if (a.has("lit")) {
    const std::string lit = a.text("lit","");
    auto when = std::find(std::begin(whens),std::end(whens),lit);
    if (when == std::end(whens)) throw Error("lit must be always, dusk or never");
    l.when = Lantern::When(when-std::begin(whens));
  }
  if (it != b.lamps.end()) *it = l;
  else b.lamps.push_back(l);
}

static Body makeBody(const Json& a, int id) {
  Body b;
  b.id = id;
  auto material = a.text("material","wood");
  auto shape    = a.text("shape","box");
  auto found    = std::find_if(std::begin(materials),std::end(materials),
                               [&](Material m) { return m.name == material; });
  if (found == std::end(materials)) throw Error("unknown physics material");
  if (shape == "box") b.shape = Shape::Box;
  else if (shape == "sphere") b.shape = Shape::Sphere;
  else if (shape == "capsule") b.shape = Shape::Capsule;
  else if (shape == "convex") b.shape = Shape::Convex;
  else throw Error("expected box, sphere, capsule or convex");
  b.mat = *found;
  b.ccd = a.flag("ccd",true);
  b.p   = vectorArg(a.get("position"));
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
  if (b.shape == Shape::Sphere) {
    double r = a.num("radius",.5);
    b.half   = {r,r,r};
    if (!(r >= .025 && r <= 500)) throw Error("invalid body dimensions");
    b.volume         = 4*std::numbers::pi*r*r*r/3;
    b.inverseMass    = 1/(b.volume*b.mat.density);
    b.inverseInertia = V{1,1,1}*(2.5*b.inverseMass/(r*r));
  } else if (b.shape == Shape::Capsule) {
    double r = a.num("radius",.35), h = a.num("height",1.0);
    if (!(r >= .025 && r <= 500 && h >= .01 && h <= 1000)) throw Error("invalid capsule dimensions");
    double hh = h*.5;
    b.half    = {r,hh,r};
    double vc = std::numbers::pi*r*r*h, vs = 4*std::numbers::pi*r*r*r/3;
    b.volume  = vc + vs;
    double mc = vc*b.mat.density, ms = vs*b.mat.density;
    b.inverseMass = 1/(mc + ms);
    double iy  = mc*r*r*.5 + ms*r*r*.4;
    double ixz = mc*(r*r*.25 + h*h/12.0) + ms*(r*r*.4 + hh*hh + .75*hh*r);
    b.inverseInertia = {1/ixz, 1/iy, 1/ixz};
  } else if (b.shape == Shape::Convex) {
    const Json& pts_j = a.get("points");
    if (!pts_j.is_array() || pts_j.size() < 4 || pts_j.size() > 256) throw Error("convex needs 4..256 points");
    std::vector<V> pts;
    pts.reserve(pts_j.size());
    for (const Json& p : pts_j.items()) pts.push_back(vectorArg(p));
    V center;
    const Hull& k = hull_of(pts);
    b.volume = k.volume, b.hull = k.verts, b.faces = k.faces, b.half = k.half, center = k.center;
    if (!(b.volume > 1e-6) || std::max({b.half.x,b.half.y,b.half.z}) > 500) throw Error("degenerate or oversized convex hull");
    b.inverseMass = 1/(b.volume*b.mat.density);
    auto [x,y,z]  = b.half;
    b.inverseInertia = V{3/(y*y+z*z),3/(x*x+z*z),3/(x*x+y*y)}*b.inverseMass;
  } else {
    b.half       = a.has("size") ? vectorArg(a.get("size"))*.5 : V{.5,.5,.5};
    auto [x,y,z] = b.half;
    if (!(std::min({x,y,z}) >= .025 && std::max({x,y,z}) <= 500)) throw Error("invalid body dimensions");
    b.volume         = 8*x*y*z;
    b.inverseMass    = 1/(b.volume*b.mat.density);
    b.inverseInertia = V{3/(y*y+z*z),3/(x*x+z*z),3/(x*x+y*y)}*b.inverseMass;
  }
  if ((b.pinned = a.flag("pinned",false))) {
    if (a.flag("upright",false)) throw Error("a body that walks cannot be pinned");
    b.inverseMass = 0, b.inverseInertia = {}, b.velocity = b.spin = {}, b.quiet = .5;
  }
  if ((b.upright = a.flag("upright",false))) {
#ifdef TESSERA_WITH_JOLT
    throw Error("upright bodies require the built-in solver");
#endif
    b.inverseInertia = {}, b.spin = {};
    b.footing = a.flag("footing",false);
    if (const Json& w = a.get("walk"); w.is_array() && w.size() == 3) b.walk[0] = w[0].number(), b.walk[1] = w[1].number(), b.grip = w[2].number();
  }
  b.firm = a.num("firm",0);
  if (!(b.firm >= 0 && b.firm <= 1e9)) throw Error("firm must be 0..1e9 Pa");
  b.keel = a.num("keel",0), b.streamline = a.num("streamline",0);
  if (!(b.keel >= 0 && b.keel <= 1e5)) throw Error("keel must be 0..100000 square metres");
  b.ballast = a.num("ballast",0);
  if (!(b.ballast >= 0 && b.ballast <= 100)) throw Error("ballast must be 0..100 metres");
  if (!(b.streamline >= 0 && b.streamline <= 1)) throw Error("streamline must be 0..1");
  if (a.has("sail")) rig(b,a.get("sail"));
  if (a.has("rudder")) steer(b,a.get("rudder"));
  for (const Json& f : a.get("forces").items()) drive(b,f);
  for (const Json& l : a.get("lamps").items()) {
    const size_t before = b.lamps.size();
    hang(b,l);
    if (b.lamps.size() == before) throw Error("lamps of one body need names of their own");
  }
  return b;
}

static Json encode(const Body& b) {
  Json j        = Json::object();
  j["id"]       = b.id;
  j["shape"]    = shapeName(b.shape);
  j["material"] = b.mat.name;
  j["ccd"]      = b.ccd;
  if (b.upright) j["upright"] = true, j["footing"] = b.footing, j["walk"] = Json::list<double>({b.walk[0],b.walk[1],b.grip});
  if (b.pinned) j["pinned"] = true;
  j["mass"]     = b.volume*b.mat.density;
  if (b.shape == Shape::Sphere) j["radius"] = b.half.x;
  else if (b.shape == Shape::Capsule) j["radius"] = b.half.x, j["height"] = b.half.y*2;
  else if (b.shape == Shape::Convex) {
    Json pts = Json::array();
    for (const V& v : b.hull) pts.push(xyz(v));
    j["points"] = std::move(pts);
  } else j["size"] = xyz(b.half*2);
  if (b.afloat > 0) j["afloat"] = b.afloat;
  if (b.firm > 0) j["firm"] = b.firm;
  if (b.keel > 0) j["keel"] = b.keel;
  if (b.ballast > 0) j["ballast"] = b.ballast;
  if (b.shipped > 0) j["shipped"] = b.shipped, j["aboard"] = b.aboard, j["pool"] = xyz(b.pool);
  if (b.streamline > 0) j["streamline"] = b.streamline;
  if (b.sail.area > 0) {
    Json& s   = j["sail"] = Json::object();
    s["area"] = b.sail.area, s["at"] = xyz(b.sail.at);
    if (b.sail.trim >= 0) s["trim"] = b.sail.trim;
    s["boom"] = b.sail.boom;
  }
  if (b.rudder.area > 0) {
    Json& r   = j["rudder"] = Json::object();
    r["area"] = b.rudder.area, r["at"] = xyz(b.rudder.at), r["angle"] = b.rudder.angle;
  }
  if (!b.forces.empty()) {
    Json& all = j["forces"] = Json::array();
    for (const Force& f : b.forces) {
      Json o     = Json::object();
      o["name"]  = f.name, o["force"] = xyz(f.newton), o["at"] = xyz(f.at), o["turns"] = f.turns;
      all.push(std::move(o));
    }
  }
  if (!b.lamps.empty()) {
    Json& all = j["lamps"] = Json::array();
    for (const Lantern& l : b.lamps) {
      Json o     = Json::object();
      o["name"]  = l.name, o["at"] = xyz(l.at), o["color"] = Json::list<double>({l.color[0],l.color[1],l.color[2]}), o["bright"] = l.bright;
      o["size"]  = Json::list<double>({l.size[0],l.size[1]}), o["cast"] = l.cast, o["reach"] = l.reach, o["lit"] = whens[l.when];
      if (l.beam[1] > 0) o["way"] = xyz(l.way), o["beam"] = Json::list<double>({l.beam[0],l.beam[1]});
      if (l.fault > 0) o["fault"] = l.fault;
      all.push(std::move(o));
    }
  }
  j["position"] = xyz(b.p);
  j["velocity"] = xyz(b.velocity);
  j["spin"]     = xyz(b.spin);
  j["rotation"] = xyz(b.q.v);
  j["rotation"].push(b.q.w);
  j["quiet"]    = b.quiet;
  j["sleeping"] = b.sleeping();
  return j;
}

static Bodies selected(const Context& ctx, const std::set<int>* ids, std::vector<size_t>* rows) {
  Bodies bodies;
  auto it = ctx.records.find(key);
  if (it == ctx.records.end()) return bodies;
	for (size_t i = 0; i < it->second.size(); ++i) {
		const Json& j = it->second[i];
		const int id  = j.integer("id", 0);
		if (ids && !ids->contains(id))
			continue;
		if (rows)
			rows->push_back(i);
		Body b = makeBody(j, id);
    b.sail.boom = j.get("sail").num("boom",0);
    b.quiet = j.num("quiet",0), b.afloat = clamp(j.num("afloat",0),0,1);
    if (const Json& at = j.get("pool"); at.size() == 3) b.shipped = j.num("shipped",0), b.aboard = j.num("aboard",0), b.pool = {at[0].number(),at[1].number(),at[2].number()};
    bodies.push_back(b);
  }
  return bodies;
}

Bodies read(const Context& ctx) {
	return selected(ctx, nullptr, nullptr);
}

// Where bodies are, for a host that moves its own models with them.
static void lay_out(Context& ctx, const Bodies& bodies) {
  Table& t = ctx.tables["physics.poses"];
  t.comps = 15, t.data.clear();
  for (const Body& b : bodies)
    for (double v : {double(b.id),b.p.x,b.p.y,b.p.z,b.q.v.x,b.q.v.y,b.q.v.z,b.q.w,b.velocity.x,b.velocity.y,b.velocity.z,b.spin.x,b.spin.y,b.spin.z,b.afloat}) t.data.push_back(float(v));
}

static void write(Context& ctx, const Bodies& bodies) {
  Json data = Json::array();
  for (const Body& b : bodies) {
    if (!(length(b.p) <= 1e12 && length(b.velocity) <= 1e12 && length(b.spin) <= 1e12))
      throw Error("physics state out of range");
    data.push(encode(b));
  }
  ctx.records[key] = std::move(data);
  lay_out(ctx,bodies);
  ctx.touch(key);
}

class Physics : public Engine {
#ifdef TESSERA_WITH_JOLT
  std::shared_ptr<Dynamics> world;
#else
  std::vector<BoxAxes> box_axes;
#endif
  Meetings meetings;
  std::vector<Rope> ropes;
  std::map<int, DrawnRope> drawn;
  int next_rope = 1;
  // Their points for a host, and what they are for engines.
  void lay_ropes(Context& ctx) const {
    if (ropes.empty() && !ctx.records.count("physics.ropes")) return;
    Table& t = ctx.tables["physics.strands"];
    t.comps = 5, t.data.clear();
    for (const Rope& r : ropes)
      for (const V& p : r.p) t.data.insert(t.data.end(),{float(r.id),float(p.x),float(p.y),float(p.z),float(r.radius)});
  }
  // A frail one that the wind took is told of.
  void told(Context& ctx) const {
    const Json& all = std::as_const(ctx).record("physics.ropes");
    for (size_t i = 0; i < ropes.size() && i < all.size(); ++i)
      if (ropes[i].gale > 0 && ropes[i].told().integer("b", 0) != all[i].integer("b", 0)) return tell_ropes(ctx);
  }
  void tell_ropes(Context& ctx) const {
    Json list = Json::array();
    for (const Rope& r : ropes) list.push(r.told());
    lay_ropes(ctx);
    put(ctx,"physics.ropes",std::move(list));
  }
  int next = 1;  // number of the next body; none comes back until a reset

  static void put(Context& ctx, const char* name, Json list) {
    if (!list.size() && !ctx.records.count(name)) return;
    if (list.size()) ctx.records[name] = std::move(list);
    else ctx.records.erase(name);
    ctx.touch(name);
  }
  void tell(Context& ctx, const Splashes& splashes) {
    put(ctx,"physics.contacts",meetings.told());
    Json rows = Json::array();
    for (const auto& [id,s] : splashes) rows.push(Json::list<double>({double(id),s.x,s.z,s.radius,s.volume,s.momentum}));
    put(ctx,"physics.splash",std::move(rows));
  }

  // A body is going: whatever was tied to it is loose.
  void let_go(Context& ctx, int id) {
    detach(ctx,id,true), meetings.forget(id);
    bool any = false;
    for (Rope& r : ropes) {
      if (r.a.body != id && r.b.body != id) continue;
      for (Rope::End* e : {&r.a,&r.b}) if (e->body == id) *e = {};
      r.joint = 0, any = true;
    }
    if (any) tell_ropes(ctx);
  }

 public:
  Json save(const Context&) const override {
    Json s = Json::object();
    s["touching"] = meetings.save(), s["next"] = next;
    if (!ropes.empty()) s["ropes"] = save_ropes(ropes);
    s["next_rope"] = next_rope;
    return s;
  }
  void load(Context& ctx, const Json& s) override {
#ifdef TESSERA_WITH_JOLT
    world.reset();
#endif
    meetings.load(s.get("touching"));
    next = std::max(1,s.integer("next",1)), next_rope = std::max(1,s.integer("next_rope",1));
    ropes = load_ropes(s.get("ropes"));
    lay_ropes(ctx);
    lay_out(ctx,read(ctx));
  }
  std::string name() const override { return "physics"; }
  Json describe() const override {
    Json d        = Json::object();
    d["name"]     = name();
    d["version"]  = kVersion;
    d["summary"]  = "Rigid bodies with friction, terrain and building contacts, buoyancy, currents and wind. Sails and rudders drive and steer them, and forces may last. Hulls ride the waves and press the water aside, what falls in makes waves, and every contact is told when it begins. People and animals stop bodies and are not moved by them.";
    d["reads"]    = Json::list<std::string>({"planet.state","terrain.height","terrain.firm","hydro.depth","hydro.surface","hydro.current","weather.wind","weather.state","settlement.sites","settlement.rooms","stone.instances","stone.face","people.agents","fauna.animals","fauna.moves","grime.mire","flight.aircraft","hydro.washes",key,joints,hulls});
    declare(d, R"J({
      "physics.bodies":{"kind":"list","for":"engines","holds":{"id":"number","shape":"box | sphere | capsule | convex","material":"id","ccd":"true | false",
        "pinned?":"true for one that nothing moves","upright?":"true for one that keeps its feet down","footing?":"upright: whether it stands on something","walk?":"upright: how it is told to walk, [m/s along x, along z, m/s2]","mass":"kg","size?":"box: [x,y,z] m","radius?":"sphere and capsule, m","height?":"capsule: between the middles of its ends, m",
        "points?":"convex: [[x,y,z],...] about the centre of mass","afloat?":"0..1, how far it has settled on the water","firm?":"as given","keel?":"as given","ballast?":"as given",
        "shipped?":"m3 of water on its deck","aboard?":"m3 of it that the sea around has left behind: it weighs on the hull until it has run off over the sides","pool?":"middle of it, [x,y,z] m from the body",
        "streamline?":"as given","sail?":{"area":"m2","at":"[x,y,z] m","trim?":"as given","boom":"radians from fore and aft at which it now stands, its end out to port above 0"},"rudder?":{"area":"m2","at":"[x,y,z] m","angle":"radians"},
        "forces?":[{"name":"text","force":"[x,y,z] N","at":"[x,y,z] m","turns":"true | false"}],
        "lamps?":[{"name":"text","at":"[x,y,z] m in the axes of the body","color":"linear [r,g,b] 0..1","bright":"times that colour","size":"[wide,high] m","cast":"as given","reach":"m","lit":"always | dusk | never","way?":"unit vector, for a beam","beam?":"[middle, whole] half angles, degrees","fault?":"0..1"}],"position":"centre of mass, [x,y,z] m","velocity":"[x,y,z] m/s","spin":"[x,y,z] rad/s","rotation":"quaternion [x,y,z,w]",
        "quiet":"s it has hardly moved","sleeping":"true | false"},"when":"every operation, and each tick while one is awake"},
      "physics.poses":{"kind":"table","for":"engines","holds":["id in physics.bodies","x, m","y, m","z, m","turn x","turn y","turn z","turn w","velocity x, m/s","y","z","spin x, rad/s","y","z","0..1, how much of it floats"],
        "when":"each tick, add, remove and impulse"},
      "physics.hull":{"kind":"channel","for":"engines","holds":["how deep hulls press the surface down, m","height of the water they float on, m"],
        "when":"each tick; only while a body floats that covers more than 4 m2; presses with its whole weight from 8 m2"},
      "physics.contacts":{"kind":"list","for":"engines","holds":{"body":"id in physics.bodies","with":"body | ground | building | stone | water | person | animal | aircraft",
        "id":"of the other: in physics.bodies, or its place in settlement.sites, stone.instances, people.agents or fauna.animals; -1 for ground, water and bare rock",
        "point":"[x,y,z] m","normal":"[x,y,z], towards the body","impulse":"of the blow along the normal, N s","speed":"at which they closed, m/s","after":"seconds into the tick"},
        "when":"each tick, those that began in it, by number of the body; absent when there are none"},
      "physics.splash":{"kind":"rows","for":"engines","holds":["id in physics.bodies","x, m","z, m","radius, m","water it shoved aside, m3","momentum the water was given, N s"],
        "when":"each tick in which a body goes in or comes out at more than a heave"},
      "physics.constraints":{"kind":"list","for":"internal","holds":{"id":"number","type":"fixed | point | hinge | distance | rope","a":"body id",
        "b":"body id, 0 for the world","length?":"distance and rope: m","pa":"anchor in the axes of a","pb":"in those of b","xa?":"hinge and fixed: axis in a","xb?":"in b","ya?":"across it in a","yb?":"in b"},"when":"physics.constrain"},
      "physics.ropes":{"kind":"list","for":"host","holds":{"id":"number","a":"body it is tied to at one end, 0 for the world, -1 for none","b":"the same at the other end","length":"m","radius":"m","weight":"kg/m",
        "color":"sRGB number","points":"rows it has in physics.strands","laid":"strands it is twisted of, 0 for a plain cord","taper":"0..1","frill":"width of a ruffled band in radii, 0 for a cord","gale?":"m/s at which it lets go","joint?":"id in physics.constraints that keeps its ends within its length"},"when":"physics.rope, and when a body it is tied to is removed; absent when there are none"},
      "physics.strands":{"kind":"table","for":"host","holds":["id in physics.ropes","x, m","y, m","z, m","radius, m"],"when":"each tick, the points of each rope from end to end; empty when there are none"}})J");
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
    o["add"]      = op_spec("Create a body and return its state, or many at once.",Json::parse(R"J({
      "bodies":"list of what add takes, to make many in one go; returns {bodies:[...]}",
      "upright":"true for one that stands, never turns over, is no obstacle to navigation and goes where walk sends it, default false",
      "pinned":"true for one that nothing moves: it needs nothing to stand on, and others rest on it and are tied to it, default false",
      "position":"centre [x,y,z] in metres","shape":"box (default), sphere, capsule or convex","size":"full box [x,y,z], each 0.05..1000, default [1,1,1]",
      "radius":"sphere or capsule radius 0.025..500, default 0.5 (sphere) / 0.35 (capsule)","height":"capsule cylinder height 0.01..1000, default 1.0",
      "points":"convex local vertices [[x,y,z],...], 4..256 non-coplanar points","material":"wood (default), stone, metal, rubber or ice",
      "ccd":"Jolt linear cast + adaptive rotational substeps, default true; builtin always takes what is fast in small steps of its own","velocity":"[x,y,z] m/s","spin":"[x,y,z] rad/s","rotation":"unit quaternion [x,y,z,w]",
      "firm":"Pa: how firm it is. A soft one is drawn as its own weight shapes it, spread flat on what bears it, the more the bigger, heavier and softer it is; it still meets others in its first shape. Default 0, it keeps its shape","keel":"square metres of fin under a hull that keep it from slipping sideways, default 0","streamline":"share of the end-on drag that a fine bow and stern take away, 0..1, default 0","ballast":"metres the weight hangs below the middle while afloat, which rights a hull that leans, default 0",
      "sail":"as for the operation sail, without id","rudder":"as for the operation rudder, without id","forces":"list of what the operation force takes, without id","lamps":"list of what the operation lamp takes, without id"})J"));
    o["remove"]   = op_spec("Remove bodies.",Json::parse(R"({"id":"body id","ids":"or [id,...] to remove many in one go"})"));
    o["impulse"]  = op_spec("Apply an impulse and wake a body.",Json::parse(R"({"id":"body id","impulse":"[x,y,z] N s","point":"world [x,y,z], default centre"})"));
    o["force"]    = op_spec("A force that lasts until it is set again; [0,0,0] ends it.",Json::parse(R"({"id":"body id","force":"[x,y,z] N","at":"where it acts, [x,y,z] m from the centre, default the centre",
      "turns":"true when force and place turn with the body, default false: along the axes of the map","name":"to tell it from others on the same body, up to 16, default empty"})"));
    o["lamp"]     = op_spec("Hang a lamp on a body, or change it. It goes where the body goes, lights what is about it and is told among the lamps of present with the number of the body.",Json::parse(R"({"id":"body id","at":"[x,y,z] m in the axes of the body from its centre, default half a metre over its top",
      "color":"linear [r,g,b], 0..1 each, default [1,0.64,0.3]","bright":"how many times that colour the eye sees, 0..1000, default 6; as shown, not a photometric value","size":"[wide,high] m, 0..20, default [0.3,0.3]; 0 for a light that is not seen itself",
      "cast":"light it throws on what faces it one metre off, in the brightness of the lamp, 0..1000, default 3","reach":"metres at which its light has died away, 0..200, default 24","lit":"always (default), dusk: while the sun of weather is low, or never",
      "way":"[x,y,z] the way a beam points, in the axes of the body, default ahead [0,0,1]","beam":"[middle, whole]: half the angle at which its bright middle has halved, and half the angle of the weak light about it, degrees to 89, as of a torch; default [0,0], it shines all round","fault":"0..1: how bad its contact is. Now and then it stutters for a second or two and goes dark for a moment; default 0",
      "name":"to tell it from others on the same body, up to 16, default empty","remove":"true takes it off"})"));
    o["sail"]     = op_spec("Give a body a sail, or trim it. It draws from the wind of weather, pushes and heels the body, and cannot drive it into the wind.",Json::parse(R"({"id":"body id","area":"m2, 0 takes it down","at":"where the wind acts on it, [x,y,z] m in the axes of the body from its centre, default over the middle",
      "trim":"radians from fore and aft to the boom, 0..pi/2, or \"auto\" for the best at each moment (default); the bow is the end of the longer level side in + direction"})"));
    o["rudder"]   = op_spec("Give a body a rudder, or turn it. It steers by the water that runs past it.",Json::parse(R"({"id":"body id","angle":"radians, -pi/2..pi/2; above 0 turns the bow to port","area":"m2, 0 takes it off","at":"[x,y,z] m in the axes of the body from its centre, default low at the stern"})"));
    o["blast"]    = op_spec("Radial impulse with linear falloff; what stands in the way takes most of it away.",Json::parse(R"({"center":"[x,y,z]","radius":"positive metres","strength":"peak impulse in N s","cover":"false to reach through walls, default true"})"));
    o["walk"]     = op_spec("Set the level velocity that upright bodies make for; they gain it while something bears them, and brake to it as well.",Json::parse(R"({"bodies":"[id,...]","velocity":"[x,z] for all, or [[x,z],...]","accel":"m/s2, default 6"})"));
    o["touching"] = op_spec("Every pair of body and thing that touches now.",Json::object());
    o["raycast"]  = op_spec("Nearest rigid body on a ray.",Json::parse(R"({"origin":"[x,y,z]","direction":"nonzero [x,y,z]","max_distance":"positive metres, default 10000"})"));
    o["stats"]    = op_spec("Count total, active and sleeping bodies.",Json::object());
    o["constrain"] = op_spec("Tie two bodies together, or one to the world.",Json::parse(R"({
      "type":"fixed | point | hinge | distance: kept at length | rope: no farther apart than length","a":"body id","b":"second body id; 0 or omitted = world",
      "anchor":"world [x,y,z], defaults to centre of a","axis":"hinge world direction",
      "anchor_b":"distance and rope: world [x,y,z], defaults to centre of b; required for world",
      "length":"distance and rope: positive metres, default initial distance"})"));
    o["unconstrain"] = op_spec("Remove a constraint and wake its bodies.",Json::parse(R"({"id":"constraint id"})"));
    o["rope"]        = op_spec("Hang a rope, a cable or a trailing thread, or take one down. It swings by its weight, streams in the wind and in the wake of what goes by, and lies on the ground, bodies and buildings. Tied at both ends it keeps them within its length, measured straight; bodies do not feel its weight.",Json::parse(R"({
      "a":"body one end is tied to; none for a place in the world","anchor":"world [x,y,z] of that end, default the centre of a","b":"body the other end is tied to","anchor_b":"world [x,y,z] of that end, default the centre of b; without b and anchor_b it hangs free",
      "length":"metres 0.05..1000, default from end to end; required for a free end","radius":"metres 0.001..1, default 0.02","weight":"kg per metre, default as hemp of that radius","color":"sRGB number","segments":"1..128, default by length, 4..24; 8192 points in all",
      "laid":"strands it is twisted of, 2..7, seen from near by; default 0, a plain cord","taper":"0..1, how much thinner it ends than it begins","frill":"width of a ruffled band in place of a cord, in radii, up to 40","lift":"0..1, share of its weight that the medium bears, 1 floats",
      "stiff":"0..1, how firmly it springs back to its own bow","curl":"turns to a metre of that bow, 0 straight","swirl":"m/s of the eddies that stir it","gale":"m/s of air across it at which it lets go of what it is tied to, one end after the other; default 0, never",
      "way":"the way a free one is laid out at first, default down","remove":"id of one to take down instead"})"));
    o["reset"]       = op_spec("Clear bodies, constraints and ropes; numbers start over.",Json::object());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    Json out = Json::object();
    if (op == "reset") {
#ifdef TESSERA_WITH_JOLT
      world.reset();
#endif
      ctx.records.erase(joints);
      meetings.clear(), tell(ctx,{}), next = 1;
      ropes.clear(), next_rope = 1, tell_ropes(ctx);
      ctx.touch(joints);
      write(ctx,{});
      press(ctx,{},{});
      return out;
    }
		// Walking and persistent forces change commands, not poses. Decode
		// just the controlled bodies unless the solver needs the full set.
		bool partial = op == "walk";
#ifndef TESSERA_WITH_JOLT
		partial |= op == "force";
#endif
		std::set<int> ids;
		std::vector<size_t> rows;
		if (partial) {
			if (op == "walk") {
				for (const Json& id : a.get("bodies").items())
					ids.insert(int(id.number()));
			} else
				ids.insert(a.integer("id", -1));
		}
		Bodies bodies = partial ? selected(ctx, &ids, &rows) : read(ctx);
    if (op == "constrain" || op == "unconstrain") {
      if (op == "constrain") out = constrain(ctx,bodies,a);
      else {
        int id = a.integer("id",0);
        if (std::any_of(ropes.begin(),ropes.end(),[&](const Rope& r) { return r.joint == id; })) throw Error("that constraint belongs to a rope");
        detach(ctx,id,false);
        out["removed"] = id;
      }
#ifdef TESSERA_WITH_JOLT
      world.reset();
#endif
      for (auto& b : bodies) b.quiet = 0;
      write(ctx,bodies);
      return out;
    }
    if (op == "rope") {
      if (a.has("remove")) {
        const int id = a.integer("remove",0);
        const auto it = std::find_if(ropes.begin(),ropes.end(),[&](const Rope& r) { return r.id == id; });
        if (it == ropes.end()) throw Error("unknown rope id");
        if (it->joint) detach(ctx,it->joint,false);
        ropes.erase(it), out["removed"] = id;
      } else {
        Rope r = make_rope(bodies,ropes,a);
        const Body* on[] = {nullptr,nullptr};
        for (const Body& b : bodies) for (int k : {0,1}) if (b.id == (k ? r.b : r.a).body) on[k] = &b;
        if (r.b.held && ((on[0] && !on[0]->pinned) || (on[1] && !on[1]->pinned))) {
          // The first of a constraint is a body.
          const int first = on[0] ? 0 : 1;
          Json j = Json::object();
          j["type"] = "rope", j["length"] = r.length, j["a"] = on[first]->id, j["b"] = on[1-first] ? on[1-first]->id : 0;
          j["anchor"] = xyz(first ? r.p.back() : r.p.front()), j["anchor_b"] = xyz(first ? r.p.front() : r.p.back());
          r.joint = constrain(ctx,bodies,j).integer("id",0);
        }
        r.id = next_rope++;
        out = r.told(), ropes.push_back(std::move(r));
      }
#ifdef TESSERA_WITH_JOLT
      world.reset();
#endif
      for (auto& b : bodies) b.quiet = 0;
      write(ctx,bodies), tell_ropes(ctx);
      return out;
    }
    if (op == "touching") {
      out["pairs"] = meetings.held();
      return out;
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
        V n;
        double t = ray(b,p,d,&n);
        if (!(t <= best)) continue;
        best            = t;
        out["hit"]      = true;
        out["id"]       = b.id;
        out["distance"] = t;
        out["point"]    = xyz(p+d*t);
        out["normal"]   = xyz(n);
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
    if (op == "walk") {
      const Json& ids = a.get("bodies");
      const Json& to  = a.get("velocity");
      if (!ids.is_array() || !to.is_array()) throw Error("walk needs bodies and velocity");
      const bool same = to.size() == 2 && to[0].is_number();
      if (!same && to.size() != ids.size()) throw Error("velocity must be [x,z] or one [x,z] for each body");
      const double grip = a.num("accel",6);
      if (!(grip > 0 && grip <= 100)) throw Error("accel must be in (0,100] m/s2");
      std::map<int,Body*> by;
      for (Body& b : bodies) by[b.id] = &b;
      std::vector<std::pair<Body*,std::pair<double,double>>> set;
      for (size_t i = 0; i < ids.size(); ++i) {
        const auto it = by.find(int(ids[i].number()));
        if (it == by.end()) throw Error("unknown body id");
        if (!it->second->upright) throw Error("only upright bodies walk");
        const Json& v = same ? to : to[i];
        if (!v.is_array() || v.size() != 2 || !(std::hypot(v[0].number(),v[1].number()) <= 100)) throw Error("velocity must be [x,z] of at most 100 m/s");
        set.push_back({it->second,{v[0].number(),v[1].number()}});
      }
      for (auto& [b,v] : set) {
        if (b->walk[0] != v.first || b->walk[1] != v.second) b->quiet = 0;
        b->walk[0] = v.first, b->walk[1] = v.second, b->grip = grip;
      }
      out["walking"] = set.size();
    } else if (op == "add") {
      int id = std::max(next,bodies.empty() ? 1 : bodies.back().id+1);
      if (a.has("bodies")) {
        const Json& many = a.get("bodies");
        if (!many.is_array() || !many.size()) throw Error("bodies must be a list of what add takes");
        Json made = Json::array();
        for (const Json& one : many.items()) {
          bodies.push_back(makeBody(one,id++));
          made.push(encode(bodies.back()));
        }
        out["bodies"] = std::move(made);
      } else {
        bodies.push_back(makeBody(a,id++));
        out = encode(bodies.back());
      }
      next = id;
    } else if (op == "remove" && a.has("ids")) {
      std::set<int> gone;
      for (const Json& i : a.get("ids").items()) gone.insert(int(i.number()));
      const size_t found = std::count_if(bodies.begin(),bodies.end(),[&](const Body& b) { return gone.count(b.id) > 0; });
      if (gone.empty() || found != gone.size()) throw Error("unknown body id");
      for (const int id : gone) {
        let_go(ctx,id);
      }
      std::erase_if(bodies,[&](const Body& b) { return gone.count(b.id) > 0; });
      for (auto& b : bodies) b.quiet = 0;
      out["removed"] = found;
    } else if (op == "remove" || op == "impulse" || op == "force" || op == "sail" || op == "rudder" || op == "lamp") {
      double id = a.num("id",-1);
      auto it   = std::find_if(bodies.begin(),bodies.end(),[&](const Body& b) { return b.id == id; });
      if (it == bodies.end()) throw Error("unknown body id");
      if (op == "remove") {
        let_go(ctx,it->id);
        bodies.erase(it);
        for (auto& b : bodies) b.quiet = 0;
        out["removed"] = id;
      } else if (op == "lamp") {
        hang(*it,a);
        out = encode(*it);
      } else if (op != "impulse") {
        if (op == "sail") rig(*it,a);
        else if (op == "rudder") steer(*it,a);
        else drive(*it,a);
        kick(*it,{},{});  // wakes it
        out = encode(*it);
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
      const bool cover = a.flag("cover",true);
      Bodies walls;
      if (cover) {
        walls = standing(buildings(ctx));
        for (Body& b : standing(boulders(ctx))) walls.push_back(std::move(b));
      }
      std::vector<std::pair<Body*,double>> hit;
      for (Body& b : bodies) {
        const double d = length(b.p-p);
        if (d < r) hit.push_back({&b,cover ? open_to(ctx,walls,bodies,p,b) : 1});
      }
      for (auto& [b,open] : hit) {
        const double d = length(b->p-p);
        V dir = d > 0 ? (b->p-p)*(1/d) : V{0,1,0};
        kick(*b,dir*(strength*(1-d/r)*(.1+.9*open)),{});
        ++count;
      }
      out["affected"] = count;
    } else throw Error("unknown physics op: "+op);
		if (partial) {
			for (size_t i = 0; i < rows.size(); ++i)
				ctx.records[key][rows[i]] = encode(bodies[i]);
			ctx.touch(key);
		} else
			write(ctx,bodies);
#ifdef TESSERA_WITH_JOLT
    if (op == "add" || op == "remove") world.reset();
#endif
    return out;
  }

  bool tick(Context& ctx, double dt) override {
    Bodies bodies = read(ctx);
    meetings.begin();
    if (bodies.empty()) {
      meetings.clear(), tell(ctx,{});
      press(ctx,{},bodies);
      const bool swung = !ropes.empty() && swing(ctx,water_surface(ctx),air_of(ctx),bodies,bodies,ropes,dt);
      if (swung) lay_ropes(ctx), told(ctx);
      return swung;
    }
    // Those that live in a body move it.
    if (const auto it = ctx.records.find("fauna.moves"); it != ctx.records.end())
      for (const Json& m : it->second.items())
        for (Body& b : bodies)
          if (b.id == int(m[0].number()) && !b.pinned)
            b.going = true, b.quiet = 0, b.go = {m[1].number(),m[2].number(),m[3].number()}, b.turn = {m[4].number(),m[5].number(),m[6].number()};
    // Bodies move a few metres in a tick at most; the water stands still meanwhile.
    const WaterSurface top = water_about(ctx,bodies);
    const Channel* hull = ctx.find(hulls);
    const auto on_map = [&](V p) { return p.x >= 0 && p.z >= 0 && p.x <= ctx.n-1 && p.z <= ctx.n-1; };
    // The slope along x or z of the plane a hull lay on a tick ago, from what it left on the grid about cell k.
    const auto lay = [&](size_t k, int dx, int dz, double fallback) {
      const int n = ctx.n, i = int(k%size_t(n)), j = int(k/size_t(n));
      const auto cell = [&](int s) { return (size_t(j+dz*s)*n+i+dx*s)*2; };
      const auto on = [&](int s) { return i+dx*s >= 0 && j+dz*s >= 0 && i+dx*s < n && j+dz*s < n && hull->data[cell(s)] > 0; };
      int lo = 0, hi = 0;
      while (lo > -4 && on(lo-1)) --lo;
      while (hi < 4 && on(hi+1)) ++hi;
      return hi > lo ? (double(hull->data[cell(hi)+1])-hull->data[cell(lo)+1])/(hi-lo) : fallback;
    };
    for (Body& b : bodies)
      if (const size_t k = size_t(ctx.index(b.p.x,b.p.z)); on_map(b.p) && hull && hull->data[k*2] > 0 && hull_share(b) > 0) {
        const Water at = water_under(ctx,top,b);
        const double x = double(k%size_t(ctx.n)), z = double(k/size_t(ctx.n));
        if (at.wet) {
          b.rise = clamp((at.level+at.gx*(x-b.p.x)+at.gz*(z-b.p.z)-hull->data[k*2+1])/dt,-5,5);
          b.sway = {clamp((lay(k,0,1,at.gz)-at.gz)/dt,-1,1),0,clamp((at.gx-lay(k,1,0,at.gx))/dt,-1,1)};
        }
      }
    // Slime holds the feet of those who walk through it.
    std::vector<std::pair<Body*,V>> held;
    if (const auto it = ctx.tables.find("grime.mire"); it != ctx.tables.end() && it->second.comps == 3)
      for (size_t i = 0; i+2 < it->second.data.size(); i += 3)
        for (Body& b : bodies) {
          const double most = it->second.data[i+2], asks = std::hypot(b.walk[0],b.walk[1]);
          if (b.id != int(it->second.data[i]) || !b.upright || asks <= most) continue;
          held.push_back({&b,{b.walk[0],0,b.walk[1]}});
          b.walk[0] *= most/asks, b.walk[1] *= most/asks;
        }
    ship(ctx,bodies,dt);
    Splashes splashes;
    const Bodies before = ropes.empty() ? Bodies{} : bodies;
    bool resting = std::all_of(bodies.begin(),bodies.end(),[](const Body& b) { return b.sleeping(); });
#ifdef TESSERA_WITH_JOLT
    bool active  = advance(world,ctx,top,bodies,dt,meetings,splashes);
#else
    bool active  = simulate(ctx,top,bodies,dt,meetings,splashes,box_axes);
#endif
    for (const auto& [b,w] : held) b->walk[0] = w.x, b->walk[1] = w.z;
    const bool settling = settle(ctx,top,bodies,dt);
    if (active || !resting || settling) write(ctx,bodies);
    press(ctx,top,bodies);
    tell(ctx,splashes);
    const bool swung = !ropes.empty() && swing(ctx,water_surface(ctx),air_of(ctx),before,bodies,ropes,dt);
    if (swung) lay_ropes(ctx), told(ctx);
    return active || settling || swung;
  }
  void present(Context& ctx, Scene& scene) override {
    const Bodies bodies = read(ctx);
		if (scene.wants("physics"))
			presentBodies(ctx,bodies,scene);
		if (scene.wants("physics.ropes") || scene.wants("physics.feelers"))
			presentRopes(ropes,drawn,scene);
    presentLamps(bodies,darkness(ctx),ctx.clock.t/std::max(1e-6,ctx.clock.scale),scene);
  }
};

TESSERA_ENGINE(Physics, "physics")
}  // namespace tessera::physics
