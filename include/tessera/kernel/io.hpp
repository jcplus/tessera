// File formats, bundles and the shared export op.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "tessera/kernel/engine.hpp"

namespace tessera {

// ---------------------------------------------------------------- output
namespace io {
uint32_t crc32(const uint8_t* data, size_t size, uint32_t crc = 0);
std::vector<uint8_t> png(int w, int h, int channels, int bits, const std::vector<uint8_t>& pixels);
std::vector<uint8_t> glb(const Scene& scene, const Json& options);
std::string obj(const Scene& scene, const Json& options);
std::string base64(const uint8_t* data, size_t size);
std::vector<float> unbase64(const std::string& text);  // of 32-bit numbers
// Files collected in memory, then written as a directory or a zip.
struct Bundle {
  std::vector<std::pair<std::string, std::vector<uint8_t>>> files;
  void add(const std::string& path, std::vector<uint8_t> bytes) { files.emplace_back(path, std::move(bytes)); }
  void add(const std::string& path, const std::string& text) { files.emplace_back(path, std::vector<uint8_t>(text.begin(), text.end())); }
  std::vector<uint8_t> zip() const;
  // Returns paths that already contained the same bytes.
  std::vector<std::string> write(const std::string& target, bool as_zip, bool incremental = false) const;
};
// export op shared by every host: formats, editor profile, packing.
Json export_world(Context& ctx, Engine& root, const Json& args);
std::vector<uint8_t> read_file(const std::string& path);
}  // namespace io

}  // namespace tessera
