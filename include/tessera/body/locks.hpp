// Hair as drawn figures wear it: locks that lie over each other in layers,
// each one closed and as thin as a lens, painted from root to tip. The head is
// parted as a hairdresser parts it; every lock knows its section, its layer
// and its way, so that it can be cut anywhere along its length.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "tessera/kernel/shape.hpp"

namespace tessera::body {

struct Tint { double r = 0, g = 0, b = 0; };  // linear

// How a lock is painted. Shade and shine are part of the picture, as in a
// drawing: they stay where they are when a lamp moves.
struct LockPaint {
  Tint top{.51, .22, .17}, middle{.37, .14, .13}, tip{.09, .035, .075};
  Tint ink{.055, .018, .03}, shine{.86, .54, .41};
  double from = 0, half = .5, to = 1;  // heights where top, middle and tip are, along `up`
  V3 up{0, 1, 0};
  double ring = -1, wide = .05;  // where along the lock its shine is and how long; none where < 0
  double shade = .5;             // 0..1: how far the shadow of the next lock reaches over it
  double deep = 1;               // 0..1: how dark that shadow is; less where lamps shade it too
  double dim = 1;                // of the whole lock: those beneath are darker
  double line = 1;               // 0..1: how strong its edge is inked
  double seed = 0;
};

// A place on the face of a lock: u from edge to edge, -1..1, v along it, 0..1.
struct LockPoint { V3 at, out; };
using LockFace = std::function<LockPoint(double u, double v)>;
struct LockVertex {
  V3 at, out, run;
  double u, v;  // v runs without a break from root to tip
  Tint color;
  bool over;    // on its face, not on its back
};
struct LockMesh {
  std::vector<LockVertex> points;
  std::vector<uint32_t> tris;
  void add(const LockMesh& o);
};
// Both sides of a lock share their edges. `thick` is half its depth at v. The
// rows of the face follow the edges of the shine, so that its teeth are crisp.
LockMesh sweep(const LockFace& face, const std::function<double(double v)>& thick, int rows, int across, const LockPaint& paint);
Tint painted(const LockPaint& p, double u, double v, V3 at);

// The form that hair lies on: the crown is an ellipsoid, below its widest
// place hair falls, swings out and turns in. Azimuth 0 is the front (+z).
struct LockForm {
  V3 middle;
  double side = .08, high = .09, front = .095, back = .095;  // metres from the middle
  double flare = .16, tuck = .25;  // how far it swings out on its way, and turns in at the end
  double fall = .13;               // metres from the widest place to the ends
  // along: metres from the crown; swing: how much of the flare it takes.
  LockPoint at(double azimuth, double along, double swing = 1) const;
  double turn(double azimuth) const;                 // metres from the crown to the widest place
};

struct LockCut {
  double length = .27;   // metres from the crown to the ends at the back
  double fringe = .165;  // the same to the ends of the fringe
  double temple = .215;  // and of the locks beside the face
  double density = .6;   // 0..1
  double part = 0;       // -1..1
  LockPaint paint;
};

enum class Section { fringe, temple, top, back, nape };
enum class Layer { under, middle, outer, loose };
struct Lock {
  int id = 0;
  Section section = Section::back;
  Layer layer = Layer::outer;
  double root = 0, end = 0;     // metres from the crown
  double from = 0, to = 0;      // azimuth at the root and at the tip
  double wide = .1;             // half its width as an azimuth, at the widest place of the head
  double lift = 0, sway = 0, bow = 0, point = 2;  // off the form; to the side; beyond its fall; how late it narrows
  double swing = 1;             // how much of the flare of the form it takes
  double full = 0;              // its end before it was cut; 0 while it is whole
  double length() const { return end - root; }
};
std::vector<Lock> lay_locks(const LockForm& form, const LockCut& cut);
// Shorter by scissors at `length` metres from its root: what is left stays
// where it was, and gets a new tip.
Lock cut_lock(const Lock& lock, double length);
LockMesh mesh_lock(const LockForm& form, const LockCut& cut, const Lock& lock, int rows = 28, int across = 9);
// The coat on the scalp beneath them all.
LockMesh mesh_coat(const LockForm& form, const LockCut& cut);
const char* name_of(Section s);

}  // namespace tessera::body
