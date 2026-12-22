// Designs, presets and the build of a rigged body.
#include <algorithm>
#include <cmath>
#include <mutex>

#include "rig.hpp"
#include "tessera/kernel/math.hpp"

namespace tessera::body {

const Kind& kind(const std::string& type) {
  if (type == "biped") return biped_kind();
  if (type == "quadruped") return quadruped_kind();
  if (type == "winged") return winged_kind();
  if (type == "finned") return finned_kind();
  catalogue().archetype(type);  // throws with the list
  return biped_kind();
}

const Catalogue& catalogue() {
  static const Catalogue c = [] {
    Catalogue k;
    k.family = "body";
    for (const Kind* x : {&biped_kind(), &quadruped_kind(), &winged_kind(), &finned_kind()}) k.types.push_back(x->spec);
    k.follow = {{"face", "base"}, {"legs", "base"}, {"fins", "base"}, {"sleeves", "shirt"}};
    k.patterns = {"none", "stripes", "spots", "patches"};
    k.presets = {
      {"man", "biped", {}, {}, "none"},
      {"woman", "biped", {{"height", 1.64}, {"figure", 1}, {"build", .35}, {"hair", .85}}, {{"hair", 0x5a3a22}}, "none"},
      {"strong_man", "biped", {{"height", 1.86}, {"build", 1}, {"weight", .3}, {"hair", .3}}, {}, "none"},
      {"heavy_man", "biped", {{"height", 1.74}, {"build", .5}, {"weight", 1}, {"hair", .35}}, {}, "none"},
      {"old_man", "biped", {{"height", 1.68}, {"build", .2}, {"weight", .45}, {"stoop", .85}, {"hair", .25}}, {{"hair", 0xc8c4bc}}, "none"},
      {"old_woman", "biped", {{"height", 1.56}, {"figure", .85}, {"build", .2}, {"weight", .55}, {"stoop", .7}, {"hair", .6}}, {{"hair", 0xd2cec8}}, "none"},
      {"child", "biped", {{"height", 1.18}, {"head", 1.22}, {"legs", .92}, {"build", .2}, {"weight", .35}, {"hair", .6}}, {}, "none"},
      {"deer", "quadruped", {{"length", .95}, {"height", 1.05}, {"girth", .25}, {"legs", .048}, {"neck", .5}, {"neck_raise", .72}, {"head", .34}, {"snout", .6}, {"ears", .42}, {"tail", .14}, {"tail_bush", .04}, {"antlers", .8}, {"hooves", 1}},
       {{"base", 0x8a5a36}, {"belly", 0xd9c8aa}, {"legs", 0x7a5232}, {"horn", 0x9a8466}}, "none"},
      {"sheep", "quadruped", {{"length", .72}, {"height", .72}, {"girth", .31}, {"legs", .055}, {"neck", .4}, {"neck_raise", .45}, {"head", .32}, {"snout", .4}, {"ears", .32}, {"ear_droop", .75}, {"tail", .14}, {"tail_bush", .07}, {"wool", 1}, {"hooves", 1}},
       {{"base", 0xe8e2d4}, {"belly", 0xdcd5c4}, {"face", 0x2c2826}, {"legs", 0x2c2826}}, "none"},
      {"fox", "quadruped", {{"length", .55}, {"height", .38}, {"girth", .21}, {"legs", .05}, {"neck", .36}, {"neck_raise", .5}, {"head", .38}, {"snout", .8}, {"ears", .45}, {"tail", .85}, {"tail_bush", .11}},
       {{"base", 0xc0612b}, {"belly", 0xf0e6da}, {"legs", 0x2b2320}}, "none"},
      {"dog", "quadruped", {{"length", .62}, {"height", .56}, {"girth", .25}, {"legs", .06}, {"neck", .36}, {"neck_raise", .58}, {"head", .42}, {"snout", .62}, {"ears", .36}, {"ear_droop", .65}, {"tail", .55}, {"tail_bush", .045}},
       {{"base", 0x9a6b3f}, {"belly", 0xdcc6a2}, {"accent", 0xefe7d8}}, "patches"},
      {"cat", "quadruped", {{"length", .4}, {"height", .27}, {"girth", .23}, {"legs", .055}, {"neck", .26}, {"neck_raise", .52}, {"head", .4}, {"snout", .18}, {"ears", .32}, {"tail", 1}, {"tail_bush", .05}},
       {{"base", 0x8c8984}, {"belly", 0xc9c5be}, {"accent", 0x45423f}}, "stripes"},
      {"horse", "quadruped", {{"length", 1.25}, {"height", 1.6}, {"girth", .28}, {"legs", .06}, {"neck", .6}, {"neck_raise", .66}, {"neck_girth", 1.55}, {"head", .5}, {"snout", .9}, {"ears", .34}, {"tail", .5}, {"tail_bush", .075}, {"hooves", 1}},
       {{"base", 0x6b4128}, {"belly", 0x5d3822}, {"legs", 0x2a1d16}}, "none"},
      {"cow", "quadruped", {{"length", 1.4}, {"height", 1.42}, {"girth", .3}, {"legs", .062}, {"neck", .32}, {"neck_raise", .35}, {"head", .42}, {"snout", .55}, {"ears", .26}, {"ear_droop", .55}, {"tail", .6}, {"tail_bush", .025}, {"horns", .14}, {"hooves", 1}},
       {{"base", 0xf0ece4}, {"belly", 0xe6e0d6}, {"accent", 0x231f1d}}, "patches"},
      {"bird", "winged", {}, {}, "none"},
      {"gull", "winged", {{"span", 1.1}, {"body", .38}, {"wing_width", .17}, {"beak", .9}, {"tail", .26}},
       {{"base", 0xe9ecef}, {"belly", 0xf6f7f8}, {"accent", 0x8f969e}, {"beak", 0xe3b23c}, {"legs", 0xd7a23a}}, "none"},
      {"crow", "winged", {{"span", .9}, {"body", .44}, {"wing_width", .21}, {"beak", 1.1}, {"beak_depth", .7}, {"tail", .34}},
       {{"base", 0x1f2024}, {"belly", 0x2a2b30}, {"accent", 0x15161a}, {"beak", 0x18181a}, {"legs", 0x1b1b1d}}, "none"},
      {"fish", "finned", {}, {}, "spots"},
      {"sea_fish", "finned", {{"length", .42}, {"depth", .2}, {"width", .11}, {"tail", .26}},
       {{"base", 0x3d6f8f}, {"belly", 0xdfe6ea}, {"accent", 0x1d3a50}}, "stripes"},
      {"carp", "finned", {{"length", .5}, {"depth", .32}, {"width", .15}, {"tail", .22}, {"fins", .14}},
       {{"base", 0xb08a3c}, {"belly", 0xe3d3a6}, {"accent", 0x7d5f24}}, "none"},
};
    return k;
  }();
  return c;
}

std::vector<std::string> clips(const std::string& type) {
  Design d = catalogue().make(type);
  const Kind& k = kind(type);
  std::vector<std::string> out;
  for (const ClipSpec& c : k.clips(d, k.rig(d))) out.push_back(c.name);
  return out;
}

Json describe_archetypes() {
  return catalogue().describe([](const std::string& type, Json& e) { e["clips"] = Json::list(clips(type)); });
}

Mesh build(const Design& d, const std::string& name) {
  const Kind& k = kind(d.type);
  Rig rig = k.rig(d);
  Mesh m = grow(d, rig);
  m.name = name;
  auto skin = std::make_shared<Skin>(*m.skin);
  const size_t n = rig.bones.size();
  constexpr int kFrames = 16;
  for (const ClipSpec& spec : k.clips(d, rig)) {
    Clip c;
    const int frames = spec.name == "gallop" ? 3 * kFrames : kFrames;  // feet come and go fast
    c.name = spec.name, c.duration = float(spec.duration), c.frames = frames;
    for (int f = 0; f < frames; ++f) {
      Frame fr = k.motion(d, rig, spec.name, double(f) / frames);
      for (size_t j = 0; j < n; ++j) {
        Q q = j < fr.rot.size() ? fr.rot[j] : Q{};
        c.rotations.insert(c.rotations.end(), {float(q.x), float(q.y), float(q.z), float(q.w)});
      }
      c.root.insert(c.root.end(), {float(fr.root.x), float(fr.root.y), float(fr.root.z)});
    }
    skin->clips.push_back(std::move(c));
  }
  m.skin = skin;
  m.double_sided = false;
  return m;
}

std::shared_ptr<const Mesh> cached(const Design& d) {
  static std::mutex lock;
  static std::map<std::string, std::shared_ptr<const Mesh>> made;
  std::string key = d.key();
  {
    std::lock_guard<std::mutex> g(lock);
    auto it = made.find(key);
    if (it != made.end()) return it->second;
  }
  auto m = std::make_shared<const Mesh>(build(d, "body"));
  std::lock_guard<std::mutex> g(lock);
  return made.emplace(key, m).first->second;
}

}  // namespace tessera::body
