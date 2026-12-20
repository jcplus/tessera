// Building geometry from the facade plan, and fortification pieces.
#include <algorithm>
#include <cmath>

#include "settlement.hpp"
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
Frame frame_of(const Site& b, const Kind& k, const Style& s) {
  const bool plain = std::string(k.id) == "barn" || std::string(k.id) == "chapel";
  Frame f;
  f.roof = k.flat ? kFlat : plain ? kGable : s.roof_kind;
  f.pitch = s.roof_kind == kFlat ? .45 : s.pitch;
  f.along_x = f.roof == kHip ? b.w >= b.d : !plain;
  f.l = f.along_x ? b.w : b.d, f.a = f.along_x ? b.d : b.w;
  return f;
}
}  // namespace

bool flue(const Site& b, P3& mouth) {
  const Kind* k = is_fort(b.type) ? nullptr : kind_of(b.type);
  if (!k || !k->home) return false;
  const Style& s = kStyles[std::max(0, style_index(b.style))];
  const Frame f = frame_of(b, *k, s);
  if (f.roof == kFlat) return false;
  const double l = f.l * .28, a = -f.a * .18, top = plan_of(*k, s, b.w, b.d, b.floors).height + f.pitch * f.a / 2 + .9;
  mouth = f.along_x ? P3{l, top, a} : P3{a, top, l};
  return true;
}

Mesh building(const Site& b, SolidParts* solid) {
  const Kind& k = *kind_of(b.type);
  const Style& s = kStyles[std::max(0, style_index(b.style))];
  const std::string id = k.id;
  const bool barn = id == "barn", chapel = id == "chapel", office = id == "office", shop = id == "shop";
  const double w = b.w, d = b.d;
  Plan p = plan_of(k, s, w, d, b.floors);
  const double H = p.height;
  Kit kit;
  kit.solid = solid;
  Faces fc{w, d};
  uint32_t wall = barn ? barn_wall(s) : s.wall, upper = barn ? wall : s.upper;
  kit.box(0, -1.5, 0, w + .24, 1.8, d + .24, s.base, MeshBuilder::kNoBottom);  // foundation, its top 0.3 above the ground
  double y1 = floor_y(k, 1);
  if (upper != wall && b.floors >= 2) {
    walls(kit, fc, p, .3, y1, wall);
    walls(kit, fc, p, y1, H, upper);
  } else walls(kit, fc, p, .3, H, wall);
  bool collision = false;
#ifdef TESSERA_WITH_MANIFOLD
  collision = solid && solid->collision;
#endif
  if (!office || collision)
    for (int f = 1; f < b.floors; ++f) kit.box(0, floor_y(k, f) - .09, 0, w + .1, .16, d + .1, s.trim);
  if (std::string(s.id) == "nordic" || barn)
    for (int x : {-1, 1})
      for (int z : {-1, 1}) kit.box(x * (w / 2 - .06), .3, z * (d / 2 - .06), .2, H - .3, .2, s.trim, MeshBuilder::kNoBottom);
  double shutter = s.shutters && k.home && !k.flat ? .5 : 0;
  for (const Opening& o : p.open) {
    double u0 = o.u - o.w / 2, u1 = o.u + o.w / 2;
    double len = o.face < 2 ? w : d;
    // The structural mesh keeps the cut reveals and step, not the door leaf or glass.
    if (o.kind == 1) {
      kit.box(o.u, 0, d / 2 + .35, o.w + .7, .3, .7, s.base, MeshBuilder::kNoBottom);
      if (collision) continue;
      fc.rect(kit, o.face, u0 - .12, u1 + .12, o.y, o.y + o.h + .12, .02 - kPanelInset, s.trim);
      fc.rect(kit, o.face, u0, u1, o.y, o.y + o.h, .045 - kPanelInset, s.door);
      if (o.w > 1.5) fc.rect(kit, o.face, o.u - .04, o.u + .04, o.y, o.y + o.h, .055 - kPanelInset, s.trim);
    } else if (o.kind == 2) {
      if (collision && !shop) continue;
      if (!collision) {
        fc.rect(kit, o.face, u0 - .1, u1 + .1, o.y - .1, o.y + o.h + .1, .02 - kPanelInset, office ? s.trim : 0x3a3a3c);
        fc.rect(kit, o.face, u0, u1, o.y, o.y + o.h, .04 - kPanelInset, s.glass);
      }
      if (shop) {
        P3 a = fc.at(o.face, u0 - .1, o.y + o.h + .45, .02), bb = fc.at(o.face, u1 + .1, o.y + o.h + .45, .02);
        P3 c = fc.at(o.face, u1 + .1, o.y + o.h + .05, 1.1), e = fc.at(o.face, u0 - .1, o.y + o.h + .05, 1.1);
        kit.quad(a, bb, c, e, s.shutter);
      }
    } else {
      if (collision) continue;
      if (!office) fc.rect(kit, o.face, u0 - .08, u1 + .08, o.y - .08, o.y + o.h + .08, .02 - kPanelInset, s.trim);
      fc.rect(kit, o.face, u0, u1, o.y, o.y + o.h, .035 - kPanelInset, s.glass);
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
  const Frame frame = frame_of(b, k, s);
  const Roof roof = frame.roof;
  const double pitch = frame.pitch, L = frame.l, A = frame.a;
  const bool along_x = frame.along_x;
  auto pt = [&](double l, double y, double a) -> P3 { return along_x ? P3{l, y, a} : P3{a, y, l}; };
  double top = H;
  if (roof == kGable) {
    double e = std::max(.25, s.eave), g = std::min(e, .5), r = pitch * A / 2, yE = H - e * pitch;
    top = H + r;
    for (int sd : {-1, 1}) {
      double a = sd * (A / 2 + e);
      kit.quad(pt(-L / 2 - g, yE, a), pt(L / 2 + g, yE, a), pt(L / 2 + g, top, 0), pt(-L / 2 - g, top, 0), s.roof);
      kit.quad(pt(-L / 2 - g, yE - .2, a), pt(L / 2 + g, yE - .2, a), pt(L / 2 + g, yE, a), pt(-L / 2 - g, yE, a), s.trim);
      kit.tri(pt(sd * L / 2, H, -A / 2), pt(sd * L / 2, H, A / 2), pt(sd * L / 2, top - .05, 0), upper);
    }
    P3 c = pt(0, 0, 0);
    kit.box(c[0], top - .12, c[2], along_x ? L + 2 * g : .3, .24, along_x ? .3 : L + 2 * g, s.roof);
  } else if (roof == kHip) {
    double e = std::max(.25, s.eave), r = pitch * A / 2, yE = H - e * pitch, ridge = (L - A) / 2;
    top = H + r;
    for (int sd : {-1, 1}) {
      double a = sd * (A / 2 + e);
      kit.quad(pt(-L / 2 - e, yE, a), pt(L / 2 + e, yE, a), pt(ridge, top, 0), pt(-ridge, top, 0), s.roof);
      kit.tri(pt(sd * (L / 2 + e), yE, -(A / 2 + e)), pt(sd * (L / 2 + e), yE, A / 2 + e), pt(sd * ridge, top, 0), s.roof);
      kit.quad(pt(-L / 2 - e, yE - .18, a), pt(L / 2 + e, yE - .18, a), pt(L / 2 + e, yE, a), pt(-L / 2 - e, yE, a), s.trim);
    }
  } else {
    uint32_t parapet = std::string(s.id) == "desert" ? s.wall : s.trim;
    kit.box(0, H - .05, 0, w, .2, d, s.roof, MeshBuilder::kNoBottom);
    for (int sd : {-1, 1}) {
      kit.box(0, H, sd * (d / 2 - .12), w, .8, .24, parapet, MeshBuilder::kNoBottom);
      kit.box(sd * (w / 2 - .12), H, 0, .24, .8, d, parapet, MeshBuilder::kNoBottom);
    }
    if (k.flat) kit.box(w * .12, H + .15, -d * .1, w * .3, office ? 2.6 : 1.8, d * .3, 0x9a9a9a, MeshBuilder::kNoBottom);
  }
  if (P3 mouth; flue(b, mouth)) {  // chimney
    double y0 = top - pitch * A * .18 - .4;
    kit.box(mouth[0], y0, mouth[2], .6, mouth[1] - y0, .6, 0x8c6c5c, MeshBuilder::kNoBottom);
  }
  if (chapel) {  // steeple over the back
    P3 c = pt(-L / 2 + 1.7, 0, 0);
    double t = top + 2.5;
    kit.box(c[0], .3, c[2], 3.2, t - .3, 3.2, wall, MeshBuilder::kNoBottom | MeshBuilder::kNoTop);
    P3 apex{c[0], t + 5.5, c[2]};
    P3 q[4] = {{c[0] - 1.8, t, c[2] - 1.8}, {c[0] + 1.8, t, c[2] - 1.8}, {c[0] + 1.8, t, c[2] + 1.8}, {c[0] - 1.8, t, c[2] + 1.8}};
    for (int i = 0; i < 4; ++i) kit.tri(q[i], q[(i + 1) % 4], apex, s.roof);
    kit.box(c[0], t + 5.4, c[2], .12, 1.3, .12, s.trim);
    kit.box(c[0], t + 6.2, c[2], .7, .12, .12, s.trim);
  }
  if (s.balcony && k.home && !k.party && b.floors >= 2) {
    double y = floor_y(k, 1);
    kit.box(0, y - .15, d / 2 + .6, w * .8, .15, 1.2, s.upper);
    kit.box(0, y, d / 2 + 1.16, w * .8, 1.0, .08, s.upper);
    for (int sd : {-1, 1}) kit.box(sd * w * .4, y, d / 2 + .6, .08, 1.0, 1.2, s.upper);
  }
  if (id == "apartment") kit.box(p.door_u, .3 + k.door_h + .15, d / 2 + .6, k.door_w + 1.2, .15, 1.2, s.trim);
  if (id == "inn") {
    double x = p.door_u + k.door_w / 2 + .9;
    kit.box(x, 3.0, d / 2 + .5, .1, .1, 1.0, s.door);
    kit.box(x, 2.3, d / 2 + .75, .06, .65, .8, s.shutter);
  }
  if (solid) return {};
  Mesh m = kit.b.done("");
  m.double_sided = true;
  return m;
}

std::vector<Pane> panes(const Site& b) {
  std::vector<Pane> out;
  const Faces fc{b.w, b.d};
  if (b.type == "tower" || b.type == "keep") {
    for (int f = 0; f < b.floors; ++f)
      for (int s : {-1, 1})
        for (int t : {-1, 1}) out.push_back({{s * b.w * .315, 1.52 + f * 2.25, t * (b.d / 2 + .1)}, {0, 0, double(t)}, .26, .34, f, false});
  } else if (const Kind* k = is_fort(b.type) ? nullptr : kind_of(b.type)) {
    const Style& s = kStyles[std::max(0, style_index(b.style))];
    for (const Opening& o : plan_of(*k, s, b.w, b.d, b.floors).open) {
      if (o.kind == 1) continue;
      const P3 at = fc.at(o.face, o.u, o.y + o.h / 2, (o.kind == 2 ? .04 : .035) - kPanelInset), on = fc.at(o.face, o.u, o.y + o.h / 2, 1.0 - kPanelInset);
      const double l = std::hypot(on[0] - at[0], on[2] - at[2]);
      out.push_back({at, {(on[0] - at[0]) / l, 0, (on[2] - at[2]) / l}, o.w / 2, o.h / 2, o.floor, o.kind == 2});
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
