// A single pose from numbers about the body.
#include <cmath>

#include "solver.hpp"
#include "tessera/body/motion.hpp"

namespace tessera::body {
namespace {

constexpr double kDeg = 180 / 3.141592653589793;

V3 place_of(const Json& j, const std::string& what, double most) {
  if (!j.is_array() || j.size() != 3) throw Error(what + " must be [x, y, z]");
  double v[3];
  for (size_t i = 0; i < 3; ++i) {
    if (!j[i].is_number() || !(std::fabs(j[i].number()) <= most)) throw Error(what + " must be three numbers within " + std::to_string(int(most)));
    v[i] = j[i].number();
  }
  return {v[0], v[1], v[2]};
}

const Json& object_of(const Json& ask, const char* name) {
  const Json& j = ask.get(name);
  if (!j.is_null() && !j.is_object()) throw Error(std::string(name) + " must be an object");
  return j;
}

int side_of(const std::string& part, const char* limb) {
  if (part == std::string(limb) + "_l") return 0;
  if (part == std::string(limb) + "_r") return 1;
  return -1;
}

Json json_of(V3 v) { return Json::list(std::vector<double>{v.x, v.y, v.z}); }

}  // namespace

Posed pose(const Design& d, const Json& ask) {
  if (d.type != "biped") throw Error("only a biped is posed");
  if (!ask.is_object()) throw Error("a pose must be an object");
  for (const auto& [name, v] : ask.members())
    if (name != "angles" && name != "reach" && name != "palm" && name != "grip" && name != "held" && name != "pelvis") throw Error("a pose has no '" + name + "'");
  const auto body = mover_of(d);
  const Mover& m = *body;
  const auto& dofs = m.dofs();
  const auto at = [&](const std::string& name) { return size_t(m.dof(name)); };

  Mover::Pose keep = m.standing();
  std::vector<char> locked(dofs.size(), 0);
  Mover::Ask want;
  want.rounds = 60;
  want.free.assign(dofs.size(), 0);
  bool legs[2] = {false, false};  // told by angles
  for (const auto& [name, v] : object_of(ask, "angles").members()) {
    const int k = m.dof_of_joint(name);
    if (k < 0 || dofs[size_t(k)].kind == Dof::kSlide) throw Error("no degree of freedom '" + name + "'");
    if (!v.is_number()) throw Error("angle '" + name + "' must be degrees");
    const Dof& o = dofs[size_t(k)];
    keep[size_t(k)] = (locked[size_t(k)] && o.name != name ? keep[size_t(k)] : 0) + v.number() / kDeg;
    locked[size_t(k)] = 1;
    for (const char* leg : {"hip", "knee", "ankle", "subtalar"})
      if (o.name.rfind(leg, 0) == 0) legs[o.name.find("_r.") != std::string::npos] = true;
  }
  for (size_t k = 0; k < dofs.size(); ++k)
    if (locked[k] && !(keep[k] >= dofs[k].lo - 1e-6 && keep[k] <= dofs[k].hi + 1e-6))
      throw Error("'" + dofs[k].name + "' goes from " + std::to_string(int(std::lround(dofs[k].lo * kDeg))) + " to " + std::to_string(int(std::lround(dofs[k].hi * kDeg))) + " degrees");
  if (ask.has("pelvis")) {
    const V3 p = place_of(ask.get("pelvis"), "pelvis", 3);
    keep[at("pelvis.x")] = p.x, keep[at("pelvis.y")] = p.y, keep[at("pelvis.z")] = p.z;
  }
  for (size_t k = 0; k < dofs.size(); ++k) {
    const std::string& b = m.human().rig.bones[size_t(dofs[k].bone)].name;
    bool finger = false;
    for (const char* f : {"thumb", "index", "middle", "ring", "pinky"}) finger |= b.rfind(f, 0) == 0;
    want.free[k] = !finger && !locked[k];
    // The pelvis goes along when the feet stand, unless it was put somewhere.
    if (dofs[k].bone == 0 && ((legs[0] && legs[1]) || (dofs[k].kind == Dof::kSlide && ask.has("pelvis")))) want.free[k] = 0;
  }

  bool sent[2] = {false, false};
  for (const auto& [part, v] : object_of(ask, "reach").members()) {
    Goal g;
    g.name = part, g.to = place_of(v, "reach", 5);
    if (const int s = side_of(part, "hand"); s >= 0) g.bone = m.bone(part), g.local = m.palm[s];
    else if (const int f = side_of(part, "foot"); f >= 0) g.bone = m.bone(part), sent[f] = true;
    else throw Error("reach is for hand_l, hand_r, foot_l and foot_r");
    want.goals.push_back(g);
  }
  for (const auto& [part, v] : object_of(ask, "palm").members()) {
    const int s = side_of(part, "hand");
    if (s < 0) throw Error("palm is for hand_l and hand_r");
    Goal g;
    g.kind = Goal::kFace, g.name = "palm of " + part, g.bone = m.bone(part), g.local = m.palm_out[s], g.to = place_of(v, "palm", 1000), g.weight = .5;
    if (len(g.to) < 1e-6) throw Error("palm must point somewhere");
    want.goals.push_back(g);
  }
  double grip[2] = {-1, -1}, held[2] = {0, 0};
  for (const char* what : {"grip", "held"})
    for (const auto& [part, v] : object_of(ask, what).members()) {
      const int s = side_of(part, "hand");
      const bool bar = std::string(what) == "held";
      if (s < 0) throw Error(std::string(what) + " is for hand_l and hand_r");
      if (!v.is_number() || !(v.number() >= (bar ? .003 : 0) && v.number() <= (bar ? .06 : 1))) throw Error(bar ? "held must be a radius of 0.003..0.06 m" : "grip must be 0..1");
      (bar ? held : grip)[s] = v.number();
    }
  for (int s = 0; s < 2; ++s) {
    if (legs[s] || sent[s]) continue;
    const std::string foot = s ? "foot_r" : "foot_l";
    Goal g;
    g.name = foot, g.bone = m.bone(foot), g.to = m.home(g.bone);
    want.goals.push_back(g);
    g.name.clear(), g.kind = Goal::kTurn, g.turn = Q{}, g.weight = .5;
    want.goals.push_back(g);
  }

  Mover::Pose x = keep;
  // A straight knee or elbow does not know which way to bend.
  for (const char* t : {"_l", "_r"})
    for (const char* j : {"hip", "knee", "elbow"})
      if (const size_t k = at(j + std::string(t) + ".flexion"); !locked[k]) x[k] = std::max(x[k], .25);
  m.solve(x, keep, want);

  Posed out;
  Json touching = Json::object(), bars = Json::object();
  // Closed fingers are thicker than open ones: the arms make room for them.
  Bar bar[2];
  bool closed = false;
  for (int s = 0; s < 2; ++s) {
    if (grip[s] < 0 && held[s] == 0) continue;
    const std::string hand = s ? "hand_r" : "hand_l", t = s ? "_r" : "_l";
    if (held[s] > 0) {
      // Across the palm, under the roots of the fingers.
      const V3 h = m.home(m.bone(hand)), index = m.home(m.bone("index1" + t)) - h, little = m.home(m.bone("pinky1" + t)) - h;
      const V3 across = unit(little - index), root = (index + little) * .5;
      const double back = std::min(held[s] + .012 * m.size(), .45 * len(root));  // clear of the fingers while they are straight
      const V3 low = root * (1 - back / len(root)), mid = low + m.palm_out[s] * (dot(m.palm[s] - low, m.palm_out[s]) + held[s]);
      bar[s].a = mid - across * .06 * m.size(), bar[s].b = mid + across * .06 * m.size(), bar[s].r = held[s];
    }
    touching[hand] = m.close(x, s, grip[s] < 0 ? 1 : grip[s], held[s] > 0 ? &bar[s] : nullptr);
    closed = true;
  }
  if (closed) {
    for (size_t k = 0; k < dofs.size(); ++k)
      if (dofs[k].bone != 0 && !want.free[k]) keep[k] = x[k];
    m.solve(x, keep, want);
  }
  const Placed p = m.place(x);
  for (int s = 0; s < 2; ++s) {
    const std::string hand = s ? "hand_r" : "hand_l";
    if (held[s] > 0) {
      Json b = Json::object();
      b["from"] = json_of(m.point(p, m.bone(hand), bar[s].a)), b["to"] = json_of(m.point(p, m.bone(hand), bar[s].b)), b["radius"] = bar[s].r;
      bars[hand] = b;
    }
  }

  Json angles = Json::object(), missed = Json::object();
  for (size_t k = 0; k < dofs.size(); ++k)
    if (dofs[k].kind != Dof::kSlide) angles[dofs[k].name] = std::round(x[k] * kDeg * 100) / 100;
  for (const Goal& g : want.goals)
    if (!g.name.empty()) missed[g.name] = g.kind == Goal::kAt ? m.miss(p, g) : m.miss(p, g) * kDeg;
  out.report = Json::object();
  out.report["pelvis"] = json_of(p.at[0] - m.home(0));
  out.report["angles"] = angles, out.report["missed"] = missed, out.report["inside"] = m.inside(x), out.report["touching"] = touching, out.report["held"] = bars;
  out.clip = still(m.human().rig, m.frame(x), "pose");
  return out;
}

}  // namespace tessera::body
