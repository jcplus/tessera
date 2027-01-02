// Settlement engine: roads and buildings.
// Roads are polylines with a class (arterial, street, road, lane, alley,
// track, path). Buildings stand on lots along roads with the front door
// towards the road and a path from the door when the building is set back.
// develop lays out a whole place: the planet's population and climate pick
// the density (farms, village, town, city) and the building style.
// Every building follows a facade plan: one row of windows per floor, the
// door in its own bay and clear of the windows.
// Files: settlement.cpp (ops, records, presentation), develop.cpp (whole
// places), lots.cpp (land between the roads), place.cpp (single roads and
// buildings, castles), roads.cpp (routes), roadbed.cpp (cut and fill under
// roads), bridges.cpp (river crossings), flags.cpp (flags and banners), pavement.cpp (road surfaces),
// rooms.cpp (rooms, furniture and the ways between them), inside.cpp (their
// geometry), lights.cpp (windows and street lamps at night), sites.cpp (records,
// footprints, massing, facade plan), buildings.cpp (geometry), ground.cpp
// (ground checks and levelling).
// Reads terrain.height, hydro.depth, flora.instances, stone.instances,
// planet.state, and for display weather.wet and weather.state. Writes
// settlement.sites, settlement.rooms, settlement.roads, settlement.lots, settlement.bridges,
// settlement.edge (metres inside a road), settlement.spill (what roads shed
// on the ground), settlement.roof (height of roofs over the ground),
// terrain.height (level road beds and building platforms), flora.instances
// and stone.instances (plants and stones on roads and lots).
#pragma once

#include <array>
#include <map>
#include <string>
#include <vector>

#include "roadbed.hpp"
#include "tessera/plant/climber.hpp"
#include "tessera/plant/moss.hpp"
#include "tessera/body/garment.hpp"
#include "tessera/kernel.hpp"

namespace tessera::settlement {

using P3 = std::array<double, 3>;

// ------------------------------------------------------------------ roads
// What a road is made of. Hard surfaces keep their shape and shed little;
// loose ones fray at the edges and their grains travel.
struct Surface {
  const char* id;
  uint32_t color, grain;  // grain: what lies loose beside the road
  double loose;           // 0..1, how easily grains leave it
  double life;            // years until it is mostly worn
  double fray, reach;     // metres the edge wanders; metres the grains scatter
  bool stony;
};
inline const Surface kSurfaces[] = {{"asphalt", 0x44464b, 0x94886f, 0, 20, .15, .7, false},
                                    {"concrete", 0xa19f98, 0x94886f, 0, 35, .08, .7, false},
                                    {"stone", 0x83807a, 0x8f8266, .04, 60, .15, .6, false},
                                    {"gravel", 0xa39b8d, 0xb0a899, .7, 6, .4, 1.5, true},
                                    {"earth", 0x9c7b55, 0x98764c, .8, 3, .5, 1.1, false},
                                    {"mud", 0x6e5540, 0x6a4f37, 1, 1, .65, 1.6, false}};
enum { kAsphalt, kConcrete, kStone, kGravel, kEarth, kMud };
struct RoadClass {
  const char* id;
  double width, carriage;  // whole width; paved part (the rest is pavement)
  int surface;
  int lanes;   // lane markings; 0 for none
  bool edges;  // solid edge lines
  double grade, crossfall;  // steepest rise along and tilt across
  double depth;             // deepest cut or highest fill before the grade gives way
};
inline const RoadClass kRoads[] = {{"arterial", 20, 13, kAsphalt, 4, false, .08, .02, 5},
                            {"street", 12, 7, kAsphalt, 2, false, .1, .02, 4},
                            {"road", 7, 6.4, kAsphalt, 2, true, .1, .03, 7},
                            {"lane", 5, 5, kGravel, 0, false, .15, .04, 3.5},
                            {"alley", 4, 4, kConcrete, 0, false, .12, .02, 3},
                            {"track", 3.5, 3.5, kEarth, 0, false, .2, .05, 2.5},
                            {"path", 1.6, 1.6, kGravel, 0, false, .3, .06, 1.5}};
enum { kArterial, kStreet, kCountry, kLane, kAlley, kTrack, kPath };
struct Road {
  int cls = kStreet;
  double width = 12;
  std::vector<Vec2> path;
  int group = 0;
  int surface = -1;  // index into kSurfaces; -1 for the usual one of the class
  double age = 8;    // years since it was built or last repaired
};
// ----------------------------------------------------------------- styles
enum Roof { kGable, kHip, kFlat };
struct Style {
  const char* id;
  uint32_t wall, upper, trim, roof, base, glass, door, shutter;
  Roof roof_kind;
  double pitch, eave;
  bool shutters, balcony;
};
inline const Style kStyles[] = {
    {"alpine", 0xf0e4c8, 0x94643c, 0xf7f2e6, 0x5a4636, 0x8a8178, 0x2b3c4c, 0x6a4830, 0x416d47, kGable, .5, 1.1, true, true},
    {"nordic", 0xa63a2c, 0xa63a2c, 0xf1eee6, 0x3b3e44, 0x6c6965, 0x22303c, 0x2f4d63, 0x2f4d63, kGable, .95, .45, false, false},
    {"temperate", 0xb0634b, 0xb0634b, 0xefe9dc, 0x4b4e56, 0x76706a, 0x25333e, 0x5a3a2e, 0x2e4a3a, kGable, .65, .5, false, false},
    {"mediterranean", 0xf3eee2, 0xf3eee2, 0xe4d9c4, 0xbd5e37, 0xcabfa9, 0x2e3e49, 0x2e5c72, 0x3d798b, kHip, .32, .4, true, false},
    {"desert", 0xd5a067, 0xd5a067, 0xe7c38e, 0xc38f57, 0xa9774a, 0x2a2622, 0x6d4429, 0x6d4429, kFlat, .45, .1, false, false},
    {"tropical", 0xf1d58a, 0xf1d58a, 0xfbf6ea, 0x3f7a62, 0x9a8f80, 0x2a3a40, 0x7a4b2c, 0x4f8fa0, kHip, .5, .9, true, false},
    {"brick", 0x9c5644, 0x9c5644, 0xd9d2c4, 0x55575c, 0x6c6560, 0x26323b, 0x3a3532, 0x3a3532, kFlat, .5, 0, false, false},
    {"concrete", 0xcdc8bd, 0xcdc8bd, 0xe8e4dc, 0x77777a, 0x8a857d, 0x2e4352, 0x3a4048, 0x3a4048, kFlat, .5, 0, false, false},
    {"glass", 0x9aaab4, 0x9aaab4, 0xd6dde2, 0x6d7276, 0x7c7f82, 0x3f6480, 0x2c3a44, 0x2c3a44, kFlat, .5, 0, false, false}};
// Building kinds: default size, storey heights, window bay and openings.
struct Kind {
  const char* id;
  double w, d;
  int floors;
  double ground, storey, bay, win_w, win_h, sill, door_w, door_h;
  bool home, work, party, flat;  // party: blank side walls (row houses)
};
inline const Kind kKinds[] = {
    {"house", 9, 8, 2, 3.0, 2.9, 2.8, 1.1, 1.3, .9, 1.0, 2.2, true, false, false, false},
    {"farmhouse", 12, 9, 2, 3.0, 2.9, 3.0, 1.1, 1.3, .9, 1.1, 2.2, true, true, false, false},
    {"barn", 14, 10, 1, 5.5, 0, 4.0, .9, .6, 3.8, 3.6, 3.6, false, true, false, false},
    {"terrace", 7, 11, 3, 3.0, 3.0, 2.6, 1.0, 1.5, .85, 1.0, 2.3, true, false, true, false},
    {"shop", 9, 12, 2, 3.8, 3.0, 3.0, 1.1, 1.5, .85, 1.2, 2.5, true, true, true, false},
    {"inn", 12, 10, 3, 3.4, 3.0, 3.0, 1.1, 1.4, .9, 1.4, 2.4, true, true, false, false},
    {"chapel", 9, 16, 1, 7.5, 0, 3.4, 1.1, 3.4, 1.8, 1.6, 3.2, false, true, false, false},
    {"mill", 10, 9, 2, 3.2, 2.8, 3.0, 1.0, 1.2, .9, 1.3, 2.4, true, true, false, false},
    {"dock", 12, 8, 1, 3.0, 0, 3.2, 1.1, 1.1, .9, 1.8, 2.4, false, true, false, true},
    {"apartment", 20, 15, 6, 3.6, 3.0, 3.0, 1.3, 1.5, .9, 1.8, 2.5, true, false, false, true},
    {"office", 24, 20, 12, 4.5, 3.6, 3.0, 2.7, 2.3, .6, 2.2, 2.9, false, true, false, true}};
// Fortification pieces keep their own sizes: w, d, floors.
inline const std::map<std::string, std::array<double, 3>> kFort = {
    {"well", {2, 2, 1}}, {"tower", {4, 4, 2}}, {"gate", {7, 3, 2}}, {"keep", {8, 7, 3}}, {"wall", {6, 1.5, 1}}};
struct Site {
  std::string type, style, shape = "rect";
  double x = 0, z = 0, yaw = 0, w = 4, d = 4;
  int floors = 1, theme = 0, group = 1, mirror = 0;
  bool rooms = false;  // fitted out inside, to be looked and walked into
  bool has_door = false;
  Vec2 door;
  Json facade;
};
// One rectangular wing of a building's massing in local building axes.
// role: 0 primary front bar, 1 rear wing (L/T/U), 2 back bar (courtyard), 3 side bar (courtyard).
struct Mass {
  double cx = 0, cz = 0, w = 0, d = 0;
  int floors = 1;
  bool primary = false;
  int role = 0;
};
// A bridge carrying a road across water.
struct Bridge {
  int road = -1, cls = kCountry;
  double width = 7;
  std::vector<Vec2> path;
  std::vector<double> y;
  double water_y = 0, span = 0, clearance = 0;
  std::string material;
  int piers = 0, group = 0;
};
// ------------------------------------------------------------ facade plan
// Openings per face. Faces: 0 front (+Z, towards the road), 1 back,
// 2 right (+X), 3 left (-X). Kinds: 0 window, 1 door, 2 shop or lobby glass.
struct Opening {
  int face, floor;
  double u, y, w, h;
  int kind;
};
struct Plan {
  std::vector<Opening> open;
  double height = 0, door_u = 0, door_gap = 99;
  int rows = 0, bays = 0, door_bay = 0;
};
// --------------------------------------------------------------- geometry
Json wings_of(const Site& site);
struct SolidParts;
#ifdef TESSERA_WITH_MANIFOLD
void solid_box(SolidParts& parts, P3 center, P3 size);
void solid_panel(SolidParts& parts, std::initializer_list<P3> points);
Json collision_mesh(const Site& site);
Json solid_mesh(const Context& ctx, const Site& site, const Json& args);
#endif

struct Kit {
  SolidParts* solid = nullptr;
  MeshBuilder b;
  Material mat{.88f, 0, .04f, .2f};
  void tag(size_t from) {
    size_t n = b.m.positions.size() / 3;
    if (b.m.materials.capacity() < n * 4) b.m.materials.reserve(std::max(n * 4, b.m.materials.capacity() * 2));
    for (size_t i = from; i < n; ++i)
      b.m.materials.insert(b.m.materials.end(), {mat.roughness, mat.metal, mat.sheen, mat.specular});
  }
  void quad(const P3& p0, const P3& p1, const P3& p2, const P3& p3, uint32_t col) {
#ifdef TESSERA_WITH_MANIFOLD
    if (solid) return solid_panel(*solid,{p0,p1,p2,p3});
#endif
    size_t from = b.m.positions.size() / 3;
    double c[3];
    MeshBuilder::rgb(col, 1, c);
    uint32_t i = uint32_t(from);
    for (const P3* p : {&p0, &p1, &p2, &p3}) b.vertex((*p)[0], (*p)[1], (*p)[2], c);
    b.m.indices.insert(b.m.indices.end(), {i, i + 1, i + 2, i, i + 2, i + 3});
    tag(from);
  }
  void tri(const P3& p0, const P3& p1, const P3& p2, uint32_t col) {
#ifdef TESSERA_WITH_MANIFOLD
    if (solid) return solid_panel(*solid,{p0,p1,p2});
#endif
    size_t from = b.m.positions.size() / 3;
    double c[3];
    MeshBuilder::rgb(col, 1, c);
    uint32_t i = uint32_t(from);
    for (const P3* p : {&p0, &p1, &p2}) b.vertex((*p)[0], (*p)[1], (*p)[2], c);
    b.m.indices.insert(b.m.indices.end(), {i, i + 1, i + 2});
    tag(from);
  }
  // Box standing on y0.
  void box(double cx, double y0, double cz, double sx, double sy, double sz, uint32_t col, int open = MeshBuilder::kClosed) {
#ifdef TESSERA_WITH_MANIFOLD
    if (solid) return solid_box(*solid,{cx,y0+sy/2,cz},{sx,sy,sz});
#endif
    size_t from = b.m.positions.size() / 3;
    b.box(cx, y0 + sy / 2, cz, sx, sy, sz, col, open);
    tag(from);
  }
};
struct Faces {
  double cx, cz, w, d;
  Faces(double width, double depth) : cx(0), cz(0), w(width), d(depth) {}
  Faces(double x, double z, double width, double depth) : cx(x), cz(z), w(width), d(depth) {}
  P3 at(int face, double u, double y, double out) const {
    switch (face) {
      case 0: return {cx + u, y, cz + d / 2 + out};
      case 1: return {cx - u, y, cz - d / 2 - out};
      case 2: return {cx + w / 2 + out, y, cz - u};
      default: return {cx - w / 2 - out, y, cz + u};
    }
  }
  void rect(Kit& k, int face, double u0, double u1, double y0, double y1, double out, uint32_t col) const {
#ifdef TESSERA_WITH_MANIFOLD
    if (k.solid) {
      // Extend trim back into the wall instead of leaving floating strips.
      double depth = out > 0 ? out+.025 : .05;
      auto center  = at(face,(u0+u1)/2,(y0+y1)/2,out-depth/2);
      double width = u1-u0;
      return solid_box(*k.solid,center,{face < 2 ? width : depth,y1-y0,face < 2 ? depth : width});
    }
#endif
    k.quad(at(face, u0, y0, out), at(face, u1, y0, out), at(face, u1, y1, out), at(face, u0, y1, out), col);
  }
};
struct Ground {
  const Context* ctx = nullptr;
  const Channel* h = nullptr;
  const Channel* dep = nullptr;
  std::vector<uint8_t> reserved;  // road and path cells
  std::vector<uint8_t> inside;    // empty: the whole map
};

// roads.cpp
int road_class(const std::string& id);
Json to_json(const Road& r);
Road road_from(const Json& o);
double length(const std::vector<Vec2>& p);
double segment_distance(Vec2 p, Vec2 a, Vec2 b);
double road_distance(const Road& r, Vec2 p);
// Road of a class over the land from a to b: keeps to its grade, winding up
// a hill if need be, and away from steep hillsides, sharp turns, water and
// the beds of other roads (`taken`, a cell mask).
std::vector<Vec2> route(const Context& ctx, Vec2 a, Vec2 b, int cls, const std::vector<uint8_t>* taken = nullptr);
// Builds level beds under the roads from index `from` on. Earlier roads and
// the buildings stay as they are; new roads join them at their height.
RoadBedReport level_roads(Context& ctx, const std::vector<Road>& roads, size_t from, const std::vector<Site>& sites);
// Cells of road beds, which building platforms leave alone.
std::vector<uint8_t> bed_mask(int n, const std::vector<Road>& roads);
Json to_json(const RoadBedReport& r);

// lots.cpp
// A piece of land on one road: a point on the edge of the road in the middle
// of its frontage, the direction along the road and out from it.
struct Lot {
  Vec2 p, t, n;
  double f = 0, cap = 0, dist = 0;  // frontage; depth; distance from the middle of the place
  double area = 0;
  int cls = kStreet, group = 0;
  bool farm = false, buildable = true;  // wide enough for a farm; deep enough for a building
  std::vector<Vec2> outline;
  std::string use = "open";  // what was built on it
};
struct LotRules {
  double front_min, front_max;
  double shallow;  // a lot needs at least this depth
  double core;     // depth within which the more important road takes a corner
  double reach;    // greatest depth
  double farms, farms_from;  // share of farms, and how far out they start
};
struct LotPlan {
  std::vector<Lot> lots;
  double land = 0, taken = 0;  // m2 that could belong to lots, and that does
};
bool within(const std::vector<Vec2>& outline, Vec2 p);
Json to_json(const Lot& lot);
// `land`: heights before the roads were built, empty for flat land.
LotPlan cut_lots(const Ground& g, const std::vector<float>& land, const std::vector<Road>& roads, size_t first, const LotRules& rules, Vec2 centre, Rng& random);

// pavement.cpp
const Surface& surface_of(const Road& r);
int surface_index(const std::string& id);  // -1 when unknown
bool has_pavement(const Road& r);
double wear_of(const Road& r);  // 0 new .. 1 worn out
// Writes settlement.edge and settlement.spill: what the ground leaves out
// under roads and buildings, and what roads shed on it.
void mark_ground(Context& ctx, const std::vector<Road>& roads, const std::vector<Site>& sites);
void present_roads(const Context& ctx, const std::vector<Road>& roads, const std::vector<Site>& sites, Scene& scene);

// sites.cpp
int style_index(const std::string& id);
const Kind* kind_of(const std::string& id);
bool valid_shape(const std::string& id);
std::vector<Mass> masses_of(const Site& b);
Vec2 local_point(const Site& b, double u, double v);
bool occupies(const Site& b, double x, double z, double pad = 0);
// Separating-axis test on two oriented rectangles.
bool overlaps(const Site& a, const Site& b, double pad);
bool is_fort(const std::string& type);
double floor_y(const Kind& k, int f);
Plan plan_of(const Kind& k, const Style& s, double w, double d, int floors, bool with_door = true);
Plan plan_for_mass(const Kind& k, const Style& s, const std::vector<Mass>& masses, size_t index);
// Door point, facade summary; call after size, style, shape and floors are set.
void finish(Site& b);
Json to_json(const Site& b);
Site site_from(const Json& o);

// barriers.cpp
// Writes settlement.solid, what stops water between the cells of the ground.
void mark_solid(Context& ctx, const std::vector<Site>& sites, const std::vector<Bridge>& bridges);

// bridges.cpp
// One leg that carries a bridge.
struct Pier {
  size_t station;  // point of the path it stands under
  Vec2 at, along, across;
  double half_along, half_across;
};
std::vector<Pier> piers_of(const Bridge& b);
double max_bridge_span(int cls);
std::vector<Bridge> find_bridges(const Context& ctx, const std::vector<Road>& roads);
Json to_json(const Bridge& b);
void present_bridges(const Context& ctx, const std::vector<Bridge>& bridges, Scene& scene);

void walls(Kit& kit, const Faces& faces, const Plan& plan, double bottom, double top, uint32_t color);
#ifdef TESSERA_WITH_MANIFOLD
constexpr double kPanelInset = .15;
#else
constexpr double kPanelInset = 0;
#endif

// buildings.cpp
uint32_t barn_wall(const Style& s);
// `inside`: with the rooms of interior_of, their openings unglazed.
// `seen`: with the glass set back, for windows with their rooms to lie before it.
Mesh building(const Site& b, SolidParts* solid = nullptr, double roof_snow = 0, bool inside = false, bool seen = false);
Mesh fortification(const Site& b, SolidParts* solid = nullptr);
// The glass of a building, in its own axes: the middle of each pane, the way
// it faces, half its size, and its floor. `shop`: a shop window or a lobby.
struct Pane {
  P3 at, face;
  double half_w, half_h;
  int floor;
  bool shop;
};
std::vector<Pane> panes(const Site& b, bool doors = false);  // `doors`: with these
// The mouth of the chimney over the middle of the house; false without one.
bool flue(const Site& b, P3& mouth);

// lights.cpp
// How near a building has to be for its rooms to be drawn, metres.
constexpr double kInside = 60;
bool seen_inside(const Site& b, const Scene& scene);
// A pane of a building behind which its room is shown.
struct Glimpse {
  size_t site, pane;  // in the sites, and in panes() of that one
  Window window;
};
// Lit windows, rooms and street lamps at the time of weather.state; the panes
// of `shown` that are lit take the colour of their light.
void present_lights(const Context& ctx, const std::vector<Road>& roads, const std::vector<Site>& sites, Scene& scene, std::vector<Glimpse>& shown);

// glimpse.cpp
// Beyond kInside and as far as this, windows show their rooms to who can draw
// that, metres; at most kGlimpsed rooms to a picture, the nearest.
constexpr double kGlimpse = 200;
constexpr size_t kGlimpsed = 24;
using Shells = std::map<std::string, std::shared_ptr<const Mesh>>;  // buildings with their rooms, by plan
// Chooses the panes, and tells the scene what each room looks like.
std::vector<Glimpse> glimpses(const Context& ctx, const std::vector<Site>& sites, Scene& scene, Shells& known);
std::string mesh_key(const Site& b);  // the same for buildings that are alike

// ground.cpp
// Style of the place from the climate band and the height above the sea.
std::string climate_style(const std::string& climate, double elevation);
std::string footprint_issue(const Ground& g, const Site& b, double tol);
void reserve(Ground& g, const Road& r, double pad);
// A level platform under a building with slopes that meet the land around
// it. Its height follows the land, but stays within an easy walk of the road
// `reach` metres from the door. Cells in `keep` and under `others` stay.
void level_site(Context& ctx, const Site& b, const std::vector<uint8_t>& keep, const std::vector<Site>& others, double reach);

class Settlement : public Engine {
 public:
  std::string name() const override { return "settlement"; }
  Json describe() const override;
  Json call(Context& ctx, const std::string& op, const Json& a) override;
  void present(Context& ctx, Scene& scene) override;
  bool tick(Context& ctx, double dt) override;
#ifdef TESSERA_MESH_COLLISION
  void load(Context& ctx, const Json&) override { ctx.records.erase("settlement.colliders"); }
#endif

 private:
#ifdef TESSERA_MESH_COLLISION
  static void build_colliders(Context& ctx);
#endif
  plant::Moss moss_;
  plant::Climbers climbers_;
  Shells shells_;
  void present_climbers(const Context& ctx, const std::vector<Site>& sites, Scene& scene);
  double since_ = 1;  // seconds since the crossings were looked at
  // The cloth of settlement.flags, made anew when the list changes.
  std::vector<body::Flag> flags_;
  std::string flown_;
  static Json raise(Context& ctx, const Json& a, int group);
  void fly(Context& ctx, double dt);
  void present_flags(Context& ctx, Scene& scene);
  static bool span_water(Context& ctx, const std::vector<Road>& roads);
  static std::vector<Site> read_sites(Context& ctx);
  static std::vector<Road> read_roads(Context& ctx);
  static void write(Context& ctx, const std::vector<Site>& sites, const std::vector<Road>& roads);
  static Ground ground(Context& ctx, const std::vector<Road>& roads);
  static int clear_plants(Context& ctx, const std::vector<Site>& added, const std::vector<Road>& roads, size_t first_road);
  static bool on_plants(Context& ctx, const Site& b);
  static bool door_path(const Ground& g, const Site& b, const std::vector<Site>& others, double reach, double width, Road& out);
  static double door_reach(const Site& b, const std::vector<Road>& roads, size_t* which = nullptr);
  Json develop(Context& ctx, const Json& a, std::vector<Site>& sites, std::vector<Road>& roads, int group);
  Json add_road(Context& ctx, const Json& a, std::vector<Site>& sites, std::vector<Road>& roads, int group);
  static Json furnish(Context& ctx, const Json& a, std::vector<Site>& sites, const std::vector<Road>& roads);
  Json place(Context& ctx, const Json& a, std::vector<Site>& sites, std::vector<Road>& roads, int group);
  static void castle(Vec2 at, double yaw, double extent, int floors, int theme, uint32_t seed, bool fortify, int group, std::vector<Site>& out, std::vector<Road>& lanes);
  Json stats(Context& ctx);
};

}  // namespace tessera::settlement
