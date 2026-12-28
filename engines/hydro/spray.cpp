// Water in the air: a fall that leaves its lip as a sheet, breaks up, splashes
// where it lands and joins the shallow-water flow again once it comes to rest
// or sinks into it. The particles carry mass, velocity and its gradient; a box
// of nodes about the fall gathers them, adds gravity, the ground and the pool
// below, and hands the velocity back. Sums over the nodes are in fixed point,
// so they come out the same in any order, on the CPU or the device.
#include "spray.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#ifndef __EMSCRIPTEN__
#include <barrier>
#include <thread>
#endif

#include "tessera/kernel/shading.hpp"
#include "tessera/kernel/shape.hpp"

namespace tessera::hydro {
namespace {

#define FIELDS const float *p, float *s, int *g, float *v, float *e, int *o, int *b,
#define HERE p, s, g, v, e, o, b,
#define HELP [[maybe_unused]] static inline
#define ADD(b, i, x) __atomic_fetch_add(&(b)[i], (x), __ATOMIC_RELAXED)
#define LOAD(b, i) __atomic_load_n(&(b)[i], __ATOMIC_RELAXED)
#define STORE(b, i, x) __atomic_store_n(&(b)[i], (x), __ATOMIC_RELAXED)
namespace laws {
using namespace shared;
#define SPRAY_LAWS(...) __VA_ARGS__
#include "spray.inl"
#undef SPRAY_LAWS
}  // namespace laws
#undef FIELDS
#undef HERE
#undef HELP
#undef ADD
#undef LOAD
#undef STORE

const char* const kStages[] = {"p2g", "grid", "g2p"};
using Stage = void (*)(const float*, float*, int*, float*, float*, int*, int*, int);
const Stage kOnCpu[] = {laws::p2g, laws::grid, laws::g2p};

// Most nodes of a block hold no water and held none before: those are passed over in a row.
void nodes_of(const float* p, float* s, int* g, float* v, float* e, int* o, int* b, int from, int to) {
  const int nx = int(p[0]), ny = int(p[1]), nz = int(p[2]), bx = (nx + 7) / 8, by = (ny + 7) / 8;
  for (int at = from; at < to;) {
    const int block = b[at / 512], l = at % 512, end = std::min(to, at + 8 - l % 8);
    const int x = block % bx * 8 + l % 8, y = block / bx % by * 8 + l / 8 % 8, z = block / (bx * by) * 8 + l / 64;
    if (y < ny && z < nz)
      for (int k = 0; k < end - at && x + k < nx; ++k) {
        const int id = ((z * ny + y) * nx + x + k) * 4;
        if (g[id] > 0 || v[id + 3] != 0) laws::grid(p, s, g, v, e, o, b, at + k);
      }
    at = end;
  }
}

const std::string& metal() {
  static const std::string source = [] {
    std::string s = R"(
#include <metal_stdlib>
using namespace metal;
#define FIELDS constant float* p, device float* s, device atomic_int* g, device float* v, device float* e, device atomic_int* o, device int* b,
#define HERE p, s, g, v, e, o, b,
#define HELP static inline
#define ADD(b, i, x) atomic_fetch_add_explicit(&(b)[i], (x), memory_order_relaxed)
#define LOAD(b, i) atomic_load_explicit(&(b)[i], memory_order_relaxed)
#define STORE(b, i, x) atomic_store_explicit(&(b)[i], (x), memory_order_relaxed)
)";
    s +=
#define SPRAY_LAWS(...) #__VA_ARGS__
#include "spray.inl"
#undef SPRAY_LAWS
        ;
    for (const char* name : kStages)
      s += "\nkernel void run_" + std::string(name) +
           "(uint id [[thread_position_in_grid]], constant float* p [[buffer(0)]], device float* s [[buffer(1)]], device atomic_int* g [[buffer(2)]], "
           "device float* v [[buffer(3)]], device float* e [[buffer(4)]], device atomic_int* o [[buffer(5)]], device int* b [[buffer(6)]]) { " +
           name + "(HERE int(id)); }";
    return s;
  }();
  return source;
}

constexpr int kLaw = 13;
constexpr double kSound = 12;      // m/s: slow enough for long steps, fast enough that falling water squeezes it little
constexpr double kScale = 65536;   // fixed point of the node sums
constexpr double kFrame = 1.0 / 40;
constexpr double kReach = .4;      // cells the fastest water crosses in a step
constexpr double kPlunge = 3;      // 1/s: how fast the pool stops what falls in
constexpr double kRough = .15;     // share by which the speed over the lip varies
constexpr double kRest = .5;       // m/s
constexpr int kAside = 3;
constexpr double kPerCell = 4;     // particles to a full cell
constexpr int kBlock = 8;          // nodes along a side of a block; only blocks with water about them are worked
constexpr double kWhite = 10;     // foam from a cubic metre of plunging water          // nodes of room about the fall

}  // namespace

Json Fall::save() const {
  Json j = Json::object();
  j["x"] = x, j["y"] = y, j["z"] = z, j["direction"] = direction, j["speed"] = speed, j["rate"] = rate, j["width"] = width;
  j["viscosity"] = viscosity, j["cell"] = cell, j["particles"] = most;
  return j;
}
Fall Fall::load(const Json& j) {
  Fall f;
  f.x = j.num("x", 0), f.y = j.num("y", 0), f.z = j.num("z", 0), f.direction = j.num("direction", 0), f.speed = j.num("speed", 2);
  f.rate = j.num("rate", 2), f.width = j.num("width", 2), f.viscosity = j.num("viscosity", 1e-6), f.cell = j.num("cell", .15);
  f.most = j.integer("particles", 262144);
  return f;
}

void Spray::Table::make(size_t bytes, bool gpu) {
  if (gpu) {
    shared = gpu::buffer(std::max<size_t>(bytes, 16)), own.clear();
    std::memset(shared->data, 0, shared->bytes);
  } else shared.reset(), own.assign(std::max<size_t>(bytes, 16), 0);
}

// The box: from the lip along the path of the falling sheet to where it
// meets the ground, with room for the splash all round.
Spray::Spray(const Context& ctx, const Fall& fall, bool gpu, uint32_t seed) : fall_(fall), gpu_(gpu), seed_(seed), dx_(fall.cell) {
  const double ax = std::cos(fall.direction), az = std::sin(fall.direction), g = 9.81;
  double lx = fall.x, lz = fall.z, drop = 0;
  for (double t = 0; t < 8; t += .02) {
    lx = fall.x + ax * fall.speed * t, lz = fall.z + az * fall.speed * t;
    const double y = fall.y - .5 * g * t * t;
    if (lx < 0 || lz < 0 || lx > ctx.n - 1 || lz > ctx.n - 1) break;
    drop = fall.y - ctx.height(lx, lz);
    if (y <= ctx.height(lx, lz)) break;
  }
  const double splash = 2 + .3 * std::max(drop, 0.0) + fall.width / 2;
  double lo[3] = {std::min(fall.x, lx) - splash, 1e9, std::min(fall.z, lz) - splash};
  double hi[3] = {std::max(fall.x, lx) + splash, fall.y + 1.5 + fall.rate / std::max(fall.speed * fall.width, .1), std::max(fall.z, lz) + splash};
  for (double z = lo[2]; z <= hi[2]; z += .5)
    for (double x = lo[0]; x <= hi[0]; x += .5) lo[1] = std::min(lo[1], ctx.height(std::clamp(x, 0.0, ctx.n - 1.0), std::clamp(z, 0.0, ctx.n - 1.0)) - .5);
  // Coarser cells if the box would grow past what is sensible to keep.
  for (;;) {
    for (int i = 0; i < 3; ++i) n_[i] = int(std::ceil((hi[i] - lo[i]) / dx_)) + 2 * kAside;
    if (count() <= 8u << 20 && std::max({n_[0], n_[1], n_[2]}) <= 512) break;
    dx_ *= 1.25;
  }
  for (int i = 0; i < 3; ++i) at_[i] = lo[i] - kAside * dx_;
  volume_ = std::pow(dx_, 3) / kPerCell;
  law_.make(kLaw * 4, gpu), parts_.make(size_t(fall.most) * 64, gpu), sums_.make(count() * 16, gpu), nodes_.make(count() * 16, gpu);
  columns_.make(size_t(n_[0]) * n_[2] * 8, gpu), joins_.make(size_t(n_[0]) * n_[2] * 4, gpu);
  for (int i = 0; i < 3; ++i) nb_[i] = (n_[i] + kBlock - 1) / kBlock;
  list_.make(size_t(nb_[0]) * nb_[1] * nb_[2] * 4, gpu);
  float* e = static_cast<float*>(columns_.data());
  for (int z = 0; z < n_[2]; ++z)
    for (int x = 0; x < n_[0]; ++x) {
      const double wx = std::clamp(at_[0] + x * dx_, 0.0, ctx.n - 1.0), wz = std::clamp(at_[2] + z * dx_, 0.0, ctx.n - 1.0);
      e[(z * n_[0] + x) * 2] = float((ctx.height(wx, wz) - at_[1]) / dx_);
    }
  free_.reserve(size_t(fall.most));
  for (int i = fall.most - 1; i >= 0; --i) free_.push_back(i);
}

// New water over the lip, spread over the time it came out in: what left
// earlier has gone further and fallen further.
void Spray::let_out(double seconds) {
  owed_ += fall_.rate * seconds / volume_;
  const int many = std::min<int>(int(owed_), int(free_.size()));
  owed_ -= many;
  Rng r(seed_ + uint32_t(steps_) * 2654435761u);
  const double ax = std::cos(fall_.direction), az = std::sin(fall_.direction), g = 9.81;
  const double thick = std::max(fall_.rate / std::max(fall_.speed * fall_.width, .1), dx_ / 2);
  float* s = parts();
  for (int i = 0; i < many; ++i) {
    // Neighbours in the table that lie far apart in the air keep the device
    // from waiting on threads that add to the same nodes.
    const size_t window = std::min(free_.size(), size_t(many - i) * 4 + 1024), pick = free_.size() - 1 - size_t(r() * window);
    std::swap(free_[pick], free_.back());
    const int k = free_.back();
    free_.pop_back();
    const double age = r() * seconds, across = (r() - .5) * fall_.width, up = (r() - .5) * thick;
    const double x = fall_.x + ax * fall_.speed * age - az * across, z = fall_.z + az * fall_.speed * age + ax * across;
    const double y = fall_.y + up - .5 * g * age * age;
    float* q = s + size_t(k) * 16;
    std::memset(q, 0, 64);
    q[0] = float((x - at_[0]) / dx_), q[1] = float((y - at_[1]) / dx_), q[2] = float((z - at_[2]) / dx_), q[3] = 1;
    // The water comes over the lip unevenly: that is what tears the sheet apart as it falls.
    const double surge = fall_.speed * (1 + kRough * (r() - .5) * 2), side = kRough * fall_.speed * (r() - .5) * 2, lift = kRough * fall_.speed * (r() - .5) * 2;
    q[4] = float(ax * surge - az * side), q[5] = float(lift - g * age), q[6] = float(az * surge + ax * side);
    high_ = std::max(high_, k + 1);
  }
}

void Spray::steps(int many) {
  float* p = static_cast<float*>(law_.data());
  const size_t nodes = size_t(blocks_) * kBlock * kBlock * kBlock, alive = size_t(high_);
  if (gpu_) {
    static std::shared_ptr<gpu::Program> program;
    if (!program) {
      std::string err;
      program = gpu::compile(metal(), &err, "spray");
      if (!program) throw Error(err);
    }
    static const std::vector<std::string> names = [] {
      std::vector<std::string> v;
      for (const char* s : kStages) v.push_back("run_" + std::string(s));
      return v;
    }();
    gpu::Batch batch;
    const std::vector<gpu::Buffer*> all = {law_.shared.get(), parts_.shared.get(), sums_.shared.get(), nodes_.shared.get(), columns_.shared.get(), joins_.shared.get(), list_.shared.get()};
    for (int i = 0; i < many; ++i)
      for (int k = 0; k < 3; ++k) batch.dispatch(*program, names[size_t(k)].c_str(), all, k == 1 ? nodes : alive);
    batch.run();
    return;
  }
  float *s = parts(), *v = static_cast<float*>(nodes_.data()), *e = static_cast<float*>(columns_.data());
  int *g = static_cast<int*>(sums_.data()), *o = static_cast<int*>(joins_.data()), *b = static_cast<int*>(list_.data());
#ifdef __EMSCRIPTEN__
  const int team = 1;
#else
  const int team = std::clamp(int(std::min<size_t>(std::thread::hardware_concurrency(), std::max(nodes, alive) / 20000)), 1, 8);
  std::barrier meet(team);
#endif
  auto work = [&](int me) {
    for (int i = 0; i < many; ++i)
      for (int k = 0; k < 3; ++k) {
        const size_t all = k == 1 ? nodes : alive, from = all * size_t(me) / size_t(team), to = all * size_t(me + 1) / size_t(team);
        if (k == 1) nodes_of(p, s, g, v, e, o, b, int(from), int(to));
        else for (size_t id = from; id < to; ++id) kOnCpu[k](p, s, g, v, e, o, b, int(id));
#ifndef __EMSCRIPTEN__
        if (team > 1) meet.arrive_and_wait();
#endif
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
}

// The blocks of nodes the water can reach in a frame: those it lies in and
// the ones beside them.
void Spray::mark() {
  const float* s = parts();
  std::vector<uint8_t> near(size_t(nb_[0]) * nb_[1] * nb_[2], 0);
  for (int k = 0; k < high_; ++k) {
    const float* q = s + size_t(k) * 16;
    if (q[3] <= 0) continue;
    const int bx = int(q[0]) / kBlock, by = int(q[1]) / kBlock, bz = int(q[2]) / kBlock;
    near[(size_t(bz) * nb_[1] + by) * nb_[0] + bx] = 1;
  }
  int* b = static_cast<int*>(list_.data());
  blocks_ = 0;
  for (int z = 0; z < nb_[2]; ++z)
    for (int y = 0; y < nb_[1]; ++y)
      for (int x = 0; x < nb_[0]; ++x) {
        bool any = false;
        for (int j = -1; j <= 1 && !any; ++j)
          for (int i = -1; i <= 1 && !any; ++i)
            for (int l = -1; l <= 1 && !any; ++l) {
              const int cx = x + i, cy = y + j, cz = z + l;
              any = cx >= 0 && cy >= 0 && cz >= 0 && cx < nb_[0] && cy < nb_[1] && cz < nb_[2] && near[(size_t(cz) * nb_[1] + cy) * nb_[0] + cx];
            }
        if (any) b[blocks_++] = (z * nb_[1] + y) * nb_[0] + x;
      }
  worked_ += blocks_;
}

// Free slots, the fastest water and how many are in the air.
void Spray::take_stock() {
  const float* s = parts();
  free_.clear(), live_ = 0, fastest_ = 0;
  int high = 0;
  for (int k = fall_.most - 1; k >= 0; --k) {
    const float* q = s + size_t(k) * 16;
    if (q[3] <= 0) {
      free_.push_back(k);
      continue;
    }
    ++live_, high = std::max(high, k + 1);
    fastest_ = std::max(fastest_, double(std::sqrt(q[4] * q[4] + q[5] * q[5] + q[6] * q[6])));
  }
  high_ = high;
  if (!std::isfinite(fastest_)) throw Error("the falling water broke down");
}

void Spray::run(const Context& ctx, std::vector<float>& depth, float* foam, double seconds) {
  const auto start = std::chrono::steady_clock::now();
  const int n = ctx.n;
  float* e = static_cast<float*>(columns_.data());
  int* o = static_cast<int*>(joins_.data());
  while (seconds > 1e-9) {
    // No water may cross more than the blocks beside its own in a frame.
    const double frame = std::min({seconds, kFrame, 5 * dx_ / std::max(fastest_, 1.0)});
    seconds -= frame;
    // The pool below as it stands now.
    for (int z = 0; z < n_[2]; ++z)
      for (int x = 0; x < n_[0]; ++x) {
        const double wx = at_[0] + x * dx_, wz = at_[2] + z * dx_;
        const bool inside = wx >= 0 && wz >= 0 && wx <= n - 1 && wz <= n - 1;
        float* c = e + (z * n_[0] + x) * 2;
        c[1] = inside ? float(c[0] + ctx.depth(wx, wz) / dx_) : c[0];
      }
    let_out(frame);
    mark();
    const double fastest = std::max(fastest_, fall_.speed);
    double dt = kReach * dx_ / (kSound + fastest);
    if (fall_.viscosity > 0) dt = std::min(dt, dx_ * dx_ / (8 * fall_.viscosity));
    const int many = std::max(1, int(std::ceil(frame / dt)));
    dt = frame / many;
    const float law[kLaw] = {float(n_[0]), float(n_[1]), float(n_[2]), float(dx_), float(dt), 9.81f, float(kSound * kSound), float(fall_.viscosity),
                             float(fall_.most), float(kScale), float(kPlunge), float(kRest), float(blocks_)};
    std::memcpy(law_.data(), law, sizeof(law));
    steps(many);
    steps_ += many, gone_ += frame;
    // What came to rest joins the flow at its column.
    for (int z = 0; z < n_[2]; ++z)
      for (int x = 0; x < n_[0]; ++x) {
        int& c = o[z * n_[0] + x];
        if (!c) continue;
        const double wx = at_[0] + x * dx_, wz = at_[2] + z * dx_, v = c * volume_;
        c = 0;
        if (wx < -.5 || wz < -.5 || wx > n - .5 || wz > n - .5) {
          lost_ += v;
          continue;
        }
        // Spread over the cells about it, as the plunging water spreads under
        // the surface, and whitened by the air it carries down.
        const int cx = std::clamp(int(std::lround(wx)), 0, n - 1), cz = std::clamp(int(std::lround(wz)), 0, n - 1);
        double share = 0;
        for (int j = -1; j <= 1; ++j)
          for (int i = -1; i <= 1; ++i)
            if (cx + i >= 0 && cz + j >= 0 && cx + i < n && cz + j < n) share += (2 - std::abs(i)) * (2 - std::abs(j));
        for (int j = -1; j <= 1; ++j)
          for (int i = -1; i <= 1; ++i) {
            if (cx + i < 0 || cz + j < 0 || cx + i >= n || cz + j >= n) continue;
            const size_t k = size_t(cz + j) * n + size_t(cx + i);
            const double part = v * (2 - std::abs(i)) * (2 - std::abs(j)) / share;
            depth[k] += float(part);
            if (foam) foam[k * 2] = std::min(foam[k * 2] + float(part * kWhite), 2.f), foam[k * 2 + 1] = std::min(foam[k * 2 + 1] + float(part * kWhite / 2), 1.f);
          }
        joined_ += v;
      }
    take_stock();
  }
  wall_ += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// The surface where the nodes hold more than a share of a full cell of
// water; where it moves fast it is full of air and white.
void Spray::draw(Scene& scene, const std::string& name) const {
  if (!live_) return;
  const float* v = static_cast<const float*>(nodes_.data());
  std::vector<float> field(count());
  constexpr float kEdge = float(.15 * kPerCell);  // share of a full cell
  // Only the blocks worked last hold what is there now.
  std::fill(field.begin(), field.end(), kEdge);
  const int* b = static_cast<const int*>(list_.data());
  for (int i = 0; i < blocks_; ++i)
    for (int l = 0; l < kBlock * kBlock * kBlock; ++l) {
      const int x = b[i] % nb_[0] * kBlock + l % kBlock, y = b[i] / nb_[0] % nb_[1] * kBlock + l / kBlock % kBlock, z = b[i] / (nb_[0] * nb_[1]) * kBlock + l / (kBlock * kBlock);
      if (x >= n_[0] || y >= n_[1] || z >= n_[2]) continue;
      const size_t k = (size_t(z) * n_[1] + y) * n_[0] + x;
      field[k] = kEdge - v[k * 4 + 3];
    }
  Surface sf = surface_of(field, n_[0], n_[1], n_[2], V3{at_[0], at_[1], at_[2]}, dx_);
  if (sf.tris.empty()) return;
  Mesh m;
  m.name = name;
  for (const V3& p : sf.verts) {
    const int x = std::clamp(int(std::lround((p.x - at_[0]) / dx_)), 0, n_[0] - 1), y = std::clamp(int(std::lround((p.y - at_[1]) / dx_)), 0, n_[1] - 1);
    const int z = std::clamp(int(std::lround((p.z - at_[2]) / dx_)), 0, n_[2] - 1);
    const float* q = v + ((size_t(z) * n_[1] + y) * n_[0] + x) * 4;
    const double speed = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]), white = .35 + .6 * std::clamp((speed - 1) / 5, 0.0, 1.0);
    const double c[3] = {.055 + (.97 - .055) * white, .445 + (.97 - .445) * white, .655 + (.97 - .655) * white};
    m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)});
    for (double k : c) m.colors.push_back(float(std::pow(k, 2.2)));
    m.film.push_back(float(kOpenWater - .45 * white));
  }
  m.indices = std::move(sf.tris);
  m.compute_normals();
  scene.add(std::move(m));
}

Spray::Summary Spray::summary() const {
  Summary s;
  s.particles = live_, s.most = fall_.most, s.steps = steps_, s.cell = dx_, s.seconds = gone_, s.wall = wall_, s.fastest = fastest_;
  s.blocks = blocks_, s.box_blocks = nb_[0] * nb_[1] * nb_[2];
  s.in_air = live_ * volume_, s.joined = joined_, s.lost = lost_, s.device = gpu_ ? "gpu" : "cpu";
  for (int i = 0; i < 3; ++i) s.nodes[i] = n_[i], s.at[i] = at_[i];
  return s;
}

}  // namespace tessera::hydro
