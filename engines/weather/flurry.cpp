// Snow in the air: falling flakes and what blows along the ground.
#include "flurry.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::weather {
namespace {

bool on_map(const Context& ctx, double x, double z) { return x >= 0 && z >= 0 && x <= ctx.n - 1 && z <= ctx.n - 1; }
double wrap(double v, double span) { return v - std::floor(v / span) * span; }

// How wide a pixel is, radians: that of a usual picture unless the asker tells.
double pixel_of(const Scene& scene) { return scene.pixel > 0 ? scene.pixel : .0013; }

// Something this small in the air takes light from all sides.
void lit_all_round(Mesh& m) {
  for (size_t i = 0; i < m.normals.size(); ++i) m.normals[i] = i % 3 == 1;
}

// A flat clump of crystals with a ragged edge, one metre in radius, seen from
// both sides.
Mesh plate(const char* name) {
  MeshBuilder b;
  const double white[3] = {.92, .94, 1};
  constexpr int kRim = 12;
  b.vertex(0, 0, 0, white);
  for (int k = 0; k < kRim; ++k) {
    const double a = 2 * M_PI * k / kRim, r = 1 - .16 * std::sin(6 * a + 1.571) - .11 * std::sin(11 * a);
    b.vertex(r * std::cos(a), r * std::sin(a), 0, white);
  }
  for (uint32_t k = 0; k < kRim; ++k) b.m.indices.insert(b.m.indices.end(), {0, 1 + k, 1 + (k + 1) % kRim});
  Mesh m = b.done(name);
  m.double_sided = m.thin = true, m.casts_shadow = false;
  lit_all_round(m);
  return m;
}

// Slow swirls that carry neighbours together.
V3 swirl(V3 p, double t) {
  return {swells(p.z * .9 + t * .23, p.y * .9 + 7), .6 * swells(p.x * .8 + t * .19, p.z * .8 + 31), swells(p.x * .9 + t * .21, p.y * .9 + 57)};
}

// The floor of the wind: it follows the snow up a slope and flies on past the top.
double wind_floor(const Context& ctx, const Flurry& f, double x, double z) {
  double y = ctx.height(x, z) + drift_at(ctx, x, z);
  for (int i = 1; i <= 4; ++i) {
    const double back = .5 * i * i, u = x - f.way_x * back, v = z - f.way_z * back;
    if (on_map(ctx, u, v)) y = std::max(y, ctx.height(u, v) + drift_at(ctx, u, v) - back * .19 - .01);
  }
  return y;
}

}  // namespace

double lifts(double speed) { return eased((speed - 4) / 8); }

double ribbon(const Flurry& f, double x, double z) {
  const double along = x * f.way_x + z * f.way_z, across = z * f.way_x - x * f.way_z, gone = f.gone_x * f.way_x + f.gone_z * f.way_z;
  const double bend = .55 * swells((along - gone) * .22, across * .3) + .34 * swells((along - gone * .9) * .55, across * .5 + 30) + .15 * swells((along - gone * 1.1) * 1.3, across * .9 + 9);
  const double lanes = swells((along - gone) * .15, (across + bend) * 2.1) + .55 * swells((along - gone * 1.15) * .42, (across + bend) * 5.6 + 20);
  return eased(lanes / .66);
}

void flakes(const Context& ctx, const Flurry& f, const std::function<double(double, double)>& top, const std::function<double(double, double, double)>& share, Scene& scene) {
  if (f.hard <= .02 || !scene.wants("snowflake")) return;
  scene.add(plate("snowflake"));
  auto& list = scene.instances["snowflake"];
  const int n = ctx.n;
  const V3 way{f.way_x, 0, f.way_z};
  // Without an eye they are spread over the map; else over three boxes about
  // it, each wider and sparser than the last.
  const int count = scene.has_eye ? 24000 : int(std::min(2400.0, n * n * .08));
  const double middle = (n - 1) / 2.0, tall = 26;
  const V3 eye = scene.has_eye ? V3{scene.eye[0], scene.eye[1], scene.eye[2]} : V3{middle, 0, middle};
  for (int i = 0; i < count; ++i) {
    uint32_t dice = stir(f.seed + uint32_t(i) * 2654435761u);
    const double pick = draw_from(dice), wide = !scene.has_eye ? n - 1.0 : pick < .055 ? 2.6 : pick < .3 ? 8 : 26;
    const V3 box = scene.has_eye ? V3{wide, wide * .8, wide} : V3{wide, tall, wide};
    const V3 home{draw_from(dice) * box.x, draw_from(dice) * box.y, draw_from(dice) * box.z};
    const double luck = draw_from(dice), size = .0014 + .0048 * std::pow(draw_from(dice), 3), chance = draw_from(dice);
    const double fall = .55 + .8 * luck * luck + size * 60, sail = .62 - .25 * luck;  // big ones fall faster, light ones go further
    const double beat = 1.3 + 2.4 * draw_from(dice), start = 2 * M_PI * draw_from(dice), reach = .018 + .05 * draw_from(dice), shine = draw_from(dice);
    const V3 moved{f.gone_x * sail + reach * std::sin(f.clock * beat + start), -fall * f.clock + .3 * reach * std::sin(2 * f.clock * beat + start),
                   f.gone_z * sail + reach * std::cos(.83 * f.clock * beat + 2 * start)};
    V3 p;
    if (scene.has_eye) {
      const V3 corner = eye - V3{box.x * .5, box.y * .42, box.z * .5}, q = home + moved - corner;
      p = corner + V3{wrap(q.x, box.x), wrap(q.y, box.y), wrap(q.z, box.z)};
      p = p + swirl(p * .55, f.clock) * .16;
    } else {
      p = {wrap(home.x + moved.x, box.x), 0, wrap(home.z + moved.z, box.z)};
      p.y = ctx.height(p.x, p.z) + wrap(home.y + moved.y, box.y);
    }
    if (!on_map(ctx, p.x, p.z) || chance > share(p.x, p.y, p.z) || p.y < top(p.x, p.z)) continue;
    double radius = scene.has_eye ? size : .02 + 6 * size;
    if (scene.has_eye) {
      const double far = len(p - eye);
      if (far < .55 || (wide > 3 && far < wide * .12) || far > wide * .52) continue;
      radius = std::max(radius, 1.1 * pixel_of(scene) * far) * eased((far - .55) / .5) * eased((wide * .52 - far) / (wide * .12));
    }
    // It is flat: as it turns it is seen wide, then almost not at all.
    const double turned = std::fabs(std::sin(f.clock * (1.5 + 4 * luck) + start));
    Instance in;
    in.x = float(p.x), in.y = float(p.y), in.z = float(p.z), in.sx = float(radius * (.25 + .75 * turned)), in.sy = in.sz = float(radius);
    in.yaw = float(scene.has_eye ? std::atan2(eye.x - p.x, eye.z - p.z) : start + f.clock * (.4 + luck));
    if (scene.has_eye) in.pitch = float(clamp(std::atan2(eye.y - p.y, std::hypot(eye.x - p.x, eye.z - p.z)), -1, 1));
    // Now and then a flat face throws the light straight back.
    const double flash = shine < .6 ? 0 : 2 * std::pow(turned, 30);
    in.r = in.g = in.b = float(1 + flash);
    list.push_back(in);
  }
}

void spindrift(const Context& ctx, const Flurry& f, Scene& scene) {
  const double most = lifts(f.speed) * f.loose;
  if (most <= .02) return;
  const double wide = std::min(scene.has_eye ? 24. : 64., ctx.n - 1.0), middle = (ctx.n - 1) / 2.0;
  const double mx = clamp(scene.has_eye ? scene.eye[0] : middle, wide / 2, ctx.n - 1 - wide / 2), mz = clamp(scene.has_eye ? scene.eye[2] : middle, wide / 2, ctx.n - 1 - wide / 2);
  const V3 eye{scene.eye[0], scene.eye[1], scene.eye[2]};
  const double x0 = mx - wide / 2, z0 = mz - wide / 2, near = .35 * f.speed;  // m/s close to the ground
  if (scene.wants("weather.spindrift")) {
    // A grain is seen as the short line it draws while the eye rests on it.
    MeshBuilder b;
    const double white[3] = {.92, .94, 1};
    for (int k = 0; k < 2; ++k) {
      const double u = k ? 0 : .5, v = k ? .5 : 0;
      b.vertex(-u, -v, -.5, white), b.vertex(u, v, -.5, white), b.vertex(u, v, .5, white), b.vertex(-u, -v, .5, white);
      const uint32_t at = uint32_t(k * 4);
      b.m.indices.insert(b.m.indices.end(), {at, at + 1, at + 2, at, at + 2, at + 3});
    }
    Mesh m = b.done("weather.spindrift");
    m.double_sided = m.thin = true, m.casts_shadow = false;
    lit_all_round(m);
    scene.add(std::move(m));
    auto& list = scene.instances["weather.spindrift"];
    for (int i = 0; i < 7000; ++i) {
      uint32_t dice = stir(f.seed + 4242u + uint32_t(i) * 2654435761u);
      const double hx = draw_from(dice) * wide, hz = draw_from(dice) * wide, luck = draw_from(dice), low = -std::log(1 - .94 * draw_from(dice)), chance = draw_from(dice), start = 2 * M_PI * draw_from(dice);
      const double pace = .35 * (1 + .5 * luck);
      const double x = x0 + wrap(hx + f.gone_x * pace - x0, wide), z = z0 + wrap(hz + f.gone_z * pace - z0, wide);
      if (chance > most * ribbon(f, x, z) || snow_at(ctx, x, z) < .02) continue;
      const double hop = std::fabs(std::sin(f.clock * (5 + 7 * luck) + start));
      const V3 p{x, wind_floor(ctx, f, x, z) + .004 + low * (.014 + .011 * near) * (.35 + hop), z};
      const double far = scene.has_eye ? len(p - eye) : 0, edge = 2 * std::max(std::fabs(x - mx), std::fabs(z - mz)) / wide;
      if (scene.has_eye && far < .4) continue;
      Instance in;
      in.x = float(p.x), in.y = float(p.y), in.z = float(p.z), in.yaw = float(std::atan2(f.way_x, f.way_z));
      in.sx = in.sy = float((scene.has_eye ? std::max(.0013, .6 * pixel_of(scene) * far) : .01) * eased((1 - edge) / .25)), in.sz = float(.02 * near * (1 + .5 * luck));
      if (in.sx > 0) list.push_back(in);
    }
  }
  if (!scene.wants("weather.blown")) return;
  // The dust between the grains, thin and low.
  Volume v;
  v.name = "weather.blown", v.albedo = .97f, v.cell = float(wide / 56), v.n[0] = v.n[2] = 56;
  double lo = 1e9, hi = -1e9;
  std::vector<double> ground(56 * 56), thick(56 * 56);
  const double deep = .1 + .035 * near;  // metres over which it thins out upwards
  for (int z = 0; z < 56; ++z)
    for (int x = 0; x < 56; ++x) {
      const double px = x0 + (x + .5) * v.cell, pz = z0 + (z + .5) * v.cell;
      const size_t k = size_t(z * 56 + x);
      ground[k] = wind_floor(ctx, f, px, pz);
      const double r = ribbon(f, px, pz), edge = 2 * std::max(std::fabs(px - mx), std::fabs(pz - mz)) / wide;
      thick[k] = snow_at(ctx, px, pz) < .02 ? 0 : .5 * most * r * r * eased((1 - edge) / .3);
      lo = std::min(lo, ground[k]), hi = std::max(hi, ground[k]);
    }
  const double up = std::max(.06, (hi - lo + 4 * deep) / 71);
  v.n[1] = std::clamp(int(std::ceil((hi - lo + 4 * deep) / v.cell)), 2, 72);
  if (up > v.cell) return;  // too steep a place for one box
  v.at[0] = float(x0), v.at[1] = float(lo), v.at[2] = float(z0);
  v.cells.assign(size_t(56 * 56) * size_t(v.n[1]) * 3, 0);
  for (int z = 0; z < 56; ++z)
    for (int y = 0; y < v.n[1]; ++y)
      for (int x = 0; x < 56; ++x) {
        const size_t k = size_t(z * 56 + x);
        // The mean over the cell, as the layer may be thinner than one.
        const double a = std::max(0., lo + y * v.cell - ground[k]), b = lo + (y + 1) * v.cell - ground[k];
        if (b > 0) v.cells[(size_t(z * v.n[1] + y) * 56 + size_t(x)) * 3] = float(thick[k] * deep * (std::exp(-a / deep) - std::exp(-b / deep)) / v.cell);
      }
  scene.volumes.push_back(std::move(v));
}

}  // namespace tessera::weather
