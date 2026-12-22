// Quadruped archetype: four-legged animals. One standard skeleton; body
// length, height and girth, legs, neck, head and snout, ears, tail, wool,
// horns, antlers and hooves make the species.
#include <algorithm>
#include <cmath>

#include "rig.hpp"

namespace tessera::body {

namespace {

Rig quadruped_rig(const Design& d) {
  const double L = d.get("length"), H = d.get("height"), R = d.get("girth") * L;
  const double wool = d.get("wool"), legr = d.get("legs") * L, hoof = d.get("hooves");
  Rig r;
  r.cell = std::clamp(L * .028, .008, .045);
  r.blend = R * .35;
  const double RB = R * (1 + .25 * wool);
  const double by = std::max(H - RB, RB * 1.3);  // body axis height
  V3 hips{0, by, -L / 2}, mid{0, by + R * .04, 0}, shoulder{0, by + R * .08, L / 2};
  int ip = r.add("pelvis", -1, hips), ic = r.add("chest", ip, mid);
  r.prim(ip, hips + V3{0, 0, -R * .1}, mid, RB * .92, RB, "base");
  r.prim(ic, mid, shoulder, RB, RB * .95, "base");
  r.belly_y = by - R * .35;

  // Neck and head.
  const double raise = d.get("neck_raise") * 1.35, N = std::max(d.get("neck") * L, R * .6);
  V3 ndir{0, std::sin(raise), std::cos(raise)};
  V3 nb = shoulder + V3{0, RB * .25, RB * .5};
  V3 hb = nb + ndir * N;
  int in = r.add("neck", ic, nb), ih = r.add("head", in, hb);
  const double nr = R * (.5 + .25 * wool) * d.get("neck_girth");
  r.prim(in, nb - ndir * (R * .3), hb, nr, nr * .72, "base");
  const double Hl = d.get("head") * L, hr = Hl * .3, snout = d.get("snout");
  double tilt = .25 + .55 * d.get("neck_raise");
  V3 hdir{0, -std::sin(tilt), std::cos(tilt)};
  V3 skull = hb + V3{0, hr * .35, 0} + hdir * (hr * .55);
  V3 tip = skull + hdir * (Hl * (.2 + .65 * snout));
  r.prim(ih, skull - hdir * (hr * .3), skull + hdir * (hr * .2), hr, hr * .95, "face");
  r.prim(ih, skull, tip, hr * .82, hr * (.32 + .3 * (1 - snout)), "face");
  r.decals.push_back({tip + hdir * (hr * .2), hr * (.25 + .12 * (1 - snout)), "nose"});
  V3 side_up{0, std::cos(tilt), std::sin(tilt)};
  for (double sd : {1.0, -1.0}) r.decals.push_back({skull + V3{sd * hr * .72, 0, 0} + side_up * (hr * .35) + hdir * (hr * .45), hr * .2, "eyes"});
  // Ears: thin plates, upright or hanging.
  const double E = d.get("ears") * Hl, droop = d.get("ear_droop");
  if (E > r.cell)
    for (double sd : {1.0, -1.0}) {
      V3 base = skull + V3{sd * hr * .6, 0, 0} + side_up * (hr * .72) - hdir * (hr * .25);
      V3 dir = unit(V3{sd * (.3 + .7 * droop), 1 - 1.7 * droop, -.25});
      double t = std::max(r.cell * .9, E * .06);
      r.plate(ih, base, base + dir * E, t, t * .7, hdir, std::max(1.5, E * .34 / t), "face");
    }
  // Horns and antlers.
  const double horn = d.get("horns") * L;
  if (horn > r.cell)
    for (double sd : {1.0, -1.0}) {
      V3 base = skull + V3{sd * hr * .5, 0, 0} + side_up * (hr * .8) - hdir * (hr * .3);
      V3 m = base + V3{sd * horn * .55, horn * .3, -horn * .1};
      r.prim(ih, base, m, horn * .16, horn * .1, "horn");
      r.prim(ih, m, m + V3{sd * horn * .2, horn * .5, horn * .25}, horn * .1, std::max(r.cell * .5, horn * .04), "horn");
    }
  const double ant = d.get("antlers") * L * .55;
  if (ant > r.cell)
    for (double sd : {1.0, -1.0}) {
      double t = std::max(r.cell * .6, ant * .045);
      V3 base = skull + V3{sd * hr * .45, 0, 0} + side_up * (hr * .85) - hdir * (hr * .35);
      V3 a = base + V3{sd * ant * .25, ant * .45, -ant * .2}, b = a + V3{sd * ant * .15, ant * .45, ant * .05};
      r.prim(ih, base, a, t * 1.3, t, "horn");
      r.prim(ih, a, b, t, t * .7, "horn");
      r.prim(ih, base + (a - base) * .4, base + (a - base) * .4 + V3{sd * ant * .05, ant * .3, ant * .3}, t * .8, t * .5, "horn");
      r.prim(ih, a + (b - a) * .5, a + (b - a) * .5 + V3{sd * ant * .25, ant * .25, ant * .1}, t * .7, t * .5, "horn");
    }

  // Tail: three segments.
  const double T = d.get("tail") * L, tb = std::max(d.get("tail_bush") * L, r.cell * .6);
  if (T > r.cell) {
    V3 dir = unit(V3{0, -.35 + .2 * std::min(1.0, T / L), -1});
    V3 t0 = hips + V3{0, RB * .55, -RB * .7};
    int parent = ip;
    V3 at = t0;
    for (int i = 0; i < 3; ++i) {
      int it = r.add("tail" + std::to_string(i + 1), parent, at);
      V3 next = at + dir * (T / 3);
      double ra = tb * (i == 0 ? .7 : i == 1 ? 1 : .9), rb = tb * (i == 0 ? 1 : i == 1 ? .9 : .45);
      r.prim(it, at, next, ra, rb, "base");
      at = next, parent = it;
      dir = unit(dir + V3{0, -.25, 0});
    }
  }

  // Legs: upper, lower, foot. Front legs hang from the chest, hind legs
  // from the pelvis; the hind knee points forward and the hock back.
  for (int front = 0; front < 2; ++front)
    for (double sd : {1.0, -1.0}) {
      std::string tag = std::string(front ? "f" : "h") + (sd > 0 ? "_l" : "_r");
      double z = front ? L / 2 - R * .25 : -L / 2 + R * .2;
      V3 top{sd * RB * .55, by - R * .2, z};
      double len = top.y;
      V3 knee = top + V3{0, -len * .45, front ? -len * .04 : len * .08};
      V3 low = top + V3{0, -len * .85, front ? 0 : -len * .06};
      V3 toe = V3{low.x, 0, low.z + (hoof > .5 ? legr * .4 : legr * 1.3)};
      int iu = r.add("upper" + tag, front ? ic : ip, top), il = r.add("lower" + tag, iu, knee), ift = r.add("foot" + tag, il, low);
      double up_r = legr * (front ? 1.6 : 2.1) * (1 + .3 * wool);
      r.prim(iu, top + V3{0, R * .25, 0}, knee, up_r, legr * 1.05, "base");
      r.prim(il, knee, low, legr * 1.05, legr * .75, "legs");
      if (hoof > .5) r.prim(ift, low, V3{toe.x, legr * .6, toe.z}, legr * .75, legr * .9, "hoof");
      else r.prim(ift, low, V3{toe.x, legr * .85, toe.z}, legr * .8, legr * .95, "legs");
    }
  r.axis_from = hips, r.axis_to = shoulder;
  return r;
}

std::vector<ClipSpec> quadruped_clips(const Design& d, const Rig&) {
  double t = std::sqrt(std::max(.1, d.get("height")) / .9);
  return {{"idle", 5}, {"walk", 1.0 * t}, {"trot", .62 * t}, {"run", .46 * t}, {"graze", 4}, {"gallop", .36 * t}};
}

// The transverse gallop of horses and cattle: hind, hind, fore, fore, then all
// four in the air. Each foot is put where it has to be and the leg solved for
// it, so a foot on the ground stays where it was set down while the body goes
// over it, provided the body goes gallop_stride metres in one loop.
void gallop(const Design& d, const Rig& r, double p, Frame& f) {
  const double H = d.get("height"), stride = gallop_stride(H);
  const double reach = stride * kGallopStance;  // m the body goes over a planted foot
  const double nod = .07 * std::sin(kTau * (p - .1));
  f.root = {0, -.085 * H + .028 * H * std::cos(kTau * (p - .86)), 0};
  const int hips = r.find("pelvis");
  if (hips >= 0) f.rot[size_t(hips)] = pitch(nod);
  const V3 about = r.bones[size_t(std::max(0, hips))].head;
  const struct { const char* tag; double strikes; bool fore; } legs[] = {
      {"h_l", kGallopStrike[0], false}, {"h_r", kGallopStrike[1], false}, {"f_l", kGallopStrike[2], true}, {"f_r", kGallopStrike[3], true}};
  for (const auto& leg : legs) {
    const std::string tag = leg.tag;
    const int iu = r.find("upper" + tag), il = r.find("lower" + tag), it = r.find("foot" + tag);
    if (iu < 0 || il < 0 || it < 0) continue;
    const V3 top = r.bones[size_t(iu)].head, knee = r.bones[size_t(il)].head, low = r.bones[size_t(it)].head;
    const double since = p - leg.strikes - std::floor(p - leg.strikes);
    double ahead, up = 0, curl = 0;
    if (since < kGallopStance) ahead = reach * (.5 - since / kGallopStance);
    else {
      const double s = (since - kGallopStance) / (1 - kGallopStance);
      ahead = reach * (-.5 + s * s * (3 - 2 * s));
      up = H * (leg.fore ? .2 : .17) * std::sin(M_PI * s);
      curl = std::sin(M_PI * s);
    }
    // Where the hip or shoulder is now, and where the pastern has to be.
    const V3 arm = top - about;
    const V3 now = about + f.root + V3{arm.x, arm.y * std::cos(nod) - arm.z * std::sin(nod), arm.y * std::sin(nod) + arm.z * std::cos(nod)};
    const double dz = low.z + ahead - now.z, dy = low.y + up - now.y;
    const double a = std::hypot(knee.y - top.y, knee.z - top.z), b = std::hypot(low.y - knee.y, low.z - knee.z);
    const double far = clamp(std::hypot(dy, dz), std::fabs(a - b) + 1e-3, (a + b) * .999);
    const double toward = std::atan2(dz, -dy);
    const double first = toward + (leg.fore ? 1 : -1) * std::acos(clamp((a * a + far * far - b * b) / (2 * a * far), -1, 1));
    const V3 mid{0, now.y - a * std::cos(first), now.z + a * std::sin(first)};
    const double second = std::atan2(now.z + far * std::sin(toward) - mid.z, -(now.y - far * std::cos(toward) - mid.y));
    const double rest1 = std::atan2(knee.z - top.z, top.y - knee.y), rest2 = std::atan2(low.z - knee.z, knee.y - low.y);
    // A positive pitch turns a hanging bone backwards.
    const double u = -(first - rest1) - nod, l = -(second - rest2) - nod - u;
    f.rot[size_t(iu)] = pitch(u);
    f.rot[size_t(il)] = pitch(l);
    f.rot[size_t(it)] = pitch(-(nod + u + l) + (leg.fore ? .8 : .6) * curl);
  }
}

Frame quadruped_motion(const Design& d, const Rig& r, const std::string& clip, double p) {
  Frame f;
  f.rot.assign(r.bones.size(), Q{});
  auto set = [&](const std::string& name, Q q) {
    int i = r.find(name);
    if (i >= 0) f.rot[size_t(i)] = q * f.rot[size_t(i)];
  };
  const double ph = p * kTau, H = d.get("height");
  // Leg phases (hind left, front left, hind right, front right).
  auto legs = [&](double hl, double fl, double hr, double fr, double A, double B) {
    const std::pair<const char*, double> ph4[] = {{"h_l", hl}, {"f_l", fl}, {"h_r", hr}, {"f_r", fr}};
    for (auto& [tag, off] : ph4) {
      double a = kTau * (p - off), swing = std::sin(a), lift = std::max(0.0, std::cos(a));
      bool front = tag[0] == 'f';
      double upper = -A * swing, lower = B * lift * (front ? 1 : -.8);
      set(std::string("upper") + tag, pitch(upper));
      set(std::string("lower") + tag, pitch(lower));
      set(std::string("foot") + tag, pitch(-(upper + lower) * .6 + (front ? .25 * B * lift : 0)));
    }
  };
  auto tail = [&](double amp, double speed) {
    for (int i = 1; i <= 3; ++i) set("tail" + std::to_string(i), yaw(amp * std::sin(ph * speed - i * .7)));
  };
  if (clip == "gallop") {
    gallop(d, r, p, f);
    // The neck reaches forward and pumps once a stride; the head stays level.
    set("neck", pitch(.3 + .14 * std::sin(kTau * (p - .35))));
    set("head", pitch(-.24 - .09 * std::sin(kTau * (p - .35))));
    tail(.08, 1);
    for (int i = 1; i <= 3; ++i) set("tail" + std::to_string(i), pitch(-.3));
  } else if (clip == "walk") {
    legs(0, .25, .5, .75, .32, .55);
    set("neck", pitch(.06 * std::sin(2 * ph)));
    tail(.15, 1);
    f.root = {0, .012 * H * std::cos(2 * ph), 0};
  } else if (clip == "trot") {
    legs(.5, 0, 0, .5, .45, .8);
    set("neck", pitch(.04 * std::sin(2 * ph)));
    tail(.2, 2);
    f.root = {0, .03 * H * std::abs(std::cos(ph)) - .015 * H, 0};
  } else if (clip == "run") {  // rotary gallop
    legs(.55, .05, .62, .15, .7, 1.1);
    set("pelvis", pitch(.1 * std::sin(ph)));
    set("chest", pitch(-.12 * std::sin(ph)));
    set("neck", pitch(-.2 + .12 * std::sin(ph + 1)));
    tail(.1, 1);
    for (int i = 1; i <= 3; ++i) set("tail" + std::to_string(i), pitch(-.25));
    f.root = {0, .06 * H * std::sin(ph) - .02 * H, 0};
  } else if (clip == "graze") {
    double down = .55 + 1.1 * d.get("neck_raise");
    set("neck", pitch(down + .04 * std::sin(ph * 3)));
    set("head", pitch(.35) * yaw(.12 * std::sin(ph)));
    set("upper" + std::string("f_l"), pitch(-.12));
    set("upper" + std::string("f_r"), pitch(.08));
    tail(.25, 2);
  } else {  // idle: looking around, tail flicks
    set("neck", yaw(.3 * std::sin(ph)) * pitch(-.08 * std::sin(ph * 2)));
    set("head", pitch(.05 * std::sin(ph * 3)));
    tail(.3, 3);
    set("chest", pitch(.015 * std::sin(ph * 5)));
  }
  return f;
}

}  // namespace

const Kind& quadruped_kind() {
  static const Kind k{{"quadruped",
                      {{"length", .9, .15, 3, "body length from hips to shoulders, metres"},
                       {"height", .9, .1, 2.2, "height at the shoulders, metres"},
                       {"girth", .27, .12, .5, "body radius against the length"},
                       {"legs", .055, .02, .12, "leg radius against the length"},
                       {"neck", .4, .1, .9, "neck length against the body length"},
                       {"neck_raise", .55, 0, 1, "neck angle: 0 level, 1 upright"},
                       {"neck_girth", 1, .6, 2, "neck thickness against the usual"},
                       {"head", .36, .15, .7, "head length against the body length"},
                       {"snout", .55, 0, 1, "0 flat face, 1 long muzzle"},
                       {"ears", .35, 0, .9, "ear length against the head"},
                       {"ear_droop", 0, 0, 1, "0 upright ears, 1 hanging ears"},
                       {"tail", .4, 0, 1.4, "tail length against the body length"},
                       {"tail_bush", .04, .01, .15, "tail radius against the body length"},
                       {"wool", 0, 0, 1, "thick coat on body, neck and upper legs"},
                       {"horns", 0, 0, .4, "horn length against the body length"},
                       {"antlers", 0, 0, 1, "antler size"},
                       {"hooves", 0, 0, 1, "1 hooves, 0 paws"}},
                      {"base", "belly", "accent", "face", "legs", "hoof", "nose", "eyes", "horn"},
                      {{"base", 0x8a6a4a}, {"belly", 0xcdb89a}, {"accent", 0x3a302a}, {"hoof", 0x2a2420}, {"nose", 0x1e1a18}, {"eyes", 0x141210}, {"horn", 0xd9cdb4}}},
                      quadruped_rig,
                      quadruped_clips,
                      quadruped_motion};
  return k;
}

}  // namespace tessera::body
