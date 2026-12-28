// Snow thrown into the air: a crown of tongues where something lands, sprays
// from what ploughs through, and the fine dust that hangs, rolls and billows.
#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "tessera/kernel.hpp"

namespace tessera::effects {

// A box of air in cells that holds a wind and the dust it carries. The wind is
// kept from piling up; swirls that the cells blur away are put back.
class Dust {
 public:
  static constexpr int kX = 48, kY = 20, kZ = 48;
  static constexpr double kCell = .12;  // metres
  // The air within about r of a place takes on `way` and leaves the middle at
  // `out` m/s; `amount` of dust is added there.
  struct Push {
    V3 at, way;
    double r = 0, out = 0, amount = 0;
  };
  void push(const Push& p) { pushes_.push_back(p); }
  bool busy() const { return quiet_ < 9 || !pushes_.empty(); }
  void step(const Context& ctx, double dt, V3 wind);
  void clear();
  void present(Scene& scene) const;
  double total() const;    // of dust, in cubic metres of the thickest
  double leak() const;     // the most air that piles up in a cell, 1/s
  double thick(V3 p) const;
  Json save() const;
  void load(const Json& s);

 private:
  using Field = std::vector<float>;
  static constexpr size_t kCells = size_t(kX) * kY * kZ;
  static size_t at(int x, int y, int z) { return size_t((z * kY + y) * kX + x); }
  void place(const Context& ctx);  // the box about what is pushed next, and what stands in it
  static float blend(const float* f, double x, double y, double z);
  double corner_[3] = {0, 0, 0};
  bool placed_ = false;
  double quiet_ = 1e3, age_ = 0;
  std::vector<Push> pushes_;
  Field wind_[3], dust_, press_, rode_[2][3];  // rode: how far the fine shapes have come
  std::vector<uint8_t> solid_;
};

class Powder {
 public:
  // Something lands: it leaves as a crown.
  void splash(V3 at, double r, double power, double amount);
  // Something goes through snow `deep` metres under its surface.
  void plough(V3 at, V3 speed, double r, double deep, double dt);
  // A load slides off a bough that points along `turn` and is `size` long.
  void fall(V3 at, double turn, double size, double load);
  void kick(V3 at, V3 heading, double speed);
  // What bodies, feet and boughs did since the last time, then the flight.
  void tick(const Context& ctx, double dt);
  bool busy() const { return dust_.busy() || !grains_.empty() || !clods_.empty() || !lumps_.empty(); }
  void present(const Context& ctx, Scene& scene) const;
  void clear() { *this = Powder(); }
  size_t flying() const { return grains_.size() + clods_.size(); }
  const Dust& dust() const { return dust_; }
  Json save() const;
  void load(const Json& s);

 private:
  struct Bit {  // where, when and how fast it began; its path follows from that
    V3 at, way;
    double born = 0, luck = 0, lands = -1;
  };
  struct Lump { V3 at, way; double size = 0, left = 1; };
  static constexpr size_t kGrains = 9000, kClods = 900, kLumps = 140;
  void grain(V3 at, V3 way);
  void clod(V3 at, V3 way);
  void lump(V3 at, V3 way, double size) { if (lumps_.size() < kLumps) lumps_.push_back({at, way, size, 1}); }
  double dice() { return draw_from(seed_); }

  std::vector<Bit> grains_, clods_;
  std::vector<Lump> lumps_;
  Dust dust_;
  std::unordered_map<int, bool> in_;  // bodies that were in the snow last time
  uint32_t seed_ = 3;
  double clock_ = 0, step_ = 0, shed_ = 0, stepped_ = 0;
  V3 wind_;
};

}  // namespace tessera::effects
