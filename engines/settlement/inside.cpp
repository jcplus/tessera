// Buildings one can look and walk into: walls with real openings, floors, the
// stair and furniture. Surfaces are cut where others meet them, so that none
// lies hidden behind or inside another.
#include <algorithm>
#include <cmath>

#include "rooms.hpp"

namespace tessera::settlement {

namespace {

struct Hole { double u0, u1, y0, y1; };
struct Tones { uint32_t wall, floor; };

const Material kPlaster{.9f, 0, .04f, .15f}, kWood{.62f, 0, 0, .3f}, kStoneware{.7f, 0, 0, .3f}, kIron{.45f, .7f, 0, .5f}, kCloth{.95f, 0, .3f, .05f}, kEnamel{.3f, 0, 0, .7f};

Tones tones_of(const std::string& use, int which) {
  static const uint32_t homely[] = {0xe9dfc8, 0xd9dccb, 0xe3d3c0, 0xcfd8dc, 0xe6d8b4};
  static const uint32_t boards[] = {0x8d6b48, 0x7a5a3c, 0x9a7a55};
  if (use == "barn") return {0x8a7356, 0x8c7c62};
  if (use == "nave" || use == "vestry") return {0xe8e2d4, 0x9a958c};
  if (use == "millroom" || use == "store") return {0xcdc3b0, 0x8b8479};
  if (use == "shop") return {0xe4dcc8, 0x9b8b74};
  if (use == "kitchen") return {0xe2e4da, 0xa9927a};
  if (use == "lobby" || use == "hallway" || use == "reception") return {0xdedbd2, 0xa8a49b};
  if (use == "office" || use == "meeting") return {0xe6e6e2, 0x7f8486};
  if (use == "taproom") return {0xd8c29a, 0x6d4f35};
  return {homely[which % 5], boards[which % 3]};
}

struct Shaper {
  Kit& kit;

  // Four corners in turn, seen from where `out` points to.
  void face(const P3& a, const P3& b, const P3& c, const P3& d, const P3& out, uint32_t col) {
    const double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, w[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    const double way = (u[1] * w[2] - u[2] * w[1]) * out[0] + (u[2] * w[0] - u[0] * w[2]) * out[1] + (u[0] * w[1] - u[1] * w[0]) * out[2];
    if (way > 0) kit.quad(a, b, c, d, col);
    else kit.quad(a, d, c, b, col);
  }
  // A piece of a sheet that stands along x or z at `at`, or lies at a height.
  void upright(bool along_x, double at, double side, double u0, double u1, double y0, double y1, uint32_t col) {
    if (u1 - u0 < 1e-4 || y1 - y0 < 1e-4) return;
    const auto p = [&](double u, double y) { return along_x ? P3{u, y, at} : P3{at, y, u}; };
    face(p(u0, y0), p(u1, y0), p(u1, y1), p(u0, y1), along_x ? P3{0, 0, side} : P3{side, 0, 0}, col);
  }
  void level(double y, double side, const Rect& r, uint32_t col) {
    if (r.x1 - r.x0 < 1e-4 || r.z1 - r.z0 < 1e-4) return;
    face({r.x0, y, r.z0}, {r.x1, y, r.z0}, {r.x1, y, r.z1}, {r.x0, y, r.z1}, {0, side, 0}, col);
  }
  // Calls `part` with the pieces that are left of a rectangle once holes are cut.
  template <class Part> static void pierced(double u0, double u1, double y0, double y1, const std::vector<Hole>& holes, Part part) {
    std::vector<double> cuts{u0, u1};
    for (const Hole& h : holes)
      for (double v : {h.u0, h.u1})
        if (v > u0 && v < u1) cuts.push_back(v);
    std::sort(cuts.begin(), cuts.end());
    for (size_t i = 0; i + 1 < cuts.size(); ++i) {
      const double a = cuts[i], b = cuts[i + 1], mid = (a + b) / 2;
      if (b - a < 1e-6) continue;
      std::vector<const Hole*> here;
      for (const Hole& h : holes)
        if (h.u0 < mid && h.u1 > mid) here.push_back(&h);
      std::sort(here.begin(), here.end(), [](const Hole* p, const Hole* q) { return p->y0 < q->y0; });
      double y = y0;
      for (const Hole* h : here) {
        if (h->y0 > y) part(a, b, y, std::min(h->y0, y1));
        y = std::max(y, h->y1);
      }
      if (y < y1) part(a, b, y, y1);
    }
  }
  void spread(double y, double side, const Rect& r, const Rect* well, uint32_t col) {
    std::vector<Hole> holes;
    if (well && well->meets(r)) holes.push_back({well->x0, well->x1, well->z0, well->z1});
    pierced(r.x0, r.x1, r.z0, r.z1, holes, [&](double a, double b, double c, double d) { level(y, side, {a, c, b, d}, col); });
  }
  // A strip that stands out from a face of a wing, with its edges.
  void raised(const Faces& fc, int f, double u0, double u1, double y0, double y1, double out, uint32_t col, bool ends = true, bool head = true) {
    if (u1 - u0 < 1e-3) return;
    const P3 n = {fc.at(f, 0, 0, 1)[0] - fc.at(f, 0, 0, 0)[0], 0, fc.at(f, 0, 0, 1)[2] - fc.at(f, 0, 0, 0)[2]};
    const P3 t = {fc.at(f, 1, 0, 0)[0] - fc.at(f, 0, 0, 0)[0], 0, fc.at(f, 1, 0, 0)[2] - fc.at(f, 0, 0, 0)[2]};
    face(fc.at(f, u0, y0, out), fc.at(f, u1, y0, out), fc.at(f, u1, y1, out), fc.at(f, u0, y1, out), n, col);
    if (head) face(fc.at(f, u0, y1, 0), fc.at(f, u1, y1, 0), fc.at(f, u1, y1, out), fc.at(f, u0, y1, out), {0, 1, 0}, col);
    if (y0 > .301) face(fc.at(f, u0, y0, 0), fc.at(f, u1, y0, 0), fc.at(f, u1, y0, out), fc.at(f, u0, y0, out), {0, -1, 0}, col);
    if (!ends) return;
    face(fc.at(f, u0, y0, 0), fc.at(f, u0, y1, 0), fc.at(f, u0, y1, out), fc.at(f, u0, y0, out), {-t[0], 0, -t[2]}, col);
    face(fc.at(f, u1, y0, 0), fc.at(f, u1, y1, 0), fc.at(f, u1, y1, out), fc.at(f, u1, y0, out), t, col);
  }
  void round(double x, double y, double z, double r0, double r1, double h, uint32_t col, int seg = 12, bool top = true) {
    const size_t from = kit.b.m.positions.size() / 3;
    kit.b.cone(x, y, z, r0, r1, h, col, col, seg);
    kit.tag(from);
    if (!top) return;
    for (int i = 0; i < seg; ++i) {
      const double a = 2 * M_PI * i / seg, b = 2 * M_PI * (i + 1) / seg;
      kit.tri({x, y + h, z}, {x + r1 * std::cos(b), y + h, z + r1 * std::sin(b)}, {x + r1 * std::cos(a), y + h, z + r1 * std::sin(a)}, col);
    }
  }
};

// ------------------------------------------------------------- furniture
// Each piece about its own middle, its front towards +v, standing on 0.
struct Joiner {
  Shaper& s;
  Piece p;
  uint32_t seed;
  static constexpr int kNoLeft = 4, kNoRight = 8, kNoBack = 16, kNoFront = 32;  // sides that another part covers
  static constexpr int kLeg = MeshBuilder::kNoTop | MeshBuilder::kNoBottom, kOn = MeshBuilder::kNoBottom, kUnder = MeshBuilder::kNoTop;

  P3 at(double u, double y, double v) const {
    const double c = std::round(std::cos(p.yaw)), e = std::round(std::sin(p.yaw));
    return {p.x + c * u + e * v, p.y + y, p.z - e * u + c * v};
  }
  void box(double u, double y, double v, double w, double h, double d, uint32_t col, int open = MeshBuilder::kClosed) const {
    const auto side = [&](int without, const P3& n, const P3& a, const P3& b, const P3& c, const P3& e) {
      if (open & without) return;
      const P3 o = at(0, 0, 0), t = at(n[0], n[1], n[2]);
      s.face(at(a[0], a[1], a[2]), at(b[0], b[1], b[2]), at(c[0], c[1], c[2]), at(e[0], e[1], e[2]), {t[0] - o[0], t[1] - o[1], t[2] - o[2]}, col);
    };
    const double u0 = u - w / 2, u1 = u + w / 2, y1 = y + h, v0 = v - d / 2, v1 = v + d / 2;
    side(MeshBuilder::kNoTop, {0, 1, 0}, {u0, y1, v0}, {u1, y1, v0}, {u1, y1, v1}, {u0, y1, v1});
    side(MeshBuilder::kNoBottom, {0, -1, 0}, {u0, y, v0}, {u1, y, v0}, {u1, y, v1}, {u0, y, v1});
    side(kNoLeft, {-1, 0, 0}, {u0, y, v0}, {u0, y, v1}, {u0, y1, v1}, {u0, y1, v0});
    side(kNoRight, {1, 0, 0}, {u1, y, v0}, {u1, y, v1}, {u1, y1, v1}, {u1, y1, v0});
    side(kNoBack, {0, 0, -1}, {u0, y, v0}, {u1, y, v0}, {u1, y1, v0}, {u0, y1, v0});
    side(kNoFront, {0, 0, 1}, {u0, y, v1}, {u1, y, v1}, {u1, y1, v1}, {u0, y1, v1});
  }
  void round(double u, double y, double v, double r0, double r1, double h, uint32_t col, int seg = 12, bool top = true) const {
    const P3 q = at(u, y, v);
    s.round(q[0], q[1], q[2], r0, r1, h, col, seg, top);
  }
  double pick(int k) const { return std::fmod(std::fabs(std::sin(seed * 12.9898 + p.x * 37.7 + p.z * 78.2 + k * 4.1) * 43758.5453), 1.); }
  uint32_t of(std::initializer_list<uint32_t> all, int k) const { return *(all.begin() + int(pick(k) * double(all.size())) % int(all.size())); }

  void legs(double w, double d, double h, double thick, uint32_t col) const {
    for (int i : {-1, 1})
      for (int j : {-1, 1}) box(i * (w / 2 - thick), 0, j * (d / 2 - thick), thick, h, thick, col, kLeg);
  }
  // An open case with boards: sides, back, top, and boards between the sides.
  void casing(double w, double d, double h, int boards, uint32_t col) const {
    constexpr double t = .03;
    for (int i : {-1, 1}) box(i * (w - t) / 2, 0, 0, t, h - t, d, col, kLeg);
    box(0, h - t, 0, w, t, d, col);
    box(0, 0, -d / 2 + t / 2, w - 2 * t, h - t, t, col, kLeg | kNoLeft | kNoRight);
    for (int i = 0; i < boards; ++i) box(0, .08 + (h - .1) * i / boards, t / 2, w - 2 * t, t, d - t, col, kNoLeft | kNoRight | kNoBack);
  }
  // Things in a row on a board: books, jars, boxes.
  void row(double w, double y, double d, double most, int key, bool books) const {
    double u = -w / 2 + .02;
    for (int i = 0; u < w / 2 - .06; ++i) {
      const double wide = books ? .03 + .035 * pick(key + i * 3) : .1 + .12 * pick(key + i * 3), high = most * (.6 + .38 * pick(key + i * 3 + 1));
      if (u + wide > w / 2 - .02) break;
      if (pick(key + i * 3 + 2) > .14) box(u + wide / 2, y, .02, wide - .006, high, d * (books ? .7 : .75), of({0x8a4238, 0x3f5b6b, 0x5f6b45, 0xb59a62, 0x6b5a7a, 0xc9bda3, 0x44403c}, key + i), kOn);
      u += wide;
    }
  }

  void make() const {
    Kit& kit = s.kit;
    const std::string& id = p.what;
    const double w = p.w, d = p.d, h = p.h;
    const uint32_t oak = of({0x7a5636, 0x6b4a30, 0x8c6a45, 0x5a3f2b}, 1);
    kit.mat = kWood;
    if (id == "table") {
      legs(w - .06, d - .06, h - .04, .06, oak), box(0, h - .04, 0, w, .04, d, oak);
      if (pick(3) > .4) kit.mat = kEnamel, round(.15 * w, h, .05, .05, .075, .06, 0xd8d2c4, 10, false), kit.mat = kWood;
      if (pick(4) > .5) box(-.2 * w, h, -.04, .2, .035, .15, of({0x8a4238, 0x3f5b6b, 0x5f6b45}, 5), kOn);
    } else if (id == "chair") {
      constexpr double seat = .44;
      legs(w, d, seat - .035, .04, oak), box(0, seat - .035, 0, w, .035, d, oak);
      for (int i : {-1, 1}) box(i * (w / 2 - .04), seat, -d / 2 + .03, .035, h - seat - .12, .03, oak, kLeg);
      box(0, h - .12, -d / 2 + .03, w - .02, .12, .03, oak);
    } else if (id == "bed") {
      const uint32_t cover = of({0x7d8f9c, 0x9c5f54, 0x8d9a72, 0xc7b08a, 0x6f6a8a}, 2);
      legs(w, d, .2, .07, oak), box(0, .2, 0, w, .1, d, oak);
      box(0, .3, -d / 2 + .02, w, h - .3, .04, oak, kOn);
      kit.mat = kCloth;
      box(0, .3, .02, w - .06, .16, d - .08, 0xe8e2d4, kOn);
      box(0, .46, .28, w - .04, .04, d - .66, cover, kOn);
      const int heads = w > 1.3 ? 2 : 1;
      for (int i = 0; i < heads; ++i) box(heads > 1 ? (i ? .37 : -.37) : 0, .46, -d / 2 + .28, .58, .08, .34, 0xf2eee4, kOn);
    } else if (id == "wardrobe") {
      box(0, 0, 0, w, h - .05, d, oak, kLeg), box(0, h - .05, .01, w + .04, .05, d + .02, oak);
      for (int i : {-1, 1}) {
        s.kit.mat = kWood;
        const P3 a = at(i * w / 4 - w / 4 + .04, .1, d / 2 + .012), b = at(i * w / 4 + w / 4 - .04, .1, d / 2 + .012);
        s.face(a, b, {b[0], p.y + h - .15, b[2]}, {a[0], p.y + h - .15, a[2]}, {at(0, 0, 1)[0] - p.x, 0, at(0, 0, 1)[2] - p.z}, of({0x8c6a45, 0x9a7650}, 7));
      }
    } else if (id == "chest") {
      box(0, 0, 0, w, h - .1, d, oak, kLeg), box(0, h - .1, 0, w + .03, .1, d + .03, of({0x6b4a30, 0x5a3f2b}, 6));
    } else if (id == "cabinet") {
      box(0, 0, -.01, w, h - .03, d - .02, oak, kLeg), box(0, h - .03, 0, w + .03, .03, d, oak);
      kit.mat = kEnamel, round(-.3 * w, h, 0, .06, .09, .2, of({0x5f7f86, 0xb9a27a, 0x8a4238}, 8), 10, false);
    } else if (id == "bookcase" || id == "shelf") {
      const int boards = 5;
      casing(w, d, h, boards, oak);
      for (int i = 0; i < boards; ++i) row(w - .08, .11 + (h - .1) * i / boards, d - .05, (h - .1) / boards - .06, i * 40 + 10, id == "bookcase");
    } else if (id == "sofa") {
      const uint32_t cloth = of({0x6f7f6a, 0x8a5a4a, 0x5a6b80, 0xa08a62}, 2);
      kit.mat = kCloth;
      const double in = w - .32, back = -d / 2 + .09;
      constexpr int kEnds = kNoLeft | kNoRight;
      box(0, .08, .09, in, .34, d - .18, cloth, kEnds | kNoBack);
      box(0, .08, back, in, .34, .18, cloth, kEnds | kNoFront | kUnder), box(0, .42, back, in, .16, .18, cloth, kEnds | kLeg), box(0, .58, back, in, h - .58, .18, cloth, kOn);
      for (int i : {-1, 1}) {
        box(i * (w / 2 - .08), .08, 0, .16, .5, d, cloth, i < 0 ? kNoRight : kNoLeft);
        box(i * (w / 2 - .08), .42, .09, .16, .16, d - .18, cloth, 63 & ~(i < 0 ? kNoRight : kNoLeft));  // its inside above the seat
      }
      kit.mat = kWood;
      for (int i : {-1, 1})
        for (int j : {-1, 1}) box(i * (w / 2 - .08), 0, j * (d / 2 - .08), .05, .08, .05, oak, kLeg);
    } else if (id == "stove") {
      kit.mat = kIron;
      box(0, .1, 0, w, h - .14, d, 0x33363a, MeshBuilder::kNoTop), box(0, h - .04, 0, w + .03, .04, d + .03, 0x26282b);
      legs(w, d, .1, .06, 0x26282b);
      kit.mat = kEnamel, round(-.18, h, 0, .13, .13, .15, of({0x7a3a30, 0xb8b2a4, 0x3f5b6b}, 4), 14);
      kit.mat = kIron, round(.24, h, -.16, .06, .06, .9, 0x2c2e31, 10);
    } else if (id == "counter") {
      box(0, .08, -.02, w - .02, h - .12, d - .08, of({0xc9c2ac, 0x9fae9c, 0xb8926a}, 3), kLeg), box(0, 0, -.05, w - .06, .08, d - .14, 0x4a4038, kLeg);
      kit.mat = kStoneware, box(0, h - .04, 0, w, .04, d, 0x8d8a83);
      kit.mat = kEnamel, round(.3 * w, h, 0, .1, .13, .1, 0xd8d2c4, 12, false);
      kit.mat = kWood, box(-.22 * w, h, .04, .36, .025, .24, 0xb08a5c, kOn);
    } else if (id == "till") {
      box(0, 0, 0, w - .04, h - .05, d - .06, oak, kLeg), box(0, h - .05, 0, w, .05, d, of({0x5a3f2b, 0x4a3324}, 6));
      kit.mat = kIron, box(.32 * w, h, 0, .3, .22, .3, 0x4b4f52, kOn);
      kit.mat = kEnamel;
      for (int i = 0; i < 3; ++i) round(-.35 * w + i * .14, h, .1, .035, .03, .12, 0xc8c0ac, 8);
    } else if (id == "barrel") {
      round(0, 0, 0, w * .4, w * .5, h / 2, oak, 14, false), round(0, h / 2, 0, w * .5, w * .4, h / 2, oak, 14);
      kit.mat = kIron;
      for (double y : {.2 * h, .74 * h}) round(0, y, 0, w * .4 + w * .1 * (y < h / 2 ? y : h - y) / (h / 2) + .008, w * .4 + w * .1 * (y < h / 2 ? y + .04 : h - y - .04) / (h / 2) + .008, .04, 0x3a3c3e, 14, false);
    } else if (id == "crate") {
      box(0, 0, 0, w - .04, h - .02, d - .04, 0xa8845a, kLeg), box(0, h - .02, 0, w, .02, d, 0xb48f62);
      for (double y : {.06, .4}) {
        const double v = d / 2 - .02;
        const P3 a = at(-w / 2 + .02, y, v + .015), b = at(w / 2 - .02, y, v + .015);
        s.face(a, b, {b[0], p.y + y + .12, b[2]}, {a[0], p.y + y + .12, a[2]}, {at(0, 0, 1)[0] - p.x, 0, at(0, 0, 1)[2] - p.z}, 0x8d6b45);
      }
    } else if (id == "sacks") {
      kit.mat = kCloth;
      for (int i = 0; i < 2; ++i) {
        const double u = i ? .23 : -.23, top = h * (i ? .8 : 1);
        round(u, 0, 0, .2, .215, top * .55, 0xb9a47c, 10, false), round(u, top * .55, 0, .215, .09, top * .3, 0xb9a47c, 10, false), round(u, top * .85, 0, .06, .1, top * .15, 0xa8926a, 10);
      }
    } else if (id == "hay") {
      kit.mat = kCloth;
      box(-.33, 0, 0, .62, .42, d, 0xc9a956, kOn), box(.33, 0, 0, .62, .42, d, 0xbf9f4e, kOn);
      if (pick(3) > .35) box(0, .425, .02, .66, .4, d - .06, 0xcdb062);
    } else if (id == "mailbox") {
      kit.mat = kIron;
      box(0, .7, 0, w, h - .7, d - .02, 0x7d868a);
      for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 3; ++j) {
          const double u = (i - 1.5) * w / 4, y = .73 + j * (h - .72) / 3;
          const P3 a = at(u - w / 8 + .015, y, d / 2 - .004), b = at(u + w / 8 - .015, y, d / 2 - .004);
          const double top = p.y + y + (h - .72) / 3 - .03;
          s.face(a, b, {b[0], top, b[2]}, {a[0], top, a[2]}, {at(0, 0, 1)[0] - p.x, 0, at(0, 0, 1)[2] - p.z}, 0x98a2a6);
        }
    } else if (id == "bench") {
      for (int i : {-1, 1}) box(i * (w / 2 - .15), 0, 0, .06, h - .05, d - .08, oak, kLeg);
      box(0, h - .05, 0, w, .05, d, oak);
    } else if (id == "pew") {
      for (int i : {-1, 1}) box(i * (w / 2 - .03), 0, 0, .06, h, d, oak, kOn);
      box(0, .4, .03, w - .12, .04, d - .1, oak, kNoLeft | kNoRight), box(0, .44, -d / 2 + .05, w - .12, h - .48, .035, oak, kOn | kNoLeft | kNoRight);
    } else if (id == "altar") {
      kit.mat = kStoneware, box(0, 0, 0, w - .2, h - .08, d - .15, 0xb8b0a0, kLeg), box(0, h - .08, 0, w, .08, d, 0xd8d2c4);
      kit.mat = kEnamel;
      for (int i : {-1, 1}) round(i * .55, h, 0, .025, .02, .3, 0xf0ead8, 8);
      kit.mat = kIron, box(0, h, -.1, .05, .5, .04, 0xb08a3c, kOn);
      for (int i : {-1, 1}) box(i * .1, h + .3, -.1, .15, .05, .04, 0xb08a3c);
    } else if (id == "plant") {
      kit.mat = kStoneware, round(0, 0, 0, .13, .18, .32, 0x9a5b40, 12, false);
      kit.mat = {.9f, 0, 0, .1f}, round(0, .29, 0, .001, .168, .001, 0x4a3828, 12, false);
      for (int i = 0; i < 9; ++i) {  // leaves that arch outwards
        const double a = i * 2.4, lean = .1 + .12 * pick(i + 20), y = .55 + .5 * pick(i + 30);
        const double c = std::cos(a), e = std::sin(a);
        const P3 foot = at(c * .02, .3, e * .02), mid = at(c * lean, y * .75 + .1, e * lean), tip = at(c * lean * 2, y, e * lean * 2), side = at(-e * .035, 0, c * .035);
        const double sx = side[0] - p.x, sz = side[2] - p.z;
        kit.quad(foot, {mid[0] - sx, mid[1], mid[2] - sz}, tip, {mid[0] + sx, mid[1], mid[2] + sz}, i % 2 ? 0x4f7a45 : 0x5f8a4a);
      }
    } else if (id == "display") {
      legs(w - .1, d - .1, h - .12, .07, oak), box(0, h - .12, 0, w, .12, d, oak);
      kit.mat = kEnamel;
      for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 2; ++j) {
          const double u = (i - 1.5) * w / 4.4, v = (j - .5) * d / 2.2;
          if (pick(i * 2 + j) > .5) round(u, h, v, .08, .1, .09 + .08 * pick(i + j * 5), of({0xa8553f, 0xc7a24a, 0x6d8a52, 0x7a6a8a}, i + j * 4), 10);
          else kit.mat = kWood, box(u, h, v, .2, .1 + .08 * pick(i * 3 + j), .2, of({0xb59a62, 0x9c7a55, 0x6f8088}, i * 2 + j), kOn), kit.mat = kEnamel;
        }
    } else if (id == "millstone") {
      kit.mat = kStoneware;
      box(0, 0, 0, w - .1, .45, d - .1, 0x7c776e, kOn);
      round(0, .45, 0, w * .42, w * .42, .24, 0xa9a397, 24), round(0, .71, 0, w * .4, w * .4, .2, 0xb5afa3, 24);
      kit.mat = kWood, round(0, .91, 0, .07, .07, 1.3, oak, 10);
    } else if (id == "lamp") {  // the bulb is a lamp of its own
      kit.mat = kIron, box(0, h, 0, .015, .5, .015, 0x2a2a2a, kLeg);
      kit.mat = kEnamel, round(0, .06, 0, w / 2, .04, h - .06, 0x5a6b62, 14);
    }
  }
};

}  // namespace

void hollow(Kit& kit, const Site& b, const Kind& k, const Style& s, const std::vector<Mass>& masses, const Interior& in) {
  Shaper sh{kit};
  const std::string id = k.id;
  const bool barn = id == "barn", office = id == "office", shop = id == "shop", chapel = id == "chapel";
  const uint32_t wall = barn ? barn_wall(s) : s.wall, upper = barn ? wall : s.upper;
  const Material m_stone{.85f, 0, 0, .25f}, m_wall{.88f, 0, .05f, .2f}, m_wood{.72f, 0, 0, .3f};
  const double shutter = s.shutters && k.home && !k.flat ? .5 : 0, y1 = floor_y(k, 1);
  const bool flat = k.flat || s.roof_kind == kFlat;
  const uint32_t seed = uint32_t(std::lround(b.w * 100)) * 31u + uint32_t(std::lround(b.d * 100));

  for (size_t mi = 0; mi < masses.size(); ++mi) {
    const Mass& m = masses[mi];
    const Plan p = plan_for_mass(k, s, masses, mi);
    const double H = p.height, top = flat && !barn && !chapel ? H - .05 : H;
    const Faces fc{m.cx, m.cz, m.w, m.d};
    for (int f = 0; f < 4; ++f) {
      const double half = (f < 2 ? m.w : m.d) / 2;
      // Where another wing stands against this face.
      std::vector<Hole> met;
      double from = -half, to = half;
      for (size_t j = 0; j < masses.size(); ++j) {
        if (j == mi) continue;
        const Mass& q = masses[j];
        const P3 on = fc.at(f, 0, 0, .05);
        const double off = f < 2 ? std::fabs(on[2] - q.cz) - q.d / 2 : std::fabs(on[0] - q.cx) - q.w / 2;
        if (off > 0) continue;
        const double mid = f < 2 ? (q.cx - m.cx) * (f == 0 ? 1 : -1) : (q.cz - m.cz) * (f == 2 ? -1 : 1), reach = (f < 2 ? q.w : q.d) / 2;
        if (mid - reach < half - .01 && mid + reach > -half + .01) met.push_back({mid - reach, mid + reach, -9, 99});
      }
      // Whether a corner of this face is free, or lies against another wing.
      const auto free_end = [&](double u) {
        const P3 at = fc.at(f, u + (u > 0 ? .06 : -.06), 0, -.06);
        return std::none_of(masses.begin(), masses.end(), [&](const Mass& q) { return &q != &m && std::fabs(at[0] - q.cx) < q.w / 2 && std::fabs(at[2] - q.cz) < q.d / 2; });
      };
      const double e0 = free_end(-half) ? .12 : 0, e1 = free_end(half) ? .12 : 0;
      const auto cut = [&](double u0, double u1, double pad, auto part) {
        std::vector<Hole> holes = met;
        for (Hole& h : holes) h.u0 -= pad, h.u1 += pad;
        Shaper::pierced(u0, u1, 0, 1, holes, [&](double a, double c, double, double) { part(a, c); });
      };
      const P3 o0 = fc.at(f, 0, 0, 0), o1 = fc.at(f, 0, 0, 1), n{o1[0] - o0[0], 0, o1[2] - o0[2]};
      kit.mat = m_stone;
      cut(from - e0, to + e1, .12, [&](double a, double c) {
        std::vector<Hole> step;
        for (const Opening& o : p.open)
          if (o.face == f && o.kind == 1) step.push_back({o.u - o.w / 2 - .35, o.u + o.w / 2 + .35, 0, .3});
        Shaper::pierced(a, c, -1.5, .3, step, [&](double g, double h, double lo, double hi) { sh.face(fc.at(f, g, lo, .12), fc.at(f, h, lo, .12), fc.at(f, h, hi, .12), fc.at(f, g, hi, .12), n, s.base); });
      });
      cut(f < 2 ? from - e0 : from, f < 2 ? to + e1 : to, .12, [&](double a, double c) { sh.face(fc.at(f, a, .3, 0), fc.at(f, c, .3, 0), fc.at(f, c, .3, .12), fc.at(f, a, .3, .12), {0, 1, 0}, s.base); });
      // The face itself, in two colours where the upper floors are clad.
      kit.mat = m_wall;
      std::vector<Hole> holes = met;
      for (const Opening& o : p.open)
        if (o.face == f) holes.push_back({o.u - o.w / 2, o.u + o.w / 2, o.y, o.y + o.h});
      const double turn = upper != wall && m.floors >= 2 ? y1 : top;
      const auto outer = [&](double low, double high, uint32_t col) {
        Shaper::pierced(-half, half, low, high, holes, [&](double a, double c, double lo, double hi) { sh.face(fc.at(f, a, lo, 0), fc.at(f, c, lo, 0), fc.at(f, c, hi, 0), fc.at(f, a, hi, 0), n, col); });
      };
      outer(.3, turn, wall);
      if (turn < top) outer(turn, top, upper);
      kit.mat = m_wood;
      if (!office)
        for (int g = 1; g < m.floors; ++g)
          cut(f < 2 ? from - (e0 > 0 ? .05 : 0) : from, f < 2 ? to + (e1 > 0 ? .05 : 0) : to, .05, [&](double a, double c) { sh.raised(fc, f, a, c, floor_y(k, g) - .09, floor_y(k, g) + .07, .05, s.trim, f < 2); });
      if (std::string(s.id) == "nordic" || barn) {
        if (e0 > 0) sh.raised(fc, f, f < 2 ? from - .04 : from, from + .16, .3, H, .04, s.trim);
        if (e1 > 0) sh.raised(fc, f, to - .16, f < 2 ? to + .04 : to, .3, H, .04, s.trim);
      }
      // What frames the openings.
      for (const Opening& o : p.open) {
        if (o.face != f) continue;
        const double u0 = o.u - o.w / 2, u1 = o.u + o.w / 2, t = o.y + o.h;
        kit.mat = m_wood;
        const auto bar = [&](double u) {
          const P3 q = fc.at(f, u, 0, -.1);
          kit.box(q[0], o.y, q[2], .05, o.h, .05, s.trim, MeshBuilder::kNoTop | MeshBuilder::kNoBottom);
        };
        if (o.kind == 1) {
          sh.raised(fc, f, u0 - .12, u0, .3, t, .02, s.trim, true, false), sh.raised(fc, f, u1, u1 + .12, .3, t, .02, s.trim, true, false), sh.raised(fc, f, u0 - .12, u1 + .12, t, t + .12, .02, s.trim);
          kit.mat = m_stone;
          {  // the step, up against the footing
            const double a = m.cx + u0 - .35, c = m.cx + u1 + .35, z0 = m.cz + m.d / 2 + .12, z1 = z0 + .58;
            sh.level(.3, 1, {a, z0, c, z1}, s.base), sh.upright(true, z1, 1, a, c, 0, .3, s.base), sh.upright(false, a, -1, z0, z1, 0, .3, s.base), sh.upright(false, c, 1, z0, z1, 0, .3, s.base);
          }
          kit.mat = m_wood;  // the leaves stand open against the wall
          const int leaves = o.w > 1.5 ? 2 : 1;
          for (int i = 0; i < leaves; ++i) kit.box(m.cx + (i ? u1 + .035 : u0 - .035), o.y + .01, m.cz + m.d / 2 - kThick - o.w / leaves / 2 - .005, .05, o.h - .02, o.w / leaves, s.door);
        } else if (o.kind == 2) {
          const double e = .1;
          sh.raised(fc, f, u0 - e, u0, o.y, t, .02, s.trim, true, false), sh.raised(fc, f, u1, u1 + e, o.y, t, .02, s.trim, true, false);
          sh.raised(fc, f, u0 - e, u1 + e, t, t + e, .02, s.trim), sh.raised(fc, f, u0 - e, u1 + e, std::max(.3, o.y - e), o.y, .02, s.trim);
          for (int i = 1, c = std::max(2, int(o.w / .9)); i < c; ++i) bar(u0 + o.w * i / c);
          if (shop) {
            kit.mat = m_wall;
            kit.quad(fc.at(f, u0 - .1, t + .45, .02), fc.at(f, u1 + .1, t + .45, .02), fc.at(f, u1 + .1, t + .05, 1.1), fc.at(f, u0 - .1, t + .05, 1.1), s.shutter);
          }
        } else {
          bar(o.u);
          if (office) continue;
          sh.raised(fc, f, u0 - .08, u0, o.y, t, .02, s.trim, true, false), sh.raised(fc, f, u1, u1 + .08, o.y, t, .02, s.trim, true, false), sh.raised(fc, f, u0 - .08, u1 + .08, t, t + .08, .02, s.trim);
          sh.raised(fc, f, u0 - .15, u1 + .15, o.y - .1, o.y, .07, s.trim);
          if (shutter > 0 && std::fabs(o.u) + o.w / 2 + shutter < half - .05)
            for (int side : {-1, 1}) {
              const double a = o.u + side * (o.w / 2 + .1), c = a + side * .42;
              sh.raised(fc, f, std::min(a, c), std::max(a, c), o.y + .001, t, .03, s.shutter);
            }
        }
      }
    }
    if (barn || chapel) {  // the head of the walls, under the rafters
      kit.mat = m_wood;
      const Rect o{m.cx - m.w / 2, m.cz - m.d / 2, m.cx + m.w / 2, m.cz + m.d / 2}, r{o.x0 + kThick, o.z0 + kThick, o.x1 - kThick, o.z1 - kThick};
      for (const Rect& q : {Rect{o.x0, o.z0, o.x1, r.z0}, Rect{o.x0, r.z1, o.x1, o.z1}, Rect{o.x0, r.z0, r.x0, r.z1}, Rect{r.x1, r.z0, o.x1, r.z1}}) sh.level(H, 1, q, s.trim);
    }
  }

  const Stair& st = in.stair;
  const Rect well{st.x0, st.z0, st.x1, st.z1};
  for (size_t i = 0; i < in.rooms.size(); ++i) {
    const Room& r = in.rooms[i];
    Tones t = tones_of(r.use, int(seed / 7 + i * 3));
    kit.mat = kPlaster;
    const double ceiling = r.y + r.high;
    for (int side = 0; side < 4; ++side) {
      const bool along_x = side < 2;
      const double at = side == 0 ? r.r.z0 : side == 1 ? r.r.z1 : side == 2 ? r.r.x0 : r.r.x1, sign = side % 2 ? -1 : 1;
      std::vector<Hole> holes;
      for (const Gap& g : in.gaps)
        if (g.floor == r.floor && g.along_x == along_x && (std::fabs(g.from - at) < .01 || std::fabs(g.to - at) < .01)) holes.push_back({g.at - g.w / 2, g.at + g.w / 2, g.y, g.y + g.h});
      Shaper::pierced(along_x ? r.r.x0 : r.r.z0, along_x ? r.r.x1 : r.r.z1, r.y, ceiling, holes, [&](double a, double c, double lo, double hi) { sh.upright(along_x, at, sign, a, c, lo, hi, t.wall); });
    }
    const bool holds = st.from >= 0 && r.wing == 0 && well.meets(r.r, -.01);
    Rect tower;
    const Rect* gone = holds ? &well : nullptr;
    if (r.use == "nave") tower = {masses[0].cx - 1.6, r.r.z0, masses[0].cx + 1.6, masses[0].cz - masses[0].d / 2 + 3.3}, gone = &tower;
    kit.mat = kWood;
    sh.spread(r.y, 1, r.r, gone, t.floor);
    kit.mat = kPlaster;
    if (!r.raftered) sh.spread(ceiling, -1, r.r, holds && r.floor + 1 < b.floors ? &well : nullptr, 0xeeeae0);
  }
  // The linings of windows and doorways.
  for (const Gap& g : in.gaps) {
    kit.mat = kWood;
    const uint32_t col = s.trim;
    const double u0 = g.at - g.w / 2, u1 = g.at + g.w / 2, t = g.y + g.h;
    const Rect r = g.ground();
    sh.level(g.y, 1, r, g.kind == Gap::kFront || g.kind == Gap::kInner ? 0x6b5640 : col), sh.level(t, -1, r, col);
    sh.upright(!g.along_x, u0, 1, g.from, g.to, g.y, t, col), sh.upright(!g.along_x, u1, -1, g.from, g.to, g.y, t, col);
  }
  // One flight above the other. The lowest is closed below, those above it leave headroom.
  if (st.from >= 0) {
    const uint32_t tread = 0x7a5a3c, board = 0xe4dccb;
    for (int f = 0; f < b.floors; ++f) {
      const double y = floor_y(k, f);
      kit.mat = kWood;
      if (f > 0) {  // the edge of the floor about the well, and what keeps people out of it
        for (int side : {0, 1}) sh.upright(true, side ? st.z1 : st.z0, side ? -1 : 1, st.x0, st.x1, y - kSlab, y, board), sh.upright(false, side ? st.x1 : st.x0, side ? -1 : 1, st.z0, st.z1, y - kSlab, y, board);
        const double z = st.z1 + .03;
        const int posts = std::max(2, int((st.x1 - st.x0) / .22));
        for (int i = 0; i <= posts; ++i) kit.box(st.x0 + .02 + (st.x1 - st.x0 - .04) * i / posts, y, z, .03, .86, .03, board, MeshBuilder::kNoTop | MeshBuilder::kNoBottom);
        kit.box((st.x0 + st.x1) / 2, y + .86, z, st.x1 - st.x0, .05, .06, tread);
        if (f + 1 == b.floors) {
          for (int i = 0; i < 4; ++i) kit.box(st.x1 + .03, y, st.z0 + .1 + i * (st.z1 - st.z0 - .1) / 4, .03, .86, .03, board, MeshBuilder::kNoTop | MeshBuilder::kNoBottom);
          kit.box(st.x1 + .03, y + .86, (st.z0 + st.z1) / 2, .06, .05, st.z1 - st.z0, tread);
        }
      }
      if (f + 1 == b.floors) break;
      const double rise = floor_y(k, f + 1) - y;
      const int n = int(std::ceil(rise / .21)) - 1;
      const double go = (st.x1 - st.x0) / n, up = rise / (n + 1), under = .2;
      for (int i = 0; i < n; ++i) {
        const double a = st.x1 - go * i, c = a - go, lo = y + up * i, hi = lo + up;
        sh.upright(false, a, 1, st.z0, st.z1, lo, hi, board), sh.level(hi, 1, {c, st.z0, a, st.z1}, tread);
        // Its side, down to the floor or to the slope below.
        const double low_a = f ? std::max(y, lo - under) : y, low_c = f ? std::max(y, hi - under) : y;
        sh.face({a, low_a, st.z1}, {c, low_c, st.z1}, {c, hi, st.z1}, {a, hi, st.z1}, {0, 0, 1}, board);
        if (f) sh.face({a, low_a, st.z0}, {c, low_c, st.z0}, {c, low_c, st.z1}, {a, low_a, st.z1}, {0, -1, 0}, board);
      }
      // The high end below the edge of the floor.
      sh.upright(false, st.x0, -1, st.z0, st.z1, f ? y + rise - up - under : y, std::min(y + rise - up, y + rise - kSlab), board);
    }
  }
  for (Piece p : in.pieces) {
    if (p.what != "lamp") p.w -= .04, p.d -= .04;  // clear of the walls and of its neighbours
    Joiner{sh, p, seed}.make();
  }
}

}  // namespace tessera::settlement
