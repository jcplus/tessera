// What time does to a surface, worked out step by step: each step starts from
// what the one before it left, so that a flake that fell lets the water in, the
// water feeds the crack, and the crack brings down the next flake.
#pragma once

#include <memory>
#include <random>
#include <vector>

#include "tessera/kernel/json.hpp"
#include "tessera/kernel/loom.hpp"

namespace tessera::grime {

class Wear {
 public:
  static constexpr int kComps = 9;
  struct Stuff {
    const char* id;
    double dense, bears;    // kg/m3, Pa of its own weight at which it is hard put
    double drinks, fades;   // how it takes up water, how light bleaches it
    double skin;            // years its skin lasts, soaked through
    double rots, rusts, limes, grows;  // how fast it is eaten where it is bare, rusts, sweats out lime, bears moss
    double cracks, apart;   // how readily it cracks, m between cracks
    double along;           // 1: cracks keep to its grain, which runs across
  };
  static const Stuff& stuff(const std::string& id);

  explicit Wear(const Json& args);
  void change(const Json& args);  // another room from now on: damp, open, dust, load
  void age(const Json& args);     // so many years or hours more, and what is other from then on
  void rows(std::vector<float>& out) const;
  Json told() const;
  Json save() const;
  static Wear load(const Json& j);

  double years() const { return years_; }

 private:
  struct Tip { double x, y, way, left; int id; };
  struct Piece { float x0, y0, x1, y1, born; };
  size_t at(int x, int y) const { return size_t(Loom::wrap(y, n_)) * size_t(n_) + size_t(Loom::wrap(x, n_)); }
  double dice() { return double(rng_()) / 4294967296.; }
  void go(double years, int steps);
  void soak(double dt);
  void run(double dt);
  void crack(double dt);
  void shed(double dt);
  void settle(double dt);
  void lay_out();

  const Stuff* of_ = nullptr;
  int n_ = 256;
  bool floor_ = false;
  double size_ = 4, tall_ = 1, damp_ = .5, open_ = .3, dust_ = .5, load_ = 0, years_ = 0, owed_ = 0;
  int seed_ = 1, steps_ = 0;
  std::mt19937 rng_{1};
  // For each cell. rough, soft: how it was made. life: years its skin has left.
  std::vector<float> rough_, soft_, life_, skin_, lost_, wet_, dirt_, rust_, lime_, moss_, track_;
  std::vector<int> split_;  // the crack that goes through it, 0 none
  std::vector<Tip> tips_;
  std::vector<Piece> pieces_;
  std::vector<std::pair<int, int>> leaks_;
  std::vector<Json> log_;
};

}  // namespace tessera::grime
