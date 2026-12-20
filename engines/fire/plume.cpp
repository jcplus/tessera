// The box of air about a fire: its cells, what stands in it, and its steps.
#include <algorithm>
#include <cmath>
#include <cstring>
#ifndef __EMSCRIPTEN__
#include <barrier>
#include <thread>
#endif

#include "fire.hpp"
#include "tessera/kernel/shading.hpp"

namespace tessera::fire {
namespace {

#define FIELDS const float *p, const float *l, float *a, float *b, float *c, float *d, float *f, float *w, float *q, float *r,
#define HERE p, l, a, b, c, d, f, w, q, r,
#define HELP [[maybe_unused]] static inline
namespace laws {
using namespace shared;
#define FLOW_LAWS(...) __VA_ARGS__
#include "flow.inl"
#undef FLOW_LAWS
}  // namespace laws
#undef FIELDS
#undef HERE
#undef HELP

const char* const kStages[] = {"advect", "turning", "keeping", "burning", "leaving", "relax", "coarsen", "refine", "press"};

const std::string& metal() {
  static const std::string source = [] {
    std::string s = R"(
#include <metal_stdlib>
using namespace metal;
#define FIELDS constant float* p, constant float* l, device float* a, device float* b, device float* c, device float* d, device float* f, device float* w, device float* q, device float* r,
#define HERE p, l, a, b, c, d, f, w, q, r,
#define HELP static inline
)";
    s +=
#define FLOW_LAWS(...) #__VA_ARGS__
#include "flow.inl"
#undef FLOW_LAWS
        ;
    for (const char* name : kStages)
      s += "\nkernel void run_" + std::string(name) +
           "(uint id [[thread_position_in_grid]], constant float* p [[buffer(0)]], constant float* l [[buffer(1)]], device float* a [[buffer(2)]], device float* b [[buffer(3)]], "
           "device float* c [[buffer(4)]], device float* d [[buffer(5)]], device float* f [[buffer(6)]], device float* w [[buffer(7)]], device float* q [[buffer(8)]], "
           "device float* r [[buffer(9)]]) { " +
           name + "(HERE int(id)); }";
    return s;
  }();
  return source;
}

using Stage = void (*)(const float*, const float*, float*, float*, float*, float*, float*, float*, float*, float*, int);
const Stage kOnCpu[] = {laws::advect, laws::turning, laws::keeping, laws::burning, laws::leaving, laws::relax, laws::coarsen, laws::refine, laws::press};
enum { kAdvect, kTurning, kKeeping, kBurning, kLeaving, kRelax, kCoarsen, kRefine, kPress };

constexpr int kState = 8, kCycles = 1, kSweeps = 2, kLast = 6;
constexpr double kReach = 1.5;      // cells that the fastest gas crosses in a step
constexpr double kLongest = .1;     // seconds
constexpr double kEddies = .12;
constexpr double kLand = .3;        // metres of roughness: hedges, houses

}  // namespace

double breadth(double kw) { return std::pow(std::max(kw, .1) / (kFull * std::sqrt(kGravity)), .4); }

void Plume::Table::make(size_t count, bool gpu) {
  size = count;
  if (gpu) {
    shared = gpu::buffer(count * sizeof(float)), own.clear();
    std::memset(shared->data, 0, count * sizeof(float));
  } else shared.reset(), own.assign(count, 0.f);
}

// A fire burns its fuel within three times the span it takes the gas to
// climb to the tip of the flames, at the speeds measured on their axis.
Plume::Plume(const Context& ctx, const Plan& plan, const Points& from, double kw) : plan_(plan), burns_(20.5 / std::pow(std::max(kw, 1.0), .2)) {
  gpu_ = ctx.device == "gpu";
  law_.make(32, gpu_);
  lay_out(ctx, from);
}

void Plume::lay_out(const Context& ctx, const Points& from) {
  const size_t count = cells();
  a_.make(count * kState, gpu_), b_.make(count * kState, gpu_), c_.make(count * 4, gpu_), d_.make(count * 4, gpu_), let_in_.make(count * 4, gpu_);
  levels_.clear();
  size_t all = 0;
  for (int n[3] = {plan_.n[0], plan_.n[1], plan_.n[2]};;) {
    Level v;
    std::copy(n, n + 3, v.n), v.from = all, all += v.count();
    levels_.push_back(std::move(v));
    if (n[0] % 2 || n[1] % 2 || n[2] % 2 || std::min({n[0], n[1], n[2]}) <= 4) break;
    for (int& i : n) i /= 2;
  }
  open_.make(all * 4, gpu_), press_.make(all, gpu_), owed_.make(all, gpu_);
  double scale = 1;
  for (size_t i = 0; i < levels_.size(); ++i, scale /= 4) {
    Level &v = levels_[i], &up = levels_[std::min(i + 1, levels_.size() - 1)];
    v.about.make(10, gpu_), v.other.make(10, gpu_);
    for (Table* t : {&v.about, &v.other}) {
      float* l = t->data();
      for (int k = 0; k < 3; ++k) l[k] = float(v.n[k]), l[4 + k] = float(up.n[k]);
      l[3] = float(v.from), l[7] = float(up.from), l[8] = t == &v.other, l[9] = float(scale);
    }
  }

  // The land and the houses on it stand in the way.
  const int nx = plan_.n[0], ny = plan_.n[1], nz = plan_.n[2];
  const Channel* roof = ctx.find("settlement.roof");
  float* a = a_.data();
  for (int z = 0; z < nz; ++z)
    for (int x = 0; x < nx; ++x) {
      const double px = plan_.at[0] + (x + .5) * plan_.cell, pz = plan_.at[2] + (z + .5) * plan_.cell;
      double top = ctx.height(px, pz);
      if (roof && px >= 0 && pz >= 0 && px <= ctx.n - 1 && pz <= ctx.n - 1) top += roof->data[size_t(ctx.index(px, pz))];
      for (int y = 0; y < ny && plan_.at[1] + (y + .5) * plan_.cell < top; ++y) a[(size_t(z * ny + y) * nx + x) * kState + 3] = 1;
    }
  // Each point lets gas into the first free cell at it or over it.
  sources_.clear(), points_ = std::max<size_t>(1, from.size());
  for (const auto& p : from) {
    int i[3];
    for (int k = 0; k < 3; ++k) i[k] = std::clamp(int(std::floor((p[size_t(k)] - plan_.at[k]) / plan_.cell)), 0, plan_.n[k] - 1);
    while (i[1] + 1 < ny && a[(size_t(i[2] * ny + i[1]) * nx + i[0]) * kState + 3] > .5f) ++i[1];
    sources_.push_back(uint32_t((i[2] * ny + i[1]) * nx + i[0]));
  }

  float* w = open_.data();
  for (size_t k = 0; k < count; ++k) {
    const int at[3] = {int(k % size_t(nx)), int(k / size_t(nx) % size_t(ny)), int(k / size_t(nx * ny))}, off[3] = {1, nx, nx * ny};
    const bool free = a[k * kState + 3] < .5f;
    for (int i = 0; i < 3; ++i) w[k * 4 + size_t(i)] = free && (at[i] == 0 || a[(k - size_t(off[i])) * kState + 3] < .5f);
    w[k * 4 + 3] = free;
  }
  for (size_t i = 0; i + 1 < levels_.size(); ++i) {
    const Level &v = levels_[i], &up = levels_[i + 1];
    const float* from_w = w + v.from * 4;
    float* to = w + up.from * 4;
    for (int z = 0; z < up.n[2]; ++z)
      for (int y = 0; y < up.n[1]; ++y)
        for (int x = 0; x < up.n[0]; ++x, to += 4)
          for (int e = 0; e < 8; ++e) {
            const int o[3] = {e & 1, e >> 1 & 1, e >> 2};
            const float* s = from_w + (size_t((z * 2 + o[2]) * v.n[1] + y * 2 + o[1]) * v.n[0] + size_t(x * 2 + o[0])) * 4;
            for (int k = 0; k < 3; ++k)
              if (!o[k]) to[k] += s[k] / 4;
            to[3] += s[3] / 8;
          }
  }
}

void Plume::shift(const Context& ctx, const Plan& plan, const Points& from) {
  const Plan was = plan_;
  const std::vector<float> old(a_.data(), a_.data() + a_.size);
  plan_ = plan;
  lay_out(ctx, from);
  int off[3];
  for (int k = 0; k < 3; ++k) off[k] = int(std::lround((plan.at[k] - was.at[k]) / plan.cell));
  float* a = a_.data();
  for (int z = 0; z < plan.n[2]; ++z)
    for (int y = 0; y < plan.n[1]; ++y)
      for (int x = 0; x < plan.n[0]; ++x) {
        const int i = x + off[0], j = y + off[1], k = z + off[2];
        if (i < 0 || j < 0 || k < 0 || i >= was.n[0] || j >= was.n[1] || k >= was.n[2]) continue;
        float* to = a + (size_t(z * plan.n[1] + y) * plan.n[0] + size_t(x)) * kState;
        if (to[3] > .5f) continue;
        const float* s = &old[(size_t(k * was.n[1] + j) * was.n[0] + size_t(i)) * kState];
        for (int m = 0; m < kState; ++m)
          if (m != 3) to[m] = s[m];
      }
}

void Plume::set_law(double dt, const Feed& feed, Wind wind) {
  float* p = law_.data();
  const double z0 = kLand;
  const double v[] = {double(plan_.n[0]), double(plan_.n[1]), double(plan_.n[2]), plan_.cell, dt, kGravity, burns_, kRises / kFull, feed.burn_smoke, kEddies, gone_, wind.x, wind.z,
                      plan_.floor, z0, kHottest, 1 / std::log((10 + z0) / z0), 3 * plan_.cell};
  for (size_t i = 0; i < std::size(v); ++i) p[i] = float(v[i]);
}

double Plume::next(double left) const {
  const double dt = std::min(kLongest, kReach * plan_.cell / std::max(fastest_, .5));
  return left / std::ceil(left / dt - 1e-6);  // whole steps up to the end
}

void Plume::run(const Context& ctx, double seconds, const Feed& feed, Wind wind) {
  float* f = let_in_.data();
  std::memset(f, 0, let_in_.size * sizeof(float));
  const double share = 1 / (double(points_) * plan_.cell * plan_.cell * plan_.cell);
  for (uint32_t k : sources_) {
    f[size_t(k) * 4] += float(feed.kw * share);
    f[size_t(k) * 4 + 1] += float(feed.smoke * share);
    f[size_t(k) * 4 + 2] += float(feed.warm * share / kFull);
    f[size_t(k) * 4 + 3] = float(feed.draught);
  }
  if (!steps_) {  // the wind was there before the fire
    set_law(kLongest, feed, wind);
    const float* p = law_.data();
    float* a = a_.data();
    for (size_t k = 0; k < cells(); ++k) {
      const float y = float(k / size_t(plan_.n[0]) % size_t(plan_.n[1])) + .5f;
      if (a[k * kState + 3] > .5f) continue;
      for (int i : {0, 2}) a[k * kState + size_t(i)] = laws::ambient(p, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, i, y);
    }
    fastest_ = std::hypot(wind.x, wind.z) * 1.5;
  }
  if (gpu_) {
    try {
      for (double left = seconds; left > 1e-6;) {
        const double dt = next(left);
        step_gpu(feed, wind, dt);
        left -= dt;
      }
      return;
    } catch (const std::exception&) {
      if (ctx.gpu_required) throw;
      // Goes on without the device, from the last whole step.
      for (Table* t : {&law_, &a_, &b_, &c_, &d_, &let_in_, &open_, &press_, &owed_}) t->own.assign(t->data(), t->data() + t->size), t->shared.reset();
      for (Level& v : levels_)
        for (Table* t : {&v.about, &v.other}) t->own.assign(t->data(), t->data() + t->size), t->shared.reset();
      gpu_ = false;
    }
  }
  step_cpu(seconds, seconds, feed, wind);
}

namespace {
// The stages of a step in order, with the level each works on. Calls
// go(stage, level, colour).
template <class Go>
void stages(size_t levels, Go&& go) {
  go(kAdvect, 0, 0), go(kTurning, 0, 0), go(kKeeping, 0, 0), go(kBurning, 0, 0), go(kLeaving, 0, 0);
  for (int cycle = 0; cycle < kCycles; ++cycle) {
    for (size_t v = 0; v + 1 < levels; ++v) {
      for (int i = 0; i < kSweeps * 2; ++i) go(kRelax, v, i & 1);
      go(kCoarsen, v, 0);
    }
    for (int i = 0; i < kLast * 2; ++i) go(kRelax, levels - 1, i & 1);
    for (size_t v = levels - 1; v-- > 0;) {
      go(kRefine, v, 0);
      for (int i = 0; i < kSweeps * 2; ++i) go(kRelax, v, i & 1);
    }
  }
  go(kPress, 0, 0);
}
double fastest_in(const float* a, size_t from, size_t to) {
  float most = 0;
  for (size_t k = from; k < to; ++k)
    for (size_t i = 0; i < 3; ++i) most = std::max(most, std::fabs(a[k * kState + i]));
  return most;
}
}  // namespace

// Several threads go through the same stages side by side, each with its own
// slab of cells; every cell is written by one of them only, so the result
// does not depend on how many there are.
void Plume::step_cpu(double left, double, const Feed& feed, Wind wind) {
  const size_t count = cells();
#ifdef __EMSCRIPTEN__
  const int team = 1;
#else
  const int team = std::clamp(int(std::min<size_t>(std::thread::hardware_concurrency(), count / 8000)), 1, 8);
  std::barrier meet(team);
#endif
  std::vector<double> most(size_t(team), 0.0);
  double dt = 0;
  bool more = left > 1e-6, fine = true;
  auto work = [&](int me) {
    auto wait = [&] {
#ifndef __EMSCRIPTEN__
      if (team > 1) meet.arrive_and_wait();
#endif
    };
    for (;;) {
      if (me == 0 && more) dt = next(left), set_law(dt, feed, wind);
      wait();
      if (!more) return;
      stages(levels_.size(), [&](int stage, size_t level, int colour) {
        Level& v = levels_[level];
        const size_t all = stage == kCoarsen ? levels_[level + 1].count() : v.count();
        // Small levels are not worth sharing out.
        const bool alone = all < 4000;
        const size_t from = alone ? 0 : all * size_t(me) / size_t(team), to = alone ? (me == 0 ? all : 0) : all * size_t(me + 1) / size_t(team);
        const float* l = (colour ? v.other : v.about).data();
        for (size_t k = from; k < to; ++k)
          kOnCpu[stage](law_.data(), l, a_.data(), b_.data(), c_.data(), d_.data(), let_in_.data(), open_.data(), press_.data(), owed_.data(), int(k));
        wait();
      });
      most[size_t(me)] = fastest_in(a_.data(), count * size_t(me) / size_t(team), count * size_t(me + 1) / size_t(team));
      wait();
      if (me == 0) {
        fastest_ = *std::max_element(most.begin(), most.end());
        fine = std::isfinite(fastest_), gone_ += dt, ++steps_, left -= dt, more = fine && left > 1e-6;
      }
      wait();
    }
  };
#ifdef __EMSCRIPTEN__
  work(0);
#else
  std::vector<std::thread> others;
  for (int i = 1; i < team; ++i) others.emplace_back(work, i);
  work(0);
  for (auto& t : others) t.join();
#endif
  if (!fine) throw Error("the flow about the fire broke down");
}

void Plume::step_gpu(const Feed& feed, Wind wind, double dt) {
  static std::shared_ptr<gpu::Program> program;
  if (!program) {
    std::string err;
    program = gpu::compile(metal(), &err, "fire");
    if (!program) throw Error(err);
  }
  static const std::vector<std::string> names = [] {
    std::vector<std::string> v;
    for (const char* s : kStages) v.push_back("run_" + std::string(s));
    return v;
  }();
  set_law(dt, feed, wind);
  gpu::Batch batch;
  stages(levels_.size(), [&](int stage, size_t level, int colour) {
    Level& v = levels_[level];
    batch.dispatch(*program, names[size_t(stage)].c_str(),
                   {law_.shared.get(), (colour ? v.other : v.about).shared.get(), a_.shared.get(), b_.shared.get(), c_.shared.get(), d_.shared.get(), let_in_.shared.get(), open_.shared.get(),
                    press_.shared.get(), owed_.shared.get()},
                   stage == kCoarsen ? levels_[level + 1].count() : v.count());
  });
  batch.run();
  fastest_ = fastest_in(a_.data(), 0, cells());
  if (!std::isfinite(fastest_)) throw Error("the flow about the fire broke down");
  gone_ += dt, ++steps_;
}

Plume::Reading Plume::read(double x, double y, double z) const {
  const double at[3] = {(x - plan_.at[0]) / plan_.cell, (y - plan_.at[1]) / plan_.cell, (z - plan_.at[2]) / plan_.cell};
  for (int i = 0; i < 3; ++i)
    if (at[i] < 0 || at[i] > plan_.n[i]) throw Error("that point lies outside the air about the fire");
  const laws::float3 p{float(at[0]), float(at[1]), float(at[2])};
  auto get = [&](int i) { return double(laws::taken(law_.data(), nullptr, const_cast<float*>(a_.data()), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, i, p).x); };
  const double heat = clamp(get(5), 0, .95);
  return {{get(0), get(1), get(2)}, kAir * heat / (1 - heat), get(4)};
}

Plume::Summary Plume::summary() const {
  Summary s;
  s.steps = steps_, s.fastest = fastest_, s.device = gpu_ ? "gpu" : "cpu";
  const float *a = a_.data(), *f = let_in_.data();
  const int nx = plan_.n[0], ny = plan_.n[1], nz = plan_.n[2];
  const double room = plan_.cell * plan_.cell * plan_.cell;
  std::vector<double> rows(size_t(ny), 0.0);
  double squares = 0;
  size_t inner = 0;
  for (int z = 0, k = 0; z < nz; ++z)
    for (int y = 0; y < ny; ++y)
      for (int x = 0; x < nx; ++x, ++k) {
        const float* c = a + size_t(k) * kState;
        if (c[3] > .5f) continue;
        const double kw = c[7] * room;
        s.kw += kw, rows[size_t(y)] += kw, s.smoke += c[4] * room, s.heat += c[5] * room * kFull;
        const int at[3] = {x, y, z};
        for (int i = 0; i < 3; ++i) s.at[i] += kw * (plan_.at[i] + (at[i] + .5) * plan_.cell);
        if (x + 1 == nx || y + 1 == ny || z + 1 == nz) continue;
        const double off = (c[kState] - c[0] + c[nx * kState + 1] - c[1] + c[size_t(nx) * ny * kState + 2] - c[2]) / plan_.cell - (c[7] * kRises / kFull + f[size_t(k) * 4 + 2]);
        squares += off * off, ++inner;
      }
  s.leak = std::sqrt(squares / double(std::max<size_t>(1, inner)));
  if (s.kw > 0)
    for (double& v : s.at) v /= s.kw;
  // The tip: 97 in 100 of the fuel burns below it.
  double sum = 0, first = -1;
  for (int y = 0; y < ny && s.kw > 0; ++y) {
    if (rows[size_t(y)] > 0 && first < 0) first = y;
    sum += rows[size_t(y)];
    if (sum >= .97 * s.kw) {
      s.top = (y + 1 - (sum - .97 * s.kw) / std::max(1e-12, rows[size_t(y)]) - first) * plan_.cell;
      break;
    }
  }
  return s;
}

namespace {
std::string packed(const float* v, size_t n) { return io::base64(reinterpret_cast<const uint8_t*>(v), n * 4); }
}  // namespace

Json Plume::save() const {
  Json s = Json::object();
  s["cells"] = Json::list(std::vector<double>{double(plan_.n[0]), double(plan_.n[1]), double(plan_.n[2])});
  s["at"] = Json::list(std::vector<double>{plan_.at[0], plan_.at[1], plan_.at[2]});
  s["cell"] = plan_.cell, s["floor"] = plan_.floor, s["gone"] = gone_, s["fastest"] = fastest_, s["steps"] = steps_;
  s["air"] = packed(a_.data(), a_.size), s["pressure"] = packed(press_.data(), cells());
  return s;
}

void Plume::load(const Json& s) {
  const auto air = io::unbase64(s.text("air", "")), pressure = io::unbase64(s.text("pressure", ""));
  if (air.size() != a_.size || pressure.size() != cells()) throw Error("the air of a fire has the wrong size");
  std::copy(air.begin(), air.end(), a_.data()), std::copy(pressure.begin(), pressure.end(), press_.data());
  gone_ = s.num("gone", 0), fastest_ = s.num("fastest", 0), steps_ = s.integer("steps", 0);
}

}  // namespace tessera::fire
