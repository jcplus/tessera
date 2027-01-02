// What the shading of a point needs to know of the scene about it, laid out
// as one table of numbers for CPU and GPU alike.
//
//   0      1 if the sky below is filled in
//   1..3   sky: samples around, samples up (even in the root of the height of
//          the ray), and where its rgb begins; the first looks along +x
//   4..7   mist: samples across (0: none), metres per sample, its highest top,
//          and where its samples begin: top, extinction per metre, share of
//          the sun that gets there, height of the land
//   8..10  light of the sky in the mist      11..12 metres it has drifted
//   13     where the table of sheen begins (0: none), 32 x 32 as in sheen.hpp
//   14..22 wind in m/s, where it blows to, and the phase of seven small waves
//   23     rain, 0..1      24..26 sunlight in the mist
//   27     metres across a pixel for each metre from the eye
//   28     seconds, for the rings of drops
//   29..31 lamps: cells across (0: none), metres to a cell, and where the
//          cells begin. A cell has kLamps places, each where a lamp that
//          reaches it begins, 0 for none: its place, reach, light thrown on
//          what faces it a metre off, and the way it faces (0: all round);
//          then its beam, its room, and at 23 where its table of what stands in
//          its light begins, 0 for none, as in lampshade.hpp
//   32..35 coastal optical field offset (0: absent), grid side, metres per cell,
//          model metres per world unit. Each cell: bed, surface, albedo RGB, caustic.
//          The water transmission coefficients follow the last cell.
//   36     windows seen   37 where their records begin, over 64
//   38     radians across a pixel (0: a parallel view)   39 else metres across one
//   40..42 where a parallel view looks
//          The records and rooms of the windows are laid out as interior.inl tells.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::render {

struct Around {
  static constexpr int kHead = 44, kWide = 128, kHigh = 32, kLamps = 16;
  std::vector<float> q = std::vector<float>(kHead, 0.f);

  // Large blocks that stay the same from picture to picture, told by `id`, which
  // follow q at their places. They are copied once, into whatever reads the table.
  struct Block {
    size_t at;
    uint64_t id;
    const std::vector<float>* data;
  };
  std::vector<Block> tail;
  size_t size() const { return tail.empty() ? q.size() : tail.back().at + tail.back().data->size(); }
  void settle() {  // the whole table in q
    q.resize(size(), 0.f);
    for (const Block& b : tail) std::copy(b.data->begin(), b.data->end(), q.begin() + b.at);
    tail.clear();
  }
};

}  // namespace tessera::render
