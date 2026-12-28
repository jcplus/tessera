// What is seen of a person: skin, eyes, hair and close clothes. Seams, the
// hairline and the rim of the iris are lines across the surface; faces are cut
// along them, so that every edge is clean at any level of detail.
#include <algorithm>
#include <cmath>
#include <map>

#include "shell.hpp"

namespace tessera::body {

void female_skin(Painter&, const Design&, const Human&, int level);

namespace {

// Places on the standard body, metres.
constexpr V3 kEye{.0308, 1.604, .1125};

// Creases of an old face: how near a place is to one, 0..1, and which way the
// skin falls into it.
double creases(const V3& r) {
  const double x = std::fabs(r.x), y = r.y, z = r.z;
  if (z < .01) return 0;
  auto line = [](double d, double w) { return std::exp(-d * d / (w * w)); };
  double k = 0;
  // Brow: four long lines that dip in the middle.
  for (int i = 0; i < 4; ++i) {
    const double at = 1.6365 + .0078 * i + .003 * std::sin(x * 90 + i * 1.7) - .02 * x;
    k = std::max(k, line(y - at, .0012) * (1 - ramp(x, .030, .046)) * (.7 + .3 * std::sin(i * 2.1 + 1)));
  }
  // Between the brows.
  k = std::max(k, line(x - .0065 - (y - 1.622) * .15, .0011) * ramp(y, 1.607, 1.615) * (1 - ramp(y, 1.626, 1.634)));
  // Corners of the eyes: a fan.
  const double ex = x - .0465, ey = y - 1.602, far = std::hypot(ex, ey);
  if (ex > 0)
    for (int i = -1; i <= 1; ++i) k = std::max(k, line(ey - ex * (.38 * i) + ex * ex * 6 * i, .0011) * ramp(far, .002, .006) * (1 - ramp(far, .016, .024)));
  // Under the eyes.
  k = std::max(k, .7 * line(std::hypot(x - .031, (y - 1.606) * 1.15) - .0195, .0015) * ramp(1.598 - y, 0, .006));
  // From the nose to the corners of the mouth, and down beside the chin.
  const double down = ramp(1.572 - y, 0, .042);
  if (y < 1.574 && y > 1.522) k = std::max(k, 1.0 * line(x - (.0165 + .0155 * std::pow(down, .8)), .0019) * smooth(std::min(1.0, down * 5)) * (1 - ramp(y, 1.530, 1.522)));
  return std::min(1.0, k);
}

// Cloth lies over the body: off the skin by a little, across hollows and not
// into them.
void lay(std::vector<Point>& p, const std::vector<Tri>& t, double size, int level, double fat) {
  std::vector<std::vector<uint32_t>> near(p.size());
  for (const Tri& f : t)
    for (size_t k = 0; k < 3; ++k) near[f[k]].push_back(f[(k + 1) % 3]);
  auto drape = [&](auto gap, auto least, int rounds, V3 Point::*out) {
    std::vector<V3> at, was;
    for (const Point& q : p) at.push_back(q.p + q.n * gap(q));
    for (int r = 0; r < rounds; ++r) {
      was = at;
      for (size_t i = 0; i < p.size(); ++i) {
        if (near[i].empty() || p[i].eye > 0 || p[i].rest.y > 1.5) continue;
        V3 mean{};
        for (uint32_t j : near[i]) mean = mean + was[j];
        at[i] = was[i] + p[i].n * (dot(mean * (1.0 / double(near[i].size())) - was[i], p[i].n) * .6);  // along the normal, or seams would wander
        const double off = dot(at[i] - p[i].p, p[i].n), need = least(p[i]);
        if (off < need) at[i] = at[i] + p[i].n * (need - off);
      }
    }
    for (size_t i = 0; i < p.size(); ++i) p[i].*out = at[i];
  };
  const int rounds = level == 0 ? 10 : level == 1 ? 4 : 1;
  drape([&](const Point& q) { return (q.leg > 1.7 ? .005 : .012 + .006 * (1 - ramp(q.rest.y, .95, 1.15)) - .003 * ramp(q.arm, 1.4, 1.9)) * size; },
        [&](const Point& q) { return (q.leg > 1.7 ? .004 : .007) * size; }, rounds, &Point::outer);
  drape([&](const Point& q) { return (.009 + .012 * ramp(q.leg, .3, 1.7)) * size; }, [&](const Point&) { return .005 * size; }, rounds, &Point::inner);
  // Shoes have a flat sole.
  for (Point& q : p)
    if (q.leg > 1.7) {
      if (q.outer.y < .022 * size && q.n.y < .3) q.outer.y = std::max(0.0, std::min(q.outer.y, q.p.y) - .004 * size);
      q.outer.y = std::max(q.outer.y, 0.0);
    }
  (void)fat;
}

// Hair: a close cap, and over it locks that run from the crown down the head
// and hang where they are longer than it.
double lift_of(const Design& d, double s) {  // how far hair stands off the head; a cap presses it down
  return (.003 + .015 * std::pow(d.get("hair"), .9)) * s * (d.get("clothes") > .5 && d.get("hat") >= .5 ? .3 : 1);
}

void grow_hair(Painter& out, const Design& d, const Human& h, const Shell& all, int level, Colour locks, const Material& strand) {
  const double s = h.scale, hair = d.get("hair"), bald = d.get("bald"), length = d.get("hair_length");
  const double full = lift_of(d, s);
  const bool flows = length > .12;
  const V3 crown{0, 1.700, -.028};  // where the hair parts, on the standard body
  auto grain = [&](const V3& r, double fine) {
    const double round = std::atan2(r.x, r.z - crown.z);
    return noise3({round * fine + 50, len(r - crown) * 14, 5});
  };
  Shell cap = cut(all, [&](const Point& p) { return p.ear > .2 ? -.001 : hairline(p.rest, bald); });
  out.add(cap, [&](const Point& p) {
    const double rise = std::pow(ramp(hairline(p.rest, bald), -.002, .03), .6);
    return p.p + p.n * ((d.get("groomed") > .5 ? .0002 * s : full) * rise * (.55 + .4 * grain(p.rest, 6)) + (d.get("groomed") > .5 ? .0004 : .0008) * s);
  }, [&](const Point& p, const V3&) { return locks * (.35 + .5 * grain(p.rest, 30)); }, strand, true);

  if (d.get("groomed") > .5) return;  // the rest of it is worked out hair by hair

  // Roots, spread evenly over the cap.
  const int count = level == 0 ? (flows ? 380 : 480 + int(320 * hair)) : level == 1 ? 130 : flows ? 30 : 0;
  if (count == 0 || cap.t.empty()) return;
  std::vector<double> sum;
  double total = 0;
  for (const Tri& t : cap.t) sum.push_back(total += len(cross(cap.p[t[1]].p - cap.p[t[0]].p, cap.p[t[2]].p - cap.p[t[0]].p)));
  const auto& near = h.points[level == 0 ? 1 : 2];
  std::vector<const Point*> body;  // what the hair must not enter
  const V3 head = h.rig.bones[size_t(h.rig.find("head"))].head, chest = h.rig.bones[size_t(h.rig.find("chest"))].head;
  for (const Point& p : near)
    if (p.p.y > chest.y - .1 * s && p.arm < .3 && p.eye < .5 && p.ear < .15) body.push_back(&p);
  const uint8_t on_head = uint8_t(h.rig.find("head")), on_neck = uint8_t(h.rig.find("neck")), on_chest = uint8_t(h.rig.find("chest"));
  const double nape = h.rig.bones[on_neck].head.y;
  const double wide = std::sqrt(total / 2 / count) * (flows ? 1.9 : 2.0);
  for (int i = 0; i < count; ++i) {
    auto r = [&](int k) { const double v = std::sin((i * 7 + k) * 12.9898 + 4.1) * 43758.5453; return v - std::floor(v); };
    const double pick = (i + r(0)) / count * total;
    const Tri& t = cap.t[size_t(std::lower_bound(sum.begin(), sum.end(), pick) - sum.begin())];
    double u = r(1), v = r(2);
    if (u + v > 1) u = 1 - u, v = 1 - v;
    const Point root = between_points(between_points(cap.p[t[0]], cap.p[t[1]], u / std::max(1e-6, 1 - v)), cap.p[t[2]], v);
    // Away from the crown, along the head; at the brow a little to one side.
    V3 way = root.rest - crown;
    way.x += .035 + .02 * (r(3) - .5), way.y -= .02;
    const double front = ramp(root.rest.z, .06, .10), part = root.rest.x > .014 ? 1 : -1;
    if (flows) way = way + V3{part * .13 * ramp(root.rest.z, -.02, .05), 0, -.10 * ramp(root.rest.z, .02, .09)};
    way = unit(way - root.n * dot(way, root.n));
    const double long_ = (length * (.75 + .5 * r(4)) * (1 - front * (flows ? 0 : .35)) + .012) * s;
    const int steps = std::clamp(int(long_ / ((flows ? .026 : .016) * s)) + 2, 3, level == 0 ? 14 : 8);
    const double step = long_ / steps, lift = full * (.75 + .5 * r(5));
    std::vector<V3> at{root.p + root.n * (lift * .5)}, up{root.n};
    V3 go = way;
    bool hangs = false;
    for (int k = 1; k <= steps; ++k) {
      go = unit(go + V3{0, -1, 0} * ((hangs ? .5 : .06) + 5 * step));
      V3 q = at.back() + go * step;
      const Point* best = nullptr;
      double far = 1e9;
      for (const Point* p : body) {
        const V3 o = q - p->p;
        const double l = dot(o, o);
        if (l < far) far = l, best = p;
      }
      V3 n = up.back();
      if (best) {
        const double off = dot(q - best->p, best->n), need = lift * (.9 + .2 * r(6)) * (1 - .35 * double(k) / steps) + .002 * s;
        const bool on_top = best->n.y > -.05 && best->p.y > head.y;  // elsewhere it hangs
        hangs = !on_top;
        const double clear = need + (best->p.y < head.y - .06 * s ? .013 * s : 0);
        if (far < .0036 && (off < clear || on_top)) q = q + best->n * (clear - off);
        if (far < .0036) n = best->n;
      }
      // Long hair falls beside the face, not over it.
      if (flows && q.z > head.z + .03 * s && q.y < head.y + .125 * s) {
        const double way_out = front > .3 ? part : q.x > 0 ? 1 : -1;
        q.x = way_out * std::max(way_out * q.x, .074 * s * ramp(head.y + .125 * s - q.y, 0, .03 * s)), q.z = std::min(q.z, head.z + .075 * s);
      }
      go = unit(q - at.back());
      if (!flows && front > .3 && q.y < head.y + .118 * s) break;
      at.push_back(q), up.push_back(unit(up.back() * .4 + n * .6));
    }
    if (at.size() < 3) continue;
    const double tone = .62 + .75 * r(7), broad = wide * (.75 + .5 * r(8));
    const uint32_t first = uint32_t(out.m.positions.size() / 3);
    for (size_t k = 0; k < at.size(); ++k) {
      const double along = double(k) / double(at.size() - 1), w = broad * .5 * std::min(1.0, .55 + 3 * along) * std::pow(1 - along, .55) + .0006 * s;
      const V3 run = unit(at[std::min(k + 1, at.size() - 1)] - at[k ? k - 1 : 0]), side = unit(cross(up[k], run)), n = unit(cross(run, side));
      Point p = root;
      // Long hair rests on the neck and the shoulders.
      const double low = smooth(ramp(nape + .06 * s - at[k].y, 0, .16 * s));
      p.joint = {on_head, on_neck, on_chest, 0};
      p.weight = {float(1 - low), float(low * (1 - low)), float(low * low), 0};
      const Colour c = locks * (tone * (.72 + .5 * along));
      for (int e = -1; e <= 1; ++e)
        out.vertex(p, at[k] + side * (w * e) - n * (e ? w * .55 : 0), unit(n + side * (.75 * e)), c * (e ? .8 : 1.08), strand);
    }
    for (uint32_t k = 0; k + 1 < uint32_t(at.size()); ++k)
      for (uint32_t e = 0; e < 2; ++e) {
        const uint32_t a = first + k * 3 + e;
        out.m.indices.insert(out.m.indices.end(), {a, a + 1, a + 4, a, a + 4, a + 3});
      }
  }
}

// Behind the lips: a pocket that goes on from their rims, the teeth and the
// tongue.
void fill_mouth(Painter& out, const Human& h, double age, int level) {
  const double s = h.scale;
  const auto& P = h.points[size_t(level)];
  std::map<std::pair<uint32_t, uint32_t>, bool> edges;
  for (const Tri& t : h.tris[size_t(level)])
    for (size_t k = 0; k < 3; ++k) edges[{t[k], t[(k + 1) % 3]}] = true;
  V3 middle{};
  std::vector<std::pair<uint32_t, uint32_t>> rim;
  for (const auto& [e, yes] : edges) {
    const Point &a = P[e.first], &b = P[e.second];
    if (edges.count({e.second, e.first}) || a.eye > 0 || std::fabs(a.rest.x) > .03 || std::fabs(a.rest.y - 1.533) > .01 || b.eye > 0) continue;
    rim.push_back(e), middle = middle + a.p;
  }
  if (rim.empty()) return;
  middle = middle * (1.0 / double(rim.size()));
  const Material moist{.6f, 0, 0, .25f};
  // How far each place of the rim is on the lower lip: 0..1, by how it goes
  // with the jaw.
  const FaceMove* jaw = nullptr;
  for (const FaceMove& f : face_moves())
    if (f.name == "jaw_open") jaw = &f;
  double most = 1e-6;
  auto down = [&](uint32_t i) { return jaw && P[i].from[0] != kStill ? std::max(0.0, -jaw->move[P[i].from[0]].y) : 0.0; };
  for (const auto& [a, b] : rim) most = std::max(most, down(a));
  // The pocket widens round the teeth and closes behind them.
  auto at = [&](uint32_t i, int row) {
    Point p = P[i];
    const double low = down(i) / most;
    const V3 out_ = V3{(P[i].p.x - middle.x) * .4, (1 - 2 * low) * .013 * s, 0};
    if (row == 1) p.p = P[i].p + out_ * .7 + V3{0, 0, -.009 * s};
    if (row == 2) p.p = P[i].p + out_ + V3{0, 0, -.045 * s};
    if (row == 3) p.p = middle + V3{0, -.004, -.075} * s;
    if (row == 3)
      for (float& w : p.share) w = 0;
    constexpr double shade[4] = {1, .45, .14, .05};
    return out.vertex(p, p.p, unit(V3{0, 0, .5} + (middle + V3{0, 0, -.04} * s - p.p) * (1 / (.02 * s))), Colour{.26, .06, .05} * shade[row], moist);
  };
  for (const auto& [a, b] : rim)
    for (int row = 0; row < 3; ++row) {
      const uint32_t i = at(b, row), j = at(a, row), k = at(a, row + 1), l = at(b, row + 1);
      out.m.indices.insert(out.m.indices.end(), {i, j, k, i, k, l});
    }
  grow_teeth(out, h, age, level);
  // Little light gets in: it falls off behind the lips.
  double front = -1e9;
  for (const Point& p : h.inner[0]) front = std::max(front, p.p.z);
  out.add(Shell{h.inner[2], h.inner_tris[2]}, [](const Point& p) { return p.p; },
          [&](const Point& p, const V3&) { return Colour{.34, .10, .09} * std::exp(-std::max(0.0, front - p.p.z) / (.022 * s)); }, moist, false);
}

// The movements of the face as shifts of the vertices painted so far.
void move_face(Painter& out, const Human& h, int level) {
  const auto& P = h.points[size_t(level)];
  std::vector<uint32_t> moving;  // vertices of the mesh
  for (uint32_t v = 0; v < out.from.size(); ++v)
    if (out.from[v][0] != kStill) moving.push_back(v);
  std::vector<Tri> near;
  for (const Tri& t : h.tris[size_t(level)])
    if (P[t[0]].from[0] != kStill || P[t[1]].from[0] != kStill || P[t[2]].from[0] != kStill) near.push_back(t);
  auto here = [&](const std::vector<V3>& d, uint16_t k) { return h.face[k][0] * d[k].x + h.face[k][1] * d[k].y + h.face[k][2] * d[k].z; };
  for (const FaceMove& f : face_moves()) {
    // How the normals turn.
    std::vector<V3> was(h.face.size()), now(h.face.size());
    auto moved = [&](const Point& p) { return p.from[0] == kStill ? p.p : p.p + here(f.move, p.from[0]); };
    for (const Tri& t : near) {
      const V3 a = cross(P[t[1]].p - P[t[0]].p, P[t[2]].p - P[t[0]].p), b0 = moved(P[t[0]]), b = cross(moved(P[t[1]]) - b0, moved(P[t[2]]) - b0);
      for (uint32_t i : t)
        if (const uint16_t k = P[i].from[0]; k != kStill) was[k] = was[k] + a, now[k] = now[k] + b;
    }
    Morph m;
    m.name = f.name;
    for (uint32_t v : moving) {
      V3 d{}, n{}, arc{};
      for (size_t k = 0; k < 3; ++k) {
        const uint16_t i = out.from[v][k];
        if (i == kStill) continue;
        const double w = out.share[v][k];
        d = d + here(f.move, i) * w, n = n + (unit(now[i]) - unit(was[i])) * w;
        if (!f.arc.empty()) arc = arc + here(f.arc, i) * w;
      }
      if (len(d) < 2e-5 && len(arc) < 2e-5 && len(n) < .01) continue;
      m.at.push_back(v);
      m.move.insert(m.move.end(), {float(d.x), float(d.y), float(d.z)}), m.turn.insert(m.turn.end(), {float(n.x), float(n.y), float(n.z)});
      if (!f.arc.empty()) m.arc.insert(m.arc.end(), {float(arc.x), float(arc.y), float(arc.z)});
    }
    out.skin->morphs.push_back(std::move(m));
  }
}

}  // namespace

Mesh dress(const Design& d, const Human& h, int level) {
  Shell all{h.points[size_t(level)], h.tris[size_t(level)]};
  const double s = h.scale, age = d.get("age"), sex = d.get("sex"), hair = d.get("hair"), sleeves = d.get("sleeves");
  const bool dressed = d.get("clothes") > .5;
  const double wrinkle = std::clamp(d.get("wrinkle") + smooth(ramp(age, 32, 82)) * .85, 0.0, 1.0);
  lay(all.p, all.t, s, level, 0);

  Painter out;
  const Material flesh{.55f, 0, .12f, .5f}, cloth{.88f, 0, .5f, .12f}, leather{.5f, 0, 0, .45f}, wet{.12f, 0, 0, 1}, strand{.6f, 0, .35f, .35f};
  const Colour skin = colour_of(d.color("skin")), locks = colour_of(d.color("hair")), shirt = colour_of(d.color("shirt")), sleeve = colour_of(d.color("sleeves")),
               trousers = colour_of(d.color("trousers")), shoes = colour_of(d.color("shoes")), iris = colour_of(d.color("eyes"));

  // Seams, on the standard body.
  const double cuff = sleeves > .5 ? 1.93 : .55;
  const double boots = d.get("boots"), wide = d.get("sleeve_width"), shaft = boots > 0 ? 1.84 - .62 * boots : 1.88, tucked = boots > 0 ? shaft + .05 : 1.93;
  auto collar = [](const Point& p) { const double x = std::max(0.0, std::fabs(p.rest.x) - .03); return 1.432 - p.rest.y - .5 * p.rest.z + 9 * x * x; };
  // A dress has its seam where its skirt is held.
  const bool one_piece = d.get("dress") > .5;
  const double seam = h.rig.bones[size_t(h.rig.find("spine"))].head.y - .01 * s;
  const Mending mend{d.get("patches"), d.get("soiled")};
  auto in_shirt = [&](const Point& p) { return std::min({collar(p) * 3, (one_piece ? (p.p.y - seam) / s + .004 : p.rest.y - .895) + p.arm * 2.0, double(cuff - p.arm) * .26}); };
  auto in_trousers = [&](const Point& p) { return std::min((one_piece ? (seam - p.p.y) / s + .010 : .905 - p.rest.y) - p.arm * 4.0, double(tucked - p.leg) * .39); };
  auto in_shoes = [&](const Point& p) { return double(p.leg - shaft) * .39; };
  auto bare = [&](const Point& p) { return std::max(.012 - collar(p), double(p.arm - cuff + .05) * .26); };

	const bool female = d.get("sex") == 1 && d.get("female_base") >= .5;
	if (female) {
		female_skin(out,d,h,level);
	} else {
	  const Shell eyes{all.p, [&] {
	                     std::vector<Tri> t;
	                     for (const Tri& f : all.t)
	                       if (all.p[f[0]].eye > .5 && all.p[f[1]].eye > .5 && all.p[f[2]].eye > .5) t.push_back(f);
	                     return t;
	                   }()};
	  std::erase_if(all.t, [&](const Tri& f) { return all.p[f[0]].eye > .5 || all.p[f[1]].eye > .5 || all.p[f[2]].eye > .5; });

	  // Undressed: plain underwear, painted on.
	  auto brief = [&](const Point& p) { return std::min({.955 - p.rest.y, p.rest.y - .7 + p.arm * 0.0, double(.16 - p.leg) * .4, double(.02 - p.arm)}); };
	  auto band = [&](const Point& p) { return sex > .5 && age > 11 ? std::min({1.315 - p.rest.y, p.rest.y - 1.185, double(.02 - p.arm)}) : -1.0; };
	  auto worn = [&](const Point& p) { return std::max(brief(p), band(p)); };
	  Shell body = dressed ? cut(all, bare) : cut(all, [&](const Point& p) { return -worn(p); });
	  if (!dressed) out.add(cut(all, worn), [](const Point& p) { return p.p; }, [&](const Point&, const V3&) { return trousers; }, cloth, false);
	  if (level == 0 && wrinkle > .12) refine(body, .0022 * s, [](const Point& p) { return p.rest.z > .02 && p.rest.y > 1.515 && p.rest.y < 1.672 && std::fabs(p.rest.x) < .078; });

	  // Skin: redder where blood is near, paler where it is thin, mottled with age.
	  const double old = smooth(ramp(age, 45, 90)), child = 1 - ramp(age, 5, 16);
	  auto shade = [&](const Point& p, const V3&) {
	    const V3& r = p.rest;
	    Colour c = skin;
	    auto blush = [&](V3 at, double wide) {
	      const V3 o{std::fabs(r.x) - at.x, r.y - at.y, r.z - at.z};
	      return std::exp(-dot(o, o) / (wide * wide));
	    };
	    double red = .55 * blush({.043, 1.578, .10}, .024) * (1 + child) + .5 * blush({0, 1.578, .148}, .015) + .5 * p.ear;
	    red += .35 * ramp(p.arm, 1.98, 2.0);
	    red += .22 * cloud(r * 40);
	    c = skin, c.g *= 1 - .22 * red, c.b *= 1 - .26 * red;
	    c = c * (1 + .10 * cloud(r * 14));
	    if (old > 0) {
	      const double spot = smooth(ramp(noise3(r * 160) * .6 + noise3(r * 75) * .4, .66, .74)) * old * std::max({ramp(r.y, 1.50, 1.56) * .7, double(ramp(p.arm, 1.6, 2.0))});
	      c = mix(c, {c.r * .62, c.g * .5, c.b * .42}, spot * .45);
	      const double grey = old * .10, y = (c.r + c.g + c.b) / 3;
	      c = mix(c, {y, y, y}, grey);
	    }
	    // Lips.
	    const double lip = p.lip * (r.z > .1 ? 1 : 0);
	    c = mix(c, {c.r * (.86 - .04 * sex), c.g * (.62 - .10 * sex), c.b * (.64 - .06 * sex)}, lip * (1 - .4 * old));
	    // A shaven chin.
	    if (sex < .5 && age > 16) {
	      const double beard = ramp(1.566 - r.y, 0, .012) * ramp(r.y, 1.478, 1.50) * ramp(r.z, .015, .05) * (1 - lip) * (1 - 2 * sex);
	      c = mix(c, mix(c * .82, locks, .12), beard * .4);
	    }
	    // Close hair under the hair, so that no skin shines through.
	    if (hair > .04) c = mix(c, locks, smooth(ramp(hairline(r, d.get("bald")), -.003, .004)) * .9 * (1 - p.ear));
	    if (level == 0 && wrinkle > 0) c = c * (1 - .42 * wrinkle * creases(r));
	    return c;
	  };
	  out.add(body, [&](const Point& p) {
	    V3 q = p.p;
	    if (level == 0 && wrinkle > 0) q = q - p.n * (.0011 * s * wrinkle * creases(p.rest));
	    return q;
	  }, shade, flesh, level == 0 && wrinkle > .12);

	  {  // Eyes: white, iris and pupil.
	    auto off = [](const Point& p) { return p.rest.z > kEye.z - .002 ? std::hypot(std::fabs(p.rest.x) - kEye.x, p.rest.y - kEye.y) : .02; };
	    const auto stay = [](const Point& p) { return p.p; };
	    const Shell white = cut(eyes, [&](const Point& p) { return off(p) - .0060; }), colour = cut(cut(eyes, [&](const Point& p) { return .0060 - off(p); }), [&](const Point& p) { return off(p) - .0026; }),
	                dark = cut(eyes, [&](const Point& p) { return .0026 - off(p); });
	    out.add(white, stay, [&](const Point& p, const V3&) { return Colour{.70, .66, .62} * (1 - .25 * ramp(off(p), .010, .013)); }, wet, false);
	    out.add(colour, stay, [&](const Point& p, const V3&) { return iris * (.7 + .8 * (1 - ramp(off(p), .0032, .0058))); }, wet, false);
	    out.add(dark, stay, [&](const Point&, const V3&) { return Colour{.006, .005, .005}; }, wet, false);
	  }

	  // Brows: a thin patch of hair.
	  {
	    Shell zone = cut(all, [](const Point& p) { return std::min({p.rest.z - .06, std::fabs(p.rest.x) - .008, .058 - std::fabs(p.rest.x), p.rest.y - 1.608, 1.636 - p.rest.y}); });
	    if (level == 0) refine(zone, .004 * s, [](const Point&) { return true; });
	    const Shell brows = cut(zone, [&](const Point& p) {
	      const double x = std::clamp((std::fabs(p.rest.x) - .0125) / .040, -.2, 1.2), arch = 1.6195 + .0050 * std::sin(std::clamp(x, 0.0, 1.0) * 2.5) + .0012 + .0012 * sex + .002 * child;
	      const double thick = (.0034 - .0011 * sex - .001 * child) * std::min(1.0, 2.2 * std::sqrt(std::max(0.0, x + .06))) * (1 - .75 * ramp(x, .45, 1.02));
	      return x < -.06 || x > 1.03 ? -.001 : thick - std::fabs(p.rest.y - arch);
	    });
	    out.add(brows, [&](const Point& p) { return p.p + p.n * ((.0008 * s)); }, [&](const Point& p, const V3&) { return mix(locks, skin, .18 + .25 * child) * (.75 + .4 * noise3(p.rest * 420)); }, strand, false);
	  }

	}
  if (dressed) {
    auto outer = [](const Point& p) { return p.outer; };
    auto inner = [](const Point& p) { return p.inner; };
    auto near_skin = [&](const Point& p) { return p.p + p.n * (.001 * s); };
    auto weave = [&](Colour c, double k) {
      return [=](const Point& p, const V3&) { return mend.soil(p, c * (1 + k * cloud(p.rest * 22))); };
    };
    const Shell top = cut(all, in_shirt), legs = cut(all, in_trousers), feet = cut(all, in_shoes);
    // Wide sleeves stand off the arm in soft rings and are gathered at the wrist.
    auto around = [&](const Point& p) {
      if (one_piece && p.arm < .3) {
        // Taken in to the seam, where the skirt goes on from it.
        const double in = 1 - smooth(ramp(p.p.y - seam, 0, .075 * s));
        return p.outer + (p.p + p.n * (.0045 * s) - p.outer) * in;
      }
      if (wide <= 0 || p.arm < .3) return p.outer;
      const double full = smooth(ramp(p.arm, .3, 1.0)) * (1 - .92 * smooth(ramp(p.arm, 1.66, cuff - .02))) * (1 + .45 * ramp(p.arm, 1.1, 1.6));
      const double rings = 1 + .05 * std::sin(p.arm * 27 + 9 * noise3(p.rest * 11)) + .55 * (noise3(p.rest * 17) - .5) + .3 * (noise3(p.rest * 38) - .5);
      return p.outer + p.n * (.036 * s * wide * full * rings);
    };
    if (d.get("stripes") > .5 && sleeves > .5) {
      const Colour bands[] = {shirt, sleeve, colour_of(d.color("stripe")), colour_of(d.color("stripe2")), sleeve};
      const double edges[] = {-1, .42, .82, 1.2, 1.56, 3};
      for (size_t i = 0; i < 5; ++i)
        out.add(cut(top, [&](const Point& p) { return std::min(p.arm - edges[i], edges[i + 1] - p.arm); }), around, weave(bands[i], .16), cloth, true);
    } else
      out.add(top, around, [&](const Point& p, const V3&) { return mend.soil(p, (p.arm > .5 ? sleeve : shirt) * (1 + .16 * cloud(p.rest * 22))); }, cloth, true);
    out.add(legs, inner, weave(trousers, .16), cloth, true);
    if (one_piece) {
      // The band over the seam.
      const auto high = [&](const Point& p) { return .017 * s - std::fabs(p.p.y - seam + .005 * s); };
      const auto over = [&](const Point& p) { return p.p + p.n * ((.0125 + .0022 * std::sqrt(std::max(0., high(p) / (.017 * s)))) * s); };
      const Shell band_ = cut(all, [&](const Point& p) { return std::min(high(p), (.02 - p.arm) * s); });
      out.add(band_, over, weave(shirt * .72, .10), cloth, true);
      if (level < 2) out.hem(band_, over, near_skin, shirt * .4, cloth);
    }
    if (level < 2) mend.sew(out, top, around, shirt, 0, s, cloth, level), mend.sew(out, legs, inner, trousers, 1, s, cloth, level);
    // Boots are thicker than the foot, round over the toes, wider at the sole and creased at the ankle.
    auto shoe = [&](const Point& p) {
      if (boots <= 0) return p.outer;
      const double foot = ramp(p.leg, 1.80, 1.95), toes = ramp(p.rest.z, .06, .15) * foot;
      const double crease = .0035 * std::sin(p.rest.y * 210 + 4 * noise3(p.rest * 20)) * (1 - ramp(std::fabs(p.rest.y - .13), .05, .1));
      V3 q = p.outer + V3{p.n.x, std::max(p.n.y, 0.0), p.n.z} * ((.015 - .006 * foot + .006 * toes + crease) * s);
      const double sole = 1 - ramp(q.y, .018 * s, .024 * s);
      const V3 side = V3{p.n.x, 0, p.n.z};
      return q + (len(side) > .2 ? unit(side) * (.005 * s * sole) : V3{});
    };
    const bool laced = d.get("laced") > .5 && level < 2;
    if (laced) add_shoes(out, h, feet, shoe, shoes, shaft, mend, level);
    else out.add(feet, shoe, [&](const Point& p, const V3& n) { return (boots > 0 ? shoe(p).y < .021 * s : p.outer.y < .012 * s) || n.y < -.5 ? shoes * (boots > 0 ? .22 : .45) : shoes * (boots > 0 ? 1 + .3 * cloud(p.rest * 30) : 1); }, leather, true);
    if (level < 2) {
      out.hem(top, around, near_skin, shirt * .6, cloth);
      out.hem(legs, inner, near_skin, trousers * .6, cloth);
      if (!laced) out.hem(feet, shoe, near_skin, shoes * .6, leather);
    }
    add_pack(out, d, h, all, level);
  }

  const size_t hair_from = out.m.positions.size() / 3;
	if (female && hair > .04)
		fit_scalp(all,h);
  if (hair > .04) grow_hair(out, d, h, all, level, locks, strand);
  if (d.get("clothes") > .5) add_hat(out, d, h, hair > .04 ? lift_of(d, s) : 0, hair_from, level);
  if (!female && level < 2) fill_mouth(out, h, age, level);
  if (!female && level < 2) move_face(out, h, level);
  Mesh& m = out.m;
  for (const Bone& b : h.rig.bones) {
    Joint j;
    j.name = b.name, j.parent = b.parent;
    const V3 off = b.parent >= 0 ? b.head - h.rig.bones[size_t(b.parent)].head : b.head;
    j.offset[0] = float(off.x), j.offset[1] = float(off.y), j.offset[2] = float(off.z);
    j.driver = b.driver, j.share = float(b.share);
    j.axis[0] = float(b.axis.x), j.axis[1] = float(b.axis.y), j.axis[2] = float(b.axis.z);
    out.skin->joints.push_back(j);
  }
  m.skin = out.skin;
  return std::move(out.m);
}

}  // namespace tessera::body
