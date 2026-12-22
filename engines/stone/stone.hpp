// Loose stones on the ground and bare rock in it.
#pragma once

#include <cstdint>
#include <cstring>
#include <memory>
#include <unordered_map>
#include <vector>

#include "tessera/kernel.hpp"
#include "tessera/kernel/shape.hpp"
#include "tessera/rock/rock.hpp"

namespace tessera::stone {

inline const char* const kForms[] = {"boulder", "block", "slab", "shard", "pebble"};
enum { kBoulder, kBlock, kSlab, kShard, kPebble, kForms_ };
inline const char* const kRocks[] = {"granite", "sandstone", "limestone"};
constexpr int kWears = 4;             // steps from freshly broken to rounded
constexpr uint32_t kVariants = 4;
constexpr double kLarge = .5;         // metres; smaller stones lie level and do not carry others

struct Stone {
  int form = kBoulder, rock = 0, wear = 0, variant = 0;
  double x = 0, z = 0, size = 1, yaw = 0;  // size: length in metres
  double stands = 0;                       // metres above the ground around it when it was laid
};

// The mesh a stone is drawn with and rests on; finer for larger stones.
std::shared_ptr<const Mesh> mesh_of(const Stone& s, const std::vector<Design>& looks);

// How a stone lies: its axes in the world, and what holds it.
struct Rest {
  V3 at;                      // middle
  V3 axes[3];                 // images of the mesh's x, y, z
  double top = 0, bottom = 0;
  int on = 0;                 // stones it lies on
  bool firm = false;          // held on every side of its middle
  V3 place(const float* p, double size) const { return at + (axes[0] * p[0] + axes[1] * p[1] + axes[2] * p[2]) * size; }
};

// Lays stones down one after another: each turns with what is below it and
// sinks until it touches, on the ground or on stones laid before.
class Bed {
 public:
  Bed(const Context& ctx, const std::vector<Design>& looks) : ctx_(ctx), looks_(looks) {}
  Rest rest(const Stone& s) const;
  void lay(const Stone& s, const Rest& r);
  bool clear(double x, double z, double radius) const;  // no large stone within

 private:
  // Highest and lowest surface of a stone over a grid across its bounds.
  struct Profile {
    static constexpr int kSide = 14;
    double x0, z0, dx, dz;
    float low[kSide * kSide], high[kSide * kSide];
  };
  struct Laid {
    Profile shape;
    double x, z, radius;
  };
  Profile profile(const Mesh& m, const Rest& r, double size) const;
  static int key(double x, double z) { return int(std::floor(z / 4)) * 65536 + int(std::floor(x / 4)); }
  const Context& ctx_;
  const std::vector<Design>& looks_;
  std::vector<Laid> laid_;
  std::unordered_map<int, std::vector<int>> near_;
  double widest_ = 0;
};

// Where a stone let go at (x, z) comes to rest: it gains speed while the
// ground is steeper than its friction and loses it where it is not.
struct Roll {
  double x, z, path, yaw;  // path: metres travelled; yaw: last heading
};
Roll roll(const Context& ctx, double x, double z, double size, double friction, Rng& random);

// Metres to raise the ground by: up to `height` along one side of a line, with
// a face 1.5 metres wide, running out over `back` metres behind it.
std::vector<float> step_up(int n, const std::vector<Vec2>& path, double height, double back, bool left, uint32_t seed);
// The same for a whole area, with a face all around.
std::vector<float> step_around(int n, const std::vector<Area>& cells, double height, uint32_t seed);
// Marks ground steeper than `steep` (rise per metre) as bare rock in
// stone.face; returns the grid points marked.
int bare(Context& ctx, const std::vector<uint8_t>& where, double steep, double relief, int rock);

// The mesh of all rock faces, kept until the ground or the rock changes.
// The way across the beds of the region, from stone.bedding; upright without.
V3 bed_up(const Context& ctx);

class Faces {
 public:
  const Mesh& mesh(const Context& ctx);

 private:
  uint64_t key_ = 0;
  Surface surface_;
  Shaded shaded_;
  Mesh mesh_;
};

}  // namespace tessera::stone
