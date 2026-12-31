// Designs, presets and the build of a rigged body.
#include <algorithm>
#include <cmath>
#include <mutex>

#include "human.hpp"
#include "tessera/kernel/math.hpp"

namespace tessera::body {

const Kind& kind(const std::string& type) {
  if (type == "biped") return biped_kind();
  if (type == "quadruped") return quadruped_kind();
  if (type == "equine") return equine_kind();
  if (type == "winged") return winged_kind();
  if (type == "finned") return finned_kind();
  if (type == "larva") return larva_kind();
  if (type == "medusa") return medusa_kind();
  if (type == "cetacean") return cetacean_kind();
  if (type == "roe") return roe_kind();
  if (type == "hexapod") return hexapod_kind();
  catalogue().archetype(type);  // throws with the list
  return biped_kind();
}

const Catalogue& catalogue() {
  static const Catalogue c = [] {
    Catalogue k;
    k.family = "body";
    for (const Kind* x : {&biped_kind(), &equine_kind(), &quadruped_kind(), &winged_kind(), &finned_kind(), &larva_kind(), &medusa_kind(), &cetacean_kind(), &roe_kind(), &hexapod_kind()}) k.types.push_back(x->spec);
    k.follow = {{"face", "base"}, {"legs", "base"}, {"fins", "base"}, {"head", "base"}, {"abdomen", "base"}, {"sleeves", "shirt"}};
    k.patterns = {"none", "stripes", "spots", "patches"};
    k.presets = {
      {"man", "biped", {}, {}, "none"},
      {"woman", "biped", {{"sex", 1}, {"age", 28}, {"hair", .7}, {"hair_length", .32}}, {{"hair", 0x5a3a22}}, "none"},
      {"strong_man", "biped", {{"height", 1.86}, {"muscle", 1}, {"weight", .4}, {"hair", .3}}, {}, "none"},
      {"heavy_man", "biped", {{"height", 1.74}, {"age", 45}, {"weight", .95}, {"hair", .35}, {"bald", .3}}, {}, "none"},
      {"old_man", "biped", {{"age", 78}, {"weight", .3}, {"muscle", .3}, {"kyphosis", .55}, {"hair", .25}, {"bald", .7}}, {{"hair", 0xc8c4bc}}, "none"},
      {"old_woman", "biped", {{"sex", 1}, {"age", 78}, {"weight", .35}, {"muscle", .3}, {"kyphosis", .45}, {"hair", .6}, {"hair_length", .1}}, {{"hair", 0xd2cec8}}, "none"},
      {"child", "biped", {{"age", 7}, {"sex", .5}, {"hair", .55}, {"hair_length", .07}}, {}, "none"},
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
      {"horse", "equine", {}, {}, "none"},
      {"pony", "equine", {{"height", 1.2}, {"length", 1.1}, {"depth", .54}, {"neck", .92}, {"neck_girth", 1.15}, {"head", 1.1}, {"legs", 1.2}, {"fat", .75}, {"mane", .32}, {"tail", .75}},
       {{"base", 0x8a6844}, {"belly", 0xa5835c}, {"accent", 0xcdb78f}, {"legs", 0x75563a}}, "none"},
      {"draft_horse", "equine", {{"height", 1.76}, {"length", 1.1}, {"depth", .53}, {"neck", .98}, {"neck_girth", 1.3}, {"head", 1.04}, {"legs", 1.42}, {"fat", .72}, {"mane", .34}, {"tail", .8}, {"socks", .75}, {"blaze", .8}},
       {{"base", 0x4a2a1c}, {"belly", 0x523022}}, "none"},
      {"foal", "equine", {{"height", 1.0}, {"length", .88}, {"depth", .40}, {"neck", .82}, {"neck_girth", .85}, {"head", 1.02}, {"legs", 1.12}, {"fat", .25}, {"mane", .07}, {"mane_up", 1}, {"tail", .28}},
       {{"base", 0x7d5236}, {"belly", 0x8f6547}, {"legs", 0x6e4a33}, {"accent", 0x4a3226}}, "none"},
      {"donkey", "equine", {{"height", 1.12}, {"length", 1.05}, {"depth", .49}, {"neck", .88}, {"neck_girth", .92}, {"head", 1.18}, {"ears", 2.0}, {"legs", .95}, {"fat", .4}, {"mane", .07}, {"mane_up", 1}, {"tail", .6}, {"tail_tuft", 1}},
       {{"base", 0x7f7468}, {"belly", 0xd2c8b8}, {"accent", 0x2f2825}, {"nose", 0xcfc6b8}, {"legs", 0x8a8074}}, "none"},
      {"zebra", "equine", {{"height", 1.3}, {"length", 1.06}, {"depth", .53}, {"neck", .92}, {"neck_girth", 1.12}, {"head", 1.05}, {"ears", 1.3}, {"legs", 1}, {"fat", .55}, {"mane", .12}, {"mane_up", 1}, {"tail", .6}, {"tail_tuft", 1}},
       {{"base", 0xe9e3d6}, {"belly", 0xefeae0}, {"accent", 0x1a1614}, {"nose", 0x1e1917}}, "stripes"},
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
      {"grub", "larva", {}, {}, "none"},
      {"giant_grub", "larva", {{"length", 26}, {"girth", .4}, {"folds", 13}, {"crease", .85}, {"wrinkle", .85}, {"curl", .55}}, {}, "none"},
      {"jellyfish", "medusa", {}, {}, "none"},
      {"giant_jellyfish", "medusa", {{"width", 70}, {"height", .26}, {"ribs", 32}}, {}, "none"},
      {"bio_jellyfish", "medusa", {{"width", 120}, {"height", .27}, {"ribs", 32}, {"rim", .035}, {"core", .13}, {"works", 1}}, {{"base", 0xa9b8b0}, {"accent", 0xdfe4d8}}, "none"},
      {"bio_whale", "cetacean", {}, {}, "none"},
      {"bio_whale_young", "cetacean", {{"length", 34}, {"girth", .215}, {"calf", .5}, {"fins", .27}, {"number", 7}}, {}, "none"},
      {"bio_whale_calf", "cetacean", {{"length", 12}, {"girth", .235}, {"calf", 1}, {"fins", .24}, {"number", 12}}, {{"base", 0x59636f}}, "none"},
      {"silk_egg", "roe", {}, {}, "none"},
      {"ant", "hexapod", {{"length", .012}}, {}, "none"},
      {"giant_ant", "hexapod", {}, {}, "none"},
      {"beetle", "hexapod", {{"length", .03}, {"stand", .20}, {"head", .15}, {"head_girth", .26}, {"thorax", .25}, {"thorax_girth", .43}, {"abdomen_girth", .56}, {"waist", .1}, {"flat", .8}, {"droop", .03}, {"cases", 1}, {"legs", .78}, {"leg_girth", .025}, {"jaws", .07}, {"feelers", .24}, {"eyes", .024}},
       {{"base", 0x1d3b2c}, {"abdomen", 0x22503a}, {"legs", 0x1a1c18}, {"joints", 0x14120f}, {"belly", 0x1a1814}}, "none"},
      {"giant_beetle", "hexapod", {{"length", 2.2}, {"stand", .20}, {"head", .15}, {"head_girth", .24}, {"thorax", .25}, {"thorax_girth", .43}, {"abdomen_girth", .56}, {"waist", .1}, {"flat", .8}, {"droop", .03}, {"cases", 1}, {"legs", .78}, {"leg_girth", .030}, {"jaws", .28}, {"feelers", .24}, {"eyes", .022}},
       {{"base", 0x2a1c16}, {"abdomen", 0x4a2417}, {"legs", 0x1c1512}, {"joints", 0x120e0c}, {"belly", 0x1c1512}}, "none"},
      {"cricket", "hexapod", {{"length", .025}, {"stand", .20}, {"head", .17}, {"head_girth", .22}, {"thorax", .26}, {"thorax_girth", .22}, {"abdomen_girth", .24}, {"waist", .15}, {"flat", 0}, {"droop", .08}, {"plates", 7}, {"legs", 1.05}, {"jump", 1}, {"jaws", .04}, {"feelers", .95}, {"eyes", .032}},
       {{"base", 0x6b4a26}, {"abdomen", 0x7c5a30}, {"legs", 0x6b4a26}, {"joints", 0x3a2817}, {"belly", 0x9b7b4c}, {"accent", 0x2e1e12}}, "stripes"},
      {"carp", "finned", {{"length", .5}, {"depth", .32}, {"width", .15}, {"tail", .22}, {"fins", .14}},
       {{"base", 0xb08a3c}, {"belly", 0xe3d3a6}, {"accent", 0x7d5f24}}, "none"},
};
    return k;
  }();
  return c;
}

double stature(const Design& d) { return stature_of(d); }
Json measures(const Design& d) {
  if (d.type != "biped") throw Error("only bipeds are measured");
  const Figure f = figure_of(d);
  const auto h = human_of(d);
  Json all = Json::object();
  for (int i = 0; i < kMeasures; ++i) {
    Json one = Json::object();
    if (f.slack[size_t(i)] > 0) one["want"] = f.want[size_t(i)];
    one["got"] = h->got[size_t(i)];
    all[measure_name(i)] = one;
  }
  return all;
}

std::vector<std::string> clips(const std::string& type) {
  Design d = catalogue().make(type);
  const Kind& k = kind(type);
  std::vector<std::string> out;
  for (const ClipSpec& c : k.clips(d, k.rig(d))) out.push_back(c.name);
  return out;
}

Json describe_archetypes() {
  return catalogue().describe([](const std::string& type, Json& e) {
    e["clips"] = Json::list(clips(type));
    if (type != "biped") return;
    std::vector<std::string> face;
    for (const FaceMove& m : face_moves()) face.push_back(m.name);
    e["face"] = Json::list(face);
  });
}

namespace {
// Motions are told from the standing pose; clips from the rest pose.
void add_frame(const Rig& rig, const Frame& fr, Clip& c) {
  const size_t n = rig.bones.size();
  std::vector<Q> turns(n);
  for (size_t j = 0; j < n; ++j) {
    const Bone& b = rig.bones[j];
    turns[j] = (j < fr.rot.size() ? fr.rot[j] : Q{}) * b.stance;
    if (b.parent >= 0) turns[j] = inverse(rig.bones[size_t(b.parent)].stance) * turns[j];
    if (b.driver >= 0) turns[j] = twist_of(turns[size_t(b.driver)], b.axis, b.share);
  }
  for (const Q& q : turns) c.rotations.insert(c.rotations.end(), {float(q.x), float(q.y), float(q.z), float(q.w)});
  c.root.insert(c.root.end(), {float(fr.root.x), float(fr.root.y), float(fr.root.z)});
}
}  // namespace

Clip still(const Rig& rig, const Frame& f, const std::string& name) {
  Clip c;
  c.name = name, c.frames = 1;
  add_frame(rig, f, c);
  return c;
}

Mesh build(const Design& d, const std::string& name, int level) {
  const Kind& k = kind(d.type);
  Rig rig = k.rig(d);
  Mesh m = k.skin ? k.skin(d, level) : grow(d, rig);
  m.name = name;
  auto skin = std::make_shared<Skin>(*m.skin);
  for (const ClipSpec& spec : k.clips(d, rig)) {
    Clip c;
    const int frames = spec.frames;
    c.name = spec.name, c.duration = float(spec.duration), c.frames = frames;
    for (int f = 0; f < frames; ++f) add_frame(rig, k.motion(d, rig, spec.name, double(f) / frames), c);
    skin->clips.push_back(std::move(c));
  }
  m.skin = skin;
  m.double_sided = false;
  return m;
}

std::shared_ptr<const Mesh> works(const Design& d, int level) {
  const Kind& k = kind(d.type);
  if (!k.works) return nullptr;
  static std::mutex lock;
  static std::map<std::string, std::shared_ptr<const Mesh>> made;
  const std::string key = d.key() + "/" + std::to_string(level);
  std::lock_guard<std::mutex> g(lock);
  if (const auto it = made.find(key); it != made.end()) return it->second;
  std::shared_ptr<const Mesh> out;
  if (Mesh m = k.works(d, level); !m.indices.empty()) {
    // It moves as the skin over it does.
    auto skin = std::make_shared<Skin>(*m.skin);
    skin->clips = cached(d, 2)->skin->clips;
    m.skin = skin, m.double_sided = false;
    out = std::make_shared<const Mesh>(std::move(m));
  }
  return made.emplace(key, out).first->second;
}

std::shared_ptr<const Mesh> cached(const Design& d, int level) {
  if (!kind(d.type).skin) level = 0;
  static std::mutex lock;
  static std::map<std::string, std::shared_ptr<const Mesh>> made;
  std::string key = d.key() + "/" + std::to_string(level);
  {
    std::lock_guard<std::mutex> g(lock);
    auto it = made.find(key);
    if (it != made.end()) return it->second;
  }
  auto m = std::make_shared<const Mesh>(build(d, "body", level));
  std::lock_guard<std::mutex> g(lock);
  return made.emplace(key, m).first->second;
}

}  // namespace tessera::body
