// Waves from beyond the map: swell that runs in over a sea border and breaks
// on the shore, and the wind sea that rides on open water.
#pragma once

#include <array>
#include <complex>
#include <vector>

#include "tessera/kernel.hpp"

namespace tessera::hydro {

inline double ramp(double a, double b, double v) { return eased((v - a) / (b - a)); }

// Spectrum of a sea raised by wind: a peak that grows with wind speed and the
// distance the wind has blown over, and a tail whose total slope is what is
// measured at sea for that wind. B(k) = k^3 S(k), k in rad/m:
//   elevation variance = integral of B / k^2 d(ln k)
//   mean square slope  = integral of B       d(ln k)
class WindSpectrum {
 public:
  struct Band {
    double elevation = 0;    // m2
    double slope = 0;        // mean square slope
    double compression = 0;  // variance of the sideways squeeze
    double peaking = 0;      // covariance of elevation and squeeze, m
  };
  WindSpectrum(double speed, double fetch, double depth);
  double peak() const { return peak_; }
  double curvature(double k) const;  // B(k), all directions together
  double spreading(double k) const;  // s of cos^2s(angle / 2) about the wind
  Band integrate(double k0, double k1, int density = 40) const;

 private:
  double depth_, speed_, peak_, young_, peak_speed_, gamma_, sigma_, long_, friction_;
  double short_ = 0, fade_ = 1;
  void fit_slope();
};
double typical_fetch(double speed);     // metres
double measured_slope(double speed);    // mean square slope of a clean sea
double whitecap_cover(double speed);    // share of the surface

// Metres of water the wind has blown over when it comes to a place, for every
// `step`-th sample of the map: the upwind reaches within 42 degrees of the wind
// weighed by how far they lie off it, so that a headland shelters the bay
// behind it and the sea wraps round its end. `beyond`: metres of water upwind
// of the border, by whether the cell there is sea.
struct WindReach {
  int n = 0, step = 1;
  std::vector<float> metres;
  double most[2] = {0, 0};  // on inland water, on the sea
  double at(double x, double z) const;
};
WindReach wind_reach(int n, const std::vector<float>& depth, const std::vector<float>* sea, double toward, const double beyond[2]);

// The wind sea as height and sideways shift of the surface, from inverse
// Fourier transforms over two tiles of unlike size and direction.
class WindSea {
 public:
  WindSea(double speed, double toward, double fetch, double depth, uint32_t seed);
  void advance(double seconds);
  struct At {
    float y = 0, x = 0, z = 0, white = 0;
  };
  At at(double x, double z) const;
  double height() const { return height_; }  // significant height, m

 private:
  static constexpr int kTile = 128;
  struct Wave {
    size_t at;
    double pace;                        // rad/s
    std::complex<double> there, back;  // h0(k) and conj(h0(-k))
    double x, z, spread;                // sideways shift and squeeze for a metre of height
  };
  struct Tile {
    double size, c, s, from, to;
    int reach;  // the farthest column that holds a wave
    std::vector<Wave> waves;
    std::vector<std::array<float, 4>> field;
  };
  void turn(Tile& t, double seconds);
  std::vector<Tile> tiles_;
  double depth_, height_ = 0, crest_h_ = 0, crest_s_ = 0, limit_ = 1e9;
};

// Swell from two storms: a long-crested groundswell that carries most of the
// energy and a weaker, shorter one that crosses it, so that crests rise and
// fall along the shore and come in sets. The sum gets the peaked crests and
// flat troughs that waves have in shallow water.
class Swell {
 public:
  struct Setting {
    double height = 0;     // significant height in front of the shore, m
    double period = 8;     // s
    double toward = 0;     // direction of travel, radians in map axes
    double regular = .9;   // share of the energy in the groundswell
    double crossing = M_PI / 4;  // angle between the two, radians
    double spreading = 25;       // of the younger swell
  };
  Swell() = default;
  Swell(const Setting& s, double depth, double gravity);
  bool on() const { return !parts_.empty(); }
  // Cells of a border that the swell comes in over.
  class Front {
   public:
    // nx, nz point into the map.
    void add(const Swell& s, double x, double z, double nx, double nz);
    // Level to hold each cell at, above the still sea, so that the swell
    // enters there and waves from inside leave.
    const std::vector<double>& drive(double seconds);

   private:
    struct Place {
      double c, s, in;  // where in a part of the swell it lies, and how much of that it needs
    };
    size_t parts_ = 0;
    double k_ = 0, depth_ = 1;
    std::vector<double> pace_, size_, level_;
    std::vector<Place> places_;  // for each cell, each part
  };
  // How much the swell runs along a border rather than through it, 0..1.
  double along(double nx, double nz) const;
  // Speed of the groundswell against that of a long wave, 0..1.
  double pace() const { return pace_; }
  double number() const { return k_; }  // of waves in the groundswell, rad/m

 private:
  struct Part {
    double kx, kz, w, phase, a, dx, dz;
    double in;  // speed against that of the groundswell
  };
  std::vector<Part> parts_;
  double k_ = 0, depth_ = 1, ux_ = 1, uz_ = 0, pace_ = 1;
};

}  // namespace tessera::hydro
