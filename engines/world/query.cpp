#include "query.hpp"

#include <algorithm>
#include <cmath>

namespace tessera {
namespace {

constexpr size_t kMost = 100000;  // rays or points in one call

V3 vec(const Json& j, size_t at = 0) {
  if (!j.is_array() || j.size() < at + 3) throw Error("expected [x,y,z]");
  V3 v;
  double* to[3] = {&v.x, &v.y, &v.z};
  for (size_t i = 0; i < 3; ++i) {
    if (!j[at + i].is_number() || !(std::fabs(j[at + i].number()) <= 1e9)) throw Error("expected numbers within 1e9");
    *to[i] = j[at + i].number();
  }
  return v;
}

const Json* record(const Context& ctx, const char* name) {
  auto it = ctx.records.find(name);
  return it == ctx.records.end() ? nullptr : &it->second;
}

}  // namespace

const char* const Query::kNames[kKinds] = {"ground", "water", "building", "stone", "body", "person", "animal", "aircraft"};

void Query::bring(const Context& ctx, uint64_t version) {
  if (version == version_) return;
  version_ = version;
  const Channel* h = ctx.find("terrain.height");
  if (!h) ground_ = Sheet();
  else if (ground_.nx != ctx.n || ground_.y != h->data) {
    ground_.nx = ground_.nz = ctx.n, ground_.y = h->data;
    ground_.build();
  }
  water_ = water_surface(ctx);
  walls_ = footprints(ctx);
  things_.clear();
  for (const Obstacle& o : buildings(ctx)) things_.push_back({o.solid, kBuilding, o.id});
  for (const Obstacle& o : boulders(ctx)) things_.push_back({o.solid, kStone, o.id});
  if (const Json* all = record(ctx, "physics.bodies"))
    for (const Json& b : all->items()) things_.push_back({solid_of(b), kBody, b.integer("id", 0)});
  for (Living& a : persons(ctx)) things_.push_back({std::move(a.solid), kPerson, a.id});
  for (Living& a : animals(ctx)) things_.push_back({std::move(a.solid), kAnimal, a.id});
  for (Living& a : aircraft(ctx)) things_.push_back({std::move(a.solid), kAircraft, a.id});
  std::vector<Bounds> bounds;
  for (const Thing& t : things_) bounds.push_back({t.solid.least(), t.solid.most()});
  tree_.build(bounds);
}

Query::Hit Query::ray(V3 origin, V3 direction, double far, unsigned kinds, const std::vector<int>& skip) const {
  const Ray r(origin, direction);
  Hit out;
  double best = far;
  V3 n;
  auto take = [&](double t, int kind, int id) {
    if (!(t <= best)) return;
    best = t, out.distance = t, out.kind = kind, out.id = id, out.normal = n;
  };
  if (kinds & ~3u) {
    int which;
    V3 face;
    const double t = tree_.ray(r, best, which, [&](int i) {
      const Thing& t = things_[size_t(i)];
      if (!(kinds >> t.kind & 1) || (t.kind == kBody && std::find(skip.begin(), skip.end(), t.id) != skip.end())) return double(INFINITY);
      return tessera::ray(t.solid, r.from, r.way);
    });
    if (which >= 0) tessera::ray(things_[size_t(which)].solid, r.from, r.way, &n), take(t, things_[size_t(which)].kind, things_[size_t(which)].id);
  }
  if (kinds & 1u << kGround) take(ground_.ray(r, best, &n), kGround, -1);
  if (kinds & 1u << kWater) take(water_.ray(r, best, &n), kWater, -1);
  out.point = r.at(std::max(out.distance, 0.));
  return out;
}

Json Query::raycast(const Json& a) const {
  unsigned kinds = 0;
  for (const Json& k : a.get("of").items()) {
    int at = 0;
    while (at < kKinds && k.string() != kNames[at]) ++at;
    if (at == kKinds) throw Error("no kind '" + k.string() + "' to look for");
    kinds |= 1u << at;
  }
  if (!a.has("of")) kinds = (1u << kKinds) - 1;
  std::vector<int> skip;
  for (const Json& id : a.get("ignore").items()) skip.push_back(int(id.number()));
  const double far = a.num("max_distance", 10000);
  if (!(far > 0)) throw Error("max_distance must be above 0");
  auto cast = [&](V3 from, V3 way) {
    if (!(len(way) > 1e-12)) throw Error("a ray needs a direction");
    return ray(from, way, far, kinds, skip);
  };
  Json out = Json::object();
  if (a.has("rays")) {
    const auto& rays = a.get("rays").items();
    if (rays.size() > kMost) throw Error("at most " + std::to_string(kMost) + " rays");
    Json hits = Json::array();
    hits.reserve(rays.size());
    for (const Json& r : rays) {
      const Hit h = cast(vec(r), vec(r, 3));
      Json row = Json::array();
      row.reserve(h.kind >= 0 ? 9 : 3);
      row.push(h.kind), row.push(h.id), row.push(h.distance);
      if (h.kind >= 0)
        for (double v : {h.point.x, h.point.y, h.point.z, h.normal.x, h.normal.y, h.normal.z}) row.push(v);
      hits.push(std::move(row));
    }
    out["hits"] = std::move(hits);
    out["kinds"] = Json::list(std::vector<std::string>(kNames, kNames + kKinds));
    return out;
  }
  const Hit h = cast(vec(a.get("origin")), vec(a.get("direction")));
  out["hit"] = h.kind >= 0;
  if (h.kind < 0) return out;
  out["kind"] = kNames[h.kind];
  if (h.id >= 0) out["id"] = h.id;
  out["distance"] = h.distance;
  out["point"] = Json::list<double>({h.point.x, h.point.y, h.point.z});
  out["normal"] = Json::list<double>({h.normal.x, h.normal.y, h.normal.z});
  return out;
}

Json Query::sample(const Context& ctx, const Json& a) const {
  const auto& points = a.get("points").items();
  if (points.size() > kMost) throw Error("at most " + std::to_string(kMost) + " points");
  const Channel *flow = ctx.find("hydro.current"), *wind = ctx.find("weather.wind");
  if (flow && flow->comps != 2) flow = nullptr;
  if (wind && wind->comps != 2) wind = nullptr;
  const Json* weather = record(ctx, "weather.state");
  const Gusts gusts(weather ? *weather : Json());
  double even[2] = {0, 0};
  if (weather && weather->get("wind").size() == 2) even[0] = weather->get("wind")[0].number(), even[1] = weather->get("wind")[1].number();
  Json rows = Json::array();
  rows.reserve(points.size());
  for (const Json& p : points) {
    if (!p.is_array() || p.size() != 2 || !p[0].is_number() || !p[1].is_number()) throw Error("expected points as [x,z]");
    const double x = p[0].number(), z = p[1].number(), ground = ctx.height(x, z);
    const auto top = water_.at(x, z);
    const int k = ctx.index(x, z);
    const double gust = gusts.wind(x, z);
    Json row = Json::array();
    row.reserve(9);
    row.push(ground), row.push(top.sheets ? Json(top.y) : Json()), row.push(top.sheets ? top.y - ground : 0.);
    for (int c = 0; c < 2; ++c) row.push(flow && top.sheets ? double(flow->cell(k)[c]) : 0.);
    for (int c = 0; c < 2; ++c) row.push((wind ? double(wind->cell(k)[c]) : even[c]) * gust);
    row.push(indoors(walls_, x, z)), row.push(top.sheets > 1 ? 1 : 0);
    rows.push(std::move(row));
  }
  Json out = Json::object();
  out["points"] = std::move(rows);
  out["holds"] = Json::list(std::vector<std::string>{"height of the ground, m", "height of the water, m, null where dry", "depth of the water, m", "stream along x, m/s", "stream along z, m/s",
                                                     "wind along x, m/s", "wind along z, m/s", "building it lies in, index in settlement.sites, or -1", "1 under a crest that hangs over"});
  return out;
}

}  // namespace tessera
