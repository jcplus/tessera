// How a horse goes. The trunk and the folding of the legs come from recorded
// strides; where the hooves are is worked out: a hoof that is down keeps its
// place on the ground while the body passes over it, and the leg is solved for
// it, so that no gait slides at any size, length of stride or build.
#include <algorithm>
#include <cmath>

#include "equine.hpp"
#include "tessera/kernel/math.hpp"

namespace tessera::body {

namespace {

constexpr double kG = 9.81;
double soft(double x) { return x = clamp(x, 0, 1), x * x * (3 - 2 * x); }

// When each hoof is down in the recorded stride, as shares of it: left hind,
// right hind, left fore, right fore.
constexpr double kDown[4][2] = {{.23, .57}, {.12, .37}, {.66, .97}, {.43, .68}};

struct Manner {
  double stride, stance;  // metres; share of the loop
  double strike[4];
  double fold = 1;        // how much of the recorded folding of the legs
  double trunk = 1;       // and of the turns of the trunk
  double lift_fore = 0, lift_hind = 0;  // metres the fetlocks rise
  double reach = 0;       // radians the neck is stretched out
  double poke = 0;        // and the nose put forward
  bool canter = true;     // else the trunk only sways
};

struct Leg {
  int joint[4];  // the chain above the fetlock, from the trunk down
  int links;
  int pastern, hoof;
};

struct Body {
  const Rig& rig;
  const Horse& h;
  double H;
  Leg leg[4];
  std::vector<Q> world;
  std::vector<V3> at;

  Body(const Design& d, const Rig& r) : rig(r), h(*horse_of(d)), H(d.get("height")) {
    const char* const side[2] = {"_l", "_r"};
    for (int f = 0; f < 4; ++f) {
      const std::string s = side[f % 2];
      Leg& l = leg[f];
      auto j = [&](const char* n) { return r.find(n + s); };
      if (f < 2) l = {{j("thigh"), j("gaskin"), j("cannonh"), -1}, 3, j("pasternh"), j("hoofh")};
      else l = {{j("scapula"), j("upperarm"), j("forearm"), j("cannonf")}, 4, j("pasternf"), j("hooff")};
    }
  }
  V3 rest(int j) const { return rig.bones[size_t(j)].head; }
  void place(const Frame& f) {
    const size_t n = rig.bones.size();
    world.resize(n), at.resize(n);
    for (size_t i = 0; i < n; ++i) {
      const int p = rig.bones[i].parent;
      if (p < 0) world[i] = f.rot[i], at[i] = rig.bones[i].head + f.root;
      else world[i] = world[size_t(p)] * f.rot[i], at[i] = at[size_t(p)] + turn(world[size_t(p)], rig.bones[i].head - rig.bones[size_t(p)].head);
    }
  }

  // Turns the chain so that the fetlock comes to `goal`, with the least change;
  // then sets pastern and hoof to their pitches against the ground. `swing`
  // carries them along with the cannon. Returns how far off it stays.
  double solve(Frame& f, int which, V3 goal, double swing, double pastern, double hoof) {
    const Leg& l = leg[which];
    const V3 x{1, 0, 0};
    place(f);
    Q w[4];
    V3 p[5];
    const Q above = world[size_t(rig.bones[size_t(l.joint[0])].parent)];
    const V3 hang = at[size_t(l.joint[0])];
    for (int i = 0; i < l.links; ++i) w[i] = world[size_t(l.joint[i])];
    auto lay = [&] {
      p[0] = hang;
      for (int i = 0; i < l.links; ++i) p[i + 1] = p[i] + turn(w[i], rest(i + 1 < l.links ? l.joint[i + 1] : l.pastern) - rest(l.joint[i]));
    };
    // The shoulder blade gives little; the leg swings in from the joint below.
    const double ease[4] = {which < 2 ? 1. : .3, 1, 1, 1};
    const int side_joint = which < 2 ? 0 : 1;
    double off = 0;
    for (int round = 0; round < 40; ++round) {
      lay();
      const V3 e = goal - p[l.links];
      off = len(e);
      if (off < 2e-4 * H) break;
      V3 col[5];
      double A[3][3] = {}, damp = 2e-5 * H * H + .02 * std::min(off, .1) * H * H * .01;
      for (int i = 0; i <= l.links; ++i) {
        col[i] = i < l.links ? cross(x, p[l.links] - p[i]) * std::sqrt(ease[i]) : cross(V3{0, 0, 1}, p[l.links] - p[side_joint]);
        const double c[3] = {col[i].x, col[i].y, col[i].z};
        for (int a = 0; a < 3; ++a)
          for (int b = 0; b < 3; ++b) A[a][b] += c[a] * c[b];
      }
      for (int a = 0; a < 3; ++a) A[a][a] += damp;
      const V3 r0{A[0][0], A[0][1], A[0][2]}, r1{A[1][0], A[1][1], A[1][2]}, r2{A[2][0], A[2][1], A[2][2]};
      const double det = dot(r0, cross(r1, r2));
      const V3 y = (cross(r1, r2) * e.x + cross(r2, r0) * e.y + cross(r0, r1) * e.z) * (1 / det);
      for (int i = 0; i < l.links; ++i) {
        const double a = clamp(dot(col[i], y) * std::sqrt(ease[i]), -.3, .3);
        for (int k = i; k < l.links; ++k) w[k] = pitch(a) * w[k];
      }
      const double a = clamp(dot(col[l.links], y), -.3, .3);
      for (int k = side_joint; k < l.links; ++k) w[k] = roll(a) * w[k];
      if (which >= 2) {
        // The knee does not bend backwards.
        const V3 up = turn(w[2], unit(rest(l.joint[3]) - rest(l.joint[2]))), down = turn(w[3], unit(rest(l.pastern) - rest(l.joint[3])));
        const double bent = std::atan2(cross(up, down).x, dot(up, down));
        if (bent < -.04) w[3] = pitch(-.04 - bent) * w[3];
      }
    }
    Q parent = above;
    for (int i = 0; i < l.links; ++i) f.rot[size_t(l.joint[i])] = inverse(parent) * w[i], parent = w[i];
    const V3 shin = rest(l.pastern) - rest(l.joint[l.links - 1]), now = turn(w[l.links - 1], shin);
    const double carried = std::atan2(cross(shin, V3{0, now.y, now.z}).x, shin.y * now.y + shin.z * now.z);
    const Q wp = pitch(pastern + swing * carried * .9), wh = pitch(hoof + swing * carried);
    f.rot[size_t(l.pastern)] = inverse(parent) * wp, f.rot[size_t(l.hoof)] = inverse(wp) * wh;
    return off;
  }

  // Where the fetlock is over a hoof whose toe is at `toe`.
  V3 fetlock(int which, V3 toe, double pastern, double hoof) const {
    const Leg& l = leg[which];
    const V3 coffin = toe + turn(pitch(hoof), rest(l.hoof) - h.toe[size_t(which)]);
    return coffin + turn(pitch(pastern), rest(l.pastern) - rest(l.hoof));
  }
};

// The recorded stride at any moment, closed into a loop.
Q recorded(const Take& t, size_t joints, int joint, double p) {
  const double at = (p - std::floor(p)) * (t.frames - 1);
  const size_t i = std::min(size_t(at), size_t(t.frames - 2)), j = size_t(joint);
  const Q now = toward(t.turn[i * joints + j], t.turn[(i + 1) * joints + j], at - double(i));
  const Q gap = t.turn[j] * inverse(t.turn[size_t(t.frames - 1) * joints + j]);
  return toward(Q{}, gap, at / (t.frames - 1)) * now;
}
double recorded_rise(const Take& t, double p) {
  const double at = (p - std::floor(p)) * (t.frames - 1);
  const size_t i = std::min(size_t(at), size_t(t.frames - 2));
  double mean = 0;
  for (int k = 0; k + 1 < t.frames; ++k) mean += t.root[size_t(k)].y / (t.frames - 1);
  const double y = t.root[i].y + (t.root[i + 1].y - t.root[i].y) * (at - double(i));
  return y + (t.root[0].y - t.root[size_t(t.frames - 1)].y) * at / (t.frames - 1) - mean;
}
Q other_side(Q q) { return {q.x, -q.y, -q.z, q.w}; }

double go(Body& b, const Manner& m, double p, double sink, Frame& f) {
  const Take& t = canter_take();
  const size_t n = b.rig.bones.size();
  const double H = b.H, turn_ = p * kTau;
  f.rot.assign(n, Q{});
  auto add = [&](const char* name, Q q) {
    const int i = b.rig.find(name);
    f.rot[size_t(i)] = q * f.rot[size_t(i)];
  };
  if (m.canter) {
    const double at = p - m.strike[1] + kDown[1][0];
    for (const char* name : {"pelvis", "spine", "chest", "neck", "neck2", "head"}) {
      const int i = b.rig.find(name);
      const Q q = recorded(t, n, i, at);
      f.rot[size_t(i)] = toward(Q{}, q, m.trunk);
    }
    f.root.y = m.trunk * recorded_rise(t, at) * b.h.size - sink;
    add("neck", pitch(m.reach)), add("head", pitch(m.poke - .7 * m.reach));
    for (int i = 1; i <= 3; ++i) add(("tail" + std::to_string(i)).c_str(), pitch((i == 1 ? .62 : .10) + .05 * std::sin(turn_ - i)));
  } else {
    const bool walk = m.stance > .5;
    const double sway = m.trunk;
    f.root.y = (walk ? .008 : -.022) * H * std::cos(2 * kTau * (p - m.strike[0] - (walk ? 0 : m.stance / 2))) * sway - sink;
    add("pelvis", yaw(.045 * sway * std::sin(kTau * (p - m.strike[0]))) * roll(.035 * sway * std::sin(kTau * (p - m.strike[0] + .1))));
    add("spine", yaw(-.05 * sway * std::sin(kTau * (p - m.strike[0]))));
    add("chest", roll(-.03 * sway * std::sin(kTau * (p - m.strike[2]))));
    const double nod = walk ? .055 * std::sin(2 * kTau * (p - m.strike[2] - .05)) : .015 * std::sin(2 * kTau * p);
    add("neck", pitch(m.reach + nod)), add("neck2", pitch(.4 * nod)), add("head", pitch(-.5 * m.reach - 1.1 * nod));
    for (int i = 1; i <= 3; ++i) add(("tail" + std::to_string(i)).c_str(), yaw(.09 * std::sin(turn_ - .7 * i)) * pitch(walk ? 0 : i == 1 ? .28 : .05));
  }
  for (const char* e : {"ear_l", "ear_r"}) add(e, pitch(m.canter ? -.25 * m.reach - .1 : .05 * std::sin(turn_)));
  double worst = 0;
  const double pass = m.stride * m.stance;  // the way of the body over a hoof
  for (int k = 0; k < 4; ++k) {
    const bool fore = k >= 2;
    const Leg& l = b.leg[k];
    const double since = p - m.strike[k] - std::floor(p - m.strike[k] + 1e-9);
    const bool down = since < m.stance;
    const double u = down ? since / m.stance : (since - m.stance) / (1 - m.stance);
    // The folding of the recorded leg at the same point of its own step. In a
    // canter each leg follows its own; else both sides follow the right ones.
    const int like = m.canter ? k : (fore ? 3 : 1);
    const double d0 = kDown[like][0], d1 = kDown[like][1];
    const double at = down ? d0 + (d1 - d0) * u : d1 + (1 - d1 + d0) * u;
    for (int i = 0; i < l.links; ++i) {
      int j = l.joint[i];
      const bool flip = like != k;
      if (flip) j = b.leg[like].joint[i];
      Q q = recorded(t, n, j, at);
      if (flip) q = other_side(q);
      f.rot[size_t(l.joint[i])] = toward(Q{}, q, m.fold);
    }
    // Ahead of its place at rest by this much; the body goes over it evenly.
    const V3 toe = b.h.toe[size_t(k)];
    const double mid = (fore ? .02 : .01) * H;
    const double load = (m.canter ? .42 : m.stance > .5 ? .16 : .30), leave = .75, peel = fore ? .55 : .6;
    auto planted = [&](double s, V3& ankle, double& pastern, double& hoof) {
      hoof = peel * soft((s - leave) / (1 - leave));
      pastern = -load * std::sin(M_PI * std::pow(clamp(s / .95, 0, 1), .85)) + 1.15 * hoof;
      ankle = b.fetlock(k, toe + V3{0, 0, mid + pass * (.5 - s)}, pastern, hoof);
    };
    V3 ankle;
    double pastern, hoof, swing = 0;
    if (down) planted(u, ankle, pastern, hoof);
    else {
      V3 from, to;
      double p0, h0, p1, h1;
      planted(1, from, p0, h0), planted(0, to, p1, h1);
      // It leaves and comes with the ground, so it is drawn back before it lands.
      const double v = -m.stride * (1 - m.stance), s = u, s2 = s * s, s3 = s2 * s;
      ankle = from + (to - from) * soft(s);
      ankle.z += v * (.45 * (s3 - 2 * s2 + s) + .5 * (s3 - s2));
      ankle.y += (fore ? m.lift_fore : m.lift_hind) * std::pow(std::sin(M_PI * std::pow(s, fore ? .85 : .8)), 1.3 - .45 * soft(s * 1.4 - .4));  // and it comes down steeply
      const double curl = std::pow(std::sin(M_PI * std::pow(s, .8)), .8), e = soft(s * 1.6);
      swing = curl;
      pastern = p0 + (p1 - p0) * e + curl * m.fold * (fore ? .55 : .45);
      hoof = h0 + (h1 - h0) * e + curl * m.fold * (fore ? 1.0 : .8);
    }
    double off = b.solve(f, k, ankle, swing, pastern, hoof);
    for (int again = 0; !down && again < 4; ++again) {  // the toe clears the ground
      b.place(f);
      const double y = b.at[size_t(l.hoof)].y + turn(b.world[size_t(l.hoof)], toe - b.rest(l.hoof)).y;
      if (y > -.001 * H) break;
      ankle.y -= y, off = b.solve(f, k, ankle, swing, pastern, hoof);
    }
    if (down) worst = std::max(worst, off);
  }
  return worst;
}

// How far the body has to come down for the hooves to reach all of their way.
double sink_of(Body& b, const Manner& m) {
  Frame f;
  for (double sink = .004; sink < .16; sink += .008) {
    double worst = 0;
    for (int i = 0; i < 16 && worst < .003 * b.H; ++i) worst = std::max(worst, go(b, m, i / 16., sink * b.H, f));
    if (worst < .003 * b.H) return sink * b.H;
  }
  return .16 * b.H;
}

struct Named {
  const char* gait;
  int first;          // the one that goes by the plain name
  int frames;
  std::vector<double> strides;  // against the height
};
const std::vector<Named>& table() {
  static const std::vector<Named> t{{"walk", 2, 32, {.66, .82, .97, 1.12}},
                                    {"trot", 2, 28, {1.15, 1.32, 1.52, 1.75}},
                                    {"run", 1, 32, {1.82, 2.0, 2.2, 2.42}},
                                    {"gallop", 2, 40, {2.66, 2.93, 3.22, 3.54, 3.9, 4.3}}};
  return t;
}
std::string clip_name(const Named& g, size_t k) { return int(k) == g.first ? g.gait : g.gait + std::to_string(k + 1); }

Pace pace_at(const Named& g, size_t k, double H) {
  Pace o;
  o.clip = clip_name(g, k), o.gait = g.gait, o.stride = g.strides[k] * H;
  const double s = g.strides[k];
  static const double walk[4] = {0, .5, .25, .75}, trot[4] = {0, .5, .5, 0};
  // From three beats to four as the canter becomes a gallop.
  static const double canter[4] = {.16, 0, .55, .25}, gallop[4] = {.11, 0, .46, .33};
  const std::string name = g.gait;
  const double four = soft((s - 2.3) / .9);
  o.stance = name == "walk" ? .64 - .06 * double(k) / 3 : name == "trot" ? .46 - .07 * double(k) / 3 : std::min(.32, .80 / s);
  auto grid = [&](double x) { return std::round(x * g.frames) / g.frames; };  // hooves come and go on a frame
  o.stance = grid(o.stance);
  for (int f = 0; f < 4; ++f) o.strike[f] = grid(name == "walk" ? walk[f] : name == "trot" ? trot[f] : canter[f] + (gallop[f] - canter[f]) * four);
  return o;
}

Manner manner_of(const Pace& p, double H) {
  Manner m;
  m.stride = p.stride, m.stance = p.stance;
  std::copy(p.strike, p.strike + 4, m.strike);
  const double s = p.stride / H;
  if (p.gait == "walk") m.canter = false, m.fold = .4, m.lift_fore = .055 * H, m.lift_hind = .035 * H, m.reach = .10;
  else if (p.gait == "trot") m.canter = false, m.fold = .72, m.lift_fore = (.10 + .03 * (s - 1.15)) * H, m.lift_hind = .075 * H, m.reach = -.03;
  else {
    const double fast = clamp((s - 1.8) / 2.5, 0, 1);
    m.fold = 1, m.trunk = .85 + .4 * fast, m.reach = -.04 + .10 * fast, m.poke = -.34 * fast;
    m.lift_fore = (.15 + .06 * fast) * H, m.lift_hind = (.10 + .07 * fast) * H;
  }
  return m;
}

// Speeds are told by v / sqrt(g H): walk, trot and run change over at Froude
// numbers of the leg of .45 and 2.2, and the stride grows with the speed.
double wanted_stride(const std::string& gait, double v) {
  return gait == "walk" ? 1.33 * std::pow(v, .42) : gait == "trot" ? 1.62 * std::pow(v, .53) : 1.63 * std::pow(v, .72);
}

}  // namespace

Pace pace_of(const Design& d, double speed) {
  if (d.type == "hexapod") return hexapod_pace(d, speed);
  if (d.type != "equine") throw Error("only an equine or hexapod body has paces");
  const double H = d.get("height"), v = speed / std::sqrt(kG * H);
  Pace o;
  o.clip = o.gait = "idle";
  if (speed < .1) return o;
  const double froude = v * v / .6;
  double best = 1e9;
  for (const Named& g : table()) {
    const std::string name = g.gait;
    if ((froude < .45) != (name == "walk") || (froude >= .45 && froude < 2.2) != (name == "trot")) continue;
    const double want = wanted_stride(name, v);
    for (size_t k = 0; k < g.strides.size(); ++k)
      if (const double off = std::fabs(std::log(g.strides[k] / want)); off < best) best = off, o = pace_at(g, k, H);
  }
  return o;
}

std::vector<ClipSpec> equine_clips(const Design& d, const Rig&) {
  const double H = d.get("height"), root = std::sqrt(kG * H);
  std::vector<ClipSpec> out{{"idle", 6, 32}};
  for (const Named& g : table())
    for (size_t k = 0; k < g.strides.size(); ++k) {
      // Seconds of a loop at the speed that asks for this stride.
      const double power = std::string(g.gait) == "walk" ? .42 : std::string(g.gait) == "trot" ? .53 : .72, of = wanted_stride(g.gait, 1);
      const double v = std::pow(g.strides[k] / of, 1 / power) * root;
      out.push_back({clip_name(g, k), g.strides[k] * H / v, g.frames});
    }
  out.push_back({"graze", 5, 32});
  out.push_back({"jump", (jump_take().frames - 1) / 24. * std::sqrt(H / 1.6), jump_take().frames});
  return out;
}

Frame equine_motion(const Design& d, const Rig& rig, const std::string& clip, double p) {
  Body b(d, rig);
  Frame f;
  const size_t n = rig.bones.size();
  f.rot.assign(n, Q{});
  const double H = b.H, w = p * kTau;
  auto add = [&](const std::string& name, Q q) {
    const int i = rig.find(name);
    f.rot[size_t(i)] = q * f.rot[size_t(i)];
  };
  for (const Named& g : table())
    for (size_t k = 0; k < g.strides.size(); ++k)
      if (clip == clip_name(g, k)) {
        const Manner m = manner_of(pace_at(g, k, H), H);
        static thread_local std::string known;
        static thread_local double sink = 0;
        const std::string key = d.key() + "/" + clip;
        if (key != known) sink = sink_of(b, m), known = key;
        go(b, m, p, sink, f);
        return f;
      }
  if (clip == "jump") {
    const Take& t = jump_take();
    const size_t i = std::min(size_t(std::lround(p * t.frames)), size_t(t.frames - 1));
    for (size_t j = 0; j < n; ++j)
      if (rig.bones[j].name.rfind("tail", 0) != 0) f.rot[j] = t.turn[i * n + j];
    f.root = t.root[i] * b.h.size;
    f.root.x = 0;
    for (int k = 1; k <= 3; ++k) add("tail" + std::to_string(k), pitch(k == 1 ? .5 : .1));
    // Hooves that come under the ground are set on it.
    for (int k = 0; k < 4; ++k) {
      b.place(f);
      const Leg& l = b.leg[k];
      const V3 toe = b.at[size_t(l.hoof)] + turn(b.world[size_t(l.hoof)], b.h.toe[size_t(k)] - b.rest(l.hoof));
      const V3 fetlock = b.at[size_t(l.pastern)];
      const double low = std::min(toe.y, b.at[size_t(l.hoof)].y - (b.rest(l.hoof).y - b.h.toe[size_t(k)].y));
      if (low >= 0) continue;
      const Q wp = b.world[size_t(l.pastern)], wh = b.world[size_t(l.hoof)];
      b.solve(f, k, fetlock - V3{0, low, 0}, 0, 0, 0);
      b.place(f);
      const int above = b.rig.bones[size_t(l.pastern)].parent;
      f.rot[size_t(l.pastern)] = inverse(b.world[size_t(above)]) * wp, f.rot[size_t(l.hoof)] = inverse(wp) * wh;
    }
    return f;
  }
  // Standing: the hooves stay, the rest moves a little.
  double shift = 0;
  V3 step[4]{};
  if (clip == "graze") {
    // The neck goes down until the muzzle is at the grass.
    const V3 nose_rest{0, 1.42 , 1.62};
    step[2] = {0, 0, .10 * H}, step[3] = {0, 0, -.07 * H};
    f.root.y = -.018 * H;
    add("pelvis", pitch(.02)), add("chest", pitch(.05));
    const int head = rig.find("head");
    const V3 muzzle = rig.bones[size_t(head)].head + (nose_rest - V3{0, 1.886, 1.105}) * (b.h.size * d.get("head"));
    double lo = 0, hi = 1.6;
    const Frame before = f;
    for (int k = 0; k < 18; ++k) {
      const double a = (lo + hi) / 2;
      f = before;
      add("neck", pitch(a)), add("neck2", pitch(.45 * a)), add("head", pitch(-.72 * a));
      b.place(f);
      const V3 at = b.at[size_t(head)] + turn(b.world[size_t(head)], muzzle - rig.bones[size_t(head)].head);
      (at.y > .03 * H ? lo : hi) = a;
    }
    add("neck", yaw(.07 * std::sin(w))), add("head", pitch(.04 * std::sin(6 * w)) * yaw(.05 * std::sin(w + 1)));
  } else {
    shift = std::sin(w);
    f.root = {.010 * H * shift, -.006 * H, 0};
    add("pelvis", roll(.018 * shift)), add("spine", pitch(.006 * std::sin(3 * w)));
    add("neck", yaw(.10 * std::sin(w + .6)) * pitch(.05 + .04 * std::sin(2 * w)));
    add("neck2", yaw(.06 * std::sin(w + .3))), add("head", yaw(.05 * std::sin(w)) * pitch(.04 * std::sin(2 * w + 1)));
    add("ear_l", yaw(.35 * soft(std::sin(3 * w)))), add("ear_r", yaw(-.35 * soft(std::sin(3 * w + 2))));
  }
  for (int k = 1; k <= 3; ++k) add("tail" + std::to_string(k), yaw(.13 * std::sin(3 * w - .8 * k)) * roll(.05 * std::sin(3 * w - .8 * k)));
  for (int k = 0; k < 4; ++k) b.solve(f, k, b.fetlock(k, b.h.toe[size_t(k)] + step[k], 0, 0), 0, 0, 0);
  return f;
}

}  // namespace tessera::body
