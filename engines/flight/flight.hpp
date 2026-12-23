// Flight engine: private declarations.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "tessera/craft/craft.hpp"
#include "tessera/kernel.hpp"

namespace tessera::flight {

// What a craft weighs and what its wings and engines can do.
struct Airframe {
  double mass = 0;       // kg
  double area = 0;       // of the wings, m2
  double span = 0;       // m
  double thrust = 0;     // N at sea level
  double burner = 0;     // N with the afterburner; as thrust without one
  double drag = 0;       // coefficient without lift, wheels up
  double efficiency = 0; // of the span, 0..1
  double lift = 0;       // greatest lift coefficient, flaps in
  double load = 0;       // most times its weight the wings may carry
  double roll_rate = 0;  // rad/s
  double cruise = 0;     // m/s, taken when no speed is asked for
  double bank = 0;       // rad, taken when no limit is asked for
  double climb = 0;      // steepest path it is flown at, rad

  double aspect() const { return span * span / area; }
  double induced() const { return 1 / (M_PI * efficiency * aspect()); }  // drag coefficient = drag + induced * lift^2
  double slope() const;                                                  // lift coefficient for a radian of incidence
};
Airframe airframe_of(const Design& d, const Json& changes);
Json told(const Airframe& a);

constexpr double kFlapLift = .5, kFlapMost = .3;  // what flaps add to the lift and to the most there is
constexpr double kGearDrag = .03;                 // of wheels and flaps
constexpr double kRolling = .025;                 // friction of wheels on a runway

// Density of the air at a height over the sea, kg/m3, and thrust that is left there.
double density(double height);
double thinned(double thrust, double rho);
// Speed at which the wings just carry the weight at their greatest lift.
double stall(const Airframe& a, double gravity, double rho, double flaps);

// The world as the craft meet it.
struct Air {
  explicit Air(const Context& ctx);
  V3 wind(double x, double y, double z) const;   // m/s
  double ground(double x, double z) const;       // of land or water, whichever is higher
  double top(double x, double z) const;          // of what stands there, else the ground
  double rho(double y) const { return density(y + sea); }
  const Context& ctx;
  Gusts gusts;
  std::vector<Bounds> walls;                     // of buildings
  Bounds all;                                    // about all of them
  double even[2] = {0, 0}, gravity = 9.81, sea = 0;  // wind at 10 m; height of the map's zero over the sea
};

struct Order {
  std::vector<V3> path;  // y is NaN where the height is kept
  bool loop = false;
  double heading = NAN, height = NAN, speed = 0;  // rad, m, m/s
  double bank = 0, clearance = 60;                // rad, m over what lies ahead
};

struct Craft {
  enum State { Rolling, Leaving, Flying, Down };
  int id = 0;
  Design design;
  Json outline;                     // points of the hull about it, metres in its own axes
  Airframe frame;
  Order order;
  State state = Flying;
  V3 p, v;                          // m, m/s over the ground
  double yaw = 0, pitch = 0, roll = 0;
  double bank = 0, bank_rate = 0;   // about the way through the air, right side down
  double load = 1;                  // lift over weight
  double incidence = 0, gear = 0;   // rad; 1 with wheels and flaps out
  double throttle = 0;              // of the thrust without the burner; above 1 the burner is lit
  double airspeed = 0, runway = 0;  // m/s; heading of the run, rad
  size_t leg = 0;                   // the point of the path it makes for
  V3 from;                          // where that leg began
  bool holding = false;             // it circles about the last point
  double circle = 0;                // radius of that, m
  double floor = -1e9;              // m, the least height for what lies ahead; found anew each step

  std::shared_ptr<const craft::Model> model() const;  // with its wheels out or in
};
Json outline_of(const Design& d);
const char* name_of(Craft::State s);

// Sets it on the ground, or with its wings carrying it at the speed ordered.
void place(Craft& c, const Air& air, bool on_ground);
void step(Craft& c, const Air& air, double dt);
// Its nose, tail, middle or a wing tip is in a building.
bool touches(const Craft& c, const craft::Model& model, const Air& air);

}  // namespace tessera::flight
