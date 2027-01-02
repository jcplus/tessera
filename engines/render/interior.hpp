// Rooms seen through windows: what is kept of a photographed room, the windows
// set up for them, and both laid into the table of around.hpp. The photos are
// taken by the renderer; how a room is drawn from them is in interior.inl.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "around.hpp"
#include "tessera/kernel.hpp"

namespace tessera::render {

class Interiors {
 public:
  static constexpr int kPhotos = 25, kHead = 16, kRecord = 20;
  static constexpr size_t kRooms = 64, kWindows = 4096;
  // Where the cameras stand, in widths and heights of the opening.
  static constexpr double kAcross[5] = {-1.5, -.5, 0, .5, 1.5}, kUp[5] = {-2.5, -.5, 0, .5, 2.5};

  struct Shape {
    double width = 0, height = 0, depth = 0, white = 4;
    int across = 240, up = 240, guide = 64;  // points of a photo, cells of the guide
  };
  // What one camera saw, row by row from the top.
  struct Photo {
    std::vector<float> light;  // 3 a point, linear, as the scene gives it off
    std::vector<float> depth;  // metres into the room
  };

  // The shape an op asks for, checked.
  static Shape read(const Json& a);
  bool room_for(const std::string& name) const { return rooms_.count(name) || rooms_.size() < kRooms; }
  bool has(const std::string& name) const { return rooms_.count(name) || own_.count(name); }
  // Packs the photos of a room, and fills the tables, where given, for a host
  // that draws for itself. Answers with the bytes it takes.
  size_t keep(const std::string& name, const Shape& s, const std::vector<Photo>& photos, Table* texels, Table* guide);
  // The same for a room taken unasked, kept apart; the least lately seen of
  // them make way.
  struct Room {
    Shape shape;
    std::vector<float> data;  // as in the table
    uint64_t id = 0;          // no two alike
    mutable uint64_t seen = 0;
  };
  // Packing touches nothing kept, so several rooms may be packed at once.
  static std::shared_ptr<Room> pack(const Shape& s, const std::vector<Photo>& photos);
  void keep_own(const std::string& name, std::shared_ptr<Room> room);

  Json set_windows(const Json& a);
  void present(Scene& scene) const;
  void clear() { rooms_.clear(), own_.clear(), windows_.clear(); }

  // The panes of the windows that an eye can see, as a mesh whose roughness
  // tells which window each is: 4 and its number. `vp` takes the world to the
  // picture, column by column.
  std::vector<const Window*> seen(const Scene& scene, const double* vp, const double eye[3], const double look[3], bool parallel, Mesh& panes) const;
  // Lays their records and rooms at the end of the table; `sky` is the light
  // of the sky, for the share of it that a window takes by day.
  void lay(Around& a, const std::vector<const Window*>& windows, const float sky[3]);

 private:
  static constexpr size_t kOwn = 96;
  const Room* find(const std::string& name) const;
  std::map<std::string, std::shared_ptr<const Room>> rooms_, own_;
  uint64_t picture_ = 0;  // counts the pictures that showed a window
  std::vector<Window> windows_;
};

}  // namespace tessera::render
