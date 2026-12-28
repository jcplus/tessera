// Ropes, cables and trailing threads: rows of points that keep their distance,
// hang by their weight, stream in the wind and lie on what is in their way.
#include "physics.hpp"

namespace tessera::physics {
namespace {

constexpr double kAir = 1.2, kSea = 1000;  // kg/m3
constexpr int kMost = 8192;                // points of all ropes together

Json xyz(V v) { return Json::list<double>({v.x, v.y, v.z}); }

const Body* named(const Bodies& bodies, int id) {
  for (const Body& b : bodies)
    if (b.id == id) return &b;
  return nullptr;
}

// Where an end is tied; false for one that hangs free.
bool tied(const Rope::End& e, const Bodies& bodies, V& at) {
  if (!e.held) return false;
  if (!e.body) return at = e.at, true;
  const Body* b = named(bodies, e.body);
  if (!b) return false;
  return at = b->p + b->q.rotate(e.at), true;
}

// Brings every length back to its own, all at once: a chain is a tridiagonal system.
void draw_in(std::vector<V>& p, const std::vector<double>& gives, double each) {
  const size_t n = p.size() - 1;
  static thread_local std::vector<V> way;
  static thread_local std::vector<double> diagonal, beside, wanted;
  way.resize(n), diagonal.resize(n), beside.resize(n), wanted.resize(n);
  for (int round = 0; round < 2; ++round) {
    for (size_t i = 0; i < n; ++i) {
      const V d = p[i + 1] - p[i];
      const double l = std::max(1e-9, len(d));
      way[i] = d * (1 / l), wanted[i] = l - each;
      diagonal[i] = (gives[i] + gives[i + 1]) * 1.0005;  // a little slack where both ends pull harder than it is long
      if (i) beside[i] = -gives[i] * dot(way[i], way[i - 1]);
    }
    for (size_t i = 1; i < n; ++i) {
      const double k = beside[i] / diagonal[i - 1];
      diagonal[i] -= k * beside[i], wanted[i] -= k * wanted[i - 1];
    }
    for (size_t i = n; i-- > 0;) {
      if (i + 1 < n) wanted[i] -= beside[i + 1] * wanted[i + 1];
      wanted[i] /= std::max(1e-9, diagonal[i]);
    }
    for (double& w : wanted) w = clamp(w, -each, each);
    for (size_t i = 0; i < n; ++i) p[i] = p[i] + way[i] * (wanted[i] * gives[i]), p[i + 1] = p[i + 1] - way[i] * (wanted[i] * gives[i + 1]);
  }
  // Drawn almost straight that goes too far; pair by pair the rest comes right.
  double worst = 0;
  const auto pair = [&](size_t i) {
    const V d = p[i + 1] - p[i];
    const double l = std::max(1e-9, len(d)), both = gives[i] + gives[i + 1];
    if (both <= 0) return;
    worst = std::max(worst, std::abs(l - each));
    const V to = d * ((l - each) / (l * both));
    p[i] = p[i] + to * gives[i], p[i + 1] = p[i + 1] - to * gives[i + 1];
  };
  for (int round = 0; round < 6; ++round) {
    worst = 0;
    for (size_t i = 0; i < n; ++i) pair(i);
    if (worst < each * 1e-5) break;
    for (size_t i = n; i-- > 0;) pair(i);
  }
}

}  // namespace

Json Rope::told() const {
  Json j = Json::object();
  j["id"] = id, j["a"] = a.held ? a.body : -1, j["b"] = b.held ? b.body : -1;
  j["length"] = length, j["radius"] = radius, j["weight"] = weight, j["color"] = int(color), j["points"] = int(p.size());
  j["laid"] = laid, j["taper"] = taper, j["frill"] = frill;
  if (gale > 0) j["gale"] = gale;
  if (joint) j["joint"] = joint;
  return j;
}

Rope make_rope(const Bodies& bodies, const std::vector<Rope>& others, const Json& args) {
  const auto within = [&](const char* what, double fallback, double least, double most) {
    const double v = args.num(what, fallback);
    if (!(v >= least && v <= most)) throw Error(std::string(what) + " of a rope is out of range");
    return v;
  };
  Rope r;
  // An end is tied to a body, to a place in the world, or to nothing.
  const auto end = [&](Rope::End& e, const char* body, const char* anchor) {
    const int id = args.integer(body, 0);
    const Body* on = id ? named(bodies, id) : nullptr;
    if (id && !on) throw Error("a rope is tied to an unknown body");
    e.held = on || args.has(anchor), e.body = id;
    const V at = args.has(anchor) ? vectorArg(args.get(anchor)) : on ? on->p : V{};
    e.at = on ? on->q.inv_rotate(at - on->p) : at;
    return at;
  };
  const V from = end(r.a, "a", "anchor"), to = end(r.b, "b", "anchor_b");
  if (!r.a.held) throw Error("a rope needs a or anchor");
  if (r.a.body && r.a.body == r.b.body) throw Error("a rope needs two different bodies");
  const double apart = r.b.held ? len(to - from) : 0;
  if (!r.b.held && !args.has("length")) throw Error("a rope with a free end needs length");
  r.length = within("length", apart, .05, 1000);
  if (apart > r.length * 1.0001) throw Error("a rope must reach from end to end");
  r.radius = within("radius", .02, .001, 1), r.weight = within("weight", 500 * std::numbers::pi * r.radius * r.radius, 1e-5, 1e4);
  r.lift = within("lift", 0, 0, 1), r.stiff = within("stiff", 0, 0, 1), r.curl = within("curl", 0, 0, 50), r.swirl = within("swirl", 0, 0, 20);
  r.gale = within("gale", 0, 0, 200), r.taper = within("taper", 0, 0, 1), r.frill = within("frill", 0, 0, 40), r.laid = int(within("laid", 0, 0, 7));
  if (r.laid == 1) throw Error("a rope is laid of 2 to 7 strands, 0 for a plain cord");
  if (r.laid && r.frill > 0) throw Error("a frill is not laid");
  const double color = within("color", 0x4a4238, 0, 0xffffff);
  r.color = uint32_t(color);
  const int parts = int(within("segments", clamp(std::ceil(r.length / std::max(.1, 6 * r.radius)), 4, 24), 1, 128));
  size_t all = size_t(parts) + 1;
  for (const Rope& o : others) all += o.p.size();
  if (all > size_t(kMost)) throw Error("too many points in ropes: at most 8192");
  V way = args.has("way") ? vectorArg(args.get("way")) : V{0, -1, 0};
  if (!(len(way) > 1e-9)) throw Error("way of a rope must not be zero");
  way = unit(way);
  // Laid out as a bow that has about its length; the first steps let it hang.
  const double sag = std::sqrt(std::max(0., r.length * r.length - apart * apart)) * .5;
  for (int i = 0; i <= parts; ++i) {
    const double t = double(i) / parts;
    r.p.push_back(r.b.held ? from + (to - from) * t + V{0, -sag * 4 * t * (1 - t), 0} : from + way * (r.length * t));
  }
  r.v.assign(r.p.size(), V{});
  return r;
}

bool swing(const Context& ctx, const WaterSurface& top, const Air& air, const Bodies& was, const Bodies& now, std::vector<Rope>& ropes, double dt) {
  if (ropes.empty()) return false;
  const double g = ctx.record("planet.state").num("gravity", 9.81);
  const Bodies walls = [&] {
    std::vector<std::array<double, 4>> about;
    for (const Rope& r : ropes) {
      std::array<double, 4> a{1e9, 1e9, -1e9, -1e9};
      for (const V& p : r.p) a = {std::min(a[0], p.x), std::min(a[1], p.z), std::max(a[2], p.x), std::max(a[3], p.z)};
      about.push_back({a[0] - 2, a[1] - 2, a[2] + 2, a[3] + 2});
    }
    Bodies w = standing(buildings(ctx, about));
    for (Body& b : standing(boulders(ctx))) w.push_back(std::move(b));
    return w;
  }();
  const auto boxed = [](const Bodies& all) {
    std::vector<std::pair<V, V>> out;
    for (const Body& s : all) out.push_back({s.least(), s.most()});
    return out;
  };
  const auto body_boxes = boxed(now), wall_boxes = boxed(walls);
  const int steps = std::clamp(int(std::ceil(dt * 90)), 1, 1600);
  const double h = dt / steps;
  const bool land = ctx.find("terrain.height") != nullptr;
  bool moved = false;
  // What goes by stirs the air as well.
  Draught draught(ctx);
  draught.people(ctx);
  for (const Body& b : now)
    if (!b.pinned) draught.add(b.p, b.velocity, std::min({b.half.x, b.half.y, b.half.z}), b.half.y, b.id);
  for (Rope& r : ropes) {
    const size_t n = r.p.size();
    const double each = r.length / double(n - 1);
    V a0, a1, b0, b1;
    const bool a = tied(r.a, now, a1), b = tied(r.b, now, b1);
    if (!tied(r.a, was, a0)) a0 = a1;
    if (!tied(r.b, was, b0)) b0 = b1;
    r.a.held = a, r.b.held = b;
    std::vector<double> gives(n, 1);
    if (a) gives[0] = 0;
    if (b) gives[n - 1] = 0;
    // What is near enough to be met; what it is tied to does not stop it.
    std::vector<const Solid*> near;
    // The box about it, with room for as far as it goes in this step.
    V lo = r.p[0], hi = lo;
    double fast = 0;
    const auto take = [&](V p) { lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)}, hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)}; };
    for (size_t i = 0; i < n; ++i) take(r.p[i]), fast = std::max(fast, len(r.v[i]));
    if (a) take(a1);
    if (b) take(b1);
    const double room = 1 + r.radius + (fast + g * dt + 5) * dt;
    const auto gather = [&](const Bodies& all, const std::vector<std::pair<V, V>>& boxes) {
      for (size_t k = 0; k < all.size(); ++k) {
        const auto& [least, most] = boxes[k];
        if (least.x > hi.x + room || most.x < lo.x - room || least.y > hi.y + room || most.y < lo.y - room || least.z > hi.z + room || most.z < lo.z - room) continue;
        if (!all[k].id || (all[k].id != r.a.body && all[k].id != r.b.body)) near.push_back(&all[k]);
      }
    };
    gather(now, body_boxes), gather(walls, wall_boxes);
    const Draught stir = draught.about(lo, hi, r.a.body, r.b.body);
    std::vector<V> wakes(n);
    if (stir.stirred())
      for (size_t i = 0; i < n; ++i) wakes[i] = stir.wakes(r.p[i]);
    double blown = 0;  // m/s, the most that crosses it
    const double bulk = std::numbers::pi * r.radius * r.radius, lift = kSea * bulk / r.weight;
    std::vector<V> old(n);
    r.age += dt;
    // Eddies about as wide as a third of its length, that change as they pass.
    const auto eddy = [&](V p) {
      const double w = 3 / r.length, t = r.age * std::max(.05, r.swirl * w * .5) + r.id * 7.3;
      const V q = p * w;
      return V{noise3({q.x + t, q.y, q.z + 11}) - .5, .6 * (noise3({q.x + 31, q.y + t, q.z}) - .5), noise3({q.x, q.y + 53, q.z + t}) - .5} * (2 * r.swirl);
    };
    // What streams past each point; it changes little within a twentieth of a second.
    struct Around { bool wet; V flow; };
    std::vector<Around> around(n);
    for (int step = 1; step <= steps; ++step) {
      const double t = double(step) / steps;
      old = r.p;
      for (size_t i = 0; i < n; ++i) {
        V& p = r.p[i];
        V& v = r.v[i];
        if (gives[i] == 0) {
          p = i ? b0 + (b1 - b0) * t : a0 + (a1 - a0) * t;
          continue;
        }
        const V run = unit(r.p[std::min(i + 1, n - 1)] - old[i ? i - 1 : 0]);
        if (step % 4 == 1) {
          const auto sea = top.past(p.x, p.z);
          const double ground = ctx.height(p.x, p.z);
          const bool wet = sea.sheets && p.y < sea.y && sea.y > ground + .02;
          around[i] = {wet, (wet ? V{} : wind_at(air, p, ground) + wakes[i]) + (r.swirl > 0 ? eddy(p) : V{})};
        }
        const auto [wet, flow] = around[i];
        v = v + V{0, -g * (wet ? 1 - lift : 1) * (1 - r.lift) * h, 0};
        // What flows across it takes it along, and along it hardly.
        const V past = flow - v, across = past - run * dot(past, run);
        if (!wet) blown = std::max(blown, len(across));
        const double k = .5 * (wet ? kSea : kAir) * 1.1 * 2 * r.radius / r.weight * h;
        v = v + across * (k * len(across) / (1 + k * len(across))) + (past - across) * (k * .02 * len(past) / (1 + k * .02 * len(past)));
        v = v * std::exp(-.12 * h);
        p = p + v * h;
      }
      if (r.stiff > 0 && n > 2) {
        // Each stretch springs back to the bow it grew with, which winds about it.
        const double bow = 2 * std::numbers::pi * r.curl * each, give = 1 - std::pow(1 - .9 * r.stiff, h * 30);
        V side = unit(cross(r.p[1] - r.p[0], std::abs(unit(r.p[1] - r.p[0]).y) < .9 ? basis[1] : basis[0]));
        for (size_t i = 1; i + 1 < n; ++i) {
          const V run = unit(r.p[i + 1] - r.p[i - 1]);
          side = unit(side - run * dot(side, run));
          const double a = r.id * 2.4 + double(i) * .55;
          const V want = (side * std::cos(a) + cross(run, side) * std::sin(a)) * (std::min(bow, 1.2) * each);
          const V fix = ((r.p[i + 1] + r.p[i - 1] - r.p[i] * 2) - want) * (.25 * give);
          r.p[i] = r.p[i] + fix * (2 * gives[i]), r.p[i - 1] = r.p[i - 1] - fix * gives[i - 1], r.p[i + 1] = r.p[i + 1] - fix * gives[i + 1];
        }
      }
      draw_in(r.p, gives, each);
      for (size_t i = 0; i < n; ++i) {
        if (gives[i] == 0) continue;
        V& p = r.p[i];
        const V free = p;
        for (const Solid* s : near) leave(*s, p, r.radius);
        if (land)
          if (const double ground = ctx.height(p.x, p.z); p.y < ground + r.radius) {
            // Out of the slope the short way: a steep wall holds it off, it does not lift it.
            const double e = .25;
            const V up = unit(V{ctx.height(p.x - e, p.z) - ctx.height(p.x + e, p.z), 2 * e, ctx.height(p.x, p.z - e) - ctx.height(p.x, p.z + e)});
            p = p + up * ((ground - p.y) * up.y + r.radius);
          }
        r.v[i] = (p - old[i]) * (1 / h);
        if (const V off = p - free; len(off) > 1e-9) {
          // It rubs on what it lies on.
          const V up = unit(off), slip = r.v[i] - up * dot(r.v[i], up);
          r.v[i] = slip * std::exp(-12 * h) + up * std::max(0., std::min(dot(r.v[i], up), 0.));
        }
        moved = moved || len(r.v[i]) > .002;
      }
    }
    // Too frail for such a wind: it lets go where it is tied last.
    if (r.gale > 0 && blown > r.gale) (r.b.held ? r.b : r.a).held = false, moved = true;
  }
  return moved;
}

// One rope by itself: `rows` rings of `sides` corners.
static Mesh draw_rope(const Rope& r, int laid, int sides, int rows) {
  Mesh m;
  const int n = int(r.p.size());
  const double turn = 2 * std::numbers::pi / (7 * r.radius);  // of the strands: once in three and a half times its thickness
  double color[3];
  MeshBuilder::rgb(r.color, 1, color);
  // What is the same for every row: the way out to each corner, and how far and how dark it is there.
  double around[35][2], out[35], shade[35];
  for (int k = 0; k < sides; ++k) {
    const double a = k * 2 * std::numbers::pi / sides;
    around[k][0] = std::cos(a), around[k][1] = std::sin(a), out[k] = shade[k] = 1;
    if (!laid) continue;
    // Round strands side by side, wound about the middle.
    const double part = std::numbers::pi / laid, b = std::fmod(a, 2 * part) - part, c = 1 / (1 + std::sin(part)), s = std::sin(part) * c;
    out[k] = c * std::cos(b) + std::sqrt(std::max(0., s * s - c * c * std::sin(b) * std::sin(b)));
    shade[k] = .35 + .65 * clamp((out[k] - .72) / .24, 0, 1);
  }
  float tone[35][3];
  for (int k = 0; k < sides; ++k)
    for (int c = 0; c < 3; ++c) tone[k][c] = float(std::pow(clamp(color[c] * shade[k], 0, 1), 2.2));
  auto& places = m.positions;
  auto& tones = m.colors;
  size_t to = 0;
  places.resize(size_t(rows * sides) * 3), tones.resize(places.size());
  // A smooth curve through its points.
  const auto on = [&](double t, V& run) {
    const int i = std::clamp(int(t), 0, n - 2);
    const double f = t - i;
    const V p1 = r.p[size_t(i)], p2 = r.p[size_t(i + 1)], p0 = i ? r.p[size_t(i - 1)] : p1 * 2 - p2, p3 = i + 2 < n ? r.p[size_t(i + 2)] : p2 * 2 - p1;
    const V a = p2 - p0, b = p0 * 2 - p1 * 5 + p2 * 4 - p3, c = p1 * 3 - p0 - p2 * 3 + p3;
    run = unit(a + b * (2 * f) + c * (3 * f * f));
    return p1 + (a * f + b * (f * f) + c * (f * f * f)) * .5;
  };
  V run;
  on(0, run);
  V side = unit(cross(run, std::abs(run.y) < .9 ? basis[1] : basis[0]));
  for (int i = 0; i < rows; ++i) {
    const double t = double(i) / (rows - 1), along = t * r.length;
    const V at = on(t * (n - 1), run);
    side = unit(side - run * dot(side, run));  // carried along, so that it does not twist
    const V other = cross(run, side);
    const double thick = r.radius * (1 - r.taper * t);
    double wide = 0, wave[2] = {};
    if (r.frill > 0) {
      // A band whose edges are longer than its middle, so that they lie in folds.
      const double w = along / (r.radius * r.frill), sway = 2 * std::sin(w * 1.3);
      wide = thick * r.frill * std::sin(std::numbers::pi * std::min(1., .12 + t * 3) * .5);
      wave[0] = std::sin(w * 5 + 2.1 + sway), wave[1] = std::sin(w * 5 + sway);
    }
    const double wound = laid ? along * turn : 0, cw = std::cos(wound), sw = std::sin(wound);
    for (int k = 0; k < sides; ++k) {
      V p;
      if (r.frill > 0) {
        const double u = 2. * k / (sides - 1) - 1, fold = wave[u > 0] * u * u * .55;
        p = at + side * (u * wide * (1 - .2 * std::abs(fold))) + other * (fold * wide);
      } else {
        const double x = around[k][0] * cw - around[k][1] * sw, y = around[k][1] * cw + around[k][0] * sw;
        p = at + (side * x + other * y) * (thick * out[k]);
      }
      places[to] = float(p.x), places[to + 1] = float(p.y), places[to + 2] = float(p.z);
      std::copy(tone[k], tone[k] + 3, &tones[to]);
      to += 3;
      if (i + 1 == rows || (r.frill > 0 && k + 1 == sides)) continue;
      const uint32_t u = uint32_t(i * sides + k), w = uint32_t(i * sides + (k + 1) % sides), s = uint32_t(sides);
      m.indices.insert(m.indices.end(), {u, w, w + s, u, w + s, u + s});
      if (r.frill > 0) m.indices.insert(m.indices.end(), {u, w + s, w, u, u + s, w + s});  // seen from both sides
    }
  }
  m.materials.reserve(size_t(rows * sides) * 4);
  for (int k = 0; k < rows * sides; ++k) m.materials.insert(m.materials.end(), {.85f, 0, .1f, .2f});
  if (r.frill <= 0)
    for (int k = 1; k + 1 < sides; ++k) {
      const uint32_t last = uint32_t((rows - 1) * sides);
      m.indices.insert(m.indices.end(), {0, uint32_t(k) + 1, uint32_t(k), last, last + uint32_t(k), last + uint32_t(k) + 1});
    }
  m.compute_normals();
  return m;
}

void presentRopes(const std::vector<Rope>& ropes, std::map<int, DrawnRope>& drawn, Scene& scene) {
  std::map<int, DrawnRope> kept;
  std::vector<const Mesh*> solid, soft;  // soft: what floats, thin enough for light to come through
  const V eye{scene.eye[0], scene.eye[1], scene.eye[2]};
  for (const Rope& r : ropes) {
    const int n = int(r.p.size());
    double away = 0;
    if (scene.has_eye) {
      away = 1e9;
      for (const V& p : r.p) away = std::min(away, len(p - eye));
      away = std::max(0., away - r.length / n);
    }
    // The lay of a rope shows from near by only.
    const bool near = away < 330 * r.radius, tiny = away > 700 * r.radius;
    const int laid = near ? std::min(r.laid, 7) : 0;
    const int sides = r.frill > 0 ? 7 : laid ? laid * 5 : tiny ? 4 : r.radius > .05 && away < 200 * r.radius ? 9 : 6;
    const double fine = laid ? 1.2 * r.radius : r.frill > 0 ? r.radius * r.frill * (tiny ? .6 : .3) : r.length / (n - 1) / (tiny ? 2 : away > 200 * r.radius ? 4 : 6);
    const int rows = std::clamp(int(std::ceil(r.length / fine)), n - 1, 600) + 1;
    DrawnRope& d = kept[r.id];
    if (auto was = drawn.find(r.id); was != drawn.end()) d = std::move(was->second);
    bool same = d.p.size() == r.p.size() && d.length == r.length && d.radius == r.radius && d.taper == r.taper && d.frill == r.frill && d.color == r.color && d.laid == laid && d.sides == sides && d.rows == rows;
    if (same) {
      const double wide = r.radius * std::max(1., r.frill);
      double room = 0;
      if (scene.pixel > 0) {
        // How near the eye comes to its surface.
        double gap = 1e9;
        for (size_t i = 0; i + 1 < r.p.size(); ++i) {
          const V along = r.p[i + 1] - r.p[i];
          gap = std::min(gap, len(r.p[i] + along * clamp(dot(eye - r.p[i], along) / std::max(1e-12, dot(along, along)), 0, 1) - eye));
        }
        // The curve goes up to a quarter farther than its points, and turning swings the edges.
        room = .5 * scene.pixel * std::max(0., gap - wide) / (1.25 + 2 * wide * (n - 1) / r.length);
      }
      for (size_t i = 0; same && i < r.p.size(); ++i) same = len(r.p[i] - d.p[i]) <= room;
    }
    if (!same) d = {r.p, r.length, r.radius, r.taper, r.frill, r.color, laid, sides, rows, draw_rope(r, laid, sides, rows)};
    (r.frill > 0 || r.lift > .5 ? soft : solid).push_back(&d.mesh);
  }
  drawn.swap(kept);
  const auto show = [&](const char* name, const std::vector<const Mesh*>& parts) {
    if (parts.empty()) return;
    Mesh all;
    all.name = name;
    size_t corners = 0, faces = 0;
    for (const Mesh* m : parts) corners += m->positions.size(), faces += m->indices.size();
    all.positions.reserve(corners), all.normals.reserve(corners), all.colors.reserve(corners), all.materials.reserve(corners / 3 * 4), all.indices.reserve(faces);
    for (const Mesh* m : parts) {
      const uint32_t first = uint32_t(all.positions.size() / 3);
      const auto put = [](std::vector<float>& to, const std::vector<float>& from) { to.insert(to.end(), from.begin(), from.end()); };
      put(all.positions, m->positions), put(all.normals, m->normals), put(all.colors, m->colors), put(all.materials, m->materials);
      const size_t from = all.indices.size();
      all.indices.insert(all.indices.end(), m->indices.begin(), m->indices.end());
      for (uint32_t *i = all.indices.data() + from, *end = all.indices.data() + all.indices.size(); i != end; ++i) *i += first;
    }
    scene.add(std::move(all));
  };
  show("physics.ropes", solid), show("physics.feelers", soft);
}

Json save_ropes(const std::vector<Rope>& ropes) {
  Json all = Json::array();
  for (const Rope& r : ropes) {
    Json j = r.told();
    j["pa"] = xyz(r.a.at), j["pb"] = xyz(r.b.at);
    std::vector<double> rows;
    for (size_t i = 0; i < r.p.size(); ++i) rows.insert(rows.end(), {r.p[i].x, r.p[i].y, r.p[i].z, r.v[i].x, r.v[i].y, r.v[i].z});
    j["at"] = Json::list(rows);
    j["make"] = Json::list<double>({r.lift, r.stiff, r.curl, r.swirl, r.age});
    all.push(std::move(j));
  }
  return all;
}

std::vector<Rope> load_ropes(const Json& all) {
  std::vector<Rope> out;
  for (const Json& j : all.items()) {
    Rope r;
    r.id = j.integer("id", 0), r.joint = j.integer("joint", 0);
    const auto end = [&](Rope::End& e, const char* body, const char* at) { e.body = std::max(0, j.integer(body, -1)), e.held = j.integer(body, -1) >= 0, e.at = vectorArg(j.get(at)); };
    end(r.a, "a", "pa"), end(r.b, "b", "pb");
    r.length = j.num("length", 1), r.radius = j.num("radius", .02), r.weight = j.num("weight", 1), r.color = uint32_t(j.num("color", 0));
    r.gale = j.num("gale", 0), r.laid = j.integer("laid", 0), r.taper = j.num("taper", 0), r.frill = j.num("frill", 0);
    if (const Json& m = j.get("make"); m.size() == 5) r.lift = m[0].number(), r.stiff = m[1].number(), r.curl = m[2].number(), r.swirl = m[3].number(), r.age = m[4].number();
    const Json& rows = j.get("at");
    for (size_t i = 0; i + 5 < rows.size(); i += 6) {
      const auto v = [&](size_t k) { return rows[i + k].number(); };
      r.p.push_back({v(0), v(1), v(2)}), r.v.push_back({v(3), v(4), v(5)});
    }
    if (r.p.size() < 2) throw Error("a saved rope has no points");
    out.push_back(std::move(r));
  }
  return out;
}

}  // namespace tessera::physics
