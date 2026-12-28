// Cloth: sheets of fabric that stretch, shear and bend each in their own
// measure, are pushed by the air by how they face it, and lie on a body and on
// each other. Every point in turn is moved to where the energy of what it
// touches is least, so a step stays steady however stiff the fabric is.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "tessera/kernel/math.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera::body {

constexpr double kSkin = .012;  // m that cloth is kept off a body

struct Fabric {
  std::string id;
  double mass = .1;       // kg/m2
  double thickness = .0002;  // m
  double give_warp = 3, give_weft = 5;  // % longer under 100 N to each metre of width
  double shear = 120;     // N/m
  double bend_warp = 3e-5, bend_weft = 2e-5;  // N m
  double friction = .3;
};
const std::vector<Fabric>& fabrics();
const Fabric* fabric(const std::string& id);

// What cloth lies on: a closed surface whose points move from `was` to `now`.
struct Shell {
  std::vector<V3> was, now;
  std::vector<uint32_t> tris;  // wound outwards
  std::vector<uint8_t> limb;   // for each triangle 1 on an arm, or none at all
  int seat = 1 << 30;          // on the triangles from this one on something sits, and presses the cloth there
};

// The place on a triangle nearest to p, as shares of its corners.
void nearest_on(V3 p, V3 a, V3 b, V3 c, double w[3]);

class Cloth {
 public:
  using Flat = std::function<Vec2(int row, int col)>;  // place on the cut piece: x across, z along, metres
  using Place = std::function<V3(int row, int col)>;   // where it is laid at first
  // A sheet of rows by cols points; returns its first point. A closed one goes
  // round: its last column joins its first, and the x of `flat` is how far the next
  // column is from this one there, which need not add up to a flat piece.
  // Without `arms` it takes no notice of the arms of what it lies on.
  int lay(int rows, int cols, const Flat& flat, const Place& place, const Fabric& f, bool closed = false, bool arms = true, int period = 0);
	// Indexed sewn panels. Rest triangles are unfolded in metres.
	int lay_mesh(const std::vector<V3>& xyz, const std::vector<uint32_t>& faces, const Fabric& f);
	double sweep_gap = 0; // metres; zero leaves legacy sheets unchanged
	size_t sweep_contacts = 0;

  void near(int point, double off) { off_[size_t(point)] = off; }  // kept off a body by this and not kSkin
  void hold(int point);  // it goes where step() is told, in the order of these calls

  // Moves on by dt seconds. `held` is where the held points are at the end,
  // `air` the velocity of the air at a place.
  void step(double dt, const std::vector<V3>& held, const Shell& shell, const std::function<V3(V3)>& air);
  void place(const std::function<V3(V3)>& to);  // set down elsewhere, at rest
	// Relax velocities toward local carrier motion without moving any point.
	void entrain(const V3* flow, double rate, double limit);
  void go(V3 v);                                // all of it is under way at that speed
  void carry(const std::function<V3(V3)>& to, const std::function<V3(V3)>& turn);  // elsewhere, as it moves now

  struct Grid { int first, rows, cols; bool closed; };
  std::vector<Grid> grids() const;  // in the order they were laid

  const std::vector<int>& holds() const { return holds_; }
  const std::vector<V3>& at() const { return x_; }
  const std::vector<V3>& speed() const { return v_; }
  const std::vector<uint32_t>& tris() const { return tris_; }
  double stretch(double share = 1) const;  // longest thread over its length at rest, less 1; share .95 leaves out the worst 5 %

  int parts = 4, sweeps = 4;  // steps in one call and times round in each

 private:
	int assemble(int rows, int cols, const Flat&, const Place&, const Fabric&, bool closed,
		bool arms, int period, const std::vector<uint32_t>* faces);
	void sweep(const std::vector<V3>& old, const Shell&, int part);
	struct Limit { int a, b; double length; };
	std::vector<Limit> limits_;
	std::vector<std::vector<int>> neighbors_;
  struct Tri {
    int v[3];
    double w[3], f[3];  // how the threads along and across move with each point
    double area, warp, weft, shear;
  };
  struct Hinge {
    int v[4];
    double w[4], k, creak;
		double cut, rest;  // distance across the fold, flat and remembered (m)
  };
  struct Ref { int at, corner; };
  struct Touch {         // what a point is kept off
    int point;
    int other = -1;      // a point of the cloth, or
    int body = -1;       // a triangle of the shell
    double keep = 0;     // how far off
    double press = 0;    // N that hold it down there
    V3 n, on, was;       // for the shell: outward, foot at the end and at the start
  };
  // The motion of a sheet as a whole, by one point in four with the rest strung
  // between them: point by point alone it would take many times round to carry
  // a fall or a swing through all of it.
  struct Sheet {
    int first, rows, cols, down, over;
    bool closed;
    int tri_from, tri_to;
    int wide = 0;              // how far apart the numbers of two of the few that meet can be
		int period = 0;  // samples in a pleat, zero for plain fabric
		std::vector<double> limits;  // squared warp and weft extension limits
    std::vector<double> mass;  // over pairs of the few, `wide` + 1 a row
  };
  struct Strung {
    int to[4] = {0, 0, 0, 0};
    double by[4] = {0, 0, 0, 0};
  };
  struct Few { int to[4]; double w[4], f[4], p[4]; };  // what a triangle takes from the few
  bool beside(int a, int b) const;
	void carry_folds(const Sheet& s, const std::vector<V3>& old);
  void finish();
  void swing(const Sheet& s, double ih, const std::vector<V3>& aim, const std::vector<V3>& old, double at);
  double cost(const Sheet& s, double ih, const std::vector<V3>& aim, const std::vector<V3>& old, double at) const;
  void seek(const Shell& shell, double reach, double dt);

  std::vector<Sheet> sheet_;
  std::vector<Strung> strung_;
  std::vector<Few> few_;
  std::vector<V3> pressure_, across_, bent_, bend_, thread_, way_;
  std::vector<double> drag_, matrix_, pull_;
  std::vector<V3> x_, v_, out_;
  V3 mean_;
  std::vector<double> mass_, rub_, off_;
  std::vector<uint8_t> arms_;
  std::vector<int> held_;       // index into `held`, -1 if free
  std::vector<int> order_, holds_;
  std::vector<Tri> tri_;
  std::vector<uint32_t> tris_;
  std::vector<Hinge> hinge_;
  std::vector<int> tri_from_, hinge_from_, touch_from_;
  std::vector<Ref> tri_of_, hinge_of_;
  std::vector<Touch> touch_;
  std::vector<int> touch_of_;
  double edge_ = 0;
  bool ready_ = false;
};

}  // namespace tessera::body
