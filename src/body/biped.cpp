// Biped archetype: people. The body comes from the measured human; here are
// its parameters and its motions, told from standing at ease with the arms
// down.
#include <algorithm>
#include <cmath>

#include "human.hpp"
#include "motion/solver.hpp"

namespace tessera::body {

namespace {

Rig biped_rig(const Design& d) { return human_of(d)->rig; }
Mesh biped_skin(const Design& d, int level) { return dress(d, *human_of(d), level); }

std::vector<ClipSpec> biped_clips(const Design& d, const Rig&) {
  std::vector<ClipSpec> all = moving_clips(d);
  all.push_back({"lie", 4}), all.push_back({"ride", 1});
  return all;
}

Frame biped_motion(const Design& d, const Rig& r, const std::string& clip, double p) {
  if (const std::vector<Frame>* made = moving_frames(d, clip)) return (*made)[size_t(std::lround(p * double(made->size()))) % made->size()];
  Frame f;
  f.rot.assign(r.bones.size(), Q{});
  auto set = [&](const char* name, Q q) {
    int i = r.find(name);
    if (i >= 0) f.rot[size_t(i)] = q * f.rot[size_t(i)];
  };
  const double s = stature_of(d) / 1.75, ph = p * kTau;
  if (clip == "lie") {  // on the back, arms and legs a little apart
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
                       {"eye_size", 1, .8, 1.4, "size of the eyes against those of the sex and age"},
                       {"nose_size", 1, .6, 1.4, "size of the nose against that of the sex and age"},
                       {"mouth_size", 1, .7, 1.3, "breadth of the mouth against that of the sex and age"},
                       {"jaw", 1, .8, 1.2, "breadth of the jaw against that of the sex and age"},
                       {"chin", 1, .6, 1.4, "how far the chin reaches down below the mouth against that of the sex and age"},
                       {"female_base", 1, 0, 1, "use the neutral female mesh for sex 1; 0 selects the legacy morph rig"},
                       {"base_face", 0, 0, 1, "1 starts with the unmodified facial proportions before individual controls"},
                       {"childlike", 0, -1, 1, "how much more of a child's face it has than others of the age: a rounder brow and cheeks, a shorter nose and jaw"},
                       {"cheeks", 0, -1, 1, "how full the cheeks are"},
                       {"hair", .45, 0, 1, "how full the hair is: 0 none, 1 thick"},
                       {"hair_length", .05, .01, .6, "metres"},
                       {"groomed", 0, 0, 1, "1 leaves only a close cap, for hair that is worked out apart"},
                       {"bald", 0, 0, 1, "how far the hair has gone from the brow and the crown"},
                       {"sleeves", 1, 0, 1, "1 long sleeves, 0 bare forearms"},
                       {"sleeve_width", 0, 0, 1, "how wide the sleeves are cut: 0 close, 1 full, gathered at the wrist"},
                       {"stripes", 0, 0, 1, "1 sleeves in bands of the colours sleeves, stripe and stripe2, 0 plain"},
                       {"boots", 0, 0, 1, "0 low shoes; above 0 boots with a thick sole, 1 up to below the knee"},
                       {"hat", 0, 0, 1, "1 a knitted cap over hair and ears, 0 none"},
                       {"hat_ears", 0, 0, 1, "how long the ears are that hang from the cap, 0 none, 1 down to the chest"},
                       {"pack", 0, 0, 1, "how big a rucksack is on the back, 0 none"},
                       {"torch", 0, 0, 1, "1 a torch on the strap of the pack over the right shoulder, 0 none"},
                       {"dress", 0, 0, 1, "1 what is above the waist and the skirt from people.wear are one piece, sewn together under a band, with tights under it; 0 a shirt and trousers"},
                       {"laced", 0, 0, 1, "1 shoes and boots with a cap, a tongue, laces, a welt and a heel, 0 plain"},
                       {"patches", 0, 0, 1, "how much of the clothes is mended: patches of other stuff with their stitches"},
                       {"soiled", 0, 0, 1, "how dirty the clothes are"},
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
                      {"skin", "hair", "eyes", "shirt", "sleeves", "trousers", "shoes", "stripe", "stripe2", "hat", "pack", "pack_trim"},
                      {{"skin", 0xd5a27c}, {"hair", 0x3b2a1e}, {"eyes", 0x5a3a22}, {"shirt", 0x6d7f99}, {"trousers", 0x4a4f5a}, {"shoes", 0x2a2522}, {"stripe", 0x9c5a3c}, {"stripe2", 0xd8ccb4}, {"hat", 0x6b5a4c}, {"pack", 0x4a4d48}, {"pack_trim", 0xb98a35}}},
                      biped_rig,
                      biped_clips,
                      biped_motion,
                      biped_skin};
  return k;
}

}  // namespace tessera::body
