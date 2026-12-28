// What gives clothes a past: patches with their stitches and dirt; and shoes
// in all their parts, built on the shape of the foot that is in them.
#include "shell.hpp"

namespace tessera::body {
namespace {

constexpr double kTurn = 6.283185307179586;

double dice(int i, int k) {
  const double v = std::sin((i * 7 + k) * 12.9898 + 4.1) * 43758.5453;
  return v - std::floor(v);
}

// What moves the skin at `near` moves a thing that is fixed there.
auto fixed(const Point& near) {
  return [near](Point& p) { p.joint = near.joint, p.weight = near.weight, p.rest = near.rest, p.arm = near.arm, p.leg = near.leg; };
}

// A cord along a line of places.
template <class H>
void cord(Painter& out, const std::vector<V3>& line, double r, Colour c, H hold, const Material& mat, int sides = 5) {
  std::vector<std::vector<V3>> rows;
  V3 up{0, 1, .3};
  for (size_t i = 0; i < line.size(); ++i) {
    const V3 run = unit(line[std::min(i + 1, line.size() - 1)] - line[i ? i - 1 : 0]);
    const V3 a = unit(cross(std::fabs(dot(run, unit(up))) > .95 ? V3{1, 0, 0} : up, run)), b = cross(run, a);
    std::vector<V3> row;
    for (int k = 0; k < sides; ++k) row.push_back(line[i] + a * (r * std::cos(k * kTurn / sides)) + b * (r * std::sin(k * kTurn / sides)));
    rows.push_back(std::move(row));
  }
  loft(out, rows, [&](V3, size_t, size_t) { return c; }, hold, mat);
}

}  // namespace

Colour Mending::soil(const Point& p, Colour c) const {
  if (soiled <= 0) return c;
  const V3& r = p.rest;
  const double low = p.leg > .05 ? .35 + .65 * ramp(p.leg, .6, 1.9) : .30 + .25 * ramp(1.25 - r.y, 0, .3);
  const double bends = std::max(std::exp(-std::pow((p.arm - 1.05) / .22, 2)), std::exp(-std::pow((p.leg - 1.0) / .18, 2))) * .5 + .6 * ramp(p.arm, 1.6, 1.92);
  const double blots = smooth(ramp(noise3(r * 13 + V3{7, 3, 1}) * .65 + noise3(r * 41) * .35, .46, .66)), fine = .75 + .5 * noise3(r * 120);
  const double k = std::clamp(soiled * ((low + bends) * (.35 + .75 * blots)) * fine, 0., .72);
  const double grey = (c.r + c.g + c.b) / 3;
  c = mix(c, {grey, grey, grey}, .25 * soiled);  // washed out
  return mix(c, Colour{.062, .053, .041} * (.7 + .6 * noise3(r * 9)), k);
}

void Mending::sew(Painter& out, const Shell& garment, const std::function<V3(const Point&)>& where, Colour near, int cloth, double s, const Material& mat, int level) const {
  struct Spot { double arm, leg, x, y; V3 face; double wide, high, lean; Colour c; };
  // Where clothes wear through first.
  static const Spot spots[] = {
      {1.05, 0, 1, 0, {0, 0, -1}, .036, .044, .12, {.190, .210, .160}}, {0, 0, -.055, 1.215, {0, 0, 1}, .034, .030, -.22, {.300, .210, .125}},
      {1.45, 0, -1, 0, {0, 0, 1}, .026, .036, .2, {.150, .175, .225}}, {.35, 0, -1, 0, {-.6, .3, .6}, .030, .026, -.3, {.290, .270, .230}},
      {0, 1.0, -1, 0, {0, 0, 1}, .040, .046, .08, {.240, .165, .105}}, {0, .62, 1, 0, {.6, 0, .7}, .032, .038, -.18, {.150, .172, .195}},
  };
  const int count = int(std::lround(patches * std::size(spots)));
  for (int i = 0; i < count; ++i) {
    const Spot& w = spots[i];
    if ((w.leg > 0) != (cloth == 1)) continue;
    // The place on the garment that comes nearest to what is meant.
    const Point* mid = nullptr;
    double best = 1e30;
    for (const Point& p : garment.p) {
      double off;
      if (w.arm > 0 || w.leg > 0) off = (w.x > 0) != (p.rest.x > 0) ? 1e9 : std::fabs((w.arm > 0 ? p.arm : p.leg) - (w.arm > 0 ? w.arm : w.leg)) * 4 - dot(p.n, unit(w.face));
      else off = p.arm > .05 ? 1e9 : std::hypot(p.rest.x - w.x, p.rest.y - w.y) * 40 - dot(p.n, w.face);
      if (off < best) best = off, mid = &p;
    }
    if (!mid || best > 1e8) continue;
    const Point c = *mid;
    const V3 n = c.n, a0 = unit(cross(V3{0, 1, 0}, n)), b0 = cross(n, a0), a = a0 * std::cos(w.lean) + b0 * std::sin(w.lean), b = b0 * std::cos(w.lean) - a0 * std::sin(w.lean);
    const V3 o = where(c);
    const auto flat = [&](const Point& p) { const V3 q = where(p) - o; return V3{dot(q, a) / s, dot(q, b) / s, dot(q, n) / s}; };
    const auto field = [&](const Point& p) {
      const V3 q = flat(p);
      if (dot(p.n, n) < .1 || std::fabs(q.z) > .06) return -.01;
      const double ragged = .0022 * std::sin(q.y * 210 + i) + .0016 * std::sin(q.x * 330 + 2 * i);
      return std::min(w.wide - std::fabs(q.x), w.high - std::fabs(q.y)) + ragged;
    };
    const Shell piece = cut(garment, field);
    if (piece.t.empty()) continue;
    const auto over = [&](const Point& p) { return where(p) + p.n * (.0022 * s); };
    out.add(piece, over, [&](const Point& p, const V3&) {
      const V3 q = flat(p);
      return soil(p, w.c * (.85 + .3 * noise3(p.rest * 60) + .10 * std::sin(q.x * 900) * std::sin(q.y * 900)));
    }, {mat.roughness, 0, .3f, mat.specular}, true);
    out.hem(piece, over, where, w.c * .5, mat);
    if (level) continue;
    // Stitches by hand, over its edge, none like the next.
    const auto on = [&](double x, double y) -> std::pair<V3, const Point*> {
      const Point* k = nullptr;
      V3 at{};
      for (const Tri& t : garment.t) {
        const Point &p = garment.p[t[0]], &q = garment.p[t[1]], &r = garment.p[t[2]];
        if (dot(p.n, n) < .1) continue;
        const V3 A = flat(p), B = flat(q), C = flat(r);
        if (std::fabs(A.z) > .06) continue;
        const double d = (B.x - A.x) * (C.y - A.y) - (C.x - A.x) * (B.y - A.y);
        if (std::fabs(d) < 1e-12) continue;
        const double u = ((x - A.x) * (C.y - A.y) - (C.x - A.x) * (y - A.y)) / d, v = ((B.x - A.x) * (y - A.y) - (x - A.x) * (B.y - A.y)) / d;
        if (u < 0 || v < 0 || u + v > 1) continue;
        at = where(p) * (1 - u - v) + where(q) * u + where(r) * v, k = &p;
        break;
      }
      return {at, k};
    };
    const double round = 4 * (w.wide + w.high);
    const int many = int(round / .0085);
    for (int k = 0; k < many; ++k) {
      double t = (k + .3 * dice(k, i)) / many * round;
      V3 e, go;  // on the edge, and outwards
      if (t < 2 * w.wide) e = {t - w.wide, w.high, 0}, go = {0, 1, 0};
      else if ((t -= 2 * w.wide) < 2 * w.high) e = {w.wide, w.high - t, 0}, go = {1, 0, 0};
      else if ((t -= 2 * w.high) < 2 * w.wide) e = {w.wide - t, -w.high, 0}, go = {0, -1, 0};
      else t -= 2 * w.wide, e = {-w.wide, t - w.high, 0}, go = {-1, 0, 0};
      const V3 aside = V3{go.y, -go.x, 0} * (.0022 * (dice(k, 3) - .3)), in = e - go * (.0045 + .002 * dice(k, 1)) - aside, off = e + go * (.0035 + .002 * dice(k, 2)) + aside;
      const auto p = on(in.x, in.y), q = on(off.x, off.y);
      if (!p.second || !q.second) continue;
      const V3 A = p.first + n * (.0024 * s), B = q.first + n * (.0004 * s), M = (p.first + q.first) * .5 + n * (.0038 * s);
      cord(out, {A, M, B}, .0008 * s, Colour{.42, .38, .30}, fixed(*p.second), mat, 4);
    }
  }
  (void)near;
}

void add_shoes(Painter& out, const Human& h, const Shell& feet, const std::function<V3(const Point&)>& where, Colour leather, double shaft, const Mending& mend, int level) {
  const double s = h.scale;
  const Material hide{.52f, 0, .05f, .42f}, rubber{.86f, 0, 0, .25f}, brass{.35f, .9f, 0, .6f}, string{.9f, 0, .3f, .1f};
  const double top = .020 * s;  // of the sole: what stands on it ends there
  for (const double side : {1., -1.}) {
    const Shell one = cut(feet, [&](const Point& p) { return p.rest.x * side; });
    if (one.t.empty()) continue;
    double back = 1e9, front = -1e9, high = 0, count = 0;
    V3 ankle{}, mid{};
    std::vector<V3> flat;
    for (const Point& p : one.p) {
      const V3 q = where(p);
      if (p.rest.y < .05) back = std::min(back, p.rest.z), front = std::max(front, p.rest.z);
      if (q.y < .045 * s) flat.push_back({q.x, 0, q.z}), mid = mid + flat.back();
      high = std::max(high, q.y);
      if (p.leg > 1.72 && p.leg < 1.92) ankle = ankle + q, count += 1;
    }
    if (count == 0 || flat.size() < 8) continue;
    ankle = ankle * (1 / count), mid = mid * (1. / double(flat.size()));
    // The outline of the foot from above: a line drawn tight about it.
    std::vector<V3> line;
    std::sort(flat.begin(), flat.end(), [](const V3& a, const V3& b) { return a.x != b.x ? a.x < b.x : a.z < b.z; });
    const auto turn = [](V3 a, V3 b, V3 c) { return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x); };
    for (int pass = 0; pass < 2; ++pass) {
      const size_t base = line.size();
      for (const V3& q : flat) {
        while (line.size() >= base + 2 && turn(line[line.size() - 2], line.back(), q) <= 0) line.pop_back();
        line.push_back(q);
      }
      if (!line.empty()) line.pop_back();
      std::reverse(flat.begin(), flat.end());
    }
    if (line.size() < 3) continue;
    const auto reach = [&](V3 q) {  // from the middle to the outline by way of q
      const double l = std::max(1e-9, std::hypot(q.x - mid.x, q.z - mid.z)), dx = (q.x - mid.x) / l, dz = (q.z - mid.z) / l;
      double best = 0;
      for (size_t i = 0; i < line.size(); ++i) {
        const V3 a = line[i] - mid, e = line[(i + 1) % line.size()] - line[i];
        const double det = dx * e.z - dz * e.x;
        if (std::fabs(det) < 1e-12) continue;
        const double t = (a.x * e.z - a.z * e.x) / det, u = (a.x * dz - a.z * dx) / det;
        if (t > best && u >= -1e-6 && u <= 1 + 1e-6) best = t;
      }
      return V3{mid.x + dx * best, q.y, mid.z + dz * best};
    };
    // What would be under the top of the sole is taken off; what is left comes
    // down upright onto one line, from which the sole goes on.
    Shell up = cut(one, [&](const Point& p) { return where(p).y - top; });
    for (Point& p : up.p) {
      V3 q = where(p);
      if (q.y < .055 * s) q = q + (reach(q) - q) * (1 - smooth(ramp(q.y, top + .004 * s, .055 * s)));
      p.p = q;
    }
    std::map<std::pair<uint32_t, uint32_t>, int> seen;
    for (const Tri& t : up.t)
      for (size_t k = 0; k < 3; ++k) ++seen[{std::min(t[k], t[(k + 1) % 3]), std::max(t[k], t[(k + 1) % 3])}];
    std::vector<Point> foot;
    std::vector<uint8_t> on(up.p.size(), 0);
    for (const auto& [e, times] : seen)
      if (times == 1 && up.p[e.first].p.y < top + .012 * s && up.p[e.second].p.y < top + .012 * s) on[e.first] = on[e.second] = 1;
    for (size_t i = 0; i < up.p.size(); ++i)
      if (on[i]) up.p[i].p = reach(up.p[i].p), up.p[i].p.y = top, foot.push_back(up.p[i]);
    if (foot.size() < 8) continue;
    const auto round = [&](const Point& p) { return std::atan2(p.p.x - mid.x, p.p.z - mid.z); };
    std::sort(foot.begin(), foot.end(), [&](const Point& a, const Point& b) { return round(a) < round(b); });
    const std::vector<V3> at = [&] { std::vector<V3> o; for (const Point& p : up.p) o.push_back(p.p); return o; }();

    const double long_ = front - back;
    // The leather in its pieces, each sewn over the next.
    const auto toe = [&](const Point& p) { return p.rest.z - (front - .27 * long_) - .9 * std::pow(p.rest.x * side - .10, 2); };
    const auto counter = [&](const Point& p) { return std::min(back + .30 * long_ - p.rest.z, .075 - p.rest.y); };
    const auto flap = [&](const Point& p) {  // the gap that the laces close
      return p.n.z + p.n.y > .5 ? std::min({(.0125 * s - std::fabs(p.p.x - ankle.x)) / s, p.rest.z - .01, front - .36 * long_ - p.rest.z, (high - .012 * s - p.p.y) / s + .02}) : -.01;
    };
    const auto rim = [&](const Point& p) { return .030 - (p.leg - shaft) * .39; };
    const auto tone = [&](Colour c) { return [&, c](const Point& p, const V3&) {
      // Scuffed pale at the toe and the heel, dark in the creases.
      const double scuff = smooth(ramp(noise3(p.rest * 70) * .6 + noise3(p.rest * 190) * .4, .52, .72)) * std::max(ramp(p.rest.z, front - .05, front), ramp(-p.rest.z, -back - .04, -back));
      return mend.soil(p, mix(c * (1 + .28 * cloud(p.rest * 30)), {.42, .33, .25}, .45 * scuff));
    }; };
    const auto raised = [&](double by) { return [&, by](const Point& p) { return p.p + p.n * (by * s * ramp(p.p.y, top, top + .008 * s)); }; };
    Shell left = up;
    const auto take = [&](auto field, double by, Colour c) {
      const Shell part = cut(left, field);
      left = cut(left, [&](const Point& p) { return -field(p); });
      if (part.t.empty()) return;
      out.add(part, raised(by), tone(c), hide, true);
      out.hem(part, raised(std::max(by, 0.)), raised(std::min(by, 0.)), c * .45, hide);
    };
    take(flap, -.0030, leather * .50);
    take(toe, .0022, leather * .78), take(counter, .0022, leather * .78), take(rim, .0042, leather * .62);
    out.add(left, raised(0), tone(leather), hide, true);
    out.hem(one, [&](const Point& p) { return where(p) + p.n * (.0042 * s); }, [&](const Point& p) { return p.p + p.n * (.001 * s); }, leather * .4, hide);

    // The sole: flat, as thick all over. It begins on the very points where the
    // leather ends, so nothing of it lies under the shoe.
    const size_t N = foot.size();
    std::vector<V3> away(N);
    for (size_t k = 0; k < N; ++k) {
      V3 a = foot[(k + N - 1) % N].p, b = foot[(k + 1) % N].p;
      for (size_t i = 2; len(b - a) < .012 * s && i < N / 4; ++i) a = foot[(k + N - i) % N].p, b = foot[(k + i) % N].p;
      const V3 e = b - a;
      away[k] = unit(V3{-e.z, 0, e.x});
      if (dot(away[k], foot[k].p - mid) < 0) away[k] = away[k] * -1.;
    }
    const auto band = [&](double y0, double o0, double y1, double o1, Colour c) {
      const uint32_t first = uint32_t(out.m.positions.size() / 3);
      for (size_t k = 0; k < N; ++k)
        for (const auto& [y, o] : {std::pair<double, double>{y0, o0}, {y1, o1}}) {
          const V3 n = unit(away[k] * (y0 - y1) + V3{0, o1 - o0, 0});
          out.vertex(foot[k], V3{foot[k].p.x, y * s, foot[k].p.z} + away[k] * (o * s), n, mend.soil(foot[k], c), rubber);
        }
      for (uint32_t k = 0; k < N; ++k) {
        const uint32_t a = first + 2 * k, b = first + 2 * uint32_t((k + 1) % N);
        out.m.indices.insert(out.m.indices.end(), {a, a + 1, b + 1, a, b + 1, b});
      }
    };
    const double y = top / s;
    band(y, 0, y, .0045, {.085, .066, .048}), band(y, .0045, y - .001, .0055, {.080, .062, .045});
    band(y - .001, .0055, .0095, .0055, {.075, .058, .042}), band(.0095, .0055, .001, .0055, {.030, .026, .022}), band(.001, .0055, 0, .0045, {.030, .026, .022});
    const uint32_t under = uint32_t(out.m.positions.size() / 3);
    Point centre = foot[0];
    for (const Point& p : foot) if (len(p.p - mid) < len(centre.p - mid)) centre = p;
    out.vertex(centre, mid, {0, -1, 0}, {.030, .026, .022}, rubber);
    for (size_t k = 0; k < N; ++k) out.vertex(foot[k], V3{foot[k].p.x, 0, foot[k].p.z} + away[k] * (.0045 * s), {0, -1, 0}, {.030, .026, .022}, rubber);
    for (uint32_t k = 0; k < N; ++k) out.m.indices.insert(out.m.indices.end(), {under, under + 1 + uint32_t((k + 1) % N), under + 1 + k});
    if (level) continue;

    // Laces: a ray from within finds the leather on both sides of the tongue.
    const auto hit = [&](V3 from, V3 dir) -> std::pair<V3, const Point*> {
      double best = -1;
      const Point* on = nullptr;
      for (const Tri& t : up.t) {
        const V3 a = at[t[0]], e = at[t[1]] - a, f = at[t[2]] - a, p = cross(dir, f);
        const double det = dot(e, p);
        if (std::fabs(det) < 1e-14) continue;
        const V3 o = from - a, q = cross(o, e);
        const double u = dot(o, p) / det, v = dot(dir, q) / det, d = dot(f, q) / det;
        if (u < 0 || v < 0 || u + v > 1 || d < best) continue;
        best = d, on = &up.p[t[0]];
      }
      return {from + dir * best, on};
    };
    std::vector<std::array<std::pair<V3, const Point*>, 2>> eyelets;
    const V3 pivot{ankle.x, .060 * s, ankle.z};
    const auto pair = [&](V3 from, V3 dir) {
      std::array<std::pair<V3, const Point*>, 2> two;
      for (int k = 0; k < 2; ++k) {
        two[size_t(k)] = hit(from + V3{(k ? 1 : -1) * .0185 * s, 0, 0}, dir);
        if (!two[size_t(k)].second) return;
        two[size_t(k)].first = two[size_t(k)].first + two[size_t(k)].second->n * (.0015 * s);
      }
      if (eyelets.empty() || len(eyelets.back()[0].first - two[0].first) > .013 * s) eyelets.push_back(two);
    };
    for (int k = 0; k < 7; ++k) { const double a = (24 + 9. * k) / 57.29578; pair(pivot, {0, std::sin(a), std::cos(a)}); }
    for (double y = .118 * s; y < high - .030 * s; y += .0225 * s) pair({ankle.x, y, ankle.z}, {0, 0, 1});
    const Colour lace{.30, .26, .20};
    for (size_t i = 0; i < eyelets.size(); ++i)
      for (size_t k = 0; k < 2; ++k) {
        const auto& [p, on] = eyelets[i][k];
        const V3 n = on->n;
        cord(out, {p - n * (.001 * s), p + n * (.0012 * s)}, .0034 * s, {.40, .30, .14}, fixed(*on), brass, 8);
        if (i + 1 == eyelets.size() && k == 0) continue;
        const auto& [q, to] = i + 1 < eyelets.size() ? eyelets[i + 1][1 - k] : eyelets[i][1 - k];
        const V3 up = unit(n + to->n);
        cord(out, {p + n * (.0010 * s), p * .7 + q * .3 + up * ((.0036 + .0014 * double(k)) * s), p * .3 + q * .7 + up * ((.0036 + .0014 * double(k)) * s), q + to->n * (.0010 * s)}, .00165 * s, mend.soil(*on, lace), fixed(*on), string);
      }
    if (eyelets.size() > 1) {
      // Tied in a bow that hangs.
      const V3 knot = (eyelets.back()[0].first + eyelets.back()[1].first) * .5 + eyelets.back()[0].second->n * (.0055 * s);
      const auto holds = fixed(*eyelets.back()[0].second);
      cord(out, {knot - V3{.004, 0, 0} * s, knot + V3{.004, 0, 0} * s}, .0036 * s, lace, holds, string, 6);
      for (const double k : {1., -1.}) {
        cord(out, {knot, knot + V3{.014 * k, .004, .006} * s, knot + V3{.026 * k, -.004, .007} * s, knot + V3{.027 * k, -.013, .005} * s, knot + V3{.014 * k, -.008, .006} * s, knot}, .00155 * s, lace, holds, string);
        cord(out, {knot, knot + V3{.007 * k, -.012, .005} * s, knot + V3{.012 * k, -.027, .004} * s, knot + V3{.011 * k, -.040, .004} * s}, .0015 * s, lace, holds, string);
      }
    }
  }
}

}  // namespace tessera::body
