// Short sounds from three things: noise through a filter, a gliding tone, and
// the modes that a blow sets ringing in a material.
#include <algorithm>
#include <cmath>

#include "sound.hpp"

namespace tessera::sound {
namespace {

struct Mode {
  double hz, share, seconds;
};
struct Matter {
  const char* name;
  std::vector<Mode> modes;  // of a piece of a kilogram
  double click;             // Hz of the noise as it is touched
  double loud;              // dB against wood
};
const std::vector<Matter>& matter() {
  static const std::vector<Matter> m = {
      {"wood", {{182, 1, .11}, {331, .6, .08}, {587, .34, .05}, {921, .2, .03}}, 1500, 0},
      {"stone", {{640, 1, .035}, {1130, .7, .028}, {1870, .5, .02}, {2950, .25, .012}}, 2300, 0},
      {"metal", {{413, .8, .34}, {867, .7, .5}, {1481, .5, .42}, {2277, .35, .3}, {3490, .22, .2}}, 3600, 4},
      {"rubber", {{92, 1, .07}, {171, .35, .05}}, 420, -9},
      {"ice", {{980, 1, .05}, {1710, .7, .04}, {2830, .5, .03}, {4300, .3, .02}}, 3800, 0},
      {"glass", {{1420, .5, .2}, {2630, .4, .14}, {4110, .25, .1}}, 4200, 0},
      {"flesh", {{74, 1, .05}, {130, .3, .03}}, 300, -10},
      {"earth", {{88, 1, .05}, {150, .3, .03}}, 420, -9},
      {"grass", {{84, 1, .045}, {140, .25, .03}}, 900, -11},
      {"sand", {{76, 1, .04}, {120, .2, .03}}, 1100, -12},
      {"snow", {{70, 1, .04}, {110, .2, .03}}, 1300, -14},
      {"paved", {{210, .7, .03}, {520, .5, .025}, {1240, .3, .015}}, 1900, -1},
      {"rock", {{640, 1, .035}, {1130, .7, .028}, {1870, .5, .02}}, 2300, 0},
      {"water", {{120, .6, .05}}, 900, -4}};
  return m;
}
const Matter& of(const std::string& name) {
  for (const Matter& m : matter())
    if (name == m.name) return m;
  throw Error("sound knows no material '" + name + "'");
}

class Maker {
 public:
  Maker(uint32_t seed, double rate) : rate_(rate), dice_(seed) {}
  double dice() { return dice_(); }
  double dice(double lo, double hi) { return lo + (hi - lo) * dice_(); }

  // Rises in `rise` seconds and dies away to a ten thousandth over `t`.
  double shape(double s, double t, double rise) const { return s < rise ? s / rise : std::exp(-7 * (s - rise) / std::max(.004, t - rise)); }
  void hiss(Filter::Kind kind, double hz, double to, double q, double t, double loud, double at = 0, double rise = .002) {
    Filter f;
    const size_t from = room(at, t), count = size_t(t * rate_);
    // A narrow band holds less of the noise; made up for, so that `loud` is what is heard.
    for (size_t i = 0; i < count; ++i) {
      if (i % 32 == 0) f.set(kind, hz * std::pow(to / hz, double(i) / double(count)), q, rate_), gain_ = 1 / std::sqrt(share(kind, hz, q));
      out_[from + i] += float(f(dice_() * 2 - 1) * gain_ * loud * shape(double(i) / rate_, t, rise));
    }
  }
  void tone(double hz, double to, double t, double loud, double at = 0, double rise = .002) {
    const size_t from = room(at, t), count = size_t(t * rate_);
    double turn = 0;
    for (size_t i = 0; i < count; ++i) {
      turn += hz * std::pow(to / hz, double(i) / double(count)) / rate_;
      out_[from + i] += float(std::sin(2 * kPi * turn) * loud * shape(double(i) / rate_, t, rise));
    }
  }
  void ring(const Matter& m, double pitch, double loud, double at = 0, double longer = 1) {
    for (const Mode& k : m.modes) {
      const double hz = k.hz * pitch * (1 + (dice_() - .5) * .02);
      if (hz < rate_ * .45) tone(hz, hz, k.seconds * longer * 3, loud * k.share, at, .001);
    }
  }
  void grains(int n, double lo, double hi, double over, double loud) {
    for (int i = 0; i < n; ++i) {
      const double hz = dice(lo, hi);
      hiss(Filter::Band, hz, hz, 2, dice(.012, .035), loud * dice(.35, 1), dice() * over, .001);
    }
  }
  // Something that sticks and gives way over and over.
  void creak(double hz, double t, double loud, double at = 0) {
    for (double x = 0; x < t;) {
      const double k = x / t, f = hz * (1 + k * .5 + dice() * .08);
      hiss(Filter::Band, f, f, 9, .03, loud * std::sin(kPi * std::min(1., k + .08)) * dice(.6, 1.2), at + x, .001);
      x += .016 + .03 * std::fabs(std::sin(k * 5 + hz)) + dice() * .012;
    }
  }
  // As loud as asked in its loudest moment, by what of it an ear takes in:
  // little of what is low.
  Made done(double level) {
    const double low = std::exp(-2 * kPi * 180 / rate_);
    const size_t window = size_t(.035 * rate_);
    std::vector<double> sum(out_.size() + 1, 0);
    double slow = 0;
    for (size_t i = 0; i < out_.size(); ++i) {
      slow = out_[i] + (slow - out_[i]) * low;
      sum[i + 1] = sum[i] + (out_[i] - slow) * (out_[i] - slow);
    }
    double most = 1e-12;
    for (size_t i = window; i < sum.size(); i += 16) most = std::max(most, (sum[i] - sum[i - window]) / double(window));
    if (sum.size() <= window) most = std::max(most, sum.back() / double(window));
    const float k = float(1 / std::sqrt(most));
    for (float& v : out_) v *= k;
    return {std::move(out_), level};
  }
  std::vector<float>& raw() { return out_; }

 private:
  double share(Filter::Kind kind, double hz, double q) const {
    const double all = rate_ / 2;
    return std::max(1e-4, (kind == Filter::Band ? kPi / 2 * hz / q : kind == Filter::Low ? 1.11 * hz : all - hz) / all);
  }
  size_t room(double at, double t) {
    const size_t from = size_t(at * rate_), need = from + size_t(t * rate_) + 1;
    if (out_.size() < need) out_.resize(need, 0.f);
    return from;
  }
  double rate_, gain_ = 1;
  Rng dice_;
  std::vector<float> out_;
};

// The heel comes down first and the ball follows; loose ground is a handful of grains.
double tread(Maker& m, const std::string& on, double pitch) {
  const auto low = [&](double hz, double t, double loud) { m.hiss(Filter::Low, hz * pitch, hz * pitch, .7, t, loud); };
  const auto band = [&](double hz, double to, double q, double t, double loud, double at = 0, double rise = .002) { m.hiss(Filter::Band, hz * pitch, to * pitch, q, t, loud, at, rise); };
  if (on == "snow") return low(190, .18, .5), m.grains(14, 1500, 4100, .13, .5), band(1080, 640, 2.4, .2, .45, .01, .03), 50;
  if (on == "paved") return low(250, .1, .8), band(1250, 1250, .8, .05, .4), m.grains(4, 2600, 4400, .07, .16), band(900, 900, .8, .05, .2, .07), 50;
  if (on == "rock" || on == "stone") return m.tone(168 * pitch, 120 * pitch, .08, .5), band(2100, 2100, .8, .035, .7), band(900, 900, .8, .05, .3, .06), 52;
  if (on == "wood") return m.ring(of("wood"), .7 * pitch, .7), low(160, .12, .6), band(1500, 1500, .8, .03, .3), m.ring(of("wood"), .85 * pitch, .3, .07), 55;
  if (on == "grass") return low(170, .13, .5), m.grains(12, 3300, 6500, .13, .36), band(4300, 3400, .8, .14, .2, .02, .03), 45;
  if (on == "sand") return low(140, .12, .6), m.hiss(Filter::Low, 1500 * pitch, 520 * pitch, .7, .26, .7, 0, .045), m.grains(5, 1200, 2300, .16, .08), 44;
  if (on == "water") {
    low(260, .2, .5), band(1100, 500, .6, .28, .8, 0, .01);
    for (int i = 0; i < 7; ++i) {
      const double hz = m.dice(420, 1300);
      m.tone(hz, hz * 1.7, .06, .3 * m.dice(), .04 + m.dice() * .22, .004);
    }
    return 57;
  }
  low(170, .16, .9), m.grains(4, 700, 1600, .08, .25);  // earth
  return 46;
}

}  // namespace

const std::vector<std::string>& kinds() {
  static const std::vector<std::string> k = {"step", "hit", "splash", "creak", "door_open", "door_shut", "knock"};
  return k;
}
const std::vector<std::string>& materials() {
  static const std::vector<std::string> names = [] {
    std::vector<std::string> n;
    for (const Matter& m : matter()) n.push_back(m.name);
    return n;
  }();
  return names;
}

Made make(const Cause& c, uint32_t seed, double rate) {
  Maker m(seed, rate);
  if (c.kind == "step") {
    of(c.b);
    const double level = tread(m, c.b, clamp(std::pow(.26 / c.size, .6), .5, 2) * m.dice(.97, 1.03));
    return m.done(level + 20 * std::log10((.45 + c.speed) / 1.85));  // as said for a walk at 1.4 m/s
  }
  if (c.kind == "hit") {
    // Both ring, each the lower the heavier; what is struck is held and dies sooner.
    const Matter &a = of(c.a), &b = of(c.b);
    const double pitch = clamp(std::pow(std::max(1e-6, c.mass), -1. / 3), .16, 3.5), joules = .5 * c.mass * c.speed * c.speed;
    const double soft = std::min(a.loud, b.loud), dull = clamp(1 + soft / 16, .15, 1);
    m.ring(a, pitch * m.dice(.97, 1.03), std::pow(10, a.loud / 40), 0, dull), m.ring(b, std::pow(pitch, .5) * m.dice(.97, 1.03), .6 * std::pow(10, b.loud / 40), 0, .7);
    const double click = std::min(a.click, b.click) * std::sqrt(pitch);
    m.hiss(Filter::Band, click, click, .8, .03, .35 * dull);
    m.hiss(Filter::Low, 160 * pitch + 60, 90 * pitch + 40, .7, .1, .4);
    return m.done(std::min(130., 66 + 10 * std::log10(std::max(1e-6, joules)) + .5 * (a.loud + b.loud)));
  }
  if (c.kind == "splash") {
    // A slap, the water thrown up falling back, and the air it took down.
    const double r = clamp(c.size, .01, 6), grow = std::sqrt(r / .2), push = std::max(1e-3, c.mass * c.speed);
    m.hiss(Filter::Low, 420 / grow, 160 / grow, .7, .12 * grow, .8);
    m.hiss(Filter::Band, 1500 / std::sqrt(grow), 700 / std::sqrt(grow), .5, .55 * grow, .6, .01, .02 * grow);
    m.grains(int(clamp(10 * grow, 4, 40)), 1600, 5200, .5 * grow, .3);
    for (int i = 0; i < 9; ++i) {
      const double hz = 3.26 / (r * m.dice(.03, .12));
      if (hz < rate * .2) m.tone(hz, hz * 1.35, .05 + .05 * grow, .3 * m.dice(), .08 + m.dice() * .4 * grow, .004);
    }
    return m.done(std::min(120., 62 + 12 * std::log10(push)));
  }
  const Matter& leaf = of(c.a);
  const bool iron = c.a == "metal", glass = c.a == "glass";
  if (c.kind == "creak") return m.creak(iron ? 1050 : 480, clamp(c.seconds, .05, 8), 1), m.done(52);
  if (c.kind == "knock") return m.ring(leaf, .62, 1), m.hiss(Filter::Band, leaf.click, leaf.click, .8, .02, .4), m.done(64);
  if (c.kind == "door_open") {
    m.ring(leaf, iron ? .9 : .8, iron ? .3 : .5, 0, iron ? .5 : 1), m.hiss(Filter::Band, 2400, 2400, 1, .02, .3);
    if (glass) m.hiss(Filter::Band, 700, 380, .8, .5, .3, .03, .08);
    else m.creak(iron ? 1150 : 520, .75, .8, .09);
    return m.done(56);
  }
  if (c.kind == "door_shut") {
    m.ring(of("wood"), glass ? .6 : .42, .9), m.ring(leaf, iron ? .72 : .7, iron ? .7 : .4), m.hiss(Filter::Low, 420, 200, .7, .15, .6);
    m.ring(of("metal"), 1.5, .12, .09, .3);  // the latch
    return m.done(iron ? 72 : 67);
  }
  throw Error("sound knows no kind '" + c.kind + "'");
}

Thunder thunder(const std::vector<V3>& channel, V3 ear, double pace, uint32_t seed, double rate) {
  Thunder out;
  if (channel.size() < 2) return out;
  Maker m(seed, rate);
  std::vector<std::pair<double, double>> parts;  // distance, strength
  for (size_t i = 0; i + 1 < channel.size(); ++i) {
    const V3 way = channel[i + 1] - channel[i];
    const int cut = std::clamp(int(len(way) / 12), 1, 60);
    for (int k = 0; k < cut; ++k) {
      const V3 jag{m.dice(-9, 9), m.dice(-9, 9), m.dice(-9, 9)};
      parts.push_back({std::max(5., len(channel[i] + way * ((k + .5) / cut) + jag - ear)), len(way) / cut * std::pow(m.dice(.2, 1), 3)});
    }
  }
  const double near = std::min_element(parts.begin(), parts.end())->first, far = std::max_element(parts.begin(), parts.end())->first;
  out.first = near / pace;
  const double lasts = std::min(18., (far - near) / pace + 2.5);
  // Every part cracks once: a push and a pull of the air, which the way to the
  // ear makes longer and takes the edge off, and the land gives back for a while.
  std::vector<float>& s = m.raw();
  s.assign(size_t(lasts * rate), 0.f);
  for (const auto& [d, strength] : parts) {
    const double at = (d - near) / pace, wide = .0025 + d * 3.2e-6, loud = strength / d;
    const size_t from = size_t(at * rate), count = size_t(wide * 4 * rate);
    for (size_t i = 0; i < count && from + i < s.size(); ++i) {
      const double u = (double(i) / rate - wide) / wide;
      s[from + i] += float(-loud * u * std::exp(-u * u));
    }
  }
  Filter low, body;
  const double edge = clamp(9000 * std::exp(-near / 700), 160, rate * .4);
  low.set(Filter::Low, edge, .7, rate), body.set(Filter::Low, 110, .8, rate);
  double back = 0;
  const double fade = std::exp(-1 / (.55 * rate));
  for (float& v : s) {
    const double dry = low(v);
    back = std::max(back * fade, std::fabs(dry));
    v = float(dry + body(m.dice(-1, 1)) * back * 3);
  }
  for (size_t i = 0, tail = size_t(.8 * rate); i < tail && i < s.size(); ++i) s[s.size() - 1 - i] *= float(i) / float(tail);
  out.heard = m.done(std::min(125., 159 - 20 * std::log10(near) - near / 400));
  return out;
}

}  // namespace tessera::sound
