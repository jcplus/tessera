// The cover is a field over the surface itself: patches by noise in space,
// denser in creases, on level and shaded parts, thinner under overhangs. More
// cover lets the patches grow out from the best places.
#include "tessera/plant/moss.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "tessera/kernel/crew.hpp"
#include "tessera/kernel/stage.hpp"

namespace tessera::plant {
namespace {

struct Profile {
  uint32_t low, high, dry;
  double height, thirst;     // m; damp below which it dries
  double shoot, stout, pitch;  // length and width of a shoot, m; how much it stands up
};
const Profile kProfiles[] = {{0x214618, 0xacc948, 0x8c7139, .042, .44, .011, .0035, .9},   // cushion moss
                             {0x1c4020, 0x7aa53a, 0x977044, .023, .39, .026, .005, .35},   // feather moss
                             {0x1a3a18, 0x8ebe3b, 0xb78036, .022, .43, .017, .006, .8},    // star moss
                             {0x737e72, 0xd4d8c6, 0xbfb8a4, .0032, .09, 0, 0, 0},          // silver lichen
                             {0x9d5616, 0xf5bd29, 0xc38932, .0037, .11, 0, 0, 0},          // golden lichen
                             {0x556950, 0xc2ceb0, 0xbfb491, .017, .19, .022, .0035, .7}};  // reindeer lichen
constexpr double kFinest = .03, kFine = .01, kPlain = .2;  // m between points: the least, per metre from the eye, without an eye
constexpr double kShoots = 2.6, kPerArea = 7000;            // metres from the eye with shoots; shoots to a square metre
constexpr size_t kMost = 400000;                            // corners

double ramp(double v, double from, double to) { return eased((v - from) / (to - from)); }

struct Point {
  V3 at, out;  // `out` is the way it grows, the same for all that share the place
  float normal[3], color[3], film, material[4];
  double room, hold, any;  // own room; the least and the most of all that share the place
  double crease = 0, open = 1;
  double amount = 0;
  int kind = 0;
};

struct Place {
  float x, y, z;
  bool operator==(const Place& o) const { return x == o.x && y == o.y && z == o.z; }
};
struct PlaceHash {
  size_t operator()(const Place& p) const { return size_t(mark_of(&p, sizeof p)); }
};
Place place_of(V3 p) { return {float(p.x) + 0.f, float(p.y) + 0.f, float(p.z) + 0.f}; }

MossCell cell_at(const Channel& moss, V3 p) {
  const int n = moss.n, i = std::clamp(int(p.x), 0, n - 2), j = std::clamp(int(p.z), 0, n - 2);
  const double u = clamp(p.x - i, 0, 1), v = clamp(p.z - j, 0, 1), w[4] = {(1 - u) * (1 - v), u * (1 - v), (1 - u) * v, u * v};
  float sum[kMossComps] = {};
  int best = -1;
  for (int c = 0; c < 4; ++c) {
    const float* f = moss.cell((j + (c >> 1)) * n + i + (c & 1));
    for (int q = 0; q < kMossComps; ++q) sum[q] += float(w[c]) * f[q];
    if (f[0] > 0 && (best < 0 || w[c] > w[best])) best = c;
  }
  if (best >= 0) sum[1] = moss.cell((j + (best >> 1)) * n + i + (best & 1))[1];
  return {sum[0], sum[1], sum[2], sum[3], sum[4], sum[5]};
}

void settle(Point& p, const Channel& moss, V3 shift, double color[3], double& rise, double& lush) {
  p.amount = 0, rise = 0;
  const MossCell c = cell_at(moss, p.at);
  if (c.cover <= 0 || p.any <= 0) return;
  auto sample = [&](int id, double f) { return noise3(p.at * f + shift + V3{id * 7.31, id * 3.17, id * 5.73}); };
  const double up = p.out.y, group = sample(1, 2.4), drift = sample(2, 5.6), fleck = sample(3, 13.2), domes = sample(4, 9.3), tips = sample(5, 21.9);
  const double shade = clamp(c.shade + .3 * (p.out.x * c.away_x + p.out.z * c.away_z) + .4 * p.crease - .15 * up + .3 * (sample(6, 2.2) - .5), 0, 1);
  const double damp = clamp(c.damp + .46 * p.crease + .4 * (sample(7, 2.9) - .5) + .3 * (shade - .5), 0, 1);
  const double potential = std::sqrt(clamp((.3 + .39 * up + .37 * group + .49 * p.crease) * 1.32, 0, 1));
  const double under = ramp(-up - .645 * p.crease, .178, .948);
  const double mask = clamp(.495 - .352 * under + .9 * (group - .5) + .48 * (drift - .5) + .317 * (fleck - .5) + .215 * up + .338 * p.crease + .188 * (damp - .5), 0, 1);
  int kind = int(c.kind + .5f) - 1;
  if (kind < 0) {  // each to its own: crusts where it is dry and open
    const double a = .8 * sample(8, 1.3) + .2 * sample(9, 7), b = .7 * sample(10, 2.1) + .3 * sample(11, 9);
    const double crust = b - .5 * (damp - .5) - .1 * up - .15 * (shade - .5);
    kind = crust > .66 ? (a > .62 ? 4 : 3) : crust > .62 && a < .5 ? 5 : a > .58 ? 1 : a < .4 ? 2 : 0;
  }
  const Profile& f = kProfiles[size_t(std::min(kind, 5))];
  const bool crust = kind == 3 || kind == 4;
  const double habitat = (.27 * (damp - .47) + .4 * (shade - .5)) * (crust ? -.5 : 1);
  const double much = c.cover * p.open, cover = much >= 1 ? 1 : ramp(mask + habitat + much + .16 * (tips - .5), .94, 1.18);
  const double lives = crust ? 1 : ramp(damp, f.thirst * .41, f.thirst + .12);
  p.kind = kind, p.amount = std::min(cover, .05 + .95 * ramp(mask + .19 * (shade - .5) + .16 * (damp - .5), .21, .62)) * potential * (.25 + .75 * lives);
  const double pillow = clamp(.07 + .754 * domes + .293 * tips - .106 * fleck, 0, 1), tone = clamp(.06 + .48 * drift + .217 * fleck + .339 * tips, 0, 1);
  rise = f.height * ramp(p.amount, .06, .55) * (.3 + .9 * pillow) * p.hold;
  lush = ramp(damp, f.thirst * .6, f.thirst + .15);
  double low[3], high[3], dry[3];
  MeshBuilder::rgb(f.low, 1, low), MeshBuilder::rgb(f.high, 1, high), MeshBuilder::rgb(f.dry, 1, dry);
  const double light = clamp(.12 + .5 * tone + .4 * pillow, 0, 1) * (crust ? .6 : .5);
  for (int q = 0; q < 3; ++q) {
    const double fresh = low[q] + (high[q] - low[q]) * light;
    color[q] = fresh + (dry[q] * (.6 + .5 * tone) - fresh) * (1 - lush) * .75;
  }
}

Mesh grow(const Mesh& host, const Channel& moss, const double* eye, uint32_t seed, const MossSites& sites, Mesh& shoots) {
  Mesh out;
  out.name = host.name, out.material = host.material, out.double_sided = host.double_sided, out.casts_shadow = host.casts_shadow;
  const size_t count = host.positions.size() / 3;
  std::vector<Point> points(count);
  struct Shared {
    V3 out;
    double hold = 1, any = 0;
  };
  std::unordered_map<Place, Shared, PlaceHash> shared;
  shared.reserve(count);
  auto at = [&](size_t i) { return V3{host.positions[i * 3], host.positions[i * 3 + 1], host.positions[i * 3 + 2]}; };
  for (size_t f = 0; f + 2 < host.indices.size(); f += 3) {
    const V3 a = at(host.indices[f]), b = at(host.indices[f + 1]), c = at(host.indices[f + 2]);
    V3 way = cross(b - a, c - a);
    const float* lit = &host.normals[size_t(host.indices[f]) * 3];
    if (dot(way, {lit[0], lit[1], lit[2]}) < 0) way = way * -1;
    for (const V3& p : {a, b, c}) {
      V3& sum = shared[place_of(p)].out;
      sum = sum + way;
    }
  }
  for (size_t i = 0; i < count; ++i) {
    Point& p = points[i];
    p.at = at(i);
    for (size_t q = 0; q < 3; ++q) p.normal[q] = host.normals[i * 3 + q], p.color[q] = host.colors[i * 3 + q];
    p.film = host.film.empty() ? 0 : host.film[i];
    const Material& m = host.material;
    const float whole[4] = {m.roughness, m.metal, m.sheen, m.specular};
    for (size_t q = 0; q < 4; ++q) p.material[q] = host.materials.empty() ? whole[q] : host.materials[i * 4 + q];
    p.room = sites.room(i, p.at, {p.normal[0], p.normal[1], p.normal[2]});
    Shared& s = shared[place_of(p.at)];
    s.hold = std::min(s.hold, p.room), s.any = std::max(s.any, p.room);
  }
  for (Point& p : points) {
    const Shared& s = shared[place_of(p.at)];
    p.out = unit(s.out), p.hold = s.hold, p.any = s.any;
  }
  // Cut edges in half until they are short enough. Whether one is cut depends
  // on its ends alone, so that neighbours always agree.
  std::vector<uint32_t> tris = host.indices, next;
  std::unordered_map<uint64_t, uint32_t> halves;
  auto wants = [&](uint32_t a, uint32_t b) {
    const Point &p = points[a], &q = points[b];
    if (p.any <= 0 && q.any <= 0) return false;
    const V3 mid = (p.at + q.at) * .5;
    const double far = eye ? len(mid - V3{eye[0], eye[1], eye[2]}) : 0, most = eye ? std::max(kFinest, kFine * far) : kPlain;
    return len(p.at - q.at) > most * 1.5 && mossy(&moss, mid.x, mid.z, len(p.at - q.at) / 2 + 1);
  };
  auto half = [&](uint32_t a, uint32_t b) {
    const uint64_t key = uint64_t(std::min(a, b)) << 32 | std::max(a, b);
    const auto [it, fresh] = halves.try_emplace(key, uint32_t(points.size()));
    if (!fresh) return it->second;
    const Point p = points[a], q = points[b];
    Point m = p;
    m.at = (p.at + q.at) * .5, m.out = unit(p.out + q.out);
    for (size_t k = 0; k < 3; ++k) m.normal[k] = (p.normal[k] + q.normal[k]) / 2, m.color[k] = (p.color[k] + q.color[k]) / 2;
    for (size_t k = 0; k < 4; ++k) m.material[k] = (p.material[k] + q.material[k]) / 2;
    m.film = (p.film + q.film) / 2, m.room = (p.room + q.room) / 2, m.hold = (p.hold + q.hold) / 2, m.any = (p.any + q.any) / 2;
    points.push_back(m);
    return it->second;
  };
  for (int pass = 0; pass < 10 && points.size() < kMost; ++pass) {
    next.clear(), halves.clear();
    bool any = false;
    for (size_t f = 0; f + 2 < tris.size(); f += 3) {
      const uint32_t v[3] = {tris[f], tris[f + 1], tris[f + 2]};
      const bool cut[3] = {wants(v[0], v[1]), wants(v[1], v[2]), wants(v[2], v[0])};
      const int cuts = cut[0] + cut[1] + cut[2];
      any |= cuts > 0;
      if (!cuts) next.insert(next.end(), v, v + 3);
      else if (cuts == 3) {
        const uint32_t a = half(v[0], v[1]), b = half(v[1], v[2]), c = half(v[2], v[0]);
        next.insert(next.end(), {v[0], a, c, a, v[1], b, c, b, v[2], a, b, c});
      } else {
        const int s = cuts == 1 ? (cut[0] ? 0 : cut[1] ? 1 : 2) : (!cut[0] ? 1 : !cut[1] ? 2 : 0);  // the first of the cut edges
        const uint32_t a = v[s], b = v[(s + 1) % 3], c = v[(s + 2) % 3], ab = half(a, b);
        if (cuts == 1) next.insert(next.end(), {a, ab, c, ab, b, c});
        else {
          const uint32_t bc = half(b, c);
          next.insert(next.end(), {ab, b, bc, a, ab, bc, a, bc, c});
        }
      }
    }
    tris.swap(next);
    if (!any) break;
  }

  const V3 shift{(seed % 97) * 1.37, (seed % 89) * 2.11, (seed % 83) * 1.73};
  const int total = int(points.size());
  std::vector<V3> raised(points.size());
  struct Look {
    double color[3], lush = 1;
  };
  std::vector<Look> looks(points.size());
  share_out(total, 2000, [&](int from, int to) {
    for (int i = from; i < to; ++i) {
      Point& p = points[size_t(i)];
      double rise = 0;
      if (p.any > 0) {
        const MossPlace here = sites.place(p.at, p.out);
        p.crease = here.crease, p.open = here.open;
      }
      settle(p, moss, shift, looks[size_t(i)].color, rise, looks[size_t(i)].lush);
      raised[size_t(i)] = p.at + p.out * (rise * sites.most);
    }
  });
  // Bumps of the cover show in its light.
  std::unordered_map<Place, V3, PlaceHash> facing;
  for (size_t f = 0; f + 2 < tris.size(); f += 3) {
    if (points[tris[f]].amount + points[tris[f + 1]].amount + points[tris[f + 2]].amount <= 0) continue;
    V3 way = cross(raised[tris[f + 1]] - raised[tris[f]], raised[tris[f + 2]] - raised[tris[f]]);
    const float* lit = points[tris[f]].normal;
    if (dot(way, {lit[0], lit[1], lit[2]}) < 0) way = way * -1;
    for (size_t k = 0; k < 3; ++k) {
      V3& sum = facing[place_of(points[tris[f + k]].at)];
      sum = sum + way;
    }
  }
  out.indices = tris;
  out.positions.reserve(points.size() * 3), out.normals.reserve(points.size() * 3), out.colors.reserve(points.size() * 3), out.materials.reserve(points.size() * 4);
  for (size_t i = 0; i < points.size(); ++i) {
    const Point& p = points[i];
    V3 n{p.normal[0], p.normal[1], p.normal[2]};
    const double there = p.room * ramp(p.amount, .1, .32);
    if (there > 0) {
      const auto own = facing.find(place_of(p.at));
      V3 bump = own == facing.end() ? n : unit(own->second);
      if (dot(bump, p.out) < 0) bump = bump * -1;
      n = unit(n * (1 - there) + bump * there);
    }
    out.positions.insert(out.positions.end(), {float(raised[i].x), float(raised[i].y), float(raised[i].z)});
    out.normals.insert(out.normals.end(), {float(n.x), float(n.y), float(n.z)});
    for (size_t q = 0; q < 3; ++q) out.colors.push_back(there > 0 ? float(p.color[q] + (looks[i].color[q] - p.color[q]) * there) : p.color[q]);
    const float soft[4] = {.95f, 0, .3f, .08f};
    for (size_t q = 0; q < 4; ++q) out.materials.push_back(p.material[q] + (soft[q] - p.material[q]) * float(there));
    if (!host.film.empty()) out.film.push_back(p.film * float(1 - .8 * there));
  }
  if (!eye) return out;
  shoots.name = host.name + ".shoots", shoots.material = {.9f, 0, .3f, .1f};
  shoots.double_sided = shoots.thin = true, shoots.casts_shadow = false;

  // Single shoots close by.
  const V3 from{eye[0], eye[1], eye[2]};
  for (size_t f = 0; f + 2 < tris.size() && shoots.positions.size() / 3 < kMost; f += 3) {
    const Point &a = points[tris[f]], &b = points[tris[f + 1]], &c = points[tris[f + 2]];
    const double amount = (a.amount * a.room + b.amount * b.room + c.amount * c.room) / 3;
    const Profile& kind = kProfiles[size_t(a.kind)];
    if (amount < .3 || kind.shoot <= 0) continue;
    const V3 mid = (a.at + b.at + c.at) * (1. / 3);
    const double far = len(mid - from);
    if (far > kShoots) continue;
    const double fade = 1 - ramp(far, kShoots * .6, kShoots), area = len(cross(b.at - a.at, c.at - a.at)) / 2;
    const Place who = place_of(mid);
    Rng r(uint32_t(mark_of(&who, sizeof who)));
    for (int skip = 0; skip < 3; ++skip) r();
    const int many = int(area * kPerArea * ramp(amount, .25, .6) + r());
    for (int s = 0; s < many; ++s) {
      double u = r(), v = r();
      if (u + v > 1) u = 1 - u, v = 1 - v;
      const V3 foot = raised[tris[f]] * (1 - u - v) + raised[tris[f + 1]] * u + raised[tris[f + 2]] * v, up = unit(a.out * (1 - u - v) + b.out * u + c.out * v);
      const double turn = r() * 2 * M_PI, length = kind.shoot * (.6 + .7 * r()) * fade;
      const V3 side = unit(cross(up, std::fabs(up.y) < .9 ? V3{0, 1, 0} : V3{1, 0, 0})), other = cross(up, side);
      const V3 level = side * std::cos(turn) + other * std::sin(turn);
      const V3 way = unit(up * kind.pitch + level * (1 - kind.pitch) + V3{0, .25, 0}), wide = unit(cross(way, up + level * .3)) * (kind.stout * (.7 + .6 * r()));
      const double tip = 1.05 + .5 * r();
      const Look& l = looks[tris[f]];
      const V3 corner[3] = {foot - wide, foot + wide, foot + way * length};
      for (int k = 0; k < 3; ++k) {
        shoots.indices.push_back(uint32_t(shoots.positions.size() / 3));
        shoots.positions.insert(shoots.positions.end(), {float(corner[k].x), float(corner[k].y), float(corner[k].z)});
        shoots.normals.insert(shoots.normals.end(), {float(up.x), float(up.y), float(up.z)});
        for (double q : l.color) shoots.colors.push_back(float(q * (k == 2 ? tip : .92)));
      }
    }
  }
  return out;
}

}  // namespace

double moss_room(double damp, double shade) { return ramp(damp + .3 * (shade - .5), .15, .6); }

bool mossy(const Channel* moss, double x, double z, double reach) {
  if (!moss || moss->comps != kMossComps) return false;
  const int n = moss->n;
  for (int j = std::max(0, int(std::floor(z - reach))); j <= std::min(n - 1, int(std::ceil(z + reach))); ++j)
    for (int i = std::max(0, int(std::floor(x - reach))); i <= std::min(n - 1, int(std::ceil(x + reach))); ++i)
      if (moss->cell(j * n + i)[0] > 0) return true;
  return false;
}

void Moss::add(Scene& scene, const Mesh& host, const Channel& moss, uint32_t seed, const MossSites& sites) {
  double from[3] = {0, 0, 0};
  if (scene.has_eye) {  // the farther off, the less a step of the eye changes
    double near = 1e18;
    for (size_t i = 0; i + 2 < host.positions.size(); i += 3) {
      const double x = host.positions[i] - scene.eye[0], y = host.positions[i + 1] - scene.eye[1], z = host.positions[i + 2] - scene.eye[2];
      near = std::min(near, x * x + y * y + z * z);
    }
    const double step = .5 * std::exp2(std::floor(std::log2(std::max(1.0, std::sqrt(near) * .5))));
    for (int k = 0; k < 3; ++k) from[k] = std::round(scene.eye[k] / step) * step;
  }
  const uint64_t parts[] = {mark_of(host.positions.data(), host.positions.size() * 4), mark_of(host.normals.data(), host.normals.size() * 4), mark_of(host.colors.data(), host.colors.size() * 4),
                            mark_of(host.film.data(), host.film.size() * 4), mark_of(moss.data.data(), moss.data.size() * 4), mark_of(from, sizeof from), scene.has_eye, seed};
  const uint64_t mark = mark_of(parts, sizeof parts);
  Kept& k = kept_[host.name];
  k.used = true;
  if (k.mark != mark || k.mesh.indices.empty()) k.mark = mark, k.shoots = Mesh(), k.mesh = grow(host, moss, scene.has_eye ? from : nullptr, seed, sites, k.shoots);
  scene.add(k.mesh);
  if (!k.shoots.indices.empty()) scene.add(k.shoots);
}

void Moss::sweep() {
  for (auto it = kept_.begin(); it != kept_.end();)
    if (it->second.used) it->second.used = false, ++it;
    else it = kept_.erase(it);
}

}  // namespace tessera::plant
