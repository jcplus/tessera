#include "solver.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

#include "tessera/body/joints.hpp"

namespace tessera::body {
namespace {

constexpr double kRad = 3.141592653589793 / 180;

// How the bones share the joints of the table. Bones that stand for several
// joints have the sum of their ranges. Axes are those of the left side, about
// which a positive angle is what the table calls positive.
struct Row {
  const char* bone;
  const char* joint;                  // the name a pose uses
  std::vector<const char*> of;        // joints of the table
  const char* axis;
  Dof::Kind kind;
  V3 about;
  double stiff;
};
const std::vector<Row>& rows() {
  const V3 X{1, 0, 0}, Y{0, 1, 0}, Z{0, 0, 1};
  static const std::vector<Row> t = [&] {
    std::vector<Row> r;
    const auto back = [&](const char* bone, const char* name, std::vector<const char*> of, double stiff) {
      r.push_back({bone, name, of, "flexion", Dof::kSwing, X, stiff});
      r.push_back({bone, name, of, "lateral", Dof::kSwing, Z, stiff});
      r.push_back({bone, name, of, "rotation", Dof::kSwing, Y * -1, stiff});
    };
    back("spine", "lumbar", {"l5_s1", "l4_l5", "l3_l4"}, 3);
    back("spine2", "waist", {"l2_l3", "l1_l2", "t12_l1", "t11_t12", "t10_t11"}, 3);
    back("chest", "thorax", {"t9_t10", "t8_t9", "t7_t8", "t6_t7", "t5_t6", "t4_t5", "t3_t4", "t2_t3", "t1_t2"}, 4);
    back("neck", "neck", {"c7_t1", "c6_c7", "c5_c6", "c4_c5", "c3_c4"}, 1);
    back("head", "head", {"c2_c3", "c1_c2", "c0_c1"}, 1);
    r.push_back({"clavicle", "clavicle", {"clavicle"}, "elevation", Dof::kSwing, Z, .5});
    r.push_back({"clavicle", "clavicle", {"clavicle"}, "retraction", Dof::kSwing, Y, .5});
    r.push_back({"upperarm", "shoulder", {"shoulder"}, "flexion", Dof::kSwing, X * -1, 1});
    r.push_back({"upperarm", "shoulder", {"shoulder"}, "abduction", Dof::kSwing, Z, 1});
    r.push_back({"upperarm", "shoulder", {"shoulder"}, "rotation", Dof::kTwist, Y * -1, .7});
    r.push_back({"forearm", "elbow", {"elbow"}, "flexion", Dof::kSwing, X * -1, .7});
    r.push_back({"hand", "forearm", {"forearm"}, "pronation", Dof::kTwist, Y * -1, .5});
    r.push_back({"hand", "wrist", {"wrist"}, "flexion", Dof::kSwing, Z * -1, .8});
    r.push_back({"hand", "wrist", {"wrist"}, "deviation", Dof::kSwing, X, 1});
    r.push_back({"thigh", "hip", {"hip"}, "flexion", Dof::kSwing, X * -1, 1});
    r.push_back({"thigh", "hip", {"hip"}, "abduction", Dof::kSwing, Z, 1.5});
    r.push_back({"thigh", "hip", {"hip"}, "rotation", Dof::kTwist, Y * -1, 1.5});
    r.push_back({"shin", "knee", {"knee"}, "flexion", Dof::kSwing, X, .3});
    r.push_back({"foot", "ankle", {"ankle"}, "flexion", Dof::kSwing, X, .5});
    r.push_back({"foot", "subtalar", {"subtalar"}, "inversion", Dof::kSwing, Z * -1, .5});
    r.push_back({"toe", "toes", {"hallux_mtp"}, "flexion", Dof::kSwing, X, .5});
    static const char* fingers[4][4] = {{"index", "index_mcp", "index_pip", "index_dip"}, {"middle", "middle_mcp", "middle_pip", "middle_dip"},
                                        {"ring", "ring_mcp", "ring_pip", "ring_dip"}, {"pinky", "little_mcp", "little_pip", "little_dip"}};
    static const char* bones[4][3] = {{"index1", "index2", "index3"}, {"middle1", "middle2", "middle3"}, {"ring1", "ring2", "ring3"}, {"pinky1", "pinky2", "pinky3"}};
    for (int f = 0; f < 4; ++f)
      for (int k = 0; k < 3; ++k) {
        r.push_back({bones[f][k], fingers[f][k + 1], {fingers[f][k + 1]}, "flexion", Dof::kSwing, Z * -1, 1});
        if (k == 0) r.push_back({bones[f][k], fingers[f][k + 1], {fingers[f][k + 1]}, "abduction", Dof::kSwing, X * (f == 0 ? -1 : 1), 1});
      }
    r.push_back({"thumb1", "thumb_cmc", {"thumb_cmc"}, "flexion", Dof::kSwing, X, 1});
    r.push_back({"thumb1", "thumb_cmc", {"thumb_cmc"}, "abduction", Dof::kSwing, Z * -1, 1});
    r.push_back({"thumb2", "thumb_mcp", {"thumb_mcp"}, "flexion", Dof::kSwing, X, 1});
    r.push_back({"thumb3", "thumb_ip", {"thumb_ip"}, "flexion", Dof::kSwing, X, 1});
    return r;
  }();
  return t;
}

bool range_of(const std::string& joint, const std::string& axis, double& lo, double& hi) {
  static const std::map<std::string, std::pair<double, double>> all = [] {
    std::map<std::string, std::pair<double, double>> m;
    for (const Json& j : joint_table("biped").get("joints").items())
      for (const Json& d : j.get("dof").items())
        if (d.get("range").is_array()) m[j.text("name", "") + "." + d.text("axis", "")] = {d.get("range")[0].number(), d.get("range")[1].number()};
    return m;
  }();
  const auto it = all.find(joint + "." + axis);
  if (it == all.end()) return false;
  lo += it->second.first * kRad, hi += it->second.second * kRad;
  return true;
}

bool sided(const std::string& bone) {
  for (const char* mid : {"spine", "spine2", "chest", "neck", "head"})
    if (bone == mid) return false;
  return true;
}

Q swing_of(V3 v) {
  const double a = len(v);
  return a < 1e-9 ? Q{} : axis_angle(v, a);
}

}  // namespace

int Mover::dof(const std::string& name) const {
  for (size_t i = 0; i < dofs_.size(); ++i)
    if (dofs_[i].name == name) return int(i);
  return -1;
}
int Mover::bone(const std::string& name) const { return human_->rig.find(name); }

int Mover::dof_of_joint(const std::string& name) const {
  if (const int k = dof(name); k >= 0) return k;
  const size_t dot = name.find('.');
  if (dot == std::string::npos) return -1;
  const std::string joint = name.substr(0, dot), axis = name.substr(dot);
  for (const Row& r : rows())
    for (const char* of : r.of)
      if (joint == of) return dof(r.joint + axis);
  return joint.rfind("hallux_mtp", 0) == 0 ? dof("toes" + joint.substr(10) + axis) : -1;
}

Mover::Mover(const Design& d) : human_(human_of(d)) {
  const auto& B = human_->rig.bones;
  const size_t n = B.size();
  size_ = stature_of(d) / 1.75;
  home_.resize(n), long_.assign(n, V3{0, -1, 0}), of_.resize(n);
  for (size_t j = 0; j < n; ++j) {
    const int p = B[j].parent;
    home_[j] = p < 0 ? B[j].head : home_[size_t(p)] + body::turn(B[size_t(p)].stance, B[j].head - B[size_t(p)].head);
  }
  under_.assign(n, std::vector<char>(n, 0));
  for (size_t j = 0; j < n; ++j)
    for (int k = int(j); k >= 0; k = B[size_t(k)].parent) under_[j][size_t(k)] = 1;
  const auto along = [&](const std::string& a, const std::string& b) {
    if (bone(a) >= 0 && bone(b) >= 0) long_[size_t(bone(a))] = unit(home_[size_t(bone(b))] - home_[size_t(bone(a))]);
  };
  for (const std::string t : {"_l", "_r"}) {
    along("upperarm" + t, "forearm" + t), along("forearm" + t, "hand" + t), along("thigh" + t, "shin" + t), along("shin" + t, "foot" + t);
    long_[size_t(bone("hand" + t))] = long_[size_t(bone("forearm" + t))];
  }
  leg_ = home_[size_t(bone("thigh_l"))].y;

  // The root, then the joints.
  for (int k = 0; k < 3; ++k) {
    static const char* names[] = {"pelvis.x", "pelvis.y", "pelvis.z"};
    Dof o;
    o.name = names[k], o.kind = Dof::kSlide, o.stiff = 30, o.axis = {k == 0 ? 1. : 0., k == 1 ? 1. : 0., k == 2 ? 1. : 0.}, o.lo = -3, o.hi = 3;
    dofs_.push_back(o);
  }
  static const std::pair<const char*, V3> turns[] = {{"pelvis.flexion", {1, 0, 0}}, {"pelvis.lateral", {0, 0, 1}}, {"pelvis.rotation", {0, -1, 0}}};
  for (const auto& [name, axis] : turns) {
    Dof o;
    o.name = name, o.axis = axis, o.lo = -3.1, o.hi = 3.1, o.stiff = 8;
    dofs_.push_back(o);
  }
  for (int side = 0; side < 2; ++side)
    for (const Row& r : rows()) {
      const bool two = sided(r.bone);
      if (side && !two) continue;
      const std::string t = two ? (side ? "_r" : "_l") : "";
      Dof o;
      o.bone = bone(r.bone + t);
      if (o.bone < 0) continue;
      o.kind = r.kind, o.stiff = r.stiff;
      o.name = r.joint + t + "." + r.axis;
      bool any = false;
      for (const char* j : r.of) any |= range_of(j + t, r.axis, o.lo, o.hi);
      if (!any) continue;
      const std::string joint = r.joint;
      // The arm turns with the shoulder blade, which has no bone here.
      if (joint == "shoulder" && std::string(r.axis) == "flexion") o.hi *= 1.4167;
      if (joint == "shoulder" && std::string(r.axis) == "abduction") o.hi *= 1.4762;
      // The other side is the mirror of this one: turns about X keep their
      // sense, the others change it.
      o.axis = side ? V3{r.about.x, -r.about.y, -r.about.z} : r.about;
      const double out = side ? -1 : 1;
      const V3 down = long_[size_t(o.bone)];
      if (r.kind == Dof::kTwist) o.axis = down * out;  // down the limb: inwards on the left
      if (joint == "elbow") {
        const V3 up = home_[size_t(bone("upperarm" + t))] - home_[size_t(o.bone)];
        o.axis = unit(V3{-1, 0, 0} - down * -down.x);
        o.rest = std::max(0., std::atan2(down.z, -down.y) - std::atan2(-up.z, up.y));
      }
      if (joint == "shoulder") {
        if (std::string(r.axis) == "flexion") o.rest = std::atan2(down.z, -down.y);
        if (std::string(r.axis) == "abduction") o.rest = std::atan2(out * down.x, -down.y);
      }
      if (joint == "wrist" && std::string(r.axis) == "flexion") o.axis = unit(o.axis - down * dot(o.axis, down));
      const std::string b = r.bone;
      if (std::string(r.axis) == "flexion" && B[size_t(o.bone)].name.size() > 3 && (b.rfind("index", 0) == 0 || b.rfind("middle", 0) == 0 || b.rfind("ring", 0) == 0 || b.rfind("pinky", 0) == 0))
        o.rest = 2 * std::acos(std::min(1., std::fabs((inverse(B[size_t(B[size_t(o.bone)].parent)].stance) * B[size_t(o.bone)].stance).w)));
      o.lo = std::min(o.lo, o.rest), o.hi = std::max(o.hi, o.rest);
      dofs_.push_back(o);
    }

  // The thumb bends towards the root of the little finger; the palm.
  for (int side = 0; side < 2; ++side) {
    const std::string t = side ? "_r" : "_l";
    const V3 hand = home_[size_t(bone("hand" + t))], index = home_[size_t(bone("index1" + t))], pinky = home_[size_t(bone("pinky1" + t))], middle = home_[size_t(bone("middle1" + t))];
    V3 out = unit(cross(index - hand, pinky - hand));
    if (out.x * (side ? 1 : -1) < 0) out = out * -1;
    palm_out[side] = out;
    double thick = 0;
    const int h = bone("hand" + t);
    for (const Point& p : human_->points[1]) {
      if (p.joint[0] != h || p.weight[0] < .5) continue;
      const V3 q = body::turn(B[size_t(h)].stance, p.p - B[size_t(h)].head) + hand, off = q - (hand * .45 + middle * .55);
      if (len(off - out * dot(off, out)) < .02 * size_) thick = std::max(thick, dot(off, out));
    }
    palm[side] = hand * .45 + middle * .55 + out * thick - hand;
    const V3 aim = pinky + out * .02 * size_;
    for (Dof& o : dofs_) {
      const std::string& name = B[size_t(o.bone)].name;
      if (name.substr(name.size() - 2) != t || o.kind != Dof::kSwing) continue;
      if (name.rfind("thumb", 0) != 0) {
        for (const char* f : {"index", "middle", "ring", "pinky"})
          if (name.rfind(f, 0) == 0 && o.name.find("flexion") != std::string::npos)
            o.axis = unit(cross(home_[size_t(bone(std::string(f) + "3" + t))] - home_[size_t(bone(std::string(f) + "1" + t))], out));
        continue;
      }
      const int next = o.name.rfind("thumb_cmc", 0) == 0 ? bone("thumb2" + t) : bone("thumb3" + t);
      const V3 from = home_[size_t(bone("thumb1" + t))], dir = o.name.rfind("thumb_ip", 0) == 0 ? home_[size_t(bone("thumb3" + t))] - home_[size_t(bone("thumb2" + t))] : home_[size_t(next)] - home_[size_t(o.bone)];
      if (o.name.find("abduction") != std::string::npos) o.axis = unit(cross(dir, out)), o.rest = clamp(std::asin(clamp(dot(unit(dir), out), -1, 1)), o.lo, o.hi);
      else o.axis = unit(cross(dir, aim - from));
    }
  }

  for (size_t i = 0; i < dofs_.size(); ++i) of_[size_t(dofs_[i].bone)].push_back(int(i)), stand_.push_back(dofs_[i].rest);
  for (const std::string t : {"_l", "_r"})
    for (const char* lift : {"flexion", "abduction"}) {
      const int leader = dof("shoulder" + t + "." + lift);
      // Of the whole lift of the arm, the share the collar bone takes.
      const double share = std::string(lift) == "flexion" ? .4167 / 1.4167 : .4762 / 1.4762;
      ties_.push_back({dof("clavicle" + t + ".elevation"), leader, .1538 * share});
      ties_.push_back({dof("clavicle" + t + ".retraction"), leader, .4103 * share});
    }

  // The soles as they are drawn.
  for (int side = 0; side < 2; ++side) {
    const std::string t = side ? "_r" : "_l";
    const V3 ankle = home_[size_t(bone("foot" + t))], ball = home_[size_t(bone("toe" + t))];
    double back = 1e9, front = -1e9;
    for (const Point& p : human_->points[1])
      if (p.leg > 1.9 && (p.p.x > 0) == (side == 0) && p.p.y < .03 * size_) back = std::min(back, p.p.z), front = std::max(front, p.p.z);
    foot[side] = {V3{0, -ankle.y, back + .012 * size_ - ankle.z}, V3{ball.x - ankle.x, -ankle.y, ball.z - ankle.z}, V3{0, -ball.y, front - .012 * size_ - ball.z}};
  }

  // Balls along the limbs as thick as the limbs are, and what they keep out of.
  const std::vector<Point>& P = human_->points[2];
  for (const Point& p : P) limb_.push_back(p.arm > .45 ? (p.p.x > 0 ? 1 : 2) : p.arm > .02 ? -1 : p.leg > .45 ? (p.p.x > 0 ? 3 : 4) : 0);
  struct Piece {
    const char *a, *b;
    int limb, count;
    double from, to;
  };
  static const Piece pieces[] = {{"upperarm", "forearm", 1, 3, .5, 1}, {"forearm", "hand", 1, 4, .25, 1}, {"hand", "middle1", 1, 2, .5, 1}, {"middle1", "middle3", 1, 2, .4, 1},
                                 {"thumb2", "thumb3", 1, 2, .3, 1.5}, {"index1", "index3", 1, 3, 0, 1.4}, {"pinky1", "pinky3", 1, 3, 0, 1.4},
                                 {"thigh", "shin", 3, 3, .5, 1}, {"shin", "foot", 3, 4, .25, 1}, {"foot", "toe", 3, 2, .3, 1}};
  const std::vector<Point>& fine = human_->points[1];
  std::vector<V3> stood;
  for (const Point& p : fine) {
    V3 q{};
    for (size_t k = 0; k < 4; ++k)
      if (p.weight[k] > 0) {
        size_t j = p.joint[k];
        if (B[j].driver >= 0 && B[j].parent >= 0) j = size_t(B[j].parent);
        q = q + (home_[j] + body::turn(B[j].stance, p.p - B[j].head)) * double(p.weight[k]);
      }
    stood.push_back(q);
  }
  for (int side = 0; side < 2; ++side)
    for (const Piece& c : pieces) {
      const std::string t = side ? "_r" : "_l";
      const int a = bone(c.a + t), b = bone(c.b + t);
      const V3 A = home_[size_t(a)], C = home_[size_t(b)];
      for (int k = 0; k < c.count; ++k) {
        const V3 at = A + (C - A) * (c.from + (c.to - c.from) * k / std::max(1, c.count - 1)), u = unit(C - A);
        double sum = 0;
        int count = 0;
        for (size_t i = 0; i < fine.size(); ++i) {
          const V3 off = stood[i] - at;
          if ((c.limb == 1 ? fine[i].arm > .3 : fine[i].leg > .3) && (fine[i].p.x > 0) == (side == 0) && std::fabs(dot(off, u)) < .02 * size_) sum += len(off - u * dot(off, u)), ++count;
        }
        if (!count) continue;
        Ball ball;
        ball.bone = a, ball.limb = c.limb + side, ball.local = at - A, ball.r = sum / count;
        const std::string part = c.a;
        if (part == "hand") ball.r = std::min(ball.r, .024 * size_);
        else if (part == "middle1" || part == "index1" || part == "pinky1" || part == "thumb2") ball.r = .014 * size_;  // a finger, and a little air
        balls_.push_back(ball);
      }
    }
  {  // the front of the thigh
    const V3 hip = home_[size_t(bone("thigh_l"))], knee = home_[size_t(bone("shin_l"))], at = hip + (knee - hip) * .7;
    double most = 0;
    for (size_t i = 0; i < fine.size(); ++i)
      if (fine[i].leg > .3 && fine[i].p.x > 0 && std::fabs(stood[i].y - at.y) < .03 * size_) most = std::max(most, stood[i].z - at.z);
    if (most > 0) thigh_thick = most;
  }
  std::vector<Hit> now;
  const Placed p = place(stand_);
  hits(p, now, true);
  for (const Hit& h : now) {
    // Skin meets skin at the armpit and between the thighs; a hand has no
    // business in the hip however the body was measured.
    const std::string& name = human_->rig.bones[size_t(balls_[size_t(h.ball)].bone)].name;
    if (name.rfind("upperarm", 0) != 0 && balls_[size_t(h.ball)].limb < 3) continue;
    double& s = balls_[size_t(h.ball)].slack[h.with];
    s = std::max(s, h.deep);
  }
}

Placed Mover::place(const Pose& x) const {
  const auto& B = human_->rig.bones;
  Placed p;
  p.rot.resize(B.size()), p.world.resize(B.size()), p.at.resize(B.size());
  for (size_t j = 0; j < B.size(); ++j) {
    V3 swing{}, slide{};
    double twist = 0;
    V3 about{0, 1, 0};
    for (int k : of_[j]) {
      const Dof& o = dofs_[size_t(k)];
      const double a = x[size_t(k)] - o.rest;
      if (o.kind == Dof::kSlide) slide = slide + o.axis * x[size_t(k)];
      else if (o.kind == Dof::kTwist) twist = a, about = o.axis;
      else swing = swing + o.axis * a;
    }
    p.rot[j] = swing_of(swing) * (twist != 0 ? axis_angle(about, twist) : Q{});
    const int up = B[j].parent;
    if (up < 0) p.world[j] = p.rot[j], p.at[j] = home_[j] + slide;
    else p.world[j] = p.world[size_t(up)] * p.rot[j], p.at[j] = p.at[size_t(up)] + body::turn(p.world[size_t(up)], home_[j] - home_[size_t(up)]);
  }
  return p;
}

Frame Mover::frame(const Pose& x) const {
  Placed p = place(x);
  Frame f;
  f.rot = std::move(p.rot), f.root = p.at[0] - home_[0];
  return f;
}

void Mover::skin(const Placed& p, std::vector<V3>& at, std::vector<V3>& out, int but) const {
  const auto& B = human_->rig.bones;
  const std::vector<Point>& P = human_->points[2];
  std::vector<Q> whole(B.size()), local(B.size());
  for (size_t j = 0; j < B.size(); ++j) {
    const int up = B[j].parent;
    if (B[j].driver < 0) {
      whole[j] = p.world[j] * B[j].stance;
      local[j] = up < 0 ? whole[j] : inverse(whole[size_t(up)]) * whole[j];
    }
  }
  for (size_t j = 0; j < B.size(); ++j)
    if (B[j].driver >= 0) whole[j] = whole[size_t(B[j].parent)] * twist_of(local[size_t(B[j].driver)], B[j].axis, B[j].share);
  at.resize(P.size()), out.resize(P.size());
  for (size_t i = 0; i < P.size(); ++i) {
    if (but && limb_[i] == but) continue;
    V3 q{}, n{};
    for (size_t k = 0; k < 4; ++k) {
      if (P[i].weight[k] <= 0) continue;
      const size_t j = P[i].joint[k];
      q = q + (p.at[j] + body::turn(whole[j], P[i].p - B[j].head)) * double(P[i].weight[k]);
      n = n + body::turn(whole[j], P[i].n) * double(P[i].weight[k]);
    }
    at[i] = q, out[i] = n;
  }
}

void Mover::hits(const Placed& p, std::vector<Hit>& found, bool measure, int only) const {
  static thread_local std::vector<V3> at, out;
  skin(p, at, out, only);
  found.clear();
  for (size_t b = 0; b < balls_.size(); ++b) {
    const Ball& ball = balls_[b];
    if (only && ball.limb != only) continue;
    const V3 c = point(p, ball.bone, ball.local);
    // The nearest places of the trunk, of the legs and of the arms: the skin
    // between them is taken from all of them, so that it has no corners.
    constexpr int kNear = 4;
    double best[3][kNear];
    int who[3][kNear];
    for (int g = 0; g < 3; ++g)
      for (int k = 0; k < kNear; ++k) best[g][k] = 1e9, who[g][k] = -1;
    for (size_t i = 0; i < at.size(); ++i) {
      const int limb = limb_[i];
      if (limb < 0 || limb == ball.limb || (ball.limb >= 3 && limb < 3)) continue;
      const int g = limb == 0 ? 0 : limb >= 3 ? 1 : 2;
      const V3 off = c - at[i];
      const double far = dot(off, off);
      if (far >= best[g][kNear - 1]) continue;
      int k = kNear - 1;
      for (; k > 0 && best[g][k - 1] > far; --k) best[g][k] = best[g][k - 1], who[g][k] = who[g][k - 1];
      best[g][k] = far, who[g][k] = int(i);
    }
    for (int g = 0; g < 3; ++g) {
      if (who[g][0] < 0 || best[g][0] > std::pow(ball.r + .09 * size_, 2)) continue;
      double sum = 0, off = 0;
      V3 n{};
      for (int k = 0; k < kNear; ++k) {
        if (who[g][k] < 0) continue;
        const V3 m = unit(out[size_t(who[g][k])]);
        const double w = 1 / (best[g][k] + 1e-5);
        sum += w, off += w * dot(c - at[size_t(who[g][k])], m), n = n + m * w;
      }
      const double deep = ball.r - off / sum - (measure ? 0 : ball.slack[g]);
      if (deep > (measure ? 0 : -.03 * size_)) found.push_back({int(b), who[g][0], unit(n), deep, g});
    }
  }
}

// The axis about which a small change of a degree of freedom turns what hangs
// from it.
V3 Mover::axis_in_world(const Placed& p, const Pose& x, int k) const {
  const Dof& o = dofs_[size_t(k)];
  const int up = human_->rig.bones[size_t(o.bone)].parent;
  const Q above = up < 0 ? Q{} : p.world[size_t(up)];
  if (o.kind == Dof::kSlide) return o.axis;
  V3 v{};
  for (int i : of_[size_t(o.bone)])
    if (dofs_[size_t(i)].kind == Dof::kSwing) v = v + dofs_[size_t(i)].axis * (x[size_t(i)] - dofs_[size_t(i)].rest);
  if (o.kind == Dof::kTwist) return body::turn(above * swing_of(v), o.axis);
  const double a = len(v);
  if (a < 1e-6) return body::turn(above, o.axis);
  const V3 u = v * (1 / a);
  const double s = std::sin(a) / a, c = (1 - std::cos(a)) / a;
  return body::turn(above, o.axis * s + u * ((1 - s) * dot(u, o.axis)) + cross(u, o.axis) * c);
}

double Mover::miss(const Placed& p, const Goal& g) const {
  if (g.kind == Goal::kAt) return len(point(p, g.bone, g.local) - g.to);
  if (g.kind == Goal::kFace) return std::acos(clamp(dot(unit(body::turn(p.world[size_t(g.bone)], g.local)), unit(g.to)), -1, 1));
  const Q q = p.world[size_t(g.bone)] * inverse(g.turn);
  return 2 * std::acos(std::min(1., std::fabs(q.w)));
}

double Mover::solve(Pose& x, const Pose& keep, const Ask& ask) const {
  std::vector<int> free;
  for (size_t i = 0; i < dofs_.size(); ++i) {
    const std::string& b = human_->rig.bones[size_t(dofs_[i].bone)].name;
    const bool digit = b.rfind("thumb", 0) == 0 || b.rfind("index", 0) == 0 || b.rfind("middle", 0) == 0 || b.rfind("ring", 0) == 0 || b.rfind("pinky", 0) == 0;
    if (ask.free.empty() ? dofs_[i].bone != 0 && !digit : ask.free[i] != 0) free.push_back(int(i));
  }
  const size_t n = free.size();
  std::vector<double> A, g, J(n), step;
  std::vector<char> stuck;
  std::vector<V3> axis(n);
  std::vector<Hit> found;
  // A limb that may not move is not for the rest to make way for.
  char idle[5] = {1, 1, 1, 1, 1};
  for (int k : free) {
    const std::string& name = dofs_[size_t(k)].name;
    const bool right = name.find("_r.") != std::string::npos;
    if (name.rfind("shoulder", 0) == 0) idle[1 + right] = 0;
    if (name.rfind("hip", 0) == 0) idle[3 + right] = 0;
  }
  double worst = 0, damp = .02, best = 1e300, best_miss = 1e9;
  Pose good = x;
  int still = 0;  // steps in a row that hardly helped
  std::vector<double> good_A, good_g;
  struct Contact {
    double deep;
    std::vector<double> J;
  };
  std::vector<Contact> contacts, good_contacts;
  for (int round = 0;; ++round) {
    const Placed p = place(x);
    double cost = 0;
    worst = 0;
    for (const Goal& q : ask.goals) worst = std::max(worst, miss(p, q));
    if (ask.clear) {
      hits(p, found, false);
      std::erase_if(found, [&](const Hit& h) { return idle[size_t(balls_[size_t(h.ball)].limb)]; });
    }
    double deepest = 0;
    for (const Hit& h : found) deepest = std::max(deepest, h.deep);
    contacts.clear();
    A.assign(n * n, 0), g.assign(n, 0);
    for (size_t k = 0; k < n; ++k) axis[k] = axis_in_world(p, x, free[k]);
    const auto row = [&](double off, double w) {  // J is d off / d x
      cost += w * w * off * off;
      for (size_t i = 0; i < n; ++i) {
        if (J[i] == 0) continue;
        g[i] -= w * w * J[i] * off;
        for (size_t j = 0; j <= i; ++j) A[i * n + j] += w * w * J[i] * J[j];
      }
    };
    const auto moves = [&](size_t k, int bone, V3 at) {  // of a place on a bone
      const Dof& o = dofs_[size_t(free[k])];
      if (!under_[size_t(bone)][size_t(o.bone)]) return V3{};
      return o.kind == Dof::kSlide ? axis[k] : cross(axis[k], at - p.at[size_t(o.bone)]);
    };
    const auto turns = [&](size_t k, int bone) {
      const Dof& o = dofs_[size_t(free[k])];
      return o.kind == Dof::kSlide || !under_[size_t(bone)][size_t(o.bone)] ? V3{} : axis[k];
    };
    const V3 E[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (const Goal& q : ask.goals) {
      if (q.kind == Goal::kAt) {
        const V3 at = point(p, q.bone, q.local);
        V3 off = at - q.to;
        if (const double far = len(off); far > .25 * size_) {  // no wild leaps
          off = off * (.25 * size_ / far);
          cost += std::pow(q.weight * 400, 2) * (far * far - dot(off, off));
        }
        for (V3 e : E) {
          for (size_t k = 0; k < n; ++k) J[k] = dot(moves(k, q.bone, at), e);
          row(dot(off, e), q.weight * 400);
        }
      } else if (q.kind == Goal::kTurn) {
        Q r = p.world[size_t(q.bone)] * inverse(q.turn);
        if (r.w < 0) r = {-r.x, -r.y, -r.z, -r.w};
        V3 off = V3{r.x, r.y, r.z} * 2;
        for (V3 e : E) {
          for (size_t k = 0; k < n; ++k) J[k] = dot(turns(k, q.bone), e);
          row(dot(off, e), q.weight * 60);
        }
      } else {
        const V3 now = unit(body::turn(p.world[size_t(q.bone)], q.local)), off = now - unit(q.to);
        for (V3 e : E) {
          for (size_t k = 0; k < n; ++k) J[k] = dot(cross(turns(k, q.bone), now), e);
          row(dot(off, e), q.weight * 40);
        }
      }
    }
    for (const Hit& h : found) {
      const Ball& b = balls_[size_t(h.ball)];
      const V3 c = point(p, b.bone, b.local);
      const Point& v = human_->points[2][size_t(h.place)];
      size_t lead = 0;
      for (size_t k = 1; k < 4; ++k)
        if (v.weight[k] > v.weight[lead]) lead = k;
      const V3 other = c - h.n * (b.r - h.deep);
      for (size_t k = 0; k < n; ++k) J[k] = -dot(moves(k, b.bone, c) - moves(k, v.joint[lead], other), h.n);
      contacts.push_back({h.deep + 2e-4, J});
      cost += 1e6 * std::pow(std::max(0., h.deep), 2);
    }
    if (ask.floor > -1e8)
      for (const Ball& b : balls_) {
        if (b.limb > 2) continue;
        const V3 c = point(p, b.bone, b.local);
        if (c.y - b.r >= ask.floor) continue;
        for (size_t k = 0; k < n; ++k) J[k] = -moves(k, b.bone, c).y;
        row(ask.floor - (c.y - b.r), 300);
      }
    for (const Tie& t : ties_) {
      std::fill(J.begin(), J.end(), 0);
      double want = keep[size_t(t.follower)];
      bool any = false;
      for (const Tie& u : ties_)
        if (u.follower == t.follower) want += u.ratio * std::max(0., x[size_t(u.leader)] - keep[size_t(u.leader)]);
      for (size_t k = 0; k < n; ++k)
        if (free[k] == t.follower) J[k] = 1, any = true;
      if (any) row(x[size_t(t.follower)] - want, 6);
    }
    for (size_t k = 0; k < n; ++k) {
      const Dof& o = dofs_[size_t(free[k])];
      const double w = o.stiff / std::max(.2, o.span());
      cost += std::pow(w * (x[size_t(free[k])] - keep[size_t(free[k])]), 2);
      A[k * n + k] += w * w;
      g[k] -= w * w * (x[size_t(free[k])] - keep[size_t(free[k])]);
    }
    // Only steps that make things better are kept; after one that does not, a
    // shorter one is tried from the same place.
    if (cost < best * (1 - 1e-9)) {
      still = round > 0 && best - cost < 1e-6 * best + 1e-7 ? still + 1 : 0;
      best = cost, best_miss = worst, good = x, good_A = A, good_g = g, good_contacts = contacts, damp = std::max(damp / 4, 1e-4);
      if (still > 2 || (worst < 2e-4 && deepest < 1e-3 && round >= 3)) break;
    } else {
      x = good, A = good_A, g = good_g, contacts = good_contacts, damp *= 5;
      if (damp > 1e5) break;
    }
    if (round >= ask.rounds) break;
    for (size_t k = 0; k < n; ++k) A[k * n + k] += damp * (1 + .01 * A[k * n + k]);
    std::vector<char> active(contacts.size(), 0);
    const auto press = [&](size_t c) {
      active[c] = 1;
      const std::vector<double>& q = contacts[c].J;
      for (size_t i = 0; i < n; ++i) {
        if (q[i] == 0) continue;
        g[i] -= 1e6 * q[i] * contacts[c].deep;
        for (size_t j = 0; j <= i; ++j) A[i * n + j] += 1e6 * q[i] * q[j];
      }
    };
    for (size_t c = 0; c < contacts.size(); ++c)
      if (contacts[c].deep > 0) press(c);
    // Solve; what the step would run into is taken in; what runs into the end of its range stays there and the rest
    // makes up for it.
    stuck.assign(n, 0);
    for (int again = 0; again < 6; ++again) {
      std::vector<double> L = A;
      step = g;
      for (size_t k = 0; k < n; ++k)
        if (stuck[k]) {
          const double by = (stuck[k] == 1 ? dofs_[size_t(free[k])].lo : dofs_[size_t(free[k])].hi) - x[size_t(free[k])];
          for (size_t i = 0; i < n; ++i)
            if (i != k && !stuck[i]) step[i] -= (i > k ? A[i * n + k] : A[k * n + i]) * by;
        }
      for (size_t k = 0; k < n; ++k)
        if (stuck[k]) {
          for (size_t j = 0; j < k; ++j) L[k * n + j] = 0;
          for (size_t i = k + 1; i < n; ++i) L[i * n + k] = 0;
          L[k * n + k] = 1, step[k] = (stuck[k] == 1 ? dofs_[size_t(free[k])].lo : dofs_[size_t(free[k])].hi) - x[size_t(free[k])];
        }
      for (size_t i = 0; i < n; ++i) {
        for (size_t j = 0; j <= i; ++j) {
          double s = L[i * n + j];
          for (size_t k = 0; k < j; ++k) s -= L[i * n + k] * L[j * n + k];
          L[i * n + j] = i == j ? std::sqrt(std::max(s, 1e-12)) : s / L[j * n + j];
        }
        for (size_t k = 0; k < i; ++k) step[i] -= L[i * n + k] * step[k];
        step[i] /= L[i * n + i];
      }
      for (size_t i = n; i-- > 0;) {
        for (size_t k = i + 1; k < n; ++k) step[i] -= L[k * n + i] * step[k];
        step[i] /= L[i * n + i];
      }
      bool more = false;
      for (size_t k = 0; k < n; ++k) {
        if (stuck[k]) continue;
        const Dof& o = dofs_[size_t(free[k])];
        const double to = x[size_t(free[k])] + step[k];
        if (to < o.lo - 1e-9) stuck[k] = 1, more = true;
        else if (to > o.hi + 1e-9) stuck[k] = 2, more = true;
      }
      for (size_t c = 0; c < contacts.size(); ++c) {
        if (active[c]) continue;
        double deep = contacts[c].deep;
        for (size_t k = 0; k < n; ++k) deep += contacts[c].J[k] * step[k];
        if (deep > 0) press(c), more = true;
      }
      if (!more) break;
    }
    double most = 0;
    for (double s : step) most = std::max(most, std::fabs(s));
    const double part = most > .6 ? .6 / most : 1;
    for (size_t k = 0; k < n; ++k) {
      const Dof& o = dofs_[size_t(free[k])];
      x[size_t(free[k])] = clamp(x[size_t(free[k])] + step[k] * part, o.lo, o.hi);
    }
  }
  x = good;
  return best_miss;
}

double Mover::inside(const Pose& x) const {
  std::vector<Hit> found;
  hits(place(x), found, false);
  double worst = 0;
  for (const Hit& h : found) worst = std::max(worst, h.deep);
  return worst;
}

double Mover::spread(const Pose& x, int side) const {
  const int k = dof(side ? "shoulder_r.abduction" : "shoulder_l.abduction");
  static thread_local std::vector<Hit> found;
  Pose y = x;
  const V3 shoulder = home_[size_t(dofs_[size_t(k)].bone)];
  double more = 0;
  for (int round = 0; round < 6; ++round) {
    y[size_t(k)] = x[size_t(k)] + more;
    const Placed p = place(y);
    hits(p, found, false, 1 + side);
    double need = 0;
    for (const Hit& h : found) {
      const Ball& b = balls_[size_t(h.ball)];
      if (h.deep < .001) continue;
      const double arm = len(home_[size_t(b.bone)] + b.local - shoulder);
      if (arm > .2 * size_) need = std::max(need, h.deep / arm);
    }
    if (need == 0) break;
    more = std::min(more + need * 1.1, .7);
  }
  return more;
}

int Mover::close(Pose& x, int side, double grip, const Bar* bar) const {
  const std::string t = side ? "_r" : "_l";
  const auto& B = human_->rig.bones;
  static const char* names[4] = {"index", "middle", "ring", "little"};
  static const char* bones[4] = {"index", "middle", "ring", "pinky"};
  const int hand = bone("hand" + t);
  // The skin of the palm, on the hand as it stands.
  std::vector<std::pair<V3, V3>> flat;
  for (const Point& p : human_->points[0])
    if (p.joint[0] == hand && p.weight[0] > .6) {
      const V3 n = body::turn(B[size_t(hand)].stance, p.n);
      // Short of the roots of the fingers: a finger always touches there.
      const V3 q = body::turn(B[size_t(hand)].stance, p.p - B[size_t(hand)].head), root = home_[size_t(bone("middle1" + t))] - home_[size_t(hand)];
      if (dot(n, palm_out[side]) > .3 && dot(q, root) < .8 * dot(root, root)) flat.push_back({home_[size_t(hand)] + q, n});
    }
  const double thick[3] = {.0095 * size_, .0085 * size_, .0075 * size_};
  const auto ends = [&](const Placed& p, int f, int k, V3& a, V3& b) {
    const int me = bone(bones[f] + std::to_string(k + 1) + t);
    a = p.at[size_t(me)];
    if (k < 2) b = p.at[size_t(bone(bones[f] + std::to_string(k + 2) + t))];
    else {
      const V3 along = home_[size_t(me)] - home_[size_t(bone(bones[f] + std::to_string(2) + t))];
      b = a + body::turn(p.world[size_t(me)], along) * .8;
    }
  };
  const auto touches = [&](const Placed& p, V3 c, double r) {
    const V3 local = home_[size_t(hand)] + body::turn(inverse(p.world[size_t(hand)]), c - p.at[size_t(hand)]);
    if (bar) {
      const V3 a = home_[size_t(hand)] + bar->a, d = bar->b - bar->a;
      const double u = clamp(dot(local - a, d) / std::max(1e-9, dot(d, d)), 0, 1);
      if (len(local - a - d * u) < r + bar->r) return true;
    }
    double best = 1e9, off = 1;
    for (const auto& [q, n] : flat)
      if (const double far = len(local - q); far < best) best = far, off = dot(local - q, n);
    return best < .03 * size_ && off < r;
  };
  int touching = 0;
  const double want = clamp(grip, 0, 1);
  for (int f = 0; f < 4; ++f) {
    int at[3];
    double top[3];
    for (int k = 0; k < 3; ++k) {
      at[k] = dof(std::string(names[f]) + (k == 0 ? "_mcp" : k == 1 ? "_pip" : "_dip") + t + ".flexion");
      top[k] = dofs_[size_t(at[k])].hi;
    }
    top[2] = std::min(top[2], .65 * top[1]);
    for (int k = 0; k < 3; ++k) x[size_t(at[k])] = std::max(0., std::min(x[size_t(at[k])], 0.));
    bool held[3] = {false, false, false}, any = false;
    constexpr int kSteps = 60;
    for (int s = 1; s <= kSteps; ++s)
      for (int k = 0; k < 3; ++k) {
        if (held[k]) continue;
        const double before = x[size_t(at[k])];
        x[size_t(at[k])] = top[k] * want * s / kSteps;
        const Placed p = place(x);
        for (int m = k; m < 3; ++m) {
          V3 a, b;
          ends(p, f, m, a, b);
          bool hit = false;
          for (double u : {.35, .7, 1.}) hit |= !(m == 0 && (!bar || u < .5)) && touches(p, a + (b - a) * u, thick[m]);
          if (!hit) continue;
          // What touches holds the joints behind it; those beyond go on.
          x[size_t(at[k])] = before, any = true;
          for (int h = 0; h <= std::min(m, k); ++h) held[h] = true;
          break;
        }
      }
    touching += any;
  }
  // The thumb: out of the way for an open hand; over the fingers, or round the
  // other side of the bar, as the hand closes.
  Ask ask;
  ask.free.assign(dofs_.size(), 0), ask.clear = false, ask.rounds = 60;
  Pose keep = x;
  for (const char* j : {"thumb_cmc", "thumb_mcp", "thumb_ip"})
    for (const char* a : {".flexion", ".abduction"})
      if (const int k = dof(j + t + a); k >= 0) ask.free[size_t(k)] = 1, x[size_t(k)] = keep[size_t(k)] = stand_[size_t(k)];
  const double shut = eased((want - .35) / .5);
  if (shut <= 0) return touching;
  const Placed p = place(x);
  const int tip = bone("thumb3" + t);
  const V3 along = home_[size_t(tip)] - home_[size_t(bone("thumb2" + t))];
  Goal g;
  g.bone = tip, g.local = along * .6, g.weight = 1;
  if (bar) {
    // Where the bar passes the thumb, on the side away from the fingers.
    const V3 a = point(p, hand, bar->a), b = point(p, hand, bar->b), d = b - a, from = p.at[size_t(bone("thumb2" + t))];
    const double u = clamp(dot(from - a, d) / std::max(1e-9, dot(d, d)), 0, 1);
    const V3 near = a + d * u, out = body::turn(p.world[size_t(hand)], palm_out[side]);
    V3 way = from - near + out * (bar->r + .02 * size_) * 1.2;
    way = unit(way - d * (dot(way, d) / std::max(1e-9, dot(d, d))));
    g.to = near + way * (bar->r + thick[1] * 1.1);
  } else {
    // On the back of the middle joints of the index and middle finger.
    const V3 a = p.at[size_t(bone("index2" + t))], b = p.at[size_t(bone("index3" + t))], c = p.at[size_t(bone("middle2" + t))], e = p.at[size_t(bone("middle3" + t))];
    const V3 mid = (a + b) * .25 + (c + e) * .25, knuckles = (a + c) * .5, palm_at = point(p, hand, palm[side]);
    V3 away = mid - palm_at;
    const V3 lie = unit((b + e) * .5 - knuckles);
    away = unit(away - lie * dot(away, lie));
    g.to = mid + away * (thick[1] + .0095 * size_);
  }
  ask.goals = {g};
  solve(x, keep, ask);
  for (size_t k = 0; k < x.size(); ++k)
    if (ask.free[k]) x[k] = keep[k] + (x[k] - keep[k]) * shut;
  return touching;
}

std::shared_ptr<const Mover> mover_of(const Design& d) {
  static std::mutex lock;
  static std::map<std::string, std::shared_ptr<const Mover>> made;
  const std::string key = d.key();
  {
    std::lock_guard<std::mutex> g(lock);
    if (const auto it = made.find(key); it != made.end()) return it->second;
  }
  auto m = std::make_shared<const Mover>(d);
  std::lock_guard<std::mutex> g(lock);
  if (made.size() > 128) made.clear();
  return made.emplace(key, m).first->second;
}

}  // namespace tessera::body
