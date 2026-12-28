// Prints that soles and hooves leave in snow, furrows that bodies plough
// through it and the drifts the wind makes: pressed in, filled by new snow and
// by what blows, gone with what melts, and drawn by dividing the ground.
#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "powder.hpp"

namespace tessera {

class Tracks {
 public:
  struct Print {
    float x = 0, z = 0, yaw = 0;    // the middle of the sole, and where its toes point
    float length = .27f, width = .1f;
    float depth = 0;                // metres below the snow about it
    float snow = 0;                 // how deep that lay when last seen
    bool right = false, hoof = false;
  };

  // Presses a sole in where snow lies on open ground; how deep, 0 for none.
  double press(const Context& ctx, Print p);
  // Takes in the steps people have made since and what the weather did.
  void tick(Context& ctx, double dt);
  // The ground that holds prints, in cells of a metre divided finely near the
  // eye and not at all far from it. `ground` has a vertex for each grid
  // sample; `cut` is set to 1 for the cells drawn here.
  Mesh draw(const Context& ctx, const Mesh& ground, const Scene& scene, std::vector<uint8_t>& cut) const;
  void clear() { prints_.clear(), cells_.clear(), powder_.clear(), drifts_.clear(), rolls_.clear(), hooves_.clear(), lain_.clear(); }
  size_t size() const { return prints_.size(); }
  size_t ploughed() const { return powder_.size(); }
  double worn() const { return drifts_.worn(); }
  Json save() const;
  void load(Context& ctx, const Json& s);

 private:
  struct Roll { V3 at; bool seen; };                 // where a body last pressed
  struct Hoof { double x, z, gone; int side; };      // an animal: metres since its last step
  void sort(int n);
  void bodies(const Context& ctx);
  void animals(const Context& ctx);
  void firm(Context& ctx);  // terrain.firm: what bears a load

  std::vector<Print> prints_;                       // the oldest first
  std::unordered_map<int, std::vector<int>> cells_;  // cell -> prints that reach into it, the oldest first
  int n_ = 0;
  double seen_ = 0;  // number of the last step taken in
  Drifts drifts_;
  Powder powder_;
  std::unordered_map<int, Roll> rolls_;
  std::vector<Hoof> hooves_;
  std::vector<float> lain_;  // the snow and the land when terrain.firm was last made
  double clock_ = -1, mean_ = 0;  // game seconds; mean depth of snow
};

}  // namespace tessera
