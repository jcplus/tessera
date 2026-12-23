// What engines present, kept by name for hosts that draw it themselves.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "tessera/kernel/context.hpp"

namespace tessera {

constexpr int kPlaceRow = 21;  // numbers of an instance, as in Instance; new ones go at the end

class Stage {
 public:
  // Takes in what was presented anew. What came from the engines asked and
  // carries a name asked for is replaced, and gone if it did not come again.
  void take(Scene&& scene);
  Json told() const;

  struct View {
    const void* data = nullptr;
    size_t count = 0;  // rows
    int comps = 0;     // values in each
    uint32_t version = 0;
  };
  // One list of a mesh, or false. Lists that hold uint32 are "indices" and "ids".
  bool view(const std::string& mesh, const std::string& part, View& out);
  void clear() { props_.clear(), lit_.clear(), lamps_ = {}; }

 private:
  // A list with the number of the last change of what it holds.
  struct List {
    int comps = 0;
    std::vector<float> floats;
    std::vector<uint32_t> whole;
    uint64_t mark = 0;
    uint32_t version = 0;
  };
  struct Prop {
    Mesh mesh;
    bool placed = false, moves = false;  // has a list of places; bends at its joints there
    std::vector<Instance> places;
    std::map<std::string, List> lists;
    uint32_t posed = 0;  // version of the places that "posed" was worked out for
  };
  void put(List& to, int comps, std::vector<float>&& values);
  void put(List& to, std::vector<uint32_t>&& values);
  void pose(Prop& p);

  std::map<std::string, Prop> props_;
  std::map<std::string, std::vector<float>> lit_;  // rows of the lamps of each engine
  List lamps_;                                     // all of them
  uint32_t changes_ = 0;
};

// Number that goes with the bits of a list, for telling whether it changed.
uint64_t mark_of(const void* data, size_t bytes);

}  // namespace tessera
