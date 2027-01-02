// Building geometry from the facade plan, and fortification pieces.
#include <algorithm>
#include <cmath>

#include "rooms.hpp"
#ifdef TESSERA_WITH_MANIFOLD
#include "solid.hpp"
#endif

namespace tessera::settlement {

uint32_t barn_wall(const Style& s) {
  std::string id = s.id;
  return id == "nordic" ? 0xa63a2c : id == "desert" || id == "mediterranean" ? 0xb9a27f : id == "tropical" ? 0x8b6a45 : 0x8a5a38;
}

namespace {
// What the roof of a building is, and how it lies: l metres along the ridge,
// a across.
struct Frame {
  Roof roof;
  double pitch, l, a;
  bool along_x;
};
Frame frame_of(const Mass& m, const Kind& k, const Style& s, bool compound) {
  const bool plain = std::string(k.id) == "barn" || std::string(k.id) == "chapel";
  Frame f;
  f.roof = k.flat ? kFlat : plain ? kGable : s.roof_kind;
  f.pitch = s.roof_kind == kFlat ? .45 : s.pitch;
  if (compound) f.along_x = m.role == 0 || m.role == 2;
  else f.along_x = f.roof == kHip ? m.w >= m.d : !plain;
  f.l = f.along_x ? m.w : m.d, f.a = f.along_x ? m.d : m.w;
  return f;
}

// Subtracts intervals of other masses that touch one edge of mass `mi`,
// leaving only exterior parapet runs.
std::vector<std::pair<double, double>> outer_runs(const std::vector<Mass>& masses, size_t mi, int face) {
  const Mass& m = masses[mi];
  double lo = face < 2 ? m.cx - m.w / 2 : m.cz - m.d / 2;
  double hi = face < 2 ? m.cx + m.w / 2 : m.cz + m.d / 2;
  double edge = face == 0 ? m.cz + m.d / 2 : face == 1 ? m.cz - m.d / 2 : face == 2 ? m.cx + m.w / 2 : m.cx - m.w / 2;
  std::vector<std::pair<double, double>> runs = {{lo, hi}};
  for (size_t j = 0; j < masses.size(); ++j) {
    if (j == mi) continue;
    const Mass& q = masses[j];
    double q_perp_lo = face < 2 ? q.cz - q.d / 2 : q.cx - q.w / 2;
    double q_perp_hi = face < 2 ? q.cz + q.d / 2 : q.cx + q.w / 2;
    if (edge < q_perp_lo - .05 || edge > q_perp_hi + .05) continue;
    double c0 = face < 2 ? q.cx - q.w / 2 : q.cz - q.d / 2;
    double c1 = face < 2 ? q.cx + q.w / 2 : q.cz + q.d / 2;
    std::vector<std::pair<double, double>> next;
    for (auto [a, b] : runs) {
      if (c1 <= a + .05 || c0 >= b - .05) next.push_back({a, b});
      else {
        if (c0 > a + .2) next.push_back({a, c0});
        if (c1 < b - .2) next.push_back({c1, b});
      }
    }
    runs = std::move(next);
  }
  return runs;
}
}  // namespace

bool flue(const Site& b, P3& mouth) {
  const Kind* k = is_fort(b.type) ? nullptr : kind_of(b.type);
  if (!k || !k->home) return false;
  const Style& s = kStyles[std::max(0, style_index(b.style))];
  const auto masses = masses_of(b);
  const Mass& m = masses[0];
  const Frame f = frame_of(m, *k, s, masses.size() > 1);
  if (f.roof == kFlat) return false;
  const double l = f.l * .28, a = -f.a * .18, top = plan_of(*k, s, m.w, m.d, m.floors).height + f.pitch * f.a / 2 + .9;
  mouth = f.along_x ? P3{m.cx + l, top, m.cz + a} : P3{m.cx + a, top, m.cz + l};
  return true;
}

// Each wing as a box with a roof on it, in the axes of the building: middle,
// width, depth, height of the walls and of the ridge, whether the ridge runs
// along the width, whether its ends slope too.
Json wings_of(const Site& b) {
  Json out = Json::array();
  const Kind* k = kind_of(b.type);
  if (!k || is_fort(b.type)) return out;
  const Style& s = kStyles[std::max(0, style_index(b.style))];
  const auto masses = masses_of(b);
  for (const Mass& m : masses) {
    const Frame f = frame_of(m, *k, s, masses.size() > 1);
    const double high = plan_of(*k, s, m.w, m.d, m.floors).height;
    const bool hip = f.roof == kHip || (b.shape == "courtyard" && f.roof == kGable && (m.role == 0 || m.role == 2));
    out.push(Json::list<double>({m.cx, m.cz, m.w, m.d, high, f.roof == kFlat ? high : high + f.pitch * f.a / 2, double(f.along_x), double(hip && !(masses.size() > 1 && (m.role == 1 || m.role == 3)))}));
  }
  return out;
}

Mesh building(const Site& b, SolidParts* solid, double roof_snow, bool inside, bool seen) {
  const Kind& k = *kind_of(b.type);
  const Style& s = kStyles[std::max(0, style_index(b.style))];
  const std::string id = k.id;
  const bool barn = id == "barn", chapel = id == "chapel", office = id == "office", shop = id == "shop";
  const auto masses = masses_of(b);
  const bool compound = masses.size() > 1;
  Kit kit;
  kit.solid = solid;
  uint32_t wall = barn ? barn_wall(s) : s.wall, upper = barn ? wall : s.upper;
  bool collision = false;
#ifdef TESSERA_WITH_MANIFOLD
  collision = solid && solid->collision;
#endif
  double shutter = s.shutters && k.home && !k.flat ? .5 : 0;
  double primary_top = 0, primary_pitch = 0, primary_a = 0;
  Plan primary_plan;

  auto blend_hex = [](uint32_t a, uint32_t b, double t) -> uint32_t {
    const double u = clamp(t, 0.0, 1.0);
    auto ch = [&](int sh) { return uint32_t(std::lround(((a >> sh) & 255) * (1 - u) + ((b >> sh) & 255) * u)); };
    return (ch(16) << 16) | (ch(8) << 8) | ch(0);
  };
  const double snow_share = clamp(roof_snow / .12, 0.0, 1.0);
  const uint32_t roof_col = snow_share > 0 ? blend_hex(s.roof, 0xeaf5ff, snow_share) : s.roof;
  const Material m_stone{.85f, 0, 0, .25f}, m_wall{.88f, 0, .05f, .2f}, m_wood{.72f, 0, 0, .3f};
  const Material m_glass{.12f, 0, 0, 1.f}, m_roof{float(.62 + .23 * snow_share), 0, 0, float(.45 - .15 * snow_share)};
  if (id == "dock" && !solid) {
    // Timber waterfront dock: stone quay & open cargo shed on shore, pile-supported pier extending over water.
    // Laid out with the pier along +Z and turned about at the end: the door side (+Z) of a
    // building faces its road, so the pier leaves from the back.
    const double W = b.w, D = b.d, pier_w = std::min(W * .55, 5.2), pier_len = D * .5 + 5.5;
    const uint32_t timber = 0x7c5a3c, deck_a = 0x9b7653, deck_b = 0x8a6746, crate = 0xb48a56;
    kit.mat = m_stone;
    kit.box(0, -1.8, 0, W + .24, 2.25, D + .24, s.base, MeshBuilder::kNoBottom);  // full quay slab matching buried footprint
    // Open timber cargo shed on the shore side.
    const double sw = W * .78, sd = D * .42, sz = -D * .24, sh = 3.1;
    kit.mat = m_wood;
    for (int sx : {-1, 1})
      for (int sz_i : {-1, 1})
        kit.box(sx * (sw * .46), .45, sz + sz_i * (sd * .44), .24, sh, .24, timber);
    kit.box(0, .45 + sh - .12, sz - sd * .44, sw, .22, .24, timber);
    kit.box(0, .45 + sh - .12, sz + sd * .44, sw, .22, .24, timber);
    // Back timber wall & cargo crates inside the shed.
    kit.box(0, .45, sz - sd * .46, sw * .94, sh * .85, .14, s.wall);
    kit.box(-sw * .24, .45, sz - sd * .15, 1.1, .95, 1.0, crate);
    kit.box(-sw * .08, .45, sz - sd * .22, .85, .8, .85, crate);
    kit.box(-sw * .18, 1.40, sz - sd * .18, .75, .7, .75, timber);
    // Gable shed roof (supports snow).
    kit.mat = m_roof;
    const double ry = .45 + sh, rise = 1.25, ov = .35;
    for (int sg : {-1, 1}) {
      kit.quad({-sw / 2 - ov, ry - .1, sz + sg * (sd / 2 + ov)}, {sw / 2 + ov, ry - .1, sz + sg * (sd / 2 + ov)},
               {sw / 2 + ov, ry + rise, sz}, {-sw / 2 - ov, ry + rise, sz}, roof_col);
    }
    kit.box(0, ry + rise - .08, sz, sw + ov * 2, .16, .2, roof_col);
    // Timber pier extending from shore out over the water, anchored on deep pilings.
    kit.mat = m_wood;
    const double z0 = D * .04, z1 = pier_len, deck_y = .55;
    const int rows = std::max(3, int(std::round((z1 - z0) / 2.2)) + 1);
    for (int r = 0; r < rows; ++r) {
      const double pz = z0 + (z1 - z0) * double(r) / std::max(1, rows - 1);
      for (int c = -1; c <= 1; ++c) {
        const double px = c * (pier_w * .44);
        kit.box(px, -3.5, pz, .28, 3.5 + deck_y + (c != 0 ? .55 : 0.0), .28, timber);  // piling + side bollard
      }
      kit.box(0, deck_y - .22, pz, pier_w + .15, .20, .24, timber);  // crossbearer
    }
    for (int c = -1; c <= 1; ++c)
      kit.box(c * (pier_w * .40), deck_y - .08, (z0 + z1) * .5, .18, .14, z1 - z0, timber);  // stringers
    // Individual deck planks with subtle tone variation + side curb rails.
    const int planks = std::max(6, int(std::round((z1 - z0) / .38)));
    const double pstep = (z1 - z0) / planks;
    for (int i = 0; i < planks; ++i)
      kit.box(0, deck_y, z0 + (i + .5) * pstep, pier_w, .09, pstep * .86, (i % 3 == 0) ? deck_b : deck_a);
    for (int sg : {-1, 1})
      kit.box(sg * (pier_w * .48), deck_y + .09, (z0 + z1) * .5, .14, .12, z1 - z0, timber);
    Mesh m = kit.b.done("");
    m.double_sided = true;
    for (auto* v : {&m.positions, &m.normals})
      for (size_t i = 0; i + 2 < v->size(); i += 3) (*v)[i] = -(*v)[i], (*v)[i + 2] = -(*v)[i + 2];
    return m;
  }
  if (inside) hollow(kit, b, k, s, masses, interior_of(b));
  const double back = seen ? .007 : 0;  // of the glass, behind the windows that show the rooms
#ifdef TESSERA_WITH_MANIFOLD
  const bool furnished = collision && b.rooms;  // what stands inside stops things too
  if (furnished)
    for (const auto& q : interior_of(b).solid) solid_box(*solid, {q[0], q[1], q[2]}, {2 * q[3], 2 * q[4], 2 * q[5]});
#else
  constexpr bool furnished = false;
#endif
  for (size_t mi = 0; mi < masses.size(); ++mi) {
    const Mass& m = masses[mi];
    const double w = m.w, d = m.d;
    Plan p = plan_for_mass(k, s, masses, mi);
    if (mi == 0) primary_plan = p;
    const double H = p.height;
    Faces fc{m.cx, m.cz, w, d};
    if (!inside && !furnished) {
    kit.mat = m_stone;
    kit.box(m.cx, -1.5, m.cz, w + .24, 1.8, d + .24, s.base, MeshBuilder::kNoBottom);  // foundation, its top 0.3 above the ground
    kit.mat = m_wall;
    double y1 = floor_y(k, 1);
    if (upper != wall && m.floors >= 2) {
      walls(kit, fc, p, .3, y1, wall);
      walls(kit, fc, p, y1, H, upper);
    } else walls(kit, fc, p, .3, H, wall);
    kit.mat = m_wood;
    if (!office || collision)
      for (int f = 1; f < m.floors; ++f) kit.box(m.cx, floor_y(k, f) - .09, m.cz, w + .1, .16, d + .1, s.trim);
    if (std::string(s.id) == "nordic" || barn)
      for (int sx : {-1, 1})
        for (int sz : {-1, 1}) {
          double px = m.cx + sx * (w / 2 - .06), pz = m.cz + sz * (d / 2 - .06);
          bool inside = false;
          for (size_t j = 0; j < masses.size() && !inside; ++j)
            if (j != mi && std::fabs(px - masses[j].cx) < masses[j].w / 2 - .1 && std::fabs(pz - masses[j].cz) < masses[j].d / 2 - .1) inside = true;
          if (!inside) kit.box(px, .3, pz, .2, H - .3, .2, s.trim, MeshBuilder::kNoBottom);
        }
    for (const Opening& o : p.open) {
      double u0 = o.u - o.w / 2, u1 = o.u + o.w / 2;
      double len = o.face < 2 ? w : d;
      // The structural mesh keeps the cut reveals and step, not the door leaf or glass.
      if (o.kind == 1) {
        kit.mat = m_stone;
        kit.box(m.cx + o.u, 0, m.cz + d / 2 + .35, o.w + .7, .3, .7, s.base, MeshBuilder::kNoBottom);
        if (collision) continue;
        kit.mat = m_wood;
        fc.rect(kit, o.face, u0 - .12, u1 + .12, o.y, o.y + o.h + .12, .02 - kPanelInset, s.trim);
        fc.rect(kit, o.face, u0, u1, o.y, o.y + o.h, .045 - kPanelInset, s.door);
        if (o.w > 1.5) fc.rect(kit, o.face, o.u - .04, o.u + .04, o.y, o.y + o.h, .055 - kPanelInset, s.trim);
      } else if (o.kind == 2) {
        if (collision && !shop) continue;
        if (!collision) {
          kit.mat = m_wood;
          fc.rect(kit, o.face, u0 - .1, u1 + .1, o.y - .1, o.y + o.h + .1, .02 - kPanelInset, office ? s.trim : 0x3a3a3c);
          kit.mat = m_glass;
          fc.rect(kit, o.face, u0, u1, o.y, o.y + o.h, .04 - kPanelInset - back, s.glass);
        }
        if (shop) {
          kit.mat = m_wall;
          P3 a = fc.at(o.face, u0 - .1, o.y + o.h + .45, .02), bb = fc.at(o.face, u1 + .1, o.y + o.h + .45, .02);
          P3 c = fc.at(o.face, u1 + .1, o.y + o.h + .05, 1.1), e = fc.at(o.face, u0 - .1, o.y + o.h + .05, 1.1);
          kit.quad(a, bb, c, e, s.shutter);
        }
      } else {
        if (collision) continue;
        kit.mat = m_wood;
        if (!office) fc.rect(kit, o.face, u0 - .08, u1 + .08, o.y - .08, o.y + o.h + .08, .02 - kPanelInset, s.trim);
        kit.mat = m_glass;
        fc.rect(kit, o.face, u0, u1, o.y, o.y + o.h, .035 - kPanelInset - back, s.glass);
        kit.mat = m_wood;
        if (!office) {
          fc.rect(kit, o.face, o.u - .03, o.u + .03, o.y, o.y + o.h, .045 - kPanelInset, s.trim);
          fc.rect(kit, o.face, u0 - .15, u1 + .15, o.y - .16, o.y - .06, .07, s.trim);
        }
        if (shutter > 0 && std::fabs(o.u) + o.w / 2 + shutter < len / 2 - .05)
          for (int side : {-1, 1}) {
            double a = o.u + side * (o.w / 2 + .1), bb = a + side * .42;
            fc.rect(kit, o.face, std::min(a, bb), std::max(a, bb), o.y, o.y + o.h, .03, s.shutter);
          }
      }
    }
    }
    kit.mat = m_roof;
    const Frame frame = frame_of(m, k, s, compound);
    const Roof roof = (compound && b.shape == "courtyard" && frame.roof == kGable && (m.role == 0 || m.role == 2)) ? kHip : frame.roof;
    const double pitch = frame.pitch, L = frame.l, A = frame.a;
    const bool along_x = frame.along_x;
    auto pt = [&](double l, double y, double a) -> P3 { return along_x ? P3{m.cx + l, y, m.cz + a} : P3{m.cx + a, y, m.cz + l}; };
    // Single sheets turn their front away from the middle of the wing.
    auto sheet = [&](std::vector<P3> v, uint32_t col) {
      const P3 &p = v[0], &q = v[1], &r = v[2];
      const double u[3] = {q[0] - p[0], q[1] - p[1], q[2] - p[2]}, w[3] = {r[0] - p[0], r[1] - p[1], r[2] - p[2]};
      const double out = (u[1] * w[2] - u[2] * w[1]) * (p[0] - m.cx) + (u[2] * w[0] - u[0] * w[2]) * (p[1] - H / 2) + (u[0] * w[1] - u[1] * w[0]) * (p[2] - m.cz);
      if (out < 0) std::reverse(v.begin(), v.end());
      if (v.size() == 4) kit.quad(v[0], v[1], v[2], v[3], col);
      else kit.tri(v[0], v[1], v[2], col);
    };
    double top = H;
    if (roof == kGable || (compound && (m.role == 1 || m.role == 3) && roof == kHip)) {
      double e = std::max(.25, s.eave), g = std::min(e, .5), r = pitch * A / 2, yE = H - e * pitch;
      top = H + r;
      double l_e0 = -L / 2 - g, l_e1 = L / 2 + g, l_r0 = l_e0, l_r1 = l_e1;
      bool cap0 = true, cap1 = true;
      if (compound && m.role == 1) {  // rear wing joins primary bar at +L/2
        l_e1 = L / 2, l_r1 = L / 2 + masses[0].d / 2, cap1 = false;
        if (roof == kHip) l_e0 = -L / 2 - e, l_r0 = -L / 2 + A / 2, cap0 = false;
      } else if (compound && m.role == 3) {  // courtyard side bar joins front and back bars
        l_e0 = -L / 2, l_e1 = L / 2, l_r0 = -L / 2 - masses[0].d / 2, l_r1 = L / 2 + masses[0].d / 2;
        cap0 = cap1 = false;
      }
      for (int sd : {-1, 1}) {
        double a = sd * (A / 2 + e);
        sheet({pt(l_e0, yE, a), pt(l_e1, yE, a), pt(l_r1, top, 0), pt(l_r0, top, 0)}, roof_col);
        sheet({pt(l_e0, yE - .2, a), pt(l_e1, yE - .2, a), pt(l_e1, yE, a), pt(l_e0, yE, a)}, s.trim);
      }
      if (cap0) sheet({pt(-L / 2, H, -A / 2), pt(-L / 2, H, A / 2), pt(-L / 2, top - .05, 0)}, upper);
      if (cap1) sheet({pt(L / 2, H, -A / 2), pt(L / 2, H, A / 2), pt(L / 2, top - .05, 0)}, upper);
      if (compound && m.role == 1 && roof == kHip)
        sheet({pt(-(L / 2 + e), yE, -(A / 2 + e)), pt(-(L / 2 + e), yE, A / 2 + e), pt(l_r0, top, 0)}, roof_col);
      double rc = (l_r0 + l_r1) / 2, rl = l_r1 - l_r0;
      P3 c = pt(rc, 0, 0);
      kit.box(c[0], top - .12, c[2], along_x ? rl : .3, .24, along_x ? .3 : rl, roof_col);
    } else if (roof == kHip) {
      double e = std::max(.25, s.eave), r = pitch * A / 2, yE = H - e * pitch, ridge = std::max(0.0, (L - A) / 2);
      top = H + r;
      for (int sd : {-1, 1}) {
        double a = sd * (A / 2 + e);
        sheet({pt(-L / 2 - e, yE, a), pt(L / 2 + e, yE, a), pt(ridge, top, 0), pt(-ridge, top, 0)}, roof_col);
        sheet({pt(sd * (L / 2 + e), yE, -(A / 2 + e)), pt(sd * (L / 2 + e), yE, A / 2 + e), pt(sd * ridge, top, 0)}, roof_col);
        sheet({pt(-L / 2 - e, yE - .18, a), pt(L / 2 + e, yE - .18, a), pt(L / 2 + e, yE, a), pt(-L / 2 - e, yE, a)}, s.trim);
      }
    } else {
      uint32_t parapet = std::string(s.id) == "desert" ? s.wall : s.trim;
      const double foot = collision ? H : H + .15, rim = H + .8 - foot;  // on the slab
      kit.box(m.cx, H - .05, m.cz, w, .2, d, roof_col, MeshBuilder::kNoBottom);
      if (!compound) {
        for (int sd : {-1, 1}) {
          kit.box(m.cx, foot, m.cz + sd * (d / 2 - .12), w, rim, .24, parapet, MeshBuilder::kNoBottom);
          kit.box(m.cx + sd * (w / 2 - .12), foot, m.cz, .24, rim, collision ? d : d - .48, parapet, MeshBuilder::kNoBottom);
        }
      } else {
        for (int face = 0; face < 4; ++face)
          for (auto [r0, r1] : outer_runs(masses, mi, face)) {
            double mid = (r0 + r1) / 2, span = r1 - r0;
            if (face == 0) kit.box(mid, foot, m.cz + d / 2 - .12, span, rim, .24, parapet, MeshBuilder::kNoBottom);
            else if (face == 1) kit.box(mid, foot, m.cz - d / 2 + .12, span, rim, .24, parapet, MeshBuilder::kNoBottom);
            else if (face == 2) kit.box(m.cx + w / 2 - .12, foot, mid, .24, rim, span, parapet, MeshBuilder::kNoBottom);
            else kit.box(m.cx - w / 2 + .12, foot, mid, .24, rim, span, parapet, MeshBuilder::kNoBottom);
          }
      }
      if (k.flat && mi == 0) kit.box(m.cx + w * .12, H + .15, m.cz - d * .1, w * .3, office ? 2.6 : 1.8, d * .3, 0x9a9a9a, MeshBuilder::kNoBottom);
    }
    if (mi == 0) primary_top = top, primary_pitch = pitch, primary_a = A;
  }

  const Mass& pm = masses[0];
  if (P3 mouth; flue(b, mouth)) {  // chimney
    double y0 = primary_top - primary_pitch * primary_a * .18 - .4;
    kit.box(mouth[0], y0, mouth[2], .6, mouth[1] - y0, .6, 0x8c6c5c, MeshBuilder::kNoBottom);
  }
  if (chapel) {  // steeple over the back
    const Frame f = frame_of(pm, k, s, compound);
    auto pt = [&](double l, double y, double a) -> P3 { return f.along_x ? P3{pm.cx + l, y, pm.cz + a} : P3{pm.cx + a, y, pm.cz + l}; };
    P3 c = pt(-f.l / 2 + 1.7, 0, 0);
    double t = primary_top + 2.5;
    kit.box(c[0], .3, c[2], 3.2, t - .3, 3.2, wall, MeshBuilder::kNoBottom | MeshBuilder::kNoTop);
    P3 apex{c[0], t + 5.5, c[2]};
    P3 q[4] = {{c[0] - 1.8, t, c[2] - 1.8}, {c[0] + 1.8, t, c[2] - 1.8}, {c[0] + 1.8, t, c[2] + 1.8}, {c[0] - 1.8, t, c[2] + 1.8}};
    for (int i = 0; i < 4; ++i) kit.tri(q[i], q[(i + 1) % 4], apex, s.roof);
    kit.box(c[0], t + 5.4, c[2], .12, 1.3, .12, s.trim);
    kit.box(c[0], t + 6.2, c[2], .7, .12, .12, s.trim);
  }
  if (s.balcony && k.home && !k.party && b.floors >= 2) {
    double y = floor_y(k, 1);
    kit.box(pm.cx, y - .15, pm.cz + pm.d / 2 + .6, pm.w * .8, .15, 1.2, s.upper);
    kit.box(pm.cx, y, pm.cz + pm.d / 2 + 1.16, pm.w * .8, 1.0, .08, s.upper);
    for (int sd : {-1, 1}) kit.box(pm.cx + sd * pm.w * .4, y, pm.cz + pm.d / 2 + .6, .08, 1.0, 1.2, s.upper);
  }
  if (id == "apartment") kit.box(pm.cx + primary_plan.door_u, .3 + k.door_h + .15, pm.cz + pm.d / 2 + .6, k.door_w + 1.2, .15, 1.2, s.trim);
  if (id == "inn") {
    double x = pm.cx + primary_plan.door_u + k.door_w / 2 + .9;
    kit.box(x, 3.0, pm.cz + pm.d / 2 + .5, .1, .1, 1.0, s.door);
    kit.box(x, 2.3, pm.cz + pm.d / 2 + .75, .06, .65, .8, s.shutter);
  }
  if (id == "mill" && !solid) {
    // Waterwheel mounted on the right (+X) gable wall + overhead timber millrace flume.
    const double wx = pm.cx + pm.w / 2 + .65, wy = 2.1, wz = pm.cz;
    const double R = std::min(2.2, std::max(1.5, primary_plan.height * .38));
    const double wthick = .72;
    const uint32_t dark_wood = 0x5c3e26, rim_wood = 0x7a5436, water_col = 0x3b8ea5;
    kit.mat = m_wood;
    // Axle penetrating the wall + outer stone/timber bearing pier.
    kit.box(pm.cx + pm.w / 2 + .55, wy - .18, wz, 1.45, .36, .36, dark_wood);
    kit.mat = m_stone;
    kit.box(wx + wthick * .5 + .22, -1.2, wz, .48, wy + 1.35, .85, s.base, MeshBuilder::kNoBottom);
    kit.mat = m_wood;
    const int segs = 16;
    for (int i = 0; i < segs; ++i) {
      const double a0 = i * 2 * M_PI / segs, a1 = (i + 1) * 2 * M_PI / segs, am = (a0 + a1) * .5;
      const double c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
      // Two side rims (inner R*0.80, outer R).
      for (int sd : {-1, 1}) {
        const double rx = wx + sd * (wthick * .45);
        kit.quad({rx, wy + s0 * R * .80, wz + c0 * R * .80}, {rx, wy + s0 * R, wz + c0 * R},
                 {rx, wy + s1 * R, wz + c1 * R}, {rx, wy + s1 * R * .80, wz + c1 * R * .80}, rim_wood);
      }
      // Bucket paddle connecting the two rims.
      const double cm = std::cos(am), sm = std::sin(am);
      kit.quad({wx - wthick * .45, wy + sm * R * .78, wz + cm * R * .78},
               {wx + wthick * .45, wy + sm * R * .78, wz + cm * R * .78},
               {wx + wthick * .45, wy + sm * R * 1.04, wz + cm * R * 1.04},
               {wx - wthick * .45, wy + sm * R * 1.04, wz + cm * R * 1.04}, dark_wood);
      // 8 radial spokes.
      if (i % 2 == 0) {
        const double ox = -sm * .07, oz = cm * .07;
        kit.quad({wx, wy + ox, wz + oz}, {wx, wy - ox, wz - oz},
                 {wx, wy + sm * R * .84 - ox, wz + cm * R * .84 - oz},
                 {wx, wy + sm * R * .84 + ox, wz + cm * R * .84 + oz}, dark_wood);
      }
    }
    // Overhead millrace timber flume feeding the top of the wheel from behind (-Z).
    const double fy = wy + R + .22, fz0 = wz - pm.d * .5 - 3.6, fz1 = wz + .35, fw = .78;
    kit.box(wx, fy, (fz0 + fz1) * .5, fw, .12, fz1 - fz0, rim_wood);
    for (int sd : {-1, 1})
      kit.box(wx + sd * (fw * .48), fy + .12, (fz0 + fz1) * .5, .10, .38, fz1 - fz0, dark_wood);
    // Support trestles under the flume.
    for (double tz : {fz0 + .5, (fz0 + fz1) * .5})
      for (int sd : {-1, 1})
        kit.box(wx + sd * (fw * .38), -1.0, tz, .18, fy + 1.0, .18, dark_wood);
    // Water surface inside the flume + falling sheet onto the wheel.
    kit.mat = m_glass;
    kit.box(wx, fy + .14, (fz0 + fz1) * .5, fw * .78, .18, fz1 - fz0 - .1, water_col);
    kit.box(wx, wy + R * .25, fz1 - .1, fw * .64, R * .85, .18, water_col);
  }
  if (solid) return {};
  Mesh m = kit.b.done("");
  m.double_sided = true;
  return m;
}

std::vector<Pane> panes(const Site& b, bool doors) {
  std::vector<Pane> out;
  if (b.type == "tower" || b.type == "keep") {
    for (int f = 0; f < b.floors; ++f)
      for (int s : {-1, 1})
        for (int t : {-1, 1}) out.push_back({{s * b.w * .315, 1.52 + f * 2.25, t * (b.d / 2 + .1)}, {0, 0, double(t)}, .26, .34, f, false});
  } else if (const Kind* k = is_fort(b.type) ? nullptr : kind_of(b.type)) {
    const Style& s = kStyles[std::max(0, style_index(b.style))];
    const auto masses = masses_of(b);
    for (size_t mi = 0; mi < masses.size(); ++mi) {
      const Mass& m = masses[mi];
      const Faces fc{m.cx, m.cz, m.w, m.d};
      for (const Opening& o : plan_for_mass(*k, s, masses, mi).open) {
        if (o.kind == 1 && !doors) continue;
        const P3 at = fc.at(o.face, o.u, o.y + o.h / 2, (o.kind == 2 ? .04 : .035) - kPanelInset), on = fc.at(o.face, o.u, o.y + o.h / 2, 1.0 - kPanelInset);
        const double l = std::hypot(on[0] - at[0], on[2] - at[2]);
        out.push_back({at, {(on[0] - at[0]) / l, 0, (on[2] - at[2]) / l}, o.w / 2, o.h / 2, o.floor, o.kind == 2});
      }
    }
  }
  return out;
}

// Fortification pieces: keep, tower, gate, wall, well.
struct Facade {
  uint32_t plaster, wood, roof, shade, accent;
};

const Facade kFacades[] = {{0xffe2ad, 0x633f32, 0xb94d31, 0x85352d, 0x43887b},
                           {0xe5ded1, 0x595568, 0x416795, 0x2a405f, 0xb74b45},
                           {0xfff4d8, 0x634234, 0x31867a, 0x1b5757, 0xe1aa43}};

Mesh fortification(const Site& b, SolidParts* solid) {
  const Facade& f = kFacades[std::clamp(b.theme, 0, 2)];
  const uint32_t plaster = f.plaster, wood = f.wood, roof = f.roof, shade = f.shade, accent = f.accent;
  const uint32_t stone = 0xa79480, trim = 0xe1ceb1, dark = 0x392b32, glass = 0x3b3a42;
  const double w = b.w, d = b.d;
  const int floors = b.floors;
  Kit kit;
  kit.solid = solid;
  auto face = [&](P3 a, P3 bb, P3 c, uint32_t color, const P3* e = nullptr) {
    if (e) kit.quad(a, bb, c, *e, color);
    else kit.tri(a, bb, c, color);
  };
  auto box = [&](double x, double y, double z, double width, double height, double depth, uint32_t color) {
    kit.box(x, y, z, width, height, depth, color);
  };
  auto spire = [&](double x, double y, double z, double r, double h) {
    P3 peak = {x, y + h, z};
    auto corner = [&](int i) { return P3{x + std::sin(i * M_PI / 4) * r, y, z + std::cos(i * M_PI / 4) * r}; };
    for (int i = 0; i < 8; ++i) face(corner(i), corner(i + 1), peak, i % 2 ? roof : shade);
    box(x, y + h - .1, z, .07, 1, .07, wood);
    face({x, y + h + .85, z}, {x + .86, y + h + .64, z}, {x, y + h + .35, z}, accent);
  };
  auto gable = [&](double y, double rise) {
    for (int side : {-1, 1}) {
      double edge = side * d / 2;
      face({-w / 2, y, edge}, {w / 2, y, edge}, {0, y + rise, edge}, plaster);
      double end = side * (w / 2 + .42), z = d / 2 + .43;
      P3 e1 = {end, y - .25, -z};
      face({0, y + rise + .18, -z}, {0, y + rise + .18, z}, {end, y - .25, z}, roof, &e1);
    }
    box(0, y + rise + .12, 0, .24, .16, d + 1.05, shade);
  };
  auto windows = [&](double y) {
    for (int s : {-1, 1})
      for (int t : {-1, 1}) {
        box(s * w * .315, y + .73, t * d / 2, .73, .99, .16, wood);
        box(s * w * .315, y + .86, t * (d / 2 + .05), .52, .68, .1, glass);
      }
  };
  const double h = .32 + 2.25 * floors;
  const std::string& type = b.type;
  if (type == "well") {
    box(0, -1, 0, w, .98, d, stone);
    for (int s : {-1, 1}) {
      box(0, 0, s * d * .43, w, .77, d * .14, trim);
      box(s * w * .43, 0, 0, w * .14, .77, d * .74, stone);
      box(s * w * .4, .65, 0, .14, 1.46, .16, wood);
    }
    box(0, .46, 0, w * .77, .07, d * .77, 0x308790);
    gable(2, .67);
  } else if (type == "gate") {
    for (int s : {-1, 1}) {
      box(s * w * .35, -1, 0, w * .3, h + 1, d, stone);
      box(s * w * .35, h - .27, 0, w * .32, .28, d + .18, trim);
      spire(s * w * .35, h, 0, std::min(w * .24, d * .75), 2);
      box(s * w * .35, 1.4, d * .5, .48, 1.8, .09, accent);
    }
    box(0, h * .65, 0, w * .46, h * .35, d * .86, plaster);
    box(0, h - .06, 0, w * .48, .21, d, trim);
  } else if (type == "wall") {
    box(0, -1, 0, w, h + 1, d, stone);
    box(0, h - .26, 0, w, .27, d + .27, trim);
    int count = std::max(2, int(std::lround(w / .96)));
    for (int i = 0; i < count; ++i) box((i + .5) * w / count - w / 2, h, 0, w / count * .56, .59, d, stone);
  } else {  // tower, keep
    box(0, -1, 0, w + .1, 1.42, d + .1, stone);
    box(0, .35, 0, w, h - .35, d, 0xc8bdb0);
    for (int i = 0; i < floors; ++i) {
      double y = .32 + i * 2.25;
      box(0, y, 0, w + .19, .17, d + .19, trim);
      windows(y);
    }
    box(0, .2, d / 2, 1.18, 1.94, .26, wood);
    box(0, .21, d / 2 + .1, .94, 1.76, .11, dark);
    box(0, h - .19, 0, w + .28, .22, d + .28, wood);
    if (type == "tower") {
      box(0, h, 0, w + .36, .38, d + .36, trim);
      spire(0, h + .35, 0, std::hypot(w, d) * .56, 3);
    } else {
      gable(h, std::min(2.7, w * .36));
      for (int s : {-1, 1}) {
        double x = s * (w / 2 - .65), z = d / 2 - .7;
        box(x, 0, z, 1.82, h + 1.55, 1.86, trim);
        box(x, h + .38, z + .94, .32, .76, .11, dark);
        spire(x, h + 1.55, z, 1.55, 2.83);
      }
    }
  }
  if (solid) return {};
  Mesh m = kit.b.done("");
  m.double_sided = true;
  return m;
}

}  // namespace tessera::settlement
