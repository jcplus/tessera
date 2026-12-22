// Shared state between engines: grid channels, records, clock.
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "tessera/kernel/gpu.hpp"
#include "tessera/kernel/json.hpp"
#include "tessera/kernel/scene.hpp"
#include "tessera/kernel/sky.hpp"

namespace tessera {

// ---------------------------------------------------------------- data
// A square grid channel, row-major, `comps` floats per cell.
struct Channel {
  int n = 0;
  int comps = 1;
  std::vector<float> data;
  float* cell(int k) { return data.data() + size_t(k) * comps; }
  const float* cell(int k) const { return data.data() + size_t(k) * comps; }
};

// Rows of numbers that hosts read as they are, set anew by its engine; not
// saved, as it says again what is held elsewhere.
struct Table {
  int comps = 1;
  std::vector<float> data;
};

// Shared state between engines. Engines never call each other; they read and
// write named channels and records. This is what lets each engine run alone.
class Context {
 public:
  int n = 0;           // grid samples per side, one metre apart
  uint32_t seed = 1;
  std::string device = "cpu";  // resolved device: cpu | gpu
  // True when the caller asked for "gpu": GPU failures raise errors instead
  // of falling back to the CPU. "auto" may fall back.
  bool gpu_required = false;
  gpu::Info gpu_info;
  std::map<std::string, Channel> channels;
  std::map<std::string, Json> records;
  std::map<std::string, Table> tables;
  Clock clock;
  std::vector<std::string> notes;  // warnings collected during a call
  std::function<void(Scene&)> gather;  // set by the host: collects present()

  void ensure_size(int fallback = 193);
  Channel& channel(const std::string& name, int comps = 1);
  Channel* find(const std::string& name);
  const Channel* find(const std::string& name) const;
  Json& record(const std::string& name);  // creates an empty array
  const Json& record(const std::string& name) const;  // null when there is none
  // Height at a continuous point; same diagonal split as the terrain mesh.
  double height(double x, double z) const;
  double depth(double x, double z) const;
  int index(double x, double z) const;
  void touch(const std::string& what) { dirty.push_back(what); }
  std::vector<std::string> dirty;
};

// How much lamps are needed under the sky of weather.state: 0 by day and
// without weather .. 1 at night. It falls dark sooner under clouds.
double darkness(const Context& ctx);

}  // namespace tessera
