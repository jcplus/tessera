#include <algorithm>
#include <cmath>

#include "fauna.hpp"
#include "tessera/kernel/grid.hpp"

namespace tessera::fauna {

namespace {

constexpr size_t kMounts = 16, kSpecks = 4000;
constexpr double kStiffest = 3;  // m/s2 a mount gathers or loses speed

double length_of(const Mesh& m, int clip) { return clip >= 0 && m.skin ? double(m.skin->clips[size_t(clip)].duration) : 1; }

V3 at_length(const std::vector<Vec2>& p, const std::vector<double>& along, double s) {
  const size_t i = size_t(std::upper_bound(along.begin(), along.end(), s) - along.begin());
  const size_t b = std::clamp<size_t>(i, 1, p.size() - 1), a = b - 1;
  const double span = along[b] - along[a], t = span > 0 ? (s - along[a]) / span : 0;
  return {p[a].x + (p[b].x - p[a].x) * t, 0, p[a].z + (p[b].z - p[a].z) * t};
}

// Gait by Froude number, speed^2 / (g leg).
const char* gait(double v, double height) {
  if (v < .1) return "idle";
  const double fr = v * v / (9.81 * .6 * height);
  return fr < .45 ? "walk" : fr < 2.2 ? "trot" : "gallop";
}

double stride_of(const std::string& clip, double height) {
  const double leg = .6 * height;
  if (clip == "walk") return 4 * leg * std::sin(.32);
  if (clip == "trot") return 4 * leg * std::sin(.45);
  return body::gallop_stride(height);
}

void linear(uint32_t hex, double f, float out[3]) {
  double c[3];
  MeshBuilder::rgb(hex, f, c);
  for (int k = 0; k < 3; ++k) out[k] = float(c[k]);
}

uint32_t colour_of(const Design& d, const std::string& region, uint32_t other) {
  const Json j = d.describe();
  const Json& c = j.get("colors").get(region);
  if (c.is_number()) return uint32_t(c.number());
  return other;
}

}  // namespace

Json Riding::add(Context& ctx, const Json& a) {
  if (mounts_.size() >= kMounts) throw Error("at most 16 mounts");
  Mount m;
  m.path = read_path(a.get("path"));
  if (m.path.size() < 2) throw Error("a ride needs a path of at least two points");
  m.along = {0};
  for (size_t i = 0; i < m.path.size(); ++i) {
    const Vec2& p = m.path[i];
    if (p.x < 0 || p.z < 0 || p.x > ctx.n - 1 || p.z > ctx.n - 1) throw Error("the path leaves the world");
    if (i) m.along.push_back(m.along.back() + std::hypot(p.x - m.path[i - 1].x, p.z - m.path[i - 1].z));
  }
  if (m.along.back() < 1) throw Error("the path is shorter than a metre");
  m.speed = a.num("speed", 9);
  if (m.speed < 0 || m.speed > 20) throw Error("speed must be 0..20 m/s");
  m.s = a.num("at", 0);
  if (m.s < 0 || m.s > m.along.back()) throw Error("at must lie on the path");
  m.loop = a.flag("loop", false), m.mane = a.flag("mane", true);
  m.v = a.flag("running", true) ? m.speed : 0;
  m.horse = a.has("horse") ? body::read(a.get("horse")) : body::preset("horse");
  if (m.horse.type != "quadruped") throw Error("a mount needs a quadruped body");
  const Json& r = a.get("rider");
  m.ridden = !(r.is_bool() && !r.boolean());
  if (m.ridden) {
    m.rider = a.has("rider") ? body::read(r) : body::preset("man");
    if (m.rider.type != "biped") throw Error("a rider needs a biped body");
  }
  const Json& c = a.get("cloth");
  if (!(c.is_bool() && !c.boolean())) m.cloth = c.is_number() ? uint32_t(c.number()) & 0xffffff : 0x8a2f24;
  m.horse_mesh = body::cached(m.horse);
  if (m.ridden) m.rider_mesh = body::cached(m.rider);
  m.id = next_++;
  place(ctx, m, 0);
  mounts_.push_back(std::move(m));
  dressed_ = false;
  Json out = Json::object();
  out["id"] = mounts_.back().id;
  return out;
}

Json Riding::pace(const Json& a) {
  const double speed = a.num("speed", -1);
  if (speed < 0 || speed > 20) throw Error("speed must be 0..20 m/s");
  const int id = a.integer("id", mounts_.empty() ? -1 : mounts_.front().id);
  for (Mount& m : mounts_)
    if (m.id == id) {
      m.speed = speed;
      Json out = Json::object();
      out["id"] = id;
      return out;
    }
  throw Error("no mount of that id");
}

Json Riding::dismiss(const Json& a) {
  const size_t before = mounts_.size();
  if (a.has("id")) {
    const int id = a.integer("id", -1);
    mounts_.erase(std::remove_if(mounts_.begin(), mounts_.end(), [&](const Mount& m) { return m.id == id; }), mounts_.end());
  } else mounts_.clear();
  dressed_ = false;
  if (mounts_.empty()) dust_.clear(), drape_.clear();
  Json out = Json::object();
  out["removed"] = int(before - mounts_.size());
  return out;
}

void Riding::clear() {
  mounts_.clear(), dust_.clear(), drape_.clear();
  dressed_ = false, next_ = 1, clock_ = 0, seed_ = 1;
}

Pose Riding::horse_pose(const Mount& m) const {
  const Skin& s = *m.horse_mesh->skin;
  return pose_of(s, s.clip(m.clip), m.time);
}
Pose Riding::rider_pose(const Mount& m) const {
  const Skin& s = *m.rider_mesh->skin;
  return pose_of(s, s.clip("ride"), m.rider_time);
}

void Riding::place(Context& ctx, Mount& m, double dt) {
  const double total = m.along.back();
  const double want = !m.loop && total - m.s <= m.v * m.v / (2 * kStiffest) + .05 ? 0 : m.speed;
  m.v += clamp(want - m.v, -kStiffest * dt, kStiffest * dt);
  if (!m.loop && total - m.s < .1) m.v = 0;
  const double went = m.v * dt, height = m.horse.get("height");
  m.s += went;
  if (m.s >= total) {
    if (m.loop) dressed_ = false;  // set down at the start anew, hair and all
    m.s = m.loop ? std::fmod(m.s, total) : total;
  }
  const std::string clip = gait(m.v, height);
  if (clip == "idle") m.phase += dt / 5;
  else m.phase += went / stride_of(clip, height);
  m.phase -= std::floor(m.phase);
  m.clip = clip;
  m.time = m.phase * length_of(*m.horse_mesh, m.horse_mesh->skin->clip(clip));
  const V3 at = at_length(m.path, m.along, m.s);
  const V3 ahead = at_length(m.path, m.along, std::min(total, m.s + 1.5)), back = at_length(m.path, m.along, std::max(0.0, m.s - .5));
  m.stance = {at.x, ctx.height(at.x, at.z), at.z, std::atan2(ahead.x - back.x, ahead.z - back.z)};
  if (m.ridden) {
    // The seat is on the back behind the withers and goes as the back goes.
    const Skin& s = *m.horse_mesh->skin;
    const int chest = body::joint_of(s, "chest");
    const std::vector<V3> rest = body::rest_joints(s);
    const double girth = m.horse.get("girth") * m.horse.get("length");
    const V3 seat = body::carried(s, horse_pose(m), chest, rest[size_t(chest)] + V3{0, girth * .96 + .08, .04});
    const V3 w = m.stance.point(seat);
    m.seat = {w.x, w.y, w.z, m.stance.yaw};
    m.rider_time = m.clip == "idle" ? 0 : m.phase * length_of(*m.rider_mesh, m.rider_mesh->skin->clip("ride"));
  }
}

void Riding::dress() {
  drape_.clear();
  Rng r(seed_);
  auto spread = [&](double w) { return (r() - .5) * w; };
  for (size_t i = 0; i < mounts_.size(); ++i) {
    const Mount& m = mounts_[i];
    const Skin& s = *m.horse_mesh->skin;
    const std::vector<V3> rest = body::rest_joints(s);
    auto at = [&](const char* n) { return rest[size_t(body::joint_of(s, n))]; };
    const int owner = int(i * 2), neck = body::joint_of(s, "neck"), head = body::joint_of(s, "head");
    const double L = m.horse.get("length"), R = m.horse.get("girth") * L;
    const uint32_t hair = colour_of(m.horse, "accent", 0x141012);
    float colour[3];
    if (m.mane) {
      const V3 nb = rest[size_t(neck)], hb = rest[size_t(head)];
      const V3 up = unit(cross(hb - nb, V3{1, 0, 0}) * -1);
      const V3 crest = up.y < 0 ? up * -1 : up;
      const double nr = R * .5 * m.horse.get("neck_girth");
      for (double t : {.1, .45, .8}) drape_.guard(owner, neck, nb + (hb - nb) * t, nr * (1.02 - .25 * t));
      for (int k = 0; k < 130; ++k) {
        const double t = (k + r()) / 130, side = k % 2 ? 1 : -1;
        const V3 root = nb + (hb - nb) * t + crest * (nr * (1.02 - .25 * t)) + V3{side * nr * .12, 0, 0};
        linear(hair, .8 + .5 * r(), colour);
        drape_.lock(owner, neck, root, {side * (.45 + spread(.3)), .2, -.9}, R * (1.1 + .6 * r()), 7, .042, .1, colour);
      }
      for (int k = 0; k < 8; ++k) {  // forelock
        linear(hair, .8 + .5 * r(), colour);
        drape_.lock(owner, head, rest[size_t(head)] + V3{spread(.08), R * .55, .06}, {spread(.5), -.3, .6}, R * .7, 5, .025, .2, colour);
      }
    }
    const int tail = body::joint_of(s, "tail1");
    if (tail >= 0) {
      const V3 root = at("tail1");
      for (int k = 0; k < 150; ++k) {
        linear(hair, .7 + .6 * r(), colour);
        const V3 from = root + V3{spread(R * .3), spread(R * .25) - .02, -r() * R * .45};
        drape_.lock(owner, tail, from, {spread(.45), -.25 + spread(.4), -1}, L * (.55 + .3 * r()), 10, .055, .08, colour);
      }
      drape_.guard(owner, body::joint_of(s, "pelvis"), at("pelvis"), R * 1.04);
    }
    drape_.guard(owner, body::joint_of(s, "chest"), at("chest"), R * 1.04);
    if (!m.ridden) continue;
    const Skin& k = *m.rider_mesh->skin;
    const std::vector<V3> body_rest = body::rest_joints(k);
    const int rider = owner + 1, chest = body::joint_of(k, "chest"), nape = body::joint_of(k, "neck"), crown = body::joint_of(k, "head");
    const double tall = m.rider.get("height") / 1.75;
    const V3 nat = body_rest[size_t(nape)], hat = body_rest[size_t(crown)];
    if (m.cloth) {
      linear(m.cloth, 1, colour);
      drape_.cloth(rider, chest, nat + V3{0, -.03, -.13} * tall, {1, 0, 0}, {0, -.5, -1}, .42 * tall, .95 * tall, 12, colour);
      linear(m.cloth, .8, colour);
      drape_.cloth(rider, nape, nat + V3{.04, .02, -.09} * tall, {.3, 1, 0}, {.15, -.1, -1}, .11 * tall, 1.15 * tall, 14, colour);
      // Loose ends of the sash at the waist.
      const int hips = body::joint_of(k, "pelvis");
      for (double side : {1.0, -1.0}) {
        linear(m.cloth, .9 + .1 * side, colour);
        drape_.cloth(rider, hips, body_rest[size_t(hips)] + V3{side * .12, .1, -.11} * tall, {side * .3, 1, .2}, {side * .12, -.6, -1}, .13 * tall, .6 * tall, 9, colour);
      }
    }
    const double mane_of_rider = m.rider.get("hair");
    for (int h = 0; h < 34 && mane_of_rider > .05; ++h) {
      linear(colour_of(m.rider, "hair", 0x3b2a1e), .8 + .5 * r(), colour);
      const double side = spread(2);
      drape_.lock(rider, crown, hat + V3{side * .09, .14 + spread(.08), -.05 - .04 * r()} * tall, {side * .4, -.45, -.7}, (.1 + .34 * mane_of_rider) * tall, 6, .022, .12, colour);
    }
    drape_.guard(rider, crown, hat + V3{0, .12, .01} * tall, .115 * tall);
    drape_.guard(rider, chest, body_rest[size_t(chest)] + V3{0, .06, 0} * tall, .155 * tall);
    drape_.guard(rider, body::joint_of(k, "pelvis"), body_rest[size_t(body::joint_of(k, "pelvis"))], .15 * tall);
  }
  dressed_ = true;
}

void Riding::step(Context& ctx, double dt) {
  if (mounts_.empty()) return;
  clock_ += dt;
  double to = 0, blow = 0, wet = 0;
  if (auto it = ctx.records.find("weather.state"); it != ctx.records.end()) {
    to = it->second.num("wind_dir", 0), blow = it->second.num("wind_speed", 0);
    wet = clamp(it->second.num("rain", 0), 0, 1);
  }
  const V3 wind{std::cos(to) * blow, 0, std::sin(to) * blow};
  Rng r(seed_ = seed_ * 2654435761u + 1);
  std::vector<const Skin*> skins(mounts_.size() * 2, nullptr);
  std::vector<Pose> poses(mounts_.size() * 2);
  std::vector<body::Stance> stances(mounts_.size() * 2);
  // Short steps so that no footfall is missed.
  const int parts = std::max(1, int(std::ceil(dt / .016)));
  const double h = dt / parts;
  for (int p = 0; p < parts; ++p) {
    for (size_t i = 0; i < mounts_.size(); ++i) {
      Mount& m = mounts_[i];
      const double before = m.phase;
      place(ctx, m, h);
      const Skin& s = *m.horse_mesh->skin;
      const Pose pose = horse_pose(m);
      skins[i * 2] = &s, poses[i * 2] = pose, stances[i * 2] = m.stance;
      if (m.ridden) skins[i * 2 + 1] = m.rider_mesh->skin.get(), poses[i * 2 + 1] = rider_pose(m), stances[i * 2 + 1] = m.seat;
      else skins[i * 2 + 1] = &s, poses[i * 2 + 1] = pose, stances[i * 2 + 1] = m.stance;
      if (m.clip != "gallop" && m.clip != "trot") continue;
      // Dust where a foot strikes: left hind, right hind, left fore, right fore.
      static const char* const kFeet[4] = {"footh_l", "footh_r", "footf_l", "footf_r"};
      static const double kTrot[4] = {.75, .25, .25, .75};
      const std::vector<V3> rest = body::rest_joints(s);
      for (int f = 0; f < 4; ++f) {
        const double strike = m.clip == "gallop" ? body::kGallopStrike[f] : kTrot[f];
        const double a = before - strike - std::floor(before - strike), b = m.phase - strike - std::floor(m.phase - strike);
        if (b >= a) continue;  // did not pass it
        const int foot = body::joint_of(s, kFeet[f]);
        if (foot < 0) continue;
        V3 toe = m.stance.point(body::carried(s, pose, foot, rest[size_t(foot)]));
        toe.y = ctx.height(toe.x, toe.z) + .05;
        const V3 forward{std::sin(m.stance.yaw), 0, std::cos(m.stance.yaw)};
        const int count = int((1 - wet) * (6 + 2 * m.v));
        for (int k = 0; k < count && dust_.size() < kSpecks; ++k) {
          const V3 fling = forward * (-m.v * (.08 + .3 * r())) + V3{r() - .5, .3 + 1.3 * r(), r() - .5};
          dust_.push_back({toe + V3{r() - .5, 0, r() - .5} * .25, fling, 0, .5 + 1.1 * r(), .5 + r()});
        }
      }
    }
    if (!dressed_) dress();
    drape_.step(h, skins, poses, stances, wind);
    // Fine dust goes with the air and sinks slowly.
    for (Speck& d : dust_) {
      d.age += h;
      const V3 target = wind + V3{0, -.25, 0};
      d.v = d.v + (target - d.v) * std::min(1.0, 3.5 * h);
      d.at = d.at + d.v * h;
      d.at.y = std::max(d.at.y, ctx.height(clamp(d.at.x, 0, ctx.n - 1), clamp(d.at.z, 0, ctx.n - 1)) + .02);
    }
    dust_.erase(std::remove_if(dust_.begin(), dust_.end(), [](const Speck& d) { return d.age >= d.life; }), dust_.end());
  }
}

void Riding::present(Scene& scene) const {
  if (mounts_.empty()) return;
  auto draw = [&](const std::shared_ptr<const Mesh>& shared, const std::string& name, const body::Stance& at, const std::string& clip, double time) {
    if (!scene.instances.count(name)) {
      Mesh mesh = *shared;
      mesh.name = name;
      mesh.material = Material{.62f, 0, .5f, .35f};
      scene.add(std::move(mesh));
    }
    Instance in;
    in.x = float(at.x), in.y = float(at.y), in.z = float(at.z), in.yaw = float(at.yaw);
    in.clip = shared->skin->clip(clip), in.time = float(time);
    scene.instances[name].push_back(in);
  };
  for (const Mount& m : mounts_) {
    draw(m.horse_mesh, "mount_" + std::to_string(m.id), m.stance, m.clip, m.time);
    if (m.ridden) draw(m.rider_mesh, "rider_" + std::to_string(m.id), m.seat, "ride", m.rider_time);
  }
  if (!drape_.empty()) {
    Mesh mesh = drape_.mesh("fauna.drape");
    if (!mesh.indices.empty()) {
      mesh.material = Material{.7f, 0, .4f, .2f};
      scene.add(std::move(mesh));
    }
  }
}

void Riding::publish(Context& ctx) const {
  Json list = Json::array();
  for (const Mount& m : mounts_) {
    Json o = Json::object();
    o["id"] = m.id, o["x"] = m.stance.x, o["y"] = m.stance.y, o["z"] = m.stance.z, o["yaw"] = m.stance.yaw;
    o["speed"] = m.v, o["clip"] = m.clip, o["along"] = m.s;
    list.push(o);
  }
  if (mounts_.empty()) ctx.records.erase("fauna.riders");
  else ctx.records["fauna.riders"] = list;
  // Each speck of dust: where, how wide and how thick.
  if (dust_.empty()) {
    ctx.tables.erase("fauna.dust");
    return;
  }
  Table& c = ctx.tables["fauna.dust"];
  c.comps = 5;
  c.data.resize(dust_.size() * 5);
  for (size_t i = 0; i < dust_.size(); ++i) {
    const Speck& d = dust_[i];
    const double t = d.age / d.life;
    const float row[5] = {float(d.at.x), float(d.at.y), float(d.at.z), float(d.size * (.07 + .42 * d.age)), float(.5 * (1 - t) * std::min(1.0, d.age * 12))};
    std::copy(row, row + 5, c.data.begin() + long(i * 5));
  }
}

Json Riding::save() const {
  Json list = Json::array();
  for (const Mount& m : mounts_) {
    Json o = Json::object(), path = Json::array();
    for (const Vec2& p : m.path) path.push(Json::list(std::vector<double>{p.x, p.z}));
    o["path"] = path, o["speed"] = m.speed, o["at"] = m.s, o["loop"] = m.loop, o["mane"] = m.mane;
    o["v"] = m.v, o["phase"] = m.phase, o["id"] = m.id;
    o["horse"] = m.horse.describe();
    if (m.ridden) o["rider"] = m.rider.describe();
    else o["rider"] = false;
    if (m.cloth) o["cloth"] = double(m.cloth);
    else o["cloth"] = false;
    list.push(o);
  }
  return list;
}

void Riding::load(Context& ctx, const Json& s) {
  clear();
  for (const Json& o : s.items()) {
    add(ctx, o);
    Mount& m = mounts_.back();
    m.v = o.num("v", m.v), m.phase = o.num("phase", 0), m.id = o.integer("id", m.id);
    next_ = std::max(next_, m.id + 1);
    place(ctx, m, 0);
  }
}

}  // namespace tessera::fauna
