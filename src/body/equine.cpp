// Equine archetype: horses, ponies, donkeys and zebras. The standard horse is
// stretched bone by bone, legs along their length and across it, the trunk
// along all three axes, until it has the height, length and depth asked for
// with all four hooves on the ground.
#include "equine.hpp"
#include "shell.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>

#include "tessera/kernel/math.hpp"

namespace tessera::body {

namespace {

#include "horse_base.inc"

struct Base {
  int count[3];  // vertices of the left half: crowd, middle, near
  std::vector<Bone> bones;
  std::vector<V3> at;
  std::vector<uint8_t> middle, ids, weights;
  std::array<std::vector<Tri>, 3> tris;  // near, middle, crowd
  Take canter, jump;

  Base() {
    const uint8_t* p = k_horse_base + 4;
    auto pull = [&](auto v) {
      std::memcpy(&v, p, sizeof v), p += sizeof v;
      return v;
    };
    auto u16 = [&] { return int(pull(uint16_t{})); };
    auto f32 = [&] { return double(pull(float{})); };
    auto v3 = [&] {
      V3 v;
      v.x = f32(), v.y = f32(), v.z = f32();
      return v;
    };
    for (int& c : count) c = u16();
    const int joints = u16();
    const int sheets[3] = {u16(), u16(), u16()};
    for (int i = 0; i < joints; ++i) {
      Bone b;
      b.name = std::string(reinterpret_cast<const char*>(p), strnlen(reinterpret_cast<const char*>(p), 12)), p += 12;
      b.parent = pull(int16_t{});
      b.head = v3();
      bones.push_back(b);
    }
    const V3 lo = v3(), hi = v3();
    const size_t H = size_t(count[2]);
    for (size_t i = 0; i < H; ++i) {
      const double x = u16() / 65535., y = u16() / 65535., z = u16() / 65535.;
      at.push_back({lo.x + (hi.x - lo.x) * x, lo.y + (hi.y - lo.y) * y, lo.z + (hi.z - lo.z) * z});
    }
    auto block = [&](auto& out, size_t n) { out.resize(n), std::memcpy(out.data(), p, n * sizeof(out[0])), p += n * sizeof(out[0]); };
    block(middle, H), block(ids, H * 4), block(weights, H * 4);
    for (size_t k = 0; k < 3; ++k)
      for (int i = 0; i < sheets[k]; ++i) {
        const uint32_t a = uint32_t(u16()), b = uint32_t(u16()), c = uint32_t(u16());
        tris[k].push_back({a, b, c});
      }
    for (Take* t : {&canter, &jump}) {
      t->frames = u16();
      for (int f = 0; f < t->frames; ++f) t->root.push_back(v3());
      for (int f = 0; f < t->frames * joints; ++f) {
        const double x = pull(int16_t{}), y = pull(int16_t{}), z = pull(int16_t{}), w = pull(int16_t{});
        const double l = std::sqrt(x * x + y * y + z * z + w * w);
        t->turn.push_back({x / l, y / l, z / l, w / l});
      }
    }
  }
  int find(const std::string& n) const {
    for (size_t i = 0; i < bones.size(); ++i)
      if (bones[i].name == n) return int(i);
    return -1;
  }
};
const Base& base() {
  static const Base b;
  return b;
}

// Measures of the standard horse, metres.
constexpr double kHeight = 1.6, kSternum = .760, kLength = 1.785;

struct Stretch {  // one bone: scale k along `way` and t across, or by axis
  double x = 1, y = 1, z = 1;
  V3 way;
  double k = 1, t = 1;
  bool limb = false;
  V3 operator()(V3 v) const {
    if (!limb) return {v.x * x, v.y * y, v.z * z};
    return v * t + way * (dot(v, way) * (k - t));
  }
};

std::shared_ptr<const Horse> shape(const Design& d) {
  const Base& b = base();
  auto out = std::make_shared<Horse>();
  Horse& h = *out;
  const double H = d.get("height"), s = H / kHeight;
  h.size = s;
  const double deep = d.get("depth") * H / (kHeight - kSternum), longer = d.get("length") * H / kLength;
  const double fat = d.get("fat") - .4, legs = d.get("legs");
  const double wide = std::sqrt(deep * s) * (1 + .22 * fat);
  const size_t nb = b.bones.size(), half = size_t(b.count[2]);
  std::vector<int> child(nb, -1);
  for (size_t i = 0; i < nb; ++i)
    if (b.bones[i].parent >= 0) child[size_t(b.bones[i].parent)] = int(i);

  std::vector<Stretch> bend(nb);
  auto fit = [&](double fore, double hind) {
    for (size_t i = 0; i < nb; ++i) {
      const std::string& n = b.bones[i].name;
      Stretch& e = bend[i];
      auto starts = [&](const char* w) { return n.rfind(w, 0) == 0; };
      e = Stretch{};
      if (starts("ear")) {
        e.x = e.z = s * std::sqrt(d.get("ears")), e.y = s * d.get("ears");
        continue;
      }
      if (n == "head") {
        e.x = e.y = e.z = s * d.get("head");
        continue;
      }
      if (starts("tail")) {
        e.x = e.y = e.z = s;
        continue;
      }
      if (n == "pelvis" || n == "spine" || n == "chest" || starts("scapula")) {
        e.x = wide, e.y = deep, e.z = longer;
        continue;
      }
      if (starts("hoof")) {
        e.x = s * (1 + .75 * (legs - 1)), e.y = 1.12 * e.x, e.z = (n[4] == 'f' ? .76 : .84) * e.x;  // upright hooves
        continue;
      }
      e.limb = true;
      e.way = unit(b.bones[size_t(child[i])].head - b.bones[i].head);
      if (starts("neck")) {
        if (n == "neck2") e.way = unit(b.bones[size_t(b.find("head"))].head - b.bones[i].head);
        e.k = s * d.get("neck"), e.t = std::sqrt(s * deep) * d.get("neck_girth") * (1 + .15 * fat);
        continue;
      }
      const bool front = starts("upperarm") || starts("forearm") || n.find("nf_") != std::string::npos;
      e.k = front ? fore : hind;
      const double trunk = starts("upperarm") || starts("thigh") ? 1 : starts("forearm") || starts("gaskin") ? .4 : 0;
      e.t = std::pow(wide, trunk) * std::pow(s * legs, 1 - trunk);
      if (starts("pastern")) e.k = (e.k + s) / 2;
    }
  };
  std::vector<V3> joint(nb);
  auto stand = [&] {
    for (size_t i = 0; i < nb; ++i) {
      const int p = b.bones[i].parent;
      joint[i] = p < 0 ? b.bones[i].head : joint[size_t(p)] + bend[size_t(p)](b.bones[i].head - b.bones[size_t(p)].head);
    }
  };
  auto put = [&](size_t v) {
    V3 q;
    for (size_t k = 0; k < 4; ++k)
      if (const uint8_t w = b.weights[v * 4 + k]) {
        const size_t j = b.ids[v * 4 + k];
        q = q + (joint[j] + bend[j](b.at[v] - b.bones[j].head)) * (w / 255.);
      }
    return q;
  };
  // Lengths of the legs that bring both pairs of hooves to the ground when the
  // withers are as high as asked: lowest points move in proportion.
  auto low = [&](bool front) {
    double y = 1e9;
    for (size_t v = 0; v < half; ++v)
      if (b.at[v].y < .1 && (b.at[v].z > 0) == front) y = std::min(y, put(v).y);
    return y;
  };
  auto top = [&] {
    double y = 0;
    for (size_t v = 0; v < half; ++v)
      if (b.middle[v] && b.at[v].z > .56 && b.at[v].z < .70 && b.at[v].y > 1) y = std::max(y, put(v).y);
    return y;
  };
  double fore = s, hind = s;
  for (int round = 0; round < 3; ++round) {
    double f0, h0, f1, h1;
    fit(fore, hind), stand();
    const double want = top() - H;
    f0 = low(true) - want, h0 = low(false) - want;
    fit(fore * 1.05, hind * 1.05), stand();
    const double w1 = top() - H;
    f1 = low(true) - w1, h1 = low(false) - w1;
    fore += -f0 / (f1 - f0) * fore * .05, hind += -h0 / (h1 - h0) * hind * .05;
  }
  fore = std::max(fore, .3 * s), hind = std::max(hind, .3 * s);
  fit(fore, hind), stand();
  const double up = H - top(), ahead = -(joint[size_t(b.find("scapula_l"))].z + joint[size_t(b.find("thigh_l"))].z) / 2;
  for (V3& j : joint) j = j + V3{0, up, ahead};
  h.rig.bones = b.bones;
  for (size_t i = 0; i < nb; ++i) h.rig.bones[i].head = joint[i];

  // Every point, mirrored; those of a coarser level come first.
  std::vector<int> other(nb);
  for (size_t i = 0; i < nb; ++i) {
    std::string n = b.bones[i].name;
    if (n[n.size() - 2] == '_') n.back() = n.back() == 'l' ? 'r' : 'l';
    other[i] = b.find(n);
  }
  std::vector<bool> trunk(nb);
  for (size_t i = 0; i < nb; ++i) {
    const std::string& n = b.bones[i].name;
    trunk[i] = n == "pelvis" || n == "spine" || n == "chest" || n.rfind("scapula", 0) == 0 || n.rfind("thigh", 0) == 0;
  }
  std::vector<Point> all(half * 2);
  for (size_t v = 0; v < half; ++v) {
    Point p;
    p.rest = b.at[v], p.p = put(v);
    double on = 0;
    for (size_t k = 0; k < 4; ++k) {
      p.joint[k] = b.ids[v * 4 + k], p.weight[k] = float(b.weights[v * 4 + k] / 255.);
      if (trunk[p.joint[k]]) on += p.weight[k];
    }
    p.arm = float(on);  // share of the trunk
    all[v] = p;
    p.p = mirror(p.p), p.rest = mirror(p.rest);
    for (size_t k = 0; k < 4; ++k) p.joint[k] = uint8_t(other[p.joint[k]]);
    all[half + v] = p;
  }
  for (size_t l = 0; l < 3; ++l) {
    const size_t n = size_t(b.count[2 - l]);
    std::vector<uint32_t> side(n);
    std::vector<Point>& pts = h.points[l];
    pts.assign(all.begin(), all.begin() + long(n));
    for (size_t v = 0; v < n; ++v) {
      if (b.middle[v]) side[v] = uint32_t(v), pts[v].p.x = 0;
      else side[v] = uint32_t(pts.size()), pts.push_back(all[half + v]);
    }
    for (const Tri& t : b.tris[l]) h.tris[l].push_back(t), h.tris[l].push_back({side[t[0]], side[t[2]], side[t[1]]});
    auto normals = [&] {
      for (Point& p : pts) p.n = {};
      for (const Tri& t : h.tris[l]) {
        const V3 c = cross(pts[t[1]].p - pts[t[0]].p, pts[t[2]].p - pts[t[0]].p);
        for (uint32_t i : t) pts[i].n = pts[i].n + c;
      }
      for (Point& p : pts) p.n = unit(p.n);
    };
    normals();
    if (fat != 0) {
      // Fat lies on the ribs, the belly, the croup and the crest of the neck.
      for (Point& p : pts) {
        const double belly = ramp(1.15 - p.rest.y, 0, .3) * ramp(p.rest.z, -.45, -.2) * (1 - ramp(p.rest.z, .3, .55));
        const double lay = p.arm * (.5 + .9 * belly) * ramp(p.rest.y, .65, .9);
        p.p = p.p + p.n * (.055 * s * fat * lay) - V3{0, .05 * s * std::max(0.0, fat) * belly * p.arm, 0};
        if (std::fabs(p.rest.x) < 1e-6) p.p.x = 0;
      }
      normals();
    }
  }

  // Places that riders, hair and hooves need.
  const std::vector<Point>& near = h.points[0];
  const char* const hooves[4] = {"hoofh_l", "hoofh_r", "hooff_l", "hooff_r"};
  for (size_t f = 0; f < 4; ++f) {
    const uint8_t j = uint8_t(b.find(hooves[f]));
    double tip = -1e9;
    for (const Point& p : near)
      if (p.joint[0] == j && p.p.y < .012 * s) tip = std::max(tip, p.p.z);
    h.toe[f] = {joint[j].x, 0, tip};
  }
  auto over = [&](double z) {  // the middle of the back above a place on the standard horse
    const Point* best = nullptr;
    for (const Point& p : near)
      if (std::fabs(p.rest.x) < 1e-6 && p.n.y > .4 && p.rest.y > 1.2 && (!best || std::fabs(p.rest.z - z) < std::fabs(best->rest.z - z))) best = &p;
    return *best;
  };
  h.back = over(.20).p;
  h.brow = over(1.21).p;
  std::vector<const Point*> line;
  for (const Point& p : near)
    if (std::fabs(p.rest.x) < 1e-6 && p.n.y > .15 && p.rest.z > .66 && p.rest.z < 1.17 && p.rest.y > 1.5) line.push_back(&p);
  std::sort(line.begin(), line.end(), [](auto* a, auto* c) { return a->rest.z < c->rest.z; });
  for (const Point* p : line) h.crest.push_back(p->p), h.crest_out.push_back(p->n);
  h.dock = joint[size_t(b.find("tail1"))];
  auto half_width = [&](double z0, double z1, double y0) {
    double x = 0;
    for (const Point& p : near)
      if (p.rest.z > z0 && p.rest.z < z1 && p.rest.y > y0) x = std::max(x, p.p.x);
    return x;
  };
  h.barrel = half_width(.0, .4, .8), h.croup = half_width(-.7, -.4, 1.0), h.neck = half_width(.85, .95, 1.3);
  return out;
}

Rig equine_rig(const Design& d) { return horse_of(d)->rig; }
Mesh equine_skin(const Design& d, int level) { return saddle_up(d, *horse_of(d), level); }

}  // namespace

const Take& canter_take() { return base().canter; }
const Take& jump_take() { return base().jump; }

std::shared_ptr<const Horse> horse_of(const Design& d) {
  static std::mutex lock;
  static std::map<std::string, std::shared_ptr<const Horse>> made;
  std::string key;
  for (const char* n : {"height", "length", "depth", "neck", "neck_girth", "head", "ears", "legs", "fat"}) key += std::to_string(d.get(n)) + "/";
  std::lock_guard<std::mutex> g(lock);
  auto& h = made[key];
  if (!h) h = shape(d);
  return h;
}

Tack tack(const Design& d) {
  if (d.type != "equine") throw Error("only an equine body carries a rider");
  const auto h = horse_of(d);
  return {h->back, h->dock, h->brow, h->crest, h->crest_out, h->barrel, h->croup, h->neck};
}

const Kind& equine_kind() {
  static const Kind k{{"equine",
                       {{"height", 1.6, .5, 2.1, "height at the withers, metres"},
                        {"length", 1.06, .75, 1.35, "breast to buttock against the height"},
                        {"depth", .50, .36, .62, "withers to breastbone against the height"},
                        {"neck", 1, .6, 1.4, "neck length against the usual"},
                        {"neck_girth", 1, .6, 1.6, "neck thickness against the usual"},
                        {"head", 1, .7, 1.4, "head size against the usual"},
                        {"ears", 1, .6, 2.4, "ear length against the usual"},
                        {"legs", 1, .6, 1.8, "thickness of the legs against the usual"},
                        {"fat", .4, 0, 1, "0 lean, 1 fat"},
                        {"mane", .28, 0, .6, "length of the mane, metres; 0 for none"},
                        {"mane_up", 0, 0, 1, "1 a mane that stands"},
                        {"tail", .85, 0, 1.3, "length of the tail, metres; 0 for none"},
                        {"tail_tuft", 0, 0, 1, "1 long hair at the end of the tail only"},
                        {"socks", 0, 0, 1, "how far up the legs are white"},
                        {"blaze", 0, 0, 1, "white down the face: 0 none, 1 broad"}},
                       {"base", "belly", "accent", "face", "legs", "hoof", "nose", "eyes", "white"},
                       {{"base", 0x6b4128}, {"belly", 0x74492e}, {"accent", 0x17110f}, {"hoof", 0x3a322b}, {"nose", 0x2a211d}, {"eyes", 0x120d0a}, {"white", 0xe6e0d6}}},
                      equine_rig,
                      equine_clips,
                      equine_motion,
                      equine_skin};
  return k;
}

}  // namespace tessera::body
