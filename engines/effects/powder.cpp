// Snow thrown into the air: grains, clods and the lumps that trail dust.
#include "powder.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::effects {
namespace {

constexpr double kFalls = 8.6, kLies = 240;  // m/s2; s that a clod stays
constexpr double kStep = 1. / 60;

double snow_top(const Context& ctx, double x, double z) { return ctx.height(x, z) + drift_at(ctx, x, z); }
bool on_map(const Context& ctx, V3 p) { return p.x >= 0 && p.z >= 0 && p.x <= ctx.n - 1 && p.z <= ctx.n - 1; }

double life_of(double luck) { return 1.1 + 3.4 * luck * luck; }
// Air slows light snow almost at once; after that it sinks and goes with the wind.
V3 flown(V3 from, V3 way, double age, double luck, V3 wind) {
  const double own = std::fmod(luck * 7.31, 1), heavy = .2 + .42 * own * own, slowed = heavy * (1 - std::exp(-age / heavy));
  V3 p = from + way * slowed + wind * ((.95 - 1.1 * heavy) * (age - slowed));
  p.y -= (.3 + 1.7 * heavy) * (age - slowed);
  const double loose = eased((age - .05) / 1.35);
  auto swirl = [](V3 q, double t) { return V3{swells(q.z * .9 + t * .23, q.y * .9 + 7), .6 * swells(q.x * .8 + t * .19, q.z * .8 + 31), swells(q.x * .9 + t * .21, q.y * .9 + 57)}; };
  const V3 seed = from * 1.3 + way * .35 + V3{1, 1, 1} * (luck * 2);
  return p + swirl(seed, age) * (.24 * loose) + swirl(seed * 4 + V3{1, 1, 1} * luck, age * 2) * (.05 * loose);
}
V3 tossed(V3 from, V3 way, double t) { return from + way * (.94 * t) - V3{0, .5 * kFalls * t * t, 0}; }

// A rough little block: flat faces cut off a ball, one closed surface.
Mesh block() {
  MeshBuilder b;
  const double white[3] = {.92, .94, 1};
  uint32_t seed = 77;
  std::vector<std::pair<V3, double>> cuts;
  for (int i = 0; i < 13; ++i) {
    const double u = draw_from(seed) * 2 - 1, a = 2 * M_PI * draw_from(seed), r = std::sqrt(1 - u * u);
    cuts.push_back({{r * std::cos(a), u, r * std::sin(a)}, .62 + .34 * draw_from(seed)});
  }
  constexpr int kRound = 10, kUp = 6;
  auto put = [&](double up, double turn) {
    V3 p{std::sin(up) * std::cos(turn), std::cos(up), std::sin(up) * std::sin(turn)};
    double reach = 1;
    for (const auto& [way, deep] : cuts)
      if (const double d = dot(p, way); d > .1) reach = std::min(reach, deep / d);
    b.vertex(p.x * reach, p.y * reach * .8, p.z * reach * .9, white);
  };
  put(0, 0);
  for (int j = 1; j < kUp; ++j)
    for (int i = 0; i < kRound; ++i) put(M_PI * j / kUp, 2 * M_PI * (i + .5 * (j & 1)) / kRound);
  put(M_PI, 0);
  const uint32_t last = 1 + (kUp - 1) * kRound;
  auto on = [](int j, int i) { return uint32_t(1 + (j - 1) * kRound + i % kRound); };
  auto face = [&](uint32_t p, uint32_t q, uint32_t r) { b.m.indices.insert(b.m.indices.end(), {p, q, r}); };
  for (int i = 0; i < kRound; ++i) {
    face(0, on(1, i + 1), on(1, i)), face(last, on(kUp - 1, i), on(kUp - 1, i + 1));
    for (int j = 1; j + 1 < kUp; ++j) face(on(j, i), on(j, i + 1), on(j + 1, i)), face(on(j, i + 1), on(j + 1, i + 1), on(j + 1, i));
  }
  Mesh m = b.done("effects.clod");
  m.compute_normals();
  return m;
}

}  // namespace

void Powder::grain(V3 at, V3 way) {
  if (grains_.size() >= kGrains) grains_.erase(grains_.begin(), grains_.begin() + kGrains / 8);  // the oldest make room
  grains_.push_back({at, way, clock_, dice(), -1});
}
void Powder::clod(V3 at, V3 way) {
  if (clods_.size() >= kClods) clods_.erase(clods_.begin(), clods_.begin() + kClods / 8);
  clods_.push_back({at, way, clock_, dice(), -1});
}

void Powder::splash(V3 at, double r, double power, double amount) {
  const double phase = 2 * M_PI * dice();
  // The sheet is torn into tongues.
  auto tongue = [&](double a) { return std::max(.12, .6 + .26 * std::sin(a * 5 + phase) + .2 * std::sin(a * 9 + phase * 3.1) + .15 * std::sin(a * 17 + phase * 1.7) + .1 * std::sin(a * 31 + phase * 5.3)); };
  auto ring = [&](int count, bool small, double speed, double gather, double rise, double spread, double room) {
    for (int i = 0; i < count; ++i) {
      const double a = 2 * M_PI * dice(), fast = speed * power * tongue(a) * std::pow(dice(), gather), up = rise + spread * (dice() + dice() - 1), c = std::cos(a), s = std::sin(a);
      const double from = r * (.82 + room * (dice() + dice() - 1));
      const V3 p{at.x + c * from, at.y + .03 * dice(), at.z + s * from}, way{c * fast * std::cos(up), fast * std::sin(up), s * fast * std::cos(up)};
      small ? grain(p, way) : clod(p, way);
    }
  };
  ring(int(4600 * amount), true, 6.4, .42, 1.17, .16, .12);
  ring(int(2200 * amount), true, 3.6, .8, .95, .5, .3);
  ring(int(420 * amount), false, 4.4, .55, 1.12, .3, .2);
  dust_.push({{at.x, at.y + .02, at.z}, {0, 1.2 * power, 0}, r * 1.4, 3.4 * power, .15 * amount});
  for (int i = 0, count = int(20 + 76 * amount); i < count; ++i) {
    const double a = phase + (i + .8 * dice()) / count * 2 * M_PI, c = std::cos(a), s = std::sin(a), up = .62 + .62 * dice(), fast = std::min(power * (1.8 + 2.9 * std::pow(dice(), 1.3)), 2.7 / std::cos(up));
    lump({at.x + c * r, at.y + .04, at.z + s * r}, {c * std::cos(up) * fast, std::sin(up) * fast, s * std::cos(up) * fast}, r * (.12 + .2 * std::pow(dice(), 1.6)));
  }
}

void Powder::plough(V3 at, V3 speed, double r, double deep, double dt) {
  const double fast = std::hypot(speed.x, speed.z), small = std::min(1., (r / .3) * (r / .3) * 3);
  if (fast < .15 || deep <= .004) return;
  const double nx = speed.x / fast, nz = speed.z / fast, much = std::min(1.6, deep / r * 1.8) * dt;
  auto spray = [&](double rate, bool fine, double lift, double side) {
    const double want = rate * much * small * std::min(2.4, fast);
    const int count = int(want) + (dice() < want - std::floor(want));
    for (int i = 0; i < count; ++i) {
      const double a = (dice() - .5) * 2.7, c = std::cos(a), s = std::sin(a), ox = nx * c - nz * s, oz = nz * c + nx * s;
      const double out = fast * (.25 + side * std::pow(dice(), 1.6)), up = fast * lift * dice() * (.6 + .8 * dice()), wide = r * (.72 + .3 * dice());
      const V3 p{at.x + ox * wide, at.y + .03 * dice(), at.z + oz * wide}, way{speed.x * .42 + ox * out, .25 * small + up, speed.z * .42 + oz * out};
      fine ? grain(p, way) : clod(p, way);
    }
  };
  spray(2400, true, .72, .62), spray(r > .15 ? 180 : 300, false, .55, .62);
  // Lumps peel off both shoulders and leave a low wall of dust behind.
  if (r > .15)
    for (double chance = std::min(fast * much * 56, 20.); chance > 0; --chance) {
      if (dice() > chance) continue;
      const double a = (dice() < .5 ? -1 : 1) * (.55 + .75 * dice()), c = std::cos(a), s = std::sin(a), ox = nx * c - nz * s, oz = nz * c + nx * s, out = fast * (.18 + .42 * dice());
      lump({at.x + ox * r, at.y + .03, at.z + oz * r}, {speed.x * .4 + ox * out, fast * (.14 + .66 * std::pow(dice(), 1.6)), speed.z * .4 + oz * out}, r * (.18 + .24 * dice()));
    }
}

void Powder::fall(V3 at, double turn, double size, double load) {
  const double c = std::cos(turn), s = std::sin(turn), much = size * load;
  auto scatter = [&](int count, bool fine, double puff) {
    for (int i = 0; i < count; ++i) {
      const double along = size * (.25 + .75 * dice()), aside = size * .7 * (dice() - .5) * (1 - along / size * .5);
      const V3 p{at.x + c * along - s * aside, at.y - along * .3 + .05, at.z + s * along + c * aside};
      const V3 way{c * (.3 + .7 * dice()) + (dice() - .5) * puff, -.6 - 1.6 * dice(), s * (.3 + .7 * dice()) + (dice() - .5) * puff};
      fine ? grain(p, way) : clod(p, way);
    }
  };
  scatter(int(120 * much), true, 1.1), scatter(int(16 * much), false, .5);
  dust_.push({{at.x + c * size * .6, at.y - size * .2, at.z + s * size * .6}, {c * .5, -1.5, s * .5}, .16 + size * .2, .4, std::min(1.6, much * 1.1)});
}

void Powder::kick(V3 at, V3 heading, double speed) {
  const int count = int(60 * std::min(1., speed / 1.4));
  for (int i = 0; i < count; ++i) {
    const double a = 2 * M_PI * dice(), out = .1 + .05 * dice(), luck = dice(), fast = .25 + .75 * luck * luck, x = std::cos(a), z = std::sin(a) * 1.6;
    const V3 p{at.x + x * out, at.y + .01, at.z + z * out}, way{x * fast + heading.x * .35, .35 + dice(), z * fast + heading.z * .35};
    i % 7 ? grain(p, way) : clod(p, way);
  }
}

void Powder::tick(const Context& ctx, double dt) {
  const Json& air = ctx.record("weather.state");
  const Json& w = air.get("wind");
  // Near the ground it blows less than at the height it is told for.
  wind_ = w.size() == 2 ? V3{w[0].number() * .35, 0, w[1].number() * .35} : V3{};
  const Channel* snow = ctx.find("weather.snow");
  const bool lies = snow && std::any_of(snow->data.begin(), snow->data.end(), [](float v) { return v > .02f; });
  if (lies) {
    const auto poses = ctx.tables.find("physics.poses");
    if (poses != ctx.tables.end() && poses->second.comps == 15) {
      const auto& p = poses->second.data;
      std::unordered_map<int, const Json*> known;
      std::unordered_map<int, bool> now;
      for (size_t i = 0; i + 14 < p.size(); i += 15) {
        const V3 at{p[i + 1], p[i + 2], p[i + 3]}, v{p[i + 8], p[i + 9], p[i + 10]};
        const int id = int(p[i]);
        const auto before = in_.find(id);
        const double depth = snow_at(ctx, at.x, at.z);
        if (depth < .02 || !on_map(ctx, at) || (len(v) < .15 && before != in_.end())) {
          if (before != in_.end()) now[id] = before->second;
          continue;
        }
        if (known.empty())
          for (const Json& j : ctx.record("physics.bodies").items()) known[j.integer("id", 0)] = &j;
        const auto of = known.find(id);
        if (of == known.end() || of->second->flag("pinned", false)) continue;
        const Solid s = solid_of(*of->second);
        const double top = snow_top(ctx, at.x, at.z), foot = at.y - s.p.y + s.least().y, r = std::sqrt(s.extent({1, 0, 0}) * s.extent({0, 0, 1})), deep = std::min(top - foot, sink_in(depth));
        const bool in = foot < top + .01;
        now[id] = in;
        if (!in) continue;
        // The snow has stopped what fell by the time it is seen: how fast it came is in the contacts.
        double hit = std::max(0., -v.y);
        for (const Json& c : ctx.record("physics.contacts").items())
          if (c.integer("body", 0) == id && c.text("with", "") == "ground") hit = std::max(hit, c.num("speed", 0));
        const V3 on{at.x, top, at.z};
        if ((before == in_.end() || !before->second) && hit > 1.2) splash(on, r * .95, std::min(1.1, .34 + hit * .13), std::min(1., .2 + hit * .15) * std::min(1., depth / .08));
        plough(on, v, r, deep, dt);
      }
      in_.swap(now);
    }
    for (const Json& s : ctx.record("people.steps").items()) {
      if (s.size() < 11 || s[0].number() <= stepped_) continue;
      stepped_ = s[0].number();
      const double x = s[3].number(), z = s[5].number(), yaw = s[6].number(), speed = s[7].number();
      if (speed > .3 && snow_at(ctx, x, z) > .03) kick({x, snow_top(ctx, x, z), z}, V3{std::sin(yaw), 0, std::cos(yaw)} * std::min(3., speed), speed);
    }
  } else in_.clear();
  for (const Json& s : ctx.record("flora.shed").items()) {
    if (s.size() < 7 || s[0].number() <= shed_) continue;
    shed_ = s[0].number();
    fall({s[1].number(), s[2].number(), s[3].number()}, s[4].number(), s[5].number(), s[6].number());
  }
  if (!busy()) return;
  clock_ += dt;
  // Even steps, whatever the ticks are.
  for (step_ = std::min(step_ + dt, .1); step_ >= kStep - 1e-9; step_ -= kStep) {
    for (Lump& l : lumps_) {
      const double fast = len(l.way);
      l.way = l.way * std::exp(-kStep * (.5 + .12 * fast)), l.way.y -= kFalls * kStep, l.at = l.at + l.way * kStep;
      l.left -= kStep * (1 + 1.2 * dice());
      if (l.at.y < snow_top(ctx, l.at.x, l.at.z) - .02) l.left = 0;
      if (l.left > 0) dust_.push({l.at, l.way * .62, std::max(l.size * (1.7 - .8 * l.left), .7 * Dust::kCell), .35, kStep * 21 * std::pow(l.left, 1.4) * std::min(1., .2 + fast * .22)});
    }
    std::erase_if(lumps_, [](const Lump& l) { return l.left <= 0; });
    // The air moves in steps twice as long.
    if (int64_t(std::llround(clock_ / kStep)) % 2 == 0) dust_.step(ctx, 2 * kStep, wind_);
  }
  std::erase_if(grains_, [&](const Bit& g) { return clock_ - g.born > life_of(g.luck); });
  for (Bit& c : clods_) {
    if (c.lands >= 0) continue;
    const double age = clock_ - c.born;
    const V3 p = tossed(c.at, c.way, age);
    if (p.y > snow_top(ctx, p.x, p.z) || c.way.y - kFalls * age > 0) continue;
    double lo = std::max(0., age - dt), hi = age;
    for (int i = 0; i < 6; ++i) {
      const double mid = (lo + hi) / 2;
      const V3 q = tossed(c.at, c.way, mid);
      (q.y < snow_top(ctx, q.x, q.z) ? hi : lo) = mid;
    }
    c.lands = hi;
  }
  std::erase_if(clods_, [&](const Bit& c) { return clock_ - c.born > kLies || (c.lands < 0 && clock_ - c.born > 6) || !lies; });
}

void Powder::present(const Context& ctx, Scene& scene) const {
  const V3 eye{scene.eye[0], scene.eye[1], scene.eye[2]};
  const double pixel = scene.pixel > 0 ? scene.pixel : .0013;
  if (!grains_.empty() && scene.wants("effects.snow")) {
    // A grain is seen as the short line it draws.
    MeshBuilder b;
    const double white[3] = {.92, .94, 1};
    for (int k = 0; k < 2; ++k) {
      const double u = k ? 0 : .5, v = k ? .5 : 0;
      b.vertex(-u, -v, -.5, white), b.vertex(u, v, -.5, white), b.vertex(u, v, .5, white), b.vertex(-u, -v, .5, white);
      const uint32_t at = uint32_t(k * 4);
      b.m.indices.insert(b.m.indices.end(), {at, at + 1, at + 2, at, at + 2, at + 3});
    }
    Mesh m = b.done("effects.snow");
    m.double_sided = m.glows = true, m.casts_shadow = false;
    // It passes most of the light on, so it blazes with the sun behind it,
    // whichever way it is turned.
    const Json& light = ctx.record("weather.state").get("light");
    auto three = [&](const char* key, V3 fallback) {
      const Json& v = light.get(key);
      return v.size() == 3 ? V3{v[0].number(), v[1].number(), v[2].number()} : fallback;
    };
    const V3 sun = three("sun", {.5, .7, .5}), beam = three("sun_color", {1, .95, .85}), sky = three("sky", {.6, .7, .85});
    scene.add(std::move(m));
    auto& list = scene.instances["effects.snow"];
    for (const Bit& g : grains_) {
      const double age = clock_ - g.born, life = life_of(g.luck);
      if (age <= 0) continue;
      const V3 now = flown(g.at, g.way, age, g.luck, wind_), was = flown(g.at, g.way, std::max(0., age - .02), g.luck, wind_), d = now - was;
      if (now.y < snow_top(ctx, now.x, now.z)) continue;
      const double size = .0009 + .0022 * std::pow(std::fmod(g.luck * 91.7, 1), 5), wide = std::max(2 * size, scene.has_eye ? pixel * len(now - eye) : .01) * eased((life - age) / (life * .45));
      const double flash = std::fmod(g.luck * 13.7, 1) > .72 ? 2 * std::pow(std::fabs(std::sin(clock_ * (4 + 9 * g.luck) + g.luck * 60)), 24) : 0;
      Instance in;
      in.x = float(now.x), in.y = float(now.y), in.z = float(now.z), in.yaw = float(std::atan2(d.x, d.z)), in.pitch = float(std::atan2(d.y, std::hypot(d.x, d.z)));
      in.sx = in.sy = float(wide), in.sz = float(std::max(wide, len(d)));
      const V3 look = now - eye;
      const double toward = scene.has_eye ? dot(look, sun) / std::max(1e-6, len(look)) : 0, on = .66;
      const double phase = std::min(1.1, (1 - on * on) / std::pow(1 + on * on - 2 * on * toward, 1.5) * .3 + .3) * (1 + flash);
      in.r = float(beam.x * phase + sky.x * .6), in.g = float(beam.y * phase + sky.y * .6), in.b = float(beam.z * phase + sky.z * .6);
      list.push_back(in);
    }
  }
  if (!clods_.empty() && scene.wants("effects.clod")) {
    scene.add(block());
    auto& list = scene.instances["effects.clod"];
    for (const Bit& c : clods_) {
      const double age = clock_ - c.born, fly = c.lands >= 0 ? std::min(age, c.lands) : age, spin = fly * (6 + 16 * std::fmod(c.luck * 3.1, 1)) + c.luck * 40;
      const double size = (.003 + .024 * std::pow(std::fmod(c.luck * 17.3, 1), 5)) * (c.way.y < 0 ? 1.9 : 1) * eased((kLies - age) / 20);
      V3 p = tossed(c.at, c.way, fly);
      if (c.lands >= 0 && age >= c.lands) p.y = snow_top(ctx, p.x, p.z) - size * .15;
      Instance in;
      in.x = float(p.x), in.y = float(p.y), in.z = float(p.z), in.sx = in.sy = in.sz = float(size);
      in.yaw = float(c.luck * 40), in.pitch = float(spin), in.roll = float(.7 * spin);
      list.push_back(in);
    }
  }
  dust_.present(scene);
}

Json Powder::save() const {
  Json s = Json::object();
  s["seed"] = double(seed_), s["shed"] = shed_, s["stepped"] = stepped_;
  Json in = Json::array();
  for (const auto& [id, was] : in_) in.push(Json::list(std::vector<double>{double(id), double(was)}));
  s["in"] = in;
  if (!busy()) return s;
  s["clock"] = clock_, s["step"] = step_, s["dust"] = dust_.save();
  auto bits = [](const std::vector<Bit>& all) {
    Json out = Json::array();
    for (const Bit& b : all) out.push(Json::list(std::vector<double>{b.at.x, b.at.y, b.at.z, b.way.x, b.way.y, b.way.z, b.born, b.luck, b.lands}));
    return out;
  };
  s["grains"] = bits(grains_), s["clods"] = bits(clods_);
  Json lumps = Json::array();
  for (const Lump& l : lumps_) lumps.push(Json::list(std::vector<double>{l.at.x, l.at.y, l.at.z, l.way.x, l.way.y, l.way.z, l.size, l.left}));
  s["lumps"] = lumps;
  return s;
}
void Powder::load(const Json& s) {
  clear();
  if (!s.is_object()) return;
  seed_ = uint32_t(s.num("seed", 3)), shed_ = s.num("shed", 0), stepped_ = s.num("stepped", 0), clock_ = s.num("clock", 0), step_ = s.num("step", 0);
  for (const Json& i : s.get("in").items())
    if (i.size() == 2) in_[int(i[0].number())] = i[1].number() != 0;
  auto bits = [](const Json& from, std::vector<Bit>& to) {
    for (const Json& b : from.items())
      if (b.size() == 9) to.push_back({{b[0].number(), b[1].number(), b[2].number()}, {b[3].number(), b[4].number(), b[5].number()}, b[6].number(), b[7].number(), b[8].number()});
  };
  bits(s.get("grains"), grains_), bits(s.get("clods"), clods_);
  for (const Json& l : s.get("lumps").items())
    if (l.size() == 8) lumps_.push_back({{l[0].number(), l[1].number(), l[2].number()}, {l[3].number(), l[4].number(), l[5].number()}, l[6].number(), l[7].number()});
  dust_.load(s.get("dust"));
}

}  // namespace tessera::effects
