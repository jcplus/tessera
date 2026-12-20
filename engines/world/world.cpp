// World engine: loads, orders and drives the branch engines.
//
// - "engine.op" calls are routed to the branch engine, which is loaded on
//   first use; engines whose channels or records already exist are adopted.
// - Builtin engines come from the registry; external ones from shared
//   libraries (load_engine with a path).
// - Modes: realtime (ticks advance simulation), bake (results frozen after
//   bake), hybrid (baked start, ticks continue).
// - run executes a recipe: a list of {op, args} steps.
#include <algorithm>
#include <chrono>

#include "tessera/kernel.hpp"

namespace tessera {
namespace {

// Dependency order: producers before consumers.
const char* kOrder[] = {"planet", "terrain", "weather", "hydro", "sand", "stone", "flora", "settlement", "fire", "navigation", "fauna", "people", "physics", "render"};

class World : public Engine {
 public:
  std::string name() const override { return "world"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "world";
    d["version"] = kVersion;
    d["summary"] = "World engine: manages branch engines, recipes, simulation modes and shared state.";
    d["mode"] = mode_;
    Json& o = d["ops"];
    o["reset"] = op_spec("New world: clears every channel and record and resets loaded engines.", Json::parse(R"({"size":"samples per side, default 193","seed":"world seed"})"));
    o["run"] = op_spec("Execute a recipe of steps in order.", Json::parse(R"({"steps":"[{op:'terrain.generate', args:{...}}, ...]","stop_on_error":"default true"})"));
    o["mode"] = op_spec("Simulation mode.", Json::parse(R"({"value":"realtime|bake|hybrid"})"));
    o["bake"] = op_spec("Run every simulating engine to rest (or a time cap) and freeze the result.", Json::parse(R"({"max_seconds":"default 600"})"));
    o["simulate"] = op_spec("Advance realtime simulation by a fixed time.", Json::parse(R"({"seconds":"default 1","dt":"tick length, default 1/40"})"));
    o["load_engine"] = op_spec("Load a builtin by id or an external engine library by path.", Json::parse(R"({"id":"builtin id","path":"shared library with ts_engine_entry"})"));
    o["unload_engine"] = op_spec("Unload an engine; its channels and records stay.", Json::parse(R"({"id":"engine id"})"));
    o["engines"] = op_spec("Loaded and available engines.", Json());
    o["state"] = op_spec("Channels and records currently held.", Json());
    d["routing"] = "Call branch operations as '<engine>.<op>', e.g. 'terrain.brush'.";
    Json& br = d["branches"];
    for (const auto& id : engine_ids()) {
      if (id == "world") continue;
      auto it = std::find_if(engines_.begin(), engines_.end(), [&](const auto& e) { return e.first == id; });
      br[id] = it != engines_.end() ? it->second->describe() : make_engine(id)->describe();
    }
    for (const auto& [id, e] : engines_)
      if (!br.has(id)) br[id] = e->describe();
    return d;
  }

  Json call(Context& ctx, const std::string& op_in, const Json& a) override {
    const std::string op = op_in.rfind("world.", 0) == 0 ? op_in.substr(6) : op_in;
    size_t dot = op.find('.');
    if (dot != std::string::npos) {
      Engine& e = get(op.substr(0, dot));
      return e.call(ctx, op.substr(dot + 1), a);
    }
    if (op == "reset" || op == "create") {
      if (a.has("size")) {
        int n = a.integer("size", 193);
        if (n < 17 || n > 8193) throw Error("size must be between 17 and 8193");
        ctx.n = n;
      }
      if (a.has("seed")) ctx.seed = uint32_t(a.num("seed", 1));
      ctx.ensure_size();
      ctx.channels.clear();
      ctx.records.clear();
      get("terrain");
      for (auto& [id, e] : engines_) e->call(ctx, "reset", Json::object());
      return state(ctx);
    }
    if (op == "run") return run(ctx, a);
    if (op == "mode") {
      std::string m = a.text("value", "realtime");
      if (m != "realtime" && m != "bake" && m != "hybrid") throw Error("mode must be realtime, bake or hybrid");
      mode_ = m;
      Json r = Json::object();
      r["mode"] = mode_;
      return r;
    }
    if (op == "bake") return bake(ctx, a.num("max_seconds", 600));
    if (op == "simulate") {
      double seconds = clamp(a.num("seconds", 1), 0, 1e5), dt = clamp(a.num("dt", 1.0 / 40), 1e-3, .25);
      adopt(ctx);
      int ticks = 0;
      bool active = true;
      // Run the full time: weather, animals and people never settle, so
      // "active" only reports whether a settling engine still had work.
      for (double t = 0; t < seconds; t += dt, ++ticks) {
        ctx.clock.advance(dt);
        active = tick_all(ctx, dt);
      }
      Json r = Json::object();
      r["ticks"] = ticks, r["active"] = active;
      return r;
    }
    if (op == "load_engine") {
      std::string id = a.text("id", "");
      if (a.has("path")) {
        auto e = load_external(a.text("path", ""));
        id = e->name();
        unload(id);
        engines_.emplace_back(id, std::move(e));
        external_[id] = a.text("path", "");
      } else get(id);
      return engines(ctx);
    }
    if (op == "unload_engine") {
      unload(a.text("id", ""));
      return engines(ctx);
    }
    if (op == "engines") return engines(ctx);
    if (op == "state") return state(ctx);
    throw Error("world has no op '" + op + "'; branch ops are '<engine>.<op>'");
  }

  bool tick(Context& ctx, double dt) override {
    if (mode_ == "bake") return false;
    adopt(ctx);
    return tick_all(ctx, dt);
  }

  void present(Context& ctx, Scene& scene) override {
    adopt(ctx);
    for (auto& [id, e] : engines_) e->present(ctx, scene);
    bend(ctx, scene);
  }

  Json save(const Context& ctx) const override {
    Json s = Json::object();
    s["mode"] = mode_;
    for (const auto& [id, e] : engines_) {
      Json& entry = s["engines"][id];
      entry = Json::object();
      entry["state"] = e->save(ctx);
      auto it = external_.find(id);
      if (it != external_.end()) entry["path"] = it->second;
    }
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    mode_ = s.text("mode", "realtime");
    engines_.clear();
    for (const auto& [id, entry] : s.get("engines").members()) {
      if (entry.has("path")) {
        engines_.emplace_back(id, load_external(entry.text("path", "")));
        external_[id] = entry.text("path", "");
      } else get(id);
      find(id)->load(ctx, entry.get("state"));
    }
    adopt(ctx);
  }

 private:
  std::vector<std::pair<std::string, std::unique_ptr<Engine>>> engines_;
  std::map<std::string, std::string> external_;
  std::string mode_ = "realtime";

  Engine* find(const std::string& id) {
    for (auto& [k, e] : engines_)
      if (k == id) return e.get();
    return nullptr;
  }
  Engine& get(const std::string& id) {
    if (id.empty() || id == "world") throw Error("engine id required");
    if (Engine* e = find(id)) return *e;
    engines_.emplace_back(id, make_engine(id));
    // Keep dependency order so producers tick and present first.
    auto rank = [](const std::string& k) {
      for (size_t i = 0; i < std::size(kOrder); ++i)
        if (k == kOrder[i]) return int(i);
      return 100;
    };
    std::stable_sort(engines_.begin(), engines_.end(), [&](const auto& a, const auto& b) { return rank(a.first) < rank(b.first); });
    return *find(id);
  }
  void unload(const std::string& id) {
    engines_.erase(std::remove_if(engines_.begin(), engines_.end(), [&](const auto& e) { return e.first == id; }), engines_.end());
    external_.erase(id);
  }
  // Load the engine behind any channel or record that exists, so a world
  // restored from data presents and simulates without extra calls.
  void adopt(Context& ctx) {
    auto ids = engine_ids();
    auto owner = [&](const std::string& key) {
      std::string id = key.substr(0, key.find('.'));
      if (id != "world" && !find(id) && std::find(ids.begin(), ids.end(), id) != ids.end()) get(id);
    };
    for (const auto& [k, c] : ctx.channels)
      if (c.n == ctx.n) owner(k);
    for (const auto& [k, r] : ctx.records)
      if (r.size()) owner(k);
    // Every world stands on a planet; virtual unless configured otherwise.
    if (!find("planet")) get("planet").call(ctx, "state", Json::object());
    // Weather rains into the water engine.
    if (find("weather") && ctx.find("terrain.height") && !find("hydro")) get("hydro");
  }
  // Lower everything with the planet's curvature, measured from the map
  // centre. Meshes without instances are in world space; instanced meshes
  // are models, so only their placements move.
  static void bend(const Context& ctx, Scene& scene) {
    auto it = ctx.records.find("planet.state");
    if (it == ctx.records.end() || !it->second.get("curvature").flag("on", false)) return;
    double R = it->second.num("radius", 0), mid = (ctx.n - 1) / 2.0;
    if (R <= 0) return;
    auto drop = [&](double x, double z) {
      double d2 = (x - mid) * (x - mid) + (z - mid) * (z - mid);
      return d2 >= R * R ? R : R - std::sqrt(R * R - d2);
    };
    for (auto& m : scene.meshes) {
      if (scene.instances.count(m.name)) continue;
      for (size_t i = 0; i + 2 < m.positions.size(); i += 3) m.positions[i + 1] -= float(drop(m.positions[i], m.positions[i + 2]));
    }
    for (auto& [name, list] : scene.instances)
      for (auto& in : list) in.y -= float(drop(in.x, in.z));
    for (Lamp& l : scene.lamps) l.at[1] -= float(drop(l.at[0], l.at[2]));
    for (Volume& v : scene.volumes) v.at[1] -= float(drop(v.at[0] + v.n[0] * v.cell / 2, v.at[2] + v.n[2] * v.cell / 2));
  }

  bool tick_all(Context& ctx, double dt) {
    bool any = false;
    for (auto& [id, e] : engines_) any = e->tick(ctx, dt) || any;
    return any;
  }

  Json bake(Context& ctx, double cap) {
    adopt(ctx);
    auto start = std::chrono::steady_clock::now();
    Json r = Json::object();
    for (auto& [id, e] : engines_) {
      Json ops = e->describe().get("ops");
      if (!ops.has("simulate")) continue;
      Json args = Json::object();
      args["until"] = "settled", args["max_seconds"] = cap;
      r["engines"][id] = e->call(ctx, "simulate", args);
    }
    if (mode_ == "realtime") mode_ = "bake";
    r["mode"] = mode_;
    r["wall_seconds"] = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    return r;
  }

  Json run(Context& ctx, const Json& a) {
    bool stop = a.flag("stop_on_error", true);
    Json results = Json::array();
    int failed = 0;
    for (const auto& step : a.get("steps").items()) {
      Json out = Json::object();
      std::string op = step.text("op", "");
      out["op"] = op;
      try {
        if (op.empty()) throw Error("step without op");
        if (op == "run") throw Error("nested run is not allowed");
        out["result"] = call(ctx, op, step.has("args") ? step.get("args") : Json::object());
        out["ok"] = true;
      } catch (const std::exception& e) {
        out["ok"] = false;
        out["error"] = e.what();
        ++failed;
      }
      results.push(out);
      if (failed && stop) break;
    }
    Json r = Json::object();
    r["steps"] = results;
    r["failed"] = failed;
    if (failed && stop) throw Error("recipe stopped at step " + std::to_string(results.size()) + ": " + results[results.size() - 1].text("error", ""));
    return r;
  }

  Json engines(Context&) {
    Json r = Json::object();
    r["loaded"] = Json::array();
    for (auto& [id, e] : engines_) r["loaded"].push(id);
    r["available"] = Json::array();
    for (const auto& id : engine_ids())
      if (id != "world") r["available"].push(id);
    return r;
  }
  Json state(Context& ctx) {
    Json r = Json::object();
    r["size"] = ctx.n, r["seed"] = double(ctx.seed), r["mode"] = mode_, r["device"] = ctx.device;
    r["channels"] = Json::array();
    for (const auto& [k, c] : ctx.channels)
      if (c.n == ctx.n) r["channels"].push(k);
    r["records"] = Json::object();
    for (const auto& [k, v] : ctx.records) r["records"][k] = v.size();
    r["engines"] = Json::array();
    for (auto& [id, e] : engines_) r["engines"].push(id);
    return r;
  }
};

}  // namespace
TESSERA_ENGINE(World, "world")
}  // namespace tessera
