#pragma once
#include <memory>
#include "tessera/tessera.h"

namespace tessera_binding {

// UTF-8 strings owned by the middleware, valid until the caller copies them.
using Text = std::unique_ptr<char, decltype(&ts_free)>;

class Session {
  std::unique_ptr<ts_host, decltype(&ts_close)> host{nullptr, ts_close};

 public:
  // Return null on success. A failed replacement leaves the current world open.
  Text open(const char* engine, const char* options) {
    char* error = nullptr;
    if (auto* next = ts_open(engine, options, &error)) host.reset(next);
    return Text(error, ts_free);
  }
  Text request(const char* op, const char* args) {
    return Text(ts_call(host.get(), op, args), ts_free);
  }
  // False when there is no such list or table; see ts_view.
  bool view(const char* name, const char* part, ts_rows& out) { return ts_view(host.get(), name, part && *part ? part : nullptr, &out) != 0; }
  bool step(double seconds) { return ts_tick(host.get(), seconds) != 0; }
  void close() { host.reset(); }
};

}  // namespace tessera_binding
