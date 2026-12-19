// Parametric designs shared by bodies and plants.
#include "tessera/kernel/design.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tessera {

const Archetype& Catalogue::archetype(const std::string& name) const {
  for (const Archetype& a : types)
    if (a.name == name) return a;
  std::string all;
  for (const Archetype& a : types) all += (all.empty() ? "" : ", ") + a.name;
  throw Error("unknown " + family + " archetype '" + name + "' (" + all + ")");
}

Design Catalogue::make(const std::string& type) const {
  archetype(type);
  Design d;
  d.catalogue = this, d.type = type;
  d.pattern = patterns.front();
  return d;
}

Design Catalogue::preset(const std::string& id) const {
  for (const Preset& p : presets)
    if (p.id == id) {
      Design d = make(p.type);
      for (auto& [k, v] : p.values) d.values[k] = v;
      for (auto& [k, v] : p.colors) d.colors[k] = v;
      d.pattern = p.pattern;
      return d;
    }
  std::string all;
  for (const Preset& p : presets) all += (all.empty() ? "" : ", ") + p.id;
  throw Error("unknown " + family + " preset '" + id + "' (" + all + ")");
}

namespace {
uint32_t parse_color(const Json& v) {
  if (v.is_number()) return uint32_t(v.number()) & 0xffffff;
  std::string s = v.is_string() ? v.string() : "";
  if (!s.empty() && s[0] == '#') s = s.substr(1);
  if (s.size() != 6 || s.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) throw Error("colour must be \"#rrggbb\" or a number");
  return uint32_t(std::stoul(s, nullptr, 16));
}
}  // namespace

Design Catalogue::read(const Json& j) const {
  if (j.is_string()) return preset(j.string());
  if (!j.is_object()) throw Error("a " + family + " is a preset name or {preset|archetype, params, colors, pattern}");
  Design d;
  if (j.has("preset")) d = preset(j.text("preset", ""));
  else if (j.has("archetype")) d = make(j.text("archetype", ""));
  else throw Error("a " + family + " needs 'preset' or 'archetype'");
  const Archetype& a = archetype(d.type);
  if (j.has("params")) {
    if (!j.get("params").is_object()) throw Error("params must be an object");
    for (const auto& [name, v] : j.get("params").members()) {
      const Param* found = nullptr;
      for (const Param& p : a.params)
        if (name == p.name) found = &p;
      if (!found) throw Error("unknown " + a.name + " param '" + name + "'");
      if (!v.is_number()) throw Error("param '" + name + "' must be a number");
      double x = v.number();
      if (!std::isfinite(x) || x < found->lo || x > found->hi) {
        char buf[96];
        std::snprintf(buf, sizeof buf, "param '%s' must be within %g..%g", name.c_str(), found->lo, found->hi);
        throw Error(buf);
      }
      d.values[name] = x;
    }
  }
  if (j.has("colors")) {
    if (!j.get("colors").is_object()) throw Error("colors must be an object");
    for (const auto& [region, v] : j.get("colors").members()) {
      if (std::find(a.regions.begin(), a.regions.end(), region) == a.regions.end()) throw Error("unknown " + a.name + " region '" + region + "'");
      d.colors[region] = parse_color(v);
    }
  }
  if (j.has("pattern")) {
    d.pattern = j.text("pattern", "none");
    if (std::find(patterns.begin(), patterns.end(), d.pattern) == patterns.end()) {
      std::string all;
      for (const auto& p : patterns) all += (all.empty() ? "" : ", ") + p;
      throw Error("pattern must be one of " + all);
    }
  }
  return d;
}

Json Catalogue::describe(const std::function<void(const std::string&, Json&)>& extra) const {
  Json out = Json::object();
  for (const Archetype& a : types) {
    Json e = Json::object();
    e["params"] = Json::object();
    for (const Param& p : a.params) {
      Json q = Json::object();
      q["default"] = p.value, q["min"] = p.lo, q["max"] = p.hi, q["doc"] = p.doc;
      e["params"][p.name] = q;
    }
    e["regions"] = Json::list(a.regions);
    e["presets"] = Json::array();
    for (const Preset& p : presets)
      if (p.type == a.name) e["presets"].push(p.id);
    if (extra) extra(a.name, e);
    out[a.name] = e;
  }
  return out;
}

double Design::get(const std::string& name) const {
  auto it = values.find(name);
  if (it != values.end()) return it->second;
  for (const Param& p : catalogue->archetype(type).params)
    if (name == p.name) return p.value;
  return 0;
}

uint32_t Design::color(const std::string& region) const {
  const auto& defaults = catalogue->archetype(type).colors;
  for (const auto* table : {&colors, &defaults})
    for (std::string r = region;;) {
      auto it = table->find(r);
      if (it != table->end()) return it->second;
      auto f = catalogue->follow.find(r);
      if (f == catalogue->follow.end()) break;
      r = f->second;
    }
  return 0x8a8580;
}

std::string Design::key() const {
  const Archetype& a = catalogue->archetype(type);
  std::string k = catalogue->family + ":" + type;
  char buf[48];
  for (const Param& p : a.params) {
    std::snprintf(buf, sizeof buf, "|%.4g", get(p.name));
    k += buf;
  }
  for (const std::string& r : a.regions) {
    std::snprintf(buf, sizeof buf, "|%06x", color(r));
    k += buf;
  }
  return k + "|" + pattern;
}

Json Design::describe() const {
  const Archetype& a = catalogue->archetype(type);
  Json o = Json::object();
  o["archetype"] = type;
  o["params"] = Json::object();
  for (const Param& p : a.params) o["params"][p.name] = get(p.name);
  o["colors"] = Json::object();
  char buf[8];
  for (const std::string& r : a.regions) {
    std::snprintf(buf, sizeof buf, "#%06x", color(r));
    o["colors"][r] = std::string(buf);
  }
  o["pattern"] = pattern;
  return o;
}

}  // namespace tessera
