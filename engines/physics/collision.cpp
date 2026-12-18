#include "physics.hpp"

namespace tessera::physics {

// Intersect a line interval with the three pairs of box planes.
static bool clip(const Body& box, V start, V delta, double& lo, double& hi) {
  for (V e : basis) {
    V axis   = box.q.rotate(e);
    double d = dot(delta,axis), x = dot(start-box.p,axis), h = dot(box.half,e);
    if (std::abs(d) < 1e-10) {
      if (std::abs(x) > h+1e-9) return false;
      continue;
    }
    double a = (-h-x)/d, b = (h-x)/d;
    lo       = std::max(lo,std::min(a,b));
    hi       = std::min(hi,std::max(a,b));
    if (lo > hi) return false;
  }
  return true;
}

double ray(const Body& b, V origin, V direction) {
  if (!b.sphere) {
    double lo = 0, hi = INFINITY;
    return clip(b,origin,direction,lo,hi) ? lo : INFINITY;
  }
  V r      = origin-b.p;
  double t = -dot(r,direction), c = dot(r,r)-b.half.x*b.half.x;
  if (c <= 0) return 0;
  return t > 0 && t*t >= c ? t-std::sqrt(t*t-c) : INFINITY;
}

#ifndef TESSERA_WITH_JOLT
// Average the endpoints of the clipped edges in both directions.
static void edges(const Body& a, const Body& b, V& sum, int& count) {
  for (int i = 0; i < 3; ++i) {
    V axis = basis[i], u = basis[(i+1)%3], v = basis[(i+2)%3];
    V span = a.q.rotate(axis)*dot(a.half,axis);
    for (int s : {-1,1}) for (int t : {-1,1}) {
      V mid     = a.p + a.q.rotate(u*(s*dot(a.half,u)) + v*(t*dot(a.half,v)));
      double lo = -1, hi = 1;
      if (!clip(b,mid,span,lo,hi)) continue;
      sum = sum + mid + span*((lo+hi)*.5);
      ++count;
    }
  }
}

static bool boxes(const Body& a, const Body& b, Contact& c) {
  auto test = [&](V axis) {
    double len = length(axis);
    if (len < 1e-8) return true;
    axis       = axis*(1/len);
    double d   = dot(a.p-b.p,axis);
    double gap = a.extent(axis)+b.extent(axis)-std::abs(d);
    if (gap < 0) return false;
    if (gap < c.depth) c = {axis*(d < 0 ? -1 : 1), {}, gap};
    return true;
  };
  for (V e : basis) {
    if (!test(a.q.rotate(e)) || !test(b.q.rotate(e))) return false;
    for (V f : basis)
      if (!test(cross(a.q.rotate(e),b.q.rotate(f)))) return false;
  }
  return true;
}

static bool ball(const Body& a, const Body& b, Contact& c) {
  V nearest = b.p;
  if (!b.sphere) {
    for (V e : basis) {
      V axis   = b.q.rotate(e);
      double h = dot(b.half,e), x = dot(a.p-b.p,axis);
      nearest  = nearest + axis*clamp(x,-h,h);
      if (h-std::abs(x) < c.depth) c = {axis*(x < 0 ? -1 : 1), {}, h-std::abs(x)};
    }
  }
  V delta  = a.p-nearest;
  double d = length(delta);
  if (d > 1e-9) c = {delta*(1/d), {}, (b.sphere ? b.half.x : 0)-d};
  else if (b.sphere) c = {{0,1,0}, {}, b.half.x};
  c.depth += a.half.x;
  c.point  = a.p-c.n*a.half.x;
  return c.depth >= 0;
}

void resolve(Body& a, Body& b, V n, V point, double depth) {
  V u         = point-a.p, v = point-b.p;
  double mass = a.inverseMass+b.inverseMass;
  a.p         = a.p+n*(depth*a.inverseMass/mass);
  b.p         = b.p-n*(depth*b.inverseMass/mass);
  auto relative = [&] { return a.velocity+cross(a.spin,u)-b.velocity-cross(b.spin,v); };
  auto effective = [&](V dir) {
    V x = cross(u,dir), y = cross(v,dir);
    return mass + dot(x,a.inertiaResponse(x)) + dot(y,b.inertiaResponse(y));
  };
  auto apply = [&](V j) {
    a.kick(j,u);
    b.kick(j*(-1),v);
  };
  double speed = dot(relative(),n);
  if (speed >= 0) return;
  double bounce = speed < -.6 ? std::max(a.mat.bounce,b.mat.bounce) : 0;
  double normal = -(1+bounce)*speed/effective(n);
  apply(n*normal);
  V slip     = relative()-n*dot(relative(),n);
  double len = length(slip);
  if (len < 1e-9) return;
  V tangent  = slip*(1/len);
  double cap = normal*std::sqrt(a.mat.friction*b.mat.friction);
  apply(tangent*(-std::min(cap,len/effective(tangent))));
}

void collide(Body& a, Body& b) {
  if (length(a.p-b.p) > length(a.half)+length(b.half)) return;
  if (!a.sphere && b.sphere) return collide(b,a);
  Contact c;
  if (!(a.sphere ? ball(a,b,c) : boxes(a,b,c))) return;
  if (!a.sphere) {
    V sum;
    int count = 0;
    edges(a,b,sum,count);
    edges(b,a,sum,count);
    c.point = count ? sum*(1.0/count) : (a.p+b.p)*.5;
  }
  resolve(a,b,c.n,c.point,c.depth);
}

#endif
}  // namespace tessera::physics
