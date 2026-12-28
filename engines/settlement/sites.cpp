// Building records, footprints and the facade plan.
#include <algorithm>
#include <cmath>

#include "settlement.hpp"

namespace tessera::settlement {

int style_index(const std::string& id) {
  for (int i = 0; i < int(std::size(kStyles)); ++i)
    if (id == kStyles[i].id) return i;
  return -1;
}

const Kind* kind_of(const std::string& id) {
  for (const Kind& k : kKinds)
    if (id == k.id) return &k;
  return nullptr;
}

bool valid_shape(const std::string& id) {
  return id == "rect" || id == "L" || id == "T" || id == "U" || id == "courtyard";
}

std::vector<Mass> masses_of(const Site& b) {
  if (b.shape == "L" && b.w >= 9.5 && b.d >= 9.0) {
    double dm = clamp(b.d * .5, 4.5, b.d - 3.5);
    double wm = clamp(b.w * .45, 4.5, std::min(dm, b.w - 3.5));
    double rd = b.d - dm, side = b.mirror ? -1.0 : 1.0;
    return {{0, b.d / 2 - dm / 2, b.w, dm, b.floors, true, 0},
            {side * (b.w / 2 - wm / 2), -b.d / 2 + rd / 2, wm, rd, b.floors, false, 1}};
  }
  if (b.shape == "T" && b.w >= 10.0 && b.d >= 9.0) {
    double dm = clamp(b.d * .5, 4.5, b.d - 3.5);
    double wm = clamp(b.w * .44, 4.5, std::min(dm, b.w - 3.5));
    double rd = b.d - dm;
    return {{0, b.d / 2 - dm / 2, b.w, dm, b.floors, true, 0},
            {0, -b.d / 2 + rd / 2, wm, rd, b.floors, false, 1}};
  }
  if (b.shape == "U" && b.w >= 12.5 && b.d >= 9.5) {
    double dm = clamp(b.d * .46, 4.5, b.d - 4.0);
    double wm = clamp(b.w * .32, 4.0, std::min(dm, (b.w - 3.5) / 2));
    double rd = b.d - dm;
    return {{0, b.d / 2 - dm / 2, b.w, dm, b.floors, true, 0},
            {-b.w / 2 + wm / 2, -b.d / 2 + rd / 2, wm, rd, b.floors, false, 1},
            {b.w / 2 - wm / 2, -b.d / 2 + rd / 2, wm, rd, b.floors, false, 1}};
  }
  if (b.shape == "courtyard" && b.w >= 13.0 && b.d >= 13.0) {
    double t = clamp(std::min(b.w, b.d) * .28, 4.0, (std::min(b.w, b.d) - 4.0) / 2);
    double sd = b.d - 2 * t;
    return {{0, b.d / 2 - t / 2, b.w, t, b.floors, true, 0},
            {0, -b.d / 2 + t / 2, b.w, t, b.floors, false, 2},
            {-b.w / 2 + t / 2, 0, t, sd, b.floors, false, 3},
            {b.w / 2 - t / 2, 0, t, sd, b.floors, false, 3}};
  }
  return {{0, 0, b.w, b.d, b.floors, true, 0}};
}

Vec2 local_point(const Site& b, double u, double v) {
  double c = std::cos(b.yaw), s = std::sin(b.yaw);
  return {b.x + c * u + s * v, b.z - s * u + c * v};
}

bool occupies(const Site& b, double x, double z, double pad) {
  double dx = x - b.x, dz = z - b.z, c = std::cos(b.yaw), s = std::sin(b.yaw);
  double u = c * dx - s * dz, v = s * dx + c * dz;
  if (std::fabs(u) > b.w / 2 + pad || std::fabs(v) > b.d / 2 + pad) return false;
  if (b.shape == "rect") return true;
  for (const Mass& m : masses_of(b))
    if (std::fabs(u - m.cx) <= m.w / 2 + pad && std::fabs(v - m.cz) <= m.d / 2 + pad) return true;
  return false;
}

// Separating-axis test on two oriented rectangles.
bool overlaps(const Site& a, const Site& b, double pad) {
  const Site* pair[2][2] = {{&a, &b}, {&b, &a}};
  for (auto& pq : pair) {
    const Site &p = *pq[0], &q = *pq[1];
    double dx = q.x - p.x, dz = q.z - p.z, c = std::cos(p.yaw), s = std::sin(p.yaw);
    double u = std::fabs(std::cos(p.yaw - q.yaw)), v = std::fabs(std::sin(p.yaw - q.yaw));
    if (std::fabs(dx * c - dz * s) >= (p.w + q.w * u + q.d * v) * .5 + pad ||
        std::fabs(dx * s + dz * c) >= (p.d + q.w * v + q.d * u) * .5 + pad)
      return false;
  }
  return true;
}

bool is_fort(const std::string& type) { return kFort.count(type) > 0; }

double floor_y(const Kind& k, int f) { return .3 + (f ? k.ground + (f - 1) * k.storey : 0); }

Plan plan_of(const Kind& k, const Style& s, double w, double d, int floors, bool with_door) {
  Plan p;
  std::string id = k.id;
  bool barn = id == "barn", chapel = id == "chapel", shop = id == "shop", office = id == "office";
  double shutter = s.shutters && k.home && !k.flat ? .5 : 0;
  double min_gap = shop || office ? .3 : .6;
  p.height = .3 + k.ground + (floors - 1) * k.storey;
  for (int face = 0; face < 4; ++face) {
    double len = face < 2 ? w : d;
    if (k.party && face >= 2) continue;          // shared side walls
    if ((barn || chapel) && face == 1) continue;  // blank back
    int nb = std::max(1, int(len / k.bay));
    double bay = len / nb;
    if (face == 0) p.bays = nb, p.door_bay = nb / 2, p.door_u = -len / 2 + (p.door_bay + .5) * bay;
    for (int f = 0; f < floors; ++f) {
      double y = floor_y(k, f);
      for (int i = 0; i < nb; ++i) {
        double u = -len / 2 + (i + .5) * bay;
        if (with_door && face == 0 && f == 0) {
          if (i == p.door_bay) {
            p.open.push_back({0, 0, u, y, k.door_w, k.door_h, 1});
            continue;
          }
          if (barn || chapel) continue;  // the gable end holds only the door
          bool glass = shop || office;
          double ow = glass ? (office ? bay - .3 : std::min(bay - .7, 2.6)) : k.win_w;
          double oh = glass ? (office ? k.ground - .9 : 2.3) : k.win_h;
          double gap = std::fabs(u - p.door_u) - ow / 2 - (glass ? 0 : shutter) - k.door_w / 2;
          if (gap < min_gap) continue;  // never squeeze a window against the door
          p.door_gap = std::min(p.door_gap, gap);
          p.open.push_back({0, 0, u, y + (glass ? .35 : k.sill), ow, oh, glass ? 2 : 0});
          continue;
        }
        if ((barn || chapel) && face == 0) continue;
        double ow = office ? bay - .3 : k.win_w;
        if (ow / 2 + shutter > bay / 2 - .1) ow = std::max(.6, bay - .2 - 2 * shutter);
        p.open.push_back({face, f, u, y + k.sill, ow, k.win_h, 0});
      }
    }
  }
  std::vector<int> rows;
  for (const Opening& o : p.open)
    if (o.kind != 1 && std::find(rows.begin(), rows.end(), o.floor) == rows.end()) rows.push_back(o.floor);
  p.rows = int(rows.size());
  return p;
}

Plan plan_for_mass(const Kind& k, const Style& s, const std::vector<Mass>& masses, size_t index) {
  const Mass& m = masses[index];
  Plan p = plan_of(k, s, m.w, m.d, m.floors, m.primary);
  if (masses.size() == 1) return p;
  Faces fc{m.cx, m.cz, m.w, m.d};
  double shutter = s.shutters && k.home && !k.flat ? .5 : 0;
  std::vector<Opening> kept;
  kept.reserve(p.open.size());
  for (const Opening& o : p.open) {
    bool blocked = false;
    double half = o.w / 2 + (o.kind == 0 ? shutter : 0) + .25;
    for (size_t j = 0; j < masses.size() && !blocked; ++j) {
      if (j == index) continue;
      const Mass& q = masses[j];
      for (double du : {-half, 0.0, half}) {
        P3 pt = fc.at(o.face, o.u + du, 0, .15);
        if (std::fabs(pt[0] - q.cx) <= q.w / 2 + .2 && std::fabs(pt[2] - q.cz) <= q.d / 2 + .2) blocked = true;
      }
    }
    if (!blocked) kept.push_back(o);
  }
  p.open = std::move(kept);
  std::vector<int> rows;
  for (const Opening& o : p.open)
    if (o.kind != 1 && std::find(rows.begin(), rows.end(), o.floor) == rows.end()) rows.push_back(o.floor);
  p.rows = int(rows.size());
  return p;
}

// Door point, facade summary; call after size, style, shape and floors are set.
void finish(Site& b) {
  const Kind* k = kind_of(b.type);
  if (!k) return;
  int si = std::max(0, style_index(b.style));
  const auto masses = masses_of(b);
  if (masses.size() == 1) b.shape = "rect";
  Plan p = plan_for_mass(*k, kStyles[si], masses, 0);
  b.has_door = true, b.door = local_point(b, masses[0].cx + p.door_u, masses[0].cz + masses[0].d / 2);
  Json f = Json::object();
  f["rows"] = p.rows, f["bays"] = p.bays, f["door_bay"] = p.door_bay, f["height"] = p.height;
  if (p.door_gap < 98) f["door_gap"] = p.door_gap;
  b.facade = f;
}

Json to_json(const Site& b) {
  Json o = Json::object();
  o["type"] = b.type, o["x"] = b.x, o["z"] = b.z, o["yaw"] = b.yaw, o["w"] = b.w, o["d"] = b.d;
  o["floors"] = b.floors, o["group"] = b.group;
  if (b.shape != "rect") o["shape"] = b.shape;
  if (b.shape == "L" && b.mirror) o["mirror"] = b.mirror;
  if (b.rooms) o["rooms"] = 1;
  if (is_fort(b.type)) o["theme"] = b.theme;
  else o["style"] = b.style;
  if (b.has_door) o["door"] = Json::list(std::vector<double>{b.door.x, b.door.z});
  if (!b.facade.is_null()) o["facade"] = b.facade;
  if (Json wings = wings_of(b); wings.size()) o["wings"] = std::move(wings);
  return o;
}

Site site_from(const Json& o) {
  Site b;
  b.type = o.text("type", "house"), b.style = o.text("style", "temperate"), b.shape = o.text("shape", "rect");
  if (!valid_shape(b.shape)) b.shape = "rect";
  b.x = o.num("x", 0), b.z = o.num("z", 0), b.yaw = o.num("yaw", 0), b.w = o.num("w", 4), b.d = o.num("d", 4);
  b.floors = o.integer("floors", 1), b.theme = o.integer("theme", 0), b.group = o.integer("group", 1), b.mirror = o.integer("mirror", 0);
  b.rooms = o.integer("rooms", 0) > 0;
  if (o.has("door")) b.has_door = true, b.door = {o.get("door")[0].number(), o.get("door")[1].number()};
  if (o.has("facade")) b.facade = o.get("facade");
  return b;
}

}  // namespace tessera::settlement
