// Ridden animals: a mount that keeps to a route, its rider, what flies from
// the two of them and the dust their feet raise; and living forms that move
// where they are put.
#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "tessera/body/body.hpp"
#include "tessera/body/drape.hpp"
#include "tessera/body/garment.hpp"
#include "tessera/kernel/context.hpp"
#include "tessera/kernel/math.hpp"
#include "tessera/kernel/slump.hpp"

namespace tessera::fauna {

// Length, width and height of the trunk with head and legs, and how high its
// middle is over the place of the animal.
inline std::array<double, 4> room_of(const Design& d) {
  if (d.type == "winged") return {d.get("body"), .45 * d.get("body"), .45 * d.get("body"), 0};
  if (d.type == "finned") return {d.get("length"), d.get("width") * d.get("length"), d.get("depth") * d.get("length"), 0};
  if (d.type == "equine") {
    const double high = d.get("height"), wide = .36 * high;
    return {(d.get("length") + .35 * d.get("neck")) * high, wide, high, high / 2};
  }
  const double high = d.get("height"), wide = 2 * d.get("girth") * d.get("length");
  return {d.get("length") + wide + .5 * d.get("neck") * d.get("length"), wide, high, high / 2};
}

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

// Bodies that stay where they are put, or on what carries them, and go through
// their motion there.
class Forms {
 public:
  // {id, of, position, up, ahead, body, clip, vigor, phase, slime, down, roam, range, remove} -> {id, seconds}
  Json set(Context& ctx, const Json& a);
  // {at, ids, reach, rest, remove}: larvae spit acid at a body that comes near.
  Json provoke(const Context& ctx, const Json& a);
  void clear() { forms_.clear(), foe_ = 0; }
  bool empty() const { return forms_.empty(); }
  void step(Context& ctx, double dt);
  void present(const Context& ctx, Scene& scene);  // where what carries them is by now
  void publish(Context& ctx) const;
  Json save() const;
  void load(const Json& s);

 private:
  struct Form {
    int id = 0, of = 0;  // of: the body in physics.bodies that carries it, 0 for none
    Design design;
    std::string clip;
    double vigor = .6, phase = 0, effort = 1;
    double pace = 1;  // of its motion, against what its size gives it
    int hold = 0;  // what of it stays where it is put: 0 its middle, 1 its head, -1 its hind end
    V3 up{0, 1, 0}, ahead{0, 0, 1};           // in the axes of what carries it
    V3 at, nose{0, 0, 1}, top{0, 1, 0};       // where it is now
    double slime = 0;                         // 0..1, how much of it runs over it
    V3 down;                                  // the way that runs, in its own axes; nought for as it lies
    std::shared_ptr<body::Slime> coat;
    std::shared_ptr<body::Film> film;  // given from outside; else what grime says of the body that carries it
    // How soft it is: Pa, 0 for one that keeps its shape. rest: how its weight
    // bears on it, 0 as it lies, 1 on a floor, 2 held at both ends, 3 hanging.
    double firm = 0, floor = -1;  // floor: m from its middle down to what bears it, below 0 to be found
    int rest = 0;
    // One that gets about by itself: how often, and how far from where it began.
    double roam = 0, range = 3, wait = 0, turn = 0;  // wait: s until it sets out; turn: heading it makes for
    double side = 1;                                 // it rolls over this side
    bool again = false;                              // sets out again as soon as it has rolled
    V3 home;
    uint32_t dice = 1;
    // One that swims round a closed way by itself: places it goes through, m/s,
    // and how far along it is, 0..1 of a place to the next, counted up.
    std::vector<V3> way;
    double speed = 0, along = 0;
    // Drawn together, mouth open at the head, at the other end: 0..1.
    V3 strain;
    // As it spits: 0 at rest, 1 works itself up, 2 spits, 3 spent; s in that.
    int mood = 0, end = 1;  // end: 1 the head, -1 the other
    double felt = 0;
    V3 aim;                 // m/s at which it leaves the mouth
    bool roused = false;    // one of those that spit
  };
  struct Spit { int of = 0, form = 0; V3 at, v; double volume = 0; };
  Slump given(const Context& ctx, const Form& f) const;
  std::shared_ptr<const body::Film> film_of(const Context& ctx, const Form& f) const;
  static void swim(Form& f, double dt);
  V3 mouth(const Context& ctx, const Form& f, int end) const;
  void rouse(const Context& ctx, Form& f, double dt);
  void turn_to(const Context& ctx, Form& f) const;
  void wander(Form& f, double was);  // after its phase went on from `was`
  bool follow(const Context& ctx, Form& f) const;  // false when what carried it is gone
  std::vector<Form> forms_;
  std::vector<Spit> spits_;
  int foe_ = 0;  // the body they spit at, 0 for none
  double near_ = 1, rest_ = 7;
  int next_ = 1;
  double clock_ = 0;
};

}  // namespace tessera::fauna
