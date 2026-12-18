// Finned archetype: fish. One standard skeleton along the body; length,
// depth, width, tail and fins make the species. Origin at the body centre.
#include <algorithm>
#include <cmath>

#include "rig.hpp"

namespace tessera::body {

namespace {

Rig finned_rig(const Design& d) {
  const double L = d.get("length"), W = d.get("width") * L * .5, Hh = d.get("depth") * L * .5;
  Rig r;
  r.cell = std::max(.003, L * .022);
  r.blend = W * .5;
  const double t = r.cell * .85, aspect = std::max(1.0, Hh / W);
  const V3 up{0, 1, 0};
  int ib = r.add("body", -1, {0, 0, 0}), ih = r.add("head", ib, {0, 0, L * .2});
  int i1 = r.add("spine1", ib, {0, 0, -L * .1}), i2 = r.add("spine2", i1, {0, 0, -L * .24}), it = r.add("tail", i2, {0, 0, -L * .34});
  const double head = d.get("head");
  r.plate(ih, {0, -Hh * .1, L * .5}, {0, 0, L * (.5 - head)}, W * .35, W * .95, up, aspect * .9, "base");
  r.plate(ib, {0, 0, L * (.5 - head)}, {0, 0, -L * .02}, W * .95, W, up, aspect, "base");
  r.plate(i1, {0, 0, -L * .02}, {0, 0, -L * .2}, W, W * .6, up, aspect * .95, "base");
  r.plate(i2, {0, 0, -L * .2}, {0, 0, -L * .34}, W * .6, W * .24, up, aspect * .8, "base");
  r.belly_y = -Hh * .15;
  // Forked tail fin, thin across X.
  const double tl = d.get("tail") * L, fw = std::max(1.5, tl * .3 / t);
  for (double sd : {1.0, -1.0})
    r.plate(it, {0, 0, -L * .33}, {0, sd * tl * .55, -L * .33 - tl * .8}, t, t, up, fw, "fins");
  // Dorsal, anal and paired fins.
  const double fl = d.get("fins") * L;
  r.plate(ib, {0, Hh * .85, L * .08}, {0, Hh + fl * .5, -L * .1}, t, t, {0, 0, 1}, std::max(1.5, fl * .55 / t), "fins");
  r.plate(i1, {0, -Hh * .8, -L * .12}, {0, -Hh - fl * .3, -L * .22}, t, t, {0, 0, 1}, std::max(1.5, fl * .35 / t), "fins");
  for (double sd : {1.0, -1.0})
    r.plate(ib, {sd * W * .8, -Hh * .35, L * .2}, {sd * (W + fl * .45), -Hh * .55, L * .08}, t, t, {0, 0, 1}, std::max(1.5, fl * .3 / t), "fins");
  for (double sd : {1.0, -1.0}) r.decals.push_back({{sd * W * .55, Hh * .2, L * (.5 - head * .45)}, W * .32, "eyes"});
  r.axis_from = {0, 0, -L * .34}, r.axis_to = {0, 0, L * .5};
  return r;
}

std::vector<ClipSpec> finned_clips(const Design& d, const Rig&) {
  double t = std::sqrt(d.get("length") / .35);
  return {{"idle", 2.2 * t}, {"swim", .65 * t}, {"dart", .3 * t}};
}

Frame finned_motion(const Design&, const Rig& r, const std::string& clip, double p) {
  Frame f;
  f.rot.assign(r.bones.size(), Q{});
  const double ph = p * kTau, amp = clip == "dart" ? 1.5 : clip == "swim" ? 1 : .35;
  const char* chain[] = {"head", "spine1", "spine2", "tail"};
  const double a[] = {-.06, .14, .24, .36};
  for (int i = 0; i < 4; ++i) {
    int j = r.find(chain[i]);
    if (j >= 0) f.rot[size_t(j)] = yaw(amp * a[i] * std::sin(ph - i * .8));
  }
  return f;
}

}  // namespace

const Kind& finned_kind() {
  static const Kind k{{"finned",
                      {{"length", .35, .05, 8, "body length, metres"},
                       {"depth", .26, .08, .6, "body height against the length"},
                       {"width", .12, .05, .4, "body width against the length"},
                       {"head", .24, .12, .4, "head length against the length"},
                       {"tail", .24, .08, .5, "tail fin length against the length"},
                       {"fins", .12, .03, .4, "fin size against the length"}},
                      {"base", "belly", "accent", "fins", "eyes"},
                      {{"base", 0x6f7f5a}, {"belly", 0xe4e0cc}, {"accent", 0x3b4a2c}, {"eyes", 0x101010}}},
                      finned_rig,
                      finned_clips,
                      finned_motion};
  return k;
}

}  // namespace tessera::body
