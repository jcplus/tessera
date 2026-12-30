// Shallow water seen from near by: a fine window over the coarse grid in which
// feet and bodies raise waves that run over the real depth, turn back at the
// rim and die away, with the crowns, sheets and drops they throw up, the foam
// they leave and the sunlight that the waves gather on the bed.
#pragma once

#include <vector>

#include "tessera/kernel.hpp"

namespace tessera::hydro {

// Small unevenness of the bed, metres about nought: it draws the rim of a
// puddle. The live renderer draws it by the same law.
double relief(double x, double z);

class Ripples {
 public:
  // {x, z, size, cell, follow} or {remove}
  Json set(const Context& ctx, const Json& a);
  bool on() const { return n_ > 0; }
  bool coastal_froth() const { return on() && shore_spray_; }
  void step(Context& ctx, double dt);
  void clear(Context& ctx);
  void draw(Scene& scene) const;  // the sheets in the air
  Json save() const;
  void load(Context& ctx, const Json& s);

 private:
  struct Drop { double x, y, z, vx, vy, vz, r, age; };
  struct Tread { int id; double x, z, gone; int side; double bow; };  // someone in it: metres since the last step, seconds to the next bow sheet
  // Spray that leaves the crown a little after the blow.
  struct Burst { double at, angle, lift, spread; int count; bool middle; };
  // Something struck the water: a hollow and a ring round it, which falls shut
  // and springs back. Worked out at the size of a fist and drawn at `size`
  // times that; its speeds and times go with the root of the size.
  struct Hit {
    double x, z, power, phase, radius, speed, period, size, age;
    bool entry, back;  // a body went in, not a drop or a foot; the hollow has sprung back
    std::vector<Burst> bursts;
  };
  // The sheet of water that a blow throws up, as columns that follow the rim
  // and rows that leave the water one after another. It thins as it spreads
  // and tears where it was weak; what tears off flies on as drops.
  static constexpr int kAround = 192, kRows = 17;
  struct Column { double nx, nz, lift, side, spread, start, end, offset, arc, finger; bool live; };
  struct Sheet {
    double x, z, power, phase, radius, speed, size, age;
    bool entry, bow;
    double nx, nz, vx, vz;                           // the way of a bow sheet and its speed
    std::vector<Column> columns;
    std::vector<float> strong, edge, from, at, last;  // seconds it holds; what is left; start and speed; place now, 7 each; level at each column
    std::vector<uint8_t> born;
  };
  void place(const Context& ctx, double x, double z);
  void level(Context& ctx);                                          // the still surface, carried on under the rim
  double deep(const Context& ctx, double x, double z) const;
  double top(const Context& ctx, double x, double z) const;          // the surface with its waves
  double random();
  void push(double x, double z, double r, double metres_per_s);      // a round patch of the surface
  void kick(double x, double z, double r, double metres_per_s, double air);  // one way only: water goes in or out
  void drag(double x, double z, double r, double vx, double vz, double vy, double share);
  void strike(double x, double z, double power, double size, bool entry);
  void work(const Context& ctx, double dt);                          // blows: spring back, crest, spray
  void crest(const Hit& hit);
  void burst(const Context& ctx, const Hit& hit, const Burst& b);
  void cast(Sheet& s) const;
  void cast(const Hit& hit);
  void fly(const Context& ctx, double dt);
  void shore_spray(Context& ctx, double dt);
  bool hang(const Context& ctx, Sheet& s, double dt);
  void run(double dt);                                               // the waves
  void focus(const Context& ctx);
  void publish(Context& ctx) const;

  int n_ = 0, follow_ = 0, x0_ = 0, z0_ = 0;  // its least corner, in cells
  double cell_ = .08, age_ = 1e9;
  std::vector<float> up_, speed_, depth_, foam_, crest_, light_;
  bool shore_spray_ = false;
  double shore_foam_gain_ = 1;
  std::vector<float> shore_level_;
  std::vector<Drop> drops_;
  std::vector<Tread> treads_;
  std::vector<Hit> hits_;
  std::vector<Sheet> sheets_;
  std::vector<int> in_;  // bodies that are in the water
  uint32_t dice_ = 1;
};

}  // namespace tessera::hydro
