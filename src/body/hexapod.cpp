// Hexapod archetype: six-legged arthropods. Head, thorax and abdomen are one
// skin lofted along the body, from which legs, feelers and jaws grow; how
// deep the waist is drawn in, how full the hind body is and whether cases lie
// over it make an ant, a beetle or a cricket of it. Feet that are down keep
// their places on the ground while the body goes over them.
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <mutex>

#include "rig.hpp"

namespace tessera::body {

namespace {

constexpr int kLegs = 6;  // left hind, right hind, left middle, right middle, left fore, right fore
const char* const kLegNames[kLegs] = {"h_l", "h_r", "m_l", "m_r", "f_l", "f_r"};

double smin(double a, double b, double k) {
  const double h = std::max(k - std::fabs(a - b), 0.) / k;
  return std::min(a, b) - h * h * k * .25;
}
double smax(double a, double b, double k) { return -smin(-a, -b, k); }

// Measures of the body, metres. Z runs ahead, the feet stand on y = 0.
struct Build {
  double L, tail, waist, neck, nose;  // z of the ends and of the two narrow places
  double stand;                       // height of the middle of the thorax
  double leg;                         // thickness of a leg at its thickest
  V3 hip[kLegs], femur[kLegs], knee[kLegs], ankle[kLegs], toe[kLegs];
  V3 jaw[2][3], feeler[2][4];
  double slim;                        // the narrowest that is drawn

  explicit Build(const Design& d) {
    L = d.get("length"), stand = d.get("stand") * L;
    const double head = d.get("head") * L, chest = d.get("thorax") * L;
    nose = L * .5, neck = nose - head, waist = neck - chest, tail = -L * .5;
    leg = d.get("leg_girth") * L, slim = .0068 * L;
    const double reach = d.get("legs") * L;
    // Hind, middle, fore: length, the way it is set, where it hangs along the thorax.
    const double length[3] = {.95, .72, .76}, way[3] = {-.72, -.08, .78}, along[3] = {.17, .46, .76};
    for (int f = 0; f < kLegs; ++f) {
      const int pair = f / 2;
      const double side = f % 2 ? -1 : 1, all = length[pair] * reach * (pair ? 1 : 1 + .3 * d.get("jump")), z = waist + chest * along[pair];
      const V3 out{side * std::cos(way[pair]), 0, std::sin(way[pair])};
      const Ring r = ring(d, z);
      hip[f] = {side * r.wide * .62, r.mid - r.tall * .62, z};
      femur[f] = hip[f] + out * (all * .10) + V3{0, -all * .035, 0};
      // Thigh, shin and foot; the knee stands over the back.
      const double thigh = all * .40, shin = all * .46;
      ankle[f] = V3{femur[f].x, .85 * slim + leg * .35, femur[f].z} + out * (all * .44);
      knee[f] = bend(femur[f], ankle[f], thigh, shin, out);
      toe[f] = V3{ankle[f].x, .85 * slim, ankle[f].z} + out * (all * .17);
    }
    const Ring face = ring(d, nose - head * .30);
    for (int s = 0; s < 2; ++s) {
      const double side = s ? -1 : 1, j = d.get("jaws") * L, a = d.get("feelers") * L;
      const V3 from{side * face.wide * .42, face.mid - face.tall * .35, nose - head * .16};
      jaw[s][0] = from, jaw[s][1] = from + V3{side * j * .22, -j * .10, j * .55}, jaw[s][2] = from + V3{-side * j * .16, -j * .14, j};
      const V3 root{side * face.wide * .38, face.mid + face.tall * .55, nose - head * .24};
      feeler[s][0] = root, feeler[s][1] = root + V3{side * a * .20, a * .26, a * .24};
      feeler[s][2] = feeler[s][1] + V3{side * a * .14, a * .02, a * .32}, feeler[s][3] = feeler[s][2] + V3{side * a * .10, -a * .16, a * .28};
    }
  }

  struct Ring {
    double wide, tall, mid;  // half width, half height, height of its middle
  };
  // The section of the trunk at z.
  Ring ring(const Design& d, double z) const {
    const double head = nose - neck, chest = neck - waist, hind = waist - tail;
    const double drawn = d.get("waist"), full = d.get("abdomen_girth") * L * .5, broad = d.get("thorax_girth") * L * .5, brow = d.get("head_girth") * L * .5;
    const auto lobe = [](double u, double sharp) { return std::pow(std::max(0., 1 - std::pow(std::fabs(u), sharp)), .5); };
    // The lobes run into each other by as much as they are not drawn in.
    const double into = 1 + .30 * (1 - drawn);
    const double u0 = (z - (nose - head * .5)) / (head * .5 * (1 + .12 * (1 - drawn))), u1 = (z - (waist + chest * .5)) / (chest * .5 * into), at2 = (waist - .045 * L * drawn - tail) * .5, u2 = (z - (tail + at2)) / (at2 * (1 + (z > tail + at2 ? .20 : 0) * (1 - drawn)));
    const double h = brow * lobe(u0, 2.6) * (1 - .22 * clamp(u0, 0, 1)), t = broad * lobe(u1, 2.4) * (1 - .12 * u1), a = full * lobe(u2 + (z < tail ? 1e-9 : 0), 2.5) * (1 + .16 * u2);
    const double k = L * .02;
    double r = smax(h, smax(t, a, k), k), broad_by = 1, tall_by = 1, lift = 0;
    const auto hump = [](double u, double at, double wide) { return std::exp(-(u - at) * (u - at) / (wide * wide)); };
    if (z > neck) {
      // The head is broadest behind the eyes and flat below the brow.
      broad_by = 1 + .10 * hump(u0, -.45, .5) - .20 * eased(u0), tall_by = .84 - .10 * eased(u0);
    } else if (z > waist) {
      // A hump in front, a saddle, and a lower hind part; or one broad shield.
      broad_by = 1 + drawn * (.16 * hump(u1, .5, .4) - .22 * hump(u1, -.5, .5)), tall_by = 1 + drawn * (.16 * hump(u1, .45, .35) - .24 * hump(u1, -.12, .2));
      lift = drawn * broad * (.18 * hump(u1, .4, .4) - .20 * hump(u1, -.12, .22));
    }
    // The scale that stands on the stalk.
    const double scale = drawn > .5 ? hump(z, waist - .022 * L, .014 * L) * (drawn - .5) * 2 : 0;
    tall_by += 1.7 * scale, lift += .022 * L * scale;
    // What holds head, thorax and hind body together.
    const double stalk = L * (.016 + .05 * (1 - drawn));
    if (z > tail + hind * .5 && z < nose - head * .5) r = smax(r, stalk, k);
    // Plates of the hind body, each over the next, and of the chest.
    if (d.get("cases") < .5 && u2 > -.98 && u2 < .92) {
      const double w = (u2 + 1) * .5 * d.get("plates"), at = w - std::floor(w);
      r *= 1.015 - .075 * eased((.14 - at) / .14) - .03 * at;
    }
    const double flat = d.get("flat");
    const double droop = u2 < 1 ? d.get("droop") * hind * eased((waist - z) / hind) : 0;
    const double rise = z > neck ? (z - neck) * -.18 : 0;
    return {r * broad_by, r * tall_by * (1 - .42 * flat), stand + lift + rise - droop + (z < waist ? .10 * full * (1 - drawn) : 0)};
  }

  static V3 bend(V3 from, V3 to, double a, double b, V3 out) {
    const V3 way = to - from;
    const double l = clamp(len(way), std::fabs(a - b) + 1e-6, a + b - 1e-6), x = (a * a - b * b + l * l) / (2 * l), y = std::sqrt(std::max(0., a * a - x * x));
    const V3 u = unit(way);
    V3 up = V3{0, 1, 0} + out * .15;
    up = unit(up - u * dot(up, u));
    return from + u * x + up * y;
  }
};

Rig hexapod_rig(const Design& d) {
  const Build b(d);
  Rig r;
  const auto mid = [&](double z) { return V3{0, b.ring(d, z).mid, z}; };
  const int chest = r.add("thorax", -1, mid((b.waist + b.neck) / 2)), head = r.add("head", chest, mid(b.neck));
  const int hind = r.add("abdomen", chest, mid(b.waist)), last = r.add("abdomen2", hind, mid(b.waist + (b.tail - b.waist) * .5));
  (void)last;
  for (int s = 0; s < 2; ++s) {
    const std::string side = s ? "_r" : "_l";
    r.add("jaw" + side, head, b.jaw[s][0]);
    r.add("feelertip" + side, r.add("feeler" + side, head, b.feeler[s][0]), b.feeler[s][1]);
  }
  for (int f = 0; f < kLegs; ++f) {
    const std::string n = kLegNames[f];
    const int coxa = r.add("coxa" + n, chest, b.hip[f]), femur = r.add("femur" + n, coxa, b.femur[f]);
    r.add("foot" + n, r.add("shin" + n, femur, b.knee[f]), b.ankle[f]);
  }
  return r;
}

// Slow bodies lift one leg at a time, from the hind one forward; the faster it
// goes, the shorter feet are down, until three and three take turns.
struct Going {
  const char* clip;
  double stride, stance;  // lengths of the body a loop; share of it that a foot is down
};
constexpr int kFrames = 48;
constexpr Going kGoings[] = {{"creep", .34, 40. / 48}, {"walk", .50, 32. / 48}, {"run", .68, 24. / 48}};
double lift_seconds(const Design& d) { return .26 * std::sqrt(d.get("length")); }  // a foot is in the air for as long at any speed
double strike_of(const Going& g, int leg) {
  const double lag = clamp(1 - g.stance, 1. / 6, .5), s = (leg / 2) * lag + (leg % 2) * .5;
  return s - std::floor(s);
}

std::vector<ClipSpec> hexapod_clips(const Design& d, const Rig&) {
  const double t = std::sqrt(d.get("length"));
  std::vector<ClipSpec> out{{"idle", 5 * t, 32}, {"graze", 3 * t, 32}};
  for (const Going& g : kGoings) out.push_back({g.clip, lift_seconds(d) / (1 - g.stance), kFrames});
  return out;
}

Frame hexapod_motion(const Design& d, const Rig& r, const std::string& clip, double p) {
  const Build b(d);
  const double L = b.L, ph = p * kTau;
  Frame f;
  f.rot.assign(r.bones.size(), Q{});
  const auto set = [&](const std::string& name, Q q) { f.rot[size_t(r.find(name))] = q; };
  const Going* go = nullptr;
  for (const Going& g : kGoings)
    if (clip == g.clip) go = &g;
  // The trunk hardly moves; the hind body follows and the feelers search.
  const double brisk = go ? go->stride : 0;
  if (go) f.root = {.008 * L * std::sin(ph) * brisk, .012 * L * brisk * std::cos(2 * ph), 0};
  else f.root = {0, .004 * L * std::sin(ph), 0};
  const Q trunk = go ? yaw(.035 * brisk * std::sin(ph)) * roll(.03 * brisk * std::sin(ph + .6)) : pitch(clip == "graze" ? .10 : 0);
  f.rot[0] = trunk;
  set("abdomen", yaw((go ? -.05 : .02) * std::sin(ph - .5)) * pitch(.02 * std::sin(ph * (go ? 2 : 1))));
  set("abdomen2", yaw((go ? -.04 : .02) * std::sin(ph - 1.1)) * pitch(.03 * std::sin(ph * 2 + .4)));
  const double nod = clip == "graze" ? .30 + .05 * std::sin(ph * 4) : .03 * std::sin(ph);
  set("head", pitch(nod) * yaw(go ? .02 * std::sin(ph) : .14 * std::sin(ph)));
  for (int s = 0; s < 2; ++s) {
    const std::string side = s ? "_r" : "_l";
    const double m = s ? -1 : 1, o = s * 1.9, much = clip == "graze" ? 1.3 : 1;
    set("jaw" + side, yaw(m * (clip == "graze" ? .16 + .16 * std::sin(ph * 6) : .02)));
    set("feeler" + side, yaw(m * .16 * much * std::sin(ph * 2 + o)) * pitch(.14 * much * std::sin(ph * 3 + o)));
    set("feelertip" + side, yaw(m * .14 * std::sin(ph * 3 + o - .7)) * pitch(.12 * std::sin(ph * 2 + o + .8)));
  }
  const V3 middle = r.bones[0].head;
  for (int k = 0; k < kLegs; ++k) {
    const std::string n = kLegNames[k];
    V3 at{0, 0, 0};  // the way of the foot from its place at rest
    double up = 0;   // 0 down .. 1 at the top of its way
    if (go) {
      const double s = p - strike_of(*go, k), since = s - std::floor(s + 1e-9), way = go->stride * go->stance * L;
      if (since < go->stance) at.z = way * (.5 - since / go->stance);
      else {
        const double u = (since - go->stance) / (1 - go->stance), v = -go->stride * (1 - go->stance) * L, u2 = u * u, u3 = u2 * u;
        // It leaves and lands with the ground.
        at.z = way * (-.5 + (3 * u2 - 2 * u3)) + v * (2 * u3 - 3 * u2 + u);
        up = std::sin(M_PI * u), up *= 2 - up;  // off the ground at once
        at.y = up * (.05 + .07 * brisk) * L;
      }
    } else if (clip == "idle" && k == 4) {
      up = eased(std::sin(ph) * 1.6 - .5), at = V3{-.03 * L, .09 * L, .05 * L} * up;  // it feels ahead with a foreleg
      if (up > .3) at.y += .012 * L * std::sin(ph * 6) * (up - .3);
    }
    // Hip, then the plane through hip and foot, then thigh and shin in it.
    const V3 goal = b.ankle[k] + at, hang = middle + f.root + turn(trunk, b.hip[k] - middle);
    const auto heading = [](V3 v) { return std::atan2(v.x, v.z); };
    const Q coxa = yaw(std::remainder(heading(goal - hang) - heading(b.ankle[k] - b.hip[k]), kTau));
    const V3 from = hang + turn(coxa, b.femur[k] - b.hip[k]);
    V3 out = goal - from;
    out.y = 0, out = unit(out);
    const V3 knee = Build::bend(from, goal, len(b.knee[k] - b.femur[k]), len(b.ankle[k] - b.knee[k]), out);
    const Q thigh = between(turn(coxa, b.knee[k] - b.femur[k]), knee - from) * coxa, shin = between(turn(thigh, b.ankle[k] - b.knee[k]), goal - knee) * thigh;
    // The foot lies on the ground as it was set down; in the air it hangs.
    const V3 axis = unit(cross(V3{0, 1, 0}, b.toe[k] - b.ankle[k]));
    const Q foot = axis_angle(axis, .5 * up);
    set("coxa" + n, inverse(trunk) * coxa), set("femur" + n, inverse(coxa) * thigh), set("shin" + n, inverse(thigh) * shin), set("foot" + n, inverse(shin) * foot);
  }
  return f;
}

// A round, tapering limb between two points; `belly` thickens its middle.
struct Limb {
  int bone;
  V3 a, b;
  double ra, rb, belly;
  int region;
  double at(V3 p) const {
    const V3 ab = b - a;
    const double t = clamp(dot(p - a, ab) / std::max(1e-12, dot(ab, ab)), 0, 1);
    return len(p - a - ab * t) - (ra + (rb - ra) * t) * (1 + belly * 4 * t * (1 - t));
  }
};
enum Region { kBase, kHead, kHind, kLegsOf, kEyes, kBelly, kJoints };

std::vector<Limb> limbs_of(const Design& d, const Rig& r, const Build& b) {
  std::vector<Limb> out;
  const double g = b.leg, thin = b.slim, jump = d.get("jump");
  for (int f = 0; f < kLegs; ++f) {
    const std::string n = kLegNames[f];
    const double big = f < 2 ? 1 + 2.4 * jump : 1;
    out.push_back({r.find("coxa" + n), b.hip[f], b.femur[f], g * 1.05, g * .72, .1, kLegsOf});
    out.push_back({r.find("femur" + n), b.femur[f], b.knee[f], g * .62, g * .62, .55 * big, kLegsOf});
    out.push_back({r.find("shin" + n), b.knee[f], b.ankle[f], g * .60, std::max(thin, g * .40), .12, kLegsOf});
    // The foot is jointed and ends in a pair of claws.
    const V3 way = b.toe[f] - b.ankle[f], side = unit(cross(V3{0, 1, 0}, way));
    const double l = len(way), t = std::max(thin, g * .30);
    const V3 half = b.ankle[f] + way * .55;
    out.push_back({r.find("foot" + n), b.ankle[f], half, std::max(thin, g * .36), t, .1, kJoints});
    for (double s : {1., -1.}) out.push_back({r.find("foot" + n), half, b.toe[f] + side * (s * l * .22), t, thin * .85, 0, kJoints});
  }
  for (int s = 0; s < 2; ++s) {
    const std::string side = s ? "_r" : "_l";
    if (d.get("jaws") > .02) {
      const double t = std::max(thin, d.get("jaws") * b.L * .17);
      out.push_back({r.find("jaw" + side), b.jaw[s][0], b.jaw[s][1], t, t * .8, .15, kHead});
      out.push_back({r.find("jaw" + side), b.jaw[s][1], b.jaw[s][2], t * .8, thin * .9, 0, kJoints});
    }
    const double t = std::max(thin, .0085 * b.L);
    out.push_back({r.find("feeler" + side), b.feeler[s][0], b.feeler[s][1], t * 1.15, t, 0, kJoints});
    out.push_back({r.find("feelertip" + side), b.feeler[s][1], b.feeler[s][2], t, thin, 0, kJoints});
    out.push_back({r.find("feelertip" + side), b.feeler[s][2], b.feeler[s][3], thin, thin * .95, .25, kJoints});
  }
  return out;
}

struct Trunk {
  const Design& d;
  const Build& b;
  V3 eye[2];
  double sight, cases;
  Trunk(const Design& design, const Build& frame) : d(design), b(frame), sight(design.get("eyes") * frame.L), cases(design.get("cases")) {
    const double z = b.nose - (b.nose - b.neck) * .40;
    const Build::Ring r = b.ring(d, z);
    for (int s = 0; s < 2; ++s) eye[s] = {(s ? -1 : 1) * r.wide * .80, r.mid + r.tall * .36, z};
  }
  double at(V3 p) const {
    const double z = clamp(p.z, b.tail + 1e-4 * b.L, b.nose - 1e-4 * b.L);
    Build::Ring r = b.ring(d, z);
    const double floor_ = .004 * b.L;
    r.wide = std::max(r.wide, floor_), r.tall = std::max(r.tall, floor_);
    // Broad below, vaulted above.
    const double x = p.x / r.wide, y = (p.y - r.mid) / (r.tall * (p.y < r.mid ? .82 : 1)), sharp = 2 + .5 * cases, q = std::pow(std::pow(std::fabs(x), sharp) + std::pow(std::fabs(y), sharp), 1 / sharp);
    // Steep ends would come out ragged were the slope along the body left out.
    const double e = .003 * b.L, z0 = clamp(z - e, b.tail, b.nose), z1 = clamp(z + e, b.tail, b.nose), slope = (b.ring(d, z1).wide - b.ring(d, z0).wide) / (z1 - z0);
    double off = (q - 1) * std::min(r.wide, r.tall) / std::sqrt(1 + slope * slope);
    if (p.z != z) off = std::hypot(std::max(0., off), p.z - z);
    if (cases > .5) {
      // Wing cases: a seam down the back, fine furrows beside it, a rim at the sides.
      const double over = eased((b.waist - p.z) / (.03 * b.L)) * eased(y * 3 + .6) * eased(r.wide / (.35 * d.get("abdomen_girth") * b.L) - .5), a = std::atan2(x, std::max(1e-6, y));
      off -= over * .010 * b.L;
      off += over * (.012 * b.L * std::exp(-std::pow(p.x / (.006 * b.L), 2)) + .0050 * b.L * std::pow(.5 + .5 * std::cos(a * 14), 3));
    }
    for (const V3& e : eye) {
      const V3 v = p - e;
      off = smin(off, std::sqrt(v.x * v.x * 1.7 + v.y * v.y + v.z * v.z * .8) - sight, .008 * b.L);
    }
    return off;
  }
};

struct Husk {
  Surface surface;
  double cell;
};
// The skin at its finest; coarser ones are drawn from it.
std::shared_ptr<const Husk> shell_of(const Design& d) {
  static std::mutex lock;
  static std::map<std::string, std::shared_ptr<const Husk>> made;
  const std::string key = d.key();
  std::lock_guard<std::mutex> hold(lock);
  if (const auto it = made.find(key); it != made.end()) return it->second;
  const Build b(d);
  const Rig r = hexapod_rig(d);
  const std::vector<Limb> limbs = limbs_of(d, r, b);
  const Trunk trunk(d, b);
  const double h = .0088 * b.L, k = .014 * b.L, pad = 4 * h;
  V3 lo{-.3 * b.L, 0, b.tail}, hi{.3 * b.L, b.stand + .35 * b.L, b.nose};
  for (const Limb& l : limbs)
    for (V3 e : {l.a, l.b}) {
      const double g = std::max(l.ra, l.rb) * 1.6;
      lo = {std::min(lo.x, e.x - g), std::min(lo.y, e.y - g), std::min(lo.z, e.z - g)}, hi = {std::max(hi.x, e.x + g), std::max(hi.y, e.y + g), std::max(hi.z, e.z + g)};
    }
  lo = lo - V3{pad, pad, pad}, hi = hi + V3{pad, pad, pad};
  // Even about the middle, so that both sides come out alike.
  const int half = int(std::ceil(std::max(-lo.x, hi.x) / h));
  const int nx = 2 * half + 2, ny = int(std::ceil((hi.y - lo.y) / h)) + 1, nz = int(std::ceil((hi.z - lo.z) / h)) + 1;
  lo.x = -(half + .5) * h;
  std::vector<float> field(size_t(nx) * size_t(ny) * size_t(nz), 1e6f);
  const auto sweep = [&](V3 from, V3 to, auto&& f) {
    const int x0 = std::max(0, int((from.x - lo.x) / h)), x1 = std::min(nx - 1, int((to.x - lo.x) / h) + 1), y0 = std::max(0, int((from.y - lo.y) / h)), y1 = std::min(ny - 1, int((to.y - lo.y) / h) + 1), z0 = std::max(0, int((from.z - lo.z) / h)), z1 = std::min(nz - 1, int((to.z - lo.z) / h) + 1);
    for (int z = z0; z <= z1; ++z)
      for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
          float& v = field[(size_t(z) * size_t(ny) + size_t(y)) * size_t(nx) + size_t(x)];
          v = float(smin(v, f(lo + V3{x * h, y * h, z * h}), k));
        }
  };
  const double girth = std::max({d.get("abdomen_girth"), d.get("thorax_girth"), d.get("head_girth")}) * b.L * .62 + pad;
  sweep({-girth, b.stand - girth - d.get("droop") * b.L, b.tail - pad}, {girth, b.stand + girth, b.nose + pad}, [&](V3 p) { return trunk.at(p); });
  for (const Limb& l : limbs) {
    const double g = std::max(l.ra, l.rb) * (1 + l.belly) + pad;
    sweep({std::min(l.a.x, l.b.x) - g, std::min(l.a.y, l.b.y) - g, std::min(l.a.z, l.b.z) - g}, {std::max(l.a.x, l.b.x) + g, std::max(l.a.y, l.b.y) + g, std::max(l.a.z, l.b.z) + g}, [&](V3 p) { return l.at(p); });
  }
  auto out = std::make_shared<Husk>();
  out->surface = surface_of(field, nx, ny, nz, lo, h), out->cell = h;
  return made.emplace(key, out).first->second;
}

Mesh hexapod_skin(const Design& d, int level) {
  const auto fine = shell_of(d);
  Surface s = fine->surface;
  constexpr size_t kTriangles[3] = {18000, 5000, 1600};
  reduce(s, kTriangles[std::clamp(level, 0, 2)]);
  const Build b(d);
  const Rig r = hexapod_rig(d);
  const std::vector<Limb> limbs = limbs_of(d, r, b);
  const Trunk trunk(d, b);
  const int chest = 0, head = r.find("head"), hind = r.find("abdomen"), last = r.find("abdomen2");

  // Which bones carry a point: hard limbs that bend only at their joints.
  struct Hold {
    int bone[4];
    double w[4];
    int region;
  };
  const auto held = [&](V3 p) {
    std::vector<double> to(r.bones.size(), 1e9);
    int region = kBase, limb = -1;
    double near = trunk.at(p);
    for (size_t i = 0; i < limbs.size(); ++i) {
      const double o = limbs[i].at(p);
      to[size_t(limbs[i].bone)] = std::min(to[size_t(limbs[i].bone)], o);
      if (o < near - 1e-9) near = o, limb = int(i);
    }
    // The trunk by its length.
    const double chestward = eased((p.z - b.waist) / (.03 * b.L) + .5), headward = eased((p.z - b.neck) / (.03 * b.L) + .5), deep = eased((b.waist + (b.tail - b.waist) * .5 - p.z) / (.16 * b.L) + .5);
    const std::array<std::pair<int, double>, 4> spine{{{chest, chestward * (1 - headward)}, {head, headward}, {hind, (1 - chestward) * (1 - deep)}, {last, (1 - chestward) * deep}}};
    std::vector<std::pair<double, int>> w;
    const double fall = .55 * b.leg, body = trunk.at(p);
    if (limb < 0) {
      for (const auto& [bone, share] : spine)
        if (share > 0) w.push_back({share, bone});
      region = p.z > b.neck ? kHead : p.z < b.waist ? kHind : kBase;
      for (const V3& e : trunk.eye) {
        const V3 v = p - e;
        if (std::sqrt(v.x * v.x * 1.7 + v.y * v.y + v.z * v.z * .8) < trunk.sight * 1.08) region = kEyes;
      }
      const Build::Ring q = b.ring(d, clamp(p.z, b.tail, b.nose));
      if (region != kEyes && region != kHead && p.y < q.mid - q.tall * .45) region = kBelly;
      // The root of a limb gives with it.
      for (const Limb& l : limbs) {
        const int up = r.bones[size_t(l.bone)].parent;
        if (up != chest && up != head) continue;
        const double x = .5 * std::exp(-(l.at(p) - body) / fall);
        if (x > .03) w.push_back({x, l.bone});
      }
    } else {
      region = limbs[size_t(limb)].region;
      const int own = limbs[size_t(limb)].bone, up = r.bones[size_t(own)].parent;
      w.push_back({1, own});
      const auto add = [&](int bone, double off) {
        if (const double x = std::exp(-(off - near) / fall); x > .03) w.push_back({x, bone});
      };
      if (up == chest || up == head) add(up, body);
      else add(up, to[size_t(up)]);
      for (size_t c = 0; c < r.bones.size(); ++c)
        if (r.bones[c].parent == own) add(int(c), to[c]);
    }
    std::sort(w.begin(), w.end(), [](const auto& x, const auto& y) { return x.first > y.first; });
    Hold o{{0, 0, 0, 0}, {0, 0, 0, 0}, region};
    double all = 0;
    for (size_t i = 0; i < std::min<size_t>(4, w.size()); ++i) all += w[i].first;
    for (size_t i = 0; i < std::min<size_t>(4, w.size()); ++i) o.bone[i] = w[i].second, o.w[i] = w[i].first / all;
    return o;
  };

  const auto rgb = [](uint32_t c) {
    const auto one = [&](int s) { return std::pow(((c >> s) & 255) / 255., 2.2); };
    return V3{one(16), one(8), one(0)};
  };
  const V3 tone[7] = {rgb(d.color("base")), rgb(d.color("head")), rgb(d.color("abdomen")), rgb(d.color("legs")), rgb(d.color("eyes")), rgb(d.color("belly")), rgb(d.color("joints"))};
  const V3 accent = rgb(d.color("accent"));
  const Shaded lit = shade(s, .55);
  std::vector<Hold> hold;
  hold.reserve(s.verts.size());
  for (const V3& v : s.verts) hold.push_back(held(v));
  Mesh m;
  auto skin = std::make_shared<Skin>();
  for (size_t i = 0; i < lit.source.size(); ++i) {
    const V3 p = s.verts[lit.source[i]], n = lit.normals[i];
    const Hold& o = hold[lit.source[i]];
    m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)}), m.normals.insert(m.normals.end(), {float(n.x), float(n.y), float(n.z)});
    V3 c = tone[o.region];
    if (o.region == kHind || o.region == kBase) {
      const V3 q = p * (1 / b.L);
      if (d.pattern == "stripes" && std::sin(q.z * 60) > .35) c = accent;
      else if (d.pattern == "spots" && noise3(V3{std::fabs(q.x), q.y, q.z} * 16. + V3{2, 0, 7}) > .66) c = accent;
      else if (d.pattern == "patches" && noise3(V3{std::fabs(q.x), q.y, q.z} * 6. + V3{2, 0, 7}) > .58) c = accent;
    }
    const double worn = .90 + .2 * noise3(p * (40 / b.L));
    m.colors.insert(m.colors.end(), {float(c.x * worn), float(c.y * worn), float(c.z * worn)});
    for (int q = 0; q < 4; ++q) skin->joint_ids.push_back(uint16_t(o.bone[q])), skin->weights.push_back(float(o.w[q]));
  }
  m.indices = lit.tris;
  skin->joints = joints_of(r);
  m.skin = skin;
  m.material = {.34f, 0, .10f, .55f};
  return m;
}

}  // namespace

Pace hexapod_pace(const Design& d, double speed) {
  Pace o;
  o.clip = o.gait = "idle";
  const double L = d.get("length");
  if (speed < .02 * std::sqrt(L)) return o;
  double best = 1e9;
  for (const Going& g : kGoings) {
    const double own = g.stride * L * (1 - g.stance) / lift_seconds(d), off = std::fabs(std::log(speed / own));
    if (off >= best) continue;
    best = off, o.clip = o.gait = g.clip, o.stride = g.stride * L, o.stance = g.stance;
    for (int k = 0; k < kLegs; ++k) o.strike[k] = strike_of(g, k);
  }
  return o;
}

const Kind& hexapod_kind() {
  static const Kind k{{"hexapod",
                      {{"length", 1.2, .004, 6, "from the brow to the end of the hind body, metres"},
                       {"stand", .24, .10, .5, "height of the middle of the thorax against the length"},
                       {"head", .18, .10, .30, "head length against the length"},
                       {"head_girth", .20, .06, .45, "head width against the length"},
                       {"thorax", .32, .20, .50, "thorax length against the length"},
                       {"thorax_girth", .17, .08, .55, "thorax width against the length"},
                       {"abdomen_girth", .27, .08, .60, "width of the hind body against the length"},
                       {"waist", .9, 0, 1, "how far it is drawn in between the parts: 0 a beetle, 1 an ant"},
                       {"flat", .15, 0, 1, "0 round .. 1 flat"},
                       {"droop", .10, 0, .5, "how far the hind body hangs"},
                       {"plates", 5, 3, 9, "plates of the hind body that show"},
                       {"cases", 0, 0, 1, "1 wing cases over the hind body"},
                       {"legs", 1, .5, 1.8, "leg length against the usual"},
                       {"leg_girth", .021, .012, .05, "leg radius against the length"},
                       {"jump", 0, 0, 1, "thick hind thighs"},
                       {"jaws", .09, 0, .35, "jaw length against the length"},
                       {"feelers", .42, .1, 1.2, "feeler length against the length"},
                       {"eyes", .026, .01, .07, "eye radius against the length"}},
                      {"base", "head", "abdomen", "belly", "legs", "joints", "eyes", "accent"},
                      {{"base", 0x5a2417}, {"belly", 0x3c1a12}, {"joints", 0x2a1410}, {"eyes", 0x0c0a0a}, {"accent", 0xd8a13a}}},
                      hexapod_rig,
                      hexapod_clips,
                      hexapod_motion,
                      hexapod_skin};
  return k;
}

}  // namespace tessera::body
