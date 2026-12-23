#include "physics.hpp"

// Large floating bodies and the grid of water: how far each presses the water
// down, and the level it floats at.
namespace tessera::physics {
namespace {

// m2 that a body covers when seen from above, whichever way it is turned.
double seen_from_above(const Body& b) {
  if (b.shape == Shape::Sphere) return std::numbers::pi*b.half.x*b.half.x;
  if (b.shape == Shape::Capsule) {
    const double up = std::abs(b.q.rotate({0,1,0}).y);
    return std::numbers::pi*b.half.x*b.half.x+4*b.half.x*b.half.y*std::sqrt(std::max(0.,1-up*up));
  }
  if (b.shape == Shape::Convex) {
    double twice = 0;
    for (const HullFace& f : b.faces) twice += std::abs(b.q.rotate(cross(b.hull[f.b]-b.hull[f.a],b.hull[f.c]-b.hull[f.a])).y);
    return twice/4;
  }
  const auto [x,y,z] = b.half;
  return 4*(std::abs(b.q.rotate({1,0,0}).y)*y*z+std::abs(b.q.rotate({0,1,0}).y)*x*z+std::abs(b.q.rotate({0,0,1}).y)*x*y);
}

}  // namespace

double hull_share(const Body& b) {
  const double t = clamp((seen_from_above(b)-4)/4,0,1);
  return t*t*(3-2*t);
}

WaterSurface water_about(const Context& ctx, const Bodies& bodies) {
  const Channel* d = ctx.find("hydro.depth");
  Bounds part;
  for (const Body& b : bodies) {
    const double r = b.boundRadius()+6+length(b.velocity);
    part.add(b.p-V{r,r,r}), part.add(b.p+V{r,r,r});
  }
  if (!d || bodies.empty()) return {};
  return water_surface(ctx,&part);
}

bool clear_of(const WaterSurface& top, const Body& b) {
  return b.least().y > top.below(b.p.x,b.p.z,b.boundRadius()*1.5+4);
}

// A hull set on the water parts it over a second or two instead of at a blow.
bool settle(const Context& ctx, const WaterSurface& top, Bodies& bodies, double dt) {
  bool changed = false;
  for (Body& b : bodies) {
    if (b.pinned) continue;
    const Water w = water_under(ctx, top, b);
    const bool in = w.wet && b.least().y < w.level;
    const double next = clamp(b.afloat + (in ? dt / 2 : -dt), 0, 1);
    changed |= next != b.afloat, b.afloat = next;
  }
  return changed;
}

// What a wave leaves on a deck weighs on it until it has run off over the
// sides, as water does over a broad sill; it comes aboard no faster. While the sea still stands there it
// bears the hull up from below as well, and nothing is added.
void ship(const Context& ctx, Bodies& bodies, double dt) {
  const auto it = ctx.records.find("hydro.washes");
  for (Body& b : bodies) {
    const Json* wash = nullptr;
    if (it != ctx.records.end())
      for (const Json& w : it->second.items())
        if (w.integer("body", -1) == b.id) wash = &w;
    if (!wash && b.shipped <= 0) continue;
    const double now = wash ? wash->num("volume", 0) : 0, deck = std::max(1., seen_from_above(b)), rim = 4 * (b.half.x + b.half.z);
    const double left = b.shipped - 1.7 * std::pow(b.shipped / deck, 1.5) * rim * dt;
    if (wash && now >= left) {
      const V at = b.q.inv_rotate(V{wash->num("x", b.p.x) - b.p.x, 0, wash->num("z", b.p.z) - b.p.z});
      b.pool = {at.x, b.half.y, at.z};
    }
    const double in = wash ? 6.8 * wash->num("depth", 0) * std::sqrt(now) * dt : 0;  // over the four sides of where it stands
    b.shipped = std::max(left, std::min(now, left + in));
    if (b.shipped < .001 * deck || b.q.rotate({0, 1, 0}).y < .5) b.shipped = 0;  // a film, or tipped out
    b.aboard = std::max(0., b.shipped - now);
  }
}

// Lays the hulls on the water where they now float.
void press(Context& ctx, const WaterSurface& top, const Bodies& bodies) {
  const Channel *h = ctx.find("terrain.height"), *d = ctx.find("hydro.depth");
  const int n = ctx.n;
  std::vector<float> next;
  if (h && d)
    for (const Body& b : bodies) {
      if (b.afloat <= 0) continue;
      const Water w = water_under(ctx, top, b);
      const double share = hull_share(b);
      if (!w.wet || share <= 0) continue;
      const V lo = b.least(), hi = b.most();
      const Columns through(b);
      const int x0 = std::max(0, int(std::floor(lo.x))), x1 = std::min(n - 1, int(std::ceil(hi.x)));
      const int z0 = std::max(0, int(std::floor(lo.z))), z1 = std::min(n - 1, int(std::ceil(hi.z)));
      for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
          const size_t k = size_t(z) * n + x;
          const double level = w.level + w.gx * (x - b.p.x) + w.gz * (z - b.p.z), room = level - h->data[k] - .05;
          if (room <= 0) continue;
          double down = 0;
          for (int s = 0; s < 32; ++s) {  // spread evenly along both axes, so that a side crosses a cell little by little
            const int turned = (s & 1) << 4 | (s & 2) << 2 | (s & 4) | (s & 8) >> 2 | (s & 16) >> 4;
            double low, high;
            if (through.at(x + (s + .5) / 32 - .5, z + (turned + .5) / 32 - .5, low, high) && low < level && high > level) down += level - low;
          }
          down = std::min(down / 32 * b.afloat * share, room);
          if (down <= .001) continue;
          if (next.empty()) next.assign(size_t(n) * n * 2, 0.f);
          if (down > next[k * 2]) next[k * 2] = float(down), next[k * 2 + 1] = float(level);
        }
    }
  if (next.empty()) {
    if (ctx.channels.erase(hulls)) ctx.touch(hulls);
    return;
  }
  ctx.channel(hulls, 2).data = std::move(next);
  ctx.touch(hulls);
}

// The plane that lies closest to the water under a body, about its middle.
Water water_under(const Context& ctx, const WaterSurface& top, const Body& b) {
  Water w;
  const Channel* hull = ctx.find(hulls);
  const Channel *h = ctx.find("terrain.height"), *d = ctx.find("hydro.depth");
  const V at = b.p;
  w.ground = ctx.height(at.x, at.z);
  if (!h || !d) return w;
  const Channel* cur = ctx.find("hydro.current");
  if (cur && cur->comps != 2) cur = nullptr;
  const auto here = top.past(at.x, at.z);
  if (here.sheets) {  // enough for a puddle, where nothing around is wet
    w.level = here.y, w.depth = std::max(0., w.level - w.ground), w.wet = w.depth > 0;
    if (cur) w.flow = {cur->cell(ctx.index(at.x, at.z))[0], 0, cur->cell(ctx.index(at.x, at.z))[1]};
  }
  // What it floats on is a plane through the water along its sides. A hull
  // shoves that about, so for one it is taken from a band farther out, and so
  // is the stream.
  const double share = hull_share(b);
  V side = b.q.rotate({1, 0, 0}), along = b.q.rotate({0, 0, 1});
  side.y = along.y = 0;
  const double rx = b.half.x, rz = b.half.z;
  double sum = 0, xx = 0, xz = 0, zz = 0, xy = 0, zy = 0, mx = 0, mz = 0;
  int wet = 0;
  V flow;
  struct Spot { double x, z, y; } spots[96];
  for (int ring = 0; ring < 2; ++ring) {
    const double off = share * (2 + 1.5 * ring) + (1 - share) * std::max(-.4 * ring * std::min(rx, rz), .5 - std::min(rx, rz)), w0 = 2 * (rx + off), l0 = 2 * (rz + off), round = 2 * (w0 + l0);
    for (int i = 0; i < 48; ++i) {
      double t = round * (i + .5 * ring) / 48, u, v;
      if (t < w0) u = t - w0 / 2, v = -l0 / 2;
      else if ((t -= w0) < l0) u = w0 / 2, v = t - l0 / 2;
      else if ((t -= l0) < w0) u = w0 / 2 - t, v = l0 / 2;
      else u = -w0 / 2, v = l0 / 2 - (t - w0);
      const V o = side * u + along * v;
      const double x = at.x + o.x, z = at.z + o.z;
      const bool on_map = x >= 0 && z >= 0 && x <= ctx.n - 1 && z <= ctx.n - 1;
      const size_t k = size_t(ctx.index(x, z));
      if (d->data[k] <= .02f || (on_map && share >= 1 && hull && hull->data[k * 2] > 0)) continue;  // under a smaller body the surface goes on
      const auto there = top.past(x, z);
      if (!there.sheets) continue;
      const double y = there.y;
      spots[wet++] = {o.x, o.z, y}, sum += y, mx += o.x, mz += o.z;
      if (cur) flow = flow + V{cur->cell(int(k))[0], 0, cur->cell(int(k))[1]};
    }
  }
  if (wet < 3) return w;
  if (cur) w.flow = flow * (1. / wet);
  sum /= wet, mx /= wet, mz /= wet;
  for (int i = 0; i < wet; ++i) {
    const double x = spots[i].x - mx, z = spots[i].z - mz, y = spots[i].y - sum;
    xx += x * x, xz += x * z, zz += z * z, xy += x * y, zy += z * y;
  }
  const double det = xx * zz - xz * xz;
  if (det > 1e-4 * (xx + zz) * (xx + zz)) w.gx = clamp((xy * zz - zy * xz) / det, -.8, .8), w.gz = clamp((zy * xx - xy * xz) / det, -.8, .8);
  w.level = sum - w.gx * mx - w.gz * mz, w.depth = std::max(0., w.level - w.ground), w.wet = true;
  return w;
}

}  // namespace tessera::physics
