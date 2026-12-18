// A host: one context and one root engine.
#pragma once

#include <memory>
#include <string>

#include "tessera/kernel/engine.hpp"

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
  Engine& root() { return *root_; }

 private:
  Context ctx_;
  std::unique_ptr<Engine> root_;
};

}  // namespace tessera
