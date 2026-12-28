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
        {"oak", "broadleaf", {{"height", 12}, {"trunk", .042}, {"flare", .65}, {"bole", .24}, {"crown_width", 1.12}, {"branches", 7}, {"spread", .74}, {"gnarl", .7}, {"clumps", .65}, {"leaf", .05}},
         {{"leaves", 0x4f7f33}}},
        {"maple", "broadleaf", {{"height", 12}, {"trunk", .032}, {"bole", .25}, {"crown_width", .78}, {"crown_taper", .12}, {"branches", 9}, {"spread", .45}, {"clumps", .5}, {"leaf", .052}, {"leaf_aspect", .75}}, {{"leaves", 0x5a9440}}},
        {"birch", "broadleaf", {{"height", 14}, {"trunk", .016}, {"flare", .25}, {"bole", .28}, {"crown_width", .44}, {"crown_taper", .4}, {"branches", 11}, {"spread", .24}, {"gnarl", .25}, {"droop", .22}, {"clumps", .6}, {"fullness", .55}, {"leaf", .034}, {"marks", .8}},
         {{"bark", 0xe6e1d6}, {"leaves", 0x7fae4a}}},
        {"cherry", "broadleaf", {{"height", 6.7}, {"trunk", .04}, {"bole", .22}, {"crown_width", 1.15}, {"branches", 6}, {"spread", .68}, {"gnarl", .55}, {"clumps", .6}, {"leaf", .055}, {"leaf_aspect", .8}, {"flowers", .9}},
         {{"leaves", 0x6e9a4a}, {"flowers", 0xffbfcf}, {"bark", 0x5a3a34}}},
        {"willow", "broadleaf", {{"height", 10}, {"trunk", .045}, {"bole", .24}, {"crown_width", 1.05}, {"branches", 7}, {"spread", .62}, {"gnarl", .5}, {"droop", .9}, {"clumps", .3}, {"fullness", .8}, {"leaf", .05}, {"leaf_aspect", .32}},
         {{"leaves", 0x8db35a}}},
        {"poplar", "broadleaf", {{"height", 18}, {"trunk", .02}, {"bole", .1}, {"crown_width", .24}, {"crown_taper", .3}, {"branches", 16}, {"spread", .05}, {"gnarl", .15}, {"clumps", .35}, {"fullness", .9}, {"leaf", .03}}, {{"leaves", 0x4d8a3c}}},
        {"cedar", "conifer", {{"height", 12}, {"trunk", .035}, {"bole", .14}, {"width", .8}, {"shape", .3}, {"tiers", 8}, {"boughs", 7}, {"droop", .05}, {"layering", .95}}, {{"leaves", 0x2f6250}}},
        {"pine", "conifer", {{"height", 16}, {"trunk", .02}, {"bole", .55}, {"width", .58}, {"tiers", 9}, {"pads", 1}}, {{"bark", 0x9a6240}, {"leaves", 0x3d6b40}}},
        {"spruce", "conifer", {{"height", 18}, {"trunk", .018}, {"bole", .04}, {"width", .4}, {"shape", 0}, {"tiers", 20}, {"boughs", 8}, {"droop", .6}, {"layering", .35}}, {{"leaves", 0x2b5743}}},
        {"fir", "conifer", {{"height", 14}, {"trunk", .02}, {"bole", .05}, {"width", .42}, {"shape", .12}, {"tiers", 14}, {"droop", .12}, {"layering", .7}}, {{"leaves", 0x326349}}},
        {"cypress", "conifer", {{"height", 12}, {"trunk", .016}, {"bole", .03}, {"width", .17}, {"shape", .85}, {"tiers", 16}, {"boughs", 7}, {"droop", 0}, {"layering", .05}}, {{"leaves", 0x345a42}}},
        {"larch", "conifer", {{"height", 16}, {"trunk", .018}, {"bole", .15}, {"width", .4}, {"shape", .1}, {"tiers", 13}, {"droop", .4}, {"layering", .6}, {"fullness", .55}, {"deciduous", 1}}, {{"leaves", 0x7a9e4a}}},
        {"palm", "palm", {{"height", 9}, {"curve", .35}, {"fronds", 17}, {"frond_length", .4}, {"droop", .6}}, {}},
        {"date_palm", "palm", {{"height", 11}, {"trunk", .028}, {"curve", .05}, {"fronds", 30}, {"frond_length", .34}, {"frond_width", .36}, {"droop", .5}, {"rings", 2}},
         {{"leaves", 0x5f8a54}, {"bark", 0x8a6c48}}},
        {"bush", "shrub", {{"height", 1.75}}, {}},
        {"juniper", "shrub", {{"height", 2.2}, {"width", .6}, {"stems", 3}, {"clumps", .8}, {"leaf", .07}, {"leaf_aspect", .32}, {"fullness", 1}, {"deciduous", 0}}, {{"leaves", 0x2f5a48}}},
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

bool ages(const Design& d) {
  for (const Param& p : catalogue().archetype(d.type).params)
    if (std::string(p.name) == "age") return true;
  return false;
}

Growth grow(const Design& d, uint32_t variant) {
  Rng r(variant * 7919u + 17);
  Growth g;
  if (d.type == "broadleaf") g = broadleaf(d, r);
  else if (d.type == "conifer") g = conifer(d, r);
  else if (d.type == "palm") g = palm(d, r);
  else if (d.type == "shrub") g = shrub(d, r);
  else if (d.type == "herb") g = herb(d, r);
  else g = succulent(d, r);
  return g;
}

Mesh build(const Design& d, uint32_t variant, const std::string& name, Form form) { return assemble(d, grow(d, variant), variant, name, form); }

std::shared_ptr<const Mesh> cached(const Design& d, uint32_t variant, Form form) {
  static std::mutex lock;
  static std::map<std::string, std::shared_ptr<const Mesh>> made;
  std::string key = d.key() + "#" + std::to_string(variant) + "#" + std::to_string(form.detail) + (form.bare ? "#bare" : form.autumn ? "#autumn" : "");
  {
    std::lock_guard<std::mutex> g(lock);
    auto it = made.find(key);
    if (it != made.end()) return it->second;
  }
  auto m = std::make_shared<const Mesh>(build(d, variant, "plant", form));
  std::lock_guard<std::mutex> g(lock);
  return made.emplace(key, m).first->second;
}

}  // namespace tessera::plant
