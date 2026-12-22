// Biped archetype: people. One standard skeleton; height, muscle, fat,
// figure, stoop, head and leg proportions reshape it.
#include <algorithm>
#include <cmath>

#include "rig.hpp"

namespace tessera::body {

namespace {

V3 up_dir(double lean) { return {0, std::cos(lean), std::sin(lean)}; }

Rig biped_rig(const Design& d) {
  const double s = d.get("height") / 1.75, L = d.get("legs"), hd = d.get("head");
  const double b = d.get("build"), w = d.get("weight"), f = d.get("figure"), stoop = d.get("stoop"), hair = d.get("hair");
  Rig r;
  r.cell = .024 * s;
  r.blend = .035 * s;
  const double ankle = .08 * s, hipY = ankle + .85 * L * s, kneeY = ankle + .42 * L * s;
  const double hx = (.075 + .02 * f + .01 * w) * s;
  // Spine chain, bent forward by the stoop.
  V3 pelvis{0, hipY, 0};
  V3 spine = pelvis + up_dir(stoop * .05) * (.12 * s);
  V3 chest = spine + up_dir(stoop * .3) * (.18 * s);
  V3 neck = chest + up_dir(stoop * .62) * (.22 * s);
  V3 head = neck + up_dir(stoop * .8) * (.08 * s);
  int ip = r.add("pelvis", -1, pelvis), is = r.add("spine", ip, spine), ic = r.add("chest", is, chest);
  int in = r.add("neck", ic, neck), ih = r.add("head", in, head);

  // Torso: hips, waist and chest as broad plates.
  const V3 X{1, 0, 0};
  double hip_r = (.1 + .015 * w + .01 * f) * s;
  r.prim(ip, {-hx * .55, hipY - .015 * s, -.005 * s}, {hx * .55, hipY - .015 * s, -.005 * s}, hip_r, hip_r, "trousers");
  double waist_d = (.09 + .055 * w - .008 * f) * s, waist_w = (.13 + .045 * w - .022 * f + .01 * b) * s;
  r.plate(is, pelvis + V3{0, .02 * s, .005 * s}, chest, waist_d, waist_d * (.98 - .06 * w), X, waist_w / waist_d, "shirt");
  V3 top = chest + (neck - chest) * .72;
  double chest_d = (.098 + .02 * b + .02 * w) * s, chest_w = (.15 + .03 * b - .025 * f + .01 * w) * s;
  r.plate(ic, chest, top, chest_d, chest_d * .82, X, chest_w / chest_d, "shirt");
  if (f > .2)
    for (double side : {-1.0, 1.0}) {
      V3 c = chest + up_dir(stoop * .3) * (.065 * s) + V3{side * .07 * s, 0, chest_d * .62};
      r.prim(ic, c, c + V3{0, -.01 * s, .012 * s}, .055 * f * s, .05 * f * s, "shirt");
    }
  // Neck and head.
  r.prim(in, neck - (neck - chest) * .15, head + V3{0, .02 * s, 0}, (.052 + .014 * b) * s, .047 * s, "skin");
  const double hr = .1 * hd * s;
  V3 face = up_dir(stoop * .35);  // the head tilts less than the neck
  V3 hc = head + face * (hr * 1.05) + V3{0, 0, .012 * s};
  r.prim(ih, hc - face * (hr * .18), hc + face * (hr * .22), hr, hr * .93, "skin");
  r.prim(ih, hc + V3{0, -.4 * hr, .3 * hr}, hc + V3{0, -.78 * hr, .56 * hr}, hr * .5, hr * .33, "skin");
  r.prim(ih, hc + V3{0, .02 * hr, .9 * hr}, hc + V3{0, -.24 * hr, 1.07 * hr}, hr * .12, hr * .17, "skin");
  for (double side : {-1.0, 1.0}) {
    r.prim(ih, hc + V3{side * .93 * hr, -.05 * hr, -.05 * hr}, hc + V3{side * .97 * hr, -.2 * hr, -.08 * hr}, hr * .16, hr * .13, "skin");
    r.decals.push_back({hc + V3{side * .36 * hr, .14 * hr, .9 * hr}, .19 * hr, "eyes"});
  }
  if (hair > .05) {
    double hr2 = hr * (1.04 + .1 * hair);
    r.prim(ih, hc + V3{0, .3 * hr, -.2 * hr}, hc + V3{0, -.3 * hr - 1.1 * hr * hair, -.42 * hr}, hr2, hr2 * (.95 - .2 * hair), "hair");
    // Hairline: the face stays bare.
    r.prims.back().cut = true;
    r.prims.back().cut_at = hc + V3{0, .32 * hr, .3 * hr};
    r.prims.back().cut_n = unit(V3{0, -.45, 1});
  }

  // Arms, slightly away from the body so the skin stays apart.
  const double sx = (.17 + .02 * b - .03 * f + .012 * w) * s;
  for (double side : {1.0, -1.0}) {
    const char* tag = side > 0 ? "_l" : "_r";
    V3 sh = top + V3{side * sx, -.035 * s, -.012 * s};
    V3 el = sh + V3{side * .05 * s, -.29 * s, -.012 * s};
    V3 wr = el + V3{side * .045 * s, -.25 * s, .022 * s};
    V3 tip = wr + V3{side * .015 * s, -.16 * s, .018 * s};
    int iu = r.add(std::string("upperarm") + tag, ic, sh), ifo = r.add(std::string("forearm") + tag, iu, el);
    int ihn = r.add(std::string("hand") + tag, ifo, wr);
    double ua = (.05 + .022 * b + .012 * w) * s;
    r.prim(iu, sh, el, ua, ua * .8, "shirt");
    r.prim(ifo, el, wr, ua * .8, (.03 + .008 * b) * s, d.get("sleeves") > .5 ? "sleeves" : "skin");
    r.plate(ihn, wr, tip, .02 * s, .018 * s, {0, 0, 1}, 1.9, "skin");
  }
  // Legs, a little apart at the feet.
  for (double side : {1.0, -1.0}) {
    const char* tag = side > 0 ? "_l" : "_r";
    V3 hp{side * hx, hipY, 0}, kn{side * (hx + .012 * s), kneeY, .012 * s}, an{side * (hx + .026 * s), ankle, -.012 * s};
    int it = r.add(std::string("thigh") + tag, ip, hp), ish = r.add(std::string("shin") + tag, it, kn);
    int ift = r.add(std::string("foot") + tag, ish, an);
    double th = (.078 + .02 * b + .025 * w + .012 * f) * s;
    r.prim(it, hp + V3{0, .03 * s, 0}, kn, th, th * .66, "trousers");
    r.prim(ish, kn, an + V3{0, .02 * s, 0}, th * .66, .038 * s, "trousers");
    r.prim(ift, an + V3{0, -.035 * s, -.035 * s}, an + V3{0, -.05 * s, .17 * s}, .042 * s, .036 * s, "shoes");
  }
  r.axis_from = pelvis, r.axis_to = head;
  return r;
}

std::vector<ClipSpec> biped_clips(const Design& d, const Rig&) {
  double t = std::sqrt(d.get("height") / 1.75) * (1 + .25 * d.get("stoop"));
  return {{"idle", 4}, {"walk", 1.05 * t}, {"run", .68 * t}, {"work", 1.6}, {"wave", 1.2}, {"sit", 4}, {"lie", 4}, {"ride", 1}};
}

Frame biped_motion(const Design& d, const Rig& r, const std::string& clip, double p) {
  Frame f;
  f.rot.assign(r.bones.size(), Q{});
  auto set = [&](const char* name, Q q) {
    int i = r.find(name);
    if (i >= 0) f.rot[size_t(i)] = q * f.rot[size_t(i)];
  };
  const double s = d.get("height") / 1.75, ph = p * kTau, old = d.get("stoop");
  auto gait = [&](double A, double knee, double arm, double elbow, double lean, double bob) {
    for (int side = 0; side < 2; ++side) {
      double sgn = side ? -1 : 1, swing = std::sin(ph) * sgn, lift = std::max(0.0, std::cos(ph) * sgn);
      const char* t = side ? "_r" : "_l";
      double thigh = -A * swing, shin = knee * (.12 + lift);
      set((std::string("thigh") + t).c_str(), pitch(thigh));
      set((std::string("shin") + t).c_str(), pitch(shin));
      set((std::string("foot") + t).c_str(), pitch(-(thigh + shin) * .55));
      set((std::string("upperarm") + t).c_str(), pitch(arm * swing) * roll(sgn * .06));
      set((std::string("forearm") + t).c_str(), pitch(-elbow * (1 + .3 * swing)));
    }
    set("pelvis", yaw(.08 * std::sin(ph)));
    set("spine", pitch(lean) * yaw(-.05 * std::sin(ph)));
    set("chest", yaw(-.07 * std::sin(ph)));
    f.root = {0, bob * s * std::cos(2 * ph) - bob * .6 * s, 0};
  };
  if (clip == "walk") gait(.42 * (1 - .4 * old), .55, .32 * (1 - .5 * old), .18, .03, .022);
  else if (clip == "run") gait(.8, 1.25, .7, 1.25, .2, .045);
  else if (clip == "work") {
    double c = std::sin(ph);
    set("spine", pitch(.25 + .15 * c));
    set("chest", pitch(.1 + .1 * c));
    for (const char* t : {"_l", "_r"}) {
      set((std::string("upperarm") + t).c_str(), pitch(-1.0 + .55 * c));
      set((std::string("forearm") + t).c_str(), pitch(-.55 - .2 * c));
      set((std::string("thigh") + t).c_str(), pitch(-.18));
      set((std::string("shin") + t).c_str(), pitch(.32));
      set((std::string("foot") + t).c_str(), pitch(-.14));
    }
    f.root = {0, -.03 * s, 0};
  } else if (clip == "wave") {
    set("upperarm_r", roll(-2.5));
    set("forearm_r", roll(.35 * std::sin(2 * ph)) * pitch(-.3));
    set("upperarm_l", roll(.06));
    set("head", yaw(-.15));
  } else if (clip == "sit") {  // seated on something knee high
    double breath = .02 * std::sin(ph);
    for (const char* t : {"_l", "_r"}) {
      set((std::string("thigh") + t).c_str(), pitch(-1.5));
      set((std::string("shin") + t).c_str(), pitch(1.5));
      set((std::string("upperarm") + t).c_str(), pitch(-.45));
      set((std::string("forearm") + t).c_str(), pitch(-.8));
    }
    set("chest", pitch(breath));
    double hip = r.bones[0].head.y, knee = r.bones[size_t(r.find("shin_l"))].head.y;
    f.root = {0, -(hip - knee) * .98, -.04 * s};
  } else if (clip == "lie") {  // on the back, arms and legs a little apart
    set("pelvis", pitch(-kTau / 4));
    set("chest", pitch(.02 * std::sin(ph)));
    for (double side : {1.0, -1.0}) {
      const char* t = side > 0 ? "_l" : "_r";
      set((std::string("upperarm") + t).c_str(), roll(side * .12));
      set((std::string("forearm") + t).c_str(), pitch(-.25));
      set((std::string("thigh") + t).c_str(), roll(side * .1));
      set((std::string("foot") + t).c_str(), pitch(.5));
    }
    f.root = {0, -(r.bones[0].head.y - .13 * s), 0};
  } else if (clip == "ride") {  // astride at a gallop, weight in the stirrups, hands forward
    const double beat = std::sin(ph);
    set("pelvis", pitch(.2 + .05 * beat));
    set("spine", pitch(.38 + .05 * beat));
    set("chest", pitch(.18));
    set("neck", pitch(-.3));
    set("head", pitch(-.3 - .06 * beat));
    for (double side : {1.0, -1.0}) {
      const std::string t = side > 0 ? "_l" : "_r";
      set(("thigh" + t).c_str(), yaw(side * .86) * pitch(-1.12));
      // The shin hangs down the flank, not in towards the other: it undoes the
      // turn of the thigh before it bends.
      set(("shin" + t).c_str(), pitch(1.12) * yaw(-side * .86) * roll(side * .1) * pitch(.34 - .07 * beat));
      set(("foot" + t).c_str(), pitch(-.42 + .07 * beat));
      set(("upperarm" + t).c_str(), pitch(-.85 + .06 * beat) * roll(side * .05));
      set(("forearm" + t).c_str(), pitch(-.95 - .08 * beat));
    }
    // The seat stays at the origin: whoever sets the rider down sets the seat.
    f.root = {0, -r.bones[0].head.y, 0};
  } else {  // idle: breathing, weight shift, a look around
    double breath = std::sin(ph * 4);
    set("chest", pitch(.02 * breath));
    set("pelvis", roll(.03 * std::sin(ph)));
    set("spine", roll(-.03 * std::sin(ph)));
    set("head", yaw(.35 * std::sin(ph + 1)) * pitch(.05 * std::sin(ph * 2)));
    set("upperarm_l", roll(.07 + .02 * breath));
    set("upperarm_r", roll(-.07 - .02 * breath));
    set("forearm_l", pitch(-.12));
    set("forearm_r", pitch(-.12));
  }
  return f;
}

}  // namespace

const Kind& biped_kind() {
  static const Kind k{{"biped",
                      {{"height", 1.75, .9, 2.2, "standing height in metres"},
                       {"build", .5, 0, 1, "muscle: 0 slight, 1 strong (shoulders, arms, thighs)"},
                       {"weight", .35, 0, 1, "body fat: belly, waist and softer limbs"},
                       {"figure", 0, 0, 1, "0 masculine to 1 feminine: narrower shoulders and waist, wider hips, chest"},
                       {"stoop", 0, 0, 1, "forward curve of the upper spine and a shorter step, as with age"},
                       {"head", 1, .8, 1.4, "head size against the body (children above 1)"},
                       {"legs", 1, .85, 1.15, "leg length against the body"},
                       {"hair", .45, 0, 1, "hair volume: 0 bald, 1 long"},
                       {"sleeves", 1, 0, 1, "1 long sleeves, 0 bare forearms"}},
                      {"skin", "hair", "eyes", "shirt", "sleeves", "trousers", "shoes"},
                      {{"skin", 0xd5a27c}, {"hair", 0x3b2a1e}, {"eyes", 0x1d1a18}, {"shirt", 0x6d7f99}, {"trousers", 0x4a4f5a}, {"shoes", 0x2a2522}}},
                      biped_rig,
                      biped_clips,
                      biped_motion};
  return k;
}

}  // namespace tessera::body
