// Larva archetype: legless grubs. A sack of skin in rings of folds on one row
// of joints; length, girth, folds and how it curls make the kind. It lies
// along Z with its middle at the origin and its back up. Bends run along the
// joints, and swellings run along the skin as a wave. Now and then something
// pushes out from within, and slime runs down over it.
#include <algorithm>
#include <cmath>

#include "rig.hpp"

namespace tessera::body {

namespace {

constexpr int kSide = 4;        // joints to each side of the middle one
constexpr double kWaves = 1.5;  // swellings along the body at one time

double pitch_of(const Design& d) { return d.get("length") / (2 * kSide + 1); }

Rig larva_rig(const Design& d) {
  Rig r;
  const double step = pitch_of(d);
  const int mid = r.add("middle", -1, {0, 0, 0});
  for (double s : {1., -1.})
    for (int k = 1, parent = mid; k <= kSide; ++k) parent = r.add((s > 0 ? "fore" : "hind") + std::to_string(k), parent, {0, 0, s * (k - .5) * step});
  return r;
}

constexpr int kStrides = 4;  // in one round of crawling
constexpr int kKnots = 6;    // places where it bulges by itself

// The bigger it is, the slower it goes.
std::vector<ClipSpec> larva_clips(const Design& d, const Rig&) {
  const double t = std::sqrt(d.get("length"));
  return {{"idle", 3.4 * t, 32}, {"writhe", 2.2 * t, 96}, {"crawl", kStrides * 1.05 * t, 96}, {"roll", 2.4 * t, 48}};
}

// 1 within `wide` of a share of the clip, falling off smoothly to both sides.
double around(double p, double at, double wide) { return eased(1 - std::fabs(p - at) / wide); }

Frame larva_motion(const Design& d, const Rig& r, const std::string& clip, double p) {
  Frame f;
  f.rot.assign(r.bones.size(), Q{});
  const bool moves = clip == "crawl" || clip == "roll";
  // Crawling and rolling start and end as writhing does, so that one passes into the other.
  const double much = clip == "idle" ? .22 : 1, leaves = moves ? eased(std::min(p, 1 - p) * 7) : 0, a = moves ? 0 : p * kTau;
  const double curl = d.get("curl") * .24, arch = d.get("arch") * .24;
  // A cramp takes hold of it once a round: drawn together at once, shaking, let go slowly.
  const double cramp = clip == "writhe" ? eased((p - .56) / .035) * (1 - eased((p - .64) / .16)) : 0;
  for (int k = 1; k <= kSide; ++k)
    for (int s : {1, -1}) {
      const double c = s * k;
      double side = curl + much * (.10 * std::sin(a - c * .8) + .055 * std::sin(2 * a + c * .55 + 1.3));
      double down = arch + much * (.085 * std::sin(a - c * .65 + 2.1) + .05 * std::sin(3 * a - c * .9 + .4));
      double twist = much * .035 * std::sin(a + c * .4 + .9);
      const double shake = cramp * std::sin(p * kTau * 24 + c * 1.9);
      side += cramp * (c > 0 ? .16 : -.05) + .035 * shake, down += cramp * (.10 + .05 * (k & 1)) + .03 * shake, twist += cramp * .07 * s;
      if (clip == "crawl") {
        // A hump goes from the hind end to the head, once for every stride.
        const double at = -6 + 12 * std::fmod(p * kStrides, 1), q = (c - at) * (c - at);
        side += leaves * (curl * .35 + .05 * std::sin(p * kTau + c * .5) - side), down += leaves * (.30 * (1 - .9 * q) * std::exp(-.55 * q) - .02 - down), twist *= 1 - leaves;
      } else if (clip == "roll") {
        // Bent into a C, by which it turns over.
        side += leaves * (.27 - side), down += leaves * (.06 * std::sin(p * kTau * 2 + c) - down), twist += leaves * (.05 * std::sin(p * kTau * 3 + c) - twist);
      }
      f.rot[size_t(s > 0 ? k : kSide + k)] = yaw(s * side) * tessera::body::pitch(s * down) * roll(s * twist);
    }
  return f;
}

struct Point { V3 at; double deep; };  // deep: 0 on a fold .. 1 in the crease

// A place on the skin; t runs -1..1 from the hind end to the head, a round it.
Point skin_at(const Design& d, double t, double a) {
  const double L = d.get("length"), R = d.get("girth") * L / 2, folds = d.get("folds"), crease = d.get("crease"), wrinkle = d.get("wrinkle");
  const V3 out{std::cos(a), std::sin(a), 0};
  // Blunt at both ends, slimmer to the head.
  const double shape = std::pow(std::max(0., 1 - std::pow(std::fabs(t), 2.5)), .52) * (1 - d.get("taper") * .34 * (t + .35) * (t > -.35 ? 1 : .3));
  // Rings that wander, run together and split on their way round.
  const V3 q{out.x * 1.15, out.y * 1.15, t / d.get("girth")};
  const double wander = (noise3(q * 1.5 + V3{3.1, 8.2, 1.7}) - .5) * .9 + (noise3(q * 3.7 + V3{9.4, 2.6, 5.5}) - .5) * .3;
  const double turn = folds * (t + 1) / 2 + wander;
  const double ring = std::pow(std::fabs(std::sin(turn * kTau / 2)), .62);
  const double half = std::pow(std::fabs(std::sin(turn * kTau + 1.1)), .8), some = clamp((noise3(q * 1.9 + V3{5.5, 1.2, 7.7}) - .38) * 4, 0, 1);
  // Small creases, longer round the body than along it, and dents between them.
  const V3 w{q.x * 2.1, q.y * 2.1, q.z * 8.5};
  const double thin = 1 - std::fabs(2 * noise3(w + V3{wander * 2, 0, 0}) - 1), finer = 1 - std::fabs(2 * noise3(w * 2.3 + V3{4, 7, 1}) - 1), lumps = noise3(q * 3.1 + V3{1, 5, 9});
  const double sunk = crease * (.21 * (1 - ring) + .06 * some * (1 - half)) + wrinkle * (.05 * thin * thin + .024 * finer * finer) - wrinkle * .1 * (lumps - .5);
  const double r = R * shape * (1 - sunk);
  // Lobes hang over their creases a little, to the hind end.
  const double z = t * L / 2 - crease * .16 * L / folds * std::sin(turn * kTau) * shape;
  V3 at{out.x * r, out.y * r, z};
  if (at.y < 0) at.y *= .86;
  return {at, clamp(crease * ((1 - ring) * 1.15 + .35 * some * (1 - half)) + wrinkle * .45 * thin * thin * thin, 0, 1)};
}

std::vector<V3> normals_of(const std::vector<V3>& at, const std::vector<uint32_t>& tris) {
  std::vector<V3> n(at.size());
  for (size_t i = 0; i + 2 < tris.size(); i += 3) {
    const V3 a = at[tris[i]], b = at[tris[i + 1]], c = at[tris[i + 2]], f = cross(b - a, c - a);
    for (int k = 0; k < 3; ++k) n[tris[i + size_t(k)]] = n[tris[i + size_t(k)]] + f;
  }
  for (V3& v : n) v = unit(v);
  return n;
}

// Its skin is a net of rings from the hind end to the head, with a point at each end.
int rows_of(const Design& d, int level) { return int((level == 0 ? 15 : level == 1 ? 9 : 5) * d.get("folds")); }
int cols_of(int level) { return level == 0 ? 120 : level == 1 ? 64 : 28; }

Mesh larva_skin(const Design& d, int level) {
  const double L = d.get("length"), R = d.get("girth") * L / 2, step = pitch_of(d);
  const int rows = rows_of(d, level), cols = cols_of(level);
  std::vector<V3> at;
  std::vector<double> deep, along;
  std::vector<uint32_t> tris;
  // Rows lie closer where the ends close; one point at each end.
  const auto put = [&](double t, double a) {
    const Point p = skin_at(d, t, a);
    at.push_back(p.at), deep.push_back(p.deep), along.push_back(t);
  };
  put(-1, 0);
  for (int j = 1; j < rows; ++j)
    for (int i = 0; i < cols; ++i) {
      const double e = 2. * j / rows - 1, t = .45 * e + .55 * std::sin(e * kTau / 4);
      put(t, i * kTau / cols);
    }
  put(1, 0);
  const auto id = [&](int j, int i) { return uint32_t(1 + (j - 1) * cols + i % cols); };
  const uint32_t last = uint32_t(at.size() - 1);
  for (int i = 0; i < cols; ++i) {
    tris.insert(tris.end(), {0u, id(1, i + 1), id(1, i)});
    for (int j = 1; j + 1 < rows; ++j) tris.insert(tris.end(), {id(j, i), id(j, i + 1), id(j + 1, i + 1), id(j, i), id(j + 1, i + 1), id(j + 1, i)});
    tris.insert(tris.end(), {last, id(rows - 1, i), id(rows - 1, i + 1)});
  }
  const std::vector<V3> normal = normals_of(at, tris);

  Mesh m;
  auto skin = std::make_shared<Skin>();
  const auto rgb = [&](const char* region) {
    const uint32_t c = d.color(region);
    const auto one = [&](int shift) { return std::pow(((c >> shift) & 255) / 255., 2.2); };
    return V3{one(16), one(8), one(0)};
  };
  const V3 pale = rgb("base"), dark = rgb("crease"), under = rgb("belly");
  for (size_t v = 0; v < at.size(); ++v) {
    const V3 p = at[v], n = normal[v];
    m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)});
    m.normals.insert(m.normals.end(), {float(n.x), float(n.y), float(n.z)});
    const double low = clamp(-p.y / R * 1.4 - .3, 0, 1), stain = clamp((noise3(p * (2.2 / R) + V3{2, 2, 2}) - .5) * 1.5, 0, .35);
    V3 c = pale * (1 - low) + under * low;
    c = c * (1 - stain * .5) + dark * (stain * .5);
    c = c * (1 - deep[v]) + dark * deep[v];
    m.colors.insert(m.colors.end(), {float(c.x), float(c.y), float(c.z)});
    // Between the middles of two lengths it goes with both.
    const double s = clamp(p.z / step, -kSide, kSide), far = std::fabs(s);
    const int k = std::min(int(far), kSide - 1);
    const double u = far - k, w = u * u * (3 - 2 * u);
    const auto joint = [&](int i) { return uint16_t(i == 0 ? 0 : s > 0 ? i : kSide + i); };
    skin->joint_ids.insert(skin->joint_ids.end(), {joint(k), joint(k + 1), uint16_t(0), uint16_t(0)});
    skin->weights.insert(skin->weights.end(), {float(1 - w), float(w), 0.f, 0.f});
  }
  m.indices = tris;
  // A wave of swelling is four standing ones, a quarter apart, each up or none.
  const double much = d.get("swell") * .13;
  for (int q = 0; q < 4; ++q) {
    Morph h;
    h.name = "swell" + std::to_string(q);
    std::vector<V3> to = at;
    for (size_t v = 0; v < at.size(); ++v) {
      const double x = along[v] * kWaves * kTau / 2 - q * kTau / 4, ends = 1 - std::pow(std::fabs(along[v]), 4);
      to[v].x *= 1 + much * ends * std::cos(x), to[v].y *= 1 + much * ends * std::cos(x);
      to[v].z -= much * .55 * L / (kWaves * kTau) * ends * std::sin(x);  // thick where the skin is drawn together
    }
    const std::vector<V3> n = normals_of(to, tris);
    for (size_t v = 0; v < at.size(); ++v) {
      const V3 by = to[v] - at[v], turn = n[v] - normal[v];
      h.at.push_back(uint32_t(v));
      h.move.insert(h.move.end(), {float(by.x), float(by.y), float(by.z)}), h.turn.insert(h.turn.end(), {float(turn.x), float(turn.y), float(turn.z)});
    }
    skin->morphs.push_back(std::move(h));
  }
  // Lumps that come and go under the skin, each to one side.
  for (int q = 0; q < kKnots; ++q) {
    Morph h;
    h.name = "knot" + std::to_string(q);
    const double t = -.74 + 1.5 * q / (kKnots - 1), round = 2.4 * q + .6, wide = .17 + .05 * (q % 3);
    const V3 way{std::cos(round), std::sin(round), 0};
    std::vector<V3> to = at;
    std::vector<char> hit(at.size(), 0);
    for (size_t v = 0; v < at.size(); ++v) {
      const V3 out = unit(V3{at[v].x, at[v].y, 0});
      const double u = (along[v] - t) / wide * d.get("girth") / .4, w = (1 - dot(out, way)) / .32, by = std::exp(-u * u - w * w);
      if (by > .01) to[v] = at[v] + normal[v] * (by * d.get("swell") * .3 * R), hit[v] = 1;
    }
    const std::vector<V3> n = normals_of(to, tris);
    for (size_t v = 0; v < at.size(); ++v) {
      if (!hit[v]) continue;
      const V3 by = to[v] - at[v], turn = n[v] - normal[v];
      h.at.push_back(uint32_t(v));
      h.move.insert(h.move.end(), {float(by.x), float(by.y), float(by.z)}), h.turn.insert(h.turn.end(), {float(turn.x), float(turn.y), float(turn.z)});
    }
    skin->morphs.push_back(std::move(h));
  }
  // Drawn together: shorter and thicker, its folds pressed on each other.
  // Then its mouth, at the head or, for one that hangs by that, at the other
  // end: the tip goes in and a lip comes up round it.
  for (int q = 0; q < 3; ++q) {
    Morph h;
    h.name = q == 0 ? "draw" : q == 1 ? "gape" : "gape_hind";
    std::vector<V3> to = at;
    std::vector<char> hit(at.size(), q == 0);
    for (size_t v = 0; v < at.size(); ++v) {
      if (q == 0) {
        const double t = along[v], mid = 1 - t * t;
        to[v].z *= .74, to[v].x *= 1 + .30 * mid, to[v].y *= 1 + .26 * mid;
        continue;
      }
      const double s = q == 1 ? 1 : -1, t = along[v] * s;
      if (t < .80) continue;
      const double u = (t - .80) / .20, lip = std::exp(-(u - .55) * (u - .55) / .035), hole = eased((u - .55) / .4);
      to[v].x *= 1 + .55 * lip + .9 * hole, to[v].y *= 1 + .55 * lip + .9 * hole;
      to[v].z += s * L * (.028 * lip - .10 * hole), hit[v] = 1;
    }
    const std::vector<V3> n = normals_of(to, tris);
    for (size_t v = 0; v < at.size(); ++v) {
      if (!hit[v]) continue;
      const V3 by = to[v] - at[v], turn = n[v] - normal[v];
      h.at.push_back(uint32_t(v));
      h.move.insert(h.move.end(), {float(by.x), float(by.y), float(by.z)}), h.turn.insert(h.turn.end(), {float(turn.x), float(turn.y), float(turn.z)});
    }
    skin->morphs.push_back(std::move(h));
  }
  skin->joints = joints_of(larva_rig(d));
  m.skin = skin;
  m.material = {.62f, 0, .18f, .45f};
  return m;
}

}  // namespace

std::vector<float> swell(const Design& d, double phase, double clock, V3 strain) {
  if (d.type != "larva") return {};
  std::vector<float> w;
  for (int q = 0; q < 4; ++q) w.push_back(float(std::max(0., std::cos((2 * phase - q * .25) * kTau))));
  // Each knot at its own times: out quickly, trembling, and back.
  const double t = clock / std::sqrt(d.get("length"));
  for (int q = 0; q < kKnots; ++q) {
    const double up = clamp((noise3({t * .55 + q * 13.7, q * 5.3 + d.get("length"), 2.5}) - .56) * 5, 0, 1);
    w.push_back(float(eased(up) * (.88 + .12 * std::sin(t * 21 + q * 2.2))));
  }
  for (double s : {strain.x, strain.y, strain.z}) w.push_back(float(clamp(s, 0, 1)));
  return w;
}

Travel travel(const Design& d, const std::string& clip, double phase) {
  Travel t;
  if (d.type != "larva") return t;
  const double whole = std::sqrt(d.get("length")) * (clip == "crawl" ? kStrides * 1.05 : 2.4), on = eased(std::min(phase, 1 - phase) * 7);
  // It goes ahead as the hump lets down behind the head, and nearly stands in between.
  if (clip == "crawl") t.ahead = .17 * d.get("length") * kStrides / whole * on * (1 + .85 * std::sin(phase * kStrides * kTau - 1.2));
  if (clip == "roll") t.over = kTau / whole * on * 1.12;
  return t;
}

// Slime comes out along the back and runs down as a sheet that ends in
// fingers: how far it has come differs from lane to lane, and the end of each
// is thick. Beads run down the lanes and on past their ends.
// With a film given, that says how much there is where; the lanes only shape its edge.
double Film::at(double turn, double t) const {
  const double x = turn / kTau * round - .5, y = clamp((t + 1) / 2 * along - .5, 0, along - 1.0001);
  const int i = int(std::floor(x)), j = int(y);
  const double u = eased(x - i), v = eased(y - j);
  const auto cell = [&](int a, int b) { return double(deep[size_t(std::min(b, along - 1) * round + ((a % round) + round) % round)]); };
  return ((cell(i, j) * (1 - u) + cell(i + 1, j) * u) * (1 - v) + (cell(i, j + 1) * (1 - u) + cell(i + 1, j + 1) * u) * v) / full;
}

void Slime::run(Mesh& m, const Design& d, int level, V3 way, double much, double clock, const Film* film) {
  if (d.type != "larva" || !(much > 0)) return;
  const int rows = rows_of(d, level), cols = cols_of(level);
  const size_t count = m.positions.size() / 3;
  const double L = d.get("length"), R = d.get("girth") * L / 2;
  const auto place = [&](size_t v) { return V3{m.positions[v * 3], m.positions[v * 3 + 1], m.positions[v * 3 + 2]}; };
  way = unit(way);
  if (count != ahead_.size() || dot(way, down_) < .996) {
    down_ = way, ahead_.resize(count), lane_.resize(count), low_.resize(count);
    const double tall = std::fabs(way.z) * L / 2 + std::sqrt(std::max(0., 1 - way.z * way.z)) * R;
    for (size_t v = 0; v < count; ++v) {
      const V3 p = place(v);
      const double s = dot(p, way) / tall;  // -1 at the top .. 1 at the bottom
      const V3 q = (p - way * dot(p, way)) * (1 / R) + V3{L, 1.7, 3.1};
      const double broad = noise3(q * 1.5 + way * (s * .5)), fine = noise3(q * 5.2 + way * (s * .7)), thread = noise3(q * 12 + way * (s * .9));
      ahead_[v] = float(-.55 + 2.1 * (broad - .3) + 1.25 * (fine - .5) + .5 * (thread - .5) - s);
      lane_[v] = float(fine * .65 + thread * .35), low_[v] = float(s + broad * 3);
    }
  }
  std::vector<float>& h = m.film;
  h.assign(count, 0);
  const double crept = (much - .6) * 1.6, beat = clock * .35 / std::sqrt(L);
  for (size_t v = 0; v < count; ++v) {
    double e = ahead_[v] + crept, room = 1;
    if (film) {
      const V3 p = place(v);
      const double there = film->at(std::atan2(p.y, p.x), p.z / (L / 2));
      e = (there - .16) * 1.5 + (lane_[v] - .5) * .9, room = clamp(.35 + there, .35, 1.25);
    }
    const double sheet = eased(e / .10), rim = std::exp(-(e - .07) * (e - .07) / .005);
    const double lane = eased((lane_[v] - .52) / .10), t = low_[v] * .8 - beat * (.6 + lane_[v]), bead = std::pow(.5 + .5 * std::sin(t * kTau), 6);
    const double past = lane * eased((e + 1.1) / .5);  // what the lane leaves behind it below the sheet
    h[v] = float(clamp(room * (std::max(sheet * (.42 + .22 * lane) + .34 * rim, past * .30) + past * .38 * bead), 0, 1));
  }
  const double thick = .055 * R;
  const auto id = [&](int j, int i) { return size_t(1 + (j - 1) * cols + (i + cols) % cols); };
  std::vector<float> at = m.positions;
  for (int j = 1; j < rows; ++j)
    for (int i = 0; i < cols; ++i) {
      const size_t v = id(j, i), l = id(j, i - 1), r = id(j, i + 1), b = j > 1 ? id(j - 1, i) : 0, f = j + 1 < rows ? id(j + 1, i) : count - 1;
      const auto lean = [&](size_t x, size_t y) {
        const V3 by = place(y) - place(x);
        return by * (thick * (h[y] - h[x]) / std::max(1e-12, dot(by, by)));
      };
      const V3 n{m.normals[v * 3], m.normals[v * 3 + 1], m.normals[v * 3 + 2]}, up = lean(l, r) + lean(b, f), to = unit(n - (up - n * dot(up, n)));
      const V3 p = place(v) + n * (thick * h[v]);
      at[v * 3] = float(p.x), at[v * 3 + 1] = float(p.y), at[v * 3 + 2] = float(p.z);
      m.normals[v * 3] = float(to.x), m.normals[v * 3 + 1] = float(to.y), m.normals[v * 3 + 2] = float(to.z);
    }
  m.positions = std::move(at);
}

const Kind& larva_kind() {
  static const Kind k{{"larva",
                       {{"length", .04, .005, 120, "body length, metres"},
                        {"girth", .36, .12, .8, "thickness against the length"},
                        {"folds", 12, 4, 24, "rings of folds"},
                        {"crease", .7, 0, 1, "how deep the folds are"},
                        {"wrinkle", .6, 0, 1, "small creases of the skin"},
                        {"taper", .5, 0, 1, "how much slimmer the head end is"},
                        {"curl", .3, -1, 1, "at rest, bent to its left into a C"},
                        {"arch", .2, -1, 1, "at rest, bent down to its belly"},
                        {"swell", .6, 0, 1, "how far it swells as it moves"}},
                       {"base", "belly", "crease"},
                       {{"base", 0xf0ebde}, {"belly", 0xddd2bd}, {"crease", 0x9a8973}}},
                      larva_rig,
                      larva_clips,
                      larva_motion,
                      larva_skin};
  return k;
}

}  // namespace tessera::body
