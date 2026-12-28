#include "tessera/body/cloth.hpp"
#include "tessera/kernel/json.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace tessera::body {
namespace {

constexpr double kSlack = .15;     // share of the stiffness left when pressed together
constexpr double kSoft = .005;     // strain over which that sets in
constexpr double kDrag = 1.2, kAir = 1.2;  // of a flat sheet across the wind; kg/m3
constexpr double kBarrier = 2000;  // N/m that keep a point off what it touches
constexpr double kSat = 40;        // N that whoever sits on it presses each point with
constexpr double kPly = 100;      // N/m between sheets
constexpr double kCreak = 3e-6;    // N m s: what bending to and fro uses up
constexpr double kStick = .02;     // m/s of slip below which it holds
constexpr double kApart = .04;     // m between two sheets, or as far as the threads are apart if that is less

// First derivative of the energy of a thread for unit stiffness.
// The second stays below 1, which is used in its place: a thread that goes
// from slack to tight stiffens sevenfold, and a step sized for the slack one
// would overshoot.
inline void pull(double e, double& d) {
  double r = std::sqrt(e * e + kSoft * kSoft), p = (e + r - kSoft) * .5, dp = (1 + e / r) * .5;
  d = kSlack * e + (1 - kSlack) * p * dp;
}
double stiffness(double give) {
  double l = 1 + give / 100, d;
  pull((l * l - 1) / 2, d);
  return 100 / (l * d);
}

struct Sym {  // symmetric 3 x 3
  double xx = 0, yy = 0, zz = 0, xy = 0, xz = 0, yz = 0;
  void add(double s) { xx += s, yy += s, zz += s; }
  void add(V3 a, double s) {
    V3 b = a * s;
    xx += a.x * b.x, yy += a.y * b.y, zz += a.z * b.z;
    xy += a.x * b.y, xz += a.x * b.z, yz += a.y * b.z;
  }
  V3 solve(V3 r) const {
    double a = yy * zz - yz * yz, b = xz * yz - xy * zz, c = xy * yz - xz * yy;
    double det = xx * a + xy * b + xz * c;
    if (!(det > 0)) return {0, 0, 0};
    double i = 1 / det;
    return {(a * r.x + b * r.y + c * r.z) * i, (b * r.x + (xx * zz - xz * xz) * r.y + (xy * xz - xx * yz) * r.z) * i,
            (c * r.x + (xy * xz - xx * yz) * r.y + (xx * yy - xy * xy) * r.z) * i};
  }
};

// Triangles by the cells of a grid they pass through.
struct Cells {
  double size;
  std::vector<int> from, what;
  size_t mask;
  size_t key(int x, int y, int z) const {
    return (uint32_t(x) * 73856093u ^ uint32_t(y) * 19349663u ^ uint32_t(z) * 83492791u) & mask;
  }
  template <class Box>
  Cells(int count, double cell, const Box& box) : size(cell) {
    size_t n = 256;
    while (n < size_t(count) * 4) n *= 2;
    mask = n - 1;
    from.assign(n + 1, 0);
    auto each = [&](auto&& f) {
      for (int t = 0; t < count; ++t) {
        V3 lo, hi;
        if (!box(t, lo, hi)) continue;
        int a[3] = {int(std::floor(lo.x / size)), int(std::floor(lo.y / size)), int(std::floor(lo.z / size))};
        int b[3] = {int(std::floor(hi.x / size)), int(std::floor(hi.y / size)), int(std::floor(hi.z / size))};
        for (int x = a[0]; x <= b[0]; ++x)
          for (int y = a[1]; y <= b[1]; ++y)
            for (int z = a[2]; z <= b[2]; ++z) f(key(x, y, z), t);
      }
    };
    each([&](size_t k, int) { ++from[k + 1]; });
    for (size_t k = 0; k < n; ++k) from[k + 1] += from[k];
    what.resize(size_t(from[n]));
    std::vector<int> next(from.begin(), from.end() - 1);
    each([&](size_t k, int t) { what[size_t(next[k]++)] = t; });
  }
  template <class F>
  void near(V3 p, const F& f) const {
    size_t k = key(int(std::floor(p.x / size)), int(std::floor(p.y / size)), int(std::floor(p.z / size)));
    for (int i = from[k]; i < from[k + 1]; ++i) f(what[size_t(i)]);
  }
};

}  // namespace

void nearest_on(V3 p, V3 a, V3 b, V3 c, double w[3]) {
  V3 ab = b - a, ac = c - a, ap = p - a;
  double d1 = dot(ab, ap), d2 = dot(ac, ap);
  auto set = [&](double u, double v, double t) { w[0] = u, w[1] = v, w[2] = t; };
  if (d1 <= 0 && d2 <= 0) return set(1, 0, 0);
  V3 bp = p - b;
  double d3 = dot(ab, bp), d4 = dot(ac, bp);
  if (d3 >= 0 && d4 <= d3) return set(0, 1, 0);
  double vc = d1 * d4 - d3 * d2;
  if (vc <= 0 && d1 >= 0 && d3 <= 0) return set(1 - d1 / (d1 - d3), d1 / (d1 - d3), 0);
  V3 cp = p - c;
  double d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0 && d5 <= d6) return set(0, 0, 1);
  double vb = d5 * d2 - d1 * d6;
  if (vb <= 0 && d2 >= 0 && d6 <= 0) return set(1 - d2 / (d2 - d6), 0, d2 / (d2 - d6));
  double va = d3 * d6 - d5 * d4;
  if (va <= 0 && d4 >= d3 && d5 >= d6) {
    double t = (d4 - d3) / ((d4 - d3) + (d5 - d6));
    return set(0, 1 - t, t);
  }
  double i = 1 / (va + vb + vc);
  set(1 - (vb + vc) * i, vb * i, vc * i);
}

const std::vector<Fabric>& fabrics() {
  static const std::vector<Fabric> all = {
      {"cotton", .0996, .00019, 3, 5, 120, 3e-5, 2e-5, .3},
      {"jersey", .187, .0006, 15, 35, 25, 1.5e-5, 1e-5, .35},
      {"wool", .3846, .00112, 6, 9, 100, 1.8e-4, 1.2e-4, .4},
      {"denim", .2967, .00061, 1.5, 3, 300, 4e-4, 2.5e-4, .4},
      {"leather", .75, .001, 4, 6, 500, 1e-3, 8e-4, .5},
      {"silk", .067, .00013, 3, 5, 50, 8e-6, 5e-6, .2},
      {"linen", .1518, .00023, 2, 3, 170, 8e-5, 5e-5, .3},
      {"nylon", .0585, .00008, 4, 6, 80, 1.2e-5, 1e-5, .2},
      {"stretch", .2394, .00038, 40, 60, 15, 2e-5, 1.5e-5, .35},
  };
  return all;
}
const Fabric* fabric(const std::string& id) {
  for (const Fabric& f : fabrics())
    if (f.id == id) return &f;
  return nullptr;
}

int Cloth::lay(int rows, int cols, const Flat& flat, const Place& place, const Fabric& f, bool closed, bool arms, int period) {
	return assemble(rows, cols, flat, place, f, closed, arms, period, nullptr);
}

int Cloth::lay_mesh(const std::vector<V3>& xyz, const std::vector<uint32_t>& faces, const Fabric& f) {
	if (faces.empty() || faces.size()%3 || !(f.mass > 0 && f.give_weft > 0 && f.give_warp > 0))
		throw Error("invalid panel");
	std::vector<bool> used(xyz.size());
	for (auto i : faces) {
		if (i >= xyz.size())
			throw Error("panel index out of bounds");
		used[i] = true;
	}
	if (std::find(used.begin(), used.end(), false) != used.end())
		throw Error("unused panel point");
	for (size_t i = 0; i < faces.size(); i += 3) {
		V3 a = xyz[faces[i]], b = xyz[faces[i+1]], c = xyz[faces[i+2]];
		double area = len(cross(b-a, c-a));
		if (!std::isfinite(area) || area < 1e-12)
			throw Error("degenerate panel");
	}
	return assemble(1, int(xyz.size()), {}, [&](int, int i) { return xyz[i]; }, f, false, true, 0, &faces);
}

int Cloth::assemble(int rows, int cols, const Flat& flat, const Place& place, const Fabric& f,
	bool closed, bool arms, int period, const std::vector<uint32_t>* faces) {
	if (period && (!closed || period < 2 || cols % period || cols / period < 3))
		throw Error("pleats need a closed band with at least three repeats");
  int first = int(x_.size());
  double warp = stiffness(f.give_warp), weft = stiffness(f.give_weft);
  for (int r = 0; r < rows; ++r)
    for (int c = 0; c < cols; ++c) {
      x_.push_back(place(r, c));
      v_.push_back({0, 0, 0});
      mass_.push_back(0);
      rub_.push_back(f.friction);
      off_.push_back(kSkin);
      arms_.push_back(arms);
      held_.push_back(-1);
    }
  std::map<std::pair<int, int>, std::pair<int, int>> open;  // edge -> triangle, corner opposite
  std::vector<std::array<Vec2, 3>> cut;
  int base = int(tri_.size());
  auto add = [&](int r0, int c0, int r1, int c1, int r2, int c2) {
    Tri t;
    int rs[3] = {r0, r1, r2}, cs[3] = {c0, c1, c2};
    std::array<Vec2, 3> p;
    for (int k = 0; k < 3; ++k) {
      t.v[k] = first + rs[k] * cols + cs[k] % cols;
		if (faces)
			continue;
      const int left = std::min({c0, c1, c2});
      p[size_t(k)] = flat(rs[k], closed ? left : cs[k]);
      if (closed) p[size_t(k)].x *= cs[k] - left - .5;
    }
	if (faces) {
		V3 a = x_[t.v[0]], u = x_[t.v[1]]-a, v = x_[t.v[2]]-a;
		p = {Vec2{}, Vec2{len(u),0}, Vec2{dot(u,v)/len(u),len(cross(u,v))/len(u)}};
	}
    double ax = p[1].x - p[0].x, az = p[1].z - p[0].z, bx = p[2].x - p[0].x, bz = p[2].z - p[0].z;
    double det = ax * bz - bx * az;
    t.area = std::abs(det) / 2;
    t.f[1] = bz / det, t.f[2] = -az / det, t.w[1] = -bx / det, t.w[2] = ax / det;
    t.f[0] = -t.f[1] - t.f[2], t.w[0] = -t.w[1] - t.w[2];
    t.warp = warp * t.area, t.weft = weft * t.area, t.shear = f.shear * t.area;
    for (int v : t.v) mass_[size_t(v)] += t.area * f.mass / 3, tris_.push_back(uint32_t(v));
    cut.push_back(p);
    int me = int(tri_.size());
    for (int k = 0; k < 3; ++k) {
      int a = t.v[k], b = t.v[(k + 1) % 3];
      auto key = std::minmax(a, b);
      auto it = open.find(key);
      if (it == open.end()) {
        open[key] = {me, (k + 2) % 3};
        continue;
      }
      // Both pieces laid flat about their edge: the bend is the sum of the
      // four corners, weighed so that it is nothing for a flat piece.
      const Tri& o = tri_[size_t(it->second.first)];
      const auto& q = cut[size_t(it->second.first - base)];
      int j = it->second.second;
      Vec2 e0 = p[size_t(k)], e1 = p[size_t((k + 1) % 3)], here = p[size_t((k + 2) % 3)];
      Vec2 oa = q[size_t((j + 1) % 3)], ob = q[size_t((j + 2) % 3)], there = q[size_t(j)];
      if (o.v[(j + 1) % 3] != a) std::swap(oa, ob);
      auto split = [](Vec2 a2, Vec2 b2, Vec2 c2, double& along, double& high) {
        double ex = b2.x - a2.x, ez = b2.z - a2.z, l2 = ex * ex + ez * ez;
        along = ((c2.x - a2.x) * ex + (c2.z - a2.z) * ez) / l2;
        high = std::abs((c2.x - a2.x) * ez - (c2.z - a2.z) * ex) / std::sqrt(l2);
      };
      double s0, h0, s1, h1;
      split(e0, e1, here, s0, h0);
      split(oa, ob, there, s1, h1);
      double ex = e1.x - e0.x, ez = e1.z - e0.z, l2 = ex * ex + ez * ez;
      double along = ex * ex / l2;  // the edge runs across the piece: warp bends over it
      Hinge h;
      h.v[0] = a, h.v[1] = b, h.v[2] = t.v[(k + 2) % 3], h.v[3] = o.v[j];
      h.w[2] = 1 / h0, h.w[3] = 1 / h1;
      h.w[0] = -(1 - s0) / h0 - (1 - s1) / h1, h.w[1] = -s0 / h0 - s1 / h1;
      double k0 = f.bend_warp * along * along + f.bend_weft * (1 - along) * (1 - along);
      h.k = k0 * 3 * std::sqrt(l2) / (h0 + h1), h.creak = kCreak * 3 * std::sqrt(l2) / (h0 + h1);
		// Only wool has a calibrated fold response; other fabrics keep pure bending.
		h.cut = h.rest = f.id == "wool" ? std::hypot((s0 - s1) * std::sqrt(l2), h0 + h1) : 0;
      hinge_.push_back(h);
      open.erase(it);
    }
    tri_.push_back(t);
  };
	if (faces) {
		neighbors_.resize(x_.size());
		for (size_t i = 0; i < faces->size(); i += 3) {
			const auto* v = faces->data()+i;
			add(0, int(v[0]), 0, int(v[1]), 0, int(v[2]));
			for (int k = 0; k < 3; ++k) {
				int a = first+int(v[k]), b = first+int(v[(k+1)%3]);
				neighbors_[a].push_back(b);
				neighbors_[b].push_back(a);
				limits_.push_back({a,b,len(x_[a]-x_[b])*1.08+.00025});
			}
		}
		ready_ = false;
		return first;
	}
  for (int r = 0; r + 1 < rows; ++r)
    for (int c = 0; c + (closed ? 0 : 1) < cols; ++c)
      if ((r + c) & 1)
        add(r, c, r + 1, c, r, c + 1), add(r, c + 1, r + 1, c, r + 1, c + 1);
      else
        add(r, c, r + 1, c, r + 1, c + 1), add(r, c, r + 1, c + 1, r, c + 1);
  Sheet s{first, rows, cols, std::max(2, (rows - 1) / 2 + 1), std::max(2, (cols - 1) / 2 + 1), closed, base, int(tri_.size()), 0, period, {}, {}};
	if (period) {
		for (int r = 0; r < rows; ++r) {
			for (int c = 0; c < cols; ++c) {
				const Vec2 cut_at = flat(r,c);
				const double warp = r ? std::abs(cut_at.z - flat(r-1,c).z) : 0;
				for (double length : {warp, cut_at.x}) {
					const double limit = length * 1.06 + .0004;
					s.limits.push_back(limit * limit);
				}
			}
		}
	}
  if (closed) s.over = std::max(4, cols / 2);
  s.wide = s.over + (closed ? 2 : 1);
  sheet_.push_back(s);
  ready_ = false;
  return first;
}

void Cloth::hold(int point) {
  held_[size_t(point)] = int(holds_.size());
  holds_.push_back(point);
  ready_ = false;
}

// Whether two points are so close on the cut piece that its bending keeps
// them apart.
bool Cloth::beside(int a, int b) const {
	if (size_t(a) < neighbors_.size() && !neighbors_[a].empty()) {
		const auto& near = neighbors_[a];
		return std::find(near.begin(), near.end(), b) != near.end();
	}
  for (const Sheet& s : sheet_) {
    int i = a - s.first, j = b - s.first, n = s.rows * s.cols;
    if (i < 0 || i >= n) continue;
    if (j < 0 || j >= n) return false;
    int dr = std::abs(i / s.cols - j / s.cols), dc = std::abs(i % s.cols - j % s.cols);
    if (s.closed) dc = std::min(dc, s.cols - dc);
    return dr <= 2 && dc <= 2;
  }
  return false;
}

void Cloth::finish() {
  size_t n = x_.size();
  auto gather = [&](const auto& all, auto width, std::vector<int>& from, std::vector<Ref>& of) {
    from.assign(n + 1, 0);
    for (const auto& e : all)
      for (int k = 0; k < width; ++k) ++from[size_t(e.v[k]) + 1];
    for (size_t i = 0; i < n; ++i) from[i + 1] += from[i];
    of.resize(size_t(from[n]));
    std::vector<int> next(from.begin(), from.end() - 1);
    for (size_t e = 0; e < all.size(); ++e)
      for (int k = 0; k < width; ++k) of[size_t(next[size_t(all[e].v[k])]++)] = {int(e), k};
  };
  gather(tri_, 3, tri_from_, tri_of_);
  gather(hinge_, 4, hinge_from_, hinge_of_);
  // From the held points outwards, so that one time round carries a pull all
  // the way down.
  std::vector<int> far(n, -1);
  order_.clear();
  for (int p : holds_) far[size_t(p)] = 0, order_.push_back(p);
  for (size_t seed = 0, i = 0; seed <= n; ++seed) {
    for (; i < order_.size(); ++i) {
      int p = order_[i];
      for (int r = tri_from_[size_t(p)]; r < tri_from_[size_t(p) + 1]; ++r)
        for (int q : tri_[size_t(tri_of_[size_t(r)].at)].v)
          if (far[size_t(q)] < 0) far[size_t(q)] = 1, order_.push_back(q);
    }
    if (seed < n && far[seed] < 0) far[seed] = 0, order_.push_back(int(seed));
  }
  order_.erase(std::remove_if(order_.begin(), order_.end(), [&](int p) { return held_[size_t(p)] >= 0; }), order_.end());
  double sum = 0;
  for (const Tri& t : tri_) sum += std::sqrt(t.area * 2);
  edge_ = tri_.empty() ? 1 : sum / double(tri_.size());
  strung_.assign(n, {});
  few_.assign(tri_.size(), {});
  for (Sheet& s : sheet_) {
    int D = s.down, O = s.over;
    auto row_of = [&](int i) { return i * (s.rows - 1) / (D - 1); };
    auto col_of = [&](int i) { return s.closed ? i * s.cols / O : i * (s.cols - 1) / (O - 1); };
    // Round a closed sheet they are counted to both sides by turns, so that
    // neighbours have near numbers.
    auto turn = [&](int b) { return !s.closed || !b ? b : b * 2 <= O ? b * 2 - 1 : (O - b) * 2; };
    s.mass.assign(size_t(D * O) * size_t(s.wide + 1), 0);
    for (int r = 0; r < s.rows; ++r)
      for (int c = 0; c < s.cols; ++c) {
        size_t i = size_t(s.first + r * s.cols + c);
        if (held_[i] >= 0) continue;
        int a = 0, b = 0;
        while (a + 2 < D && row_of(a + 1) <= r) ++a;
        while (b + (s.closed ? 1 : 2) < O && col_of(b + 1) <= c) ++b;
        double u = double(r - row_of(a)) / (row_of(a + 1) - row_of(a)), w = double(c - col_of(b)) / (col_of(b + 1) - col_of(b));
        const int b0 = turn(b), b1 = turn((b + 1) % O);
        strung_[i] = {{a * O + b0, a * O + b1, (a + 1) * O + b0, (a + 1) * O + b1}, {(1 - u) * (1 - w), (1 - u) * w, u * (1 - w), u * w}};
        for (int j = 0; j < 4; ++j)
          for (int k = 0; k < 4; ++k)
            if (int c = strung_[i].to[j], d = strung_[i].to[k]; d <= c) s.mass[size_t(c * (s.wide + 1) + d - c + s.wide)] += mass_[i] * strung_[i].by[j] * strung_[i].by[k];
      }
    // A triangle lies within one square of the few, as they sit on its rows.
    for (int t = s.tri_from; t < s.tri_to; ++t) {
      Few& f = few_[size_t(t)];
      int m = 0;
      for (int k = 0; k < 3; ++k) {
        const Strung& g = strung_[size_t(tri_[size_t(t)].v[k])];
        for (int j = 0; j < 4; ++j) {
          if (!(g.by[j] > 0)) continue;
          int q = 0;
          while (q < m && f.to[q] != g.to[j]) ++q;
          if (q == 4) continue;
          if (q == m) f.to[m] = g.to[j], f.w[m] = f.f[m] = f.p[m] = 0, ++m;
          f.w[q] += tri_[size_t(t)].w[k] * g.by[j], f.f[q] += tri_[size_t(t)].f[k] * g.by[j], f.p[q] += g.by[j] / 3;
        }
      }
      for (; m < 4; ++m) f.to[m] = -1, f.w[m] = f.f[m] = f.p[m] = 0;
    }
  }
  ready_ = true;
}

void Cloth::swing(const Sheet& s, double ih, const std::vector<V3>& aim, const std::vector<V3>& old, double at) {
  // The lower half of the matrix, `wide` numbers before each on the diagonal:
  // the place of row i, column j is i * line + j, and going down one row at the
  // same column is `line` further. Two spare places a row take what the blocks
  // on the diagonal have above it.
  const int N = s.down * s.over, n = N * 3, wide = s.wide * 3 + 2, line = wide + 2;
  std::vector<double>&A = matrix_, &b = pull_;
  A.assign(size_t(n + 1) * size_t(line + 1), 0), b.assign(size_t(n), 0);
  double* const M = A.data();
  auto block = [&](int c, int d, const Sym& m, double k) {
    double* r = M + (c * 3 * line + d * 3);
    r[0] += m.xx * k, r[1] += m.xy * k, r[2] += m.xz * k;
    r += line;
    r[0] += m.xy * k, r[1] += m.yy * k, r[2] += m.yz * k;
    r += line;
    r[0] += m.xz * k, r[1] += m.yz * k, r[2] += m.zz * k;
  };
  auto give = [&](const Strung& g, V3 r) {
    for (int j = 0; j < 4; ++j) {
      double* q = &b[size_t(g.to[j] * 3)];
      q[0] += r.x * g.by[j], q[1] += r.y * g.by[j], q[2] += r.z * g.by[j];
    }
  };
  for (int c = 0; c < N; ++c)
    for (int d = std::max(0, c - s.wide); d <= c; ++d) {
      const double m = s.mass[size_t(c * (s.wide + 1) + d - c + s.wide)] * ih * ih;
      for (int k = 0; k < 3; ++k) M[(c * 3 + k) * line + d * 3 + k] += m;
    }
  for (int i = s.first; i < s.first + s.rows * s.cols; ++i) give(strung_[size_t(i)], (aim[size_t(i)] - x_[size_t(i)]) * (mass_[size_t(i)] * ih * ih));
  for (int e = s.tri_from; e < s.tri_to; ++e) {
    const Tri& t = tri_[size_t(e)];
    const Few& f = few_[size_t(e)];
    V3 W{0, 0, 0}, F{0, 0, 0}, gone{0, 0, 0};
    for (int k = 0; k < 3; ++k) {
      size_t v = size_t(t.v[k]);
      W = W + x_[v] * t.w[k], F = F + x_[v] * t.f[k], gone = gone + x_[v] - old[v];
    }
    double dw, df, k = drag_[size_t(e)];
    pull((dot(W, W) - 1) * .5, dw), pull((dot(F, F) - 1) * .5, df);
    double sh = t.shear * dot(W, F);
    V3 q = across_[size_t(e)], air = pressure_[size_t(e)] * 3 - q * (k * dot(gone, q) * ih);
    V3 rw = W * (t.warp * dw) + F * sh, rf = F * (t.weft * df) + W * sh;
    Sym ww, ff, wind;
    ww.add(W, t.warp), ww.add(F, t.shear), ww.add(t.warp * std::max(dw, 0.));
    ff.add(F, t.weft), ff.add(W, t.shear), ff.add(t.weft * std::max(df, 0.));
    wind.add(q, 3 * k * ih);
    for (int c = 0; c < 4; ++c) {
      if (f.to[c] < 0) continue;
      double* g = &b[size_t(f.to[c] * 3)];
      V3 r = air * f.p[c] - rw * f.w[c] - rf * f.f[c];
      g[0] += r.x, g[1] += r.y, g[2] += r.z;
      for (int d = 0; d < 4; ++d) {
        if (f.to[d] < 0 || f.to[d] > f.to[c]) continue;
        block(f.to[c], f.to[d], ww, f.w[c] * f.w[d]);
        block(f.to[c], f.to[d], ff, f.f[c] * f.f[d]);
        block(f.to[c], f.to[d], wind, f.p[c] * f.p[d]);
        // Shear ties the two directions: F W' one way and W F' the other.
        double* a = M + (f.to[c] * 3 * line + f.to[d] * 3);
        double x = t.shear * f.w[c] * f.f[d], y = t.shear * f.f[c] * f.w[d];
        double Fs[3] = {F.x, F.y, F.z}, Ws[3] = {W.x, W.y, W.z};
        for (int i = 0; i < 3; ++i)
          for (int j = 0; j < 3; ++j) a[i * line + j] += x * Fs[i] * Ws[j] + y * Ws[i] * Fs[j];
      }
    }
  }
  for (const Touch& t : touch_) {
    if (t.body < 0 || t.point < s.first || t.point >= s.first + s.rows * s.cols) continue;
    double deep = t.keep - dot(x_[size_t(t.point)] - (t.was + (t.on - t.was) * at), t.n);
    if (deep <= 0) continue;
    const Strung& g = strung_[size_t(t.point)];
    give(g, t.n * (kBarrier * deep));
    Sym m;
    m.add(t.n, kBarrier);
    for (int c = 0; c < 4; ++c)
      for (int d = 0; d < 4; ++d)
        if (g.to[d] <= g.to[c]) block(g.to[c], g.to[d], m, g.by[c] * g.by[d]);
  }
  // Those with nothing strung to them stay.
  for (int c = 0; c < N; ++c)
    if (!(s.mass[size_t(c * (s.wide + 1) + s.wide)] > 0))
      for (int k = 0; k < 3; ++k) M[(c * 3 + k) * (line + 1)] = 1;
  auto along = [](const double* p, const double* q, int count) {
    double a0 = 0, a1 = 0, a2 = 0, a3 = 0;
    int k = 0;
    for (; k + 4 <= count; k += 4) a0 += p[k] * q[k], a1 += p[k + 1] * q[k + 1], a2 += p[k + 2] * q[k + 2], a3 += p[k + 3] * q[k + 3];
    for (; k < count; ++k) a0 += p[k] * q[k];
    return a0 + a1 + a2 + a3;
  };
  for (int i = 0; i < n; ++i) {
    const int lo = std::max(0, i - wide);
    double* Ai = M + i * line;
    for (int j = lo; j < i; ++j) {
      const double* Aj = M + j * line;
      Ai[j] = (Ai[j] - along(Ai + lo, Aj + lo, j - lo)) * Aj[j];
    }
    const double left = Ai[i] - along(Ai + lo, Ai + lo, i - lo);
    if (!(left > 0)) return;
    Ai[i] = 1 / std::sqrt(left);
    b[size_t(i)] = (b[size_t(i)] - along(Ai + lo, &b[size_t(lo)], i - lo)) * Ai[i];
  }
  for (int i = n - 1; i >= 0; --i) {
    const double* Ai = M + i * line;
    const double v = b[size_t(i)] *= Ai[i];
    for (int k = std::max(0, i - wide); k < i; ++k) b[size_t(k)] -= Ai[k] * v;
  }
  const size_t first = size_t(s.first), count = size_t(s.rows * s.cols);
  way_.resize(count);
  double far = 0;
  for (size_t i = 0; i < count; ++i) {
    const Strung& g = strung_[first + i];
    V3 d{0, 0, 0};
    for (int j = 0; j < 4; ++j) {
      const double* q = &b[size_t(g.to[j] * 3)];
      d = d + V3{q[0], q[1], q[2]} * g.by[j];
    }
    way_[i] = d;
    far = std::max(far, dot(d, d));
  }
  // The forces are straight lines only near by: no farther than the threads
  // are apart, and less when that would cost more than it saves.
  double share = std::min(1., edge_ / std::sqrt(std::max(far, 1e-30)));
  const double before = cost(s, ih, aim, old, at);
  for (size_t i = 0; i < count; ++i) x_[first + i] = x_[first + i] + way_[i] * share;
  for (int k = 0; k < 4 && cost(s, ih, aim, old, at) > before; ++k) {
    const double less = k < 3 ? share * .6 : share;
    for (size_t i = 0; i < count; ++i) x_[first + i] = x_[first + i] - way_[i] * less;
    share -= less;
  }
}

// What a sheet has in it: threads pulled, points off their course, the push of
// the air and what it presses against.
double Cloth::cost(const Sheet& s, double ih, const std::vector<V3>& aim, const std::vector<V3>& old, double at) const {
  double sum = 0;
  auto stored = [](double e) {
    const double p = (e + std::sqrt(e * e + kSoft * kSoft) - kSoft) * .5;
    return .5 * (kSlack * e * e + (1 - kSlack) * p * p);
  };
  for (size_t i = size_t(s.first), end = i + size_t(s.rows * s.cols); i < end; ++i) {
    if (held_[i] >= 0) continue;
    const V3 d = x_[i] - aim[i];
    sum += .5 * mass_[i] * ih * ih * dot(d, d);
  }
  for (int e = s.tri_from; e < s.tri_to; ++e) {
    const Tri& t = tri_[size_t(e)];
    const V3 a = x_[size_t(t.v[0])], b = x_[size_t(t.v[1])], c = x_[size_t(t.v[2])];
    const V3 W = a * t.w[0] + b * t.w[1] + c * t.w[2], F = a * t.f[0] + b * t.f[1] + c * t.f[2];
    const double sh = dot(W, F);
    sum += t.warp * stored((dot(W, W) - 1) * .5) + t.weft * stored((dot(F, F) - 1) * .5) + .5 * t.shear * sh * sh;
    const V3 q = across_[size_t(e)];
    const double ga = dot(a - old[size_t(t.v[0])], q), gb = dot(b - old[size_t(t.v[1])], q), gc = dot(c - old[size_t(t.v[2])], q);
    sum += .5 * drag_[size_t(e)] * ih * (ga * ga + gb * gb + gc * gc) - dot(pressure_[size_t(e)], q) * (ga + gb + gc);
  }
  for (const Touch& t : touch_) {
    if (t.body < 0 || t.point < s.first || t.point >= s.first + s.rows * s.cols) continue;
    const double deep = t.keep - dot(x_[size_t(t.point)] - (t.was + (t.on - t.was) * at), t.n);
    if (deep > 0) sum += .5 * kBarrier * deep * deep;
  }
  return sum;
}

void Cloth::place(const std::function<V3(V3)>& to) {
  for (V3& p : x_) p = to(p);
  go({0, 0, 0});
}

void Cloth::entrain(const V3* flow, double rate, double limit) {
	if (!flow || !(rate >= 0 && rate <= 1 && limit > 0))
		throw Error("invalid carrier velocity");
	for (size_t i = 0; i < v_.size(); ++i) {
		V3 relative = v_[i]-flow[i];
		v_[i] = flow[i]+relative*std::min(1-rate,limit/std::max(1e-12,len(relative)));
	}
}

void Cloth::go(V3 v) {
  for (V3& u : v_) u = v;
}

void Cloth::carry(const std::function<V3(V3)>& to, const std::function<V3(V3)>& turn) {
  for (V3& p : x_) p = to(p);
  for (V3& u : v_) u = turn(u);
}

std::vector<Cloth::Grid> Cloth::grids() const {
  std::vector<Grid> out;
  for (const Sheet& s : sheet_) out.push_back({s.first, s.rows, s.cols, s.closed});
  return out;
}

double Cloth::stretch(double share) const {
  std::vector<double> all;
  for (const Tri& t : tri_) {
    V3 w{0, 0, 0}, f{0, 0, 0};
    for (int k = 0; k < 3; ++k) w = w + x_[size_t(t.v[k])] * t.w[k], f = f + x_[size_t(t.v[k])] * t.f[k];
    all.push_back(std::max(len(w), len(f)) - 1);
  }
  if (all.empty()) return 0;
  size_t k = std::min(all.size() - 1, size_t(share * double(all.size())));
  std::nth_element(all.begin(), all.begin() + long(k), all.end());
  return all[k];
}

// What each point may run into before the next look.
void Cloth::seek(const Shell& shell, double reach, double dt) {
  // Outward normals of the shell at its corners.
  out_.assign(shell.was.size(), {0, 0, 0});
  for (size_t t = 0; t + 2 < shell.tris.size(); t += 3) {
    const uint32_t* v = &shell.tris[t];
    V3 f = cross(shell.now[v[1]] - shell.now[v[0]], shell.now[v[2]] - shell.now[v[0]]);
    for (int k = 0; k < 3; ++k) out_[v[k]] = out_[v[k]] + f;
  }
  size_t n = x_.size();
  touch_.clear();
  auto boxed = [](V3 a, V3 b, V3 c, double r, V3& lo, V3& hi) {
    lo = {std::min({a.x, b.x, c.x}) - r, std::min({a.y, b.y, c.y}) - r, std::min({a.z, b.z, c.z}) - r};
    hi = {std::max({a.x, b.x, c.x}) + r, std::max({a.y, b.y, c.y}) + r, std::max({a.z, b.z, c.z}) + r};
  };
  V3 lo{1e30, 1e30, 1e30}, hi{-1e30, -1e30, -1e30};
  for (V3 p : x_)
    lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)}, hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
  double cell = std::max(edge_ * 1.5, reach);
  Cells skin(int(shell.tris.size() / 3), cell, [&](int t, V3& a, V3& b) {
    const uint32_t* v = &shell.tris[size_t(t) * 3];
    boxed(shell.was[v[0]], shell.was[v[1]], shell.was[v[2]], reach, a, b);
    return a.x < hi.x && b.x > lo.x && a.y < hi.y && b.y > lo.y && a.z < hi.z && b.z > lo.z;
  });
  // Points of the same or another sheet stand apart by the distance
  // between threads: near enough for folds as fine as the sheet can make, and
  // too near for one sheet to slip through another.
  double fast = 0;
  for (size_t i = 0; i < n; ++i) fast = std::max(fast, len(v_[i] - mean_));
  double apart = sweep_gap > 0 ? std::min(edge_,3*sweep_gap) : std::min(edge_, kApart), close = apart + std::min(fast * dt, apart * .5);
  Cells own(int(n), close, [&](int i, V3& a, V3& b) {
    a = b = x_[size_t(i)];
    return true;
  });
  for (size_t i = 0; i < n; ++i) {
    V3 p = x_[i];
    if (held_[i] < 0) {
      double best = reach, w[3], on[3] = {0, 0, 0};
      Touch t;
      t.point = int(i), t.keep = off_[i];
      skin.near(p, [&](int j) {
        if (!arms_[i] && !shell.limb.empty() && shell.limb[size_t(j)]) return;
        const uint32_t* v = &shell.tris[size_t(j) * 3];
        V3 a = shell.was[v[0]], b = shell.was[v[1]], c = shell.was[v[2]];
        nearest_on(p, a, b, c, w);
        double d = len(p - (a * w[0] + b * w[1] + c * w[2]));
        if (d < best) best = d, t.body = j, std::copy(w, w + 3, on);
      });
      if (t.body >= 0) {
        const uint32_t* v = &shell.tris[size_t(t.body) * 3];
        t.on = shell.now[v[0]] * on[0] + shell.now[v[1]] * on[1] + shell.now[v[2]] * on[2];
        t.was = shell.was[v[0]] * on[0] + shell.was[v[1]] * on[1] + shell.was[v[2]] * on[2];
        V3 m = out_[v[0]] * on[0] + out_[v[1]] * on[1] + out_[v[2]] * on[2], d = p - t.was;
        double l = len(d);
        // Beside a corner the way out is straight away from it.
        t.n = l > 1e-3 && dot(d, m) > 0 ? d * (1 / l) : unit(m);
        if (t.body >= shell.seat) t.press = kSat;
        touch_.push_back(t);
      }
    }
    int at[3] = {int(std::floor(p.x / close)), int(std::floor(p.y / close)), int(std::floor(p.z / close))};
    size_t seen[27];
    int many = 0;
    for (int c = 0; c < 27; ++c) {
      size_t k = own.key(at[0] + c % 3 - 1, at[1] + c / 3 % 3 - 1, at[2] + c / 9 - 1);
      if (std::find(seen, seen + many, k) != seen + many) continue;
      seen[many++] = k;
      for (int e = own.from[k]; e < own.from[k + 1]; ++e) {
        size_t j = size_t(own.what[size_t(e)]);
        if (j <= i || (held_[i] >= 0 && held_[j] >= 0)) continue;
        V3 d = p - x_[j];
        if (dot(d, d) > close * close || beside(int(i), int(j))) continue;
        Touch t;
        t.point = int(i), t.other = int(j), t.keep = apart;
        touch_.push_back(t);
      }
    }
  }
  touch_from_.assign(n + 1, 0);
  for (const Touch& t : touch_) {
    ++touch_from_[size_t(t.point) + 1];
    if (t.other >= 0) ++touch_from_[size_t(t.other) + 1];
  }
  for (size_t i = 0; i < n; ++i) touch_from_[i + 1] += touch_from_[i];
  touch_of_.resize(size_t(touch_from_[n]));
  std::vector<int> next(touch_from_.begin(), touch_from_.end() - 1);
  for (size_t e = 0; e < touch_.size(); ++e) {
    touch_of_[size_t(next[size_t(touch_[e].point)]++)] = int(e);
    if (touch_[e].other >= 0) touch_of_[size_t(next[size_t(touch_[e].other)]++)] = int(e);
  }
}

// Carry the average motion of each folded band into its two neighbours.
// Work in displacements so a translation cannot flatten a return fold.
void Cloth::carry_folds(const Sheet& s, const std::vector<V3>& old) {
	const int folds = s.cols / s.period;
	std::vector<V3> mean(folds), guide(folds);
	for (int row = 0; row < s.rows; ++row) {
		const int start = s.first + row*s.cols;
		std::fill(mean.begin(), mean.end(), V3{});
		for (int c = 0; c < s.cols; ++c) {
			const int i = start+c, j = c/s.period;
			mean[j] = mean[j] + (x_[i]-old[i])*(1./s.period);
		}
		for (int j = 0; j < folds; ++j)
			guide[j] = mean[j]*.8 + (mean[(j+1)%folds]+mean[(j+folds-1)%folds])*.1;
		for (int c = 0; c < s.cols; ++c) {
			const int i = start+c, j = c/s.period;
			if (held_[i] >= 0) continue;
			const double t = double(c%s.period)/s.period;
			const V3 d = guide[j]*(1-t)+guide[(j+1)%folds]*t;
			x_[i] = x_[i]*.8+(old[i]+d)*.2;
		}
	}
	// Unilateral guards: do not push a compressed pleat open or move a pin.
	const auto guard = [&](int i, int j, double limit) {
		const V3 delta = x_[j]-x_[i];
		const double l2 = dot(delta,delta);
		if (l2 <= limit*1.0008) return;
		const double a = held_[i] < 0 ? 1/mass_[i] : 0;
		const double b = held_[j] < 0 ? 1/mass_[j] : 0;
		if (a+b == 0) return;
		const V3 fix = delta*((1-std::sqrt(limit/l2))/(a+b));
		x_[i] = x_[i]+fix*a;
		x_[j] = x_[j]-fix*b;
	};
	for (int k = 0; k < s.rows*s.cols; ++k) {
		const int i = s.first+k;
		if (k >= s.cols) guard(i,i-s.cols,s.limits[2*k]);
		guard(i,i+1-((k+1)%s.cols == 0 ? s.cols : 0),s.limits[2*k+1]);
	}
}

void Cloth::step(double dt, const std::vector<V3>& held, const Shell& shell, const std::function<V3(V3)>& air) {
	sweep_contacts = 0;
  if (!ready_) finish();
  size_t n = x_.size();
	// A deep fold takes a temporary set. Recover the flat cut when released.
	const double memory = -std::expm1(-1.2 * dt);
	for (Hinge& fold : hinge_) {
		if (!fold.cut) continue;
		const double gap = len(x_[size_t(fold.v[2])] - x_[size_t(fold.v[3])]);
		const double target = gap < .86 * fold.cut ? std::max(.45 * fold.cut, 1.04 * gap) : fold.cut;
		fold.rest += memory * (target - fold.rest);
	}
  const double h = dt / parts, ih = 1 / h, ih2 = ih * ih;
  const V3 g{0, -9.81, 0};
  std::vector<V3> from(holds_.size()), old(n), aim(n);
  for (size_t k = 0; k < holds_.size(); ++k) from[k] = x_[size_t(holds_[k])];
  std::vector<V3> flow(tri_.size());
  for (size_t t = 0; t < tri_.size(); ++t) {
    const int* v = tri_[t].v;
    flow[t] = air((x_[size_t(v[0])] + x_[size_t(v[1])] + x_[size_t(v[2])]) * (1. / 3));
  }
  mean_ = {0, 0, 0};
  for (V3 v : v_) mean_ = mean_ + v * (1. / double(n));
  seek(shell, clamp(edge_, .03, .08), dt);

  pressure_.resize(tri_.size()), across_.resize(tri_.size()), drag_.resize(tri_.size()), bent_.resize(hinge_.size());
  for (int part = 0; part < parts; ++part) {
    double at = double(part + 1) / parts;
    old = x_;
    for (size_t e = 0; e < hinge_.size(); ++e) {
      const Hinge& t = hinge_[e];
      bent_[e] = x_[size_t(t.v[0])] * t.w[0] + x_[size_t(t.v[1])] * t.w[1] + x_[size_t(t.v[2])] * t.w[2] + x_[size_t(t.v[3])] * t.w[3];
    }
    // The air meets each piece by how it faces it.
    for (size_t t = 0; t < tri_.size(); ++t) {
      const int* v = tri_[t].v;
      V3 c = cross(x_[size_t(v[1])] - x_[size_t(v[0])], x_[size_t(v[2])] - x_[size_t(v[0])]);
      double l = len(c);
      V3 m = l > 0 ? c * (1 / l) : V3{0, 1, 0};
      V3 mean = (v_[size_t(v[0])] + v_[size_t(v[1])] + v_[size_t(v[2])]) * (1. / 3);
      double w = dot(flow[t], m);
      across_[t] = m;
      drag_[t] = .5 * kAir * kDrag * l / 2 * std::abs(w - dot(mean, m)) / 3;  // N s/m to each corner
      pressure_[t] = m * (drag_[t] * w);
    }
    for (size_t i = 0; i < n; ++i) {
      if (held_[i] >= 0) {
        size_t k = size_t(held_[i]);
        x_[i] = from[k] + (held[k] - from[k]) * at;
        continue;
      }
      aim[i] = x_[i] + v_[i] * h + g * (h * h);
      x_[i] = x_[i] + v_[i] * h;
    }
		for (const Sheet& s : sheet_) {
			swing(s, ih, aim, old, at);
			if (s.period) carry_folds(s, old);
		}
    // The threads of each piece and the bend at each side, kept up to date as
    // the points move.
    thread_.resize(tri_.size() * 2), bend_.resize(hinge_.size());
    for (size_t e = 0; e < tri_.size(); ++e) {
      const Tri& t = tri_[e];
      const V3 a = x_[size_t(t.v[0])], b = x_[size_t(t.v[1])], c = x_[size_t(t.v[2])];
      thread_[e * 2] = a * t.w[0] + b * t.w[1] + c * t.w[2], thread_[e * 2 + 1] = a * t.f[0] + b * t.f[1] + c * t.f[2];
    }
    for (size_t e = 0; e < hinge_.size(); ++e) {
      const Hinge& t = hinge_[e];
      bend_[e] = x_[size_t(t.v[0])] * t.w[0] + x_[size_t(t.v[1])] * t.w[1] + x_[size_t(t.v[2])] * t.w[2] + x_[size_t(t.v[3])] * t.w[3];
    }
    for (int sweep = 0; sweep < sweeps; ++sweep)
      for (size_t o = 0; o < order_.size(); ++o) {
        size_t i = size_t(order_[sweep & 1 ? order_.size() - 1 - o : o]);
        V3 p = x_[i];
        double m = mass_[i] * ih2;
        V3 r = (aim[i] - p) * m;
        Sym H;
        H.add(m);
        for (int e = tri_from_[i]; e < tri_from_[i + 1]; ++e) {
          const Ref ref = tri_of_[size_t(e)];
          const Tri& t = tri_[size_t(ref.at)];
          const V3 W = thread_[size_t(ref.at) * 2], F = thread_[size_t(ref.at) * 2 + 1];
          double bw = t.w[ref.corner], bf = t.f[ref.corner], d;
          pull((dot(W, W) - 1) * .5, d);
          r = r - W * (t.warp * d * bw);
          H.add(W, t.warp * bw * bw);
          if (d > 0) H.add(t.warp * d * bw * bw);
          pull((dot(F, F) - 1) * .5, d);
          r = r - F * (t.weft * d * bf);
          H.add(F, t.weft * bf * bf);
          if (d > 0) H.add(t.weft * d * bf * bf);
          V3 s = F * bw + W * bf;
          r = r - s * (t.shear * dot(W, F));
          H.add(s, t.shear);
          V3 q = across_[size_t(ref.at)];
          double k = drag_[size_t(ref.at)];
          r = r + pressure_[size_t(ref.at)] - q * (k * dot(p - old[i], q) * ih);
          H.add(q, k * ih);
        }
        for (int e = hinge_from_[i]; e < hinge_from_[i + 1]; ++e) {
          const Ref ref = hinge_of_[size_t(e)];
          const Hinge& t = hinge_[size_t(ref.at)];
          const V3 b = bend_[size_t(ref.at)];
          double w = t.w[ref.corner], c = t.creak * ih;
          r = r - (b * (t.k + c) - bent_[size_t(ref.at)] * c) * w;
          H.add((t.k + c) * w * w);
			// Resist compression only; the threads already limit extension.
			if (ref.corner >= 2 && t.rest > 0) {
				const V3 delta = p - x_[size_t(t.v[5 - ref.corner])];
				const double d2 = dot(delta, delta);
				if (d2 < t.rest * t.rest && d2 > 1e-12) {
					const double distance = std::sqrt(d2);
					const V3 axis = delta * (1 / distance);
					const double stiffness = t.k * t.w[2] * t.w[3];
					r = r + axis * (stiffness * (t.rest - distance));
					H.add(axis, stiffness);
				}
			}
        }
        for (int e = touch_from_[i]; e < touch_from_[i + 1]; ++e) {
          const Touch& t = touch_[size_t(touch_of_[size_t(e)])];
          V3 q, moved;
          double deep, hard = t.body >= 0 ? kBarrier : kPly;
          if (t.body >= 0) {
            q = t.n, moved = (t.on - t.was) * (1. / parts);
            deep = t.keep - dot(p - (t.was + (t.on - t.was) * at), q);
          } else {
            size_t j = size_t(t.point) == i ? size_t(t.other) : size_t(t.point);
            V3 away = p - x_[j];
            double l = len(away);
            q = away * (1 / std::max(l, 1e-6)), deep = t.keep - l, moved = x_[j] - old[j];
          }
          const double press = deep > -kSkin ? t.press : 0;
          if (deep <= 0 && press <= 0) continue;
          deep = std::max(deep, 0.);
          V3 slip = p - old[i] - moved;
          double back = dot(slip, q), give = back > 0 && deep > 0 ? hard * .5 : 0;  // it does not spring back
          r = r + q * (hard * deep - give * back);
          if (deep > 0) H.add(q, hard + give);
          slip = slip - q * back;
          double s = len(slip), k = rub_[i] * (hard * deep + press) / std::max(s, kStick * h);
          r = r - slip * k;
          H.add(k);
          H.add(q, -k);
        }
        V3 d = H.solve(r);
        double l = len(d), most = edge_ * .5;
        if (l > most) d = d * (most / l);
        x_[i] = p + d;
        for (int e = tri_from_[i]; e < tri_from_[i + 1]; ++e) {
          const Ref ref = tri_of_[size_t(e)];
          const Tri& t = tri_[size_t(ref.at)];
          V3 *W = &thread_[size_t(ref.at) * 2], *F = W + 1;
          *W = *W + d * t.w[ref.corner], *F = *F + d * t.f[ref.corner];
        }
        for (int e = hinge_from_[i]; e < hinge_from_[i + 1]; ++e) {
          const Ref ref = hinge_of_[size_t(e)];
          bend_[size_t(ref.at)] = bend_[size_t(ref.at)] + d * hinge_[size_t(ref.at)].w[ref.corner];
        }
      }
		if (sweep_gap > 0) {
			// Limit extension before tracing the corrected trajectories.
			for (int pass = 0; pass < 6; ++pass) {
				for (auto [a,b,limit] : limits_) {
					V3 d = x_[a]-x_[b];
					double r = dot(d,d);
					if (r <= limit*limit)
						continue;
					double wa = held_[a] < 0 ? 1 : 0, wb = held_[b] < 0 ? 1 : 0;
					if (wa+wb == 0)
						continue;
					d = d*((1-limit/std::sqrt(r))/(wa+wb));
					x_[a] = x_[a]-d*wa;
					x_[b] = x_[b]+d*wb;
				}
				for (const auto& t : touch_) {
					if (t.body < 0)
						continue;
					V3& q = x_[t.point];
					double depth = t.keep-dot(q-(t.was+(t.on-t.was)*at),t.n);
					if (depth > 0)
						q = q+t.n*std::min(.001,depth);
				}
			}
			sweep(old, shell, part);
		}
    for (size_t i = 0; i < n; ++i) {
      v_[i] = (x_[i] - old[i]) * ih;
    }
  }
}

#include "cloth_sweep.inc"

}  // namespace tessera::body
