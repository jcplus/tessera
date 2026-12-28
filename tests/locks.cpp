// Locks of drawn hair: closed, wound outwards, spread over the scalp, laid in
// layers, off the skull, and still on their way after they are cut.
#include "tessera/body/locks.hpp"

#include <cmath>
#include <cstdio>
#include <map>
#include <set>

using namespace tessera;
using namespace tessera::body;

#define CHECK(x) do { if (!(x)) { std::printf("%d: %s (lock %d)\n", __LINE__, #x, now); return 1; } } while (0)

int main() {
  int now = -1;
  LockForm form;
  LockCut cut;
  cut.paint.from = .09, cut.paint.half = 0, cut.paint.to = -.13;
  for (const double density : {0., .6, 1.}) {
    cut.density = density;
    const auto locks = lay_locks(form, cut);
    std::set<Section> sections;
    std::map<Layer, int> layers;
    double low = 1e9, high = 0;
    for (const Lock& l : locks) {
      now = l.id;
      sections.insert(l.section), ++layers[l.layer];
      if (l.layer != Layer::loose) low = std::min(low, l.root), high = std::max(high, l.root);
      const LockMesh m = mesh_lock(form, cut, l);
      std::map<std::pair<uint32_t, uint32_t>, int> edges;
      double volume = 0;
      for (size_t i = 0; i < m.tris.size(); i += 3) {
        for (int k = 0; k < 3; ++k) ++edges[{m.tris[i + size_t(k)], m.tris[i + size_t(k + 1) % 3]}];
        volume += dot(m.points[m.tris[i]].at, cross(m.points[m.tris[i + 1]].at, m.points[m.tris[i + 2]].at));
      }
      for (const auto& [e, n] : edges) CHECK(n == 1 && edges.count({e.second, e.first}));
      CHECK(volume > 0);
      bool shines = false;
      for (const LockVertex& v : m.points) {
        CHECK(std::isfinite(dot(v.at, v.out) + dot(v.run, v.run)) && std::fabs(len(v.out) - 1) < 1e-6);
        CHECK(v.color.r >= 0 && v.color.r <= 1.2 && v.color.g >= 0 && v.color.b >= 0);
        const V3 o = v.at - form.middle;
        if (o.y > 0) CHECK(std::sqrt(o.x * o.x / form.side / form.side + o.y * o.y / form.high / form.high + o.z * o.z / form.front / form.front) > .90);
        shines |= v.color.g > .45;
      }
      if (l.layer != Layer::outer) CHECK(!shines);
      // Cut to half, its middle line is where it was, only shorter, and it ends in a point again.
      const Lock half = cut_lock(l, l.length() / 2);
      CHECK(std::fabs(half.length() - l.length() / 2) < 1e-9 && cut_lock(l, 9).length() == l.length());
      const auto line = [&](const Lock& k) {
        LockCut flat = cut;
        std::vector<V3> p;
        for (const LockVertex& v : mesh_lock(form, flat, k, 60, 9).points)
          if (v.over && std::fabs(v.u) < 1e-9) p.push_back(v.at);
        return p;
      };
      const auto whole = line(l), left = line(half);
      for (const V3& p : left) {
        double near = 1e9;
        for (const V3& q : whole) near = std::min(near, len(p - q));
        CHECK(near < .005);
      }
      CHECK(len(left.back() - whole.back()) > l.length() * .15);
    }
    now = -1;
    CHECK(sections.size() == 5 && layers.size() == 4 && layers[Layer::under] > 10 && layers[Layer::outer] > 10);
    CHECK(high - low > .4 * form.high);  // not all from one point
  }
  const LockMesh coat = mesh_coat(form, cut);
  double volume = 0;
  for (size_t i = 0; i < coat.tris.size(); i += 3) volume += dot(coat.points[coat.tris[i]].at, cross(coat.points[coat.tris[i + 1]].at, coat.points[coat.tris[i + 2]].at));
  CHECK(volume > 0);
  std::puts("locks passed");
}
