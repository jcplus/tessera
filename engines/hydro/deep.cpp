// The easing of short waves over deep water: its grids and its rounds.
#include "deep.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "tessera/kernel/crew.hpp"
#include "tessera/kernel/shading.hpp"

namespace tessera::hydro {
namespace {

// The numbers of a grid, held by value so that a loop knows that they stay.
struct Law {
  std::array<int, 9> of;
  int operator[](int i) const { return of[size_t(i)]; }
};

#define FIELDS const float *h, const float *d, const float *w, const Law &l, float *e, float *c, const float *s, float *o,
#define HERE h, d, w, l, e, c, s, o,
#define HELP [[maybe_unused]] INLINE_ALWAYS
namespace laws {
using namespace shared;
#define DEEP_LAWS(...) __VA_ARGS__
#include "deep.inl"
#undef DEEP_LAWS
}  // namespace laws
#undef FIELDS
#undef HERE
#undef HELP

// The kernels, and what each does with its number `id`, column x and row z.
constexpr const char* kStages[][2] = {
    {"lay", "if (id < n * n) lay(HERE id);"},
    {"bind", "if (z < n) bind(HERE x, z);"},
    {"hold", "hold(HERE id);"},
    {"tie", "if (z < n) { tie(HERE d_first(HERE x, z)); }"},
    {"owe", "if (z < n) for (int j = 0; j < 3; ++j) owe(HERE d_first(HERE x, z), j);"},
    {"ease", "if (z < n && ((x + z) & 1) == int(l[4])) for (int j = 0; j < int(l[7]); ++j) ease(HERE d_first(HERE x, z), j);"},
    {"gather", "if (z < n) for (int j = 0; j < int(l[8]); ++j) gather(HERE x, z, j);"},
    {"settle", "if (z < n) for (int j = 0; j < int(l[7]); ++j) settle(HERE d_first(HERE x, z), j);"},
    {"hand_down", "if (z < n) for (int j = 0; j < int(l[8]); ++j) hand_down(HERE x, z, j);"},
    {"tell", "if (z < n) tell(HERE x, z);"},
};

const std::string& metal() {
  static const std::string source = [] {
    std::string s = R"(
#include <metal_stdlib>
using namespace metal;
#define FIELDS device const float* h, device const float* d, device const float* w, constant float* l, device float* e, device float* c, device const float* s, device float* o,
#define HERE h, d, w, l, e, c, s, o,
#define HELP static inline
)";
    s +=
#define DEEP_LAWS(...) #__VA_ARGS__
#include "deep.inl"
#undef DEEP_LAWS
        ;
    for (const auto& [name, does] : kStages)
      s += "\nkernel void run_" + std::string(name) +
           "(uint at [[thread_position_in_grid]], device const float* h [[buffer(0)]], device const float* d [[buffer(1)]], device const float* w [[buffer(2)]], "
           "constant float* l [[buffer(3)]], device float* e [[buffer(4)]], device float* c [[buffer(5)]], device const float* s [[buffer(6)]], device float* o [[buffer(7)]]) { "
           "int id = int(at), n = int(l[" + (std::string(name) == "gather" ? "2" : "0") + "]), x = id % n, z = id / n; (void)x; (void)z; " + does + " }";
    return s;
  }();
  return source;
}

constexpr int kLast = 3, kLaw = 9;  // rounds on the coarsest grid; numbers in a law
constexpr int kPlanes = 17;
constexpr double kDeepest = 240;  // m; deeper water eases waves as this does, see lay()

// Bond for each metre of depth squared, how strong the three are against it, and their shares; see deep.inl.
constexpr double kBond = .361616, kPart[3] = {1, .03207, .000893}, kShare[3] = {.86259, .11018, .02723};

}  // namespace

double wave_number(double w, double depth, double gravity) {
  double k = w / std::sqrt(gravity * depth);
  if (depth <= .6) return k;
  for (int i = 0; i < 40; ++i) {
    double held = 0;
    for (int j = 0; j < 3; ++j) held += kShare[j] / (1 + kPart[j] * kBond * k * k * depth * depth);
    k = .5 * (k + w / std::sqrt(gravity * depth * held));
  }
  return k;
}

bool Deep::plan(int n, double deepest) {
  if (n != n_) {
    n_ = n, all_.clear(), cells_ = size_t(n);
    double bond = kBond * kDeepest * kDeepest;
    for (int m = n;; m = (m + 1) / 2, bond /= 4) {
      all_.push_back({m, int(cells_), bond * kPart[2] > .5 ? 3 : bond * kPart[1] > .5 ? 2 : 1}), cells_ += size_t(m) * m;
      if (m <= 4) break;
    }
    cells_ += size_t(n) * 2;
    bonds_.assign(cells_ * kPlanes, 0.f), ease_.assign(cells_ * 6, 0.f), told_.assign(size_t(n) * n * 4, 0.f);
    bond_buffer_.reset(), ease_buffer_.reset(), told_buffer_.reset(), laws_.clear();
  }
  const bool was = on_;
  on_ = deepest > .6;
  if (was && !on_) clear();
  used_ = 1;
  for (double bond = kBond * std::min(deepest, kDeepest) * std::min(deepest, kDeepest); bond > .5 && used_ < all_.size(); bond /= 4) ++used_;
  return on_;
}

std::array<int, 9> Deep::law(size_t level, int colour) const {
  const Level &a = all_[level], &b = all_[std::min(level + 1, all_.size() - 1)];
  return {a.n, a.first, b.n, b.first, colour, int(cells_), int(gates_.size() / 5), a.parts, b.parts};
}

void Deep::solve(const float* h, const float* d, const float* w) {
  if (!on_) return;
  float *e = bonds_.data(), *c = ease_.data(), *o = told_.data();
  const float* s = gates_.data();
  const int count = n_ * n_, first = all_[0].first;
  // The laws of one grid over a run of its cells, `step` apart.
  auto rows = [=]<int J>(const Law l, int from, int to, int step, auto law) {
    if (step == 1) {
      ALL_AT_ONCE for (int i = from; i < to; ++i) law.template operator()<J>(l, i);
    } else {
      ALL_AT_ONCE for (int i = from; i < to; i += 2) law.template operator()<J>(l, i);
    }
  };
  auto each = [&](const Law l, int parts, int from, int to, int step, auto law) {
    rows.template operator()<0>(l, from, to, step, law);
    if (parts > 1) rows.template operator()<1>(l, from, to, step, law);
    if (parts > 2) rows.template operator()<2>(l, from, to, step, law);
  };
  auto part = [&](const Law l, int j, int to, auto law) {
    if (j == 0) rows.template operator()<0>(l, 0, to, 1, law);
    if (j == 1) rows.template operator()<1>(l, 0, to, 1, law);
    if (j == 2) rows.template operator()<2>(l, 0, to, 1, law);
  };
  // Rows of a grid; those of the small ones are not worth a thread.
  auto down = [](int n, auto row) {
    share_out(n, 24, [&](int from, int to) {
      for (int z = from; z < to; ++z) row(z);
    });
  };
  const Law top{law(0, 0)};
  each(top, 1, 0, count, 1, [=]<int J>(const Law& l, int i) { laws::lay(h, d, w, l, e, c, s, o, i); });
  down(n_, [&](int z) {
    each(top, 1, 0, n_, 1, [=]<int J>(const Law& l, int x) { laws::bind(h, d, w, l, e, c, s, o, x, z); });
  });
  for (size_t i = 0; i < gates_.size() / 5; ++i) laws::hold(h, d, w, top, e, c, s, o, int(i));
  down(n_, [&](int z) { each(top, 1, first + z * n_, first + (z + 1) * n_, 1, [=]<int J>(const Law& l, int i) { laws::tie(h, d, w, l, e, c, s, o, i); }); });
  down(n_, [&](int z) { each(top, 3, first + z * n_, first + (z + 1) * n_, 1, [=]<int J>(const Law& l, int i) { laws::owe(h, d, w, l, e, c, s, o, i, J); }); });
  auto rounds = [&](size_t level, int times) {
    const Law l{law(level, 0)};
    const Level& a = all_[level];
    for (int i = 0; i < times * 2; ++i)
      down(a.n, [&](int z) {
        each(l, a.parts, a.first + z * a.n + ((z + i) & 1), a.first + (z + 1) * a.n, 2, [=]<int J>(const Law& m, int k) { laws::ease(h, d, w, m, e, c, s, o, k, J); });
      });
  };
  for (size_t v = 0; v + 1 < used_; ++v) {
    rounds(v, 1);
    const Law l{law(v, 0)};
    const Level& b = all_[v + 1];
    for (int j = 0; j < b.parts; ++j)
      down(b.n, [&](int z) { part(l, j, b.n, [=]<int J>(const Law& m, int x) { laws::gather(h, d, w, m, e, c, s, o, x, z, J); }); });
    each(Law{law(v + 1, 0)}, b.parts, b.first, b.first + b.n * b.n, 1, [=]<int J>(const Law& m, int i) { laws::settle(h, d, w, m, e, c, s, o, i, J); });
  }
  rounds(used_ - 1, kLast);
  for (size_t v = used_ - 1; v-- > 0;) {
    const Law l{law(v, 0)};
    const int m = all_[v].n;
    for (int j = 0; j < all_[v + 1].parts; ++j)
      down(m, [&](int z) { part(l, j, m, [=]<int J>(const Law& k, int x) { laws::hand_down(h, d, w, k, e, c, s, o, x, z, J); }); });
    rounds(v, 1);
  }
  down(n_, [&](int z) { each(top, 1, 0, n_, 1, [=]<int J>(const Law& l, int x) { laws::tell(h, d, w, l, e, c, s, o, x, z); }); });
}

void Deep::gates(const std::vector<Gate>& list, double k) {
  gates_.clear();
  for (const Gate& g : list) {
    gates_.insert(gates_.end(), {float(g.cell), float(g.still)});
    for (double part : kPart) {
      const double x = part * kBond * k * k * std::min(g.depth, kDeepest) * std::min(g.depth, kDeepest);
      gates_.push_back(float(-x / (1 + x)));
    }
  }
}

void Deep::clear() {
  for (auto* v : {&ease_, &bonds_, &told_}) std::fill(v->begin(), v->end(), 0.f);
}

std::vector<float> Deep::state() const {
  std::vector<float> s;
  if (!on_) return s;
  for (size_t j = 0; j < 6; ++j) {
    const auto from = ease_.begin() + long(j * cells_ + size_t(all_[0].first));
    s.insert(s.end(), from, from + long(n_) * n_);
  }
  return s;
}
void Deep::state(const std::vector<float>& s) {
  const size_t own = size_t(n_) * n_;
  clear();
  if (s.size() != own * 6) return;
  for (size_t j = 0; j < 6; ++j) std::copy(s.begin() + long(j * own), s.begin() + long((j + 1) * own), ease_.begin() + long(j * cells_ + size_t(all_[0].first)));
}

void Deep::lend() {
  auto lay_down = [&](size_t level, int colour) {
    const auto l = law(level, colour);
    std::copy(l.begin(), l.end(), static_cast<float*>(laws_[level * 2 + size_t(colour)]->data));
  };
  if (!bond_buffer_) {
    bond_buffer_ = gpu::buffer(bonds_.size() * 4), ease_buffer_ = gpu::buffer(ease_.size() * 4), told_buffer_ = gpu::buffer(told_.size() * 4);
    std::memset(bond_buffer_->data, 0, bonds_.size() * 4);
    for (size_t v = 0; v < all_.size(); ++v)
      for (int colour = 0; colour < 2; ++colour) laws_.push_back(gpu::buffer(kLaw * 4)), lay_down(v, colour);
  }
  if (!on_) std::memset(told_buffer_->data, 0, told_.size() * 4);
  std::memcpy(ease_buffer_->data, ease_.data(), ease_.size() * 4);
  lay_down(0, 0);
  gate_buffer_ = gpu::buffer(std::max<size_t>(20, gates_.size() * 4));
  std::memcpy(gate_buffer_->data, gates_.data(), gates_.size() * 4);
}
void Deep::take() { std::memcpy(ease_.data(), ease_buffer_->data, ease_.size() * 4); }

size_t Deep::calls() const { return on_ ? 6 + (used_ - 1) * 7 + 2 * kLast : 0; }

void Deep::solve(gpu::Batch& batch, gpu::Buffer& h, gpu::Buffer& d, gpu::Buffer& w) {
  if (!on_) return;
  if (!program_) {
    std::string error;
    program_ = gpu::compile(metal(), &error, "deep");
    if (!program_) throw Error(error);
  }
  auto square = [&](size_t level) { return size_t(all_[level].n) * size_t(all_[level].n); };
  auto run = [&](const char* name, size_t level, int colour, size_t threads) {
    batch.dispatch(*program_, name, {&h, &d, &w, laws_[level * 2 + size_t(colour)].get(), bond_buffer_.get(), ease_buffer_.get(), gate_buffer_.get(), told_buffer_.get()}, threads);
  };
  auto rounds = [&](size_t level, int count) {
    for (int i = 0; i < count * 2; ++i) run("run_ease", level, i & 1, square(level));
  };
  run("run_lay", 0, 0, square(0)), run("run_bind", 0, 0, square(0));
  if (!gates_.empty()) run("run_hold", 0, 0, gates_.size() / 5);
  run("run_tie", 0, 0, square(0)), run("run_owe", 0, 0, square(0));
  for (size_t v = 0; v + 1 < used_; ++v) rounds(v, 1), run("run_gather", v, 0, square(v + 1)), run("run_settle", v + 1, 0, square(v + 1));
  rounds(used_ - 1, kLast);
  for (size_t v = used_ - 1; v-- > 0;) run("run_hand_down", v, 0, square(v)), rounds(v, 1);
  run("run_tell", 0, 0, square(0));
}

}  // namespace tessera::hydro
