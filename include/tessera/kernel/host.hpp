// A host: one context and one root engine.
#pragma once

#include <memory>
#include <string>

#include "tessera/kernel/engine.hpp"
#include "tessera/kernel/stage.hpp"

namespace tessera {

// ---------------------------------------------------------------- host
// A host is what a game or a tool holds: a context and one root engine.
// The root is "world" for the full middleware, or any branch engine alone.
class Host {
 public:
  Host(const std::string& engine, const Json& options);
  Json call(const std::string& op, const Json& args);
  bool tick(double dt);
  Context& context() { return ctx_; }
  // A list of a mesh presented last, or a table when no part is named.
  bool view(const std::string& name, const std::string& part, Stage::View& out);
  Engine& root() { return *root_; }

 private:
  Context ctx_;
  std::unique_ptr<Engine> root_;
  Stage stage_;
  std::map<std::string, std::pair<uint64_t, uint32_t>> tables_;  // marks and versions of tables shown
};

}  // namespace tessera
