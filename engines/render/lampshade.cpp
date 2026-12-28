#include "lampshade.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace tessera::render {

namespace {

// Of what reaches down to this height above the ground no light passes below.
constexpr double kStands = .5;
// Of what a lamp hangs on: it is no wider than this and the lamp is within it or by it.
constexpr double kMount = 2.5, kBy = .3;
constexpr double kNearest = .12;  // nearer than this is the lamp itself

uint64_t mix(uint64_t h, const void* data, size_t bytes) {
  const char* p = static_cast<const char*>(data);
  for (; bytes >= 8; p += 8, bytes -= 8) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    h = (h ^ v) * 0x9e3779b97f4a7c15ull, h ^= h >> 29;
  }
  uint64_t v = 0;
  std::memcpy(&v, p, bytes);
  h = (h ^ v ^ (uint64_t(bytes) << 56)) * 0x9e3779b97f4a7c15ull;
  return h ^ (h >> 32);
}

struct Box {
  double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
  void add(const V3& p) {
    const double v[3] = {p.x, p.y, p.z};
    for (int i = 0; i < 3; ++i) lo[i] = std::min(lo[i], v[i]), hi[i] = std::max(hi[i], v[i]);
  }
  // Metres along the ground from a point to the nearest part.
  double from(double x, double z) const { return std::hypot(std::max({0., lo[0] - x, x - hi[0]}), std::max({0., lo[2] - z, z - hi[2]})); }
};

// One thing that stands in the scene.
struct Thing {
  const Mesh* mesh;
  Instance at;
  Rotation turn;
  Box box;
  uint64_t mark;
  V3 place(const float* p) const {
    const V3 q = turn.rotate({p[0] * at.sx, p[1] * at.sy, p[2] * at.sz});
    return {q.x + at.x, q.y + at.y + at.rise_x * q.x + at.rise_z * q.z, q.z + at.z};
  }
};

// Whether what it shows keeps its place: living things and what flies do not.
bool stays(const Mesh& m) {
  return m.casts_shadow && !m.skin && !m.glows && !m.thin && !m.indices.empty() && m.from != "people" && m.from != "fauna" && m.from != "flight" && m.from != "effects" &&
         m.name.rfind("water", 0) != 0;
}

struct Slice { int along; float low, high, at; bool stands; };  // steepness of the least and the highest part, and how far off that is

// Adds a triangle, given about the lamp, to the directions it is seen in.
void cut(const V3 (&t)[3], double reach, const std::vector<float>& ground, std::vector<std::vector<Slice>>& out) {
  constexpr int kRound = Lampshades::kRound, kAlong = Lampshades::kAlong;
  const double step = 2 * M_PI / kRound, deep = reach / kAlong;
  double angle[3], least = 0, most = 0, sum = 0;
  for (int i = 0; i < 3; ++i) angle[i] = std::atan2(t[i].z, t[i].x);
  for (int i = 0; i < 3; ++i) sum += std::remainder(angle[(i + 1) % 3] - angle[i], 2 * M_PI);
  int first = 0, count = kRound;
  if (std::fabs(sum) < 1) {  // the lamp is not above or below it
    for (int i = 1; i < 3; ++i) {
      const double a = std::remainder(angle[i] - angle[0], 2 * M_PI);
      least = std::min(least, a), most = std::max(most, a);
    }
    first = int(std::ceil((angle[0] + least) / step - .5)), count = int(std::floor((angle[0] + most) / step - .5)) - first + 1;
  }
  for (int k = 0; k < count; ++k) {
    const int way = ((first + k) % kRound + kRound) % kRound;
    const double a = (way + .5) * step, c = std::cos(a), s = std::sin(a);
    double side[3], r[2] = {1e30, -1e30}, y[2] = {0, 0};
    for (int i = 0; i < 3; ++i) side[i] = c * t[i].z - s * t[i].x;
    int met = 0;
    for (int i = 0; i < 3; ++i) {
      const int j = (i + 1) % 3;
      if ((side[i] < 0) == (side[j] < 0)) continue;
      const double f = side[i] / (side[i] - side[j]);
      const V3 p = t[i] + (t[j] - t[i]) * f;
      if (met < 2) r[met] = c * p.x + s * p.z, y[met] = p.y;
      ++met;
    }
    if (met != 2) continue;
    if (r[0] > r[1]) std::swap(r[0], r[1]), std::swap(y[0], y[1]);
    if (r[1] < kNearest || r[0] >= reach) continue;
    const double long_ = r[1] - r[0];
    const auto high = [&](double at) { return long_ < 1e-9 ? y[0] : y[0] + (y[1] - y[0]) * std::clamp((at - r[0]) / long_, 0., 1.); };
    const double from = std::max(r[0], kNearest), to = std::min(r[1], reach * (1 - 1e-9));
    for (int b = int(from / deep), end = int(to / deep); b <= end; ++b) {
      const double r0 = std::max(from, b * deep), r1 = std::max(r0, std::min(to, (b + 1) * deep));
      double y0 = high(r0), y1 = high(r1);
      if (long_ < 1e-9) y0 = y[0], y1 = y[1];
      const double s0 = y0 / r0, s1 = y1 / r1;
      out[size_t(way)].push_back({b, float(std::min(s0, s1)), float(std::max(s0, s1)), float(s1 >= s0 ? r1 : r0), std::min(y0, y1) < ground[size_t(way) * kAlong + size_t(b)] + kStands});
    }
  }
}

}  // namespace

bool Lampshades::suits(const Lamp& l) { return l.cast > 0 && l.reach > .2f && l.reach <= 200 && (l.body == 0 || l.still) && l.from != "effects" && l.from != "flight"; }

std::vector<Lampshades::Table> Lampshades::of(const Scene& scene, const std::vector<Lamp>& lamps, const std::function<double(double, double)>& ground) {
  std::vector<Table> out(lamps.size());
  if (std::none_of(lamps.begin(), lamps.end(), suits)) return out;
  std::vector<Thing> things;
  const auto near = [&](const Box& b) { return std::any_of(lamps.begin(), lamps.end(), [&](const Lamp& l) { return suits(l) && b.from(l.at[0], l.at[2]) < l.reach; }); };
  for (const Mesh& m : scene.meshes) {
    if (!stays(m)) continue;
    Box own;
    for (size_t i = 0; i + 2 < m.positions.size(); i += 3) own.add({m.positions[i], m.positions[i + 1], m.positions[i + 2]});
    uint64_t mark = 0;
    const auto put = [&](const Instance& at) {
      Thing t{&m, at, turned(at.yaw, at.pitch, at.roll), {}, 0};
      for (int k = 0; k < 8; ++k) {
        const float p[3] = {float(k & 1 ? own.hi[0] : own.lo[0]), float(k & 2 ? own.hi[1] : own.lo[1]), float(k & 4 ? own.hi[2] : own.lo[2])};
        t.box.add(t.place(p));
      }
      if (!near(t.box)) return;
      if (!mark) mark = mix(mix(1, m.positions.data(), m.positions.size() * 4), m.indices.data(), m.indices.size() * 4);
      const float where[] = {at.x, at.y, at.z, at.yaw, at.sx, at.sy, at.sz, at.rise_x, at.rise_z, at.pitch, at.roll};
      t.mark = mix(mark, where, sizeof where);
      things.push_back(t);
    };
    const auto it = scene.instances.find(m.name);
    if (it == scene.instances.end()) put(Instance{});
    else
      for (const Instance& s : it->second) put(s);
  }
  std::map<uint64_t, Table> kept;
  std::vector<std::vector<Slice>> slices(kRound);
  for (size_t i = 0; i < lamps.size(); ++i) {
    const Lamp& l = lamps[i];
    if (!suits(l)) continue;
    const float self[4] = {l.at[0], l.at[1], l.at[2], l.reach};
    // A lamp's own body, if it is a small one, does not stand in its light.
    const float* own = l.mount;
    const bool small = l.body != 0 && own[3] - own[0] < kMount && own[5] - own[2] < kMount;
    const auto carries = [&](const Box& b) {
      return small && b.lo[0] >= own[0] && b.lo[1] >= own[1] && b.lo[2] >= own[2] && b.hi[0] <= own[3] && b.hi[1] <= own[4] && b.hi[2] <= own[5];
    };
    uint64_t key = mix(2, self, sizeof self);
    std::vector<const Thing*> about;
    for (const Thing& t : things) {
      const double away = t.box.from(l.at[0], l.at[2]);
      if (away >= l.reach) continue;
      if (away < kBy && t.box.hi[0] - t.box.lo[0] < kMount && t.box.hi[2] - t.box.lo[2] < kMount && l.at[1] > t.box.lo[1] - kBy && l.at[1] < t.box.hi[1] + kBy) continue;
      about.push_back(&t);
      if (t.mesh->from != "physics") {
        key = mix(key, &t.mark, 8);
        continue;
      }
      // Bodies are drawn as one: only those near by matter.
      const std::vector<float>& p = t.mesh->positions;
      for (size_t k = 0; k + 2 < t.mesh->indices.size(); k += 3) {
        float q[9];
        Box box;
        for (size_t v = 0; v < 3; ++v) {
          const float* from = &p[size_t(t.mesh->indices[k + v]) * 3];
          std::copy(from, from + 3, q + v * 3), box.add({from[0], from[1], from[2]});
        }
        if (box.from(l.at[0], l.at[2]) < l.reach && !carries(box)) key = mix(key, q, sizeof q);
      }
    }
    std::vector<float> low(size_t(kRound) * kAlong);  // height of the ground, from the lamp
    for (int a = 0; a < kRound; a += 8)
      for (int b = 0; b < kAlong; ++b) {
        const double way = (a + 4) * 2 * M_PI / kRound, r = (b + .5) * l.reach / kAlong;
        const float y = float(ground(l.at[0] + std::cos(way) * r, l.at[2] + std::sin(way) * r) - l.at[1]);
        for (int k = 0; k < 8; ++k) low[size_t(a + k) * kAlong + size_t(b)] = y;
      }
    // Within a room the floor is what things stand on.
    if (l.within[3] > 0) std::fill(low.begin(), low.end(), l.within[1] - l.within[4] - l.at[1]);
    key = mix(key, low.data(), low.size() * 4);
    if (auto it = kept.find(key); it != kept.end()) {
      out[i] = it->second;
      continue;
    }
    if (auto it = known_.find(key); it != known_.end()) {
      out[i] = kept[key] = it->second;
      continue;
    }
    for (auto& s : slices) s.clear();
    for (const Thing* t : about) {
      const std::vector<float>& p = t->mesh->positions;
      for (size_t k = 0; k + 2 < t->mesh->indices.size(); k += 3) {
        V3 q[3];
        Box box, there;
        for (size_t v = 0; v < 3; ++v) q[v] = t->place(&p[size_t(t->mesh->indices[k + v]) * 3]);
        for (V3& v : q) there.add(v), v = v - V3{l.at[0], l.at[1], l.at[2]}, box.add(v);
        if (t->mesh->from == "physics" && carries(there)) continue;
        if (box.from(0, 0) < l.reach) cut(q, l.reach, low, slices);
      }
    }
    auto table = std::make_shared<std::vector<float>>(size_t(kRound) * kAlong * 2, kFree);
    for (int a = 0; a < kRound; ++a) {
      auto& all = slices[size_t(a)];
      std::sort(all.begin(), all.end(), [](const Slice& x, const Slice& y) { return x.along != y.along ? x.along < y.along : x.low < y.low; });
      float top = kFree;
      size_t next = 0;
      for (int b = 0; b < kAlong; ++b) {
        float* cell = &(*table)[(size_t(a) * kAlong + size_t(b)) * 2];
        cell[0] = top, cell[1] = 1e6f;
        // What stands on the ground, or on what does, hides all below its top.
        const float join = float(.05 / std::max(.05, b * double(l.reach) / kAlong));
        for (; next < all.size() && all[next].along == b; ++next)
          if (all[next].stands || all[next].low <= top + join)
            if (all[next].high > top) top = all[next].high, cell[1] = all[next].stands || cell[1] > 1e5f ? all[next].at : std::max(cell[1], all[next].at);
      }
    }
    out[i] = kept[key] = std::move(table);
  }
  known_ = std::move(kept);
  return out;
}

}  // namespace tessera::render
