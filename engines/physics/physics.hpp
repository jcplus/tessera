#pragma once
#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <set>
#include <tuple>
#include <vector>
#include "tessera/kernel.hpp"

namespace tessera::physics {

// The land that bears bodies: they sink into snow as far as it gives way.
inline const Channel* land_of(const Context& ctx) {
  const Channel *firm = ctx.find("terrain.firm"), *h = ctx.find("terrain.height");
  return firm && h && firm->data.size() == h->data.size() ? firm : h;
}

using V = V3;
inline double length(V a) { return len(a); }
const V basis[] = {{1,0,0}, {0,1,0}, {0,0,1}};

struct Material {
  const char* name;
  double density, friction, bounce;
  uint32_t color;
};
constexpr Material materials[] = {
  {"wood",    600, .55, .20, 0xb88048},
  {"stone",  2600, .75, .10, 0x898784},
  {"metal",  7800, .35, .25, 0x8899aa},
  {"rubber", 1100, .90, .80, 0x343339},
  {"ice",     917, .04, .05, 0xbbeeff}
};

using Shape = Solid::Shape;

// What a body can meet.
enum class With { Body, Ground, Building, Stone, Water, Person, Animal, Aircraft };

// Cloth on a mast, set to the wind by itself unless told how; a blade under the
// stern; a force that lasts until it is changed. Places are in the axes of the body.
struct Sail {
  double area = 0;
  V at;
  double trim = -1;  // radians from fore and aft to the boom; below 0 for the best
  double boom = 0;   // where it now stands, its end out to port above 0
};
struct Rudder {
  double area = 0;
  V at;
  double angle = 0;  // radians, to port above 0
};
struct Force {
  std::string name;
  V newton, at;
  bool turns = false;  // with the body; else along the axes of the map, from its middle
};

// A light that goes where the body goes.
struct Lantern {
  enum When { Always, Dusk, Never };
  std::string name;
  V at;
  double color[3] = {1,.64,.3}, bright = 6, size[2] = {.3,.3};
  double cast = 3, reach = 24;
  V way;                    // the way a beam points, in the axes of the body
  double beam[2] = {0,0};   // half angles of its middle and of the light about it, degrees; 0 for one that shines all round
  double fault = 0;         // 0..1: how bad its contact is
  When when = Always;
};

struct Body : Solid {
  int id = 0;
  With kind = With::Body;
  int of = -1;  // what does not move, or not by itself: its place in the record it comes from
  bool ccd = true;
  bool pinned = false;   // nothing moves it: its weight and what pushes it count for nothing
  bool upright = false;  // stands, never turns over, and goes by itself
  bool footing = false;  // something bore it from below in the last step
  double walk[2] = {0, 0}, grip = 6;  // m/s it makes for along x and z, and m/s2 it gains that with
  bool going = false;    // gets along by itself in this tick, crawling or rolling
  V go, turn;            // m/s and rad/s it then makes for
  Material mat = materials[1];
  V velocity, spin, inverseInertia;
  double volume = 1;
  double inverseMass = 0, quiet = 0;
  double afloat = 0;  // 0..1, how far it has settled into the water it was set on
  double ballast = 0;  // metres its weight hangs below its middle while afloat
  double rise = 0;     // m/s at which the water around a hull comes up; found anew in each tick
  V sway;              // rad/s at which the water around a hull tilts; found anew in each tick
  double aboard = 0;   // m3 of water on its deck that the sea around it has left behind
  double shipped = 0;  // the same with what the sea still holds there
  V pool;              // the middle of it, seen from the body
  double urge = 0;     // m/s2 along the level by which air, sail and forces push it; found anew in each step
  double firm = 0;     // Pa: a soft one gives under its own weight, 0 keeps its shape
  double keel = 0, streamline = 0;  // m2 of fin under it; share of the end-on drag a fine bow and stern take away
  Sail sail;
  Rudder rudder;
  std::vector<Force> forces;
  std::vector<Lantern> lamps;


  bool sleeping() const { return pinned || quiet >= .5; }
  V inertiaResponse(V torque) const {
    V result;
    for (V e : basis) {
      V axis = q.rotate(e);
      result = result + axis*(dot(torque,axis)*dot(inverseInertia,e));
    }
    return result;
  }
  void kick(V impulse, V arm) {
    velocity = velocity + impulse*inverseMass;
    spin     = spin + inertiaResponse(cross(arm,impulse));
  }
};

struct Contact {
  V n, point;
  double depth = INFINITY;
};

using Bodies = std::vector<Body>;

// Who touches whom. A contact is told once, when it begins; a pair that parts
// for less than a moment, as things do that settle, has not parted.
class Meetings {
 public:
  struct Blow {
    V point, normal;     // the normal points at `body`
    double impulse = 0;  // N s
    double speed = 0;    // m/s at which they closed
  };
  struct Fresh : Blow {
    int body = 0, id = -1;
    With with = With::Body;
    double after = 0;  // seconds into the tick
  };
  void begin() { fresh_.clear(), now_ = into_ = 0; }
  // How far into the step what is found next happens, s.
  void within(double into) { into_ = into; }
  // A contact in the step that starts `now_` seconds into the tick; the blows of one step add up.
  void meet(const Body& a, const Body& b, const Blow& blow);
  void meet(int body, With with, int id, const Blow& blow, double into = 0);
  // Ends a step: pairs of which one is awake grow old.
  void step(const Bodies& bodies, double dt);
  Json told();
  Json held() const;
  Json save() const;
  void load(const Json& j);
  void forget(int body);  // one that is gone
  void clear() { touching_.clear(), fresh_.clear(); }

 private:
  using Pair = std::tuple<int, int, int>;  // body, With, id
  std::map<Pair, double> touching_;        // seconds since they last touched
  std::vector<Fresh> fresh_;
  double now_ = 0, into_ = 0;
};

// Whether a body is above all the water about it, which spares a closer look.
bool clear_of(const WaterSurface& top, const Body& b);

// What bodies gave the water when they went in or came out.
struct Splash {
  int body = 0;
  double x = 0, z = 0, radius = 0;
  double volume = 0, momentum = 0;  // m3 of water shoved aside; N s it was given
};
using Splashes = std::map<int, Splash>;
// What does not move, as bodies.
Bodies standing(const std::vector<Obstacle>& what);
// People and animals that bodies may reach within dt. Nothing pushes them; what
// they do about a blow is up to them.
Bodies bystanders(const Context& ctx, const Bodies& bodies, double dt);
// How far a body is a hull, 0..1: from 8 m2 on it presses the water of the grid
// down, below 4 m2 it is finer than the grid.
double hull_share(const Body& b);
// After a step from `was`: tells when a body meets the water and what it gives it.
void wade(const Context& ctx, const WaterSurface& top, const Body& b, const Body& was, double dt, Meetings& meetings, Splashes& splashes);
// The surface of the water under a body: level and slope about its middle.
struct Water {
  double level = 0, depth = 0, ground = 0, gx = 0, gz = 0;
  bool wet = false;     // there is water to float on
  V flow;
};
constexpr const char* hulls = "physics.hull";  // for each cell: metres a hull presses the water down, and the level around it
// The water about the bodies; there is none without a body near it.
WaterSurface water_about(const Context& ctx, const Bodies& bodies);
bool settle(const Context& ctx, const WaterSurface& top, Bodies& bodies, double dt);
void ship(const Context& ctx, Bodies& bodies, double dt);
void press(Context& ctx, const WaterSurface& top, const Bodies& bodies);
Water water_under(const Context& ctx, const WaterSurface& top, const Body& b);
// How a body lies in the water: share of it that is under, the middle of that part, and how the water runs.
struct Afloat {
  double wet = 0;
  V middle, flow;
};
Afloat water(const Context& ctx, const WaterSurface& top, Body& b, double gravity, double dt);
struct Air {
  const Channel* wind = nullptr;
  int n = 0;
  double x = 0, z = 0;  // where there is no channel, m/s at 10 m
};
Air air_of(const Context& ctx);
// All that pushes a body through a step besides its weight and what it touches; false when nothing did.
bool push(const Context& ctx, const WaterSurface& top, const Air& air, Body& b, double gravity, double dt);
// Whether what a body gained from water and wind in one step is enough to
// wake it, or to keep it from falling asleep. Nothing holds one that floats:
// it goes on for as long as wind or a force pushes it, however slowly.
bool stirs(const Body& b, V gained, double dt);
V wind_at(const Air& air, V p, double ground);
V vectorArg(const Json& j);
constexpr const char* joints = "physics.constraints";
Json constrain(Context& ctx, const Bodies& bodies, const Json& args);
void detach(Context& ctx, int id, bool byBody);

// What ties two bodies, or one to the world, as the solver holds it. Places
// and axes are in those of each body.
struct Joint {
  enum Kind { Fixed, Point, Hinge, Distance, Rope } kind = Point;
  int a = 0, b = -1;  // places in the list of bodies, -1 for the world
  V pa, pb, xa, xb, ya, yb;
  double length = 0;
};
std::vector<Joint> joints_of(const Context& ctx, const Bodies& bodies);
void hold(const Joint& j, Body& a, Body& b);

// A row of points between two ends, each tied to a body, to the world or to nothing.
struct Rope {
  struct End {
    bool held = false;
    int body = 0;  // 0 for the world
    V at;          // in the axes of the body
  };
  int id = 0, joint = 0;  // joint: the constraint that keeps two ends within its length, 0 for none
  End a, b;
  double length = 1, radius = .02, weight = 1;  // m, m, kg/m
  // How it is made. lift: share of its weight that the medium bears; stiff 0..1
  // and curl, turns to a metre: the bow it springs back to; swirl m/s: eddies it
  // is stirred by; taper 0..1: how much thinner its free end is; laid: strands
  // it is twisted of, 0 for a plain cord; frill: width of a ruffled band, in radii.
  double lift = 0, stiff = 0, curl = 0, swirl = 0, taper = 0, frill = 0, age = 0;
  double gale = 0;  // m/s of air across it at which it parts, 0 for never
  int laid = 0;
  uint32_t color = 0;
  std::vector<V> p, v;
  Json told() const;
};
Rope make_rope(const Bodies& bodies, const std::vector<Rope>& others, const Json& args);
// Moves ropes on by dt while the bodies go from `was` to `now`; false when all lie still.
bool swing(const Context& ctx, const WaterSurface& top, const Air& air, const Bodies& was, const Bodies& now, std::vector<Rope>& ropes, double dt);
// A rope as it was last drawn, and what it was drawn from.
struct DrawnRope {
  std::vector<V> p;
  double length = 0, radius = 0, taper = 0, frill = 0;
  uint32_t color = 0;
  int laid = 0, sides = 0, rows = 0;
  Mesh mesh;
};
// Ropes that have hardly moved for the eye are taken from `drawn`, by id.
void presentRopes(const std::vector<Rope>& ropes, std::map<int, DrawnRope>& drawn, Scene& scene);
Json save_ropes(const std::vector<Rope>& ropes);
std::vector<Rope> load_ropes(const Json& all);
#ifdef TESSERA_WITH_JOLT
struct Dynamics;
bool advance(std::shared_ptr<Dynamics>& world, Context& ctx, const WaterSurface& top, Bodies& bodies, double dt, Meetings& meetings, Splashes& splashes);
void impulse(std::shared_ptr<Dynamics>& world, const Context& ctx, const Bodies& bodies, Body& b, V force, V arm);
#endif
// One that gets along by itself: takes on some of the speed and spin it makes for.
void strive(Body& b, double dt);
Meetings::Blow resolve(Body& a, Body& b, V n, V point, double depth);
// A pair's ordered SAT axes and projection radii, valid only while both box orientations stay fixed.
struct BoxAxes {
	struct Axis { V normal; double reach; };
	Axis axes[15];
	int ready = 0;
};

// `apart` remembers a separating direction for convex shapes; `box` may cache orientation data within one substep.
void collide(Body& a, Body& b, Meetings& meetings, V* apart = nullptr, BoxAxes* box = nullptr);
Bodies read(const Context& ctx);
bool simulate(Context& ctx, const WaterSurface& top, Bodies& bodies, double dt, Meetings& meetings, Splashes& splashes, std::vector<BoxAxes>& box_axes);
void presentBodies(const Context& ctx, const Bodies& bodies, Scene& scene);
// Share of its light that a lamp with a bad contact gives at a time in seconds.
double burning(double fault, int seed, double t);
void presentLamps(const Bodies& bodies, double dark, double t, Scene& scene);

}  // namespace tessera::physics
