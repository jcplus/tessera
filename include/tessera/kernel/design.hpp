// Parametric designs: a family of archetypes (bodies, plants), each with
// named parameters and coloured regions, plus named presets. A design is
// one archetype with some values and colours set; the rest take defaults.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "tessera/kernel/json.hpp"

namespace tessera {

struct Param {
  const char* name;
  double value, lo, hi;
  const char* doc;
};

struct Archetype {
  std::string name;
  std::vector<Param> params;
  std::vector<std::string> regions;
  std::map<std::string, uint32_t> colors;  // defaults, sRGB hex
};

struct Catalogue;

struct Design {
  const Catalogue* catalogue = nullptr;
  std::string type;  // archetype name
  std::map<std::string, double> values;
  std::map<std::string, uint32_t> colors;
  std::string pattern = "none";
  double get(const std::string& name) const;
  uint32_t color(const std::string& region) const;
  std::string key() const;  // equal designs give equal keys
  Json describe() const;
};

struct Preset {
  std::string id, type;
  std::vector<std::pair<std::string, double>> values;
  std::vector<std::pair<std::string, uint32_t>> colors;
  std::string pattern = "none";
};

struct Catalogue {
  std::string family;  // what the designs are, for messages: "body", "plant"
  std::vector<Archetype> types;
  std::vector<Preset> presets;
  std::map<std::string, std::string> follow;  // region -> region it copies when not coloured
  std::vector<std::string> patterns = {"none"};

  const Archetype& archetype(const std::string& name) const;  // throws Error
  Design make(const std::string& type) const;
  Design preset(const std::string& id) const;  // throws Error
  // A preset name, or {preset|archetype, params:{name:value},
  // colors:{region:"#rrggbb" or number}, pattern}. Values are checked.
  Design read(const Json& j) const;
  // Every archetype: params with defaults and ranges, regions, presets;
  // `extra` adds archetype-specific fields.
  Json describe(const std::function<void(const std::string&, Json&)>& extra = {}) const;
};

}  // namespace tessera
