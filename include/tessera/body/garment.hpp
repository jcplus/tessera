// Loose clothes on a body: capes, scarves, skirts and sashes, cut from fabric
// and hung on the skin, and flags. All are sheets of one Cloth, so what one
// wearer has on also lies on each other.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "tessera/body/cloth.hpp"
#include "tessera/body/drape.hpp"
#include "tessera/kernel/design.hpp"
#include "tessera/kernel/json.hpp"
#include "tessera/kernel/scene.hpp"

namespace tessera::body {

// Sizes are for someone 1.75 m tall and grow with the wearer.
struct Garment {
  std::string kind = "cape";  // cape, scarf, skirt or sash
  std::string fabric = "cotton";
  uint32_t color = 0x8a2f24;
  double length = 1, width = 1;  // against the usual cut
  bool pleated = false;  // skirt only
  double patches = 0, soiled = 0;  // 0..1: how much of it is mended, how dirty it is
};
Garment read_garment(const Json& j);  // {kind, fabric, color, length, width, pleated, patches, soiled}; throws on what it does not know
std::vector<Garment> read_garments(const Json& list);
Json describe(const Garment& g);
Json describe_garments();  // kinds with their usual sizes, and fabrics with what they are made of

// Air at a place, m/s.
using Air = std::function<V3(V3)>;

// How a fabric looks: silk shines, wool does not.
Material sheen_of(const std::string& fabric);

// One mesh of the sheets of a cloth, each in the colour of its garment, drawn
// twice as fine as it is worked, with curves between the points.
void sew(const Cloth& cloth, const std::vector<Garment>& worn, MeshBuilder& to);

// A body as others see it that lie on it: its coarse mesh as one closed skin.
class Figurine {
 public:
  explicit Figurine(const Design& d);
  std::vector<V3> posed(const Pose& pose, const Stance& at) const;
  Pose upright() const;  // as it was made
  // Where places about the body in one pose come to as it takes up another,
  // if they go with the skin near them. Arms are left out.
  std::vector<V3> along(const std::vector<V3>& places, const Pose& was, const Pose& now) const;
  const std::vector<V3>& rest() const { return rest_; }
  const std::vector<uint32_t>& tris() const { return tris_; }
  const std::vector<uint8_t>& limb() const { return limb_; }  // 1 for a triangle on an arm

 private:
  std::shared_ptr<const Mesh> mesh_;
  std::vector<V3> rest_, bind_;
  std::vector<uint8_t> limb_;
  std::vector<uint32_t> tris_, from_;  // from_: a vertex of the mesh for each point
};

// What one wearer has on.
class Outfit {
 public:
  // `mount`: what the wearer sits on, if anything; the clothes lie on it too.
  Outfit(const Design& wearer, std::vector<Garment> worn, const Design* mount = nullptr);
  // Moves on by dt. The poses are those of the wearer and of the mount now.
  // The first call dresses the wearer: the clothes come to rest before it returns.
  void step(double dt, const Pose& pose, const Stance& at, const Air& air, const Pose* mount_pose = nullptr, const Stance* mount_at = nullptr);
  void carry(const Stance& to);  // to stand elsewhere, the clothes as they are
  bool dressed() const { return dressed_; }
  void draw(MeshBuilder& to) const { sew(cloth_, worn_, to); }
  const std::vector<Garment>& worn() const { return worn_; }
  const Cloth& cloth() const { return cloth_; }
  const Shell& shell() const { return shell_; }

 private:
  // A held point: a place on a triangle of the skin and how far it is off it,
  // along the first side, out of the face and across.
  struct Tie { int tri; double w[3]; V3 off; };
  Tie tie(V3 at) const;
  V3 skin(V3 from, V3 dir, double reach, bool arms = true) const;  // where a line from inside the body leaves it
  V3 held(const Tie& t, const std::vector<V3>& skin) const;
  std::vector<V3> edges(const std::vector<V3>& skin) const;  // where the held points are on it
  void hang(const Garment& g);

  Figurine self_;
  std::unique_ptr<Figurine> mount_;
  std::vector<Garment> worn_;
  double size_;
  std::vector<V3> joints_;
  int limbs_[6];  // neck, pelvis, thighs, shins
  Cloth cloth_;
  Shell shell_;
  std::vector<Tie> ties_;
  struct Edge { int first, count; bool closed; double length; };  // ties that make up one held edge, and how long it was cut
  std::vector<Edge> edges_;
  bool dressed_ = false, still_ = false;
  std::vector<V3> seat(const Pose& pose, const std::vector<V3>& skin, const Stance& at) const;
  double leap(const Pose& was, const Pose& now) const;  // how far trunk and knees are moved, m
  void follow(const Pose& was, const Pose& now, const Stance& at);  // the clothes go along with the limbs
  Stance stood_;
  Pose posed_;
};

// Fabric on a pole: a flag held by its side, or a banner that hangs from an arm.
class Flag {
 public:
  // `top`: its upper corner at the pole; `arm`: the way a banner's arm points, radians.
  Flag(const Garment& cut, V3 top, double length, double width, bool hangs, double arm);
  void step(double dt, const Air& air);  // the first call lets it come to rest in that air
  void draw(MeshBuilder& to) const { sew(cloth_, {cut_}, to); }
  const Cloth& cloth() const { return cloth_; }

 private:
  Garment cut_;
  Cloth cloth_;
  std::vector<V3> held_;
  V3 breeze_{0, 0, 0};
  bool settled_ = false;
};

}  // namespace tessera::body
