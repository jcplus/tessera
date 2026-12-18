// Engine registry and external engines loaded from shared libraries.
#include <dlfcn.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#include "tessera/kernel/engine.hpp"
#include "tessera/tessera.h"

namespace tessera {

// ---------------------------------------------------------------- registry
static std::map<std::string, Factory>& registry() {
  static std::map<std::string, Factory> r;
  return r;
}
bool register_engine(const char* id, Factory f) {
  registry()[id] = f;
  return true;
}
std::vector<std::string> engine_ids() {
  std::vector<std::string> ids;
  for (auto& [k, v] : registry()) ids.push_back(k);
  return ids;
}
std::unique_ptr<Engine> make_engine(const std::string& id) {
  auto it = registry().find(id);
  if (it != registry().end()) return it->second();
  if (id.find('/') != std::string::npos || id.find(".so") != std::string::npos || id.find(".dylib") != std::string::npos ||
      id.find(".dll") != std::string::npos)
    return load_external(id);
  throw Error("unknown engine '" + id + "'");
}


#ifdef __EMSCRIPTEN__
std::unique_ptr<Engine> load_external(const std::string&) {
  throw Error("external engine libraries are unavailable in WebAssembly");
}
#else
// ---------------------------------------------------------------- host table for external engines
static char* dup_text(const std::string& s) {
  char* p = static_cast<char*>(std::malloc(s.size() + 1));
  std::memcpy(p, s.c_str(), s.size() + 1);
  return p;
}
static int ctx_size(ts_context* c) {
  auto* ctx = reinterpret_cast<Context*>(c);
  ctx->ensure_size();
  return ctx->n;
}
static float* ctx_channel(ts_context* c, const char* name, int create_comps, int* comps) {
  auto* ctx = reinterpret_cast<Context*>(c);
  Channel* ch = ctx->find(name);
  if (!ch && create_comps > 0) ch = &ctx->channel(name, create_comps);
  if (!ch) return nullptr;
  if (comps) *comps = ch->comps;
  return ch->data.data();
}
static char* ctx_record(ts_context* c, const char* name) {
  auto* ctx = reinterpret_cast<Context*>(c);
  auto it = ctx->records.find(name);
  return dup_text(it == ctx->records.end() ? "null" : it->second.dump());
}
static void ctx_set_record(ts_context* c, const char* name, const char* json) {
  auto* ctx = reinterpret_cast<Context*>(c);
  try {
    ctx->records[name] = Json::parse(json);
  } catch (...) {
  }
}
static void ctx_free(char* text) { std::free(text); }
static const ts_host_api kHostApi = {TS_ABI, ctx_size, ctx_channel, ctx_record, ctx_set_record, ctx_free};

// ---------------------------------------------------------------- external
namespace {
class External : public Engine {
 public:
  External(void* lib, const ts_engine_api* api) : lib_(lib), api_(api), self_(api->create ? api->create(&kHostApi) : nullptr) {}
  ~External() override {
    if (api_->destroy) api_->destroy(self_);
    dlclose(lib_);
  }
  std::string name() const override { return api_->name; }
  Json describe() const override {
    Json d = take(api_->describe ? api_->describe() : nullptr);
    if (!d.is_object()) d = Json::object();
    d["name"] = api_->name;
    d["origin"] = "external";
    return d;
  }
  Json call(Context& ctx, const std::string& op, const Json& args) override {
    Json r = take(api_->call(self_, reinterpret_cast<ts_context*>(&ctx), op.c_str(), args.dump().c_str()));
    if (r.is_object() && r.has("error")) throw Error(name() + ": " + r.text("error", "failed"));
    return r;
  }
  bool tick(Context& ctx, double dt) override { return api_->tick && api_->tick(self_, reinterpret_cast<ts_context*>(&ctx), dt); }
  void present(Context& ctx, Scene& scene) override {
    if (!describe().flag("presents", false)) return;
    Json s = call(ctx, "present", Json::object());
    for (const auto& m : s.get("meshes").items()) {
      Mesh mesh;
      mesh.name = name() + "." + m.text("name", "mesh");
      for (const auto& v : m.get("positions").items()) mesh.positions.push_back(float(v.number()));
      for (const auto& v : m.get("colors").items()) mesh.colors.push_back(float(v.number()));
      for (const auto& v : m.get("indices").items()) mesh.indices.push_back(uint32_t(v.number()));
      if (mesh.colors.size() != mesh.positions.size()) mesh.colors.assign(mesh.positions.size(), .8f);
      mesh.compute_normals();
      scene.add(std::move(mesh));
    }
  }

 private:
  Json take(char* text) const {
    if (!text) return Json();
    std::string s(text);
    if (api_->release) api_->release(text);
    return Json::parse(s);
  }
  void* lib_;
  const ts_engine_api* api_;
  void* self_;
};
}  // namespace

std::unique_ptr<Engine> load_external(const std::string& path) {
  void* lib = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!lib) throw Error(std::string("cannot load engine library: ") + dlerror());
  auto entry = reinterpret_cast<ts_engine_entry_fn>(dlsym(lib, "ts_engine_entry"));
  const ts_engine_api* api = entry ? entry() : nullptr;
  if (!api || api->abi != kAbi || !api->name || !api->call) {
    dlclose(lib);
    throw Error("library does not export a compatible ts_engine_entry: " + path);
  }
  return std::make_unique<External>(lib, api);
}

#endif

}  // namespace tessera
