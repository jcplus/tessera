// Filters, the noise that runs on, and how levels become samples.
#include <algorithm>
#include <cmath>

#include "sound.hpp"

namespace tessera::sound {

void Filter::set(Kind kind, double hz, double q, double rate) {
  const double w = 2 * kPi * clamp(hz, 10, rate * .45) / rate, c = std::cos(w), alpha = std::sin(w) / (2 * q), a0 = 1 + alpha;
  if (kind == Band) b0 = alpha / a0, b1 = 0, b2 = -alpha / a0;
  else if (kind == Low) b1 = (1 - c) / a0, b0 = b2 = b1 / 2;
  else b1 = -(1 + c) / a0, b0 = b2 = -b1 / 2;
  a1 = -2 * c / a0, a2 = (1 - alpha) / a0;
}

double loudness(double level, double full) {
  const double over = level - full + 12;
  return std::pow(10, (over > 0 ? -12 + 12 * (1 - std::exp(-over / 24)) : over - 12) / 20);
}

void ears(double pan, double& left, double& right) {
  const double a = (clamp(pan, -1, 1) * .9 + 1) * kPi / 4;
  left = std::cos(a), right = std::sin(a);
}

void Bed::run(std::vector<float>& out, Filter::Kind kind, double hz, double q, double level, double full, double rate, double pan, double spread) {
  const double all = rate / 2, held = std::max(1e-4, (kind == Filter::Band ? kPi / 2 * hz / q : 1.11 * hz) / all);
  // Even noise of -1..1 has a power of a third.
  const double to = level > full - 90 ? loudness(level, full) / std::sqrt(held / 3) : 0;
  const size_t count = out.size() / 2;
  if (!count) return;
  if (to <= 0 && was_ <= 1e-7) {
    was_ = 0;
    return;
  }
  double l, r;
  ears(pan, l, r);
  for (Filter* f : {&left_, &right_, &both_}) f->set(kind, hz, q, rate);
  const double own = std::sqrt(spread), shared = std::sqrt(1 - spread), step = (to - was_) / double(count);
  for (size_t i = 0; i < count; ++i) {
    was_ += step;
    const double a = left_(dice_() * 2 - 1), b = right_(dice_() * 2 - 1), c = both_(dice_() * 2 - 1);
    out[i * 2] += float(was_ * l * (own * a + shared * c)), out[i * 2 + 1] += float(was_ * r * (own * b + shared * c));
  }
  was_ = to;
}

}  // namespace tessera::sound
