// glTF binary and OBJ writers.
#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

#include "tessera/kernel.hpp"
#include "io/bytes.hpp"

namespace tessera::io {

// ---------------------------------------------------------------- glTF
std::vector<uint8_t> glb(const Scene& scene, const Json&) {
  std::vector<uint8_t> bin;
  Json doc = Json::object();
  doc["asset"]["version"] = "2.0";
  doc["asset"]["generator"] = std::string("Tessera ") + kVersion;
  doc["scene"] = 0;
  Json material = Json::object();
  material["name"] = "tessera_vertex_color";
  material["doubleSided"] = true;
  material["pbrMetallicRoughness"]["metallicFactor"] = 0;
  material["pbrMetallicRoughness"]["roughnessFactor"] = 0.92;
  doc["materials"] = Json::array();
  doc["materials"].push(material);
  if (std::any_of(scene.meshes.begin(), scene.meshes.end(), [](const Mesh& m) { return m.glows; })) {
    material["name"] = "tessera_light";
    material["extensions"]["KHR_materials_unlit"] = Json::object();
    doc["materials"].push(material);
    doc["extensionsUsed"] = Json::list(std::vector<std::string>{"KHR_materials_unlit"});
  }
  // Built as locals and attached at the end: references into a growing
  // object would not stay valid.
  Json accessors = Json::array(), views = Json::array();
  auto view = [&](const void* p, size_t bytes, int target) {
    while (bin.size() % 4) bin.push_back(0);
    Json v = Json::object();
    v["buffer"] = 0;
    v["byteOffset"] = bin.size();
    v["byteLength"] = bytes;
    if (target) v["target"] = target;
    const uint8_t* b = static_cast<const uint8_t*>(p);
    bin.insert(bin.end(), b, b + bytes);
    views.push(v);
    return int(views.size() - 1);
  };
  auto vec3 = [&](const std::vector<float>& f, bool bounds) {
    Json a = Json::object();
    a["bufferView"] = view(f.data(), f.size() * 4, 34962);
    a["componentType"] = 5126;
    a["count"] = f.size() / 3;
    a["type"] = "VEC3";
    if (bounds) {
      float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
      for (size_t i = 0; i < f.size(); ++i) lo[i % 3] = std::min(lo[i % 3], f[i]), hi[i % 3] = std::max(hi[i % 3], f[i]);
      a["min"] = Json::array(), a["max"] = Json::array();
      for (int k = 0; k < 3; ++k) a["min"].push(lo[k]), a["max"].push(hi[k]);
    }
    accessors.push(a);
    return int(accessors.size() - 1);
  };
  Json meshes = Json::array(), nodes = Json::array();
  Json roots = Json::array();
  for (const Mesh& m : scene.meshes) {
    if (m.positions.empty() || m.indices.empty()) continue;
    Json prim = Json::object();
    prim["attributes"]["POSITION"] = vec3(m.positions, true);
    if (m.normals.size() == m.positions.size()) prim["attributes"]["NORMAL"] = vec3(m.normals, false);
    if (m.colors.size() == m.positions.size()) {
      std::vector<float> shown = m.colors;
      if (m.glows)  // light may be brighter than a colour can be
        for (float& v : shown) v = std::min(v, 1.f);
      prim["attributes"]["COLOR_0"] = vec3(shown, false);
    }
    Json ia = Json::object();
    ia["bufferView"] = view(m.indices.data(), m.indices.size() * 4, 34963);
    ia["componentType"] = 5125;
    ia["count"] = m.indices.size();
    ia["type"] = "SCALAR";
    accessors.push(ia);
    prim["indices"] = int(accessors.size() - 1);
    prim["material"] = m.glows ? 1 : 0;
    Json mesh = Json::object();
    mesh["name"] = m.name;
    mesh["primitives"] = Json::array();
    mesh["primitives"].push(prim);
    meshes.push(mesh);
    int mi = int(meshes.size() - 1);
    auto it = scene.instances.find(m.name);
    if (it == scene.instances.end()) {
      Json node = Json::object();
      node["name"] = m.name;
      node["mesh"] = mi;
      nodes.push(node);
      roots.push(int(nodes.size() - 1));
      continue;
    }
    Json group = Json::object();
    group["name"] = m.name + "_instances";
    group["children"] = Json::array();
    size_t gi = nodes.size();
    nodes.push(group);
    for (size_t i = 0; i < it->second.size(); ++i) {
      const Instance& s = it->second[i];
      const Rotation q = turned(s.yaw, s.pitch, s.roll);
      Json node = Json::object();
      node["name"] = m.name + "_" + std::to_string(i);
      node["mesh"] = mi;
      node["translation"] = Json::list(std::vector<float>{s.x, s.y, s.z});
      node["rotation"] = Json::list(std::vector<float>{float(q.v.x), float(q.v.y), float(q.v.z), float(q.w)});
      node["scale"] = Json::list(std::vector<float>{s.sx, s.sy, s.sz});
      nodes.push(node);
      nodes[gi]["children"].push(int(nodes.size() - 1));
    }
    roots.push(int(gi));
  }
  // Rigged meshes: the world above shows them in their rest pose; a second
  // scene holds one skinned copy of each with its skeleton and its clips.
  auto floats = [&](const std::vector<float>& f, const char* type, int comps) {
    Json a = Json::object();
    a["bufferView"] = view(f.data(), f.size() * 4, 0);
    a["componentType"] = 5126;
    a["count"] = f.size() / size_t(comps);
    a["type"] = type;
    accessors.push(a);
    return int(accessors.size() - 1);
  };
  Json skins = Json::array(), animations = Json::array(), rig_roots = Json::array();
  for (const Mesh& m : scene.meshes) {
    if (!m.skin || m.positions.empty() || m.skin->joint_ids.size() != m.positions.size() / 3 * 4) continue;
    const Skin& sk = *m.skin;
    Json prim = Json::object();
    prim["attributes"]["POSITION"] = vec3(m.positions, true);
    if (m.normals.size() == m.positions.size()) prim["attributes"]["NORMAL"] = vec3(m.normals, false);
    if (m.colors.size() == m.positions.size()) prim["attributes"]["COLOR_0"] = vec3(m.colors, false);
    Json ja = Json::object();
    ja["bufferView"] = view(sk.joint_ids.data(), sk.joint_ids.size() * 2, 34962);
    ja["componentType"] = 5123;
    ja["count"] = sk.joint_ids.size() / 4;
    ja["type"] = "VEC4";
    accessors.push(ja);
    prim["attributes"]["JOINTS_0"] = int(accessors.size() - 1);
    prim["attributes"]["WEIGHTS_0"] = floats(sk.weights, "VEC4", 4);
    Json ia = Json::object();
    ia["bufferView"] = view(m.indices.data(), m.indices.size() * 4, 34963);
    ia["componentType"] = 5125;
    ia["count"] = m.indices.size();
    ia["type"] = "SCALAR";
    accessors.push(ia);
    prim["indices"] = int(accessors.size() - 1);
    prim["material"] = 0;
    Json mesh = Json::object();
    mesh["name"] = m.name + "_skinned";
    if (!sk.morphs.empty()) {  // the shape keys, only the vertices they move
      auto sparse = [&](const std::vector<uint32_t>& at, const std::vector<float>& d, bool bounds) {
        Json a = Json::object(), s = Json::object();
        a["componentType"] = 5126, a["count"] = m.positions.size() / 3, a["type"] = "VEC3";
        s["count"] = at.size();
        s["indices"]["bufferView"] = view(at.data(), at.size() * 4, 0), s["indices"]["componentType"] = 5125;
        s["values"]["bufferView"] = view(d.data(), d.size() * 4, 0);
        a["sparse"] = s;
        if (bounds) {
          float lo[3] = {}, hi[3] = {};
          for (size_t i = 0; i < d.size(); ++i) lo[i % 3] = std::min(lo[i % 3], d[i]), hi[i % 3] = std::max(hi[i % 3], d[i]);
          a["min"] = Json::array(), a["max"] = Json::array();
          for (int k = 0; k < 3; ++k) a["min"].push(lo[k]), a["max"].push(hi[k]);
        }
        accessors.push(a);
        return int(accessors.size() - 1);
      };
      Json targets = Json::array(), names = Json::array(), rest = Json::array();
      for (const Morph& h : sk.morphs) {
        if (h.at.empty()) continue;
        Json t = Json::object();
        t["POSITION"] = sparse(h.at, h.move, true);
        if (prim["attributes"].has("NORMAL")) t["NORMAL"] = sparse(h.at, h.turn, false);
        targets.push(t), names.push(h.name), rest.push(0);
      }
      prim["targets"] = targets;
      mesh["weights"] = rest, mesh["extras"]["targetNames"] = names;
    }
    mesh["primitives"] = Json::array();
    mesh["primitives"].push(prim);
    meshes.push(mesh);
    // Joints as nodes; the bind pose is a translation to each joint.
    const size_t first = nodes.size(), n = sk.joints.size();
    std::vector<float> bind(n * 3), ibm;
    for (size_t j = 0; j < n; ++j) {
      const Joint& jt = sk.joints[j];
      for (int k = 0; k < 3; ++k) bind[j * 3 + k] = jt.offset[k] + (jt.parent >= 0 ? bind[size_t(jt.parent) * 3 + k] : 0);
      Json node = Json::object();
      node["name"] = m.name + "_" + jt.name;
      node["translation"] = Json::list(std::vector<float>{jt.offset[0], jt.offset[1], jt.offset[2]});
      nodes.push(node);
      ibm.insert(ibm.end(), {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -bind[j * 3], -bind[j * 3 + 1], -bind[j * 3 + 2], 1});
    }
    for (size_t j = 0; j < n; ++j)
      if (sk.joints[j].parent >= 0) {
        Json& parent = nodes[first + size_t(sk.joints[j].parent)];
        if (!parent.has("children")) parent["children"] = Json::array();
        parent["children"].push(int(first + j));
      }
    Json skin = Json::object();
    skin["name"] = m.name + "_skin";
    skin["skeleton"] = int(first);
    skin["joints"] = Json::array();
    for (size_t j = 0; j < n; ++j) skin["joints"].push(int(first + j));
    skin["inverseBindMatrices"] = floats(ibm, "MAT4", 16);
    skins.push(skin);
    Json holder = Json::object();
    holder["name"] = m.name + "_rig";
    holder["mesh"] = int(meshes.size() - 1);
    holder["skin"] = int(skins.size() - 1);
    nodes.push(holder);
    Json group = Json::object();
    group["name"] = m.name;
    group["children"] = Json::array();
    group["children"].push(int(first));
    group["children"].push(int(nodes.size() - 1));
    nodes.push(group);
    rig_roots.push(int(nodes.size() - 1));
    // Clips: one animation each, looping (the last key repeats the first).
    for (const Clip& c : sk.clips) {
      if (c.frames <= 0) continue;
      std::vector<float> times;
      for (int f = 0; f <= c.frames; ++f) times.push_back(c.duration * float(f) / float(c.frames));
      Json ta = Json::object();
      ta["bufferView"] = view(times.data(), times.size() * 4, 0);
      ta["componentType"] = 5126;
      ta["count"] = times.size();
      ta["type"] = "SCALAR";
      ta["min"] = Json::list(std::vector<float>{0});
      ta["max"] = Json::list(std::vector<float>{c.duration});
      accessors.push(ta);
      int input = int(accessors.size() - 1);
      Json anim = Json::object();
      anim["name"] = m.name + "_" + c.name;
      anim["samplers"] = Json::array(), anim["channels"] = Json::array();
      auto channel = [&](size_t joint, const char* path, const std::vector<float>& values, const char* type, int comps) {
        Json smp = Json::object();
        smp["input"] = input;
        smp["output"] = floats(values, type, comps);
        smp["interpolation"] = "LINEAR";
        anim["samplers"].push(smp);
        Json ch = Json::object();
        ch["sampler"] = int(anim["samplers"].size() - 1);
        ch["target"]["node"] = int(first + joint);
        ch["target"]["path"] = path;
        anim["channels"].push(ch);
      };
      for (size_t j = 0; j < n; ++j) {
        std::vector<float> q;
        for (int f = 0; f <= c.frames; ++f) {
          const float* r = &c.rotations[(size_t(f % c.frames) * n + j) * 4];
          q.insert(q.end(), r, r + 4);
        }
        channel(j, "rotation", q, "VEC4", 4);
      }
      if (c.root.size() == size_t(c.frames) * 3) {
        std::vector<float> t;
        for (int f = 0; f <= c.frames; ++f)
          for (int k = 0; k < 3; ++k) t.push_back(sk.joints[0].offset[k] + c.root[size_t(f % c.frames) * 3 + size_t(k)]);
        channel(0, "translation", t, "VEC3", 3);
      }
      animations.push(anim);
    }
  }
  doc["accessors"] = std::move(accessors);
  doc["bufferViews"] = std::move(views);
  doc["meshes"] = std::move(meshes);
  doc["nodes"] = std::move(nodes);
  Json scene0 = Json::object();
  scene0["name"] = "world";
  scene0["nodes"] = roots;
  doc["scenes"] = Json::array();
  doc["scenes"].push(scene0);
  if (rig_roots.size()) {
    Json scene1 = Json::object();
    scene1["name"] = "rigs";
    scene1["nodes"] = rig_roots;
    doc["scenes"].push(scene1);
    doc["skins"] = std::move(skins);
    doc["animations"] = std::move(animations);
  }
  while (bin.size() % 4) bin.push_back(0);
  Json buffer = Json::object();
  buffer["byteLength"] = bin.size();
  doc["buffers"] = Json::array();
  doc["buffers"].push(buffer);
  std::string json = doc.dump();
  while (json.size() % 4) json += ' ';
  std::vector<uint8_t> out;
  le32(out, 0x46546C67), le32(out, 2), le32(out, uint32_t(12 + 8 + json.size() + 8 + bin.size()));
  le32(out, uint32_t(json.size())), le32(out, 0x4E4F534A);
  out.insert(out.end(), json.begin(), json.end());
  le32(out, uint32_t(bin.size())), le32(out, 0x004E4942);
  out.insert(out.end(), bin.begin(), bin.end());
  return out;
}

// ---------------------------------------------------------------- OBJ
// Vertex colours use the widely read "v x y z r g b" extension.
std::string obj(const Scene& scene, const Json&) {
  std::ostringstream o;
  o.precision(6);
  o << std::fixed;
  o << "# Tessera " << kVersion << "\n";
  size_t base = 1;
  auto emit = [&](const Mesh& m, const std::string& name, const Instance* s) {
    o << "o " << name << "\n";
    const Rotation q = s ? turned(s->yaw, s->pitch, s->roll) : Rotation{};
    for (size_t i = 0; i < m.positions.size(); i += 3) {
      float x = m.positions[i], y = m.positions[i + 1], z = m.positions[i + 2];
      if (s) {
        x *= s->sx, y *= s->sy, z *= s->sz;
        const V3 to = q.rotate({x, y, z});
        x = float(to.x) + s->x, y = float(to.y) + s->y, z = float(to.z) + s->z;
      }
      o << "v " << x << ' ' << y << ' ' << z;
      if (m.colors.size() == m.positions.size())
        o << ' ' << m.colors[i] * (s ? s->r : 1) << ' ' << m.colors[i + 1] * (s ? s->g : 1) << ' ' << m.colors[i + 2] * (s ? s->b : 1);
      o << "\n";
    }
    for (size_t i = 0; i < m.normals.size(); i += 3) {
      float x = m.normals[i], y = m.normals[i + 1], z = m.normals[i + 2];
      if (s) {
        const V3 to = q.rotate({x, y, z});
        x = float(to.x), y = float(to.y), z = float(to.z);
      }
      o << "vn " << x << ' ' << y << ' ' << z << "\n";
    }
    bool hasn = m.normals.size() == m.positions.size();
    for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
      o << 'f';
      for (int k = 0; k < 3; ++k) {
        size_t v = base + m.indices[t + k];
        o << ' ' << v;
        if (hasn) o << "//" << v;
      }
      o << "\n";
    }
    base += m.positions.size() / 3;
  };
  for (const Mesh& m : scene.meshes) {
    auto it = scene.instances.find(m.name);
    if (it == scene.instances.end()) emit(m, m.name, nullptr);
    else
      for (size_t i = 0; i < it->second.size(); ++i) emit(m, m.name + "_" + std::to_string(i), &it->second[i]);
  }
  return o.str();
}

}  // namespace tessera::io
