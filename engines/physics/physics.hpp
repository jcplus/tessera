#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>
#include "tessera/kernel.hpp"

namespace tessera::physics {

struct V {
  double x = 0, y = 0, z = 0;
  V operator+(V b) const { return {x+b.x, y+b.y, z+b.z}; }
  V operator-(V b) const { return {x-b.x, y-b.y, z-b.z}; }
  V operator*(double s) const { return {x*s, y*s, z*s}; }
};
inline double dot(V a, V b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
inline V cross(V a, V b) { return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x}; }
inline double length(V a) { return std::sqrt(dot(a,a)); }
constexpr V basis[] = {{1,0,0}, {0,1,0}, {0,0,1}};

struct Rotation {
  V v;
  double w = 1;
  V rotate(V p) const { return p + cross(v, p*w + cross(v,p))*2; }
  void advance(V omega, double dt) {
    double speed = length(omega);
    if (speed < 1e-12) return;
    double angle = speed*dt*.5;
    V axis       = omega*(std::sin(angle)/speed);
    double c     = std::cos(angle);
    V next       = v*c + axis*w + cross(axis,v);
    w            = w*c - dot(axis,v);
    double norm  = std::sqrt(dot(next,next) + w*w);
    v            = next*(1/norm);
    w           /= norm;
  }
};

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

struct Body {
  int id = 0;
  bool sphere = false, ccd = true;
  Material mat = materials[1];
  V p, velocity, spin, half, inverseInertia;
  Rotation q;
  double inverseMass = 0, quiet = 0;

  bool sleeping() const { return quiet >= .5; }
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
  double extent(V normal) const {
    if (sphere) return half.x;
    double r = 0;
    for (V e : basis) r += std::abs(dot(normal,q.rotate(e)))*dot(half,e);
    return r;
  }
};

struct Contact {
  V n, point;
  double depth = INFINITY;
};

using Bodies = std::vector<Body>;
Bodies buildings(const Context& ctx);
double water(const Context& ctx, Body& b, double gravity, double dt);
// Whether what a body at rest gained from the water in one step wakes it.
bool stirs(V gained, double dt);
V vectorArg(const Json& j);
constexpr const char* joints = "physics.constraints";
#ifdef TESSERA_WITH_JOLT
struct Dynamics;
bool advance(std::shared_ptr<Dynamics>& world, Context& ctx, Bodies& bodies, double dt);
void impulse(std::shared_ptr<Dynamics>& world, const Context& ctx, const Bodies& bodies, Body& b, V force, V arm);
Json constrain(Context& ctx, const Bodies& bodies, const Json& args);
void detach(Context& ctx, int id, bool byBody);
#endif
void resolve(Body& a, Body& b, V n, V point, double depth);
void collide(Body& a, Body& b);
Bodies read(const Context& ctx);
bool simulate(Context& ctx, Bodies& bodies, double dt);
double ray(const Body& b, V origin, V direction);
void presentBodies(const Bodies& bodies, Scene& scene);

}  // namespace tessera::physics
