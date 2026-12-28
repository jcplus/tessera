// Snow that lies: what the wind makes of it, and what presses into it. Its
// surface is a height over the ground of each sample, about nought.
#pragma once

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "tessera/kernel.hpp"

namespace tessera {

// Drifts: long ramps on the side the wind comes from and steep faces behind,
// ledges worn into hard snow, hollows and tails about trees. They grow while
// it blows and lie smooth under snow that falls in still air.
class Drifts {
 public:
  // Takes in the wind and the snow that fell, metres, over so many game hours.
  void tick(Context& ctx, double hours, double fell);
  void tell(Context& ctx) const;  // terrain.drifts
  double height(const Context& ctx, double x, double z) const;  // metres; 0 on thin snow
  double worn() const { return worn_; }
  double toward() const { return toward_; }
  void clear() { *this = Drifts(); }
  Json save() const;
  void load(const Json& s);

 private:
  static constexpr int kSide = 8;  // samples to a metre
  using Tile = std::array<float, (kSide + 1) * (kSide + 1)>;
  struct Trunk { double x, z, r; };
  void trees(const Context& ctx);

  double toward_ = .38, worn_ = 0;  // radians in map axes; 0 smooth .. 1
  double shown_ = .38;              // the way of the drifts in `tiles_`
  std::vector<Trunk> trunks_;
  std::unordered_map<int, std::vector<int>> near_;  // cell -> trunks whose snow reaches it
  size_t wood_ = 0;
  mutable std::unordered_map<int, Tile> tiles_;
};

// What bodies plough: how far the snow has moved up or down, how firm it was
// packed and how much lies loose on it. Banks too steep to stand slide, and
// snow that falls or blows fills the hollows, soonest behind what gives shelter.
class Powder {
 public:
  static constexpr int kSide = 32;  // cells to a metre
  // A round body on its way from one place to another; `y` is its middle.
  void plough(const Context& ctx, const Drifts& drifts, V3 from, V3 to, double r);
  void slide(double dt);
  // `amount` of snow comes to rest, 1 fills a hollow of 3 cm in the open; toward: the way of the wind, share: 0 calm .. 1
  void bury(double amount, double toward, double share);
  void thaw(const Context& ctx);  // no more is pressed than there is
  double height(double x, double z) const;
  double firm(double x, double z) const { return read(x, z, 1); }
  double loose(double x, double z) const { return read(x, z, 2); }
  const std::vector<int> cells() const;  // those of the map that are changed, in order
  bool empty() const { return tiles_.empty(); }
  size_t size() const { return tiles_.size(); }
  void clear() { tiles_.clear(), filling_ = 0; }
  Json save() const;
  void load(int n, const Json& s);

 private:
  struct Tile {
    std::array<std::array<float, kSide * kSide>, 3> v{};  // moved, firm, loose
    std::vector<float> holds;                             // how steep it can stand, rise over run
    double moving = 0;                                    // seconds of sliding left
    uint64_t seen = 0;
  };
  static uint64_t key(int x, int z) { return uint64_t(uint32_t(z)) << 32 | uint32_t(x); }
  Tile* tile(int x, int z) { const auto it = tiles_.find(key(x, z)); return it == tiles_.end() ? nullptr : &it->second; }
  const Tile* tile(int x, int z) const { const auto it = tiles_.find(key(x, z)); return it == tiles_.end() ? nullptr : &it->second; }
  float cell(int i, int j, int what) const;
  double read(double x, double z, int what) const;

  std::unordered_map<uint64_t, Tile> tiles_;
  uint64_t turn_ = 0;
  double filling_ = 0;
  int n_ = 0;
};

}  // namespace tessera
