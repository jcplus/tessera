// Host: the root engine, host ops, save and load.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

#include "tessera/kernel.hpp"

namespace tessera {

// ---------------------------------------------------------------- host
static std::string b64(const std::vector<float>& v) {
  return io::base64(reinterpret_cast<const uint8_t*>(v.data()), v.size() * 4);
}
Host::Host(const std::string& engine, const Json& options) {
  ctx_.n = options.integer("size", 0);
  if (ctx_.n && (ctx_.n < 17 || ctx_.n > 8193)) throw Error("size must be between 17 and 8193");
  ctx_.seed = uint32_t(options.num("seed", 1));
  std::string want = options.text("device", "cpu");
  if (want != "cpu" && want != "gpu" && want != "auto") throw Error("device must be cpu, gpu or auto");
  ctx_.gpu_info = gpu::probe();
  // "gpu" is a hard requirement: the device must exist and pass a real
  // dispatch, or opening fails. "auto" uses the GPU when it works.
  std::string fault = want == "cpu" ? "" : ctx_.gpu_info.available ? gpu::selftest() : ctx_.gpu_info.note;
  if (want == "gpu" && !fault.empty()) throw Error("gpu requested but not usable: " + fault);
  ctx_.gpu_required = want == "gpu";
  ctx_.device = want != "cpu" && fault.empty() ? "gpu" : "cpu";
  if (want == "auto" && !fault.empty()) ctx_.notes.push_back("auto: gpu not usable (" + fault + "); using cpu");
  root_ = make_engine(engine);
  ctx_.gather = [this](Scene& s) { s.from = root_->name(), root_->present(ctx_, s); };
  if (ctx_.n) root_->call(ctx_, "reset", Json::object());
}

static Json host_ops() {
  Json o = Json::object();
  o["describe"] = op_spec("Engines, operations and parameters, machine-readable.", Json::object());
  o["devices"] = op_spec("Detected compute devices and the device in use.", Json::object());
  o["export"] = op_spec("Write results as files: formats, editor profile, directory or zip.", Json::parse(R"({
    "out":"directory or .zip path; omit to return files inline as base64",
    "profile":"generic|unreal|unity|godot|cocos|gamemaker|blender|max|c4d",
    "formats":"array of: package, heightmap, cover, water, glb, obj, instances, preview",
    "pack":"dir|zip; default follows the out extension",
    "incremental":"directory only; skip identical files and return their paths in skipped, default false",
    "preview":"{width,height,yaw,pitch,distance} when preview is included"})"));
  o["present"] = op_spec("Bring what the engines draw up to date and list it. ts_view then gives each list as it lies in memory: positions, normals, colors, film, materials, tangents (the way hair runs), charge (how strongly a place gives off the light that runs through a body, and how far it is from its source, 0..1), indices, ids, instances, and for what moves at its joints posed and posed_normals, with mix, the weights of the movements of each face, where there are any; of the empty name, lamps. A list keeps its number in parts until it changes.", Json::parse(R"({
    "engines":"only from these, e.g. [\"hydro\"]; default all","meshes":"only these; a name that ends in * stands for all that begin so, \"lamps\" for the lamps; default all","eye":"[x,y,z] the picture is taken from: turf stands as blades about it, finer the nearer; without it only the ground shows turf","pixel":"radians a pixel of the picture spans, 0..0.1, with eye: ropes that have moved by less than half a pixel stay as they were last drawn, which saves time; default 0, for only those that lie still"})"));
  o["save"] = op_spec("Snapshot the full state as JSON (lossless, for hybrid runtime).", Json::parse(R"({"path":"optional file path"})"));
  o["channel"] = op_spec("Create or overwrite a grid channel, e.g. inputs for a branch engine used alone.", Json::parse(R"J({
    "name":"channel name, e.g. terrain.height","comps":"components per cell, default 1",
    "values":"size*size*comps numbers","path":"or a raw little-endian .f32 file","fill":"or one value for every cell"})J"));
  o["clock"] = op_spec("Read or set the game clock shared by every engine.", Json::parse(R"({"hour":"0..24","day_of_year":"1..year","time_scale":"game seconds per simulated second, 0..100000"})"));
  o["record"] = op_spec("Read a record, e.g. fauna.animals; without a name, list the records.", Json::parse(R"({"name":"record name"})"));
  o["load"] = op_spec("Restore a snapshot made by save.", Json::parse(R"({"path":"file path","data":"or the snapshot object"})"));
  return o;
}

Json Host::call(const std::string& op_in, const Json& args) {
  ctx_.notes.clear();
  std::string op = op_in;
  if (op == "describe") {
    Json d = Json::object();
    d["tessera"] = kVersion;
    d["abi"] = kAbi;
    d["root"] = root_->name();
    d["host_ops"] = host_ops();
    d["engine"] = root_->describe();
    return d;
  }
  if (op == "devices") {
    Json d = Json::object();
    d["in_use"] = ctx_.device;
    d["gpu_required"] = ctx_.gpu_required;
    d["gpu"]["available"] = ctx_.gpu_info.available;
    d["gpu"]["backend"] = ctx_.gpu_info.backend;
    d["gpu"]["name"] = ctx_.gpu_info.name;
    d["gpu"]["unified_memory"] = ctx_.gpu_info.unified_memory;
    if (!ctx_.gpu_info.note.empty()) d["gpu"]["note"] = ctx_.gpu_info.note;
    return d;
  }
  if (op == "export") return io::export_world(ctx_, *root_, args);
  if (op == "present") {
    Scene s;
    for (const Json& e : args.get("engines").items()) s.engines.push_back(e.string());
    for (const Json& m : args.get("meshes").items()) s.names.push_back(m.string());
    if (const Json& eye = args.get("eye"); !eye.is_null()) {
      if (eye.size() != 3) throw Error("eye must be [x,y,z]");
      s.has_eye = true;
      for (size_t i = 0; i < 3; ++i) {
        if (!eye[i].is_number() || !std::isfinite(eye[i].number())) throw Error("eye must be [x,y,z]");
        s.eye[i] = eye[i].number();
      }
    }
    if (const Json& pixel = args.get("pixel"); !pixel.is_null()) {
      if (!pixel.is_number() || !(pixel.number() >= 0 && pixel.number() <= .1)) throw Error("pixel must be 0..0.1");
      if (!s.has_eye) throw Error("pixel needs an eye");
      s.pixel = pixel.number();
    }
    const auto ids = engine_ids();
    for (const auto& e : s.engines)
      if (std::find(ids.begin(), ids.end(), e) == ids.end() && !root_->describe().get("branches").has(e)) throw Error("no engine '" + e + "'");
    ctx_.gather(s);
    stage_.take(std::move(s));
    return stage_.told();
  }
  if (op == "clock") {
    Clock& c = ctx_.clock;
    double hour = args.num("hour", c.hour()), day = args.num("day_of_year", c.day_of_year());
    if (hour < 0 || hour > 24) throw Error("hour must be 0..24");
    if (day < 1 || day > c.year_days + 1) throw Error("day_of_year must be 1.." + std::to_string(int(c.year_days)));
    double scale = args.num("time_scale", c.scale);
    if (scale < 0 || scale > 1e5) throw Error("time_scale must be 0..100000");
    if (args.has("hour") || args.has("day_of_year")) c.set(hour, day);
    c.scale = scale;
    return c.json();
  }
  if (op == "record") {
    Json r = Json::object();
    if (!args.has("name")) {
      r["records"] = Json::array();
      for (const auto& [k, v] : ctx_.records) r["records"].push(k);
      return r;
    }
    auto it = ctx_.records.find(args.text("name", ""));
    if (it == ctx_.records.end()) throw Error("no record '" + args.text("name", "") + "'");
    r["name"] = it->first, r["value"] = it->second;
    return r;
  }
  if (op == "channel") {
    std::string name = args.text("name", "");
    int comps = args.integer("comps", 1);
    if (name.find('.') == std::string::npos) throw Error("channel name must look like engine.name");
    if (comps < 1 || comps > 16) throw Error("comps must be 1..16");
    Channel& c = ctx_.channel(name, comps);
    if (args.has("values")) {
      const auto& v = args.get("values").items();
      if (v.size() != c.data.size()) throw Error("values must have size*size*comps numbers (" + std::to_string(c.data.size()) + ")");
      for (size_t i = 0; i < v.size(); ++i) c.data[i] = float(v[i].number());
    } else if (args.has("path")) {
      auto bytes = io::read_file(args.text("path", ""));
      if (bytes.size() != c.data.size() * 4) throw Error("file must hold " + std::to_string(c.data.size() * 4) + " bytes");
      std::memcpy(c.data.data(), bytes.data(), bytes.size());
    } else std::fill(c.data.begin(), c.data.end(), float(args.num("fill", 0)));
    ctx_.touch(name);
    Json r = Json::object();
    r["name"] = name, r["size"] = ctx_.n, r["comps"] = comps;
    return r;
  }
  if (op == "save") {
    Json s = Json::object();
    s["format"] = "tessera-world";
    s["version"] = 1;
    s["root"] = root_->name();
    s["size"] = ctx_.n;
    s["seed"] = double(ctx_.seed);
    for (const auto& [k, c] : ctx_.channels) {
      if (c.n != ctx_.n) continue;
      s["channels"][k]["comps"] = c.comps;
      s["channels"][k]["f32"] = b64(c.data);
    }
    for (const auto& [k, r] : ctx_.records) s["records"][k] = r;
    s["clock"] = ctx_.clock.json();
    s["engines"] = root_->save(ctx_);
    if (args.has("path")) {
      std::ofstream f(args.text("path", ""), std::ios::binary);
      if (!f) throw Error("cannot write " + args.text("path", ""));
      f << s.dump();
      Json r = Json::object();
      r["path"] = args.text("path", "");
      return r;
    }
    return s;
  }
  if (op == "load") {
    Json s = args.has("data") ? args.get("data") : Json();
    if (args.has("path")) {
      auto bytes = io::read_file(args.text("path", ""));
      s = Json::parse(std::string(bytes.begin(), bytes.end()));
    }
    if (s.text("format", "") != "tessera-world") throw Error("not a tessera-world snapshot");
    ctx_.n = s.integer("size", 0);
    ctx_.seed = uint32_t(s.num("seed", 1));
    ctx_.channels.clear();
    ctx_.records.clear();
    ctx_.tables.clear();
    for (const auto& [k, c] : s.get("channels").members()) {
      Channel& ch = ctx_.channel(k, c.integer("comps", 1));
      auto v = io::unbase64(c.text("f32", ""));
      if (v.size() != ch.data.size()) throw Error("channel " + k + " has the wrong size");
      ch.data = std::move(v);
    }
    for (const auto& [k, r] : s.get("records").members()) ctx_.records[k] = r;
    ctx_.clock = Clock();
    ctx_.clock.read(s.get("clock"));
    root_->load(ctx_, s.get("engines"));
    Json r = Json::object();
    r["size"] = ctx_.n;
    return r;
  }
  std::string prefix = root_->name() + ".";
  if (op.rfind(prefix, 0) == 0 && root_->name() != "world") op = op.substr(prefix.size());
  return root_->call(ctx_, op, args);
}

bool Host::view(const std::string& name, const std::string& part, Stage::View& out) {
  if (!part.empty()) return stage_.view(name, part, out);
  const auto it = ctx_.tables.find(name);
  if (it == ctx_.tables.end()) return false;
  const Table& t = it->second;
  const uint64_t mark = mark_of(t.data.data(), t.data.size() * 4);
  auto& [was, version] = tables_[name];
  if (!version || was != mark) was = mark, ++version;
  out = {t.data.data(), t.data.size() / size_t(t.comps), t.comps, version};
  return true;
}

bool Host::tick(double dt) {
  ctx_.clock.advance(dt);
  return root_->tick(ctx_, dt);
}

}  // namespace tessera
