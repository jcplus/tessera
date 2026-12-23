// Rays through a small world with some of everything, each compared with a
// search through every triangle and every shape.
#include <chrono>
#include <cmath>
#include <cstdio>

#include "query.hpp"

using namespace tessera;

int main() {
  Host host("world", Json::parse(R"({"size":97,"seed":3})"));
  auto call = [&](const char* op, const char* args) { return host.call(op, Json::parse(args)); };
  auto& ctx = host.context();
  auto& h = ctx.channel("terrain.height").data;
  for (int k = 0; k < 97 * 97; ++k) {
    const double x = k % 97, z = k / 97;
    h[size_t(k)] = float(z < 45 ? -5 + 1.2 * std::sin(x * .31) * std::cos(z * .27) : 1.5 + .06 * (z - 45) + 1.5 * std::sin(x * .13) * std::sin(z * .11));
  }
  call("weather.set", R"({"wind_speed":14,"wind_dir":1})");
  call("hydro.edge", R"({"side":"north","kind":"sea","level":0})");
  call("hydro.fill", R"({"x":40,"z":5,"level":0})");
  call("hydro.swell", R"({"height":3,"period":6})");
  call("settlement.place", R"({"mode":"single","type":"house","x":30,"z":72})");
  call("settlement.place", R"({"mode":"single","type":"office","x":62,"z":74,"shape":"L","width":16,"depth":14})");
  call("stone.scatter", R"({"circle":{"x":48,"z":60,"r":30},"count":60,"size":[0.5,2]})");
  call("people.spawn", R"({"x":45,"z":80,"count":12})");
  call("fauna.spawn", R"({"kind":"sheep","x":75,"z":60,"count":8})");
  call("physics.add", R"({"shape":"convex","points":[[-2.7,-1.3,-9],[2.7,-1.3,-9],[-2.7,1.3,-9],[2.7,1.3,-9],[0,-1.3,9],[0,1.3,9]],"density":300,"position":[40,0,20]})");
  for (int i = 0; i < 25; ++i) {
    static const char* shapes[] = {"box", "sphere", "capsule"};
    Json a = Json::object();
    a["shape"] = shapes[i % 3], a["position"] = Json::list<double>({10. + 3 * i, 6. + i % 4, 8. + (i * 17) % 80});
    call("physics.add", a.dump().c_str());
  }
  for (int i = 0; i < 260; ++i) host.tick(.05);
  call("hydro.surface", "{}");
  call("flight.add", R"({"x":60,"z":40,"y":18,"yaw":70})");

  Query q;
  q.bring(ctx, 1);
  const WaterSurface water = water_surface(ctx);
  size_t kinds[Query::kKinds] = {}, missed = 0;
  int wrong = 0;
  Rng rng(11);
  const auto& things = q.things();
  constexpr int kRays = 10000;
  double spent = 0;
  for (int i = 0; i < kRays; ++i) {
    const V3 from{rng() * 100 - 2, i % 3 ? -1 + rng() * 9 : 20 + rng() * 30, rng() * 100 - 2};
    const double yaw = rng() * 2 * M_PI, up = i % 3 ? (rng() - .5) * .5 : -.2 - rng();
    const V3 way{std::cos(yaw), up, std::sin(yaw)};
    const double far = i % 5 ? 1e4 : 5 + rng() * 40;
    const unsigned of = i % 4 ? (1u << Query::kKinds) - 1 : 1u << (i / 4 % Query::kKinds);
    const auto start = std::chrono::steady_clock::now();
    const Query::Hit hit = q.ray(from, way, far, of, {});
    spent += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const Ray r(from, way);
    double best = INFINITY;
    int kind = -1;
    auto take = [&](double t, int k) {
      if (t <= far && t < best) best = t, kind = k;
    };
    if (of & 1)
      for (int z = 0; z < 96; ++z)
        for (int x = 0; x < 96; ++x) {
          auto p = [&](int a, int b) { return V3{double(a), h[size_t(b) * 97 + a], double(b)}; };
          take(r.triangle(p(x, z), p(x, z + 1), p(x + 1, z)), Query::kGround);
          take(r.triangle(p(x + 1, z), p(x, z + 1), p(x + 1, z + 1)), Query::kGround);
        }
    if (of & 2)
      for (int z = 0; z < 96; ++z)
        for (int x = 0; x < 96; ++x) {
          const int on = water.sheet.drawn[size_t(z) * 96 + x];
          const V3 a = water.sheet.point(x, z), b = water.sheet.point(x + 1, z), c = water.sheet.point(x, z + 1), d = water.sheet.point(x + 1, z + 1);
          for (double t : {on & 1 ? r.triangle(a, b, c) : INFINITY, on & 2 ? r.triangle(b, c, d) : INFINITY})
            if (std::isfinite(t) && r.at(t).y > ctx.height(r.at(t).x, r.at(t).z)) take(t, Query::kWater);
        }
    for (const auto& t : things)
      if (of >> t.kind & 1) take(ray(t.solid, r.from, r.way), t.kind);
    if (kind < 0) ++missed;
    else ++kinds[kind];
    const bool same = kind < 0 ? hit.kind < 0 : hit.kind >= 0 && std::fabs(hit.distance - best) < 1e-6 && std::fabs(len(hit.normal) - 1) < 1e-6 && dot(hit.normal, r.way) <= 1e-9;
    if (!same && wrong++ < 5)
      std::printf("ray %d from (%g %g %g): %d at %g, by trying all %d at %g, normal %g along\n", i, from.x, from.y, from.z, hit.kind, hit.distance, kind, best, dot(hit.normal, r.way));
  }
  std::printf("%d rays, %d wrong, %zu met nothing, %.2f us each\n", kRays, wrong, missed, spent / kRays * 1e6);
  // What floats is given the water around it only: it must be the same water.
  double apart = 0;
  int wet = 0;
  for (int i = 0; i < 100; ++i) {
    const V3 lo{4 + rng() * 70, -4, rng() * 40}, hi = lo + V3{2 + rng() * 16, 9, 2 + rng() * 16};
    const Bounds part{lo, hi};
    const WaterSurface near = water_surface(ctx, &part);
    for (int k = 0; k < 100; ++k) {
      const double x = lo.x + rng() * (hi.x - lo.x), z = lo.z + rng() * (hi.z - lo.z);
      const auto a = near.at(x, z), b = water.at(x, z);
      if (a.sheets != b.sheets) apart = 9;
      else if (b.sheets) ++wet, apart = std::max(apart, std::fabs(a.y - b.y));
    }
  }
  std::printf("water around a body against all of it: %g m apart at most, %d places\n", apart, wet);
  wrong += apart > 1e-3 || wet < 1000;
  bool all = true;
  for (int k = 0; k < Query::kKinds; ++k) std::printf("%s %zu\n", Query::kNames[k], kinds[k]), all &= kinds[k] > 0;
  return wrong || !all;
}
