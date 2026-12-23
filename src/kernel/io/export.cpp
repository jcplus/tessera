// Editor profiles and the shared export op.
#include <sys/stat.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

#include "tessera/kernel.hpp"
#include "io/bytes.hpp"

namespace tessera::io {

// ---------------------------------------------------------------- profiles
namespace {
struct Profile {
  std::string id, editor, up, handed;
  double unit;  // output units per metre
  std::vector<std::string> formats;
  bool flip_rows;  // heightmap row 0 at the far edge
  std::vector<std::string> steps;
};

Profile profile(const std::string& id) {
  if (id == "generic")
    return {id, "any", "Y", "right", 1, {"package", "heightmap", "cover", "water", "glb", "obj", "instances", "preview"}, false,
            {"scene.glb holds terrain, water, plants and buildings with vertex colours.",
             "heightmap.r16 / heightmap.png are 16-bit; heights = min + value/65535*(max-min) metres.",
             "data/*.f32 are raw little-endian float32 channels, row-major, size x size."}};
  if (id == "unreal")
    return {id, "Unreal Engine 5", "Z", "left", 100, {"heightmap", "cover", "glb", "instances", "preview"}, false,
            {"Landscape > Import from File > heightmap.r16. Set Scale X/Y to 100 and Scale Z to the value in heightmap.unreal_z_scale.",
             "Import scene.glb with Interchange (glTF) for buildings, plants and water meshes, or use instances.csv with a Foliage/ISM blueprint.",
             "instances.csv is in centimetres, Z-up; yaw is degrees about Z."}};
  if (id == "unity")
    return {id, "Unity", "Y", "left", 1, {"heightmap", "cover", "glb", "instances", "preview"}, true,
            {"Terrain > Import Raw: heightmap.r16, 16 bit, Byte Order Windows, size from manifest, Terrain Height = heightmap.range.",
             "Rows are written for Unity: row 0 is Unity z = 0. Do not tick Flip Vertically.",
             "scene.glb imports with glTFast or UnityGLTF. instances.csv uses Unity terrain-local metres."}};
  if (id == "godot")
    return {id, "Godot 4", "Y", "right", 1, {"heightmap", "cover", "glb", "instances", "preview"}, false,
            {"Drop scene.glb into the project; Godot imports it as a scene.",
             "heightmap.png (16-bit) suits HeightMapShape3D or terrain add-ons.", "instances.json is in Godot metres, Y-up."}};
  if (id == "cocos")
    return {id, "Cocos Creator", "Y", "right", 1, {"heightmap", "cover", "glb", "instances", "preview"}, false,
            {"Drag scene.glb into Assets.", "heightmap.png can drive a cc.Terrain import script."}};
  if (id == "gamemaker")
    return {id, "GameMaker", "Y", "right", 1, {"preview", "heightmap", "cover", "instances"}, false,
            {"preview.png is a top-down map; instances.json positions are in preview pixels.",
             "heightmap.png and cover.png align with preview.png at size x size."}};
  if (id == "blender")
    return {id, "Blender", "Z", "right", 1, {"glb", "obj", "heightmap", "cover", "instances", "preview"}, false,
            {"File > Import > glTF 2.0 > scene.glb (vertex colours on Color attribute).",
             "heightmap.png works with a Displace modifier; instances.json is Blender Z-up metres."}};
  if (id == "max")
    return {id, "3ds Max", "Z", "right", 1, {"glb", "obj", "heightmap", "instances", "preview"}, false,
            {"Import scene.glb (glTF importer, 2023+) or scene.obj.", "instances.json is Z-up metres."}};
  if (id == "c4d")
    return {id, "Cinema 4D", "Y", "left", 1, {"glb", "obj", "heightmap", "instances", "preview"}, false,
            {"Import scene.glb (glTF, 2023+) or scene.obj.", "instances.json is Y-up, left-handed metres (z negated)."}};
  throw Error("unknown profile '" + id + "' (generic, unreal, unity, godot, cocos, gamemaker, blender, max, c4d)");
}

// Our frame: Y-up, right-handed, metres, grid x -> +X, grid z -> +Z.
Json place(const Profile& p, const Instance& s, int n, double pixels) {
  double x = s.x, y = s.y, z = s.z, yaw = s.yaw * 180 / M_PI;
  Json o = Json::object();
  std::vector<double> pos, scl = {s.sx, s.sy, s.sz};
  if (p.id == "unreal") pos = {x * 100, z * 100, y * 100}, yaw = -yaw, scl = {s.sx, s.sz, s.sy};
  else if (p.id == "unity") pos = {x, y, (n - 1) - z}, yaw = -yaw;
  else if (p.id == "blender" || p.id == "max") pos = {x, -z, y}, scl = {s.sx, s.sz, s.sy};
  else if (p.id == "c4d") pos = {x, y, -z}, yaw = -yaw;
  else if (p.id == "gamemaker") pos = {x * pixels, z * pixels, y};
  else pos = {x, y, z};
  o["position"] = Json::list(pos);
  o["yaw_degrees"] = yaw;
  o["scale"] = Json::list(scl);
  if (s.tilted() && p.id != "gamemaker") {  // the whole turn, x y z w, along the axes of position
    const Rotation q = turned(s.yaw, s.pitch, s.roll);
    std::vector<double> turn = {q.v.x, q.v.y, q.v.z, q.w};
    if (p.id == "unreal") turn = {-q.v.x, -q.v.z, -q.v.y, q.w};
    else if (p.id == "unity" || p.id == "c4d") turn = {-q.v.x, -q.v.y, q.v.z, q.w};
    else if (p.id == "blender" || p.id == "max") turn = {q.v.x, -q.v.z, q.v.y, q.w};
    o["rotation"] = Json::list(turn);
  }
  if (s.lean_x != 0 || s.lean_z != 0) {  // how far the wind pushes the top aside
    std::vector<double> lean = {s.lean_x, 0, s.lean_z};
    if (p.id == "unreal") lean = {s.lean_x * 100, s.lean_z * 100, 0};
    else if (p.id == "unity" || p.id == "c4d") lean[2] = -lean[2];
    else if (p.id == "blender" || p.id == "max") lean = {s.lean_x, -s.lean_z, 0};
    else if (p.id == "gamemaker") lean = {s.lean_x * pixels, s.lean_z * pixels, 0};
    o["lean"] = Json::list(lean);
  }
  return o;
}
}  // namespace

Json export_world(Context& ctx, Engine& root, const Json& args) {
  bool incremental = args.flag("incremental", false);
  std::string out  = args.text("out", "");
  std::string pack = args.text("pack", out.size() > 4 && out.substr(out.size() - 4) == ".zip" ? "zip" : "dir");
  if (pack != "zip" && pack != "dir") throw Error("pack must be dir or zip");
  if (incremental && (out.empty() || pack != "dir")) throw Error("incremental export requires an output directory");
  Profile prof = profile(args.text("profile", "generic"));
  std::vector<std::string> formats = prof.formats;
  if (args.has("formats")) {
    formats.clear();
    for (const auto& f : args.get("formats").items()) formats.push_back(f.string());
  }
  auto want = [&](const char* f) { return std::find(formats.begin(), formats.end(), f) != formats.end(); };
  ctx.ensure_size();
  const int n = ctx.n;
  Bundle bundle;
  Json manifest = Json::object();
  manifest["tessera"] = kVersion;
  manifest["profile"] = prof.id;
  manifest["editor"] = prof.editor;
  manifest["size"] = n;
  manifest["metres_per_sample"] = 1;
  manifest["coordinates"]["up"] = prof.up;
  manifest["coordinates"]["handed"] = prof.handed;
  manifest["coordinates"]["units_per_metre"] = prof.unit;
  manifest["import"] = Json::list(prof.steps);
  Json files = Json::array();
  auto note = [&](const std::string& path, const std::string& kind) {
    Json f = Json::object();
    f["path"] = path;
    f["kind"] = kind;
    files.push(f);
    return &files[files.size() - 1];
  };
  Scene scene;
  bool gathered = false;
  auto gather = [&]() -> Scene& {
    if (!gathered && ctx.gather) ctx.gather(scene);
    if (!gathered && !scene.lamps.empty()) scene.add(lamp_mesh(scene.lamps));
    gathered = true;
    return scene;
  };

  for (const auto& f : formats) {
    static const char* known[] = {"package", "heightmap", "cover", "water", "glb", "obj", "instances", "preview"};
    if (std::none_of(std::begin(known), std::end(known), [&](const char* k) { return f == k; }))
      throw Error("unknown format '" + f + "'");
  }

  if (want("package")) {
    Json index = Json::object();
    for (const auto& [name, c] : ctx.channels) {
      if (c.n != n) continue;
      if (name.find_first_of("/\\") != std::string::npos || name.find(char(0)) != std::string::npos)
        throw Error("channel name must be a file name");
      std::vector<uint8_t> bytes(c.data.size() * 4);
      std::memcpy(bytes.data(), c.data.data(), bytes.size());
      bundle.add("data/" + name + ".f32", std::move(bytes));
      (*note("data/" + name + ".f32", "channel"))["comps"] = c.comps;
    }
    Json recs = Json::object();
    for (const auto& [k, r] : ctx.records) recs[k] = r;
    bundle.add("data/records.json", recs.dump(1));
    note("data/records.json", "records");
    Json state = root.save(ctx);
    if (!state.is_null()) bundle.add("data/state.json", state.dump(1)), note("data/state.json", "runtime-state");
  }
  if (want("heightmap") && ctx.find("terrain.height")) {
    const auto& h = ctx.find("terrain.height")->data;
    float lo = *std::min_element(h.begin(), h.end()), hi = *std::max_element(h.begin(), h.end());
    if (hi - lo < 1e-3f) hi = lo + 1;
    std::vector<uint8_t> le(size_t(n) * n * 2), be(le.size());
    for (int z = 0; z < n; ++z)
      for (int x = 0; x < n; ++x) {
        int src = (prof.flip_rows ? (n - 1 - z) : z) * n + x, dst = z * n + x;
        uint32_t v = uint32_t(std::lround((h[src] - lo) / (hi - lo) * 65535));
        le[dst * 2] = uint8_t(v), le[dst * 2 + 1] = uint8_t(v >> 8);
        be[dst * 2] = uint8_t(v >> 8), be[dst * 2 + 1] = uint8_t(v);
      }
    bundle.add("heightmap.r16", le);
    bundle.add("heightmap.png", png(n, n, 1, 16, be));
    Json hm = Json::object();
    hm["min"] = lo, hm["max"] = hi, hm["range"] = hi - lo;
    hm["unreal_z_scale"] = (hi - lo) * 100.0 / 512.0;
    hm["unreal_z_offset_cm"] = (hi + lo) / 2 * 100.0;
    hm["rows_flipped"] = prof.flip_rows;
    if (prof.id == "unreal" && ((n - 1) % 63 != 0)) ctx.notes.push_back("Unreal prefers landscape sizes such as 505, 1009, 2017; size is " + std::to_string(n));
    manifest["heightmap"] = hm;
    note("heightmap.r16", "heightmap-r16le");
    note("heightmap.png", "heightmap-png16");
  }
  if (want("cover") && ctx.find("terrain.cover")) {
    const auto& c = ctx.find("terrain.cover")->data;
    std::vector<uint8_t> px(c.size());
    for (size_t i = 0; i < c.size(); ++i) px[i] = uint8_t(std::lround(clamp(c[i], 0, 1) * 255));
    bundle.add("cover.png", png(n, n, 4, 8, px));
    note("cover.png", "surface-cover-rgba");
  }
  if (want("water") && ctx.find("hydro.depth")) {
    const auto& d = ctx.find("hydro.depth")->data;
    float hi = std::max(1e-3f, *std::max_element(d.begin(), d.end()));
    std::vector<uint8_t> px(size_t(n) * n * 2);
    for (size_t i = 0; i < d.size(); ++i) {
      uint32_t v = uint32_t(std::lround(clamp(d[i] / hi, 0, 1) * 65535));
      px[i * 2] = uint8_t(v >> 8), px[i * 2 + 1] = uint8_t(v);
    }
    bundle.add("water_depth.png", png(n, n, 1, 16, px));
    (*note("water_depth.png", "water-depth-png16"))["max_depth"] = hi;
  }
  if (want("glb")) bundle.add("scene.glb", glb(gather(), args)), note("scene.glb", "gltf-binary");
  if (want("obj")) bundle.add("scene.obj", obj(gather(), args)), note("scene.obj", "wavefront-obj");
  double pixels = prof.id == "gamemaker" ? args.get("preview").num("pixels_per_metre", 4) : 1;
  if (want("instances")) {
    Json list = Json::array();
    std::ostringstream csv;
    csv << "mesh,x,y,z,yaw_degrees,sx,sy,sz,qx,qy,qz,qw\n";
    const Scene& all = gather();
    for (const auto& [mesh, items] : all.instances) {
      const Mesh* m = all.find(mesh);
      for (const auto& s : items) {
        Json o = place(prof, s, n, pixels);
        o["mesh"] = mesh;
        if (m && m->skin && s.clip >= 0 && size_t(s.clip) < m->skin->clips.size()) {
          o["clip"] = m->skin->clips[size_t(s.clip)].name;
          o["time"] = s.time;
        }
        const Json& p = o.get("position");
        csv << mesh << ',' << p[0].number() << ',' << p[1].number() << ',' << p[2].number() << ',' << o.num("yaw_degrees", 0)
            << ',' << o.get("scale")[0].number() << ',' << o.get("scale")[1].number() << ',' << o.get("scale")[2].number();
        for (size_t i = 0; i < 4; ++i) {  // empty for what stands upright
          csv << ',';
          if (o.has("rotation")) csv << o.get("rotation")[i].number();
        }
        csv << "\n";
        list.push(o);
      }
    }
    bundle.add("instances.json", list.dump(1));
    bundle.add("instances.csv", csv.str());
    note("instances.json", "instances");
    note("instances.csv", "instances");
  }
  if (want("preview")) {
    try {
      auto render = make_engine("render");
      Json p = args.get("preview").is_object() ? args.get("preview") : Json::object();
      if (prof.id == "gamemaker") {
        p["pitch"] = 90;
        p["projection"] = "orthographic";
        int px = int(n * pixels);
        p["width"] = px, p["height"] = px;
      }
      p["encode"] = "base64";
      Json r = render->call(ctx, "image", p);
      std::string b = r.text("png_base64", "");
      static int8_t t[256];
      static bool init = false;
      if (!init) {
        std::memset(t, -1, 256);
        const char* a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; ++i) t[uint8_t(a[i])] = int8_t(i);
        init = true;
      }
      std::vector<uint8_t> bytes;
      uint32_t acc = 0;
      int bits = 0;
      for (unsigned char ch : b) {
        if (t[ch] < 0) continue;
        acc = acc << 6 | uint32_t(t[ch]), bits += 6;
        if (bits >= 8) bits -= 8, bytes.push_back(uint8_t(acc >> bits));
      }
      bundle.add("preview.png", std::move(bytes));
      Json* f = note("preview.png", "preview");
      (*f)["device"] = r.text("device", "cpu");
    } catch (const std::exception& e) {
      ctx.notes.push_back(std::string("preview skipped: ") + e.what());
    }
  }
  manifest["files"] = files;
  bundle.add("manifest.json", manifest.dump(1));

  Json result = Json::object();
  result["profile"] = prof.id;
  result["files"] = Json::array();
  if (out.empty()) {
    for (const auto& [path, bytes] : bundle.files) {
      Json f = Json::object();
      f["path"] = path;
      f["bytes"] = bytes.size();
      f["base64"] = base64(bytes.data(), bytes.size());
      result["files"].push(f);
    }
    return result;
  }
  auto skipped   = bundle.write(out, pack == "zip", incremental);
  if (incremental) result["skipped"] = Json::list(skipped);
  result["out"] = out;
  result["pack"] = pack;
  for (const auto& [path, bytes] : bundle.files) {
    Json f = Json::object();
    f["path"] = path;
    f["bytes"] = bytes.size();
    result["files"].push(f);
  }
  return result;
}

}  // namespace tessera::io
