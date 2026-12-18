#pragma once
#include <cstdint>
#include <vector>

namespace tessera::io {

// Raw fixed-Huffman block. Empty result means storing the input is cheaper.
std::vector<uint8_t> deflate_smaller(const std::vector<uint8_t>& input);

}  // namespace tessera::io
