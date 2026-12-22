// Context: channels, records, sampling.
#include <algorithm>
#include <cmath>
#include <cstring>

#include "tessera/kernel/context.hpp"
#include "tessera/kernel/grid.hpp"

namespace tessera {

// ---------------------------------------------------------------- context
void Context::ensure_size(int fallback) {
  if (n <= 0) n = fallback;
}

Channel& Context::channel(const std::string& name, int comps) {
  ensure_size();
  Channel& c = channels[name];
  if (c.n != n || c.comps != comps) {
    c.n = n;
    c.comps = comps;
    c.data.assign(size_t(n) * n * comps, 0.f);
  }
  return c;
}
Channel* Context::find(const std::string& name) {
  auto it = channels.find(name);
  return it == channels.end() || it->second.n != n ? nullptr : &it->second;
}
const Channel* Context::find(const std::string& name) const {
  auto it = channels.find(name);
  return it == channels.end() || it->second.n != n ? nullptr : &it->second;
}
const Json& Context::record(const std::string& name) const {
  static const Json none;
  auto it = records.find(name);
  return it == records.end() ? none : it->second;
}
Json& Context::record(const std::string& name) {
  Json& r = records[name];
  if (r.is_null()) r = Json::array();
  return r;
}
int Context::index(double x, double z) const {
  int i = int(clamp(std::lround(x), 0, n - 1)), j = int(clamp(std::lround(z), 0, n - 1));
  return j * n + i;
}
double darkness(const Context& ctx) {
  auto it = ctx.records.find("weather.state");
  if (it == ctx.records.end() || !it->second.is_object() || it->second.get("sun").size() != 3) return 0;
  return 1 - eased((it->second.get("sun")[1].number() + .12) / (.19 + .1 * it->second.num("cloud", 0)));
}
double Context::height(double x, double z) const {
  const Channel* h = find("terrain.height");
  return h ? surface(h->data.data(), n, x, z) : 0;
}
double Context::depth(double x, double z) const {
  const Channel* d = find("hydro.depth");
  return d ? surface(d->data.data(), n, x, z) : 0;
}

}  // namespace tessera
