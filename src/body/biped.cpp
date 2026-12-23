// Biped archetype: people. The body comes from the measured human; here are
// its parameters and its motions, told from standing at ease with the arms
// down.
#include <algorithm>
#include <cmath>

#include "human.hpp"

namespace tessera::body {

namespace {

Rig biped_rig(const Design& d) { return human_of(d)->rig; }
Mesh biped_skin(const Design& d, int level) { return dress(d, *human_of(d), level); }

std::vector<ClipSpec> biped_clips(const Design& d, const Rig&) {
  double t = std::sqrt(stature_of(d) / 1.75) * (1 + .25 * d.get("kyphosis"));
  return {{"idle", 4}, {"walk", 1.05 * t}, {"run", .68 * t}, {"work", 1.6}, {"wave", 1.2}, {"sit", 4}, {"lie", 4}, {"ride", 1}};
}

Frame biped_motion(const Design& d, const Rig& r, const std::string& clip, double p) {
  Frame f;
  f.rot.assign(r.bones.size(), Q{});
  auto set = [&](const char* name, Q q) {
    int i = r.find(name);
    if (i >= 0) f.rot[size_t(i)] = q * f.rot[size_t(i)];
  };
  const double s = stature_of(d) / 1.75, ph = p * kTau, old = d.get("kyphosis");
  // How far the pelvis sinks when the legs bend and the soles stay put.
  auto sink = [&](double thigh, double shin) {
    const V3 a = r.bones[size_t(r.find("thigh_l"))].head, b = r.bones[size_t(r.find("shin_l"))].head, c = r.bones[size_t(r.find("foot_l"))].head;
    return c.y - a.y - turn(pitch(thigh), b - a).y - turn(pitch(thigh + shin), c - b).y;
  };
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
    f.root = {0, bob * s * (1 - .8 * old) * (std::cos(2 * ph) - .6), 0};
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
    f.root = {0, sink(-.18, .32), 0};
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
    f.root = {0, sink(-1.5, 1.5), -.04 * s};
  } else if (clip == "lie") {  // on the back, arms and legs a little apart
    set("pelvis", pitch(-kTau / 4));
    set("chest", pitch(.02 * std::sin(ph)));
    for (double side : {1.0, -1.0}) {
      const char* t = side > 0 ? "_l" : "_r";
      set((std::string("upperarm") + t).c_str(), roll(side * .12));
      set((std::string("forearm") + t).c_str(), pitch(-.25));
      set((std::string("thigh") + t).c_str(), pitch(-.035) * roll(side * .1));
      set((std::string("foot") + t).c_str(), pitch(.5));
    }
    double back = 0;
    for (const Point& p : human_of(d)->points[2])
      if (p.arm <= 0) back = std::max(back, r.bones[0].head.z - p.p.z);
    f.root = {0, back + .008 * s - r.bones[0].head.y, 0};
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
                      {{"sex", 0, 0, 1, "0 a man's measurements, 1 a woman's, anything between"},
                       {"age", 30, 2, 100, "years: the averages of that age for height, waist, weight, head and limbs"},
                       {"height", 0, 0, 2.6, "standing straight, metres; 0 the average of the sex and age"},
                       {"weight", .35, 0, 1, "how heavy among people of the same sex, age and height: 0 the lightest twentieth, .5 the middle, 1 the heaviest twentieth"},
                       {"muscle", .5, 0, 1, "0 slight, .5 usual, 1 strong: neck, chest, shoulders, arms, thighs, calves"},
                       {"bust", .5, 0, 1, "chest against the ribs below it, .5 the average of the sex"},
                       {"waist", 1, .6, 1.8, "girth of the waist against the average"},
                       {"hip", 1, .7, 1.6, "girth of the hips against the average"},
                       {"shoulder", 1, .75, 1.35, "breadth of the shoulders against the average"},
                       {"kyphosis", 0, 0, 1, "forward bend of the upper back, and a shorter step"},
                       {"wrinkle", 0, 0, 1, "creases of the face on top of those of the age"},
                       {"hair", .45, 0, 1, "how full the hair is: 0 none, 1 thick"},
                       {"hair_length", .05, .01, .6, "metres"},
                       {"bald", 0, 0, 1, "how far the hair has gone from the brow and the crown"},
                       {"sleeves", 1, 0, 1, "1 long sleeves, 0 bare forearms"},
                       {"clothes", 1, 0, 1, "1 shirt, trousers and shoes, 0 underwear"},
                       {"head", 1, .7, 1.6, "size of the head against the average"},
                       {"belly", 0, -.05, .25, "metres the belly stands out more"},
                       {"upperarm_l", 1, .3, 2, "length against the average"},
                       {"upperarm_r", 1, .3, 2, "length against the average"},
                       {"forearm_l", 1, .3, 2, "length against the average"},
                       {"forearm_r", 1, .3, 2, "length against the average"},
                       {"thigh_l", 1, .3, 2, "length against the average"},
                       {"thigh_r", 1, .3, 2, "length against the average"},
                       {"shin_l", 1, .3, 2, "length against the average"},
                       {"shin_r", 1, .3, 2, "length against the average"},
                       {"hand_l", 1, .4, 2.5, "size against the average"},
                       {"hand_r", 1, .4, 2.5, "size against the average"},
                       {"foot_l", 1, .4, 2.5, "size against the average"},
                       {"foot_r", 1, .4, 2.5, "size against the average"},
                       {"upperarm_bulk_l", 1, .5, 2.5, "thickness against the average"},
                       {"upperarm_bulk_r", 1, .5, 2.5, "thickness against the average"},
                       {"forearm_bulk_l", 1, .5, 2.5, "thickness against the average"},
                       {"forearm_bulk_r", 1, .5, 2.5, "thickness against the average"},
                       {"thigh_bulk_l", 1, .5, 2.5, "thickness against the average"},
                       {"thigh_bulk_r", 1, .5, 2.5, "thickness against the average"},
                       {"shin_bulk_l", 1, .5, 2.5, "thickness against the average"},
                       {"shin_bulk_r", 1, .5, 2.5, "thickness against the average"},
                       {"face1", 0, -4, 4, "a mode of the face, in standard deviations"},
                       {"face2", 0, -4, 4, "a mode of the face, in standard deviations"},
                       {"face3", 0, -4, 4, "a mode of the face, in standard deviations"},
                       {"face4", 0, -4, 4, "a mode of the face, in standard deviations"},
                       {"face5", 0, -4, 4, "a mode of the face, in standard deviations"},
                       {"face6", 0, -4, 4, "a mode of the face, in standard deviations"}},
                      {"skin", "hair", "eyes", "shirt", "sleeves", "trousers", "shoes"},
                      {{"skin", 0xd5a27c}, {"hair", 0x3b2a1e}, {"eyes", 0x5a3a22}, {"shirt", 0x6d7f99}, {"trousers", 0x4a4f5a}, {"shoes", 0x2a2522}}},
                      biped_rig,
                      biped_clips,
                      biped_motion,
                      biped_skin};
  return k;
}

}  // namespace tessera::body
