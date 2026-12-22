#include "tessera/body/joints.hpp"

#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <map>
#include <mutex>
#include <set>

namespace tessera::body {
namespace {

#include "joint_tables.inc"

std::string text_of(const unsigned char* bytes) { return std::string(reinterpret_cast<const char*>(bytes)); }

bool is_angle_pair(const Json& r) { return r.is_array() && r.size() == 2 && r[0].is_number() && r[1].is_number(); }

Json expand_dof(const std::string& joint, const Json& d, int counts[2]) {
  const std::string where = joint + "." + d.text("axis", "?");
  for (const char* k : {"axis", "negative", "positive"})
    if (!d.get(k).is_string()) throw Error(where + ": " + k + " must be a name");
  const Json& r = d.get("range");
  const Json& c = d.get("comfort");
  const Json& k = d.get("stiffness");
  if (!r.is_null()) {
    if (!is_angle_pair(r)) throw Error(where + ": range must be [min, max]");
    if (!(r[0].number() <= 0 && 0 <= r[1].number())) throw Error(where + ": the default pose (0) must lie inside the range");
  } else counts[0]++;
  if (!c.is_null()) {
    if (!c.is_number()) throw Error(where + ": comfort must be a number");
    if (r.is_null()) throw Error(where + ": comfort needs a range");
    if (c.number() < r[0].number() || c.number() > r[1].number()) throw Error(where + ": comfort lies outside the range");
  } else counts[1]++;
  if (!k.is_null() && (!k.is_number() || !(k.number() > 0))) throw Error(where + ": stiffness must be positive");
  return d;
}

Json build(const std::string& archetype, const std::string& text) {
  const Json src = Json::parse(text);
  if (src.text("archetype", "") != archetype) throw Error("joint table archetype mismatch");
  Json out = Json::object();
  out["archetype"] = archetype;
  out["units"] = src.get("units");
  out["stiffness_units"] = src.get("stiffness_units");
  out["default_pose"] = src.get("default_pose");
  Json joints = Json::array();
  std::map<std::string, bool> sided;    // data name -> sided
  std::set<std::string> dofs;           // expanded "joint.axis"
  std::map<std::string, bool> constant; // expanded "joint.axis" -> has a constant stiffness
  int counts[2] = {0, 0};
  int roots = 0;
  for (const auto& j : src.get("joints").items()) {
    const std::string name = j.text("name", "");
    if (name.empty() || sided.count(name)) throw Error("joint names must be unique and non-empty: " + name);
    const bool is_sided = j.flag("sided", false), free = j.flag("free", false);
    const Json& parent = j.get("parent");
    if (parent.is_null()) roots++;
    else if (!parent.is_string() || !sided.count(parent.string())) throw Error(name + ": parent must be listed before it");
    if (!j.get("dof").is_array() || !j.get("dof").size()) throw Error(name + ": needs degrees of freedom");
    sided[name] = is_sided;
    for (const char* side : is_sided ? std::initializer_list<const char*>{"_l", "_r"} : std::initializer_list<const char*>{""}) {
      Json e = Json::object();
      e["name"] = name + side;
      if (parent.is_null()) e["parent"] = nullptr;
      else e["parent"] = parent.string() + (sided[parent.string()] ? side : "");
      if (free) e["free"] = true;
      Json list = Json::array();
      for (const auto& d : j.get("dof").items()) {
        if (free) {
          if (!d.get("range").is_null()) throw Error(name + ": a free joint has no range");
          list.push(d);
        } else list.push(expand_dof(name, d, counts));
        if (!dofs.insert(name + side + "." + d.text("axis", "")).second) throw Error(name + ": repeated axis");
        constant[name + side + "." + d.text("axis", "")] = d.get("stiffness").is_number();
      }
      e["dof"] = list;
      joints.push(e);
    }
  }
  if (roots != 1) throw Error("a joint table has exactly one root");
  Json couplings = Json::array();
  for (const auto& c : src.get("couplings").items()) {
    const std::string f = c.text("follower", ""), l = c.text("leader", "");
    const double ratio = c.num("ratio", NAN);
    if (!std::isfinite(ratio)) throw Error("coupling " + f + ": ratio must be a number");
    auto split = [](const std::string& s) { auto p = s.find('.'); return std::pair{s.substr(0, p), p == std::string::npos ? std::string() : s.substr(p)}; };
    for (const char* side : c.flag("sided", false) ? std::initializer_list<const char*>{"_l", "_r"} : std::initializer_list<const char*>{""}) {
      auto [fj, fa] = split(f);
      auto [lj, la] = split(l);
      const std::string F = fj + side + fa, L = lj + side + la;
      if (!dofs.count(F) || !dofs.count(L)) throw Error("coupling " + F + " <- " + L + ": unknown degree of freedom");
      if (F == L) throw Error("coupling " + F + ": a degree of freedom cannot follow itself");
      Json e = Json::object();
      e["follower"] = F;
      e["leader"] = L;
      e["ratio"] = ratio;
      couplings.push(e);
    }
  }
  // Passive elastic terms; a degree of freedom gets its stiffness either from a constant or from terms, not both.
  Json passive = Json::array();
  std::set<std::string> curved;
  for (const auto& t : src.get("passive").items()) {
    const std::string kind = t.text("kind", "");
    for (const char* side : t.flag("sided", false) ? std::initializer_list<const char*>{"_l", "_r"} : std::initializer_list<const char*>{""}) {
      auto sided_name = [&](const std::string& s) {
        auto p = s.find('.');
        const std::string F = p == std::string::npos ? s : s.substr(0, p) + side + s.substr(p);
        if (!dofs.count(F)) throw Error("passive term: unknown degree of freedom " + F);
        if (constant[F]) throw Error("passive term: " + F + " already has a constant stiffness");
        return F;
      };
      Json e = Json::object();
      e["kind"] = kind;
      if (kind == "exp") {
        const double scale = t.num("scale", NAN), bias = t.num("bias", NAN);
        if (!(scale > 0) || !std::isfinite(bias)) throw Error("passive exp term: scale must be positive and bias a number");
        if (!t.get("weights").is_object() || !t.get("weights").members().size()) throw Error("passive exp term: needs weights");
        Json w = Json::object();
        for (const auto& [dof, v] : t.get("weights").members()) {
          if (!v.is_number() || v.number() == 0) throw Error("passive exp term: weights must be non-zero numbers");
          const std::string F = sided_name(dof);
          w[F] = v.number();
          curved.insert(F);
        }
        e["scale"] = scale;
        e["weights"] = w;
        e["bias"] = bias;
      } else if (kind == "torque") {
        const double value = t.num("value", NAN);
        if (!std::isfinite(value)) throw Error("passive torque term: value must be a number");
        e["dof"] = sided_name(t.text("dof", ""));
        e["value"] = value;
      } else throw Error("passive term: kind must be exp or torque");
      passive.push(e);
    }
  }
  int unset_stiffness = 0;
  for (const auto& [dof, has] : constant)
    if (!has && !curved.count(dof)) unset_stiffness++;
  for (const auto& j : joints.items())  // the free root has no stiffness either way
    if (j.flag("free", false)) unset_stiffness -= int(j.get("dof").size());
  out["joints"] = joints;
  out["couplings"] = couplings;
  out["passive"] = passive;
  Json unset = Json::object();
  unset["range"] = counts[0];
  unset["comfort"] = counts[1];
  unset["stiffness"] = unset_stiffness;
  out["unset"] = unset;
  out["dof_count"] = int(dofs.size());
  return out;
}

std::string fixed(double v) {
  char b[32];
  std::snprintf(b, sizeof b, "%g", v);
  return b;
}

}  // namespace

const Json& joint_table(const std::string& archetype) {
  static std::mutex lock;
  static std::map<std::string, Json> tables;
  std::lock_guard<std::mutex> guard(lock);
  auto it = tables.find(archetype);
  if (it != tables.end()) return it->second;
  const unsigned char* raw = archetype == "biped"      ? biped_joints
                           : archetype == "quadruped" ? quadruped_joints
                           : archetype == "winged"    ? winged_joints
                           : archetype == "finned"    ? finned_joints
                                                      : nullptr;
  if (!raw) throw Error("no joint table for archetype " + archetype);
  return tables.emplace(archetype, build(archetype, text_of(raw))).first->second;
}

Json passive_state(const std::string& archetype, const Json& pose) {
  const Json& t = joint_table(archetype);
  constexpr double kRad = 3.14159265358979323846 / 180;
  std::map<std::string, double> angle;        // radians
  std::map<std::string, const Json*> dof_of;  // expanded name -> degree of freedom
  std::set<std::string> free;
  for (const auto& j : t.get("joints").items())
    for (const auto& d : j.get("dof").items()) {
      if (j.flag("free", false)) free.insert(j.text("name", "") + "." + d.text("axis", ""));
      dof_of[j.text("name", "") + "." + d.text("axis", "")] = &d;
      angle[j.text("name", "") + "." + d.text("axis", "")] = 0;
    }
  if (!pose.is_null() && !pose.is_object()) throw Error("pose must be an object of degree of freedom -> degrees");
  if (pose.is_object())
    for (const auto& [name, v] : pose.members()) {
      auto it = dof_of.find(name);
      if (it == dof_of.end()) throw Error("pose: unknown degree of freedom " + name);
      if (!v.is_number() || !std::isfinite(v.number())) throw Error("pose: " + name + " must be a number of degrees");
      const Json& r = it->second->get("range");
      if (!r.is_null() && (v.number() < r[0].number() || v.number() > r[1].number()))
        throw Error("pose: " + name + " = " + fixed(v.number()) + " lies outside its range [" + fixed(r[0].number()) + ", " + fixed(r[1].number()) + "]");
      if (r.is_null() && !free.count(name) && v.number() != 0) throw Error("pose: " + name + " has no range yet and stays at 0");
      angle[name] = v.number() * kRad;
    }
  std::map<std::string, double> torque;
  std::map<std::pair<std::string, std::string>, double> k;  // ordered pair, a <= b
  for (const auto& e : t.get("passive").items()) {
    if (e.text("kind", "") == "torque") {
      torque[e.text("dof", "")] += e.num("value", 0);
      continue;
    }
    const auto& w = e.get("weights").members();
    double u = e.num("bias", 0);
    for (const auto& [dof, v] : w) u += v.number() * angle[dof];
    const double g = e.num("scale", 0) * std::exp(u);
    for (const auto& [a, wa] : w) {
      torque[a] -= g * wa.number();
      for (const auto& [b, wb] : w)
        if (a <= b) k[{a, b}] += g * wa.number() * wb.number();
    }
  }
  Json stiffness = Json::object(), coupled = Json::array(), torques = Json::object(), unset = Json::array();
  for (const auto& j : t.get("joints").items()) {
    if (j.flag("free", false)) continue;
    for (const auto& d : j.get("dof").items()) {
      const std::string n = j.text("name", "") + "." + d.text("axis", "");
      if (d.get("stiffness").is_number()) stiffness[n] = d.get("stiffness").number();
      else if (k.count({n, n})) {
        stiffness[n] = k[{n, n}];
        torques[n] = torque[n];
      } else unset.push(n);
    }
  }
  for (const auto& [ab, v] : k)
    if (ab.first != ab.second) {
      Json c = Json::object();
      c["a"] = ab.first;
      c["b"] = ab.second;
      c["stiffness"] = v;
      coupled.push(c);
    }
  Json out = Json::object();
  out["stiffness"] = stiffness;
  out["coupled"] = coupled;
  out["torque"] = torques;
  out["unset"] = unset;
  out["units"] = "stiffness N*m/rad, torque N*m (positive along the positive direction of the degree of freedom)";
  return out;
}

}  // namespace tessera::body
