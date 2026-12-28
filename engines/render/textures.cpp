#include "textures.hpp"

#include <algorithm>
#include <cmath>

#include "tessera/kernel.hpp"
#include "tessera/kernel/loom.hpp"

namespace tessera::render {
namespace {

double ramp(double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0., 1.); return t * t * (3 - 2 * t); }
struct Tint { double r, g, b; };
Tint operator*(Tint c, double k) { return {c.r * k, c.g * k, c.b * k}; }
Tint mix(Tint a, Tint b, double t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }

struct Spot { Tint c; double h, rough, metal; };

// Poured between boards: their grain and seams, ties in rows, blow holes. New;
// what the years do to it comes from the grime engine.
Spot concrete(const Loom& l, double u, double v) {
  const int boards = 8;
  const double y = v * boards, row = std::floor(y), in = y - row, step = l.dice(int(row), 0, 90) - .5;
  const double seam = 1 - ramp(0, .035, std::min(in, 1 - in)), butt = std::fabs(std::fmod(u * 2 + l.dice(int(row), 1, 91), 1.) - .5);
  const double end = 1 - ramp(0, .004, butt);
  const double grain = l.lump(u, v, 6, 512, 5) * .5 + l.lump(u, v, 14, 256, 6) * .5;
  const double cloudy = l.heap(u, v, 3, 3, 5, 10), fine = l.heap(u, v, 48, 48, 4, 20);
  double a, b, w, h = .66 + .10 * step + .05 * (grain - .5) + .06 * (cloudy - .5) + .04 * (fine - .5);
  h -= .16 * seam + .12 * end;
  l.cells(u, v, 46, 40, a, b, w);
  const double hole = w > .72 ? 1 - ramp(.03, .05 + .17 * (w - .72), a) : 0;
  h -= .30 * hole;
  // Holes of the ties that held the boards.
  const double tx = std::fabs(std::fmod(u * 4, 1.) - .5) / 4, ty = std::fabs(std::fmod(v * 2, 1.) - .5) / 2, tie = std::hypot(tx, ty);
  h -= .45 * (1 - ramp(.0032, .0042, tie));
  Tint c = mix({.235, .235, .225}, {.36, .355, .335}, .25 + .5 * cloudy + .5 * (fine - .5) + .30 * step + .2 * (grain - .5));
  c = c * (1 - .45 * std::max({seam * .7, hole, end * .7}));
  return {c, h, .74 + .16 * fine, 0};
}

// What is under the skin of concrete: stones in grit.
Spot aggregate(const Loom& l, double u, double v) {
  double a, b, w, a2, b2, w2;
  const double wu = u + .012 * (l.heap(u, v, 20, 20, 2, 710) - .5), wv = v + .012 * (l.heap(u, v, 20, 20, 2, 715) - .5);
  l.cells(wu, wv, 44, 75, a, b, w), l.cells(wu, wv, 110, 78, a2, b2, w2);
  const double fine = l.heap(u, v, 90, 90, 3, 720), big = ramp(.06, .30, b - a) * ramp(.25, .4, w), small = ramp(.08, .3, b2 - a2) * ramp(.5, .6, w2) * (1 - big);
  Tint c = mix({.24, .235, .22}, {.36, .35, .325}, fine);
  c = mix(c, mix(Tint{.26, .25, .235}, {.47, .445, .40}, w * 1.4 - .4), big * .85), c = mix(c, mix(Tint{.25, .24, .225}, {.43, .41, .38}, w2), small * .7);
  return {c, .22 + .42 * big * (.6 + .4 * w) + .16 * small + .18 * (fine - .5), .9 - .15 * big, 0};
}

// Floors: trowelled, with joints cut in and pitted.
Spot floor(const Loom& l, double u, double v) {
  const double cloudy = l.heap(u, v, 3, 3, 6, 110), fine = l.heap(u, v, 64, 64, 4, 120);
  double a, b, w, h = .72 + .08 * (cloudy - .5) + .06 * (fine - .5);
  l.cells(u, v, 70, 140, a, b, w);
  const double pit = w > .93 ? 1 - ramp(.02, .10 + 1.2 * (w - .93), a) : 0;
  h -= .22 * pit;
  const double jx = std::min(u, 1 - u), jy = std::min(v, 1 - v), joint = 1 - ramp(.0012, .0024, std::min(jx, jy));
  h -= .5 * joint;
  Tint c = mix({.17, .17, .162}, {.29, .285, .27}, .2 + .7 * cloudy + .5 * (fine - .5));
  c = c * (1 - .6 * std::max(joint, pit * .6));
  return {c, h, .72 + .12 * (fine - .5), 0};
}

// Steel under paint, laid on with a broad brush.
Spot steel(const Loom& l, double u, double v) {
  const double big = l.heap(u, v, 4, 4, 5, 210), fine = l.heap(u, v, 60, 60, 3, 220), brush = l.lump(u, v, 4, 512, 240) * .6 + l.lump(u, v, 9, 200, 241) * .4, peel = l.heap(u, v, 40, 40, 3, 250);
  Tint c = mix({.125, .14, .135}, {.18, .195, .185}, big * .7 + .3 * brush);
  return {c, .70 + .10 * (peel - .5) + .10 * (brush - .5) + .05 * (fine - .5), .40 + .10 * peel + .06 * brush, 0};
}

// Boards laid side by side: rings cut along, pores, a knot here and there.
Spot timber(const Loom& l, double u, double v, bool bare) {
  const int boards = 6;
  const double y = v * boards, row = std::floor(y), in = y - row, tone = l.dice(int(row), 0, 800);
  const double bend = .30 * (l.heap(u, v, 2, 12, 3, uint32_t(810)) - .5) + .02 * (l.lump(u, v, 5, 60, 815) - .5);
  double a, b, w;
  l.cells(u, v, 4, 820, a, b, w);
  const double knot = w > .72 ? 1 - ramp(.02, .22, a) : 0, rings = (in - .5 + bend + .12 * knot) * (9 + 5 * tone) + tone * 7;
  const double f = rings - std::floor(rings), late = ramp(.45, .92, f) * (1 - ramp(.92, 1, f));
  const double pore = ramp(.60, .82, l.lump(u, v, 40, 700, 830)), fine = l.heap(u, v, 30, 400, 3, 840);
  const double gap = 1 - ramp(.004, .012, std::min(in, 1 - in));
  Tint c = mix({.36, .21, .105}, {.215, .108, .046}, .65 * late + .35 * tone + .4 * (fine - .5));
  c = mix(c, {.10, .045, .02}, .6 * knot * ramp(.3, .8, .5 + .5 * std::sin(a * 60)));
  c = c * (1 - .28 * pore) * (1 - .8 * gap);
  if (bare) {
    const double g = (c.r + c.g + c.b) / 3;
    c = mix(c, Tint{g, g * .97, g * .9} * 1.25, .30);
    return {c, .55 + .30 * late - .30 * pore + .10 * (fine - .5) - .5 * gap, .88, 0};
  }
  return {c, .72 + .04 * late - .05 * pore - .5 * gap, .30 + .12 * fine, 0};
}
Spot wood(const Loom& l, double u, double v) { return timber(l, u, v, false); }
Spot raw_wood(const Loom& l, double u, double v) { return timber(l, u, v, true); }

// Rust through and through: scales that lift, pits, runs of darker water.
Spot rust(const Loom& l, double u, double v) {
  const double big = l.heap(u, v, 5, 5, 6, 310), fine = l.heap(u, v, 60, 60, 4, 320), run = l.heap(u, v, 30, 2, 4, 330);
  double a, b, w;
  const double wu = u + .03 * (l.heap(u, v, 9, 9, 3, 340) - .5), wv = v + .03 * (l.heap(u, v, 9, 9, 3, 345) - .5);
  l.cells(wu, wv, 14, 350, a, b, w);
  const double scale = ramp(.03, .10, b - a) * ramp(.42, .5, w), old = ramp(.60, .68, big);
  Tint c = mix({.085, .035, .022}, {.33, .135, .055}, .15 + .7 * big + .5 * (fine - .5));
  c = mix(c, {.42, .21, .085}, ramp(.6, .8, fine) * .5), c = mix(c, {.06, .035, .03}, ramp(.55, .75, run) * .6), c = mix(c, Tint{.16, .15, .14}, old * .35);
  return {c, .45 + .22 * scale * (.6 + .4 * w) + .25 * (fine - .5) + .12 * (big - .5), .86 + .12 * (fine - .5) - .22 * old, .25 * old};
}

// Threads laid over each other in all ways, matted, with thicker ones on top.
Spot silk(const Loom& l, double u, double v) {
  double h = .30 + .15 * (l.heap(u, v, 6, 6, 4, 410) - .5), top = 0;
  for (int k = 0; k < 9; ++k) {
    // Ways that come back to themselves: whole turns along and across.
    static const int ways[9][2] = {{7, 2}, {-5, 6}, {3, 8}, {9, -3}, {-8, 5}, {2, -9}, {13, 6}, {-6, 14}, {11, -12}};
    const double bend = .055 * (l.heap(u, v, 3, 3, 3, uint32_t(420 + k * 9)) - .5) + .02 * (l.lump(u, v, 14, 14, uint32_t(424 + k * 9)) - .5);
    const double at = (u + bend) * ways[k][0] * 2 + (v + bend) * ways[k][1] * 2, f = std::fabs(at - std::floor(at) - .5) * 2;
    const double there = ramp(.42, .56, l.heap(u, v, 5, 5, 3, uint32_t(427 + k * 9))), thread = there * ramp(.78 - .012 * k, 1, f);
    h = std::max(h, thread * (.42 + .055 * k)), top = std::max(top, thread);
  }
  const double fine = l.heap(u, v, 90, 90, 3, 520), dirt = ramp(.52, .74, l.heap(u, v, 4, 4, 5, 530));
  Tint c = mix({.50, .47, .41}, {.80, .775, .71}, .2 + .8 * h + .25 * (fine - .5));
  c = mix(c, {.27, .235, .18}, dirt * (1 - .6 * top) * .7);
  return {c, h + .05 * (fine - .5), .62 - .20 * top + .12 * dirt, 0};
}

// Knitted stitches in rows.
Spot knit(const Loom& l, double u, double v) {
  const int across = 24, up = 32;
  const double x = u * across, y = v * up, fx = x - std::floor(x), side = fx < .5 ? fx * 2 : (1 - fx) * 2;
  const double yy = y + .55 * side, fy = yy - std::floor(yy), leg = std::sin(side * M_PI) * (1 - .55 * std::pow(std::fabs(fy - .5) * 2, 2)), fuzz = l.heap(u, v, 120, 120, 3, 610);
  const double shade = .55 + .45 * leg + .3 * (fuzz - .5);
  return {{.8 * shade, .8 * shade, .8 * shade}, .2 + .7 * leg + .12 * (fuzz - .5), .93, 0};
}

struct Kind { const char* id; double span, relief; Spot (*at)(const Loom&, double, double); const char* what; const char* under = ""; };
constexpr Kind kKinds[] = {
    {"concrete", 4.8, .035, concrete, "poured between boards", "aggregate"}, {"floor", 6, .02, floor, "a trowelled floor with joints", "aggregate"},
    {"aggregate", 2, .02, aggregate, "stones in grit, what is under the skin of concrete"}, {"wood", 1.2, .004, wood, "varnished boards", "raw_wood"}, {"raw_wood", 1.2, .004, raw_wood, "the same boards bare"},
    {"steel", 2.4, .004, steel, "painted plate", "rust"}, {"rust", 2, .008, rust, "rust in scales"},
    {"silk", 3, .05, silk, "matted threads"}, {"knit", .16, .003, knit, "knitted wool, grey, to be tinted"},
};

}  // namespace

namespace {
const Kind& kind_of(const std::string& kind) {
  for (const Kind& o : kKinds)
    if (kind == o.id) return o;
  throw Error("unknown texture '" + kind + "'");
}
void lean(Texture& t) {
  const int size = t.size;
  const double per = t.relief * size / t.span / 2;
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x) {
      const auto h = [&](int a, int b) { return double(t.data[(size_t((b + size) % size) * size_t(size) + size_t((a + size) % size)) * kTexel + 3]); };
      float* o = &t.data[(size_t(y) * size_t(size) + size_t(x)) * kTexel];
      o[4] = float((h(x + 1, y) - h(x - 1, y)) * per), o[5] = float((h(x, y + 1) - h(x, y - 1)) * per);
    }
}
}  // namespace

Texture texture(const std::string& kind, int size, uint32_t seed) {
  const Kind& k = kind_of(kind);
  if (size < 16 || size > 2048) throw Error("size must be 16..2048");
  Texture t;
  t.size = size, t.span = k.span, t.relief = k.relief;
  t.data.resize(size_t(size) * size_t(size) * kTexel);
  const Loom loom{seed};
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x) {
      const Spot s = k.at(loom, (x + .5) / size, (y + .5) / size);
      float* o = &t.data[(size_t(y) * size_t(size) + size_t(x)) * kTexel];
      o[0] = float(clamp(s.c.r, 0, 1)), o[1] = float(clamp(s.c.g, 0, 1)), o[2] = float(clamp(s.c.b, 0, 1)), o[3] = float(clamp(s.h, 0, 1));
      o[6] = float(clamp(s.rough, .05, 1)), o[7] = float(clamp(s.metal, 0, 1));
    }
  lean(t);
  return t;
}

// A new surface with its years laid over it. The live renderer does the same
// for each point it draws (worn in draw.mjs).
Texture worn_texture(const std::string& kind, int size, uint32_t seed, const std::vector<float>& wear, int cells, double span) {
  const Kind& k = kind_of(kind);
  const std::string below = *k.under ? k.under : k.id;
  if (size < 16 || size > 2048) throw Error("size must be 16..2048");
  const int part = 512;
  const Texture skin = texture(kind, part, seed), under = texture(below, part, seed);
  // Whole squares of the new one go into it, so that it still repeats.
  const double whole = std::max(1., std::round(span / k.span)), whole2 = std::max(1., std::round(span / under.span));
  Texture t;
  t.size = size, t.span = span, t.relief = std::max(k.relief, under.relief);
  t.data.resize(size_t(size) * size_t(size) * kTexel);
  const auto sample = [](const float* data, int n, int comps, double u, double v, float* out) {
    const double x = u * n - .5, y = v * n - .5;
    const int i = int(std::floor(x)), j = int(std::floor(y));
    const float a = float(x - i), b = float(y - j);
    const auto cell = [&](int p, int q) { return data + size_t(Loom::wrap(q, n)) * size_t(n) * size_t(comps) + size_t(Loom::wrap(p, n) * comps); };
    const float *p = cell(i, j), *q = cell(i + 1, j), *r = cell(i, j + 1), *s = cell(i + 1, j + 1);
    for (int c = 0; c < comps; ++c) out[c] = (p[c] * (1 - a) + q[c] * a) * (1 - b) + (r[c] * (1 - a) + s[c] * a) * b;
  };
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x) {
      const double u = (x + .5) / size, v = (y + .5) / size;
      float a[kTexel], b[kTexel], w[9];
      sample(skin.data.data(), part, kTexel, u * whole, v * whole, a), sample(under.data.data(), part, kTexel, u * whole2, v * whole2, b), sample(wear.data(), cells, 9, u, v, w);
      // The edge of a flake follows the grain of what it breaks from.
      const double on = ramp(.42, .58, w[0] + (a[3] - .66) * .8 + (b[3] - .4) * .5 * w[1]), bare = 1 - on;
      const double fissure = 1 - ramp(0, std::max(.0012, span / size), w[2]);
      Tint c = mix(Tint{b[0], b[1], b[2]}, {a[0], a[1], a[2]}, on);
      const double grey = (c.r + c.g + c.b) / 3;
      c = mix(c, Tint{grey, grey * .98, grey * .93} * 1.25, .75 * w[8]);
      double h = b[3] * .55 - .25 * w[1] + (a[3] - (b[3] * .55 - .25 * w[1])) * on, rough = b[6] + (a[6] - b[6]) * on, metal = b[7] + (a[7] - b[7]) * on;
      const double low = clamp(1.25 - a[3] * on - b[3] * bare, 0, 1);  // dirt goes into what lies deep
      const double dirt = clamp(w[3] * (.55 + .9 * low), 0, 1), red = clamp(w[4] * (.6 + .7 * low), 0, 1), lime = ramp(.08, .75, w[5] * (.6 + .8 * b[3])), moss = ramp(.16, .50, w[6] * (.35 + 1.1 * low) - .10 * a[3]);
      c = mix(c, c * .30, dirt * .85), c = mix(c, {.13 + .10 * b[3], .048 + .045 * b[3], .018 + .01 * b[3]}, red * .8), c = mix(c, {.46, .45, .42}, lime * .55), c = mix(c, {.05 + .03 * h, .062 + .035 * h, .03}, moss * .8);
      c = c * (1 - .40 * w[7] * (.4 + .6 * bare)) * (1 - .75 * fissure);
      h -= .35 * fissure, h += .06 * lime + .08 * moss;
      rough = rough + (.92 - rough) * std::max({dirt * .6, red, lime * .7, moss}) - .22 * w[7] * (1 - moss), metal *= (1 - dirt) * (1 - red);
      float* o = &t.data[(size_t(y) * size_t(size) + size_t(x)) * kTexel];
      o[0] = float(clamp(c.r, 0, 1)), o[1] = float(clamp(c.g, 0, 1)), o[2] = float(clamp(c.b, 0, 1)), o[3] = float(clamp(h, 0, 1)), o[6] = float(clamp(rough, .05, 1)), o[7] = float(clamp(metal, 0, 1));
    }
  lean(t);
  return t;
}

Json describe_textures() {
  Json out = Json::object();
  for (const Kind& k : kKinds) {
    Json o = Json::object();
    o["what"] = std::string(k.what), o["span"] = k.span, o["relief"] = k.relief;
    if (*k.under) o["under"] = std::string(k.under);
    out[k.id] = o;
  }
  return out;
}

}  // namespace tessera::render
