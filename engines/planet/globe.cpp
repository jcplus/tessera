#include "globe.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::planet {
namespace {

constexpr double kRad = M_PI / 180;
constexpr double kOctave = 7.1;  // lumps of the finest of the broad shapes to a radius

double mixed(double a, double b, double t) { return a + (b - a) * t; }

}  // namespace

Globe::Globe(const GlobeForm& form) : form_(form) {
  shift_ = V3{double(stir(form.seed) & 0xfff), double(stir(form.seed + 1) & 0xfff), double(stir(form.seed + 2) & 0xfff)} * .29;
  // The sea fills the lowest parts up to its share of points spread evenly.
  const int count = 6000;
  std::vector<double> all;
  for (int i = 0; i < count; ++i) {
    const double y = 1 - 2 * (i + .5) / count, r = std::sqrt(1 - y * y), t = i * 2.399963229728653;
    all.push_back(base({r * std::cos(t), y, r * std::sin(t)}).v);
  }
  std::sort(all.begin(), all.end());
  shore_ = form.sea <= 0 ? all.front() - 1e-3 : form.sea >= 1 ? all.back() + 1e-3 : all[std::min(all.size() - 1, size_t(form.sea * count))];
  tall_ = std::max(1e-3, all.back() - shore_), deep_ = std::max(1e-3, shore_ - all.front());
}

// Lands and basins, then ranges, about -.1 .. .1.
Globe::Base Globe::base(V3 way) const {
  Base out{0, {}};
  for (const auto& [fast, much] : {std::pair{1.75, .104}, {3.55, .042}, {kOctave, .018}}) {
    const Knoll k = knolls(way * fast + shift_);
    out.v += much * k.value, out.slope = out.slope + k.slope * (much * fast);
  }
  return out;
}

Land Globe::at(V3 way, double cell) const {
  const double R = form_.radius;
  const Base b = base(way);
  const double over = b.v - shore_;
  // Most land is low; the highest parts stand far above it.
  double h, rise;
  if (over >= 0) {
    const double t = over / tall_;
    h = form_.relief * (.16 * t + .84 * t * t), rise = form_.relief * (.16 + 1.68 * t) / tall_;
  } else {
    const double t = std::min(1., -over / deep_);
    h = -.6 * form_.relief * t * (2 - t), rise = 1.2 * form_.relief * (1 - t) / deep_;
  }
  V3 slope = b.slope * (rise / R);
  // Belts of mountains and wide plains.
  const Knoll belt = knolls(way * 2.6 + shift_ * 1.7);
  const double t = clamp(over / tall_, -1, 1);
  const double rugged = over < 0 ? .10 : .08 + .92 * eased((t - .06) / .4) * eased((belt.value + .45) / .7), shore = eased(std::fabs(over) / (.05 * tall_));
  const double first = R / (2 * kOctave);
  // The gullies follow slopes wider than they are; what is finer lies on top.
  const double size = std::min({.12 * R, 1.3 * form_.relief, 900.});
  double spun = 0;
  for (double wide = first; wide > std::max(2.5 * cell, 6.); wide /= 2.03) {
    const double fade = clamp(wide / (2.5 * cell) - 1, 0, 1);
    const double much = fade * rugged * (.25 + .75 * shore) * std::min(.05 * wide, .16 * form_.relief * std::pow(wide / first, .75));
    const Knoll k = knolls(way * (R / wide) + shift_ * 3.1 + V3{spun, 0, spun});
    h += much * k.value, spun += 17.3;
    if (wide > size) slope = slope + k.slope * (much / wide);
  }
  if (form_.gullies > 0 && over > 0 && cell < size / 3) {
    GullyForm f;
    f.size = size, f.sets = 7, f.finest = 2 * cell, f.steep = .45, f.gentle = .06, f.seed = form_.seed;
    Hillside land{way * R, way, slope - way * dot(slope, way), clamp(belt.value * 2, -1, 1)};
    h += form_.gullies * shore * gullied(land, f).rise;
  }
  Land out;
  out.height = h;
  const double lat = std::fabs(std::asin(clamp(way.y, -1, 1))) / kRad;
  // Relief is taken for that of the Earth, so that small planets have snowy tops too.
  out.temperature = 28 - .0068 * lat * lat - 46 * std::max(0., h) / std::max(1., form_.relief);
  out.moisture = clamp(.62 + .75 * knolls(way * 2.3 + shift_ * .6).value - .45 * std::exp(-std::pow((lat - 25) / 9, 2)), 0, 1);
  return out;
}

void Globe::colour(const Land& land, double steep, double relief, double out[3]) {
  const auto toward = [&](double r, double g, double b, double share) {
    const double to[3] = {r, g, b};
    for (int k = 0; k < 3; ++k) out[k] = mixed(out[k], to[k], share);
  };
  const double cold = land.temperature;
  if (land.height < 0) {
    const double shallow = std::exp(land.height / (.012 * relief));
    out[0] = .008, out[1] = .040, out[2] = .095;
    toward(.03, .20, .24, shallow);
    toward(.72, .78, .84, eased((-7 - cold) / 5));  // frozen over
    return;
  }
  out[0] = .56, out[1] = .42, out[2] = .235;                            // desert
  toward(.27, .36, .105, eased((land.moisture - .22) / .22));         // grass
  toward(.115, .19, .050, eased((land.moisture - .48) / .2) * eased((cold + 1) / 5));  // woods
  toward(.23, .215, .145, eased((3 - cold) / 6));                       // heath of the cold
  toward(.235, .21, .185, eased((steep - .5) / .45));                   // bare rock
  toward(.60, .49, .31, 1 - eased(land.height / (.0035 * relief)));     // beach
  toward(.84, .87, .92, eased((-5 - cold) / 5) * (1 - .8 * eased((steep - .9) / .6)));
}

Mesh surroundings(const Globe& globe, const Seat& seat, const Rim& rim, double datum, int detail) {
  Mesh m;
  m.name = "planet.land";
  const double R = globe.form().radius, relief = globe.form().relief, mid = (rim.n - 1) / 2.;
  const int side = rim.n - 1, round = 4 * side;
  struct Start {
    double x, z, turn, theta;
  };
  std::vector<Start> start;
  double widest = 0;
  for (int i = 0; i < round; ++i) {
    const int s = i / side, t = i % side;
    const double x = s == 0 ? t : s == 1 ? side : s == 2 ? side - t : 0, z = s == 0 ? 0 : s == 1 ? t : s == 2 ? side : side - t;
    const double dx = x - mid, dz = z - mid;
    start.push_back({x, z, std::atan2(dz, dx), std::asin(std::min(1., std::hypot(dx, dz) / R))});
    widest = std::max(widest, start.back().theta);
  }
  const V3 centre{mid, -R, mid};
  // How far the border of the map is from what the globe has there: nothing,
  // unless the ground was shaped otherwise. Beyond the border this runs out.
  std::vector<double> apart;
  for (int i = 0; i < round; ++i) {
    const Start& s = start[size_t(i)];
    apart.push_back(rim.height[size_t(i)] + datum - std::max(0., globe.at(seat.under(s.x - mid, s.z - mid), 1).height));
  }
  // One point: `grown` times as far as the border.
  const auto put = [&](int i, double grown, double cell) {
    const Start& s = start[size_t(i)];
    const double rounded = eased((grown - 1) / 1.2), theta = std::min(M_PI, mixed(s.theta, widest, rounded) * grown);
    const V3 local{std::sin(theta) * std::cos(s.turn), std::cos(theta), std::sin(theta) * std::sin(s.turn)};
    const V3 way = seat.x * local.x + seat.up * local.y + seat.z * local.z;
    const Land land = globe.at(way, cell);
    const double own = eased((grown - 1) / .8), tinted = eased((grown - 1) / .35);
    const bool wet = land.height < 0;
    const double height = std::max(0., land.height) - datum + apart[size_t(i)] * (1 - own);
    V3 p = centre + local * (R + height);
    if (own < 1) {
      // The map stands upright on its plane, the planet about its middle.
      const double edge = rim.height[size_t(i)], tilt = std::sin(s.theta) * edge;
      p = p + V3{-tilt * std::cos(s.turn), edge * (1 - std::cos(s.theta)), -tilt * std::sin(s.turn)} * (1 - own);
    }
    m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)});
    double c[3];
    Globe::colour(land, 0, relief, c);
    for (int k = 0; k < 3; ++k) m.colors.push_back(float(mixed(rim.colour[size_t(i) * 3 + size_t(k)], c[k], tinted)));
    m.film.push_back(wet && land.temperature > -9 && tinted >= 1 ? kOpenWater : 0.f);
  };
  std::vector<uint32_t> last, now;
  int stride = 1;
  double grown = 1;
  for (int i = 0; i < round; ++i) last.push_back(uint32_t(i)), put(i, 1, 1);
  while (widest * grown < M_PI - 1e-9) {
    const bool halve = round / stride > detail && round / stride % 2 == 0;
    const int count = round / stride, next = halve ? count / 2 : count;
    double step = 1 + 2 * M_PI / next * 1.05;
    // Towards the far side the way round shortens again and steps stay even.
    const double theta = widest * grown;
    const double ahead = std::min(theta * (step - 1), .05);
    if (theta + 1.6 * ahead >= M_PI) break;
    grown = (theta + ahead) / widest;
    if (halve) stride *= 2;
    now.clear();
    for (int i = 0; i < next; ++i) now.push_back(uint32_t(m.positions.size() / 3)), put(i * stride, grown, ahead * R);
    for (int i = 0; i < next; ++i) {
      const uint32_t b0 = now[size_t(i)], b1 = now[size_t((i + 1) % next)];
      if (halve) {
        const uint32_t a0 = last[size_t(2 * i)], a1 = last[size_t(2 * i + 1)], a2 = last[size_t((2 * i + 2) % count)];
        m.indices.insert(m.indices.end(), {a0, a1, b0, a1, b1, b0, a1, a2, b1});
      } else {
        const uint32_t a0 = last[size_t(i)], a1 = last[size_t((i + 1) % count)];
        m.indices.insert(m.indices.end(), {a0, a1, b0, a1, b1, b0});
      }
    }
    last = now;
  }
  // The far side closes in one point.
  const uint32_t pole = uint32_t(m.positions.size() / 3);
  put(0, M_PI / widest, .05 * R);
  for (size_t i = 0; i < last.size(); ++i) m.indices.insert(m.indices.end(), {last[i], last[(i + 1) % last.size()], pole});
  m.compute_normals();
  // Steep ground is bare: known only now that the surface is.
  for (size_t k = 0; k < m.positions.size() / 3; ++k) {
    const V3 p{m.positions[k * 3], m.positions[k * 3 + 1], m.positions[k * 3 + 2]}, n{m.normals[k * 3], m.normals[k * 3 + 1], m.normals[k * 3 + 2]};
    const double up = clamp(dot(unit(p - centre), n), .05, 1), steep = std::sqrt(1 - up * up) / up, bare = eased((steep - .5) / .45) * (m.film[k] > 0 ? 0 : 1);
    const float rock[3] = {.235f, .21f, .185f};
    if (m.colors[k * 3 + 2] < .5f)
      for (size_t j = 0; j < 3; ++j) m.colors[k * 3 + j] += float((rock[j] - m.colors[k * 3 + j]) * bare);
  }
  return m;
}

}  // namespace tessera::planet
