// The engine interface, the registry and the registration macro.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "tessera/kernel/context.hpp"

namespace tessera {

// ---------------------------------------------------------------- engine
class Engine {
 public:
  virtual ~Engine() = default;
  virtual std::string name() const = 0;
  // {name, version, summary, reads[], writes[], ops{op:{summary, params{}}}}
  virtual Json describe() const = 0;
  virtual Json call(Context& ctx, const std::string& op, const Json& args) = 0;
  // Realtime step. Returns true while the engine still has work.
  virtual bool tick(Context&, double) { return false; }
  // Engine-side renderer: emit neutral packets. Optional.
  virtual void present(Context&, Scene&) {}
  // State that is not already held in channels or records.
  virtual Json save(const Context&) const { return Json(); }
  virtual void load(Context&, const Json&) {}
};

using Factory = std::unique_ptr<Engine> (*)();
bool register_engine(const char* id, Factory f);
std::vector<std::string> engine_ids();
std::unique_ptr<Engine> make_engine(const std::string& id);
// Loads a shared library that exports ts_engine_entry (see tessera.h).
std::unique_ptr<Engine> load_external(const std::string& path);

#define TESSERA_ENGINE(Class, id)                                                                 \
  namespace {                                                                                     \
  const bool registered_##Class = ::tessera::register_engine(                                     \
      id, []() -> std::unique_ptr<::tessera::Engine> { return std::make_unique<Class>(); });      \
  }

}  // namespace tessera
