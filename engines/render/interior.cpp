#include "interior.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace tessera::render {

namespace {

// Metres given below suit rooms 6.4 m deep, see pane_scale in interior.inl.
double scale_of(double depth) { return std::clamp(depth / 6.4, .25, 2.); }
double range_of(const Interiors::Shape& s) { return s.depth + .02; }

// 8 bits in a gamma of 2.2 of a photo of linear light. Above a third of white
// it rounds off instead of clipping, and it is sharpened a little, since it is
// resampled and blended when drawn.
std::vector<float> encoded(const std::vector<float>& linear, int w, int h) {
  std::vector<float> c(linear.size()), soft(linear.size()), out(size_t(w) * h);
  for (size_t i = 0; i < c.size(); ++i) c[i] = float(255 * std::pow(std::clamp(double(linear[i]), 0., 1.), 1 / 2.2));
  constexpr int kReach = 3;
  double bell[2 * kReach + 1], all = 0;
  for (int k = -kReach; k <= kReach; ++k) all += bell[k + kReach] = std::exp(-k * k / (2 * .85 * .85));
  std::vector<float> mid(c.size());
  for (int pass = 0; pass < 2; ++pass)
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x)
        for (int i = 0; i < 3; ++i) {
          double sum = 0;
          for (int k = -kReach; k <= kReach; ++k) {
            const int u = pass ? x : std::clamp(x + k, 0, w - 1), v = pass ? std::clamp(y + k, 0, h - 1) : y;
            sum += bell[k + kReach] * (pass ? mid : c)[(size_t(v) * w + u) * 3 + i];
          }
          (pass ? soft : mid)[(size_t(y) * w + x) * 3 + i] = float(sum / all);
        }
  for (size_t p = 0; p < out.size(); ++p) {
    double packed = 0;
    for (int i = 0; i < 3; ++i) {
      const double v = c[p * 3 + i] + std::clamp(.38 * (c[p * 3 + i] - soft[p * 3 + i]), -18., 18.);
      packed = packed * 256 + std::clamp(std::round(v), 0., 255.);
    }
    out[p] = float(packed);
  }
  return out;
}

// Half the points each way, each the mean of what it covers.
std::vector<float> halved(const std::vector<float>& from, int w, int h) {
  const int nw = std::max(w / 2, 1), nh = std::max(h / 2, 1);
  const double sx = double(w) / nw, sy = double(h) / nh;
  std::vector<float> to(size_t(nw) * nh * 3);
  for (int y = 0; y < nh; ++y)
    for (int x = 0; x < nw; ++x) {
      double sum[3] = {};
      for (int v = int(y * sy); v < std::min<double>(h, (y + 1) * sy); ++v)
        for (int u = int(x * sx); u < std::min<double>(w, (x + 1) * sx); ++u) {
          const double part = (std::min<double>(u + 1, (x + 1) * sx) - std::max<double>(u, x * sx)) * (std::min<double>(v + 1, (y + 1) * sy) - std::max<double>(v, y * sy));
          for (int i = 0; i < 3; ++i) sum[i] += part * from[(size_t(v) * w + u) * 3 + i];
        }
      for (int i = 0; i < 3; ++i) to[(size_t(y) * nw + x) * 3 + i] = float(sum[i] / (sx * sy));
    }
  return to;
}

// Squared distance along one line of cells `step` apart: the lower envelope of
// the parabolas that stand on them.
void envelope(float* f, int n, size_t stride, double step, std::vector<double>& g, std::vector<int>& at, std::vector<double>& from) {
  int k = -1;
  for (int q = 0; q < n; ++q) {
    g[q] = f[q * stride];
    if (g[q] >= 1e19) continue;
    double s = -1e30;
    while (k >= 0) {
      const int p = at[k];
      s = ((g[q] + q * q * step * step) - (g[p] + p * p * step * step)) / (2 * step * step * (q - p));
      if (s > from[k]) break;
      --k;
    }
    if (k < 0) s = -1e30;
    at[++k] = q, from[k] = s;
  }
  if (k < 0) return;
  for (int q = 0, j = 0; q < n; ++q) {
    while (j < k && from[j + 1] < q) ++j;
    const double d = (q - at[j]) * step;
    f[q * stride] = float(d * d + g[at[j]]);
  }
}

// Metres from every cell to the nearest one that is `of`; x runs fastest.
std::vector<float> distance(const std::vector<uint8_t>& solid, uint8_t of, const int n[3], const double step[3]) {
  std::vector<float> f(solid.size());
  for (size_t i = 0; i < f.size(); ++i) f[i] = solid[i] == of ? 0.f : 1e20f;
  const size_t stride[3] = {1, size_t(n[0]), size_t(n[0]) * n[1]};
  const int longest = std::max({n[0], n[1], n[2]});
  std::vector<double> g(longest), from(longest);
  std::vector<int> at(longest);
  for (int axis = 0; axis < 3; ++axis) {
    const int a = axis == 0 ? 1 : 0, b = axis == 2 ? 1 : 2;
    for (int j = 0; j < n[b]; ++j)
      for (int i = 0; i < n[a]; ++i) envelope(&f[i * stride[a] + j * stride[b]], n[axis], stride[axis], step[axis], g, at, from);
  }
  for (float& v : f) v = std::sqrt(v);
  return f;
}

// Signed distance to the nearest surface, from the depths alone. A cell is
// solid if some photo has a surface there and no photo sees through it. What
// no photo sees counts as empty, or rays would stop at its edge.
std::vector<float> guide_of(const Interiors::Shape& s, const std::vector<Interiors::Photo>& photos) {
  const int n[3] = {std::max(s.across * 2 / 3, s.guide), std::max(s.up * 2 / 3, s.guide), std::min(224, s.guide * 4)};
  const double range = range_of(s), k = scale_of(s.depth), step[3] = {s.width / n[0], s.height / n[1], range / n[2]};
  std::vector<float> furthest(size_t(n[0]) * n[1] * n[2], 0.f);
  std::vector<uint8_t> surface(furthest.size(), 0);
  std::vector<int> column(n[0]);
  for (int i = 0; i < Interiors::kPhotos; ++i) {
    const double kx = Interiors::kAcross[i % 5], ky = Interiors::kUp[i / 5];
    for (int z = 0; z < n[2]; ++z) {
      const double deep = (z + .5) * step[2], t = deep / s.depth;
      auto pixel = [t](int cell, int cells, double off, int points) { return int(std::floor((.5 + ((cell + .5) / cells - .5 - off * t) / (1 + t)) * points)); };
      for (int x = 0; x < n[0]; ++x) column[x] = pixel(x, n[0], kx, s.across);
      for (int y = 0; y < n[1]; ++y) {
        const int v = pixel(y, n[1], ky, s.up);
        if (v < 0 || v >= s.up) continue;
        for (int x = 0; x < n[0]; ++x) {
          if (column[x] < 0 || column[x] >= s.across) continue;
          const float d = photos[i].depth[size_t(v) * s.across + column[x]];
          const size_t at = (size_t(z) * n[1] + y) * n[0] + x;
          furthest[at] = std::max(furthest[at], d);
          if (std::fabs(d - deep) <= .07 * k) surface[at] = 1;
        }
      }
    }
  }
  std::vector<uint8_t>& solid = surface;
  for (int z = 0; z < n[2]; ++z)
    for (size_t at = size_t(z) * n[0] * n[1], end = at + size_t(n[0]) * n[1]; at < end; ++at) solid[at] &= furthest[at] <= (z + .5) * step[2];
  std::vector<float> field = distance(solid, 1, n, step);
  {
    const std::vector<float> inside = distance(solid, 0, n, step);
    for (size_t i = 0; i < field.size(); ++i) field[i] -= inside[i];
  }
  // The four sides and the back of the box are solid too, the opening is not.
  for (int z = 0, at = 0; z < n[2]; ++z)
    for (int y = 0; y < n[1]; ++y)
      for (int x = 0; x < n[0]; ++x, ++at) {
        const double wall = std::min({(n[2] - z - .5) * step[2], std::min(y + .5, n[1] - y - .5) * step[1], std::min(x + .5, n[0] - x - .5) * step[0]});
        field[at] = float(std::clamp(std::min<double>(field[at], wall), -.24 * k, 1.035 * k));
      }
  // Down to the guide's cells, trilinear.
  const int m = s.guide;
  std::vector<float> out(size_t(m) * m * m);
  for (int z = 0, at = 0; z < m; ++z)
    for (int y = 0; y < m; ++y)
      for (int x = 0; x < m; ++x, ++at) {
        const int cell[3] = {x, y, z};
        int low[3], high[3];
        double part[3], sum = 0;
        for (int a = 0; a < 3; ++a) {
          const double p = std::clamp((cell[a] + .5) * n[a] / m - .5, 0., n[a] - 1.);
          low[a] = int(p), high[a] = std::min(low[a] + 1, n[a] - 1), part[a] = p - low[a];
        }
        for (int c = 0; c < 8; ++c) {
          double w = 1;
          size_t from = 0, stride = 1;
          for (int a = 0; a < 3; ++a) {
            w *= c >> a & 1 ? part[a] : 1 - part[a];
            from += size_t(c >> a & 1 ? high[a] : low[a]) * stride, stride *= size_t(n[a]);
          }
          sum += w * field[from];
        }
        out[at] = float(sum);
      }
  return out;
}

double finite(const Json& v, const char* what) {
  if (!v.is_number() || !std::isfinite(v.number())) throw Error(std::string(what) + " must be a number");
  return v.number();
}
void list(const Json& v, float* out, size_t n, const char* what) {
  if (!v.is_array() || v.size() != n) throw Error(std::string(what) + " must be a list of " + std::to_string(n) + " numbers");
  for (size_t i = 0; i < n; ++i) out[i] = float(finite(v[i], what));
}

}  // namespace

Interiors::Shape Interiors::read(const Json& a) {
  Shape s;
  s.width = a.num("width", 0), s.height = a.num("height", 0), s.depth = a.num("depth", 0), s.white = a.num("white", 4);
  for (double v : {s.width, s.height, s.depth})
    if (!(v >= .1 && v <= 100)) throw Error("width, height and depth must be 0.1..100 metres");
  if (!(s.white >= .5 && s.white <= 100)) throw Error("white must be 0.5..100");
  const double tile = a.num("tile", 240), guide = a.num("guide", 64);
  if (!(tile >= 32 && tile <= 480)) throw Error("tile must be 32..480");
  if (!(guide >= 16 && guide <= 96)) throw Error("guide must be 16..96");
  s.across = int(tile) & ~1, s.guide = int(guide);
  s.up = 2 * int(std::clamp(std::round(s.across * s.height / s.width / 2), 8., 240.));
  return s;
}

std::shared_ptr<Interiors::Room> Interiors::pack(const Shape& s, const std::vector<Photo>& photos) {
  static std::atomic<uint64_t> made{0};
  auto room = std::make_shared<Room>();
  room->id = ++made;
  room->shape = s;
  std::vector<float>& d = room->data;
  d.assign(kHead, 0.f);
  int levels = 1;
  while (levels < 8 && std::min(s.across, s.up) >> levels >= 4) ++levels;
  const float head[12] = {float(s.width), float(s.height), float(s.depth), float(range_of(s)), float(s.across), float(s.up), float(levels), float(s.guide), float(s.white),
                          float(kHead)};
  std::copy(head, head + 10, d.begin());
  std::vector<std::vector<float>> at(kPhotos);
  for (int i = 0; i < kPhotos; ++i) at[i] = photos[i].light;
  // The stored colour is the light over white, its highlights rounded off.
  const double knee = s.white / 3;
  for (auto& photo : at)
    for (float& v : photo) {
      double c = std::max(0.f, v);
      if (c > knee) c = knee + (s.white - knee) * (1 - std::exp((knee - c) / (s.white - knee)));
      v = float(c / s.white);
    }
  std::vector<float> first;
  int w = s.across, h = s.up;
  for (int level = 0; level < levels; ++level) {
    for (int i = 0; i < kPhotos; ++i) {
      const std::vector<float> c = encoded(at[i], w, h);
      d.insert(d.end(), c.begin(), c.end());
      at[i] = halved(at[i], w, h);
    }
    w = std::max(w / 2, 1), h = std::max(h / 2, 1);
  }
  d[10] = float(d.size());
  for (const Photo& p : photos) d.insert(d.end(), p.depth.begin(), p.depth.end());
  d[11] = float(d.size());
  const std::vector<float> field = guide_of(s, photos);
  d.insert(d.end(), field.begin(), field.end());

  return room;
}

size_t Interiors::keep(const std::string& name, const Shape& s, const std::vector<Photo>& photos, Table* texels, Table* guide) {
  const auto room = pack(s, photos);
  const std::vector<float>& d = room->data;
  const size_t points = size_t(s.across) * s.up;
  if (texels) texels->comps = 4, texels->data.resize(points * kPhotos * 4);
  for (size_t p = 0; texels && p < points * kPhotos; ++p) {
    const uint32_t c = uint32_t(d[kHead + p]);
    for (int i = 0; i < 3; ++i) texels->data[p * 4 + i] = float(std::pow((c >> (16 - 8 * i) & 255) / 255., 2.2));
    texels->data[p * 4 + 3] = d[size_t(d[10]) + p];
  }
  if (guide) guide->comps = 1, guide->data.assign(d.begin() + size_t(d[11]), d.end());
  const size_t bytes = d.size() * sizeof(float);
  rooms_[name] = room;
  return bytes;
}

void Interiors::keep_own(const std::string& name, std::shared_ptr<Room> room) {
  room->seen = picture_ + 1;
  own_[name] = std::move(room);
  while (own_.size() > kOwn)
    own_.erase(std::min_element(own_.begin(), own_.end(), [](const auto& a, const auto& b) { return a.second->seen < b.second->seen; }));
}

const Interiors::Room* Interiors::find(const std::string& name) const {
  if (auto it = rooms_.find(name); it != rooms_.end()) return it->second.get();
  if (auto it = own_.find(name); it != own_.end()) return it->second.get();
  return nullptr;
}

Json Interiors::set_windows(const Json& a) {
  const Json& all = a.get("windows");
  if (!all.is_null() && !all.is_array()) throw Error("windows must be a list");
  std::vector<Window> next;
  if (!a.flag("clear", false)) next = windows_;
  for (const Json& o : all.items()) {
    Window w;
    w.room = o.text("room", "");
    if (!rooms_.count(w.room)) throw Error("no room '" + w.room + "'");
    list(o.get("at"), w.at, 3, "at");
    const double yaw = (o.has("yaw") ? finite(o.get("yaw"), "yaw") : 0) * M_PI / 180;
    w.face[0] = float(std::sin(yaw)), w.face[2] = float(std::cos(yaw));
    w.width = float(finite(o.get("width"), "width")), w.height = float(finite(o.get("height"), "height"));
    if (!(w.width >= .01f && w.width <= 100 && w.height >= .01f && w.height <= 100)) throw Error("width and height of a window must be 0.01..100 metres");
    if (o.has("part")) list(o.get("part"), w.part, 4, "part");
    if (!(w.part[0] >= 0 && w.part[1] >= 0 && w.part[2] <= 1 && w.part[3] <= 1 && w.part[2] - w.part[0] >= .001f && w.part[3] - w.part[1] >= .001f))
      throw Error("part must be [u0, v0, u1, v1] within 0..1, u0 < u1 and v0 < v1");
    if (o.get("gain").is_array()) list(o.get("gain"), w.gain, 3, "gain");
    else if (o.has("gain")) w.gain[0] = w.gain[1] = w.gain[2] = float(finite(o.get("gain"), "gain"));
    for (float g : w.gain)
      if (!(g >= 0 && g <= 100)) throw Error("gain must be 0..100");
    if (o.has("day")) w.day = float(finite(o.get("day"), "day"));
    if (!(w.day >= 0 && w.day <= 100)) throw Error("day must be 0..100");
    if (o.has("glass")) w.glass = float(finite(o.get("glass"), "glass"));
    if (!(w.glass >= 0 && w.glass <= 1)) throw Error("glass must be 0..1");
    next.push_back(w);
    if (next.size() > kWindows) throw Error("at most 4096 windows");
  }
  windows_ = std::move(next);
  Json r = Json::object();
  r["windows"] = windows_.size();
  return r;
}

void Interiors::present(Scene& scene) const {
  for (const Window& w : windows_) scene.glaze(w);
}

std::vector<const Window*> Interiors::seen(const Scene& scene, const double* vp, const double eye[3], const double look[3], bool parallel, Mesh& panes) const {
  std::vector<const Window*> out;
  panes.name = "render.windows", panes.casts_shadow = false;
  for (const Window& w : scene.windows) {
    if (out.size() >= kWindows) break;
    if (!has(w.room) && !scene.rooms.count(w.room)) continue;
    double front = 0;
    for (int i = 0; i < 3; ++i) front += w.face[i] * (parallel ? -look[i] : eye[i] - w.at[i]);
    if (!(front > 1e-6)) continue;
    const double right[3] = {w.face[2], 0, -w.face[0]};
    float corner[4][3];
    int outside = 31;
    for (int k = 0; k < 4; ++k) {
      const double a = (k == 0 || k == 3 ? -.5 : .5) * w.width, b = (k < 2 ? -.5 : .5) * w.height;
      for (int i = 0; i < 3; ++i) corner[k][i] = float(w.at[i] + right[i] * a + (i == 1 ? b : 0));
      double c[4];
      for (int i = 0; i < 4; ++i) c[i] = vp[i] * corner[k][0] + vp[4 + i] * corner[k][1] + vp[8 + i] * corner[k][2] + vp[12 + i];
      outside &= (c[0] < -c[3]) | (c[0] > c[3]) << 1 | (c[1] < -c[3]) << 2 | (c[1] > c[3]) << 3 | (c[3] <= 0) << 4;
    }
    if (outside) continue;
    const uint32_t from = uint32_t(panes.positions.size() / 3);
    for (int k = 0; k < 4; ++k) {
      panes.positions.insert(panes.positions.end(), corner[k], corner[k] + 3);
      panes.normals.insert(panes.normals.end(), w.face, w.face + 3);
      panes.colors.insert(panes.colors.end(), {0.f, 0.f, 0.f});
      panes.materials.insert(panes.materials.end(), {4.f + float(out.size()), 0.f, 0.f, 0.f});
    }
    panes.indices.insert(panes.indices.end(), {from, from + 1, from + 2, from, from + 2, from + 3});
    out.push_back(&w);
  }
  return out;
}

void Interiors::lay(Around& a, const std::vector<const Window*>& windows, const float sky[3]) {
  if (windows.empty()) return;
  ++picture_;
  std::vector<float>& q = a.q;
  // Starts are told over 64, which a float holds far enough.
  auto round = [](size_t n) { return (n + 63) / 64 * 64; };
  q.resize(round(q.size()), 0.f);
  const size_t records = q.size();
  q.resize(round(records + windows.size() * kRecord), 0.f);
  size_t end = q.size();
  std::map<const Room*, size_t> laid;
  for (size_t i = 0; i < windows.size(); ++i) {
    const Window& w = *windows[i];
    const Room* room = find(w.room);
    room->seen = picture_;
    auto [it, added] = laid.emplace(room, 0);
    if (added) {
      it->second = round(end);
      a.tail.push_back({it->second, room->id, &room->data});
      end = it->second + room->data.size();
    }
    const float right[3] = {w.face[2], 0, -w.face[0]};
    float* o = &q[records + i * kRecord];
    for (int k = 0; k < 3; ++k) o[k] = w.at[k] - right[k] * w.width / 2 + (k == 1 ? w.height / 2 : 0), o[3 + k] = right[k], o[6 + k] = k == 1, o[16 + k] = w.gain[k] + w.day * sky[k];
    o[9] = w.width, o[10] = w.height;
    std::copy(w.part, w.part + 4, o + 11);
    o[15] = float(it->second / 64), o[19] = w.glass;
  }
  q[36] = float(windows.size()), q[37] = float(records / 64);
}

}  // namespace tessera::render
