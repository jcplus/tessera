// Climbers: ivy and creepers that hold on to walls and rock by themselves.
// Their runners feel their way over the surface itself, step across ledges,
// turn corners and keep clear of windows and doors.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "tessera/kernel/context.hpp"
#include "tessera/kernel/scene.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera::plant {

inline const char* const kClimbers[] = {"ivy", "boston_ivy", "virginia_creeper"};
constexpr int kClimberKinds = 3;
inline const char* const kSupports[] = {"building", "rock", "stone"};
enum { kOnBuilding, kOnRock, kOnStone };
constexpr double kLongest = 20;  // metres a runner may come from its root
constexpr double kRootReach = 2.5;  // metres from a root to what it climbs

// A row of flora.climbers.
struct Climber {
  int kind = 0;
  double x = 0, z = 0, length = 4, density = 1;  // length: metres its runners have come
  uint32_t seed = 1;
  int on = kOnBuilding;
};
std::vector<Climber> read_climbers(const Context& ctx);
enum { kGreen, kAutumn, kBare };
int climber_season(const Context& ctx);

// Metres a place keeps from what must stay free, 0 or less where nothing may grow.
using ClimbRoom = std::function<double(V3 at, V3 out)>;

// Climbers as drawn, kept until they, their support or the eye change. Longer
// ones hold all that shorter ones held, in the same places.
class Climbers {
 public:
  // `host` makes the surface, standing in the world as it is; it is only asked
  // for when `mark`, which tells one surface from another, or the plant changed.
  void add(const Context& ctx, Scene& scene, int number, const Climber& c, int season, uint64_t mark, const std::function<Mesh()>& host, const ClimbRoom& room);
  void sweep();  // forgets those not added since the last call

 private:
  struct Node {
    V3 at, out, way;
    double s = 0;  // metres of runner from the root
    int parent = -1, rank = 0;
    uint32_t key = 0;
  };
  struct Leaf {
    V3 foot, aim, out;
    double size = 0, tone = 0, turn = 0, s = 0;
    uint32_t key = 0;
  };
  struct Kept {
    uint64_t mark = 0, drawn = 0;
    bool used = false;
    std::vector<Node> nodes;
    std::vector<Leaf> leaves;
    Mesh stems, blades;
  };
  static void grow(const Context& ctx, Kept& k, const Climber& c, const Mesh& host, const ClimbRoom& room);
  static void draw(Kept& k, const Climber& c, const double* eye, int season);
  std::map<std::string, Kept> kept_;
};

}  // namespace tessera::plant
