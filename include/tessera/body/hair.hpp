// Hair that is combed, hangs and swings: roots spread over the scalp, guide
// hairs that move by their weight, their set, the air and the body they lie
// on, and three ways to draw what they carry: single strands, cards, or the
// pointed tufts of drawn figures.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "tessera/body/drape.hpp"
#include "tessera/kernel/design.hpp"
#include "tessera/kernel/json.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera::body {

// Air at a place, m/s.
using Air = std::function<V3(V3)>;

// Lengths are for someone 1.75 m tall and grow with the wearer.
struct HairCut {
  std::string style = "strands";  // strands, cards or tufts
  std::string look;             // natural | drawn, empty: as its style is commonly seen
  bool drawn() const { return look.empty() ? style == "tufts" : look == "drawn"; }
  std::string tie = "none";       // none, tail or twin
  double length = .3;             // metres
  double density = .6, volume = .4, wave = .15, curl = 0, fringe = .5, stiff = .4, clump = .45;  // 0..1 each
  double part = .3;               // -1..1: where it parts, from the right side to the left
  int color = -1;                 // sRGB; -1 for that of the body
};
HairCut read_hair(const Json& j);  // throws on what it does not know
Json describe(const HairCut& c);
Json describe_hair();

class Hair {
 public:
  Hair(const Design& wearer, const HairCut& cut);
  ~Hair();
  Hair(Hair&&) noexcept;
  // Moves on by dt with the wearer; the first call lets it settle.
  void step(double dt, const Pose& pose, const Stance& at, const Air& air);
  void carry(const Stance& to);
  // `eye` turns strands to who looks, nullptr for none; level 0 is the finest.
  void draw(MeshBuilder& to, int level, const V3* eye) const;
  bool settled() const;
  // For measuring: guides as rows of points, their set length between two of
  // them, and how deep the worst of them is in the skin.
  const std::vector<V3>& guides() const;
  int points() const;
  double pitch(int guide) const;
  double sunk() const;
  std::vector<V3> roots() const;  // of the drawn hair, on the standing body

 private:
  struct Impl;
  std::unique_ptr<Impl> it_;
};

}  // namespace tessera::body
