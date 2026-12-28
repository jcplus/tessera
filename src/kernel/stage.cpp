// The stage: presented meshes and places as plain lists that say when they changed.
#include "tessera/kernel/stage.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace tessera {

constexpr int kLampRow = 19;

uint64_t mark_of(const void* data, size_t bytes) {
  const auto* p = static_cast<const unsigned char*>(data);
  uint64_t key = 1469598103934665603ull ^ bytes, v = 0;
  size_t i = 0;
  for (; i + 8 <= bytes; i += 8) std::memcpy(&v, p + i, 8), key = (key ^ v) * 1099511628211ull, key ^= key >> 29;
  v = 0;
  if (i < bytes) std::memcpy(&v, p + i, bytes - i), key = (key ^ v) * 1099511628211ull, key ^= key >> 29;
  return key;
}

// Whether two lists of as many 32-bit values are the same to the last bit; stops soon after the first that differs.
static bool alike(const void* a, const void* b, size_t count) {
  const auto *p = static_cast<const unsigned char*>(a), *q = static_cast<const unsigned char*>(b);
  constexpr size_t kBlock = 256;
  uint32_t x[kBlock], y[kBlock];
  for (size_t i = 0; i < count; i += kBlock) {
    const size_t n = std::min(kBlock, count - i);
    std::memcpy(x, p + i * 4, n * 4), std::memcpy(y, q + i * 4, n * 4);
    uint32_t differs = 0;
    for (size_t k = 0; k < n; ++k) differs |= x[k] ^ y[k];
    if (differs) return false;
  }
  return true;
}

void Stage::put(List& to, int comps, std::vector<float>&& values) {
  if (!to.version || values.size() != to.floats.size() || !alike(values.data(), to.floats.data(), values.size())) to.version = ++changes_;
  to.comps = comps, to.floats = std::move(values);
}
void Stage::put(List& to, std::vector<uint32_t>&& values) {
  if (!to.version || values.size() != to.whole.size() || !alike(values.data(), to.whole.data(), values.size())) to.version = ++changes_;
  to.comps = 1, to.whole = std::move(values);
}

void Stage::take(Scene&& scene) {
  for (auto it = props_.begin(); it != props_.end();) {
    const bool asked = scene.from_engine(it->second.mesh.from) && scene.wants(it->first);
    if (asked && !scene.find(it->first)) it = props_.erase(it);
    else ++it;
  }
  for (Mesh& m : scene.meshes) {
    if (!scene.wants(m.name) || !scene.from_engine(m.from)) continue;
    Prop& p = props_[m.name];
    auto list = [&](const char* part, int comps, std::vector<float>& values) {
      if (values.empty()) p.lists.erase(part);
      else put(p.lists[part], comps, std::move(values));
    };
    const auto places = scene.instances.find(m.name);
    p.placed = places != scene.instances.end(), p.moves = false, p.places.clear();
    if (p.placed) {
      p.places = std::move(places->second);
      std::vector<float> rows;
      rows.reserve(p.places.size() * kPlaceRow);
      for (const Instance& s : p.places) {
        rows.insert(rows.end(), {s.x, s.y, s.z, s.yaw, s.sx, s.sy, s.sz, s.r, s.g, s.b, float(s.clip), s.time, s.film, s.lean_x, s.lean_z, s.foot_l, s.foot_r, s.rise_x, s.rise_z, s.pitch, s.roll});
        p.moves |= m.skin && (s.clip >= 0 || s.foot_l != 0 || s.foot_r != 0 || s.mix);
      }
      put(p.lists["instances"], kPlaceRow, std::move(rows));
      // Weights of the morphs, a row for each place.
      std::vector<float> mix;
      const size_t kinds = m.skin ? m.skin->morphs.size() : 0;
      if (kinds && std::any_of(p.places.begin(), p.places.end(), [](const Instance& s) { return bool(s.mix); }))
        for (const Instance& s : p.places) {
          if (s.mix && s.mix->size() == kinds) mix.insert(mix.end(), s.mix->begin(), s.mix->end());
          else mix.resize(mix.size() + kinds, 0.f);
        }
      list("mix", int(kinds), mix);
    } else p.lists.erase("instances");
    list("colors", 3, m.colors), list("film", 1, m.film), list("materials", 4, m.materials), list("tangents", 3, m.tangents), list("charge", 2, m.charge);
    auto whole = [&](const char* part, std::vector<uint32_t>& values) {
      if (values.empty()) p.lists.erase(part);
      else put(p.lists[part], std::move(values));
    };
    whole("indices", m.indices), whole("ids", m.ids);
    if (p.moves) {  // still needed to pose it
      auto at = m.positions, facing = m.normals;
      list("positions", 3, at), list("normals", 3, facing);
    } else {
      list("positions", 3, m.positions), list("normals", 3, m.normals);
      p.lists.erase("posed"), p.lists.erase("posed_normals"), p.posed = 0;
    }
    p.mesh = std::move(m);
  }
  if (scene.names.empty() || scene.wants("lamps")) {
    std::erase_if(lit_, [&](const auto& e) { return scene.from_engine(e.first); });
    for (const Lamp& l : scene.lamps) {
      if (!scene.from_engine(l.from)) continue;
      auto& rows = lit_[l.from];
      rows.insert(rows.end(), {l.at[0], l.at[1], l.at[2], l.color[0], l.color[1], l.color[2], l.face[0], l.face[1], l.face[2], l.half_w, l.half_h, l.cast, l.reach, float(l.body), l.way[0], l.way[1], l.way[2], l.hot, l.spill});
    }
    std::vector<float> all;
    for (const auto& [id, rows] : lit_) all.insert(all.end(), rows.begin(), rows.end());
    put(lamps_, kLampRow, std::move(all));
  }
}

// Each place with its own vertices as its joints bend them, before it is
// turned, scaled and set down.
void Stage::pose(Prop& p) {
  const auto mixed = p.lists.find("mix");
  const uint32_t now = std::max(p.lists["instances"].version, mixed == p.lists.end() ? 0u : mixed->second.version);
  if (p.posed == now) return;
  std::vector<float> at, facing, all, turned;
  for (const Instance& s : p.places) {
    Pose pose = pose_of(*p.mesh.skin, s.clip, s.time);
    if (s.foot_l != 0 || s.foot_r != 0) solve_foot_ik(*p.mesh.skin, pose, s.foot_l, s.foot_r);
    posed(p.mesh, pose, at, facing, s.mix.get());
    all.insert(all.end(), at.begin(), at.end()), turned.insert(turned.end(), facing.begin(), facing.end());
  }
  put(p.lists["posed"], 3, std::move(all)), put(p.lists["posed_normals"], 3, std::move(turned));
  p.posed = now;
}

bool Stage::view(const std::string& mesh, const std::string& part, View& out) {
  const List* l = nullptr;
  if (mesh.empty()) {
    if (part == "lamps") l = &lamps_;
  } else if (auto it = props_.find(mesh); it != props_.end()) {
    Prop& p = it->second;
    if (p.moves && (part == "posed" || part == "posed_normals")) pose(p);
    if (auto at = p.lists.find(part); at != p.lists.end()) l = &at->second;
  }
  if (!l || !l->version) return false;
  const bool whole = l->floats.empty();
  out.data = whole ? static_cast<const void*>(l->whole.data()) : l->floats.data();
  out.count = (whole ? l->whole.size() : l->floats.size()) / size_t(l->comps), out.comps = l->comps, out.version = l->version;
  return true;
}

Json Stage::told() const {
  Json r = Json::object();
  Json& list = r["meshes"] = Json::array();
  for (const auto& [name, p] : props_) {
    Json j = Json::object();
    j["name"] = name, j["engine"] = p.mesh.from;
    j["material"] = Json::list<double>({p.mesh.material.roughness, p.mesh.material.metal, p.mesh.material.sheen, p.mesh.material.specular});
    j["double_sided"] = p.mesh.double_sided, j["casts_shadow"] = p.mesh.casts_shadow, j["glows"] = p.mesh.glows, j["thin"] = p.mesh.thin, j["steady"] = p.mesh.steady, j["moves"] = p.moves;
    if (p.placed) j["instances"] = p.places.size();
    for (const auto& [part, l] : p.lists) j["parts"][part] = double(l.version);
    list.push(std::move(j));
  }
  r["lamps"] = lamps_.floats.size() / size_t(kLampRow);
  return r;
}

}  // namespace tessera
