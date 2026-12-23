#include <algorithm>
#include <cmath>
#include <tuple>

#include "fauna.hpp"
#include "tessera/kernel/grid.hpp"
#include "tessera/kernel/gust.hpp"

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
  if (m.horse.type != "equine") throw Error("a mount needs an equine body");
  const Json& r = a.get("rider");
  m.ridden = !(r.is_bool() && !r.boolean());
  if (m.ridden) {
    m.rider = a.has("rider") ? body::read(r) : body::preset("man");
    if (m.rider.type != "biped") throw Error("a rider needs a biped body");
  }
  const Json& c = a.get("cloth");
  if (c.is_array()) m.worn = body::read_garments(c);
  else if (!(c.is_bool() && !c.boolean())) {
    const uint32_t hue = c.is_number() ? uint32_t(c.number()) & 0xffffff : 0x8a2f24;
    const uint32_t dark = (hue >> 16) * 9 / 10 << 16 | (hue >> 8 & 255) * 9 / 10 << 8 | (hue & 255) * 9 / 10;
    m.worn = {{"cape", "cotton", hue, 1, 1}, {"scarf", "cotton", dark, 1, 1}, {"sash", "cotton", dark, 1, 1}};
  }
  if (!m.ridden) m.worn.clear();
  Design under = m.horse;
  {  // mane and tail stream: they are not part of the body
    Design bare = m.horse;
    bare.values["mane"] = m.mane && m.horse.get("mane_up") > .5 ? m.horse.get("mane") : 0, bare.values["tail"] = 0;
    m.horse_mesh = body::cached(bare);
    under = bare;
  }
  if (m.ridden) {  // long hair streams: only its roots are part of the body
    Design close = m.rider;
    close.values["hair_length"] = std::min(m.rider.get("hair_length"), .07);
    m.rider_mesh = body::cached(close);
    if (!m.worn.empty()) m.outfit = std::make_unique<body::Outfit>(close, m.worn, &under);
  }
  m.tack = body::tack(m.horse);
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
  return pose_of(s, s.clip(m.pace.clip), m.time);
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
  const double went = m.v * dt;
  bool back_to_start = false;
  m.s += went;
  if (m.s >= total) {
    if (m.loop) dressed_ = false;  // set down at the start anew
    back_to_start = m.loop;
    m.s = m.loop ? std::fmod(m.s, total) : total;
  }
  // The stride it has is kept until another fits the speed clearly better.
  body::Pace pace = body::pace_of(m.horse, m.v);
  if (pace.clip != m.pace.clip && pace.gait == m.pace.gait && body::pace_of(m.horse, m.v * 1.03).clip != body::pace_of(m.horse, m.v * .97).clip) pace = m.pace;
  if (pace.gait == "idle") m.phase += dt / length_of(*m.horse_mesh, m.horse_mesh->skin->clip("idle"));
  else m.phase += went / pace.stride;
  m.phase -= std::floor(m.phase);
  m.pace = pace;
  m.time = m.phase * length_of(*m.horse_mesh, m.horse_mesh->skin->clip(pace.clip));
  const V3 at = at_length(m.path, m.along, m.s);
  const V3 ahead = at_length(m.path, m.along, std::min(total, m.s + 1.5)), back = at_length(m.path, m.along, std::max(0.0, m.s - .5));
  m.stance = {at.x, ctx.height(at.x, at.z), at.z, std::atan2(ahead.x - back.x, ahead.z - back.z)};
  if (m.ridden) {
    // The seat is on the back behind the withers and goes as the back goes.
    const Skin& s = *m.horse_mesh->skin;
    const int chest = body::joint_of(s, "chest");
    const V3 seat = body::carried(s, horse_pose(m), chest, m.tack.back + V3{0, .09, 0});
    const V3 w = m.stance.point(seat);
    m.seat = {w.x, w.y, w.z, m.stance.yaw};
    if (back_to_start && m.outfit) m.outfit->carry(m.seat);
    m.rider_time = m.pace.gait == "idle" ? 0 : m.phase * length_of(*m.rider_mesh, m.rider_mesh->skin->clip("ride"));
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
    const body::Tack& t = m.tack;
    const int owner = int(i * 2), head = body::joint_of(s, "head"), tail = body::joint_of(s, "tail1");
    const double tall = m.horse.get("height") / 1.6;
    const uint32_t hair = m.horse.color("accent");
    float colour[3];
    // A place on the crest, 0 at the withers and 1 at the poll, and its joint.
    const V3 bend = rest[size_t(body::joint_of(s, "neck2"))];
    auto ridge = [&](double x) {
      const double at = clamp(x, 0, .9999) * double(t.crest.size() - 1);
      const size_t a = size_t(at);
      const V3 p = t.crest[a] + (t.crest[a + 1] - t.crest[a]) * (at - double(a)), out = unit(t.crest_out[a] + (t.crest_out[a + 1] - t.crest_out[a]) * (at - double(a)));
      return std::tuple<V3, V3, int>{p, out, body::joint_of(s, p.z < bend.z ? "neck" : "neck2")};
    };
    for (double x : {.05, .28, .5, .72, .95}) {
      const auto [p, out, joint] = ridge(x);
      drape_.guard(owner, joint, p - out * (t.neck * .92), t.neck * .9);
    }
    const double mane = m.horse.get("mane");
    if (m.mane && mane > .01 && m.horse.get("mane_up") < .5) {
      const V3 run = unit(t.crest.back() - t.crest.front());
      for (int k = 0; k < 170; ++k) {
        const auto [p, out, joint] = ridge((k + r()) / 170);
        const double side = r() < .3 ? 1 : -1;
        linear(hair, .7 + .7 * r(), colour);
        drape_.lock(owner, joint, p + V3{side * .012 * tall, 0, 0} - out * (.006 * tall), unit(V3{side * (.5 + spread(.3)), .25, 0} + run * -.6), mane * tall * (.9 + .5 * r()), 7, .034 * tall, .1, colour);
      }
      for (int k = 0; k < 14; ++k) {  // forelock
        linear(hair, .7 + .7 * r(), colour);
        drape_.lock(owner, head, t.brow + V3{spread(.05), .004, .005 + spread(.02)} * tall, {spread(.5), .1, 1}, mane * tall * (.6 + .3 * r()), 6, .024 * tall, .2, colour);
      }
    }
    const double length = m.horse.get("tail");
    if (length > .01) {
      const double tuft = m.horse.get("tail_tuft");
      for (int k = 0; k < 170; ++k) {
        linear(hair, .6 + .7 * r(), colour);
        const V3 from = t.dock + V3{spread(.05), spread(.05) + .005, .02 - .05 * r()} * tall;
        drape_.lock(owner, tail, from, {spread(.4), -.25 + spread(.35), -1}, length * tall * (.75 + .4 * r()) * (tuft > .5 ? .8 : 1), 11, .042 * tall * (tuft > .5 ? .5 : 1), .08, colour);
      }
      drape_.guard(owner, body::joint_of(s, "pelvis"), V3{0, t.dock.y - t.croup * .95, t.dock.z + t.croup * .95}, t.croup * .92);
    }
    drape_.guard(owner, body::joint_of(s, "chest"), t.back - V3{0, t.barrel * 1.02, 0}, t.barrel);
    if (!m.ridden) continue;
    const Skin& k = *m.rider_mesh->skin;
    const std::vector<V3> body_rest = body::rest_joints(k);
    const int rider = owner + 1, chest = body::joint_of(k, "chest"), crown = body::joint_of(k, "head");
    const double size = body::stature(m.rider) / 1.75;
    const V3 hat = body_rest[size_t(crown)];
    const double long_ = m.rider.get("hair") > .05 ? m.rider.get("hair_length") : 0;
    for (int h = 0; h < 90 && long_ > .12; ++h) {
      linear(colour_of(m.rider, "hair", 0x3b2a1e), .7 + .6 * r(), colour);
      // From the back of the head, ear to ear and up to the crown.
      const double round = spread(2.6), up = .3 + 1.0 * r(), out = .088;
      const V3 off{std::sin(round) * std::cos(up) * out, .085 + std::sin(up) * out, .012 - std::cos(round) * std::cos(up) * out * 1.1};
      drape_.lock(rider, crown, hat + off * size, {off.x * 5, -.5, -.6}, long_ * (.75 + .5 * r()), 7, .02, .2, colour);
    }
    drape_.guard(rider, crown, hat + V3{0, .12, .01} * size, .115 * size);
    drape_.guard(rider, chest, body_rest[size_t(chest)] + V3{0, .06, 0} * size, .155 * size);
    drape_.guard(rider, body::joint_of(k, "pelvis"), body_rest[size_t(body::joint_of(k, "pelvis"))], .15 * size);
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
  const Gusts gusts(ctx.records.count("weather.state") ? ctx.records.at("weather.state") : Json());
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
      if (m.outfit) {
        const V3 air = wind * gusts.wind(m.stance.x, m.stance.z);
        m.outfit->step(h, poses[i * 2 + 1], m.seat, [air](V3) { return air; }, &pose, &m.stance);
      }
      if (m.pace.gait == "idle" || m.pace.gait == "walk") continue;
      // Dust where a foot strikes: left hind, right hind, left fore, right fore.
      static const char* const kFeet[4] = {"hoofh_l", "hoofh_r", "hooff_l", "hooff_r"};
      const std::vector<V3> rest = body::rest_joints(s);
      for (int f = 0; f < 4; ++f) {
        const double strike = m.pace.strike[f];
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
    draw(m.horse_mesh, "mount_" + std::to_string(m.id), m.stance, m.pace.clip, m.time);
    if (m.ridden) draw(m.rider_mesh, "rider_" + std::to_string(m.id), m.seat, "ride", m.rider_time);
  }
  if (!drape_.empty()) {
    Mesh mesh = drape_.mesh("fauna.drape");
    if (!mesh.indices.empty()) {
      mesh.material = Material{.7f, 0, .4f, .2f};
      scene.add(std::move(mesh));
    }
  }
  MeshBuilder sewn;
  for (const Mount& m : mounts_)
    if (m.outfit && m.outfit->dressed()) m.outfit->draw(sewn);
  if (!sewn.m.indices.empty()) scene.add(sewn.done("fauna.cloth"));
}

void Riding::publish(Context& ctx) const {
  Json list = Json::array();
  for (const Mount& m : mounts_) {
    Json o = Json::object();
    o["id"] = m.id, o["x"] = m.stance.x, o["y"] = m.stance.y, o["z"] = m.stance.z, o["yaw"] = m.stance.yaw;
    o["speed"] = m.v, o["clip"] = m.pace.gait, o["along"] = m.s;
    const auto room = room_of(m.horse);
    o["length"] = room[0], o["width"] = room[1];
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
    Json worn = Json::array();
    for (const body::Garment& g : m.worn) worn.push(body::describe(g));
    o["cloth"] = worn;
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
