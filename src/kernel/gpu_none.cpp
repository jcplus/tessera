// Fallback for platforms without a GPU backend yet. Detection still reports
// what is installed so callers can see why the CPU path was chosen.
#include <dlfcn.h>

#include "tessera/kernel.hpp"

namespace tessera::gpu {

Info probe() {
  Info info;
  info.backend = "none";
#ifdef __EMSCRIPTEN__
  info.note = "CPU-only WebAssembly build";
#else
  const char* loaders[] = {"libvulkan.so.1", "libvulkan.so", "vulkan-1.dll"};
  for (const char* name : loaders) {
    if (void* lib = dlopen(name, RTLD_LAZY | RTLD_LOCAL)) {
      dlclose(lib);
      info.note = "Vulkan loader found; the Vulkan backend is not built into this release";
      return info;
    }
  }
  info.note = "no supported GPU backend on this platform";
#endif
  return info;
}

std::string selftest() { return probe().note; }

Buffer::~Buffer() { delete[] static_cast<uint8_t*>(data); }
std::shared_ptr<Buffer> buffer(size_t) { throw Error("gpu unavailable"); }
Program::~Program() {}
std::shared_ptr<Program> compile(const std::string&, std::string* error, const char*) {
  if (error) *error = "gpu unavailable";
  return nullptr;
}
Batch::Batch() {}
Batch::~Batch() {}
void Batch::dispatch(Program&, const char*, const std::vector<Buffer*>&, size_t) { throw Error("gpu unavailable"); }
void Batch::run() {}
bool raster(Program&, const char*, const char*, Buffer&, Buffer&, const std::vector<Draw>&, Buffer&, int, int, const float[4],
            std::vector<uint8_t>&, std::string* error, const std::vector<Buffer*>&) {
  if (error) *error = "gpu unavailable";
  return false;
}
bool depth_map(Program&, const char*, Buffer&, Buffer&, const std::vector<Draw>&, Buffer&, int, Buffer&, std::string* error) {
  if (error) *error = "gpu unavailable";
  return false;
}

}  // namespace tessera::gpu
