// Context: channels, records, sampling.
#include <algorithm>
#include <cmath>
#include <cstring>

#include "tessera/kernel/context.hpp"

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
Json& Context::record(const std::string& name) {
  Json& r = records[name];
  if (r.is_null()) r = Json::array();
  return r;
}
int Context::index(double x, double z) const {
  int i = int(clamp(std::lround(x), 0, n - 1)), j = int(clamp(std::lround(z), 0, n - 1));
  return j * n + i;
}
static double surface(const float* f, int n, double x, double z) {
  x = clamp(x, 0, n - 1.00001);
  z = clamp(z, 0, n - 1.00001);
  int i = int(x) + int(z) * n;
  double u = x - std::floor(x), v = z - std::floor(z);
  return u + v <= 1 ? f[i] * (1 - u - v) + f[i + 1] * u + f[i + n] * v
                    : f[i + n + 1] * (u + v - 1) + f[i + 1] * (1 - v) + f[i + n] * (1 - u);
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
