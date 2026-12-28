// How a biped stands, walks, runs and sits: where the feet and the pelvis are
// at each moment of a loop. The solver finds the rest.
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>

#include "solver.hpp"
#include "tessera/body/motion.hpp"

namespace tessera::body {
namespace {

constexpr double kG = 9.81;
constexpr int kFrames = 32;
constexpr double kThumb = .2;  // how far the thumb of an idle hand stands out of its palm

double soft(double x) { return eased(x); }

struct Named {
  const char* name;
  bool run;
  double speed;  // against sqrt(g stature)
};
// Walks and runs that go by the plain name are those people take unasked.
const std::vector<Named>& table() {
  static const std::vector<Named> t{{"walk1", false, .12}, {"walk2", false, .21}, {"walk", false, .315}, {"walk4", false, .43},
                                    {"run1", true, .54}, {"run", true, .78}, {"run3", true, 1.12}};
  return t;
}

// Step length over cadence is the same at every walking speed; a run gets its
// speed from longer steps at much the same rate.
double stride_at(const Design& d, const Named& g) {
  const double H = stature_of(d), v = g.speed * std::sqrt(kG * H), slow = 1 - .3 * d.get("kyphosis");
  if (!g.run) return 2 * .733 * std::sqrt(g.speed) * H * slow;
  const double rate = (2.55 + .35 * g.speed) * std::sqrt(1.73 / H);  // steps a second
  return 2 * v / rate * slow;
}

struct Manner {
  bool run;
  double stride, stance;  // metres; share of the loop a foot is down
  double strike, leave;   // toes up as the heel comes down; heel up as the toes leave
  double flat, rise;      // shares of the stance: the sole is down, the heel comes up
  double lift, ahead;     // how high the ankle folds up; where the foot comes down
  double bob, sway, twist, list;
  double lean, swing, elbow;
  double crouch;          // bend of the knee as the body passes over the foot
};
Manner manner_of(const Design& d, const Named& g, double leg) {
  Manner m{};
  m.run = g.run, m.stride = stride_at(d, g);
  const double step = m.stride / 2, long_ = step / leg, old = d.get("kyphosis");
  const double k = clamp(long_ / .76, .4, 1.3);  // 1 at an easy walk
  const auto grid = [](double x) { return std::round(x * kFrames) / kFrames; };  // feet come and go on a frame
  if (!g.run) {
    m.stance = grid(.70 - .11 * clamp(k, 0, 1.2));
    m.strike = .36 * k, m.leave = 1.02 * std::min(1.1, .35 + .65 * k), m.flat = .15, m.rise = .56;
    m.lift = .025 * leg, m.ahead = .53 * step;
    m.bob = .27 * step * step / (8 * leg), m.sway = .022 * leg / .93, m.twist = .075 * k, m.list = .06 * k;
    m.lean = .03, m.swing = .30 * k, m.elbow = .22 + .1 * k, m.crouch = 0;
  } else {
    const double fast = clamp((g.speed - .54) / .58, 0, 1);
    m.stance = grid(.42 - .13 * fast);
    m.strike = .16, m.leave = 1.0, m.flat = .2, m.rise = .26;
    m.lift = (.10 + .20 * fast) * leg, m.ahead = .33 * m.stance * m.stride;
    m.bob = (.028 - .004 * fast) * leg / .93, m.sway = .008, m.twist = .10 + .06 * fast, m.list = .05;
    m.lean = .10 + .07 * fast, m.swing = .50 + .25 * fast, m.elbow = 1.45, m.crouch = .50 + .04 * fast;
  }
  m.swing *= 1 - .4 * old;
  return m;
}

// Round a loop, never below what is asked for.
std::vector<double> smooth(const std::vector<double>& v) {
  const int n = int(v.size()), reach = std::max(1, n / 10);
  std::vector<double> top(v.size()), out(v.size(), 0);
  for (int i = 0; i < n; ++i)
    for (int k = -reach; k <= reach; ++k) top[size_t(i)] = std::max(top[size_t(i)], v[size_t((i + k + n) % n)]);
  for (int i = 0; i < n; ++i) {
    double sum = 0;
    for (int k = -reach; k <= reach; ++k) sum += reach + 1 - std::abs(k), out[size_t(i)] += (reach + 1 - std::abs(k)) * top[size_t((i + k + n) % n)];
    out[size_t(i)] /= sum;
  }
  return out;
}

// Where a foot is over the ground: its ankle, how far the toes are up
// (radians, below 0 the heel) and how far the toes are bent up against it.
struct Tread {
  V3 ankle;
  double tilt = 0, toes = 0;
  bool down = false;
};

class Walk {
 public:
  Walk(const Mover& m, const Manner& how) : m_(m), how_(how) {}

  // While it bears: rolls over the heel, lies flat, rolls over the ball.
  Tread down(int side, double u) const {
    const Mover::Foot& f = m_.foot[side];
    Tread t;
    const V3 home = m_.home(m_.bone(side ? "foot_r" : "foot_l"));
    const V3 flat{home.x, home.y, how_.ahead};
    if (u < how_.flat) {
      t.tilt = how_.strike * (1 - soft(u / how_.flat));
      t.ankle = flat + f.heel - turn(pitch(-t.tilt), f.heel);
    } else if (u > how_.rise) {
      const double w = (u - how_.rise) / (1 - how_.rise);
      t.tilt = -how_.leave * (.35 * w + .65 * w * w), t.toes = -t.tilt;
      t.ankle = flat + f.ball - turn(pitch(-t.tilt), f.ball);
    } else t.ankle = flat;
    return t;
  }
  // At a phase of the loop counted from when it comes down; in the frame of
  // the body.
  Tread at(int side, double p) const {
    p -= std::floor(p);
    const double S = how_.stance;
    if (p < S) {
      Tread t = down(side, p / S);
      t.down = true;
      t.ankle.z -= how_.stride * p;
      return t;
    }
    const double w = (p - S) / (1 - S), h = 1e-3;
    const Tread a = down(side, 1), b = down(side, 0), a0 = down(side, 1 - h), b1 = down(side, h);
    const double k = (1 - S) / S;  // the speeds of the two ends, over the swing
    const V3 va = (a.ankle - a0.ankle) * (k / h), vb = (b1.ankle - b.ankle) * (k / h) + V3{0, 0, .45 * how_.stride * (1 - S)};  // it is still on its way as it comes down
    const V3 to = b.ankle + V3{0, 0, how_.stride};
    const double w2 = w * w, w3 = w2 * w;
    Tread t;
    t.ankle = a.ankle * (2 * w3 - 3 * w2 + 1) + va * (w3 - 2 * w2 + w) + to * (3 * w2 - 2 * w3) + vb * (w3 - w2);
    t.ankle.y += how_.lift * std::pow(std::sin(M_PI * std::pow(w, .82)), 1.5);
    const double up = how_.run ? .75 : .6;
    t.tilt = w < up ? -how_.leave * (1 + (how_.run ? .35 : .12) * std::sin(M_PI * std::min(1., w / .35))) * (1 - soft(w / up)) : 0;
    t.tilt += how_.strike * soft((w - .55) / .4);
    t.toes = how_.leave * (1 - soft(w / .3));
    t.ankle.z -= how_.stride * p;
    // Nothing drags.
    const Mover::Foot& f = m_.foot[side];
    const double least = .017 * m_.size() * std::pow(std::sin(M_PI * clamp(w, 0, 1)), .7);
    const Q q = pitch(-t.tilt), toe = q * pitch(-t.toes);
    const double low = std::min({t.ankle.y + turn(q, f.heel).y, t.ankle.y + turn(q, f.ball).y,
                                 t.ankle.y + turn(q, V3{f.ball.x, f.ball.y - f.tip.y, f.ball.z}).y + turn(toe, f.tip).y});
    if (low < least) t.ankle.y += least - low;
    return t;
  }

  // The body over the feet: all but the legs, before it is let down.
  Mover::Pose body(double p) const {
    Mover::Pose x = m_.standing();
    const auto set = [&](const std::string& name, double v) {
      if (const int k = m_.dof(name); k >= 0) x[size_t(k)] = clamp(v, m_.dofs()[size_t(k)].lo, m_.dofs()[size_t(k)].hi);
    };
    const double w = p * kTau, S = how_.stance;
    set("thumb_cmc_l.abduction", kThumb), set("thumb_cmc_r.abduction", kThumb);
    const double low = how_.run ? S / 2 : (S - .5) / 2;  // when the body is at its lowest
    set("pelvis.y", -how_.bob * std::cos(2 * (w - kTau * low)));
    set("pelvis.x", how_.sway * std::sin(w - kTau * (how_.run ? S / 2 - .25 : .06)));
    const double twist = how_.twist * std::cos(w), list = how_.list * std::sin(w + kTau * (how_.run ? .1 : .1));
    set("pelvis.rotation", twist), set("pelvis.lateral", list), set("pelvis.flexion", how_.lean * .6);
    // The shoulders turn the other way.
    set("lumbar.rotation", -twist * .5), set("waist.rotation", -twist * .7), set("thorax.rotation", -twist * .8);
    set("lumbar.lateral", -list * .6), set("waist.lateral", -list * .5);
    set("lumbar.flexion", how_.lean * .2), set("waist.flexion", how_.lean * .2);
    set("neck.rotation", twist * .4), set("head.rotation", twist * .6);
    set("neck.flexion", -how_.lean * .5), set("head.flexion", -how_.lean * .4);
    for (int side = 0; side < 2; ++side) {
      const std::string t = side ? "_r" : "_l";
      const double fore = -std::cos(w + (side ? M_PI : 0) - .15);  // the arm goes with the other leg
      set("shoulder" + t + ".flexion", (how_.run ? -.25 : .02) + how_.swing * fore);
      set("elbow" + t + ".flexion", how_.elbow + (how_.run ? .15 : .16) * (fore + 1));
      if (how_.run) set("shoulder" + t + ".rotation", .25 + .1 * fore), set("shoulder" + t + ".abduction", .33), hand(x, side);
    }
    return x;
  }

  // Lets the body down as far as the legs need to reach their feet.
  double drop() const {
    const V3 thigh = m_.home(m_.bone("shin_l")) - m_.home(m_.bone("thigh_l")), shin = m_.home(m_.bone("foot_l")) - m_.home(m_.bone("shin_l"));
    const double a = len(thigh), b = len(shin);
    const auto reach = [&](double knee) { return std::sqrt(a * a + b * b + 2 * a * b * std::cos(knee)); };
    double most = 0;
    for (int i = 0; i < kFrames; ++i) {
      const double p = double(i) / kFrames;
      const Placed q = m_.place(body(p));
      for (int side = 0; side < 2; ++side) {
        const double mine = p + (side ? .5 : 0), now = mine - std::floor(mine);
        const V3 hip = q.at[size_t(m_.bone(side ? "thigh_r" : "thigh_l"))], ankle = at(side, mine).ankle;
        double knee = now < how_.stance ? .09 : .03;
        if (how_.run && now < how_.stance) knee = std::max(.17, how_.crouch * std::sin(M_PI * now / how_.stance));
        const double level = std::hypot(hip.x - ankle.x, hip.z - ankle.z), far = reach(knee);
        most = std::max(most, hip.y - ankle.y - std::sqrt(std::max(0., far * far - level * level)));
      }
    }
    return most;
  }

  std::vector<Frame> frames() const {
    const double down_ = drop();
    std::vector<Mover::Pose> poses;
    Mover::Pose x;
    Mover::Ask ask;
    ask.clear = false;
    ask.free.assign(m_.dofs().size(), 0);
    for (size_t k = 0; k < m_.dofs().size(); ++k) {
      const std::string& n = m_.dofs()[k].name;
      for (const char* leg : {"hip", "knee", "ankle", "subtalar"})
        if (n.rfind(leg, 0) == 0) ask.free[k] = 1;
    }
    for (int i = 0; i < kFrames; ++i) {
      const double p = double(i) / kFrames;
      Mover::Pose keep = body(p);
      keep[size_t(m_.dof("pelvis.y"))] -= down_;
      ask.goals.clear();
      for (int side = 0; side < 2; ++side) {
        const std::string t = side ? "_r" : "_l";
        const Tread f = at(side, p + (side ? .5 : 0));
        Goal g;
        g.bone = m_.bone("foot" + t), g.to = f.ankle;
        ask.goals.push_back(g);
        g.kind = Goal::kTurn, g.turn = pitch(-f.tilt), g.weight = f.down ? 1 : .15;
        ask.goals.push_back(g);
        keep[size_t(m_.dof("toes" + t + ".flexion"))] = std::max(m_.dofs()[size_t(m_.dof("toes" + t + ".flexion"))].lo, -f.toes);
      }
      if (i == 0) {
        x = keep;
        for (const char* t : {"_l", "_r"}) x[size_t(m_.dof(std::string("hip") + t + ".flexion"))] = .3, x[size_t(m_.dof(std::string("knee") + t + ".flexion"))] = .4;
      }
      for (size_t k = 0; k < x.size(); ++k)
        if (!ask.free[k]) x[k] = keep[k];
      ask.rounds = i == 0 ? 30 : 6;
      m_.solve(x, keep, ask);
      poses.push_back(x);
    }
    // The arms keep to their swing and go out as far as the hips need. The
    // right one does what the left did half a loop before.
    std::vector<double> out(kFrames, 0);
    for (int i = 0; i < kFrames; i += 2) out[size_t(i)] = m_.spread(poses[size_t(i)], 0);
    for (int i = 1; i < kFrames; i += 2) out[size_t(i)] = std::max(out[size_t(i - 1)], out[size_t((i + 1) % kFrames)]);
    out = smooth(out);
    for (int i = 0; i < kFrames; ++i) {
      poses[size_t(i)][size_t(m_.dof("shoulder_l.abduction"))] += out[size_t(i)];
      poses[size_t(i)][size_t(m_.dof("shoulder_r.abduction"))] += out[size_t((i + kFrames / 2) % kFrames)];
    }
    std::vector<Frame> frames;
    for (const Mover::Pose& pose : poses) frames.push_back(m_.frame(pose));
    return frames;
  }

  void hand(Mover::Pose& x, int side) const {  // loosely shut
    const std::string t = side ? "_r" : "_l";
    for (const char* f : {"index", "middle", "ring", "little"})
      for (const char* j : {"_mcp", "_pip", "_dip"})
        if (const int k = m_.dof(f + std::string(j) + t + ".flexion"); k >= 0) x[size_t(k)] = std::string(j) == "_dip" ? .45 : .75;
  }

 private:
  const Mover& m_;
  Manner how_;
};

// Poses on the spot: feet where they stand.
std::vector<Frame> on_the_spot(const Mover& m, const std::string& clip, int frames) {
  std::vector<Mover::Pose> poses;
  Mover::Pose x = m.standing();
  const double s = m.size();
  const auto home = [&](const char* b) { return m.home(m.bone(b)); };
  for (int i = 0; i < frames; ++i) {
    const double ph = kTau * i / frames;
    Mover::Pose keep = m.standing();
    const auto set = [&](const std::string& name, double v) {
      if (const int k = m.dof(name); k >= 0) keep[size_t(k)] = clamp(v, m.dofs()[size_t(k)].lo, m.dofs()[size_t(k)].hi);
    };
    const auto add = [&](const std::string& name, double v) {
      if (const int k = m.dof(name); k >= 0) keep[size_t(k)] = clamp(keep[size_t(k)] + v, m.dofs()[size_t(k)].lo, m.dofs()[size_t(k)].hi);
    };
    set("thumb_cmc_l.abduction", kThumb), set("thumb_cmc_r.abduction", kThumb);
    Mover::Ask ask;
    ask.rounds = i ? 30 : 60;
    ask.free.assign(m.dofs().size(), 0);
    for (size_t k = 0; k < m.dofs().size(); ++k) {
      const std::string& n = m.dofs()[k].name;
      for (const char* leg : {"hip", "knee", "ankle", "subtalar"})
        if (n.rfind(leg, 0) == 0) ask.free[k] = 1;
      const bool busy = clip == "work" || clip == "sit" || (clip == "wave" && n.find("_r.") != std::string::npos);
      for (const char* arm : {"shoulder", "clavicle", "elbow", "forearm", "wrist"})
        if (n.rfind(arm, 0) == 0 && busy) ask.free[k] = 1;
    }
    double ahead[2] = {0, 0};
    const double breath = std::sin(ph * (clip == "work" ? 1 : 1));
    if (clip == "idle") {
      const double shift = std::sin(ph);
      set("pelvis.x", .022 * s * shift), set("pelvis.y", -.004 * s), set("pelvis.lateral", -.035 * shift);
      set("lumbar.lateral", .02 * shift), set("waist.lateral", .015 * shift);
      set("thorax.flexion", .02 * std::sin(4 * ph));
      set("head.rotation", -.2 * std::sin(ph + 1)), set("neck.rotation", -.15 * std::sin(ph + 1)), set("head.flexion", .05 * std::sin(2 * ph));
      for (const char* t : {"_l", "_r"}) add(std::string("shoulder") + t + ".abduction", .01 * std::sin(4 * ph));
    } else if (clip == "wave") {
      set("pelvis.y", -.003 * s);
      set("head.rotation", .1);
      // The upper arm out and a little ahead, the forearm up; it goes to and fro
      // about the upper arm, the palm to who is greeted.
      set("shoulder_r.flexion", .5), set("shoulder_r.abduction", 1.25);
      Goal g;
      g.kind = Goal::kFace, g.weight = .5;
      const V3 reach = home("hand_r") - home("forearm_r");
      g.bone = m.bone("forearm_r"), g.local = unit(reach), g.to = unit(V3{-.25 + .33 * std::sin(2 * ph), 1, .22});
      ask.goals.push_back(g);
      g.bone = m.bone("hand_r"), g.local = m.palm_out[1], g.to = {0, 0, 1};
      ask.goals.push_back(g);
    } else if (clip == "work") {
      const double c = std::sin(ph);
      set("pelvis.y", -.045 * s), set("pelvis.z", -.05 * s), set("pelvis.flexion", .28 + .08 * c);
      set("lumbar.flexion", .16 + .05 * c), set("waist.flexion", .10 + .04 * c), set("thorax.flexion", .08 + .03 * c);
      set("neck.flexion", .05), set("head.flexion", .05);
      for (int side = 0; side < 2; ++side) {
        const std::string t = side ? "_r" : "_l";
        Goal g;
        g.bone = m.bone("hand" + t), g.local = m.palm[side];
        g.to = V3{(side ? -.07 : .07) * s, (.86 - .22 * c) * s, (.46 + (side ? .06 : -.02)) * s};
        ask.goals.push_back(g);
      }
      ahead[0] = .09 * s, ahead[1] = -.07 * s;
    } else if (clip == "sit") {
      // On something knee high: thighs level, shins upright, the hands on the
      // thighs, the small of the back gone round.
      const double hip = home("shin_l").y + .012 * s;
      set("pelvis.y", hip - home("thigh_l").y);
      set("pelvis.flexion", -.18), set("lumbar.flexion", .2), set("waist.flexion", .08), set("thorax.flexion", .06 + .012 * breath);
      set("neck.flexion", -.06), set("head.flexion", -.06);
      const double thigh = len(home("shin_l") - home("thigh_l"));
      for (int side = 0; side < 2; ++side) {
        const std::string t = side ? "_r" : "_l";
        const double out_ = side ? -1 : 1;
        ahead[side] = home("thigh_l").z + thigh - home("shin_l").z - .01 * s;
        const V3 knee = home(("shin" + t).c_str());
        Goal g;
        g.bone = m.bone("hand" + t), g.local = m.palm[side];
        g.to = V3{knee.x, hip + m.thigh_thick + .012 * s, home("thigh_l").z + thigh * .66};
        ask.goals.push_back(g);
        g.kind = Goal::kFace, g.local = m.palm_out[side], g.to = {0, -1, 0}, g.weight = .6;
        ask.goals.push_back(g);
        g.local = unit(home(("middle1" + t).c_str()) - home(("hand" + t).c_str())), g.to = unit(V3{-out_ * .25, 0, 1}), g.weight = .3;
        ask.goals.push_back(g);
        set("shoulder" + t + ".flexion", .5), set("elbow" + t + ".flexion", 1.0);
      }
    }
    for (int side = 0; side < 2; ++side) {
      const std::string t = side ? "_r" : "_l";
      Goal g;
      g.bone = m.bone("foot" + t), g.to = home(("foot" + t).c_str()) + V3{0, 0, ahead[side]}, g.weight = 1.5;
      ask.goals.push_back(g);
      g.kind = Goal::kTurn, g.turn = Q{};
      ask.goals.push_back(g);
    }
    if (i == 0) {
      x = keep;
      if (clip == "sit")
        for (const char* t : {"_l", "_r"}) x[size_t(m.dof(std::string("hip") + t + ".flexion"))] = 1.4, x[size_t(m.dof(std::string("knee") + t + ".flexion"))] = 1.4;
      else
        for (const char* t : {"_l", "_r"}) x[size_t(m.dof(std::string("knee") + t + ".flexion"))] = .15;
    }
    for (size_t k = 0; k < x.size(); ++k)
      if (!ask.free[k]) x[k] = keep[k];
    // The pelvis is set, so that the legs have nothing to do with the arms:
    // first the feet, then the hands about legs that stay.
    const auto part = [&](bool leg) {
      Mover::Ask one = ask;
      one.clear = !leg;
      std::erase_if(one.goals, [&](const Goal& g) { return (m.human().rig.bones[size_t(g.bone)].name.rfind("foot", 0) == 0) != leg; });
      bool any = false;
      for (size_t k = 0; k < x.size(); ++k) {
        bool mine = false;
        for (const char* j : {"hip", "knee", "ankle", "subtalar"}) mine |= m.dofs()[k].name.rfind(j, 0) == 0;
        one.free[k] = ask.free[k] && mine == leg, any |= one.free[k] != 0;
      }
      if (any) m.solve(x, keep, one);
    };
    part(true), part(false);
    poses.push_back(x);
  }
  // Arms that hang go out as far as the hips need.
  for (int side = 0; side < 2; ++side) {
    if (clip == "work" || clip == "sit" || (clip == "wave" && side)) continue;
    std::vector<double> more;
    for (const Mover::Pose& p : poses) more.push_back(m.spread(p, side));
    more = smooth(more);
    for (size_t i = 0; i < poses.size(); ++i) poses[i][size_t(m.dof(side ? "shoulder_r.abduction" : "shoulder_l.abduction"))] += more[i];
  }
  std::vector<Frame> out;
  for (const Mover::Pose& p : poses) out.push_back(m.frame(p));
  return out;
}

// Out of the way: over the shoulder to a side or ahead, or a leap back. The
// body as a whole goes where its place goes; here are its turns about its own
// middle and how high that is, with its lowest part on the ground.
struct Dodge {
  const char* name;
  double seconds;
  V3 over;  // the way it rolls over, nought for a leap
};
constexpr int kDodge = 26;
const std::vector<Dodge>& dodges() {
  static const std::vector<Dodge> t{{"roll_left", .72, {1, 0, 0}}, {"roll_right", .72, {-1, 0, 0}}, {"roll_ahead", .72, {0, 0, 1}}, {"backstep", .6, {}}};
  return t;
}
std::vector<Frame> dodging(const Mover& m, const Dodge& how) {
  std::vector<Frame> out;
  const double s = m.size();
  const bool rolls = len(how.over) > 0;
  std::vector<V3> skin, normal;
  const auto middle = [&] {
    V3 c;
    for (const V3& p : skin) c = c + p * (1 / double(skin.size()));
    return c;
  };
  m.skin(m.place(m.standing()), skin, normal);
  const V3 stood = middle();
  for (int i = 0; i < kDodge; ++i) {
    const double p = double(i) / (kDodge - 1);
    Mover::Pose x = m.standing();
    const auto set = [&](const std::string& name, double v) {
      if (const int k = m.dof(name); k >= 0) x[size_t(k)] = clamp(x[size_t(k)] + v, m.dofs()[size_t(k)].lo, m.dofs()[size_t(k)].hi);
    };
    double turned = 0, up = 0;
    if (rolls) {
      const double tuck = soft(p / .2) * (1 - soft((p - .74) / .26)), side = how.over.x;
      turned = kTau * soft((p - .06) / .74);
      set("lumbar.flexion", .35 * tuck), set("waist.flexion", .3 * tuck), set("thorax.flexion", .25 * tuck), set("neck.flexion", .45 * tuck), set("head.flexion", .35 * tuck);
      for (int k = 0; k < 2; ++k) {
        const std::string t = k ? "_r" : "_l";
        // The leg on the side it goes to folds first; the other pushes.
        const double first = side == 0 ? 1 : (k == 0) == (side > 0) ? 1 : .86;
        set("hip" + t + ".flexion", 1.95 * tuck * first), set("knee" + t + ".flexion", 2.15 * tuck * first), set("ankle" + t + ".flexion", .15 * tuck);
        set("shoulder" + t + ".flexion", 1.0 * tuck), set("shoulder" + t + ".abduction", .25 * tuck), set("elbow" + t + ".flexion", 1.75 * tuck);
      }
    } else {
      // Down, off both feet with the trunk ahead of them, and caught by the knees.
      const double down = soft(p / .16) * (1 - soft((p - .18) / .14)), air = std::sin(M_PI * clamp((p - .2) / .42, 0, 1)), lands = soft((p - .56) / .1) * (1 - soft((p - .7) / .3)), low = std::max(down, lands);
      up = .13 * s * air;
      set("pelvis.flexion", .22 * low + .12 * air), set("lumbar.flexion", .14 * low), set("waist.flexion", .12 * low), set("neck.flexion", -.12 * low);
      for (int k = 0; k < 2; ++k) {
        const std::string t = k ? "_r" : "_l";
        set("hip" + t + ".flexion", .95 * low + (k ? .75 : .35) * air), set("knee" + t + ".flexion", 1.25 * low + (k ? .95 : .55) * air), set("ankle" + t + ".flexion", .42 * low - .35 * air);
        set("shoulder" + t + ".flexion", -.35 * down + .75 * air + .5 * lands), set("shoulder" + t + ".abduction", .5 * air + .3 * low), set("elbow" + t + ".flexion", .5 * low + .7 * air);
      }
    }
    m.skin(m.place(x), skin, normal);
    const V3 hub = m.place(x).at[0];
    const Q by = how.over.x != 0 ? roll(-turned * how.over.x) : pitch(turned * how.over.z);
    double least = 1e9;
    for (V3& q : skin) q = hub + turn(by, q - hub), least = std::min(least, q.y);
    const V3 c = middle();
    Frame f = m.frame(x);
    f.rot[0] = by * f.rot[0];
    // Its middle stays over its place.
    f.root = f.root + V3{(stood.x - c.x), up - least, (stood.z - c.z)};
    out.push_back(std::move(f));
  }
  return out;
}

}  // namespace

Going going_of(const Design& d, double speed) {
  if (d.type != "biped") throw Error("only a biped goes on two legs");
  Going o;
  if (speed < .1) return o;
  const double H = stature_of(d), v = speed / std::sqrt(kG * H);
  const bool run = v > .52;  // legs change over where v^2 / (g leg) is about a half
  double best = 1e9;
  for (const Named& g : table())
    if (g.run == run)
      if (const double off = std::fabs(std::log(g.speed / v)); off < best) best = off, o.clip = g.name, o.stride = stride_at(d, g);
  return o;
}

Soles soles_of(const Design& d, const std::string& clip) {
  if (d.type != "biped") throw Error("only a biped has soles");
  const auto m = mover_of(d);
  const Mover::Foot& f = m->foot[0];
  const V3 home = m->home(m->bone("foot_l"));
  const double back = f.heel.z, front = f.ball.z + f.tip.z;
  Soles o;
  o.length = front - back, o.width = .38 * o.length, o.apart = std::fabs(home.x), o.ahead = home.z + (back + front) / 2;
  for (const Named& g : table())
    if (clip == g.name) o.ahead += manner_of(d, g, m->leg()).ahead - home.z;
  return o;
}

std::vector<ClipSpec> moving_clips(const Design& d) {
  const double root = std::sqrt(kG * stature_of(d));
  std::vector<ClipSpec> out{{"idle", 4, 24}};
  for (const Named& g : table()) out.push_back({g.name, stride_at(d, g) / (g.speed * root), kFrames});
  out.push_back({"work", 1.6, 16}), out.push_back({"wave", 1.2, 16}), out.push_back({"sit", 4, 8});
  for (const Dodge& g : dodges()) out.push_back({g.name, g.seconds, kDodge});
  return out;
}

const std::vector<Frame>* moving_frames(const Design& d, const std::string& clip) {
  static std::mutex lock;
  static std::map<std::string, std::vector<Frame>> made;
  const auto m = mover_of(d);
  const std::string key = d.key() + "/" + clip;
  {
    std::lock_guard<std::mutex> g(lock);
    if (const auto it = made.find(key); it != made.end()) return &it->second;
  }
  std::vector<Frame> f;
  for (const Named& g : table())
    if (clip == g.name) f = Walk(*m, manner_of(d, g, m->leg())).frames();
  for (const Dodge& g : dodges())
    if (clip == g.name) f = dodging(*m, g);
  if (f.empty())
    for (const ClipSpec& c : moving_clips(d))
      if (c.name == clip) f = on_the_spot(*m, clip, c.frames);
  if (f.empty()) return nullptr;
  std::lock_guard<std::mutex> g(lock);
  return &made.emplace(key, std::move(f)).first->second;
}

}  // namespace tessera::body
