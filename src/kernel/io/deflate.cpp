#include "io/deflate.hpp"
#include <algorithm>
#include <bit>
#include <cstddef>
#include <iterator>
#include <utility>

namespace tessera::io {
namespace {

struct Bits {
  std::vector<uint8_t> bytes;
  unsigned pending = 0, used = 0;

  void put(unsigned value, unsigned count) {
    pending |= value << used;
    used    += count;
    while (used >= 8) {
      bytes.push_back(uint8_t(pending));
      pending >>= 8;
      used     -= 8;
    }
  }
  // Codes are transmitted most significant bit first, unlike extra bits.
  void code(unsigned value, unsigned count) {
    unsigned reversed = 0;
    for (unsigned i = 0; i < count; ++i)
      reversed = (reversed << 1) | ((value >> i) & 1);
    put(reversed, count);
  }
  void symbol(unsigned s) {
    if (s < 144) code(48 + s, 8);
    else if (s < 256) code(400 + s - 144, 9);
    else if (s < 280) code(s - 256, 7);
    else code(192 + s - 280, 8);
  }
  void match(unsigned length, unsigned distance) {
    static constexpr unsigned bases[] = {
      3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    unsigned i = unsigned(std::upper_bound(std::begin(bases), std::end(bases), length) - bases - 1);
    symbol(257 + i);
    if (i >= 8 && i < 28) put(length - bases[i], i / 4 - 1);

    unsigned d = distance - 1;
    if (d < 4) {
      code(d, 5);
      return;
    }
    unsigned extra = std::bit_width(d) - 2;
    code(2 * extra + (d >> extra), 5);
    put(d & ((1u << extra) - 1), extra);
  }
};

}  // namespace

std::vector<uint8_t> deflate_smaller(const std::vector<uint8_t>& input) {
  if (input.size() < 4) return {};
  Bits out;
  out.put(3, 3);  // final block, fixed codes
  // Keep only the latest candidate per hash to bound search time and memory.
  std::vector<size_t> last(1 << 16, input.size());
  for (size_t i = 0; i < input.size();) {
    if (out.bytes.size() >= input.size()) return {};
    size_t limit = std::min<size_t>(258, input.size() - i);
    if (limit >= 3) {
      uint32_t key = (uint32_t(input[i]) << 16) | (input[i+1] << 8) | input[i+2];
      size_t& slot = last[(key * 2654435761u) >> 16];
      size_t prior = slot;
      slot         = i;
      if (prior < i && i - prior <= 32768) {
        size_t n = 0;
        while (n < limit && input[prior+n] == input[i+n]) ++n;
        if (n >= 3) {
          out.match(unsigned(n), unsigned(i - prior));
          i += n;
          continue;
        }
      }
    }
    out.symbol(input[i++]);
  }
  out.symbol(256);
  if (out.used) out.bytes.push_back(uint8_t(out.pending));
  if (out.bytes.size() >= input.size()) return {};
  return std::move(out.bytes);
}

}  // namespace tessera::io
