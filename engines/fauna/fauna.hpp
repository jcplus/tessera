// Ridden animals: a mount that keeps to a route, its rider, what flies from
// the two of them and the dust their feet raise.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "tessera/body/body.hpp"
#include "tessera/body/drape.hpp"
#include "tessera/body/garment.hpp"
#include "tessera/kernel/context.hpp"
#include "tessera/kernel/math.hpp"

namespace tessera::fauna {

class Riding {
 public:
  // {path, speed, loop, at, horse, rider, cloth, mane} -> {id}
  Json add(Context& ctx, const Json& a);
  // {id, speed} -> {id}: the mount gathers or loses speed to it
  Json pace(const Json& a);
  // {id} or nothing for all -> {removed}
  Json dismiss(const Json& a);
  void clear();
  bool empty() const { return mounts_.empty(); }
  void step(Context& ctx, double dt);
  void present(Scene& scene) const;
  void publish(Context& ctx) const;
  Json save() const;
  void load(Context& ctx, const Json& s);

 private:
  struct Mount {
    int id = 0;
    std::vector<Vec2> path;
    std::vector<double> along;  // metres to each point of the path
    double speed = 9, v = 0, s = 0, phase = 0;
    bool loop = false, mane = true;
    std::vector<body::Garment> worn;  // loose clothes of the rider
    Design horse, rider;
    bool ridden = true;
    // Where it is now.
    body::Stance stance, seat;
    body::Pace pace;
    body::Tack tack;
    double time = 0, rider_time = 0;
    std::shared_ptr<const Mesh> horse_mesh, rider_mesh;
    std::unique_ptr<body::Outfit> outfit;
  };
  struct Speck {
    V3 at, v;
    double age, life, size;
  };

  void place(Context& ctx, Mount& m, double dt);
  void dress();  // hair for all mounts
  Pose horse_pose(const Mount& m) const;
  Pose rider_pose(const Mount& m) const;

  std::vector<Mount> mounts_;
  std::vector<Speck> dust_;
  body::Drape drape_;
  int next_ = 1;
  uint32_t seed_ = 1;
  double clock_ = 0;
  bool dressed_ = false;
};

}  // namespace tessera::fauna
