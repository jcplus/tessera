// The C ABI: tessera.h over the C++ host.
#include <cstdlib>
#include <cstring>

#include "tessera/kernel.hpp"
#include "tessera/tessera.h"

// ---------------------------------------------------------------- C ABI
using namespace tessera;

struct ts_host {
  std::unique_ptr<Host> host;
};

static char* dup(const std::string& s) {
  char* p = static_cast<char*>(std::malloc(s.size() + 1));
  std::memcpy(p, s.c_str(), s.size() + 1);
  return p;
}
static Json args_of(const char* text) { return text && *text ? Json::parse(text) : Json::object(); }

extern "C" {
const char* ts_version(void) { return kVersion; }

ts_host* ts_open(const char* engine, const char* options, char** error) {
  try {
    auto h  = std::make_unique<ts_host>();
    h->host = std::make_unique<Host>(engine ? engine : "world", args_of(options));
    return h.release();
  } catch (const std::exception& e) {
    if (error) *error = dup(e.what());
    return nullptr;
  }
}
void ts_close(ts_host* h) { delete h; }

char* ts_call(ts_host* h, const char* op, const char* args) {
  Json out = Json::object();
  try {
    if (!h || !op) throw Error("host and op are required");
    Json r = h->host->call(op, args_of(args));
    out["ok"] = true;
    out["result"] = std::move(r);
    if (!h->host->context().notes.empty()) out["notes"] = Json::list(h->host->context().notes);
  } catch (const std::exception& e) {
    out = Json::object();
    out["ok"] = false;
    out["error"] = e.what();
  }
  return dup(out.dump());
}
int ts_tick(ts_host* h, double dt) {
  try {
    return h && h->host->tick(dt) ? 1 : 0;
  } catch (...) {
    return 0;
  }
}
float* ts_channel(ts_host* h, const char* name, int* n, int* comps) {
  if (!h || !name) return nullptr;
  Channel* c = h->host->context().find(name);
  if (!c) return nullptr;
  if (n) *n = c->n;
  if (comps) *comps = c->comps;
  return c->data.data();
}
int ts_view(ts_host* h, const char* name, const char* part, ts_rows* out) {
  if (!h || !name || !out) return 0;
  try {
    Stage::View v;
    if (!h->host->view(name, part ? part : "", v)) return 0;
    *out = {v.data, int(v.count), v.comps, v.version};
    return 1;
  } catch (...) {
    return 0;
  }
}
void ts_free(char* text) { std::free(text); }

}
