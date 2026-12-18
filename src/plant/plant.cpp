// The plant catalogue, its presets and the build of a plant mesh.
#include <map>
#include <mutex>

#include "grow.hpp"

namespace tessera::plant {

const Catalogue& catalogue() {
  static const Catalogue c = [] {
    Catalogue k;
    k.family = "plant";
    k.types = {kBroadleaf, kConifer, kPalm, kShrub, kHerb, kSucculent};
    k.follow = {{"stems", "leaves"}};
    k.presets = {
        {"oak", "broadleaf", {{"height", 8}, {"trunk", .055}, {"bole", .28}, {"crown_width", .95}, {"branches", 6}, {"spread", .65}, {"clumps", .45}}, {{"leaves", 0x4a7f34}}},
        {"maple", "broadleaf", {{"height", 10}, {"crown_width", .72}, {"branches", 5}, {"spread", .45}, {"clumps", .6}}, {{"leaves", 0x5a9440}}},
        {"birch", "broadleaf", {{"height", 12}, {"trunk", .022}, {"bole", .3}, {"crown_width", .42}, {"branches", 5}, {"spread", .22}, {"clumps", .75}, {"fullness", .6}},
         {{"bark", 0xe6e1d6}, {"leaves", 0x7fae4a}}},
        {"cherry", "broadleaf", {{"height", 6.7}, {"trunk", .045}, {"bole", .3}, {"crown_width", 1.05}, {"branches", 5}, {"spread", .72}, {"clumps", .55}, {"flowers", .85}},
         {{"leaves", 0x6e9a4a}, {"flowers", 0xffbfcf}, {"bark", 0x5a3a34}}},
        {"willow", "broadleaf", {{"height", 9}, {"bole", .25}, {"crown_width", 1.05}, {"branches", 6}, {"spread", .72}, {"droop", .85}, {"clumps", .55}}, {{"leaves", 0x8db35a}}},
        {"poplar", "broadleaf", {{"height", 18}, {"trunk", .028}, {"bole", .1}, {"crown_width", .26}, {"branches", 6}, {"spread", .06}, {"clumps", .7}}, {{"leaves", 0x4d8a3c}}},
        {"cedar", "conifer", {{"height", 9}, {"bole", .15}, {"width", .6}, {"shape", .25}, {"tiers", 5}, {"droop", 0}, {"layering", .85}}, {{"leaves", 0x24584a}}},
        {"pine", "conifer", {{"height", 14}, {"trunk", .025}, {"bole", .55}, {"width", .4}, {"shape", .6}, {"tiers", 5}, {"droop", .1}, {"layering", .45}},
         {{"bark", 0x8a5a3a}, {"leaves", 0x355f3a}}},
        {"spruce", "conifer", {{"height", 16}, {"bole", .05}, {"width", .36}, {"shape", 0}, {"tiers", 11}, {"droop", .45}, {"layering", .5}}, {{"leaves", 0x234a3a}}},
        {"fir", "conifer", {{"height", 13}, {"bole", .06}, {"width", .42}, {"shape", .1}, {"tiers", 9}, {"droop", .15}, {"layering", .65}}, {{"leaves", 0x2a5640}}},
        {"cypress", "conifer", {{"height", 11}, {"bole", .03}, {"width", .17}, {"shape", .85}, {"tiers", 8}, {"droop", .2}, {"layering", .05}}, {{"leaves", 0x2c4f3a}}},
        {"larch", "conifer", {{"height", 15}, {"bole", .15}, {"width", .36}, {"shape", .1}, {"tiers", 9}, {"droop", .35}, {"layering", .6}, {"deciduous", 1}}, {{"leaves", 0x7a9e4a}}},
        {"palm", "palm", {{"height", 9}, {"curve", .35}, {"fronds", 12}, {"frond_length", .42}, {"droop", .65}}, {}},
        {"date_palm", "palm", {{"height", 12}, {"trunk", .03}, {"curve", .05}, {"fronds", 22}, {"frond_length", .3}, {"frond_width", .12}, {"droop", .35}, {"rings", 1.8}},
         {{"leaves", 0x5f8a54}, {"bark", 0x8a6c48}}},
        {"bush", "shrub", {{"height", 1.75}}, {}},
        {"juniper", "shrub", {{"height", 2.2}, {"width", .55}, {"stems", 3}, {"clumps", .8}, {"deciduous", 0}}, {{"leaves", 0x2f5a48}}},
        {"rose", "shrub", {{"height", 1.3}, {"width", 1}, {"stems", 7}, {"clumps", .7}, {"flowers", .5}}, {{"leaves", 0x3d6e36}, {"flowers", 0xc8324a}}},
        {"berry_bush", "shrub", {{"height", 1.4}, {"clumps", .65}, {"berries", .35}}, {{"berries", 0x3a2a6e}}},
        {"bloom", "herb", {{"height", 1}, {"blades", 8}, {"blade_width", .04}, {"curl", .45}, {"flowers", 7}, {"flower_size", .22}}, {}},
        {"reed", "herb", {{"height", 1.65}, {"blades", 12}, {"blade_width", .03}, {"spread", .3}, {"curl", .12}, {"heads", 5}, {"head_size", .13}},
         {{"leaves", 0x6f9446}, {"heads", 0x7a4a2a}}},
        {"grass", "herb", {{"height", .5}, {"blades", 32}, {"blade_width", .1}, {"spread", .5}, {"curl", .5}}, {{"leaves", 0x6b9e45}}},
        {"fern", "herb", {{"height", .8}, {"blades", 9}, {"spread", .3}, {"curl", .55}, {"fern", 1}}, {{"leaves", 0x4f8a3a}}},
        {"wheat", "herb", {{"height", 1}, {"blades", 6}, {"blade_width", .03}, {"curl", .2}, {"heads", 12}, {"head_size", .1}},
         {{"leaves", 0xb7a35a}, {"stems", 0xc9b064}, {"heads", 0xd9b45a}}},
        {"lavender", "herb", {{"height", .6}, {"blades", 16}, {"blade_width", .03}, {"spread", .5}, {"curl", .3}, {"heads", 14}, {"head_size", .22}},
         {{"leaves", 0x7f9a7a}, {"heads", 0x8a6cc4}}},
        {"cactus", "succulent", {{"height", 4}, {"girth", .085}, {"arms", 3}, {"ribs", 11}}, {}},
        {"barrel_cactus", "succulent", {{"height", .7}, {"girth", .42}, {"arms", 0}, {"ribs", 16}, {"flowers", 1}}, {{"stem", 0x5d8a4e}, {"flowers", 0xf2c14a}}},
        {"agave", "succulent", {{"height", 1.2}, {"rosette", 1}, {"leaves", 18}}, {{"stem", 0x6f8f86}}},
    };
    return k;
  }();
  return c;
}

Json describe_archetypes() { return catalogue().describe(); }

bool seasonal(const Design& d) {
  for (const Param& p : catalogue().archetype(d.type).params)
    if (std::string(p.name) == "deciduous") return d.get("deciduous") >= .5;
  return false;
}

Mesh build(const Design& d, uint32_t variant, const std::string& name) {
  Rng r(variant * 7919u + 17);
  Growth g;
  if (d.type == "broadleaf") g = broadleaf(d, r);
  else if (d.type == "conifer") g = conifer(d, r);
  else if (d.type == "palm") g = palm(d, r);
  else if (d.type == "shrub") g = shrub(d, r);
  else if (d.type == "herb") g = herb(d, r);
  else g = succulent(d, r);
  return assemble(d, g, variant, name);
}

std::shared_ptr<const Mesh> cached(const Design& d, uint32_t variant) {
  static std::mutex lock;
  static std::map<std::string, std::shared_ptr<const Mesh>> made;
  std::string key = d.key() + "#" + std::to_string(variant);
  {
    std::lock_guard<std::mutex> g(lock);
    auto it = made.find(key);
    if (it != made.end()) return it->second;
  }
  auto m = std::make_shared<const Mesh>(build(d, variant, "plant"));
  std::lock_guard<std::mutex> g(lock);
  return made.emplace(key, m).first->second;
}

}  // namespace tessera::plant
