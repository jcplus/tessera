#include "physics.hpp"

namespace tessera::physics {

#ifndef TESSERA_WITH_JOLT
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

// Closest point on triangle (a,b,c) to point p.
static V closest_tri(V p, V a, V b, V c) {
  V ab = b - a, ac = c - a, ap = p - a;
  double d1 = dot(ab, ap), d2 = dot(ac, ap);
  if (d1 <= 0 && d2 <= 0) return a;
  V bp = p - b;
  double d3 = dot(ab, bp), d4 = dot(ac, bp);
  if (d3 >= 0 && d4 <= d3) return b;
  double vc = d1*d4 - d3*d2;
  if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab*(d1/(d1 - d3));
  V cp = p - c;
  double d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0 && d5 <= d6) return c;
  double vb = d5*d2 - d1*d6;
  if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac*(d2/(d2 - d6));
  double va = d3*d6 - d5*d4;
  if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return b + (c - b)*((d4 - d3)/((d4 - d3) + (d5 - d6)));
  double denom = 1.0 / (va + vb + vc);
  return a + ab*(vb*denom) + ac*(vc*denom);
}

// Closest points on segments [p0,p1] and [q0,q1].
static std::pair<V, V> closest_segments(V p0, V p1, V q0, V q1) {
  V d1 = p1 - p0, d2 = q1 - q0, r = p0 - q0;
  double a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r);
  double s = 0, t = 0;
  if (a <= 1e-12 && e <= 1e-12) return {p0, q0};
  if (a <= 1e-12) t = clamp(f / e, 0, 1);
  else {
    double c = dot(d1, r);
    if (e <= 1e-12) s = clamp(-c / a, 0, 1);
    else {
      double b = dot(d1, d2), denom = a*e - b*b;
      s = denom > 1e-12 ? clamp((b*f - c*e)/denom, 0, 1) : 0;
      t = (b*s + f) / e;
      if (t < 0) t = 0, s = clamp(-c / a, 0, 1);
      else if (t > 1) t = 1, s = clamp((b - c) / a, 0, 1);
    }
  }
  return {p0 + d1*s, q0 + d2*t};
}

static bool sphere_vs_body(V center, double rad, const Body& b, Contact& c) {
  if (b.shape == Shape::Sphere) {
    V delta = center - b.p;
    double d = length(delta);
    V n = d > 1e-9 ? delta * (1.0 / d) : V{0, 1, 0};
    double depth = rad + b.half.x - d;
    if (depth < 0) return false;
    c = {n, center - n * rad, depth};
    return true;
  }
  if (b.shape == Shape::Capsule) {
    V axis = b.q.rotate({0, 1, 0});
    double s = clamp(dot(center - b.p, axis), -b.half.y, b.half.y);
    V q = b.p + axis * s;
    V delta = center - q;
    double d = length(delta);
    V n = d > 1e-9 ? delta * (1.0 / d) : V{0, 1, 0};
    double depth = rad + b.half.x - d;
    if (depth < 0) return false;
    c = {n, center - n * rad, depth};
    return true;
  }
  if (b.shape == Shape::Box) {
    V nearest = b.p;
    Contact best;
    for (V e : basis) {
      V axis = b.q.rotate(e);
      double h = dot(b.half, e), x = dot(center - b.p, axis);
      nearest = nearest + axis * clamp(x, -h, h);
      if (h - std::abs(x) < best.depth) best = {axis * (x < 0 ? -1 : 1), {}, h - std::abs(x)};
    }
    V delta = center - nearest;
    double d = length(delta);
    if (d > 1e-9) c = {delta * (1.0 / d), center - delta * (rad / d), rad - d};
    else c = {best.n, center - best.n * rad, best.depth + rad};
    return c.depth >= 0;
  }
  // Sphere vs Convex: transform to convex local space.
  V lp = b.q.inv_rotate(center - b.p);
  bool inside = true;
  double max_signed = -1e30;
  V best_n{0, 1, 0};
  for (const HullFace& f : b.faces) {
    double sd = dot(f.n, lp - b.hull[f.a]);
    if (sd > 0) inside = false;
    if (sd > max_signed) max_signed = sd, best_n = f.n;
  }
  if (inside) {
    V wn = b.q.rotate(best_n);
    c = {wn, center - wn * rad, rad - max_signed};
    return c.depth >= 0;
  }
  double best_d2 = 1e30;
  V best_q;
  for (const HullFace& f : b.faces) {
    V q = closest_tri(lp, b.hull[f.a], b.hull[f.b], b.hull[f.c]);
    double d2 = dot(lp - q, lp - q);
    if (d2 < best_d2) best_d2 = d2, best_q = q;
  }
  double d = std::sqrt(best_d2);
  if (d > rad) return false;
  V wn = d > 1e-9 ? b.q.rotate((lp - best_q) * (1.0 / d)) : b.q.rotate(best_n);
  c = {wn, center - wn * rad, rad - d};
  return true;
}

static bool capsule_vs_body(const Body& a, const Body& b, Contact& c) {
  V axis = a.q.rotate({0, 1, 0});
  V p0 = a.p - axis * a.half.y, p1 = a.p + axis * a.half.y;
  if (b.shape == Shape::Capsule) {
    V baxis = b.q.rotate({0, 1, 0});
    auto [pa, pb] = closest_segments(p0, p1, b.p - baxis * b.half.y, b.p + baxis * b.half.y);
    V delta = pa - pb;
    double d = length(delta);
    V n = d > 1e-9 ? delta * (1.0 / d) : V{0, 1, 0};
    double depth = a.half.x + b.half.x - d;
    if (depth < 0) return false;
    c = {n, pa - n * a.half.x, depth};
    return true;
  }
  if (b.shape == Shape::Sphere) {
    double s = clamp(dot(b.p - a.p, axis), -a.half.y, a.half.y);
    return sphere_vs_body(a.p + axis * s, a.half.x, b, c);
  }
  // Capsule vs Box or Convex: sample segment and refine around deepest penetration.
  double best_s = 0, best_depth = -1e30;
  Contact best_c;
  for (int i = 0; i <= 8; ++i) {
    double s = -a.half.y + 2.0 * a.half.y * i / 8.0;
    Contact tc;
    if (sphere_vs_body(a.p + axis * s, a.half.x, b, tc) && tc.depth > best_depth)
      best_depth = tc.depth, best_s = s, best_c = tc;
  }
  if (best_depth < 0) return false;
  double step = a.half.y / 8.0;
  for (int it = 0; it < 4; ++it) {
    step *= .5;
    for (double ds : {-step, step}) {
      double s = clamp(best_s + ds, -a.half.y, a.half.y);
      Contact tc;
      if (sphere_vs_body(a.p + axis * s, a.half.x, b, tc) && tc.depth > best_depth)
        best_depth = tc.depth, best_s = s, best_c = tc;
    }
  }
  c = best_c;
  return true;
}

static bool convex_sat(const Body& a, const Body& b, Contact& c) {
  auto project = [](const Body& body, V axis, double& lo, double& hi) {
    if (body.shape == Shape::Convex) {
      V local = body.q.inv_rotate(axis);
      double base = dot(body.p, axis);
      lo = 1e30, hi = -1e30;
      for (const V& v : body.hull) {
        double p = base + dot(local, v);
        lo = std::min(lo, p), hi = std::max(hi, p);
      }
    } else {
      double mid = dot(body.p, axis), e = body.extent(axis);
      lo = mid - e, hi = mid + e;
    }
  };
  auto test = [&](V axis) {
    double l = length(axis);
    if (l < 1e-8) return true;
    axis = axis * (1.0 / l);
    double alo, ahi, blo, bhi;
    project(a, axis, alo, ahi);
    project(b, axis, blo, bhi);
    double gap = std::min(ahi, bhi) - std::max(alo, blo);
    if (gap < 0) return false;
    if (gap < c.depth) {
      double dir = (alo + ahi) < (blo + bhi) ? -1.0 : 1.0;
      c = {axis * dir, {}, gap};
    }
    return true;
  };
  if (a.shape == Shape::Convex) {
    for (const HullFace& f : a.faces)
      if (!test(a.q.rotate(f.n))) return false;
  } else {
    for (V e : basis)
      if (!test(a.q.rotate(e))) return false;
  }
  if (b.shape == Shape::Convex) {
    for (const HullFace& f : b.faces)
      if (!test(b.q.rotate(f.n))) return false;
  } else {
    for (V e : basis)
      if (!test(b.q.rotate(e))) return false;
  }
  // Support point on A in direction -c.n as contact point.
  V pt = a.p - c.n * a.extent(c.n * (-1));
  if (a.shape == Shape::Convex) {
    V local = a.q.inv_rotate(c.n * (-1));
    double best = -1e30;
    for (const V& v : a.hull) {
      double d = dot(local, v);
      if (d > best) best = d, pt = a.p + a.q.rotate(v);
    }
  }
  c.point = pt;
  return true;
}

Meetings::Blow resolve(Body& a, Body& b, V n, V point, double depth) {
  V u         = point-a.p, v = point-b.p;
  if (n.y > .7) a.footing = true;
  if (n.y < -.7) b.footing = true;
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
  if (speed >= 0) return {point,n,0,0};
  double bounce = speed < -.6 ? std::max(a.mat.bounce,b.mat.bounce) : 0;
  double normal = -(1+bounce)*speed/effective(n);
  apply(n*normal);
  V slip     = relative()-n*dot(relative(),n);
  double len = length(slip);
  if (len < 1e-9) return {point,n,normal,-speed};
  V tangent  = slip*(1/len);
  // What walks holds the ground by its own steps.
  double cap = a.upright || b.upright ? 0 : normal*std::sqrt(a.mat.friction*b.mat.friction);
  apply(tangent*(-std::min(cap,len/effective(tangent))));
  return {point,n,normal,-speed};
}

void collide(Body& a, Body& b, Meetings& meetings) {
  if (length(a.p-b.p) > a.boundRadius()+b.boundRadius()) return;
  if (a.shape != Shape::Sphere && b.shape == Shape::Sphere) return collide(b,a,meetings);
  if (a.shape != Shape::Sphere && a.shape != Shape::Capsule && b.shape == Shape::Capsule) return collide(b,a,meetings);
  Contact c;
  if (a.shape == Shape::Sphere) {
    if (!sphere_vs_body(a.p, a.half.x, b, c)) return;
  } else if (a.shape == Shape::Capsule) {
    if (!capsule_vs_body(a, b, c)) return;
  } else if (a.shape == Shape::Box && b.shape == Shape::Box) {
    if (!boxes(a,b,c)) return;
    V sum;
    int count = 0;
    edges(a,b,sum,count);
    edges(b,a,sum,count);
    c.point = count ? sum*(1.0/count) : (a.p+b.p)*.5;
  } else {
    if (!convex_sat(a, b, c)) return;
  }
  meetings.meet(a,b,resolve(a,b,c.n,c.point,c.depth));
}

#endif
}  // namespace tessera::physics
