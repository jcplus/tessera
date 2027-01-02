// Neutral render packets and the procedural mesh builder.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "tessera/kernel/json.hpp"
#include "tessera/kernel/math.hpp"

namespace tessera {

// A skeleton with skin weights and looping motion clips. Joints are listed
// parents first; the rest pose has no rotation, so a joint's rest transform
// is its offset from the parent and the bind pose is a plain translation.
struct Joint {
  std::string name;
  int parent = -1;
  float offset[3] = {0, 0, 0};  // rest position relative to the parent
  // A helper follows `share` of the turn of joint `driver` about `axis`, so
  // that a limb twists along its length. Clips hold its rotation already.
  int driver = -1;
  float share = 0;
  float axis[3] = {0, 1, 0};
};
struct Clip {
  std::string name;
  float duration = 1;            // seconds per loop
  int frames = 0;                // evenly spaced over the loop
  std::vector<float> rotations;  // frames x joints x quaternion (x y z w)
  std::vector<float> root;       // frames x 3: offset added to the first joint
};
// A change of shape that is mixed in by a weight, 0..1, before the joints bend
// the mesh. `arc` is added on top half way, for what has to pass round
// something: 4 w (1 - w) of it.
struct Morph {
  std::string name;
  std::vector<uint32_t> at;                // the vertices it moves
  std::vector<float> move, turn, arc;      // 3 each: metres, change of the normal, metres or none
};
struct Skin {
  std::vector<Joint> joints;
  std::vector<uint16_t> joint_ids;  // 4 per vertex
  std::vector<float> weights;       // 4 per vertex, summing to 1
  std::vector<Clip> clips;
  std::vector<Morph> morphs;
  float give = 0;  // how far it bends in the wind; 0 for what does not
  int clip(const std::string& name) const;  // -1 when missing
  // Weights in the order of `morphs` from {name: 0..1}; empty for none.
  std::vector<float> mix(const Json& weights) const;
};

constexpr float kOpenWater = 2;
constexpr float kLoose = .4f;  // how far below 0 the film of loose dry ground goes; shaders hold 1 / kLoose
constexpr uint32_t kNewVertex = 0xffffffffu;

// How a surface reflects, 0..1 each. Roughness is perceptual: its square is
// the width of the lobe of the reflection. Metal turns the colour into the
// colour of the reflection. Sheen is the grey rim of cloth, fur and dust.
// Specular is the strength of the reflection of glass-like matter (index of
// refraction 1.5, 4% straight on); 0 leaves a plain matte surface.
struct Material {
  float roughness = 1, metal = 0, sheen = 0, specular = 0;
};

// Neutral render packets: what a renderer needs, nothing about how.
struct Mesh {
  std::string name;
  std::vector<float> positions;  // xyz, Y-up, metres
  std::vector<float> normals;    // xyz
  std::vector<float> colors;     // linear rgb
  // Water that mirrors the sky, one value a vertex, or none: 0 dry .. 1 a full
  // film on a surface; open water is kOpenWater, down to 1.55 under foam.
  // Below 0, down to -kLoose, loose dry ground: sand or snow, told apart by colour,
  // with the ripples of the wind and the glitter of ice that a mesh cannot hold.
  // From -0.5 down hosts mark surfaces of their own.
  std::vector<float> film;
  // Material of each vertex, four values as in Material, or none: then
  // `material` holds for the whole mesh.
  std::vector<float> materials;
  // Light that runs through a body, two values a vertex, or none: how strongly
  // the place gives it off, and how far it is from where it is made, 0..1.
  std::vector<float> charge;
  std::vector<float> tangents;  // xyz, the way fibres run, for hair; else none
  Material material;
  std::vector<uint32_t> indices;
  // For a mesh whose vertices come and go from one time to the next: which are
  // the same, kNewVertex for one that was not there before. Else none.
  std::vector<uint32_t> ids;
  std::string from;  // the engine it came from
  bool double_sided = false;
  bool casts_shadow = true;  // false for rain, snow and other effects
  bool glows = false;        // colours are light it gives off, in any light
  bool thin = false;         // light passes through, as in blades of grass: both sides are lit by the normals as they are
  bool steady = false;       // its instances never travel: one at another place is another one
  std::shared_ptr<const Skin> skin;  // set for rigged meshes
  void compute_normals();
};

struct Instance {
  float x = 0, y = 0, z = 0, yaw = 0;
  float sx = 1, sy = 1, sz = 1;
  float r = 1, g = 1, b = 1;  // tint
  int clip = -1;               // rigged meshes: motion clip, -1 for the rest pose
  float time = 0;              // seconds into the clip
  float film = 0;              // added to the film of the mesh
  float lean_x = 0, lean_z = 0;  // metres by which wind pushes the top aside
  float foot_l = 0, foot_r = 0;  // ground height offset (m) under left/right feet for biped IK
  float rise_x = 0, rise_z = 0;  // slope it lies on: metres up for each metre along x and z
  // Radians. A mesh faces +Z: it is rolled first (its right side, -X, goes
  // down), then pitched (its nose goes up), then turned by yaw. One that is
  // pitched or rolled does not lean in the wind.
  float pitch = 0, roll = 0;
  bool tilted() const { return pitch != 0 || roll != 0; }
  std::shared_ptr<const std::vector<float>> mix;  // weights of the morphs, or none
};

// Something that shines at night: a lit pane or a lamp. `color` is what the eye
// sees of it, linear and possibly above 1; `cast` is the light it throws on
// what faces it one metre off, as a multiple of that colour. One without a size
// only casts light.
struct Lamp {
  float at[3] = {0, 0, 0};
  float color[3] = {1, 1, 1};
  float face[3] = {0, 0, 0};  // outward normal of a pane, level; 0 for a lamp that shines all round
  float half_w = .1f, half_h = .1f;
  float cast = 0, reach = 0;  // reach: metres at which its light has died away; 0 for none
  // A beam, for one that does not shine all round: the way it points, half the
  // angle at which the bright middle has halved and half the angle of the weak
  // light about it, radians; spill 0 for none.
  float way[3] = {0, 0, 0}, hot = 0, spill = 0;
  // A room that holds the light of one that shines all round: its middle, half
  // its sizes, and the cosine and sine of the way it is turned; no size, none.
  float within[8] = {0, 0, 0, 0, 0, 0, 1, 0};
  int body = 0;               // the one in physics.bodies that carries it, 0 for none
  bool still = false;         // whether that one stays where it is
  float mount[6] = {0, 0, 0, 0, 0, 0};  // least and greatest corner of that one
  std::string from;           // the engine it came from
};

// A window with a room behind it, which a renderer draws from what it holds of
// the room of that name. It shows `part` of the room's opening, u0 v0 u1 v1
// from the top left.
struct Window {
  float at[3] = {0, 0, 0};    // middle of the pane
  float face[3] = {0, 0, 1};  // outward normal, level
  float width = 1, height = 1;
  float part[4] = {0, 0, 1, 1};
  float gain[3] = {1, 1, 1};  // of the colour of the room
  float glass = 1;            // 0 for none .. 1 a pane that mirrors the sky
  float day = 0;              // share of the light of the sky added to the gain
  std::string room;
  std::string from;           // the engine it came from
};

// A room that a renderer has to photograph before windows can show it: the
// opening in the axes of the mesh, which is a building with its rooms.
struct RoomView {
  float at[3] = {0, 0, 0};    // middle of the opening, the room's wall inside
  float face[3] = {0, 0, 1};  // the way out of the room, level
  float width = 1, height = 1, depth = 1;
  std::shared_ptr<const Mesh> mesh;
};

// Smoke and flames as a box of cells, x running fastest, then y, then z.
struct Volume {
  std::string name;
  int n[3] = {0, 0, 0};
  float at[3] = {0, 0, 0}, cell = 1;  // the least corner and the size of a cell, metres
  float albedo = .8f;                 // share of the light smoke meets that it sends on
  float risen = 0;                    // metres the gas has gone up since the start, for its fine shapes
  // 3 to a cell: what it takes from a beam, 1/m; kW/m3 burning there; kelvin
  // above the air.
  std::vector<float> cells;
};

struct Scene {
  std::vector<Mesh> meshes;
  std::vector<Lamp> lamps;
  std::vector<Volume> volumes;
  std::vector<Window> windows;
  std::map<std::string, RoomView> rooms;  // by the name windows give them
  bool sees_rooms = false;                // whether the asker can draw windows
  // Instances reference a mesh by name. A mesh with no instances is drawn once
  // at the origin.
  std::map<std::string, std::vector<Instance>> instances;
  // What the asker can do with; empty for all. A name that ends in * stands
  // for all that begin so. Engines may leave out the rest, but need not.
  std::vector<std::string> engines, names;
  // Where it is looked at from, if known, for what is drawn finer near by.
  bool has_eye = false;
  double eye[3] = {0, 0, 0};
  // The way the view looks and the cosine of the half angle of a cone that
  // holds it; -1 for all round.
  double look[3] = {0, 0, 0}, cone = -1;
  // Radians that a pixel of the picture spans, 0 if not known: what has moved
  // by less than half of one since it was last made may stay as it was.
  double pixel = 0;
  bool from_engine(const std::string& id) const;
  bool wants(const std::string& name) const;
  std::string from;  // the engine at work
  Mesh& add(Mesh m) {
    m.from = from;
    meshes.push_back(std::move(m));
    return meshes.back();
  }
  void shine(Lamp l) {
    l.from = from;
    lamps.push_back(std::move(l));
  }
  void glaze(Window w) {
    w.from = from;
    windows.push_back(std::move(w));
  }
  const Mesh* find(const std::string& name) const;
};

// Lamps as a mesh that glows, at their true size, for files.
Mesh lamp_mesh(const std::vector<Lamp>& lamps);

// Joint transforms of a pose: per joint the local rotation (x y z w) and the
// world matrix (column-major 4x4) in model space.
struct Pose {
  std::vector<float> local;  // joints x 4
  std::vector<float> world;  // joints x 16
  float root[3] = {0, 0, 0};
};
Pose pose_of(const Skin& skin, int clip, double time);
// Analytical two-bone leg IK for biped rigs: lowers the pelvis and bends
// thighs, shins and ankles so each foot meets its ground offset.
void solve_foot_ik(const Skin& skin, Pose& pose, float foot_l, float foot_r);
// Skinned positions and normals of a rigged mesh in a pose.
void posed(const Mesh& m, const Pose& pose, std::vector<float>& positions, std::vector<float>& normals, const std::vector<float>* mix = nullptr);

// Procedural mesh builder shared by engines that model their own props.
// Colours are given in sRGB hex and stored linear.
struct MeshBuilder {
  Mesh m;
  void vertex(double x, double y, double z, const double c[3]);
  static void rgb(uint32_t hex, double f, double out[3]);
  // Lumpy ellipsoid; colour blends from low (bottom) to high (top).
  void lobe(double cx, double cy, double cz, double rx, double ry, double rz, uint32_t low, uint32_t high, Rng& r, int seg = 9);
  void cone(double cx, double y0, double cz, double r0, double r1, double h, uint32_t col, uint32_t tip, int seg = 9);
  // Axis-aligned box from its centre and full sizes, flat shaded. Ends that
  // stand on or in something else can be left out.
  enum Open { kClosed = 0, kNoTop = 1, kNoBottom = 2 };
  void box(double cx, double cy, double cz, double sx, double sy, double sz, uint32_t col, int open = kClosed);
  Mesh done(const std::string& name);
};

}  // namespace tessera
