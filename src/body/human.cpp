// The body with given measurements. A standard body is bent into shape by a
// few dozen numbers: how long each bone is and how much of each mode of the
// flesh there is. All of them move the surface in proportion, so the numbers
// are found by least squares on what a tape would read, each held to what is
// common among people.
#include "human.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>

#include "tessera/kernel/math.hpp"

namespace tessera::body {

namespace {

#include "human_base.inc"
#include "face_base.inc"

struct Tape {
  std::string name;
  bool half = false;  // only the left half is stored
  struct At {
    int a, b;
    double t;
  };
  std::vector<At> at;
};
struct BaseJoint {
  std::string name;
  int parent, driver, other;  // other: the same joint on the other side
  V3 at;
  double share;
};

struct Base {
  int count[3];  // vertices of the left half: crowd, middle, near
  int joints, bones, body, face, hand;
  std::vector<BaseJoint> joint;
  std::vector<int> bone;      // joint at the far end of each bone
  std::vector<V3> along_dir;  // each bone as a vector
  std::vector<double> prior;  // bones x bones
  std::vector<V3> rest;
  std::vector<uint8_t> mark, ids, weights, along;
  std::vector<float> body_step, face_step, hand_step;
  std::vector<int8_t> body_modes, face_modes, hand_modes;
  std::vector<uint16_t> face_at, hand_at;
  std::vector<int> face_slot, hand_slot;
  std::array<std::vector<Tri>, 3> tris;  // near, middle, crowd
  std::vector<Tape> tapes;
  std::vector<std::array<double, 3>> zone;  // share of head, hand and foot in each vertex
  int head, hand_joint, foot, crown, chin, sole, crotch, heel, toe, nose;

  int find(const std::string& n) const {
    for (int i = 0; i < joints; ++i)
      if (joint[size_t(i)].name == n) return i;
    return -1;
  }
  bool middle(int v) const { return mark[size_t(v)] & 128; }

  Base() {
    const uint8_t* p = k_human_base + 4;
    auto u16 = [&] {
      uint16_t v;
      std::memcpy(&v, p, 2), p += 2;
      return int(v);
    };
    auto f32 = [&] {
      float v;
      std::memcpy(&v, p, 4), p += 4;
      return double(v);
    };
    auto block = [&](auto& out, size_t n) {
      out.resize(n);
      std::memcpy(out.data(), p, n * sizeof(out[0])), p += n * sizeof(out[0]);
    };
    for (int& c : count) c = u16();
    joints = u16(), bones = u16(), body = u16(), face = u16(), hand = u16();
    const int tapes_ = u16();
    int sheets[3] = {u16(), u16(), u16()};
    const size_t H = size_t(count[2]);
    for (int i = 0; i < joints; ++i) {
      BaseJoint j;
      j.name = std::string(reinterpret_cast<const char*>(p), strnlen(reinterpret_cast<const char*>(p), 20)), p += 20;
      j.parent = int16_t(u16()), j.driver = int16_t(u16());
      j.at.x = f32(), j.at.y = f32(), j.at.z = f32(), j.share = f32();
      joint.push_back(j);
    }
    for (auto& j : joint) {
      std::string n = j.name;
      if (n.size() > 2 && n[n.size() - 2] == '_') n.back() = n.back() == 'l' ? 'r' : 'l';
      j.other = n == j.name ? -1 : find(n);
    }
    for (int i = 0; i < bones; ++i) {
      bone.push_back(u16());
      const auto& j = joint[size_t(bone.back())];
      along_dir.push_back(j.at - joint[size_t(j.parent)].at);
    }
    for (int i = 0; i < bones * bones; ++i) prior.push_back(f32());
    V3 lo, hi;
    lo.x = f32(), lo.y = f32(), lo.z = f32(), hi.x = f32(), hi.y = f32(), hi.z = f32();
    for (size_t i = 0; i < H; ++i) {
      const double x = u16() / 65535., y = u16() / 65535., z = u16() / 65535.;
      rest.push_back({lo.x + (hi.x - lo.x) * x, lo.y + (hi.y - lo.y) * y, lo.z + (hi.z - lo.z) * z});
    }
    block(mark, H), block(ids, H * 4), block(weights, H * 4), block(along, H * size_t(bones));
    block(body_step, size_t(body)), block(body_modes, size_t(body) * H * 3);
    face_at.resize(size_t(u16())), block(face_at, face_at.size());
    block(face_step, size_t(face)), block(face_modes, size_t(face) * face_at.size() * 3);
    hand_at.resize(size_t(u16())), block(hand_at, hand_at.size());
    block(hand_step, size_t(hand)), block(hand_modes, size_t(hand) * hand_at.size() * 3);
    for (int l = 0; l < 3; ++l)
      for (int i = 0; i < sheets[l]; ++i) {
        const uint32_t a = uint32_t(u16()), b = uint32_t(u16()), c = uint32_t(u16());
        tris[size_t(l)].push_back({a, b, c});
      }
    for (int i = 0; i < tapes_; ++i) {
      Tape t;
      t.name = std::string(reinterpret_cast<const char*>(p), strnlen(reinterpret_cast<const char*>(p), 8)), p += 8;
      const int n = u16();
      t.half = u16();
      for (int k = 0; k < n; ++k) {
        const int a = u16(), b = u16();
        t.at.push_back({a, b, f32()});
      }
      tapes.push_back(t);
    }
    face_slot.assign(H, -1), hand_slot.assign(H, -1);
    for (size_t i = 0; i < face_at.size(); ++i) face_slot[face_at[i]] = int(i);
    for (size_t i = 0; i < hand_at.size(); ++i) hand_slot[hand_at[i]] = int(i);

    head = find("head"), hand_joint = find("hand_l"), foot = find("foot_l");
    auto below = [&](int j, int top) {
      for (; j >= 0; j = joint[size_t(j)].parent)
        if (j == top) return true;
      return false;
    };
    const int upper = find("upperarm_l"), thigh = find("thigh_l");
    zone.resize(H);
    crown = chin = sole = crotch = heel = toe = nose = 0;
    double best_crotch = 9, best_chin = 9, best_toe = -9, best_heel = 9, best_nose = -9;
    for (size_t v = 0; v < H; ++v) {
      double arm = 0, leg = 0;
      for (int k = 0; k < 4; ++k) {
        const int j = ids[v * 4 + size_t(k)];
        const double w = weights[v * 4 + size_t(k)] / 255.;
        if (below(j, head)) zone[v][0] += w;
        if (below(j, hand_joint)) zone[v][1] += w;
        if (below(j, foot)) zone[v][2] += w;
        if (below(j, upper)) arm += w;
        if (below(j, thigh)) leg += w;
      }
      const V3& q = rest[v];
      const int i = int(v);
      if (q.y > rest[size_t(crown)].y) crown = i;
      if (q.y < rest[size_t(sole)].y) sole = i;
      if (middle(i) && zone[v][0] < .5 && q.y < best_crotch) best_crotch = q.y, crotch = i;
      if (middle(i) && zone[v][0] > .5 && q.z > best_nose) best_nose = q.z, nose = i;
      if (leg > .5 && zone[v][2] > .5 && q.z > best_toe) best_toe = q.z, toe = i;
      if (leg > .5 && zone[v][2] > .5 && q.z < best_heel) best_heel = q.z, heel = i;
    }
    // The chin: the lowest of the front of the face.
    for (size_t v = 0; v < H; ++v)
      if (middle(int(v)) && zone[v][0] > .5 && rest[v].z > .085 && rest[v].y < best_chin) best_chin = rest[v].y, chin = int(v);
  }
};
const Base& base() {
  static const Base b;
  return b;
}

// How the face moves: shifts of points of the left half, and the inside of the
// mouth, which is stored whole. Places are numbered left, right, inside.
struct FaceBase {
  std::vector<uint16_t> at;
  std::vector<V3> inner;
  struct Part {
    int first, count;
    std::vector<Tri> tris;
  };
  std::vector<Part> parts;
  std::vector<FaceMove> moves;
  std::vector<int> slot;  // of each vertex of the left half, -1 for most

  FaceBase() {
    const uint8_t* p = k_face_base + 4;
    auto get = [&](auto v) {
      std::memcpy(&v, p, sizeof v), p += sizeof v;
      return v;
    };
    auto u16 = [&] { return size_t(get(uint16_t{})); };
    const size_t units = u16(), pairs = u16(), n = u16(), in = u16(), sheets = u16();
    for (size_t i = 0; i < n; ++i) at.push_back(uint16_t(u16()));
    for (size_t i = 0; i < in; ++i) {
      V3 q;
      q.x = get(0.f), q.y = get(0.f), q.z = get(0.f);
      inner.push_back(q);
    }
    for (size_t i = 0; i < sheets; ++i) {
      Part s;
      s.first = int(u16()), s.count = int(u16());
      for (size_t k = u16(); k > 0; --k) {
        const uint32_t a = uint32_t(u16()), b = uint32_t(u16()), c = uint32_t(u16());
        s.tris.push_back({a, b, c});
      }
      parts.push_back(std::move(s));
    }
    const Base& b = base();
    for (size_t u = 0; u < units; ++u) {
      const std::string name(reinterpret_cast<const char*>(p), strnlen(reinterpret_cast<const char*>(p), 16));
      p += 16;
      const double step = get(0.f);
      std::vector<V3> d(n + in);
      for (V3& v : d) v.x = get(int8_t{}) * step, v.y = get(int8_t{}) * step, v.z = get(int8_t{}) * step;
      const bool arc = name == "lid_arc";
      for (size_t side = 0; side < (u < pairs || arc ? 2u : 1u); ++side) {
        const bool both = u >= pairs && !arc;
        std::vector<V3> all(n * 2 + in);
        for (size_t i = 0; i < n; ++i) {
          const bool mid = b.middle(at[i]);
          if (mid) all[i] = side ? mirror(d[i]) : d[i];
          else if (both) all[i] = d[i], all[n + i] = mirror(d[i]);
          else all[side * n + i] = side ? mirror(d[i]) : d[i];
        }
        for (size_t i = 0; i < in; ++i) all[2 * n + i] = d[n + i];
        const char* tail = side ? "_r" : "_l";
        if (arc) {
          for (FaceMove& m : moves)
            if (m.name == std::string("lid_close") + tail) m.arc = all;
        } else moves.push_back({both ? name : name + tail, all, {}});
      }
    }
    slot.assign(size_t(b.count[2]), -1);
    for (size_t i = 0; i < n; ++i) slot[at[i]] = int(i);
  }
};
const FaceBase& face_base() {
  static const FaceBase f;
  return f;
}

// The numbers that make a body.
struct Shape {
  std::vector<double> bones;  // change of each bone's length, as a share of it
  std::vector<double> body, face;
  double head_wide = 1, head_tall = 1, hand = 1, foot = 1;
  double eyes = 1, young = 0, nose = 1, mouth = 1, jaw = 1, chin = 1, cheek = 0;
};

// Bones between a joint and the root, for the left side.
bool leads(const Base& b, int bone, int joint) {
  for (int j = joint; j >= 0; j = b.joint[size_t(j)].parent)
    if (j == b.bone[size_t(bone)]) return true;
  return false;
}
V3 joint_at(const Base& b, const std::vector<double>& s, int joint) {
  V3 p = b.joint[size_t(joint)].at;
  for (int k = 0; k < b.bones; ++k)
    if (leads(b, k, joint)) p = p + b.along_dir[size_t(k)] * s[size_t(k)];
  return p;
}
V3 scaled_about(V3 p, V3 c, V3 k, double w) {
  return {p.x + (p.x - c.x) * (k.x - 1) * w, p.y + (p.y - c.y) * (k.y - 1) * w, p.z + (p.z - c.z) * (k.z - 1) * w};
}

struct Frames {
  V3 head, hand, foot;
};

V3 flesh(const Base& b, const Shape& s, int v) {
  const size_t i = size_t(v), H = size_t(b.count[2]);
  V3 p = b.rest[i];
  for (int k = 0; k < b.bones; ++k)
    if (const uint8_t a = b.along[size_t(k) * H + i]) p = p + b.along_dir[size_t(k)] * (s.bones[size_t(k)] * a / 255.);
  for (int m = 0; m < b.body; ++m) {
    const int8_t* q = &b.body_modes[(size_t(m) * H + i) * 3];
    const double k = s.body[size_t(m)] * double(b.body_step[size_t(m)]);
    p.x += q[0] * k, p.y += q[1] * k, p.z += q[2] * k;
  }
  if (b.face_slot[i] >= 0)
    for (int m = 0; m < b.face; ++m) {
      if (s.face[size_t(m)] == 0) continue;
      const int8_t* q = &b.face_modes[(size_t(m) * b.face_at.size() + size_t(b.face_slot[i])) * 3];
      const double k = s.face[size_t(m)] * double(b.face_step[size_t(m)]);
      p.x += q[0] * k, p.y += q[1] * k, p.z += q[2] * k;
    }
  return p;
}
// Then the sizes of the head, the hands and the feet, and the face of a child.
// `rest` is the place on the standard body.
V3 settle(const Base& b, const Shape& s, const Frames& at, V3 rest, bool ball, const std::array<double, 3>& z, V3 p) {
  if (z[0] > 0) {
    {
      // A small child: big eyes, a short nose and jaw under a full forehead. A
      // little of it softens a face, less than none hardens it.
      const V3 up = at.head - b.joint[size_t(b.head)].at;
      const V3 eye = b.joint[size_t(b.find("eye_l"))].at, tip = b.rest[size_t(b.nose)];
      const double y = s.young, front = std::clamp((rest.z - .01) / .06, 0.0, 1.0);
      const double low = std::clamp((eye.y - .012 - rest.y) / .07, 0.0, 1.2) * front;
      p.y += low * y * .014, p.x *= 1 - .07 * y * low, p.z -= y * low * .007;
      const V3 cheek{std::fabs(rest.x) - .043, rest.y - 1.560, rest.z - .088};
      const double full = (y * .0045 + s.cheek) * std::exp(-dot(cheek, cheek) / (.022 * .022));
      p.x += full * .7, p.z += full * .7;
      const double dn = len(rest - (tip - V3{0, 0, .008}));
      p = scaled_about(p, tip + up - V3{0, -.004, .026}, V3{1, 1, 1} * ((1 - .52 * y) * s.nose), std::exp(-std::pow(dn / .024, 4)));
      const V3 off = rest - eye;
      const double de = std::sqrt(off.x * off.x + off.y * off.y);
      p = scaled_about(p, eye + up, V3{1, 1, 1} * s.eyes, ball ? 1 : std::exp(-std::pow(de / .021, 4)) * front);
      if (!ball) {
        // The mouth, the jaw and the chin, each about its own place.
        const double lips = std::exp(-std::pow(len(rest - V3{0, 1.534, .140}) / .034, 4));
        p = scaled_about(p, V3{0, 1.534, .134} + up, {s.mouth, 1 + .5 * (s.mouth - 1), 1}, lips);
        const double wide = eased(std::clamp((1.585 - rest.y) / .055, 0.0, 1.0)) * std::clamp((rest.z + .06) / .06, 0.0, 1.0) * z[0];
        p.x *= 1 + (s.jaw - 1) * wide;
        p.y -= (s.chin - 1) * .024 * eased(std::clamp((1.526 - rest.y) / .034, 0.0, 1.0)) * front * z[0];
      }
    }
    p = scaled_about(p, at.head, {s.head_wide, s.head_tall, s.head_wide}, z[0]);
  }
  if (z[1] > 0) p = scaled_about(p, at.hand, V3{1, 1, 1} * s.hand, z[1]);
  if (z[2] > 0) p = scaled_about(p, at.foot, V3{1, 1, 1} * s.foot, z[2]);
  return p;
}
V3 vertex(const Base& b, const Shape& s, const Frames& at, int v) {
  const size_t i = size_t(v);
  return settle(b, s, at, b.rest[i], b.mark[i] & 1, b.zone[i], flesh(b, s, v));
}
Frames frames_of(const Base& b, const Shape& s) { return {joint_at(b, s.bones, b.head), joint_at(b, s.bones, b.hand_joint), joint_at(b, s.bones, b.foot)}; }

// The way round a flat set of points, as a tape lies, with its slope.
struct Flat {
  double x, y;
  int id;  // negative: mirrored
};
std::vector<Flat> hull(std::vector<Flat> p) {
  std::sort(p.begin(), p.end(), [](const Flat& a, const Flat& b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
  auto side = [](const Flat& o, const Flat& a, const Flat& b) { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
  std::vector<Flat> h(p.size() * 2);
  size_t k = 0;
  for (size_t i = 0; i < p.size(); ++i) {
    while (k >= 2 && side(h[k - 2], h[k - 1], p[i]) <= 0) --k;
    h[k++] = p[i];
  }
  for (size_t i = p.size() - 1, t = k + 1; i-- > 0;) {
    while (k >= t && side(h[k - 2], h[k - 1], p[i]) <= 0) --k;
    h[k++] = p[i];
  }
  h.resize(k ? k - 1 : 0);
  return h;
}

// What tapes and rules read, and how each reading moves with each number.
class Reader {
 public:
  Reader(const Base& b, const Shape& fixed) : b_(b), n_(size_t(b.bones + b.body)) {
    auto want = [&](int v) {
      if (!slot_.count(v)) slot_[v] = int(verts_.size()), verts_.push_back(v);
    };
    for (const Tape& t : b.tapes)
      for (const auto& a : t.at) want(a.a), want(a.b);
    for (int v : {b.crown, b.chin, b.sole, b.crotch, b.heel, b.toe}) want(v);
    joints_ = {b.find("upperarm_l"), b.find("forearm_l"), b.hand_joint, b.find("thigh_l"), b.find("shin_l"), b.foot};
    Shape s = fixed;
    s.bones.assign(size_t(b.bones), 0), s.body.assign(size_t(b.body), 0);
    at0_ = points(s);
    slope_.resize(n_);
    for (size_t k = 0; k < n_; ++k) {
      Shape t = s;
      if (k < size_t(b.bones))
        for (size_t i = 0; i < size_t(b.bones); ++i) t.bones[i] = b.prior[i * size_t(b.bones) + k];
      else t.body[k - size_t(b.bones)] = 1;
      slope_[k] = points(t);
      for (size_t i = 0; i < at0_.size(); ++i) slope_[k][i] = slope_[k][i] - at0_[i];
    }
  }
  size_t size() const { return n_; }

  void read(const std::vector<double>& x, std::array<double, kMeasures>& got, std::vector<std::vector<double>>* slope) const {
    std::vector<V3> p = at0_;
    for (size_t k = 0; k < n_; ++k)
      if (x[k] != 0)
        for (size_t i = 0; i < p.size(); ++i) p[i] = p[i] + slope_[k][i] * x[k];
    if (slope) slope->assign(kMeasures, std::vector<double>(n_, 0));
    auto rule = [&](Measure m, size_t a, size_t c, V3 dir, double k = 1) {  // (a - c) along dir
      got[size_t(m)] = dot(p[a] - p[c], dir) * k;
      if (slope)
        for (size_t i = 0; i < n_; ++i) (*slope)[size_t(m)][i] = dot(slope_[i][a] - slope_[i][c], dir) * k;
    };
    auto v = [&](int id) { return size_t(slot_.at(id)); };
    auto j = [&](int k) { return verts_.size() + size_t(k); };
    rule(kStature, v(b_.crown), v(b_.sole), {0, 1, 0});
    rule(kCrotch, v(b_.crotch), v(b_.sole), {0, 1, 0});
    rule(kFoot, v(b_.toe), v(b_.heel), {0, 0, 1}, 1.02);
    got[kShoulders] = p[j(0)].x * 2;
    if (slope)
      for (size_t i = 0; i < n_; ++i) (*slope)[kShoulders][i] = slope_[i][j(0)].x * 2;
    rule(kUpperArmLength, j(1), j(0), unit(p[j(1)] - p[j(0)]));
    rule(kForearmLength, j(2), j(1), unit(p[j(2)] - p[j(1)]));
    rule(kThighLength, j(4), j(3), unit(p[j(4)] - p[j(3)]));
    rule(kShinLength, j(5), j(4), unit(p[j(5)] - p[j(4)]));
    for (size_t t = 0; t < b_.tapes.size(); ++t) {
      const Tape& tape = b_.tapes[t];
      std::vector<V3> q;
      for (const auto& a : tape.at) q.push_back(p[v(a.a)] * (1 - a.t) + p[v(a.b)] * a.t);
      auto moved = [&](size_t i, size_t k) {
        const auto& a = tape.at[k];
        return slope_[i][v(a.a)] * (1 - a.t) + slope_[i][v(a.b)] * a.t;
      };
      // The plane of the tape.
      V3 n{}, c{};
      if (tape.half) {
        n = t == kHead ? V3{0, .985, -.17} : t == kNeck ? V3{0, .975, .21} : V3{0, 1, 0};
      } else {
        const int pair[][2] = {{3, 4}, {3, 4}, {4, 5}, {4, 5}, {0, 1}, {1, 2}, {1, 2}};
        const auto& e = pair[t - kThigh];
        n = unit(p[j(e[1])] - p[j(e[0])]);
      }
      const V3 ex = unit(tape.half ? V3{1, 0, 0} : cross(std::fabs(n.z) < .9 ? V3{0, 0, 1} : V3{1, 0, 0}, n)), ey = cross(n, ex);
      std::vector<Flat> flat;
      for (size_t k = 0; k < q.size(); ++k) {
        flat.push_back({dot(q[k], ex), dot(q[k], ey), int(k)});
        if (tape.half) flat.push_back({-dot(q[k], ex), dot(q[k], ey), -int(k) - 1});
      }
      const std::vector<Flat> h = hull(flat);
      double around = 0;
      std::vector<std::pair<double, double>> pull(q.size());
      for (size_t k = 0; k < h.size(); ++k) {
        const Flat &a = h[k], &c2 = h[(k + 1) % h.size()];
        const double dx = c2.x - a.x, dy = c2.y - a.y, l = std::max(1e-9, std::hypot(dx, dy));
        around += l;
        auto add = [&](const Flat& f, double s) {
          auto& g = pull[size_t(f.id < 0 ? -f.id - 1 : f.id)];
          g.first += s * dx / l * (f.id < 0 ? -1 : 1), g.second += s * dy / l;
        };
        add(c2, 1), add(a, -1);
      }
      (void)c;
      got[t] = around;
      if (slope)
        for (size_t k = 0; k < q.size(); ++k)
          if (pull[k].first != 0 || pull[k].second != 0) {
            const V3 g = ex * pull[k].first + ey * pull[k].second;
            for (size_t i = 0; i < n_; ++i) (*slope)[t][i] += dot(moved(i, k), g);
          }
      auto spread = [&](Measure m, auto value, double k) {
        size_t lo = 0, hi = 0;
        for (size_t i = 0; i < q.size(); ++i) {
          if (value(q[i]) < value(q[lo])) lo = i;
          if (value(q[i]) > value(q[hi])) hi = i;
        }
        const bool both = m != kHipWidth;
        got[size_t(m)] = (value(q[hi]) - (both ? value(q[lo]) : 0)) * k;
        if (slope)
          for (size_t i = 0; i < n_; ++i) (*slope)[size_t(m)][i] = (value(moved(i, hi)) - (both ? value(moved(i, lo)) : 0)) * k;
      };
      auto deep = [](V3 a) { return a.z; };
      if (t == kChest) spread(kChestDepth, deep, 1);
      if (t == kWaist) spread(kWaistDepth, deep, 1);
      if (t == kHip) spread(kHipDepth, deep, 1), spread(kHipWidth, [](V3 a) { return a.x; }, 2);
    }
  }

 private:
  std::vector<V3> points(const Shape& s) const {
    const Frames f = frames_of(b_, s);
    std::vector<V3> p;
    for (int v : verts_) p.push_back(vertex(b_, s, f, v));
    for (int j : joints_) p.push_back(joint_at(b_, s.bones, j));
    return p;
  }
  const Base& b_;
  size_t n_;
  std::map<int, int> slot_;
  std::vector<int> verts_, joints_;
  std::vector<V3> at0_;
  std::vector<std::vector<V3>> slope_;
};

// Solves a x = y for a symmetrical positive a.
void solve(std::vector<double>& a, std::vector<double>& y, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    for (size_t j = 0; j <= i; ++j) {
      double s = a[i * n + j];
      for (size_t k = 0; k < j; ++k) s -= a[i * n + k] * a[j * n + k];
      a[i * n + j] = i == j ? std::sqrt(std::max(s, 1e-12)) : s / a[j * n + j];
    }
  }
  for (size_t i = 0; i < n; ++i) {
    for (size_t k = 0; k < i; ++k) y[i] -= a[i * n + k] * y[k];
    y[i] /= a[i * n + i];
  }
  for (size_t i = n; i-- > 0;) {
    for (size_t k = i + 1; k < n; ++k) y[i] -= a[k * n + i] * y[k];
    y[i] /= a[i * n + i];
  }
}

constexpr double kReach = 3;  // standard deviations

Shape fit(const Base& b, const Figure& f, double& scale, std::array<double, kMeasures>& got) {
  Shape s;
  s.bones.assign(size_t(b.bones), 0), s.body.assign(size_t(b.body), 0), s.face.assign(size_t(b.face), 0);
  std::array<double, kMeasures> plain{};
  Reader(b, s).read(std::vector<double>(size_t(b.bones + b.body), 0), plain, nullptr);
  scale = f.want[kStature] / plain[kStature];
  s.head_wide = f.want[kHead] / (scale * plain[kHead]);
  s.head_tall = f.head_tall / (scale * (b.rest[size_t(b.crown)].y - b.rest[size_t(b.chin)].y));
  s.hand = f.hands.x, s.foot = std::clamp(f.want[kFoot] / (scale * plain[kFoot]), .7, 1.4);
  s.eyes = f.eyes, s.young = f.young, s.nose = f.nose, s.mouth = f.mouth, s.jaw = f.jaw, s.chin = f.chin, s.cheek = f.cheek;
  for (size_t i = 0; i < f.face.size() && i < s.face.size(); ++i) s.face[i] = f.face[i];

  const Reader r(b, s);
  const size_t n = r.size();
  std::vector<double> x(n, 0);
  std::vector<std::vector<double>> slope;
  for (int round = 0; round < 7; ++round) {
    r.read(x, got, &slope);
    std::vector<double> a(n * n, 0), y(n, 0);
    for (size_t i = 0; i < n; ++i) a[i * n + i] = 1;
    for (size_t m = 0; m < kMeasures; ++m) {
      if (f.slack[m] <= 0) continue;
      const double w = 1 / (f.slack[m] * f.slack[m]);
      double off = f.want[m] / scale - got[m];
      for (size_t i = 0; i < n; ++i) off += slope[m][i] * x[i];
      for (size_t i = 0; i < n; ++i) {
        y[i] += w * slope[m][i] * off;
        for (size_t j = 0; j <= i; ++j) a[i * n + j] += w * slope[m][i] * slope[m][j];
      }
    }
    // Numbers that go too far are held at the limit and the rest solved again.
    std::vector<double> held(n, 0);
    std::vector<bool> fixed(n, false);
    for (int again = 0; again < 6; ++again) {
      std::vector<double> c = a, z = y;
      for (size_t i = 0; i < n; ++i)
        if (fixed[i])
          for (size_t k = 0; k < n; ++k)
            if (!fixed[k]) z[k] -= (k >= i ? a[k * n + i] : a[i * n + k]) * held[i];
      for (size_t i = 0; i < n; ++i)
        if (fixed[i]) {
          for (size_t k = 0; k < n; ++k) c[i * n + k] = c[k * n + i] = 0;
          c[i * n + i] = 1, z[i] = held[i];
        }
      solve(c, z, n);
      bool more = false;
      for (size_t i = 0; i < n; ++i)
        if (!fixed[i] && std::fabs(z[i]) > kReach) fixed[i] = true, held[i] = z[i] > 0 ? kReach : -kReach, more = true;
      x = z;
      if (!more) break;
    }
  }
  r.read(x, got, nullptr);
  // The height is met exactly.
  scale *= f.want[kStature] / (got[kStature] * scale);
  for (double& g : got) g *= scale;
  for (int i = 0; i < b.bones; ++i)
    for (int k = 0; k <= i; ++k) s.bones[size_t(i)] += b.prior[size_t(i * b.bones + k)] * x[size_t(k)];
  for (int m = 0; m < b.body; ++m) s.body[size_t(m)] = x[size_t(b.bones + m)];
  return s;
}

int bone_named(const Base& b, const char* n) {
  for (int i = 0; i < b.bones; ++i)
    if (b.joint[size_t(b.bone[size_t(i)])].name == n) return i;
  return -1;
}

std::shared_ptr<const Human> make(const Figure& f, bool portrait) {
  const Base& b = base();
  auto out = std::make_shared<Human>();
  Human& h = *out;
  Shape s = fit(b, f, h.scale, h.got);
  const size_t H = size_t(b.count[2]);
  const char* limbs[4][2] = {{"forearm_l", "upperarm_l"}, {"hand_l", "forearm_l"}, {"shin_l", "thigh_l"}, {"foot_l", "shin_l"}};  // far end, joint it hangs from

  // Each side on its own, then set beside each other.
  std::vector<V3> joints(size_t(b.joints));
  std::array<std::vector<Point>, 2> half;
  const FaceBase& moving = face_base();
  const size_t K = moving.at.size();
  h.face.resize(K * 2 + moving.inner.size());
  std::vector<Point> inner(moving.inner.size());
  for (size_t side = 0; side < 2; ++side) {
    Shape t = s;
    for (size_t l = 0; l < 4; ++l) {
      double& k = t.bones[size_t(bone_named(b, limbs[l][0]))];
      k = (1 + k) * f.length[l][side] - 1;
    }
    t.hand *= f.hand[side], t.foot *= f.foot[side];
    const Frames at = frames_of(b, t);
    std::vector<V3> js(size_t(b.joints));
    for (int j = 0; j < b.joints; ++j) {
      js[size_t(j)] = joint_at(b, t.bones, j);
      auto under = [&](int top) {
        for (int k = b.joint[size_t(j)].parent; k >= 0; k = b.joint[size_t(k)].parent)
          if (k == top) return true;
        return false;
      };
      if (under(b.hand_joint)) js[size_t(j)] = scaled_about(js[size_t(j)], at.hand, V3{1, 1, 1} * t.hand, 1);
      if (under(b.foot)) js[size_t(j)] = scaled_about(js[size_t(j)], at.foot, V3{1, 1, 1} * t.foot, 1);
      if (under(b.head)) js[size_t(j)] = scaled_about(js[size_t(j)], at.head, {t.head_wide, t.head_tall, t.head_wide}, 1);
    }
    std::array<std::vector<bool>, 4> of;
    for (size_t l = 0; l < 4; ++l) {
      const int top = b.find(limbs[l][1]), far = b.find(limbs[l][0]);
      for (int j = 0; j < b.joints; ++j) of[l].push_back(j == top || (b.joint[size_t(j)].parent == top && j != far));
    }
    half[side].resize(H);
    for (size_t v = 0; v < H; ++v) {
      Point& p = half[side][v];
      p.p = vertex(b, t, at, int(v));
      p.rest = b.rest[v];
      for (size_t k = 0; k < 4; ++k) p.joint[k] = b.ids[v * 4 + k], p.weight[k] = float(b.weights[v * 4 + k] / 255.);
      for (size_t l = 0; l < 4; ++l) {
        if (f.bulk[l][side] == 1) continue;
        double w = 0;
        for (size_t k = 0; k < 4; ++k)
          if (of[l][p.joint[k]]) w += double(p.weight[k]);
        if (w <= 0) continue;
        const V3 a = js[size_t(b.find(limbs[l][1]))], d = unit(js[size_t(b.find(limbs[l][0]))] - a);
        const V3 foot = a + d * dot(p.p - a, d);
        p.p = p.p + (p.p - foot) * ((f.bulk[l][side] - 1) * w);
      }
      if (f.belly != 0) {
        const V3 c = p.rest - V3{0, 1.04, .13};
        const double w = std::exp(-std::pow(c.x * c.x / (.15 * .15) + c.y * c.y / (.15 * .15) + c.z * c.z / (.14 * .14), 1.5));  // a dome, not a cone
        p.p.z += f.belly * w, p.p.y -= f.belly * w * .25;
      }
      auto run = [&](const char* n) { return double(b.along[size_t(bone_named(b, n)) * H + v]) / 255; };
      p.arm = float(run("forearm_l") + run("hand_l")), p.leg = float(run("shin_l") + run("foot_l"));
      const int m = b.mark[v];
      p.eye = m & 1 ? 1 : 0, p.lip = m & 2 ? 1 : 0, p.ear = m & 8 ? 1 : 0;
      p.p = p.p * h.scale;
    }
    // What a small shift on the standard face comes to.
    auto slopes = [&](V3 rest, const std::array<double, 3>& z, V3 p) {
      constexpr double e = 1e-4;
      const V3 o = settle(b, t, at, rest, false, z, p), step[3] = {{e, 0, 0}, {0, e, 0}, {0, 0, e}};
      std::array<V3, 3> m;
      for (size_t a = 0; a < 3; ++a) m[a] = (settle(b, t, at, rest, false, z, p + step[a]) - o) * (h.scale / e);
      return m;
    };
    for (size_t i = 0; i < K; ++i) {
      const size_t v = moving.at[i];
      auto m = slopes(b.rest[v], b.zone[v], flesh(b, t, int(v)));
      if (side) m = {mirror(m[0]) * -1, mirror(m[1]), mirror(m[2])};
      h.face[side * K + i] = m;
      half[side][v].from[0] = uint16_t(b.middle(int(v)) ? i : side * K + i), half[side][v].share[0] = 1;
    }
    if (side == 0) {
      // The inside of the mouth goes with the lips where they meet.
      size_t lip = 0;
      const V3 meet{0, 1.534, .143};
      for (size_t v = 0; v < H; ++v)
        if (len(b.rest[v] - meet) < len(b.rest[lip] - meet)) lip = v;
      const V3 along = flesh(b, t, int(lip)) - b.rest[lip];
      for (size_t i = 0; i < inner.size(); ++i) {
        const V3 rest = moving.inner[i];
        const std::array<double, 3> z{1, 0, 0};
        Point& p = inner[i];
        p.p = settle(b, t, at, rest, false, z, rest + along) * h.scale, p.rest = rest;
        p.joint[0] = uint8_t(b.head), p.weight[0] = 1;
        p.from[0] = uint16_t(2 * K + i), p.share[0] = 1;
        h.face[2 * K + i] = slopes(rest, z, rest + along);
      }
    }
    for (int j = 0; j < b.joints; ++j) {
      const auto& J = b.joint[size_t(j)];
      if (J.other < 0 && side == 0) joints[size_t(j)] = js[size_t(j)] * h.scale;
      if (J.other >= 0 && J.name.back() == 'l') {
        const V3 p = js[size_t(j)] * h.scale;
        if (side == 0) joints[size_t(j)] = p;
        else joints[size_t(J.other)] = mirror(p);
      }
    }
    if (side == 1)
      for (Point& p : half[1]) {
        p.p = mirror(p.p), p.rest = mirror(p.rest);
        for (auto& j : p.joint)
          if (b.joint[j].other >= 0) j = uint8_t(b.joint[j].other);
      }
  }
  for (size_t v = 0; v < H; ++v)
    if (b.middle(int(v))) half[0][v].p.x = 0, half[0][v].rest.x = 0;

  // Standing: the feet under the hips and the back as bent as it is.
  auto id = [&](const char* n) { return size_t(b.find(n)); };
  std::vector<Q> bent(size_t(b.joints));
  std::vector<V3> stood(size_t(b.joints));
  const double thick = f.want[kThigh] / 6.2831853;
  for (int j = 0; j < b.joints; ++j) {
    const auto& J = b.joint[size_t(j)];
    Q q = J.parent >= 0 ? bent[size_t(J.parent)] : Q{};
    const std::string& n = J.name;
    if (n == "spine") q = pitch(-.10 * f.bow);
    if (n == "spine2") q = pitch(.18 * f.bow);
    if (n == "chest") q = pitch(.55 * f.bow);
    if (n == "neck") q = pitch(.95 * f.bow);
    if (n == "head") q = pitch(.10 * f.bow);
    for (size_t side = 0; side < 2; ++side) {
      const char* t = side ? "_r" : "_l";
      if (n == std::string("thigh") + t) {
        const V3 hip = joints[size_t(j)], ankle = joints[id(side ? "foot_r" : "foot_l")];
        const double want = std::max(std::fabs(hip.x) * .92, thick * .98 - std::fabs(hip.x) * .12);
        const double in = std::atan2(std::max(0.0, std::fabs(ankle.x) - want), hip.y - ankle.y);
        q = roll(side ? in : -in);
      }
      if (n == std::string("foot") + t) q = Q{};
    }
    bent[size_t(j)] = q;
    stood[size_t(j)] = J.parent < 0 ? joints[size_t(j)] : stood[size_t(J.parent)] + turn(bent[size_t(J.parent)], joints[size_t(j)] - joints[size_t(J.parent)]);
  }
	// Move the head frame and its children together before skinning so that the
	// scalp, hair collision shell and face turn about the same lowered pivot.
	if (portrait) {
		const size_t head = id("head");
		const double span = stood[head].y-stood[id("neck")].y;
		h.headDrop = std::min(.038*h.scale, .48*std::max(0.,span));
		for (int j=0; j<b.joints; ++j)
			for (int k=j; k>=0; k=b.joint[size_t(k)].parent)
				if (size_t(k)==head) {
					stood[size_t(j)].y -= h.headDrop;
					break;
				}
	}
  double ground = 1e9;
  for (auto* side : {&half[0], &half[1], &inner})
    for (Point& p : *side) {
      if (p.from[0] != kStill && (side != &half[1] || p.from[0] >= K))
        for (V3& m : h.face[p.from[0]]) {
          V3 q{};
          for (size_t k = 0; k < 4; ++k)
            if (p.weight[k] > 0) q = q + turn(bent[p.joint[k]], m) * double(p.weight[k]);
          m = q;
        }
      V3 q{};
      for (size_t k = 0; k < 4; ++k)
        if (p.weight[k] > 0) q = q + (stood[p.joint[k]] + turn(bent[p.joint[k]], p.p - joints[p.joint[k]])) * double(p.weight[k]);
      p.p = q;
      ground = std::min(ground, q.y);
    }
  for (auto* side : {&half[0], &half[1], &inner})
    for (Point& p : *side) p.p.y -= ground;
  for (size_t k = 0; k < moving.parts.size() && k < h.inner.size(); ++k) {
    const auto& part = moving.parts[k];
    h.inner[k].assign(inner.begin() + part.first, inner.begin() + part.first + part.count);
    for (Tri f : part.tris) {
      for (uint32_t& i : f) i -= uint32_t(part.first);
      h.inner_tris[k].push_back(f);
      const V3 c = cross(h.inner[k][f[1]].p - h.inner[k][f[0]].p, h.inner[k][f[2]].p - h.inner[k][f[0]].p);
      for (uint32_t i : f) h.inner[k][i].n = h.inner[k][i].n + c;
    }
    for (Point& p : h.inner[k]) p.n = unit(p.n);
  }
  for (V3& j : stood) j.y -= ground;

  // Levels: each takes the first vertices of the finest, left then right.
  for (size_t l = 0; l < 3; ++l) {
    const int n = b.count[2 - l];
    std::vector<uint32_t> right(size_t(n), 0);
    auto& P = h.points[l];
    P.assign(half[0].begin(), half[0].begin() + n);
    for (int v = 0; v < n; ++v)
      if (b.middle(v)) right[size_t(v)] = uint32_t(v);
      else right[size_t(v)] = uint32_t(P.size()), P.push_back(half[1][size_t(v)]);
    for (const Tri& t : b.tris[l]) {
      h.tris[l].push_back(t);
      h.tris[l].push_back({right[t[0]], right[t[2]], right[t[1]]});
    }
    for (Point& p : P) p.n = {};
    for (const Tri& t : h.tris[l]) {
      const V3 c = cross(P[t[1]].p - P[t[0]].p, P[t[2]].p - P[t[0]].p);
      for (uint32_t i : t) P[i].n = P[i].n + c;
    }
    for (Point& p : P) p.n = unit(p.n);
  }

  // The skeleton, and how it stands at ease: arms down, clear of the hips.
  for (int j = 0; j < b.joints; ++j) {
    const auto& J = b.joint[size_t(j)];
    Bone k;
    k.name = J.name, k.parent = J.parent, k.head = stood[size_t(j)];
    if (J.parent >= 0) k.stance = h.rig.bones[size_t(J.parent)].stance;
    h.rig.bones.push_back(k);
  }
  for (size_t side = 0; side < 2; ++side) {
    const double out_ = side ? -1 : 1;
    const std::string t = side ? "_r" : "_l";
    const size_t u = id(("upperarm" + t).c_str()), e = id(("forearm" + t).c_str()), w = id(("hand" + t).c_str());
    const V3 du = stood[e] - stood[u], de = stood[w] - stood[e];
    const double sx = std::fabs(stood[u].x), arm = h.got[kArm] / 6.283 * f.bulk[0][side];
    const double hips = h.got[kHipWidth] / 2 + .055 * h.scale, waist = h.got[kWaist] / 6.283 * 1.18 + arm + .012;
    const double a = std::max({.16, std::asin(std::clamp((hips - sx) / (len(du) + len(de)), -.5, .8)) + .06, std::asin(std::clamp((waist - sx) / len(du), -.5, .8))});
    const double c = std::max(.03, a - .16);
    const Q qu = between(du, {out_ * std::sin(a), -std::cos(a), -.03});
    const Q qe = between(turn(qu, de), {out_ * std::sin(c), -std::cos(c), .17}) * qu;
    auto& B = h.rig.bones;
    B[u].stance = qu, B[e].stance = qe;
    for (size_t j = 0; j < B.size(); ++j) {
      if (j == u || j == e || B[j].parent < 0) continue;
      bool under = false;
      for (int k = B[j].parent; k >= 0; k = B[size_t(k)].parent) under |= size_t(k) == u;
      if (!under) continue;
      B[j].stance = B[size_t(B[j].parent)].stance;
      if (j == w) {  // the thumb ahead, the palm to the thigh
        const V3 along = unit(turn(qe, de)), across = turn(qe, stood[id(("index1" + t).c_str())] - stood[id(("pinky1" + t).c_str())]);
        const V3 to{-out_ * .3, 0, 1}, a0 = unit(across - along * dot(across, along)), a1 = unit(to - along * dot(to, along));
        B[j].stance = axis_angle(along, std::atan2(dot(cross(a0, a1), along), dot(a0, a1))) * B[j].stance;
      }
      // Fingers a little curled.
      const std::string& n = B[j].name;
      const double curl = n.rfind("thumb", 0) == 0 ? .1 : n.rfind("index", 0) == 0 ? .2 : n.rfind("middle", 0) == 0 ? .26 : n.rfind("ring", 0) == 0 ? .3 : n.rfind("pinky", 0) == 0 ? .32 : 0;
      if (curl > 0) B[j].stance = roll(-out_ * curl) * B[j].stance;
    }
  }
  for (int j = 0; j < b.joints; ++j) {
    const auto& J = b.joint[size_t(j)];
    if (J.driver < 0) continue;
    Bone& k = h.rig.bones[size_t(j)];
    k.driver = J.driver, k.share = J.share;
    // Helpers lie along the limb they hang from.
    const std::string far = J.name.rfind("upperarm", 0) == 0 ? "forearm" : J.name.rfind("forearm", 0) == 0 ? "hand" : J.name.rfind("thigh", 0) == 0 ? "shin" : "foot";
    k.axis = unit(stood[id((far + J.name.substr(J.name.size() - 2)).c_str())] - k.head);
  }
  return out;
}

}  // namespace

const std::vector<FaceMove>& face_moves() { return face_base().moves; }

std::shared_ptr<const Human> human_of(const Design& d) {
  static std::mutex lock;
  static std::map<std::string, std::shared_ptr<const Human>> made;
  std::string key;
  for (const Param& p : d.catalogue->archetype(d.type).params) key += std::to_string(d.get(p.name)) + " ";
  {
    std::lock_guard<std::mutex> g(lock);
    auto it = made.find(key);
    if (it != made.end()) return it->second;
  }
  auto h = make(figure_of(d), d.get("sex") == 1 && d.get("female_base") >= .5);
  std::lock_guard<std::mutex> g(lock);
  if (made.size() > 256) made.clear();
  return made.emplace(key, h).first->second;
}

}  // namespace tessera::body
