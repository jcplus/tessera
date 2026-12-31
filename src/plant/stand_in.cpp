#include "tessera/plant/stand_in.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <vector>

#include "tessera/kernel/math.hpp"

namespace tessera::plant {

namespace {

constexpr int kFine = 144;    // samples along the longer side of the first drawing
constexpr int kStep = 6;      // of them to a cell of the sheet
constexpr double kCells = 190;  // cells that the plant fills, slender or broad
constexpr double kInner = .86;  // what the shadows of single leaves on each other take

struct Drawn {
  int wide = 0, high = 0;       // samples
  double step = 1;              // metres to one
  V3 origin, right, up, way;    // place of the first sample on the plane through the plant
  std::vector<float> out;       // how far ahead of the plane it lies; -1e9 where nothing is
  std::vector<V3> colour, normal;
  bool full(int x, int y) const { return x >= 0 && y >= 0 && x < wide && y < high && out[size_t(y * wide + x)] > -1e8f; }
};

Drawn draw(const Mesh& m, V3 way, int fine) {
  Drawn d;
  d.way = way;
  d.right = std::fabs(way.y) > .999 ? V3{1, 0, 0} : unit(cross(V3{0, 1, 0}, way)), d.up = cross(way, d.right);
  const size_t n = m.positions.size() / 3;
  std::vector<V3> flat(n);  // right, up, towards the eye
  V3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
  for (size_t i = 0; i < n; ++i) {
    const V3 p{m.positions[i * 3], m.positions[i * 3 + 1], m.positions[i * 3 + 2]};
    flat[i] = {dot(p, d.right), dot(p, d.up), dot(p, way)};
    lo = {std::min(lo.x, flat[i].x), std::min(lo.y, flat[i].y), 0}, hi = {std::max(hi.x, flat[i].x), std::max(hi.y, flat[i].y), 0};
  }
  d.step = std::max({hi.x - lo.x, hi.y - lo.y, 1e-4}) / fine;
  // Whole cells, with an empty one all round.
  const auto cells = [&](double size) { return (int(std::ceil(size / d.step / kStep)) + 2) * kStep; };
  d.wide = cells(hi.x - lo.x), d.high = cells(hi.y - lo.y);
  const double x0 = (lo.x + hi.x) / 2 - d.wide * d.step / 2, y0 = (lo.y + hi.y) / 2 - d.high * d.step / 2;
  d.origin = d.right * x0 + d.up * y0;
  d.out.assign(size_t(d.wide * d.high), -1e9f), d.colour.resize(d.out.size()), d.normal.resize(d.out.size());
  const bool shaded = m.normals.size() == m.positions.size(), tinted = m.colors.size() == m.positions.size();
  for (size_t t = 0; t + 2 < m.indices.size(); t += 3) {
    const uint32_t* v = &m.indices[t];
    double x[3], y[3];
    for (int i = 0; i < 3; ++i) x[i] = (flat[v[i]].x - x0) / d.step, y[i] = (flat[v[i]].y - y0) / d.step;
    const double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (std::fabs(area) < 1e-12) continue;
    const int left = std::max(0, int(std::ceil(std::min({x[0], x[1], x[2]}) - .5))), last = std::min(d.wide - 1, int(std::floor(std::max({x[0], x[1], x[2]}) - .5)));
    const int low = std::max(0, int(std::ceil(std::min({y[0], y[1], y[2]}) - .5))), top = std::min(d.high - 1, int(std::floor(std::max({y[0], y[1], y[2]}) - .5)));
    for (int py = low; py <= top; ++py)
      for (int px = left; px <= last; ++px) {
        const double cx = px + .5, cy = py + .5;
        double w[3];
        w[0] = ((x[1] - cx) * (y[2] - cy) - (x[2] - cx) * (y[1] - cy)) / area, w[1] = ((x[2] - cx) * (y[0] - cy) - (x[0] - cx) * (y[2] - cy)) / area, w[2] = 1 - w[0] - w[1];
        if (w[0] < 0 || w[1] < 0 || w[2] < 0) continue;
        const size_t at = size_t(py * d.wide + px);
        const double out = w[0] * flat[v[0]].z + w[1] * flat[v[1]].z + w[2] * flat[v[2]].z;
        if (out <= d.out[at]) continue;
        d.out[at] = float(out);
        V3 colour{.7, .7, .7}, normal{0, 1, 0};
        if (tinted) colour = {};
        if (shaded) normal = {};
        for (int i = 0; i < 3; ++i) {
          const size_t k = size_t(v[i]) * 3;
          if (tinted) colour = colour + V3{m.colors[k], m.colors[k + 1], m.colors[k + 2]} * w[i];
          if (shaded) normal = normal + V3{m.normals[k], m.normals[k + 1], m.normals[k + 2]} * w[i];
        }
        normal = unit(normal);
        d.colour[at] = colour, d.normal[at] = dot(normal, way) < 0 && !m.thin ? normal * -1 : normal;
      }
  }
  return d;
}

struct Node {
  double much = 0;  // share of its surroundings that is covered
  double out = 0;
  V3 colour, normal;
  bool known = false;
};

Mesh sheet(const Mesh& whole, V3 way) {
  Drawn d = draw(whole, way, kFine);
  double covered = 0;
  for (float v : d.out) covered += v > -1e8f;
  // The slimmer it is, the finer the cells.
  const int fine = std::clamp(int(kFine * std::sqrt(kCells * kStep * kStep / std::max(1., covered))), 96, 420);
  d = draw(whole, way, fine), covered = 0;
  for (float v : d.out) covered += v > -1e8f;
  const int cols = d.wide / kStep + 1, rows = d.high / kStep + 1;
  std::vector<Node> nodes(size_t(cols * rows));
  for (int r = 0; r < rows; ++r)
    for (int c = 0; c < cols; ++c) {
      Node& o = nodes[size_t(r * cols + c)];
      double near = 0, all = 0, weight = 0;
      const int wide = kStep / 2 + 1;
      for (int y = r * kStep - wide; y < r * kStep + wide; ++y)
        for (int x = c * kStep - wide; x < c * kStep + wide; ++x) {
          const bool inner = y >= r * kStep - kStep / 2 && y < r * kStep + kStep / 2 && x >= c * kStep - kStep / 2 && x < c * kStep + kStep / 2;
          if (!d.full(x, y)) continue;
          const size_t at = size_t(y * d.wide + x);
          near += inner, ++all;
          // Most of the leaf that is just here, so that the crown stays as
          // broken up as it is.
          const double close = std::max(std::abs(2 * (x - c * kStep) + 1), std::abs(2 * (y - r * kStep) + 1)) <= 3 ? 8 : 1;
          weight += close;
          o.out += d.out[at] * close, o.colour = o.colour + d.colour[at] * close, o.normal = o.normal + d.normal[at] * close;
        }
      o.much = near / (kStep * kStep);
      if (all > 0) o.out /= weight, o.colour = o.colour * (1 / weight), o.known = true;
    }
  // Leaves stand in the shade of those that lie further out beside them.
  {
    const double deep = .045 * std::max(d.wide, d.high) * d.step;
    std::vector<double> dim(nodes.size(), 1);
    for (int r = 0; r < rows; ++r)
      for (int c = 0; c < cols; ++c) {
        double over = 0, count = 0;
        for (int j = -1; j <= 1; ++j)
          for (int i = -1; i <= 1; ++i) {
            if ((!i && !j) || r + j < 0 || c + i < 0 || r + j >= rows || c + i >= cols) continue;
            const Node &q = nodes[size_t((r + j) * cols + c + i)], &o = nodes[size_t(r * cols + c)];
            if (q.known) over += clamp((q.out - o.out) / deep, 0, 2), ++count;
          }
        if (count > 0) dim[size_t(r * cols + c)] = kInner * (1 - .28 * over / count);
      }
    for (size_t i = 0; i < nodes.size(); ++i) nodes[i].colour = nodes[i].colour * dim[i];
  }
  // Nodes beside the plant take after their neighbours.
  for (int round = 0; round < 2; ++round) {
    const std::vector<Node> was = nodes;
    for (int r = 0; r < rows; ++r)
      for (int c = 0; c < cols; ++c) {
        Node& o = nodes[size_t(r * cols + c)];
        if (o.known) continue;
        double all = 0;
        for (int j = -1; j <= 1; ++j)
          for (int i = -1; i <= 1; ++i) {
            if (r + j < 0 || c + i < 0 || r + j >= rows || c + i >= cols) continue;
            const Node& q = was[size_t((r + j) * cols + c + i)];
            if (q.known) ++all, o.out += q.out, o.colour = o.colour + q.colour, o.normal = o.normal + unit(q.normal);
          }
        if (all > 0) o.out /= all, o.colour = o.colour * (1 / all), o.known = true;
      }
  }

  Mesh m;
  m.material = whole.material, m.thin = whole.thin, m.casts_shadow = whole.casts_shadow, m.double_sided = true;
  // Corners in cells; each half of a cell is cut where the cover falls below
  // the level, so that no case is in doubt.
  struct Corner {
    double x, y, much;
    int a, b;  // the nodes it lies between
    double t;
  };
  double area = 0;
  std::map<std::pair<int, int>, uint32_t> made;
  const auto corner = [&](const Corner& c) {
    const auto key = std::make_pair(std::min(c.a, c.b), c.a == c.b ? -1 : std::max(c.a, c.b));
    const auto [it, fresh] = made.emplace(key, uint32_t(m.positions.size() / 3));
    if (fresh) {
      const Node &p = nodes[size_t(c.a)], &q = nodes[size_t(c.b)];
      const double out = p.out + (q.out - p.out) * c.t;
      const V3 at = d.origin + d.right * (c.x * kStep * d.step) + d.up * (c.y * kStep * d.step) + way * out;
      const V3 colour = p.colour + (q.colour - p.colour) * c.t, normal = unit(unit(p.normal) * (1 - c.t) + unit(q.normal) * c.t);
      m.positions.insert(m.positions.end(), {float(at.x), float(at.y), float(at.z)});
      m.normals.insert(m.normals.end(), {float(normal.x), float(normal.y), float(normal.z)});
      m.colors.insert(m.colors.end(), {float(colour.x), float(colour.y), float(colour.z)});
    }
    return it->second;
  };
  const auto cut = [&](double level, bool keep) {
    area = 0;
    for (int r = 0; r + 1 < rows; ++r)
      for (int c = 0; c + 1 < cols; ++c) {
        const int k = r * cols + c, ids[4] = {k, k + 1, k + cols + 1, k + cols};
        const double xs[4] = {double(c), double(c + 1), double(c + 1), double(c)}, ys[4] = {double(r), double(r), double(r + 1), double(r + 1)};
        const bool lean = (r + c) & 1;
        const int halves[2][3] = {{0, 1, lean ? 3 : 2}, {lean ? 1 : 0, 2, 3}};
        for (const auto& half : halves) {
          std::vector<Corner> kept;
          for (int i = 0; i < 3; ++i) {
            const int a = half[i], b = half[(i + 1) % 3];
            const double ma = nodes[size_t(ids[a])].much - level, mb = nodes[size_t(ids[b])].much - level;
            if (ma >= 0) kept.push_back({xs[a], ys[a], ma, ids[a], ids[a], 0});
            if ((ma >= 0) != (mb >= 0)) {
              // Told from the same end by both cells that share the edge.
              const bool swap = ids[a] > ids[b];
              const double u = ma / (ma - mb), t = swap ? 1 - u : u;
              kept.push_back({xs[a] + (xs[b] - xs[a]) * u, ys[a] + (ys[b] - ys[a]) * u, 0, swap ? ids[b] : ids[a], swap ? ids[a] : ids[b], t});
            }
          }
          for (size_t i = 1; i + 1 < kept.size(); ++i) {
            const Corner &a = kept[0], &b = kept[i], &e = kept[i + 1];
            const double now = .5 * ((b.x - a.x) * (e.y - a.y) - (e.x - a.x) * (b.y - a.y));
            area += now;
            if (keep && now > 1e-6) m.indices.insert(m.indices.end(), {corner(a), corner(b), corner(e)});
          }
        }
      }
  };

  // A stem thinner than a cell is a strip of its own, from the ground up into
  // the crown.
  struct Rung {
    double left, right, y;
    V3 colour, normal;
    double out;
    bool bare;  // no sheet there
  };
  const auto stem = [&](double level) {
    std::vector<Rung> rungs;
    constexpr int kTall = kStep / 2;
    int blind = 0;
    for (int y = 0; y + kTall <= d.high && blind < 12; y += kTall) {
      double sum = 0, at = 0, out = 0;
      V3 colour, normal;
      int seen = 0;
      for (int j = y; j < y + kTall; ++j) {
        bool any = false;
        for (int x = 0; x < d.wide; ++x)
          if (d.full(x, j)) {
            const size_t k = size_t(j * d.wide + x);
            any = true, ++sum, at += x + .5, out += d.out[k], colour = colour + d.colour[k], normal = normal + d.normal[k];
          }
        seen += any;
      }
      if (sum == 0 && rungs.empty()) continue;
      Rung now;
      if (sum == 0 || sum / seen > 1.8 * kStep) {
        // Boughs hide it: it goes on as it came, until it is well inside.
        if (rungs.empty() || (blind > 0 && !rungs.back().bare)) break;
        now = rungs.back(), now.y = y + kTall / 2., ++blind;
      } else {
        const double half = sum / seen / 2, mid = at / sum;
        now = {mid - half, mid + half, y + kTall / 2., colour * (kInner / sum), unit(normal), out / sum, true}, blind = 0;
      }
      const int r = std::clamp(int(std::lround(now.y / kStep)), 0, rows - 1), c = std::clamp(int(std::lround((now.left + now.right) / 2 / kStep)), 0, cols - 1);
      now.bare = nodes[size_t(r * cols + c)].much < level;
      rungs.push_back(now);
    }
    if (rungs.size() < 2) rungs.clear();
    else rungs.front().y -= kTall / 2.;
    return rungs;
  };
  const auto stem_area = [&](const std::vector<Rung>& s) {
    double all = 0;
    for (size_t i = 1; i < s.size(); ++i)
      if (s[i].bare) all += (s[i].y - s[i - 1].y) * (s[i].right - s[i].left + s[i - 1].right - s[i - 1].left) / 2;
    return all / (kStep * kStep);
  };

  // The level at which the sheet covers as much as the plant.
  const double want = covered / (kStep * kStep);
  double low = .02, high = .98;
  for (int i = 0; i < 14; ++i) {
    const double level = (low + high) / 2;
    cut(level, false);
    (area + stem_area(stem(level)) > want ? low : high) = level;
  }
  const double level = (low + high) / 2;
  cut(level, true);
  const std::vector<Rung> rungs = stem(level);
  for (size_t i = 0; i < rungs.size(); ++i) {
    const Rung& s = rungs[i];
    const uint32_t first = uint32_t(m.positions.size() / 3);
    for (double x : {s.left, s.right}) {
      const V3 at = d.origin + d.right * (x * d.step) + d.up * (s.y * d.step) + way * s.out;
      m.positions.insert(m.positions.end(), {float(at.x), float(at.y), float(at.z)});
      m.normals.insert(m.normals.end(), {float(s.normal.x), float(s.normal.y), float(s.normal.z)});
      m.colors.insert(m.colors.end(), {float(s.colour.x), float(s.colour.y), float(s.colour.z)});
    }
    if (i) m.indices.insert(m.indices.end(), {first - 2, first - 1, first + 1, first - 2, first + 1, first});
  }
  return m;
}

}  // namespace

int side_of(V3 to_eye) {
  to_eye.y = std::max(0., to_eye.y);
  const double all = std::max(1e-9, std::fabs(to_eye.x) + to_eye.y + std::fabs(to_eye.z)), x = to_eye.x / all, z = to_eye.z / all;
  const auto cell = [](double v) { return std::clamp(int((v + 1) / 2 * kSides), 0, kSides - 1); };
  return cell(x + z) * kSides + cell(z - x);
}

V3 way_of(int side) {
  const double u = (side / kSides + .5) * 2 / kSides - 1, v = (side % kSides + .5) * 2 / kSides - 1, x = (u - v) / 2, z = (u + v) / 2;
  return unit({x, 1 - std::fabs(x) - std::fabs(z), z});
}

std::shared_ptr<const Mesh> stand_in(const std::shared_ptr<const Mesh>& whole, int side) {
  static std::mutex lock;
  static std::map<std::pair<std::shared_ptr<const Mesh>, int>, std::shared_ptr<const Mesh>> made;
  std::lock_guard<std::mutex> hold(lock);
  auto& one = made[{whole, side}];
  if (!one) one = std::make_shared<const Mesh>(sheet(*whole, way_of(side)));
  return one;
}

}  // namespace tessera::plant
