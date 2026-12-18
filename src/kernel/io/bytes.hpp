// Byte packing and checksums shared by the file writers.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tessera::io {

inline uint32_t adler32(const uint8_t* d, size_t n) {
  uint32_t a = 1, b = 0;
  for (size_t i = 0; i < n; ++i) a = (a + d[i]) % 65521, b = (b + a) % 65521;
  return b << 16 | a;
}
inline void be32(std::vector<uint8_t>& o, uint32_t v) {
  for (int s = 24; s >= 0; s -= 8) o.push_back(uint8_t(v >> s));
}
inline void le16(std::vector<uint8_t>& o, uint32_t v) { o.push_back(uint8_t(v)), o.push_back(uint8_t(v >> 8)); }
inline void le32(std::vector<uint8_t>& o, uint32_t v) { le16(o, v), le16(o, v >> 16); }

}  // namespace tessera::io
