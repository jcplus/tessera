// What the sound engine is made of: short sounds worked out whole as they
// begin (make.cpp), and even ones that run on (bed.cpp). Nothing is recorded.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "tessera/kernel.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera::sound {

constexpr double kPi = 3.14159265358979;

// A filter of second order over the last two samples.
struct Filter {
  enum Kind { Low, High, Band };
  double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
  void set(Kind kind, double hz, double q, double rate);
  double operator()(double x) {
    const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
    x2 = x1, x1 = x, y2 = y1, y1 = y;
    return y;
  }
};

// One sound at a metre from where it is made. `level` is what an ear meets
// there in its loudest moment, dB over 20 uPa; samples have that moment at 1.
struct Made {
  std::vector<float> samples;
  double level = 0;
};

// What makes a sound. Unused fields are left alone.
struct Cause {
  std::string kind;              // step | hit | splash | creak | door_open | door_shut | knock
  std::string a = "wood", b = "earth";  // materials that meet; for a step b is the ground, for a door a is the leaf
  double mass = 1, speed = 1;    // kg and m/s of what strikes
  double size = .27;             // m: length of a sole, radius of what goes into water
  double seconds = .8;           // of a creak
};
const std::vector<std::string>& kinds();
const std::vector<std::string>& materials();
Made make(const Cause& c, uint32_t seed, double rate);

// Thunder as it comes to an ear from every place on the channel: near ones
// first and sharp, far ones late and dull. `first` seconds after the flash.
struct Thunder {
  Made heard;  // level at the ear
  double first = 0;
};
Thunder thunder(const std::vector<V3>& channel, V3 ear, double pace, uint32_t seed, double rate);

// Noise that runs on in both ears: a band of it whose level glides.
class Bed {
 public:
  explicit Bed(uint32_t seed) : dice_(seed) {}
  // Adds a block to `out` (left, right in turn) at a level in dB; `pan` -1..1.
  void run(std::vector<float>& out, Filter::Kind kind, double hz, double q, double level, double full, double rate, double pan = 0, double spread = 1);

 private:
  Rng dice_;
  Filter left_, right_, both_;
  double was_ = 0;
};

// How loud a level comes out against full scale, 0..1: what is close to full
// scale and beyond is drawn together, as an ear does.
double loudness(double level, double full);
// Shares of the two ears for a pan of -1..1.
void ears(double pan, double& left, double& right);

}  // namespace tessera::sound
