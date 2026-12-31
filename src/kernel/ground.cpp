// The ground as it is drawn: one point per grid sample, with its colour.
#include "tessera/kernel/ground.hpp"

#include <algorithm>
#include <cmath>

#include "tessera/kernel/clip.hpp"
#include "tessera/kernel/noise.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera {
namespace {

double wave(double x, double z, double length, double salt) {  // -1..1
  return 2 * noise3({x / length + salt * 7.31, salt * 3.7, z / length - salt * 4.17}) - 1;
}
double step(double a, double b, double v) { return eased((v - a) / (b - a)); }

// Light and dark of the ground, -1..1, in waves of 128 to 8 metres: shorter
// ones would not survive on points a metre apart.
double ground_tone(double x, double z) { return clamp(.42 * (wave(x, z, 128, 1) + wave(x, z, 32, 2) + wave(x, z, 8, 3)), -1, 1); }

// Share of level ground not under stones too small to be placed one by one.
// They come in six sizes from 10 to 1 cm; among rocks they lie closer.
double bare_of_gravel(double rock) {
  double bare = 1;
  for (int size = 0; size < 6; ++size) bare *= 1 - .16 * (.3 * (1 - step(1.5, 4.5, size)) * (1 - rock) + .75 * rock);
  return bare;
}

// Colour of ground that nothing covers, as shown: grass where it is level
// enough, soil and broken stone where it is not, gravel averaged in.
// `rise` is the upward part of its normal.
void bare_ground(double x, double z, double rise, double tone, double out[3]) {
  static const double kStone[3] = {.262, .236, .205}, kSoil[3] = {.205, .140, .080};
  static const double kGrass[2][3] = {{.200, .310, .065}, {.345, .450, .115}};
  const double rough = step(.35, 1.1, wave(x, z, 16, 4) * .7 + wave(x, z, 7, 5) * .35 + 3 * (1 - rise));  // how rocky
  const double lush = .5 + .5 * clamp(wave(x, z, 23, 6) + .4 * wave(x, z, 9, 7), -1, 1);
  const double level = step(.70, .90, rise + .10 * tone) * (1 - .6 * rough);
  const double gravel = step(.55, .75, rise) * (1 - bare_of_gravel(rough));
  for (int k = 0; k < 3; ++k) {
    const double earth = kStone[k] * (1 + .4 * tone) + (kSoil[k] * (1 + .5 * tone) - kStone[k] * (1 + .4 * tone)) * .65;
    const double grass = (kGrass[0][k] + (kGrass[1][k] - kGrass[0][k]) * lush) * (1 + .35 * tone);
    double c = earth + (grass - earth) * level;
    c += (kStone[k] * .75 - c) * gravel;  // stones lean and shade each other
    out[k] = std::pow(clamp(c, 0, 1), 1 / 2.2);
  }
}

// Each hill's top is slid downwind by its own height: a long ramp towards the
// wind, a steep side in its lee. u runs with the wind.
double leaning(double u, double v, double size, double lean, double seed) {
  u = u / size * .72 + seed, v = v / size + seed;
  return layers(u - lean * layers(u, v, 2), v, 2);
}

// Wind wears hard snow down in sheets: a long shallow scoop that ends in a
// rounded step and curves about the high spots.
double ledges(double u, double v, double height) {
  const double bx = layers(u * .6 + 9, v * .6 + 9, 2), bz = layers(u * .6 + 31, v * .6 + 31, 2);
  const double level = height * 5 + 2 * layers(u * .26 + .9 * bx, v * .95 + .9 * bz, 2) + .3 * swells(u * .9 + 5, v * 2.6 + 5);
  const double sheet = std::floor(level), f = level - sheet, here = step(-.1, .5, swells(u * .4 + sheet * 3.3, v * .7 + sheet * 3.3));
  return (step(.62, 1, f) - step(0, .68, f)) * here;
}

}  // namespace

void turf_colour(double x, double z, double dry, double out[3]) {
  static const double kGreen[2][3] = {{.135, .235, .045}, {.235, .345, .075}}, kStraw[3] = {.47, .39, .16};
  const double lush = clamp(.5 + .5 * wave(x, z, 23, 6) + .2 * wave(x, z, 9, 7), 0, 1);
  // It dries in patches.
  const double straw = clamp(dry + .9 * dry * (1 - dry) * wave(x, z, 11, 9), 0, 1), light = 1 + .12 * ground_tone(x, z);
  for (int k = 0; k < 3; ++k) {
    const double green = kGreen[0][k] + (kGreen[1][k] - kGreen[0][k]) * lush;
    out[k] = (green + (kStraw[k] - green) * straw) * light;
  }
}

double turf_bloom(double x, double z, double out[3]) {
  const bool yellow = wave(x, z, 9.7, 10) > .2;
  out[0] = .80, out[1] = yellow ? .62 : .78, out[2] = yellow ? .10 : .70;
  return 2 * eased(.5 + wave(x, z, 6.1, 11));
}

std::vector<float> face_relief(const Context& ctx) {
  const Channel* face = ctx.find("stone.face");
  if (!face || face->n != ctx.n || face->comps != 2) return {};
  const int n = ctx.n;
  std::vector<float> out(size_t(n) * n);
  for (size_t k = 0; k < out.size(); ++k) out[k] = std::max(0.f, face->data[k * 2]);
  if (const Channel* edge = ctx.find("settlement.edge"))
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        const float* e = edge->cell(z * n + x);
        if (e[0] >= kBuried) out[size_t(z) * n + x] = 0;
        if (!e[1]) continue;
        for (int j = 0; j < 2; ++j)
          for (int i = 0; i < 2; ++i) out[size_t(std::min(n - 1, z + j)) * n + std::min(n - 1, x + i)] = 0;
      }
  return out;
}

Mesh ground_mesh(const Context& ctx, bool level) {
  const int n = ctx.n;
  const auto& h = ctx.find("terrain.height")->data;
  const Channel* cover = ctx.find("terrain.cover");
  const Channel* depth = ctx.find("hydro.depth");
  const Channel* snow = ctx.find("weather.snow");
  const Channel* spill = ctx.find("settlement.spill");  // earth and stones beside roads
  const Channel* sand = ctx.find("sand.depth");          // metres of loose sand
  const Channel* damp = ctx.find("sand.moisture");
  const Channel* wet = ctx.find("weather.wet");
  const Channel* shore = ctx.find("hydro.shore");      // what waves leave on it
  const Channel* turf = ctx.find("flora.turf");
  Mesh m;
  m.name = "terrain";
  m.positions.resize(size_t(n) * n * 3);
  m.colors.resize(m.positions.size());
  if (wet || damp || shore || sand || snow) m.film.assign(size_t(n) * n, 0.f);
  for (int z = 0; z < n; ++z)
    for (int x = 0; x < n; ++x) {
      int k = z * n + x;
      m.positions[k * 3] = float(x), m.positions[k * 3 + 1] = h[k], m.positions[k * 3 + 2] = float(z);
    }
  for (int z = 0; z + 1 < n; ++z)
    for (int x = 0; x + 1 < n; ++x) {
      uint32_t a = z * n + x, b = a + 1, c = a + n, d = c + 1;
      m.indices.insert(m.indices.end(), {a, c, b, b, c, d});
    }
  m.compute_normals();
  for (int k = 0; k < n * n; ++k) {
    int x = k % n, z = k / n;
    double ny = m.normals[k * 3 + 1];
    double a = cover ? cover->cell(k)[3] : 0;
    double bank = depth ? clamp(depth->data[k] * 6, 0, 1) : 0;
    const double tone = ground_tone(x, z);
    double rgb[3];
    bare_ground(x, z, level ? 1 : ny, tone, rgb);
    // Sand darkens as its pores fill.
    static const double kSand[3] = {0xec / 255.0, 0xc7 / 255.0, 0x80 / 255.0};
    const double beach = sand ? clamp(sand->data[k] * 8, 0, 1) : 0, left = shore ? shore->cell(k)[1] : 0, soaked = std::max(damp ? eased(damp->data[k]) : 0, eased(left));
    const double tint[3] = {1, 1 - .2 * bank, 1};
    if (!m.film.empty()) {
      // Grass and soil hide most of the water they hold; soaked sand shines.
      const double white = snow && snow->n == n ? clamp(snow->data[k] * 25, 0, 1) : 0;
      m.film[k] = float((1 - white) * std::max(wet ? .35 * wet->data[k] * (1 - beach) : 0, .9 * beach * eased((soaked - .6) / .4)));
    }
    double grown = 0, grass[3] = {0, 0, 0};
    if (turf && turf->comps == 4 && turf->cell(k)[0] > 0 && !(depth && depth->data[k] > .04f)) {
      const float* t = turf->cell(k);
      grown = t[0] * (level ? 1 : step(.55, .7, ny));
      turf_colour(x, z, t[2], grass);
      double bloom[3];
      const double share = t[3] > 0 ? t[3] * turf_bloom(x, z, bloom) : 0;
      for (int j = 0; j < 3; ++j) grass[j] = std::pow(clamp(share > 0 ? grass[j] + (bloom[j] - grass[j]) * share : grass[j], 0, 1), 1 / 2.2);
    }
    if (shore) m.film[k] = std::max(m.film[k], float(shore->cell(k)[0] * .8 * (1 - .75 * grown)));
    if ((snow || sand) && m.film[k] <= 0) {
      // Dry and loose: the wind combs it, see Mesh::film.
      const double white = snow && snow->n == n ? clamp(snow->data[k] * 25, 0, 1) : 0, paved = spill ? spill->cell(k)[3] : 0;
      m.film[k] = -kLoose * float(std::max(white, beach * (1 - soaked) * (1 - a) * (1 - grown) * (1 - paved)) * (1 - bank));
    }
    for (int j = 0; j < 3; ++j) {
      double c = rgb[j] * tint[j];
      if (cover) c = c * (1 - a) + cover->cell(k)[j] * (1 + .1 * tone) * a;
      c += (grass[j] - c) * grown;
      if (wet) c *= 1 - .24 * wet->data[k];  // wet ground is darker
      if (left > 0) c *= 1 - .4 * eased(left) * (1 - .7 * grown);
      if (beach > 0) c += (kSand[j] * (1 - .42 * soaked) - c) * beach;
      if (spill) c += (spill->cell(k)[j] - c) * spill->cell(k)[3];
      if (snow && snow->n == n) c += (.93 - c) * clamp(snow->data[k] * 25, 0, 1);
      if (shore) c += (.9 - c) * .22 * shore->cell(k)[2];  // bubbles too fine to draw
      m.colors[k * 3 + j] = float(std::pow(clamp(c, 0, 1), 2.2));
    }
  }
  return m;
}

const std::map<std::string, uint32_t>& soils() {
  static const std::map<std::string, uint32_t> s = {
      {"grass", 0x98bf57}, {"dirt", 0x86705a}, {"sand", 0xecc780}, {"rock", 0x88837b}, {"snow", 0xeaf5ff}};
  return s;
}

bool open_ground(const Context& ctx, int x, int z) {
  const int n = ctx.n;
  if (x < 0 || z < 0 || x + 1 >= n || z + 1 >= n) return false;
  const Channel *edge = ctx.find("settlement.edge"), *face = ctx.find("stone.face"), *depth = ctx.find("hydro.depth");
  for (int j = 0; j < 2; ++j)
    for (int i = 0; i < 2; ++i) {
      const int k = (z + j) * n + x + i;
      if (edge && edge->n == n && edge->cell(k)[0] > 0) return false;
      if (face && face->n == n && face->cell(k)[0] > 0) return false;
      if (depth && depth->n == n && depth->data[size_t(k)] > .02f) return false;
    }
  return !(edge && edge->n == n && edge->comps > 1 && edge->cell(z * n + x)[1] > 0);  // divided the way a road is
}

double snow_at(const Context& ctx, double x, double z) {
  const Channel* snow = ctx.find("weather.snow");
  if (!(x >= 0 && z >= 0 && x < ctx.n && z < ctx.n)) return 0;
  const int n = ctx.n, i = int(std::floor(x)), j = int(std::floor(z));
  if (!snow || snow->n != n || !open_ground(ctx, i, j)) return 0;
  const float* s = &snow->data[size_t(j) * n + i];
  const double u = x - i, v = z - j;
  return (s[0] * (1 - u) + s[1] * u) * (1 - v) + (s[n] * (1 - u) + s[n + 1] * u) * v;
}

double sink_in(double snow) {
  constexpr double kPacked = .55, kBears = .3;
  return snow > 0 ? kBears * (1 - std::exp(-kPacked * snow / kBears)) : 0;
}

double drift_form(double x, double z, double toward) {
  const double c = std::cos(toward), s = std::sin(toward), u = x * c + z * s, v = z * c - x * s;
  const double carved = step(0, .6, layers(x * .19 + 40, z * .19 + 40, 2) + .35);
  double h = .62 * leaning(u, v, 6.4, .55, 0) + .17 * leaning(u, v, 2.3, .6, 20) * (.4 + .6 * carved);
  h += .060 * ledges(u, v, h) * step(.2, .85, carved);
  return h + .002 * layers(x * 13, z * 13, 3) + .010 * leaning(u, v, .75, .5, 60) + .010 * layers(x * 1.3 + 7, z * 1.3 + 7, 2);
}

double drift_share(const Context& ctx, double snow) {
  const Json& d = ctx.record("terrain.drifts");
  return d.size() == 1 && snow > .12 ? d[0][1].number() * step(.12, .6, snow) : 0;
}

double drift_at(const Context& ctx, double x, double z) {
  const double snow = snow_at(ctx, x, z), share = drift_share(ctx, snow);
  return share > 0 ? std::max(share * drift_form(x, z, ctx.record("terrain.drifts")[0][0].number()), -.7 * snow) : 0;
}

double tread_height(const Context& ctx, double x, double z) { return ctx.height(x, z) + drift_at(ctx, x, z) - sink_in(snow_at(ctx, x, z)); }

const char* underfoot(const Context& ctx, double x, double y, double z) {
  const int n = ctx.n, i = std::clamp(int(std::floor(x)), 0, n - 2), j = std::clamp(int(std::floor(z)), 0, n - 2), k = ctx.index(x, z);
  if (y > ctx.height(x, z) + .1) return "wood";  // of a bridge
  if (ctx.depth(x, z) > .02) return "water";
  if (const Channel* edge = ctx.find("settlement.edge"); edge && edge->n == n && edge->cell(k)[0] > 0) return "paved";
  if (snow_at(ctx, x, z) > .01) return "snow";
  if (const Channel* face = ctx.find("stone.face"); face && face->n == n && face->cell(j * n + i)[0] > 0) return "rock";
  if (const Channel* sand = ctx.find("sand.depth"); sand && sand->n == n && sand->data[size_t(k)] > .02f) return "sand";
  if (const Channel* turf = ctx.find("flora.turf"); turf && turf->n == n && turf->cell(k)[0] > .3f) return "grass";
  if (const Channel* cover = ctx.find("terrain.cover"); cover && cover->n == n && cover->cell(k)[3] > .5f) {
    const float* c = cover->cell(k);
    const char* best = "earth";
    double least = 1e9;
    for (const auto& [name, rgb] : soils()) {
      const double r = c[0] - (rgb >> 16 & 255) / 255., g = c[1] - (rgb >> 8 & 255) / 255., b = c[2] - (rgb & 255) / 255., off = r * r + g * g + b * b;
      if (off < least) least = off, best = name.c_str();
    }
    return std::string(best) == "dirt" ? "earth" : best;
  }
  return "earth";
}

}  // namespace tessera
