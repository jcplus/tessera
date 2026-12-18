// tessera: command-line host. Everything it does goes through the C ABI, so
// it doubles as a reference client.
//
//   tessera describe [engine]
//   tessera devices
//   tessera run recipe.json [--out PATH] [--profile ID] [--device cpu|gpu|auto]
//   tessera call ENGINE OP [JSON|@file] [--state snapshot.json] [--device ...]
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "tessera/kernel.hpp"
#include "tessera/tessera.h"

using tessera::Json;

static std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) throw tessera::Error("cannot read " + path);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}
static std::string arg_text(const std::string& v) { return !v.empty() && v[0] == '@' ? slurp(v.substr(1)) : v; }

static Json call(ts_host* h, const std::string& op, const Json& args) {
  char* out = ts_call(h, op.c_str(), args.dump().c_str());
  Json r = Json::parse(out);
  ts_free(out);
  return r;
}

static int usage() {
  std::fprintf(stderr,
               "usage:\n"
               "  tessera describe [engine]\n"
               "  tessera devices\n"
               "  tessera run RECIPE.json [--out PATH] [--profile ID] [--device cpu|gpu|auto]\n"
               "  tessera call ENGINE OP [JSON|@file] [--state SNAPSHOT.json] [--device cpu|gpu|auto]\n");
  return 2;
}

int main(int argc, char** argv) {
  std::vector<std::string> pos;
  std::string out, profile, device, state;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto next = [&]() -> std::string {
      if (i + 1 >= argc) throw tessera::Error(a + " needs a value");
      return argv[++i];
    };
    try {
      if (a == "--out") out = next();
      else if (a == "--profile") profile = next();
      else if (a == "--device") device = next();
      else if (a == "--state") state = next();
      else if (a == "-h" || a == "--help") return usage();
      else pos.push_back(a);
    } catch (const std::exception& e) {
      std::fprintf(stderr, "%s\n", e.what());
      return 2;
    }
  }
  if (pos.empty()) return usage();
  try {
    const std::string cmd = pos[0];
    Json opts = Json::object();
    if (!device.empty()) opts["device"] = device;
    if (cmd == "describe" || cmd == "devices") {
      char* err = nullptr;
      ts_host* h = ts_open(pos.size() > 1 ? pos[1].c_str() : "world", opts.dump().c_str(), &err);
      if (!h) throw tessera::Error(err ? err : "open failed");
      Json r = call(h, cmd, Json::object());
      std::printf("%s\n", r.dump(2).c_str());
      ts_close(h);
      return r.flag("ok", false) ? 0 : 1;
    }
    if (cmd == "run") {
      if (pos.size() < 2) return usage();
      Json recipe = Json::parse(slurp(pos[1]));
      Json o = recipe.get("options").is_object() ? recipe.get("options") : Json::object();
      if (!device.empty()) o["device"] = device;
      char* err = nullptr;
      ts_host* h = ts_open(recipe.text("engine", "world").c_str(), o.dump().c_str(), &err);
      if (!h) throw tessera::Error(err ? err : "open failed");
      Json report = Json::object();
      report["steps"] = Json::array();
      bool ok = true;
      for (const auto& step : recipe.get("steps").items()) {
        Json r = call(h, step.text("op", ""), step.has("args") ? step.get("args") : Json::object());
        Json entry = Json::object();
        entry["op"] = step.text("op", "");
        entry["response"] = r;
        report["steps"].push(entry);
        if (!r.flag("ok", false)) {
          ok = false;
          break;
        }
      }
      Json ex = recipe.get("export").is_object() ? recipe.get("export") : Json();
      if (!out.empty() || !profile.empty()) {
        if (ex.is_null()) ex = Json::object();
        if (!out.empty()) ex["out"] = out;
        if (!profile.empty()) ex["profile"] = profile;
      }
      if (ok && ex.is_object()) {
        Json r = call(h, "export", ex);
        report["export"] = r;
        ok = r.flag("ok", false);
      }
      report["ok"] = ok;
      std::printf("%s\n", report.dump(2).c_str());
      ts_close(h);
      return ok ? 0 : 1;
    }
    if (cmd == "call") {
      if (pos.size() < 3) return usage();
      char* err = nullptr;
      ts_host* h = ts_open(pos[1].c_str(), opts.dump().c_str(), &err);
      if (!h) throw tessera::Error(err ? err : "open failed");
      if (!state.empty() && std::ifstream(state)) {
        Json s = Json::object();
        s["path"] = state;
        Json r = call(h, "load", s);
        if (!r.flag("ok", false)) throw tessera::Error("load failed: " + r.text("error", ""));
      }
      Json args = pos.size() > 3 ? Json::parse(arg_text(pos[3])) : Json::object();
      Json r = call(h, pos[2], args);
      if (!state.empty() && r.flag("ok", false)) {
        Json s = Json::object();
        s["path"] = state;
        call(h, "save", s);
      }
      std::printf("%s\n", r.dump(2).c_str());
      ts_close(h);
      return r.flag("ok", false) ? 0 : 1;
    }
    return usage();
  } catch (const std::exception& e) {
    std::fprintf(stderr, "tessera: %s\n", e.what());
    return 1;
  }
}
