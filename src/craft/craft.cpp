// Craft archetypes: sections, colours and fittings.
#include "tessera/craft/craft.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

#include "solid_parts.hpp"
#include "tessera/kernel/math.hpp"

namespace tessera::craft {
namespace {

// Sections are written nose first: z grows towards the tail, x to the side.
// The finished craft is turned round to face +Z.
struct Hull {
  double z, y, w, h, e = 1;  // half width and half height; e below 1 squares the section
};
struct Foil {
  double x, y, lead, trail, thick;
};

Ring section(const Hull& s, double x, int n) {
  Ring r;
  for (int i = 0; i < n; ++i) {
    const double a = 2 * M_PI * i / n, c = std::cos(a), q = std::sin(a);
    r.push_back({x + std::copysign(std::pow(std::fabs(c), s.e), c) * s.w, s.y + std::copysign(std::pow(std::fabs(q), s.e), q) * s.h, s.z});
  }
  return r;
}

std::vector<Ring> sections(const std::vector<Hull>& list, double x, int n) {
  std::vector<Ring> out;
  for (const Hull& s : list) out.push_back(section(s, x, n));
  return out;
}

// Upper side from front to back, then the lower side back to the front.
Ring aerofoil(const Foil& f) {
  constexpr int n = 11;
  Ring r, below;
  for (int i = 0; i <= n; ++i) {
    const double c = .5 - .5 * std::cos(i * M_PI / n), z = f.lead + (f.trail - f.lead) * c;
    const double t = f.thick * 5.2 * (.2969 * std::sqrt(c) - .126 * c - .3516 * c * c + .2843 * c * c * c - .1036 * c * c * c * c);
    r.push_back({f.x, f.y + t, z});
    if (i && i < n) below.push_back({f.x, f.y - t, z});
  }
  r.insert(r.end(), below.rbegin(), below.rend());
  return r;
}

template <class Move>
void move(Part& p, Move&& to) {
  for (V3& v : p.shape.verts) v = to(v);
}
Part mirrored(Part p) {
  move(p, [](V3 v) { return V3{-v.x, v.y, v.z}; });
  for (size_t i = 0; i < p.shape.tris.size(); i += 3) std::swap(p.shape.tris[i], p.shape.tris[i + 1]);
  return p;
}

Part wing(const std::vector<Foil>& list, int region) {
  Loft l;
  for (const Foil& f : list) l.add(aerofoil(f), region);
  return l.part();
}

Part hull(const std::vector<Hull>& list, int region, double x = 0, int n = 40, int steps = 5) {
  Loft l;
  l.add(eased(sections(list, x, n), steps), region);
  return l.part();
}

// A bar across the middle, turned about the long axis.
Part plate(double wide, double thick, double z0, double z1, double turn, int region) {
  Loft l;
  const double c = std::cos(turn), s = std::sin(turn), w = wide / 2, t = thick / 2;
  for (double z : {z0, z1}) {
    Ring r;
    for (auto [x, y] : {std::pair{-w, -t}, {w, -t}, {w, t}, {-w, t}}) r.push_back({x * c - y * s, x * s + y * c, z});
    l.add(r, region);
  }
  return l.part();
}

enum { kSkin, kPanel, kGlass, kMark, kMetal, kDark };

struct Shape {
  std::vector<Part> parts;
  std::vector<Mount> mounts;
  double scale = 1;
};

// A leg from inside the hull down to a wheel, `low` the height of its lowest point.
void leg(Shape& out, double x, double z, double top, double low, double radius, double wide) {
  const double axle = low + radius;
  Part strut = hull({{-top, 0, .1, .1}, {-axle, 0, .07, .07}}, kMetal, 0, 12, 1);
  move(strut, [&](V3 v) { return V3{x + v.x, -v.z, z + v.y}; });
  out.parts.push_back(std::move(strut));
  Part wheel = hull({{-wide / 2, 0, radius * .8, radius * .8}, {-wide * .3, 0, radius, radius}, {wide * .3, 0, radius, radius}, {wide / 2, 0, radius * .8, radius * .8}}, kDark, 0, 24, 1);
  move(wheel, [&](V3 v) { return V3{x + v.z, axle + v.x, z + v.y}; });
  out.parts.push_back(std::move(wheel));
  out.mounts.push_back({"wheel", {x, low, z}, {0, -1, 0}, radius});
}

constexpr double kFighterLong = 17.62, kFighterRoot = 1.9, kFighterTip = 6.42;

Shape fighter(const Design& d) {
  Shape out;
  out.scale = d.get("length") / kFighterLong;
  const double span = d.get("span") / out.scale / 2, reach = (span - kFighterRoot) / (kFighterTip - kFighterRoot);
  auto far = [&](double x) { return x <= kFighterRoot ? x : kFighterRoot + (x - kFighterRoot) * reach; };
  auto& parts = out.parts;

  Loft body;
  const auto rings = eased(sections({{-9.3, -.18, .02, .02}, {-8.7, -.17, .17, .15}, {-7.6, -.12, .42, .36}, {-6, -.02, .68, .58, .95}, {-4.2, .06, .88, .74, .9},
                                     {-2, .10, 1.1, .8, .82}, {1, .10, 1.35, .74, .75}, {4, .04, 1.25, .6, .75}, {6.6, 0, .75, .34, .85}, {7.6, 0, .3, .1}}, 0, 40), 5);
  for (const Ring& r : rings) body.add(r, r[0].z < -7.7 ? kPanel : kSkin);  // the radome
  parts.push_back(body.part());
  parts.push_back(hull({{-10.35, -.18, .012, .012}, {-9.2, -.18, .022, .022}}, kMetal, 0, 8, 1));
  parts.push_back(hull({{-6.35, .36, .08, .05}, {-5.7, .58, .36, .33}, {-4.7, .74, .48, .48}, {-3.6, .76, .47, .45}, {-2.5, .70, .32, .32}, {-1.6, .70, .16, .15}}, kGlass));
  parts.push_back(hull({{-1.9, .64, .2, .2}, {0, .66, .24, .26}, {3, .52, .2, .2}, {5.2, .3, .05, .05}}, kSkin));

  // One skin from the end of the intake over its lip and along the engine
  // into the nozzle. The mouth lies beside the body and below the root of the
  // wing, clear of both.
  constexpr double side = 1.32, mouth = 1.5;
  Loft engine;
  engine.add(section({-1.7, -.5, .28, .32, .6}, mouth + .03, 36), kDark);
  engine.add(section({-3.04, -.53, .36, .37, .42}, mouth, 36), kDark);
  engine.add(section({-3.1, -.53, .41, .43, .42}, mouth, 36), kSkin);
  auto cowl = sections({{-1.6, -.44, .68, .6, .5}, {1, -.38, .80, .66, .62}, {4.6, -.28, .80, .70, .8}, {6.85, -.22, .70, .70}}, side, 36);
  cowl.insert(cowl.begin(), section({-3.1, -.53, .41, .43, .42}, mouth, 36));
  cowl = eased(cowl, 5);
  cowl.erase(cowl.begin());
  engine.add(cowl, kSkin);
  engine.add(section({7.0, -.22, .69, .69}, side, 36), kDark);
  engine.add(sections({{7.5, -.22, .625, .625}, {8.075, -.22, .53, .53}, {8.06, -.22, .5, .5}}, side, 36), kMetal);
  engine.add(sections({{7.5, -.22, .57, .57}, {6.95, -.22, .6, .6}}, side, 36), kDark);

  // The band near the tip of a fin has the marking colour.
  Loft fin;
  const double cant = d.get("cant") * M_PI / 180, tall = d.get("fins");
  const Foil foot{0, 0, 4, 7.1, .10}, top{2.6, 0, 6.1, 7.75, .05};
  auto at = [&](double x) {
    const double t = x / top.x;
    return Foil{x, 0, foot.lead + (top.lead - foot.lead) * t, foot.trail + (top.trail - foot.trail) * t, foot.thick + (top.thick - foot.thick) * t};
  };
  fin.add(aerofoil(foot), kSkin), fin.add(aerofoil(at(2.0)), kSkin), fin.add(aerofoil(at(2.35)), kMark), fin.add(aerofoil(top), kSkin);
  fin.add(aerofoil({2.75, 0, 6.4, 7.7, .02}), kSkin);
  Part upright = fin.part();
  move(upright, [&](V3 v) { return V3{1.75 + v.x * tall * std::sin(cant) - v.y * std::cos(cant), .35 + v.x * tall * std::cos(cant) + v.y * std::sin(cant), v.z}; });

  const double tip = far(kFighterTip);
  std::vector<Part> right{engine.part(), std::move(upright),
                          wing({{.5, .06, -5.4, 3, .12}, {1.05, .05, -3.6, 4.6, .16}, {1.9, .04, -1.0, 4.9, .19}, {far(4.2), .02, 1.35, 4.75, .12}, {far(6.3), 0, 3.05, 4.55, .05}, {tip, 0, 3.3, 4.5, .02}}, kSkin),
                          wing({{.6, 0, 5.2, 7.6, .09}, {2.9, -.05, 6.9, 8.3, .05}, {3.05, -.05, 7.15, 8.25, .02}}, kPanel)};
  Loft rail;
  rail.add(sections({{2.05, .02, .008, .008}, {2.45, .02, .09, .09}}, tip, 12), kDark);
  rail.add(section({4.75, .02, .09, .09}, tip, 12), kSkin);
  right.push_back(rail.part());
  for (Part& p : right) parts.push_back(mirrored(p)), parts.push_back(std::move(p));

  for (double s : {-1.0, 1.0}) {
    out.mounts.push_back({"nozzle", {s * side, -.22, 8.075}, {0, 0, 1}, .5});
    out.mounts.push_back({"wingtip", {s * tip, .02, 4.75}, {0, 0, 1}, .09});
    out.mounts.push_back({"launch", {s * 2.6, -.35, 1}, {0, 0, -1}, .25});
  }
  if (d.get("gear") >= .5) {
    leg(out, 0, -5.4, -.3, -2.35, .3, .3);
    for (double s : {-1.0, 1.0}) leg(out, s * 1.5, 2, -.6, -2.35, .38, .28);
  }
  return out;
}

constexpr double kWingLong = 14.3, kWingTip = 9.7;

Shape flying_wing(const Design& d) {
  Shape out;
  out.scale = d.get("length") / kWingLong;
  const double reach = d.get("span") / out.scale / 2 / kWingTip, hump = d.get("hump");
  std::vector<Foil> half{{0, .1, -7.2, 5.6, .85}, {1.2, .06, -5.4, 5.2, .72}, {2.6, 0, -3.0, 4.1, .42}, {5.2, 0, 0, 4.6, .2}, {9.4, 0, 4.4, 7.1, .08}, {9.7, 0, 4.9, 7.0, .03}}, whole;
  for (size_t i = half.size(); i-- > 1;) whole.push_back(half[i]), whole.back().x *= -1;
  whole.insert(whole.end(), half.begin(), half.end());
  for (Foil& f : whole) f.x *= reach;
  out.parts.push_back(wing(whole, kSkin));
  // The body over the engine opens at the front into the intake.
  auto raised = [&](std::vector<Hull> list) {
    for (Hull& s : list) s.y *= hump, s.h *= hump;
    return sections(list, 0, 40);
  };
  Loft engine;
  engine.add(raised({{-2.4, .9, .5, .2, .7}, {-4.24, .64, .66, .27, .62}}), kDark);
  auto back = eased(raised({{-4.3, .64, .71, .31, .62}, {-3.4, .78, .95, .46, .7}, {-1, .95, 1.15, .62, .8}, {2.5, .75, 1.15, .45, .8}, {5.2, .25, .95, .18, .8}}), 5);
  engine.add(back, kPanel);
  out.parts.push_back(engine.part());
  std::vector<Hull> eye;
  for (int i = 0; i <= 12; ++i) {
    const double a = M_PI * i / 12, r = std::max(.01, .42 * std::sin(a));
    eye.push_back({-5 - .42 * std::cos(a), -.55, r, r});
  }
  out.parts.push_back(hull(eye, kGlass, 0, 20, 1));
  Part slot = plate(1.7, .16, 5.05, 5.55, 0, kDark);
  move(slot, [](V3 v) { return V3{v.x, v.y + .3, v.z}; });
  out.parts.push_back(std::move(slot));
  out.mounts.push_back({"nozzle", {0, .3, 5.55}, {0, 0, 1}, .5});
  for (double s : {-1.0, 1.0}) {
    out.mounts.push_back({"wingtip", {s * kWingTip * reach, 0, 7}, {0, 0, 1}, .03});
    out.mounts.push_back({"launch", {s * 1.2, -.7, 0}, {0, 0, -1}, .25});
  }
  if (d.get("gear") >= .5) {
    leg(out, 0, -4, -.3, -2, .3, .3);
    for (double s : {-1.0, 1.0}) leg(out, s * 1.9, 1.4, -.2, -2, .4, .3);
  }
  return out;
}

constexpr double kMissileLong = 3.125, kMissileWide = .4;

Shape missile(const Design& d) {
  Shape out;
  out.scale = d.get("length") / kMissileLong;
  const double stout = d.get("caliber") / out.scale / kMissileWide, fins = d.get("fins") * stout;
  constexpr int n = 16;
  Loft l;
  auto to = [&](double z, double r, int region) { l.add(section({z, 0, r * stout, r * stout}, 0, n), region); };
  l.add(eased(sections({{-1.75, 0, .015 * stout, .015 * stout}, {-1.6, 0, .09 * stout, .09 * stout}, {-1.3, 0, .17 * stout, .17 * stout}, {-1.05, 0, .2 * stout, .2 * stout}}, 0, n), 4), kGlass);
  to(-.6, .2, kSkin), to(-.5, .2, kMark), to(.31, .2, kSkin), to(.39, .2, kMark), to(1.225, .2, kSkin);
  to(1.235, .185, kDark), to(1.375, .13, kDark), to(1.37, .112, kDark), to(1.24, .1, kDark);
  out.parts.push_back(l.part());
  for (double turn : {M_PI / 4, 3 * M_PI / 4}) {
    out.parts.push_back(plate(1.0 * fins, .025, .79, 1.21, turn, kPanel));
    out.parts.push_back(plate(.66 * fins, .02, -.85, -.65, turn, kPanel));
  }
  out.mounts.push_back({"nozzle", {0, 0, 1.375}, {0, 0, 1}, .112 * stout});
  return out;
}

// What a surface is made of, by region.
Material material(int region, bool painted_metal) {
  switch (region) {
    case kGlass: return {.08f, painted_metal ? 1.f : .1f, 0, 1};
    case kMetal: return {.34f, .9f, 0, .6f};
    case kDark: return {.8f, 0, 0, .1f};
    case kPanel: return {.56f, .1f, 0, .4f};
    default: return {.52f, .1f, 0, .45f};
  }
}

const char* const kRegions[] = {"skin", "panel", "glass", "mark", "metal", "dark"};

Catalogue make_catalogue() {
  Catalogue c;
  c.family = "craft";
  const std::vector<std::string> regions(std::begin(kRegions), std::end(kRegions));
  auto add = [&](const char* id, std::vector<Param> params, std::map<std::string, uint32_t> colors) {
    c.types.push_back({id, std::move(params), regions, std::move(colors)});
    Preset p;
    p.id = p.type = id;
    c.presets.push_back(p);
  };
  add("fighter",
      {{"length", 17.6, 8, 30, "nose to tail without the probe, metres; all but the span goes with it"},
       {"span", 12.8, 6, 30, "wing tip to wing tip, metres"},
       {"cant", 22.4, 0, 45, "degrees the fins lean outwards"},
       {"fins", 1, .5, 1.5, "height of the fins as a share of the usual"},
       {"gear", 0, 0, 1, "1 with the wheels down, 0 with them drawn up"}},
      {{"skin", 0x8d969e}, {"panel", 0x6d767f}, {"glass", 0x7d6a48}, {"mark", 0x7d1d18}, {"metal", 0x5a5650}, {"dark", 0x0c0a09}});
  add("flying_wing",
      {{"length", 17.9, 3, 30, "nose to the rearmost tip, metres; all but the span goes with it"},
       {"span", 24.2, 6, 50, "wing tip to wing tip, metres"},
       {"hump", 1, .6, 1.4, "height of the body over the engine as a share of the usual"},
       {"gear", 0, 0, 1, "1 with the wheels down, 0 with them drawn up"}},
      {{"skin", 0x33383d}, {"panel", 0x2b3035}, {"glass", 0x160606}, {"mark", 0x7d1d18}, {"metal", 0x5a5650}, {"dark", 0x040405}});
  add("missile",
      {{"length", 3.75, .8, 12, "nose to nozzle, metres; the caliber does not go with it"},
       {"caliber", .48, .05, 1.5, "width of the body, metres"},
       {"fins", 1, .5, 2, "span of the fins as a share of the usual"}},
      {{"skin", 0xc9ccce}, {"panel", 0x9da2a6}, {"glass", 0x2a2c30}, {"mark", 0x8a5a12}, {"metal", 0x5a5650}, {"dark", 0x1c1f23}});
  return c;
}

}  // namespace

const Catalogue& catalogue() {
  static const Catalogue c = make_catalogue();
  return c;
}

Json describe_archetypes() { return catalogue().describe(); }

Model build(const Design& d, const std::string& name) {
  Shape shape = d.type == "fighter" ? fighter(d) : d.type == "flying_wing" ? flying_wing(d) : missile(d);
  const double k = shape.scale;
  Model out;
  out.lo = {1e9, 1e9, 1e9}, out.hi = {-1e9, -1e9, -1e9};
  Mesh& m = out.mesh;
  m.name = name;
  float colors[6][3];
  Material made[6];
  for (int r = 0; r < 6; ++r) {
    double c[3];
    MeshBuilder::rgb(d.color(kRegions[r]), 1, c);
    for (int i = 0; i < 3; ++i) colors[r][i] = float(std::pow(clamp(c[i], 0, 1), 2.2));
    made[r] = material(r, d.type == "fighter");
  }
  m.material = made[kSkin];
  std::map<std::vector<long>, uint32_t> known;
  for (const Corner& c : joined(shape.parts, std::cos(35 * M_PI / 180))) {
    const V3 p{-c.at.x * k, c.at.y * k, -c.at.z * k}, q{-c.normal.x, c.normal.y, -c.normal.z};
    auto fine = [](double v, double steps) { return std::lround(v * steps); };
    auto [it, fresh] = known.emplace(std::vector<long>{fine(p.x, 1e5), fine(p.y, 1e5), fine(p.z, 1e5), fine(q.x, 200), fine(q.y, 200), fine(q.z, 200), c.region}, uint32_t(m.positions.size() / 3));
    m.indices.push_back(it->second);
    if (!fresh) continue;
    m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)});
    m.normals.insert(m.normals.end(), {float(q.x), float(q.y), float(q.z)});
    m.colors.insert(m.colors.end(), colors[c.region], colors[c.region] + 3);
    const Material& a = made[c.region];
    m.materials.insert(m.materials.end(), {a.roughness, a.metal, a.sheen, a.specular});
    out.lo = {std::min(out.lo.x, p.x), std::min(out.lo.y, p.y), std::min(out.lo.z, p.z)};
    out.hi = {std::max(out.hi.x, p.x), std::max(out.hi.y, p.y), std::max(out.hi.z, p.z)};
  }
  for (Mount& at : shape.mounts) {
    at.at = {-at.at.x * k, at.at.y * k, -at.at.z * k}, at.way = {-at.way.x, at.way.y, -at.way.z}, at.radius *= k;
    out.mounts.push_back(at);
  }
  return out;
}

std::shared_ptr<const Model> cached(const Design& d) {
  static std::mutex lock;
  static std::map<std::string, std::shared_ptr<const Model>> made;
  const std::string key = d.key();
  {
    std::lock_guard<std::mutex> g(lock);
    if (auto it = made.find(key); it != made.end()) return it->second;
  }
  auto m = std::make_shared<const Model>(build(d, "craft"));
  std::lock_guard<std::mutex> g(lock);
  return made.emplace(key, m).first->second;
}

}  // namespace tessera::craft
