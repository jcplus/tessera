// From what a person is to what a tape reads: averages and spreads of measured
// people by sex and age, and how girths go with height, weight and waist.
#include <algorithm>
#include <cmath>

#include "human.hpp"

namespace tessera::body {

namespace {

double mix(double a, double b, double t) { return a + (b - a) * t; }
double ramp(double x, double a, double b) { return std::clamp((x - a) / (b - a), 0.0, 1.0); }

template <size_t N>
double curve(const double (&at)[N], const double (&v)[N], double x) {
  if (x <= at[0]) return v[0];
  for (size_t i = 1; i < N; ++i)
    if (x <= at[i]) return mix(v[i - 1], v[i], (x - at[i - 1]) / (at[i] - at[i - 1]));
  return v[N - 1];
}

// Adults: middle of the age group; metres and kilograms. Percentiles 5, 25,
// 50, 75 and 95 of the waist and the weight.
constexpr double kAdult[] = {19, 25, 35, 45, 55, 65, 75, 85};
constexpr double kTall[2][8] = {{1.750, 1.758, 1.763, 1.763, 1.754, 1.744, 1.730, 1.704}, {1.622, 1.626, 1.627, 1.623, 1.613, 1.607, 1.582, 1.556}};
constexpr double kShare[] = {0, .3, .5, .75, 1};
constexpr double kWaists[2][8][5] = {
    {{.697, .787, .855, .995, 1.200}, {.724, .810, .907, 1.053, 1.273}, {.805, .907, .999, 1.112, 1.327}, {.813, .944, 1.028, 1.119, 1.341},
     {.838, .947, 1.033, 1.130, 1.351}, {.828, .964, 1.062, 1.159, 1.363}, {.857, .989, 1.066, 1.158, 1.311}, {.837, .957, 1.041, 1.123, 1.267}},
    {{.663, .742, .839, .980, 1.240}, {.696, .775, .889, 1.038, 1.255}, {.727, .833, .942, 1.071, 1.336}, {.772, .859, .961, 1.091, 1.331},
     {.742, .871, .979, 1.105, 1.286}, {.779, .899, 1.002, 1.131, 1.308}, {.792, .918, 1.007, 1.102, 1.245}, {.764, .890, .984, 1.072, 1.188}}};
constexpr double kWeights[2][8][5] = {
    {{54.7, 67.0, 77.7, 88.5, 112.2}, {58.3, 69.3, 81.3, 98.2, 128.1}, {65.0, 77.6, 89.7, 104.6, 139.9}, {66.3, 79.9, 90.5, 104.0, 133.3},
     {63.2, 76.7, 89.6, 102.0, 130.6}, {62.3, 76.5, 89.5, 102.9, 128.1}, {60.5, 75.7, 85.3, 98.0, 119.0}, {56.2, 69.2, 79.6, 90.0, 107.9}},
    {{47.9, 55.2, 65.7, 83.1, 110.0}, {48.5, 58.4, 69.5, 86.4, 118.4}, {50.3, 63.5, 73.3, 91.5, 127.6}, {53.3, 64.6, 75.2, 92.1, 123.8},
     {49.2, 63.7, 74.6, 90.1, 121.1}, {50.8, 64.3, 75.1, 89.3, 112.7}, {50.7, 62.8, 73.2, 83.9, 107.3}, {46.4, 57.3, 66.3, 76.3, 96.8}}};

// Children of both sexes: mean and spread at the middle of each age group.
constexpr double kYoung[] = {2.75, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18.2};
constexpr double kYoungTall[] = {93.4, 101.4, 108.3, 114.6, 121.2, 126.9, 133.0, 137.7, 143.3, 148.8, 154.6, 160.1, 164.2, 168.4, 168.8, 170.9};
constexpr double kYoungSit[] = {54.4, 57.6, 60.5, 63.4, 65.8, 68.2, 70.3, 72.1, 74.5, 76.7, 79.7, 82.4, 85.2, 87.7, 88.5, 89.4};
constexpr double kYoungHeadTall[] = {17.3, 17.9, 17.9, 18.4, 18.7, 18.8, 19.0, 19.5, 19.9, 20.0, 20.3, 20.6, 20.8, 21.3, 21.2, 21.4};
constexpr double kYoungHead[] = {49.5, 50.2, 50.7, 51.1, 51.5, 52.2, 52.3, 52.8, 53.2, 53.5, 54.0, 54.5, 54.9, 55.4, 55.6, 56.0};
constexpr double kYoungFoot[] = {14.7, 16.1, 17.0, 17.9, 18.9, 19.8, 20.8, 21.6, 22.4, 23.2, 23.9, 24.6, 24.8, 25.1, 25.0, 25.5};
struct Spread {
  double mean[16], sd[16];
};
constexpr Spread kYoungChest{{50.7, 52.7, 55.0, 57.3, 60.2, 62.5, 65.4, 67.6, 70.8, 72.6, 76.1, 79.4, 82.5, 85.9, 87.2, 89.6}, {2.7, 2.7, 3.0, 3.4, 4.5, 5.2, 5.1, 5.7, 6.6, 5.9, 5.7, 6.2, 6.2, 7.4, 7.5, 8.0}};
constexpr Spread kYoungWaist{{48.1, 49.3, 51.1, 52.0, 54.9, 56.8, 58.8, 60.9, 63.4, 64.8, 67.1, 69.2, 71.0, 73.2, 74.2, 75.9}, {3.2, 2.9, 3.6, 3.7, 5.7, 6.1, 6.5, 7.0, 7.9, 7.1, 6.9, 6.9, 7.0, 7.3, 7.8, 7.7}};
constexpr Spread kYoungHip{{51.7, 53.5, 56.1, 58.3, 61.9, 65.0, 67.7, 70.8, 74.3, 76.6, 81.0, 84.3, 88.1, 90.5, 91.8, 93.0}, {3.2, 3.5, 3.5, 4.0, 5.2, 5.6, 5.9, 6.7, 7.7, 7.2, 7.3, 7.1, 7.1, 6.3, 6.4, 6.0}};
constexpr Spread kYoungArm{{15.8, 16.2, 16.7, 17.2, 18.1, 18.9, 19.6, 20.4, 21.3, 21.9, 23.0, 24.1, 25.1, 26.2, 26.6, 27.5}, {1.3, 1.3, 1.4, 1.5, 2.0, 2.2, 2.2, 2.6, 2.9, 2.6, 2.7, 2.6, 2.9, 3.0, 3.3, 3.4}};
constexpr Spread kYoungThigh{{29.1, 30.9, 32.5, 34.0, 36.4, 38.5, 40.3, 42.1, 44.5, 45.6, 48.0, 49.9, 52.1, 53.5, 54.4, 55.3}, {2.5, 2.6, 2.9, 3.1, 3.9, 4.6, 4.5, 5.3, 5.7, 5.3, 5.4, 5.1, 5.6, 5.1, 5.1, 5.0}};

// A measurement of adults as a line in height, weight and waist, and what is
// left over: male, female.
struct Line {
  double at, tall, heavy, wide, rest;
  double operator()(double h, double kg, double waist, bool female) const {
    return female ? at + tall * (h - 1.6285) + heavy * (kg - 67.76) + wide * (waist - .8609) : at + tall * (h - 1.7562) + heavy * (kg - 85.52) + wide * (waist - .9406);
  }
};
constexpr Line kLines[][2] = {
    {{.3976, -.0895, .00171, -.0101, .0148}, {.3298, -.0350, .00125, .0252, .0121}},   // neck
    {{1.0587, -.2192, .00492, .1647, .0315}, {.9469, -.1709, .00422, .3355, .0394}},   // chest
    {{1.0195, -.0994, .00460, .0935, .0260}, {1.0212, -.1678, .00666, .0225, .0295}},  // hip
    {{.5744, .0122, .00086, -.0452, .0136}, {.5611, .0217, .00103, -.0587, .0176}},    // head
    {{.6251, -.2151, .00470, -.0724, .0223}, {.6161, -.2343, .00591, -.0850, .0224}},  // thigh
    {{.4093, -.0952, .00265, -.0677, .0146}, {.4007, -.1675, .00441, -.1620, .0174}},  // above the knee
    {{.3923, -.1165, .00277, -.1103, .0153}, {.3733, -.1241, .00363, -.1541, .0152}},  // calf
    {{.2293, -.0212, .00126, -.0668, .0096}, {.2157, -.0161, .00136, -.0640, .0114}},  // ankle
    {{.3581, -.2038, .00374, -.1870, .0169}, {.3056, -.1530, .00308, -.0277, .0139}},  // upper arm, flexed
    {{.3101, -.0862, .00232, -.1256, .0116}, {.2641, -.0521, .00187, -.0430, .0103}},  // forearm, flexed
    {{.1759, .0143, .00060, -.0252, .0059}, {.1548, .0199, .00057, -.0171, .0052}},    // wrist
    {{.9183, .3925, .00014, -.0017, .0223}, {.8566, .3893, .00009, -.0101, .0213}},    // sitting height
    {{.2712, .0986, .00057, -.0499, .0086}, {.2463, .1039, .00051, -.0299, .0082}},    // foot length
    {{.4157, .0586, .00119, -.0759, .0141}, {.3653, .1164, .00059, -.0251, .0147}},    // shoulders, bone to bone
    {{.3352, .1978, .00003, .0052, .0106}, {.3112, .1958, .00017, .0027, .0103}},      // upper arm length
    {{.2679, .1434, .00030, -.0361, .0107}, {.2413, .1453, .00026, -.0151, .0110}},    // forearm length
    {{.4884, .3388, .00007, -.0096, .0155}, {.4490, .3345, .00008, -.0006, .0139}},    // knee height
    {{.2538, -.0638, .00132, .0587, .0121}, {.2474, -.0724, .00150, .0931, .0146}},    // chest depth
    {{.2378, -.0230, .00001, .2991, .0100}, {.2130, -.0608, .00050, .2550, .0111}},    // waist depth
    {{.2458, -.0693, .00133, .0659, .0107}, {.2329, -.0981, .00197, .0280, .0114}},    // hip depth
    {{.3457, .0282, .00082, .0796, .0123}, {.3538, -.0176, .00184, .0295, .0148}},     // hip breadth
    {{.1933, .0757, .00033, -.0288, .0071}, {.1811, .0712, .00044, -.0288, .0074}},    // hand length
};
enum { lNeck, lChest, lHip, lHead, lThigh, lKnee, lCalf, lAnkle, lArm, lForearm, lWrist, lSit, lFoot, lShoulders, lUpperArm, lLowerArm, lKneeHeight, lChestDepth, lWaistDepth, lHipDepth, lHipWidth, lHand };

// The standard body the lengths between joints are compared with.
constexpr double kTallStandard = 1.708;
double standard(int line) {  // the same measurement on a body half way between the sexes
  double v = 0;
  for (int s = 0; s < 2; ++s) {
    const double waist = s ? .84 : .90, kg = s ? 70 : 78;
    v += .5 * kLines[line][s](kTallStandard, kg, waist, s);
  }
  return v;
}

}  // namespace

const char* measure_name(int m) {
  static const char* names[] = {"neck", "chest", "underbust", "waist", "hip", "head", "thigh", "knee", "calf", "ankle", "upper_arm", "forearm", "wrist", "stature", "crotch_height", "foot_length",
                                "shoulder_joints", "upper_arm_length", "forearm_length", "thigh_length", "shin_length", "chest_depth", "waist_depth", "hip_depth", "hip_breadth"};
  return names[m];
}

double stature_of(const Design& d) {
  const double h = d.get("height");
  if (h > 0) return h;
  const double sex = d.get("sex"), age = d.get("age");
  const double adult = mix(curve(kAdult, kTall[0], age), curve(kAdult, kTall[1], age), sex);
  if (age >= 19) return adult;
  // Girls stop growing about two years before boys.
  const double child = curve(kYoung, kYoungTall, age + mix(-.4, .4, sex) * ramp(age, 10, 13)) * .01;
  return mix(child, adult, ramp(age, 14, 19));
}

Figure figure_of(const Design& d) {
  Figure f;
  const double sex = d.get("sex"), age = d.get("age"), weight = d.get("weight"), muscle = (d.get("muscle") - .5) * 2;
  const double h = stature_of(d);
  const double grown = ramp(age, 13, 19);  // from the tables of children to those of adults
  const double strong = muscle - ramp(age, 50, 95) * .9;
  auto& want = f.want;
  double head_tall = 0;

  // The adult with these figures, for each sex.
  std::array<double, kMeasures> adult{};
  double hand = 0;
  for (int s = 0; s < 2; ++s) {
    const double part = s ? sex : 1 - sex;
    if (part <= 0) continue;
    double waist = 0, kg = 0;
    {
      double w[8], k[8];
      for (int i = 0; i < 8; ++i) w[i] = curve(kShare, kWaists[s][i], weight), k[i] = curve(kShare, kWeights[s][i], weight);
      const double tall = h / curve(kAdult, kTall[s], age);
      waist = curve(kAdult, w, age) * std::sqrt(tall);
      kg = curve(kAdult, k, age) * tall * tall;
    }
    kg = std::max(35.0, kg + strong * 7 * (h / 1.75) * (h / 1.75));
    waist -= strong * .015;
    auto line = [&](int l, double k = 0) { return kLines[l][s](h, kg, waist, s) + k * strong * kLines[l][s].rest; };
    auto add = [&](int m, double v) { adult[size_t(m)] += part * v; };
    add(kNeck, line(lNeck, 1.2)), add(kChest, line(lChest, 1)), add(kWaist, waist), add(kHip, line(lHip));
    add(kUnder, line(lChest, .8) - (s ? .125 : .055));
    add(kHead, line(lHead)), add(kThigh, line(lThigh, .9)), add(kKnee, line(lKnee, .4)), add(kCalf, line(lCalf, 1.2)), add(kAnkle, line(lAnkle));
    add(kArm, line(lArm, 1.8) * .95), add(kForearm, line(lForearm, 1.3) * .97), add(kWrist, line(lWrist));
    add(kCrotch, h - line(lSit) + .009), add(kFoot, line(lFoot));
    add(kShoulders, .352 * line(lShoulders, .9) / standard(lShoulders));
    add(kUpperArmLength, .2583 * line(lUpperArm) / standard(lUpperArm)), add(kForearmLength, .2540 * line(lLowerArm) / standard(lLowerArm));
    add(kShinLength, .3893 * line(lKneeHeight) / standard(lKneeHeight));
    add(kChestDepth, line(lChestDepth)), add(kWaistDepth, line(lWaistDepth)), add(kHipDepth, line(lHipDepth)), add(kHipWidth, line(lHipWidth));
    hand += part * line(lHand) / standard(lHand);
    head_tall += part * (s ? .218 + .02 * (h - 1.6285) : .232 + .02 * (h - 1.7562));
  }

  // The child of this age, stretched to this height.
  std::array<double, kMeasures> child{};
  double child_head = 0;
  if (grown < 1) {
    const double r = h / (curve(kYoung, kYoungTall, age) * .01), wide = std::sqrt(r) * .01;
    const double z = weight < .5 ? mix(-1.6, 0, std::min(1.0, weight / .5)) : mix(0, 3.2, (weight - .5) / .5);
    auto girth = [&](const Spread& s) { return (curve(kYoung, s.mean, age) + z * curve(kYoung, s.sd, age)) * wide; };
    child[kChest] = girth(kYoungChest) + .02 * muscle, child[kWaist] = girth(kYoungWaist), child[kHip] = girth(kYoungHip);
    child[kUnder] = child[kChest] - .015, child[kArm] = girth(kYoungArm) + .015 * muscle, child[kThigh] = girth(kYoungThigh) + .02 * muscle;
    child[kHead] = curve(kYoung, kYoungHead, age) * .01;
    child[kCrotch] = h - curve(kYoung, kYoungSit, age) * .01 * r + .006, child[kFoot] = curve(kYoung, kYoungFoot, age) * .01 * r;
    child_head = curve(kYoung, kYoungHeadTall, age) * .01;
    // Not in the tables: kept in step with the girth beside them.
    child[kNeck] = child[kHead] * .485, child[kKnee] = child[kThigh] * .68, child[kCalf] = child[kThigh] * .655, child[kAnkle] = child[kThigh] * .415;
    child[kForearm] = child[kArm] * .97, child[kWrist] = child[kArm] * .72;
    child[kShoulders] = child[kChest] * .335, child[kUpperArmLength] = h * .148, child[kForearmLength] = h * .144;
    child[kShinLength] = child[kCrotch] * .475;
    child[kChestDepth] = child[kChest] * .235, child[kWaistDepth] = child[kWaist] * .285, child[kHipDepth] = child[kHip] * .245, child[kHipWidth] = child[kHip] * .325;
  }
  for (size_t m = 0; m < kMeasures; ++m) want[m] = grown <= 0 ? child[m] : grown >= 1 ? adult[m] : mix(child[m], adult[m], grown);
  head_tall = grown >= 1 ? head_tall : mix(child_head, head_tall, grown);
  hand = mix(1, hand / (h / kTallStandard), grown);

  // What was asked for on top of the averages.
  const double bust = (d.get("bust") - .5) * 2 * h / 1.65;
  want[kChest] += bust * .07, want[kUnder] -= bust * .015, want[kChestDepth] += bust * .028;
  const double w = d.get("waist"), hip = d.get("hip"), sh = d.get("shoulder");
  want[kWaist] *= w, want[kWaistDepth] *= w;
  want[kHip] *= hip, want[kHipDepth] *= std::sqrt(hip), want[kHipWidth] *= hip, want[kThigh] *= mix(1, hip, .6);
  want[kShoulders] *= sh;
  want[kStature] = h;

  f.slack = {.004, .004, .008, .004, .004, .004, .004, .005, .003, .003, .003, .003, .002,
             .001, .006, .003, .004, .004, .004, 0, .005,
             .008, .008, .008, .008};
  // Lengths that were not measured on children lead less.
  if (grown < .5) f.slack[kUpperArmLength] = f.slack[kForearmLength] = f.slack[kShinLength] = .01;

  want[kHead] *= d.get("head");
  f.head_tall = head_tall * d.get("head");
  const double child_face = 1 - ramp(age, 2, 15);
  f.young = mix(mix(-.18, .30, sex), 1, child_face);
  f.eyes = 1 + .26 * child_face + .05 * (sex - .5) * (1 - child_face);
	if (d.get("base_face") >= .5) {
		f.young = 0;
		f.eyes  = 1;
	}
  f.young = std::clamp(f.young + d.get("childlike"), -1., 1.2);
  f.eyes *= d.get("eye_size");
  f.nose = d.get("nose_size"), f.mouth = d.get("mouth_size"), f.jaw = d.get("jaw"), f.chin = d.get("chin"), f.cheek = .006 * d.get("cheeks");
  f.hands = V3{1, 1, 1} * hand;
  f.bow = d.get("kyphosis") * 1.15 + ramp(age, 40, 90) * .12;
  for (size_t i = 0; i < f.face.size(); ++i) f.face[i] = d.get("face" + std::to_string(i + 1));

  // Plain factors, side by side.
  static const char* limbs[] = {"upperarm", "forearm", "thigh", "shin"};
  static const char* sides[] = {"_l", "_r"};
  for (size_t i = 0; i < 4; ++i)
    for (size_t k = 0; k < 2; ++k) {
      f.length[i][k] = d.get(std::string(limbs[i]) + sides[k]);
      f.bulk[i][k] = d.get(std::string(limbs[i]) + "_bulk" + sides[k]);
    }
  for (size_t k = 0; k < 2; ++k) f.hand[k] = d.get(std::string("hand") + sides[k]), f.foot[k] = d.get(std::string("foot") + sides[k]);
  f.belly = d.get("belly");
  return f;
}

}  // namespace tessera::body
