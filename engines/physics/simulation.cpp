#include "physics.hpp"

namespace tessera::physics {

Bodies buildings(const Context& ctx) {
  Bodies result;
  auto it = ctx.records.find("settlement.sites");
  if (it == ctx.records.end()) return result;
  for (const Json& site : it->second.items()) {
    double h = site.get("facade").num("height",3*site.num("floors",1));
    double x = site.num("x",0), z = site.num("z",0), angle = site.num("yaw",0)*.5;
    Body b;
    b.p    = {x,ctx.height(x,z)+h*.5,z};
    b.half = {site.num("w",4)*.5,h*.5,site.num("d",4)*.5};
    b.q    = {{0,std::sin(angle),0},std::cos(angle)};
    result.push_back(b);
  }
  return result;
}

// Pressure of the stream on every face that looks into it or away from it,
// with the water that has to move along, and the pull of a sloping surface.
double water(const Context& ctx, Body& b, double gravity, double dt) {
  constexpr double density = 1000;
  double x = b.p.x, z = b.p.z, depth = ctx.depth(x,z);
  if (depth <= 0) return 0;
  double ground = ctx.height(x,z), h = b.extent({0,1,0});
  double wet    = clamp((ground+depth-b.p.y+h)/(2*h),0,1);
  if (b.sphere) wet = eased(wet);
  if (wet <= 0) return 0;

  V half        = b.half;
  double volume = b.sphere ? 4*std::numbers::pi*half.x*half.x*half.x/3 : 8*half.x*half.y*half.z;
  double mass   = 1/b.inverseMass, heavier = mass+.5*density*volume*wet;
  // Down the face of a wave, between cells that hold water.
  auto level = [&](double px, double pz) {
    double d = ctx.depth(px,pz);
    return d > .02 ? ctx.height(px,pz)+d : ground+depth;
  };
  double gx = clamp((level(x+1,z)-level(x-1,z))*.5,-.5,.5), gz = clamp((level(x,z+1)-level(x,z-1))*.5,-.5,.5);
  b.velocity = b.velocity + V{-1.5*gx,1,-1.5*gz}*(gravity*dt*wet*density/b.mat.density);

  V flow;
  if (auto cur = ctx.find("hydro.current"); cur && cur->comps == 2) {
    auto cell = cur->cell(ctx.index(x,z));
    flow      = {cell[0],0,cell[1]};
  }
  // The stream is slower near the bed, so what lies low feels less of it.
  constexpr double rough = .0006;
  double mean   = std::max(std::log(1+std::max(depth,.005)/rough)-1,1.);
  double middle = std::max(b.p.y-ground,.5*h);
  V along       = b.velocity-flow*std::min(1.,std::log(1+middle/rough)/mean);
  // Each direction slows by its own drag, solved so that it never reverses.
  // A little of it is there at any speed and brings a floating body to rest.
  auto slow = [&](double v, double area) { return v/(1+dt*(.5*density*area*wet*std::abs(v)/heavier+.5*wet)); };
  V left;
  if (b.sphere) {
    double v = length(along);
    left     = along*(v > 0 ? slow(v,.55*std::numbers::pi*half.x*half.x)/v : 1);
  } else {
    const double area[] = {4*half.y*half.z,4*half.x*half.z,4*half.x*half.y};
    for (int i = 0; i < 3; ++i) {
      V axis = b.q.rotate(basis[i]);
      left   = left+axis*slow(dot(along,axis),1.45*area[i]);
    }
  }
  // At the surface a body loses its bobbing to the waves it makes.
  double edge = 4*wet*(1-wet), size = std::cbrt(volume);
  left.y     /= 1+dt*edge*.5*std::sqrt(density*gravity*size*size/heavier);
  b.velocity  = b.velocity+left-along;
  b.spin      = b.spin*std::exp(-5*wet*dt);
  return wet;
}

bool stirs(V gained, double dt) { return std::hypot(gained.x,gained.z) > .1*dt; }

#ifndef TESSERA_WITH_JOLT
static void integrate(const Context& ctx, Body& b, double gravity, double dt) {
  b.velocity.y -= gravity*dt;
  water(ctx,b,gravity,dt);
  b.spin = b.spin*std::exp(-.25*dt);
  b.p    = b.p+b.velocity*dt;
  b.q.advance(b.spin,dt);
}

// Local tangent plane; use the centre of the supporting face on flat ground.
static bool ground(const Context& ctx, Body& b) {
  double x = b.p.x, z = b.p.z, y = ctx.height(x,z);
  V n{ctx.height(x-.5,z)-ctx.height(x+.5,z),1,ctx.height(x,z-.5)-ctx.height(x,z+.5)};
  n          = n*(1/length(n));
  double gap = b.extent(n)-(b.p.y-y)*n.y;
  if (gap < -1e-8) return false;
  Body floor;
  resolve(b,floor,n,b.p-n*b.extent(n),std::max(0.,gap));
  return true;
}

bool simulate(Context& ctx, Bodies& bodies, double dt) {
  if (bodies.empty()) return false;
  if (!std::isfinite(dt) || dt <= 0 || dt > 60) throw Error("physics tick must be in (0,60] seconds");
  auto planet = ctx.records.find("planet.state");
  double g    = planet == ctx.records.end() ? 9.81 : planet->second.num("gravity",9.81);
  auto walls  = buildings(ctx);
  int steps   = int(std::ceil(dt*120));
  dt         /= steps;
  // Probe support once per tick so changes to the world can wake a sleeper.
  // Discard sub-threshold corrections instead of letting resting poses drift.
  std::vector<V> previous(bodies.size());
  for (int step = 0; step < steps; ++step) {
    for (size_t i = 0; i < bodies.size(); ++i) {
      previous[i] = bodies[i].p;
      bool asleep = bodies[i].sleeping();
      integrate(ctx,bodies[i],g,dt);
      if (asleep && stirs(bodies[i].velocity,dt)) bodies[i].quiet = 0;
    }
    for (int pass = 0; pass < 4; ++pass) {
      for (size_t i = 0; i < bodies.size(); ++i) {
        Body& b = bodies[i];
        for (size_t j = 0; j < i; ++j) collide(b,bodies[j]);
        for (auto& wall : walls) collide(b,wall);
        if (ground(ctx,b) && !pass) {
          b.velocity = b.velocity*std::exp(-b.mat.friction*dt);
          b.spin     = b.spin*std::exp(-2*b.mat.friction*dt);
        }
      }
    }
    bool active = false;
    for (size_t i = 0; i < bodies.size(); ++i) {
      Body& b = bodies[i];
      bool asleep = b.sleeping();
      double limit = std::min(.025,g*dt*.25);
      if (length(b.velocity) > limit || length(b.spin) > .035 ||
          (asleep && length(b.p-previous[i]) > .001))
        b.quiet = 0;
      else
        b.quiet = std::min(.5,b.quiet+dt);
      if (!b.sleeping()) {
        active = true;
        continue;
      }
      if (asleep) b.p = previous[i];
      b.velocity = b.spin = {};
    }
    if (!active) return false;
  }
  return true;
}

#endif
}  // namespace tessera::physics
