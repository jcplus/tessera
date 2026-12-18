// Winged archetype: birds. One standard skeleton with spread wings in the
// rest pose; span, body, wing width, neck, beak, tail and legs make the
// species.
#include <algorithm>
#include <cmath>

#include "rig.hpp"

namespace tessera::body {

namespace {

Rig winged_rig(const Design& d) {
  const double S = d.get("span"), bl = d.get("body") * S, rb = bl * .3;
  Rig r;
  r.cell = std::max(.004, S * .022);
  r.blend = rb * .5;
  const double t = r.cell * .9, legs = d.get("legs") * S;
  V3 c{0, legs + rb * .9, 0};
  int ib = r.add("body", -1, c);
  r.prim(ib, c + V3{0, -rb * .05, -bl * .32}, c + V3{0, rb * .1, bl * .25}, rb * .8, rb, "base");
  r.belly_y = c.y - rb * .2;
  // Neck and head.
  V3 nb = c + V3{0, rb * .45, bl * .3}, hc = nb + V3{0, d.get("neck") * S * .8 + rb * .25, d.get("neck") * S * .5};
  int in = r.add("neck", ib, nb), ih = r.add("head", in, hc);
  const double hr = d.get("head") * S * .45;
  r.prim(in, nb, hc, rb * .55, hr * .8, "base");
  r.prim(ih, hc, hc + V3{0, 0, hr * .25}, hr, hr * .95, "base");
  const double bk = d.get("beak") * hr * 1.6, bd = d.get("beak_depth");
  r.prim(ih, hc + V3{0, -hr * .1, hr * .8}, hc + V3{0, -hr * (.15 + .25 * bd), hr * .8 + bk}, hr * (.3 + .2 * bd), std::max(t * .5, hr * .08), "beak");
  for (double sd : {1.0, -1.0}) r.decals.push_back({hc + V3{sd * hr * .75, hr * .15, hr * .45}, hr * .25, "eyes"});
  // Wings: three plates each, chord along Z.
  const double chord = d.get("wing_width") * S;
  for (double sd : {1.0, -1.0}) {
    std::string tag = sd > 0 ? "_l" : "_r";
    V3 sh = c + V3{sd * rb * .6, rb * .45, bl * .12};
    V3 el = sh + V3{sd * S * .17, 0, -chord * .05}, wr = el + V3{sd * S * .15, 0, -chord * .1};
    V3 tip = wr + V3{sd * (S * .5 - rb * .6 - S * .32), 0, -chord * .45};
    int iw = r.add("wing" + tag, ib, sh), ifw = r.add("forewing" + tag, iw, el), ihd = r.add("hand" + tag, ifw, wr);
    V3 back{0, 0, -chord * .3};
    r.plate(iw, sh + back * .6, el + back, t, t, {0, 0, 1}, chord * .48 / t, "base");
    r.plate(ifw, el + back, wr + back, t, t, {0, 0, 1}, chord * .5 / t, "base");
    r.plate(ihd, wr + back, tip + back * .3, t, t * .9, {0, 0, 1}, chord * .42 / t, "accent");
  }
  // Tail fan, horizontal.
  const double tl = d.get("tail") * S;
  int it = r.add("tail", ib, c + V3{0, 0, -bl * .35});
  r.plate(it, c + V3{0, rb * .1, -bl * .3}, c + V3{0, rb * .05, -bl * .3 - tl}, t, t * 1.1, {1, 0, 0}, std::max(2.0, tl * .32 / t), "accent");
  // Legs.
  for (double sd : {1.0, -1.0}) {
    std::string tag = sd > 0 ? "_l" : "_r";
    V3 hip = c + V3{sd * rb * .35, -rb * .5, 0}, ankle{sd * rb * .4, legs * .25, -rb * .05};
    int il = r.add("leg" + tag, ib, hip), ift = r.add("foot" + tag, il, ankle);
    double lr = std::max(t * .7, legs * .07);
    r.prim(il, hip, ankle, lr * 1.6, lr, "legs");
    r.plate(ift, ankle, V3{ankle.x, t * .6, ankle.z + legs * .45}, t * .7, t * .7, {1, 0, 0}, std::max(1.5, legs * .15 / t), "legs");
  }
  r.axis_from = c + V3{0, 0, -bl * .4}, r.axis_to = hc;
  return r;
}

std::vector<ClipSpec> winged_clips(const Design& d, const Rig&) {
  double t = std::sqrt(d.get("span") / .3);
  return {{"idle", 3}, {"hop", .5 * t}, {"fly", .32 * t}, {"glide", 3}};
}

Frame winged_motion(const Design& d, const Rig& r, const std::string& clip, double p) {
  Frame f;
  f.rot.assign(r.bones.size(), Q{});
  auto set = [&](const std::string& name, Q q) {
    int i = r.find(name);
    if (i >= 0) f.rot[size_t(i)] = q * f.rot[size_t(i)];
  };
  const double ph = p * kTau, S = d.get("span");
  auto fold = [&]() {
    set("wing_l", yaw(1.35) * roll(-.35));
    set("wing_r", yaw(-1.35) * roll(.35));
    set("forewing_l", yaw(-2.7));
    set("forewing_r", yaw(2.7));
    set("hand_l", yaw(2.5));
    set("hand_r", yaw(-2.5));
  };
  if (clip == "fly") {
    double a = .75 * std::sin(ph), b = .35 * std::sin(ph - .7);
    set("wing_l", roll(a));
    set("wing_r", roll(-a));
    set("forewing_l", roll(b));
    set("forewing_r", roll(-b));
    set("hand_l", roll(.3 * std::sin(ph - 1.3)) * pitch(.15 * std::cos(ph)));
    set("hand_r", roll(-.3 * std::sin(ph - 1.3)) * pitch(.15 * std::cos(ph)));
    set("leg_l", pitch(1.2));
    set("leg_r", pitch(1.2));
    set("tail", pitch(.05 * std::sin(ph)));
    f.root = {0, -.04 * S * std::sin(ph), 0};
  } else if (clip == "glide") {
    double w = .04 * std::sin(ph);
    set("wing_l", roll(.1 + w));
    set("wing_r", roll(-.1 + w));
    set("leg_l", pitch(1.2));
    set("leg_r", pitch(1.2));
    set("body", roll(.08 * std::sin(ph)));
  } else if (clip == "hop") {
    fold();
    double h = std::max(0.0, std::sin(ph));
    set("leg_l", pitch(-.3 * h));
    set("leg_r", pitch(-.3 * h));
    set("body", pitch(-.1 * h));
    f.root = {0, .08 * S * h, .0};
  } else {  // idle: perched, pecking and looking around
    fold();
    double peck = std::max(0.0, std::sin(ph * 2 - 1)) * (std::sin(ph) > 0 ? 1 : 0);
    set("body", pitch(.35 * peck));
    set("neck", pitch(.5 * peck) * yaw(.5 * std::sin(ph + 2) * (1 - peck)));
    set("tail", pitch(-.2 * peck));
  }
  return f;
}

}  // namespace

const Kind& winged_kind() {
  static const Kind k{{"winged",
                      {{"span", .3, .1, 3, "wing span, metres"},
                       {"body", .45, .25, .7, "body length against the span"},
                       {"wing_width", .22, .1, .4, "wing chord against the span"},
                       {"neck", .12, .02, .5, "neck length against the span"},
                       {"head", .13, .06, .25, "head size against the span"},
                       {"beak", 1, .3, 3, "beak length against the head"},
                       {"beak_depth", .4, 0, 1, "0 slender beak, 1 deep beak"},
                       {"tail", .32, .1, .7, "tail length against the span"},
                       {"legs", .14, .05, .6, "leg length against the span"}},
                      {"base", "belly", "accent", "beak", "legs", "eyes"},
                      {{"base", 0x7a5b3e}, {"belly", 0xd8c4a4}, {"accent", 0x4b3a2a}, {"beak", 0x3b3430}, {"legs", 0x6b5a4a}, {"eyes", 0x121212}}},
                      winged_rig,
                      winged_clips,
                      winged_motion};
  return k;
}

}  // namespace tessera::body
