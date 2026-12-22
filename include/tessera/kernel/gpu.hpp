// Device layer: probing, buffers, compute batches, raster.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tessera {

// ---------------------------------------------------------------- device
namespace gpu {
struct Info {
  bool available = false;
  std::string backend;  // metal | vulkan | d3d12 | none
  std::string name;
  bool unified_memory = false;
  std::string note;
};
Info probe();
// Compiles and runs a tiny kernel and checks its output. Empty string means
// the device really works; otherwise the reason it does not.
std::string selftest();

struct Buffer {
  void* handle = nullptr;
  void* data = nullptr;  // CPU-visible pointer (shared storage)
  size_t bytes = 0;
  ~Buffer();
};
std::shared_ptr<Buffer> buffer(size_t bytes);

struct Program {
  void* handle = nullptr;
  ~Program();
};
// Metal compiles source; Vulkan loads the named precompiled bundle.
std::shared_ptr<Program> compile(const std::string& source, std::string* error, const char* bundle = nullptr);

// Records compute dispatches and runs them in order on one queue.
class Batch {
 public:
  Batch();
  ~Batch();
  void dispatch(Program& p, const char* function, const std::vector<Buffer*>& buffers, size_t threads);
  void run();  // submit and wait

 private:
  void* impl_ = nullptr;
};

// One instanced triangle draw into a shared vertex and instance buffer.
struct Draw {
  uint32_t first_vertex = 0;    // in vertices (multiple of 3)
  uint32_t vertex_count = 0;    // in vertices (multiple of 3)
  uint32_t first_instance = 0;
  uint32_t instance_count = 1;
};

// Instanced triangle raster into RGBA8 with a depth buffer. Vertex and instance
// layouts are decided by the shader; the kernel only moves bytes. Extra buffers
// follow the uniforms in the fragment stage.
bool raster(Program& p, const char* vertex_fn, const char* fragment_fn, Buffer& vertices, Buffer& instances,
            const std::vector<Draw>& draws, Buffer& uniforms, int width, int height, const float clear[4],
            std::vector<uint8_t>& rgba, std::string* error, const std::vector<Buffer*>& extra = {});

// Depth only: draws into a size x size map and copies it to `out` as floats,
// 0 nearest, 1 where nothing was drawn.
bool depth_map(Program& p, const char* vertex_fn, Buffer& vertices, Buffer& instances,
               const std::vector<Draw>& draws, Buffer& uniforms, int size, Buffer& out, std::string* error);
}  // namespace gpu

}  // namespace tessera
