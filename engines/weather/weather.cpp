// Weather engine: wind, cloud, rain, snow, fog and temperature through the
// days and seasons of the place.
//
// Every day is drawn from the monthly means of the climate at the latitude
// and altitude of planet.state (45 degrees north at sea level without one),
// and runs its course on the shared game clock. Any field can be pinned with
// "set". Render takes the light, fog and clouds of "weather.state".
// Channels written: weather.temperature (deg C), weather.snow (metres),
// weather.rain (mm per hour of water reaching the ground, rain and melting
// snow) and weather.wind (m/s along x and z).
#include <cmath>
#include <map>

#include "weather.hpp"

namespace tessera {
namespace {

using namespace weather;

constexpr double kSnowPerMm = .005;  // metres of snow that hold a millimetre of water
constexpr double kSunlight = 1368;   // W/m2 above the air

const char* kFields[] = {"hour", "day_of_year", "cloud", "rain", "temperature", "wind_speed", "wind_dir", "humidity", "fog", "lightning"};

class Weather : public Engine {
 public:
  std::string name() const override { return "weather"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "weather";
    d["version"] = kVersion;
    d["summary"] = "Weather that follows the climate of the place: dry and wet spells, drizzle, steady rain, showers, thunderstorms with lightning, snow, fog, wind shaped by the land, snow cover, light.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "planet.state", "game clock"});
    d["writes"] = Json::list(std::vector<std::string>{"weather.state", "weather.temperature", "weather.snow", "weather.rain", "weather.wind"});
    d["presents"] = true;
    Json& o = d["ops"];
    o["reset"] = op_spec("Restart the clock and the weather; clears snow and pinned fields.", Json::parse(R"({"hour":"0..24, default 9","day_of_year":"1..365, default 120","time_scale":"game seconds per simulated second, default 60","seed":"weather seed, default world seed"})"));
    o["set"] = op_spec("Pin fields; give a field the value \"auto\" to release it. Also sets time_scale and clouds_visible.",
                       Json::parse(R"({"hour":"0..24","day_of_year":"1..365","cloud":"0..1","rain":"precipitation 0..1; 1 is 12 mm per hour","temperature":"deg C at height 0","wind_speed":"m/s","wind_dir":"radians, direction the wind blows towards","humidity":"0..1","fog":"0..1","lightning":"flashes a minute within 3.5 km, 0..15","time_scale":"game seconds per simulated second","clouds_visible":"bool"})"));
    o["advance"] = op_spec("Advance the clock in coarse steps, also snow cover.", Json::parse(R"({"hours":"game hours, default 1"})"));
    o["forecast"] = op_spec("The coming hours, as they will be unless fields are pinned or the place changes.", Json::parse(R"({"hours":"default 24","step":"hours between entries, default 3"})"));
    o["climate"] = op_spec("Monthly means of the place: temperatures, rain in mm, wet days, cloud, humidity, wind. With years, the same counted from that many generated years.",
                           Json::parse(R"({"years":"0..200, default 0"})"));
    o["state"] = op_spec("Current weather.", Json::object());
    o["strike"] = op_spec("Let lightning strike now.", Json::parse(R"({"x":"metres, default the middle of the map","z":"same","ground":"false for a flash within the cloud, default true","strength":"0.1..1, default 1","after":"seconds from now, 0..60, default 0"})"));
    o["strikes"] = op_spec("Flashes of the coming seconds and when their thunder is heard, for sound. Seconds are as shown, not of the game clock.",
                           Json::parse(R"({"seconds":"0..600, default 10","before":"seconds looked back, 0..60, default 0","at":"[x,y,z] of the listener, default the middle of the map"})"));
    o["sky"] = op_spec("Light of the clear sky in given directions, for hosts that draw their own.", Json::parse(R"({"rays":"[[x,y,z],...], up to 100000","sun":"[x,y,z] towards the sun, default now"})"));
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    if (op == "reset") {
      pins_.clear(), called_.clear();
      seed_ = uint32_t(a.num("seed", ctx.seed * 7919u + 17));
      ctx.clock.set(clamp(a.num("hour", 9), 0, 24), clamp(a.num("day_of_year", 120), 1, ctx.clock.year_days));
      ctx.clock.scale = clamp(a.num("time_scale", 60), 0, 1e5);
      laid_ = ctx.clock.t;
      ctx.channel("weather.snow").data.assign(size_t(ctx.n) * ctx.n, 0.f);
      refresh(ctx);
      return state(ctx);
    }
    if (op == "set") {
      for (const char* f : kFields)
        if (const Json& v = a.get(f); a.has(f) && !v.is_number() && !(v.is_string() && v.string() == "auto"))
          throw Error(std::string(f) + " must be a number or \"auto\"");
      settle(ctx);  // what has passed keeps the weather it had
      for (const char* f : kFields) {
        if (!a.has(f)) continue;
        const Json& v = a.get(f);
        if (v.is_string() && v.string() == "auto") {
          pins_.erase(f);
          continue;
        }
        double x = v.number();
        if (std::string(f) == "hour") {
          // Moving the clock moves the day; it is not pinned.
          ctx.clock.set(clamp(x, 0, 24), ctx.clock.day_of_year());
          continue;
        }
        if (std::string(f) == "day_of_year") {
          ctx.clock.set(ctx.clock.hour(), clamp(x, 1, ctx.clock.year_days));
          continue;
        }
        if (std::string(f) == "cloud" || std::string(f) == "rain" || std::string(f) == "humidity" || std::string(f) == "fog") x = clamp(x, 0, 1);
        if (std::string(f) == "lightning") x = clamp(x, 0, 15);
        if (std::string(f) == "wind_speed") x = clamp(x, 0, 60);
        if (std::string(f) == "temperature") x = clamp(x, -60, 60);
        pins_[f] = x;
      }
      if (a.has("time_scale")) ctx.clock.scale = clamp(a.num("time_scale", 60), 0, 1e5);
      if (a.has("clouds_visible")) clouds_ = a.flag("clouds_visible", true);
      refresh(ctx);
      return state(ctx);
    }
    if (op == "advance") {
      double hours = clamp(a.num("hours", 1), 0, 24 * 365);
      settle(ctx);
      ctx.clock.t += hours * 3600;
      refresh(ctx);
      return state(ctx);
    }
    if (op == "forecast") {
      double hours = clamp(a.num("hours", 24), 0, 24 * 30), step = clamp(a.num("step", 3), .25, 24);
      const Clock clock = ctx.clock;
      const Now keep = s_;
      Json list = Json::array();
      for (double t = 0; t <= hours + 1e-9; t += step) {
        ctx.clock.t = clock.t + t * 3600;
        look(ctx);
        list.push(summary(ctx));
      }
      ctx.clock = clock, s_ = keep;
      Json r = Json::object();
      r["entries"] = list;
      return r;
    }
    if (op == "climate") return climate(ctx, a);
    if (op == "strike") return strike(ctx, a);
    if (op == "strikes") return coming(ctx, a);
    if (op == "sky") return clear_sky(ctx, a);
    if (op == "state") {
      refresh(ctx);
      return state(ctx);
    }
    throw Error("weather has no op '" + op + "'");
  }

  bool tick(Context& ctx, double) override {
    // The sky follows the shared clock; the ground catches up once a minute.
    look(ctx);
    if (std::fabs(ctx.clock.t - laid_) >= 60) refresh(ctx);
    else publish(ctx);
    return false;  // weather never settles; it does not hold bake open
  }

  void present(Context& ctx, Scene& scene) override {
    precipitation(ctx, scene);
    channel(ctx, scene);
  }

  Json save(const Context&) const override {
    Json s = Json::object();
    s["laid"] = laid_, s["seed"] = double(seed_), s["clouds"] = clouds_;
    s["sail"] = Json::list(std::vector<double>{sailed_, sail_x_, sail_z_});
    Json pins = Json::object();
    for (const auto& [k, v] : pins_) pins[k] = v;
    s["pins"] = pins;
    Json called = Json::array();
    for (const Strike& q : called_) called.push(Json::list(std::vector<double>{q.time, q.x, q.y, q.z, q.top_x, q.top, q.top_z, q.strength, double(q.ground), double(q.seed)}));
    s["strikes"] = called;
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    if (!s.is_object()) return;
    laid_ = s.num("laid", ctx.clock.t), seed_ = uint32_t(s.num("seed", 1));
    clouds_ = s.flag("clouds", true);
    if (const Json& v = s.get("sail"); v.size() == 3) sailed_ = v[0].number(), sail_x_ = v[1].number(), sail_z_ = v[2].number();
    pins_.clear();
    for (const auto& [k, v] : s.get("pins").members()) pins_[k] = v.number();
    called_.clear();
    for (const Json& q : s.get("strikes").items())
      if (q.size() == 10)
        called_.push_back({q[0].number(), q[1].number(), q[2].number(), q[3].number(), q[4].number(), q[5].number(), q[6].number(), q[7].number(), q[8].number() != 0, uint32_t(q[9].number())});
    refresh(ctx);
  }

 private:
  struct Now : Moment {
    double rain = 0, wind_x = 0, wind_z = 0;  // rain: 0..1, how hard it looks
  } s_;
  struct Cloud {
    std::string type = "clear";
    double base = 0, thickness = 0;  // metres above the ground
  };
  uint32_t seed_ = 1;
  Days days_;
  Ground ground_;
  std::map<std::string, double> pins_;
  double laid_ = 0;  // clock time up to which rain and snow have reached the ground
  bool clouds_ = true;
  double sailed_ = 0, sail_x_ = 0, sail_z_ = 0;  // metres the clouds have moved

  std::vector<Strike> called_;  // strikes asked for

  static double shown(const Context& ctx) { return ctx.clock.t / std::max(1e-6, ctx.clock.scale); }
  double per_minute() const {
    const bool storm = s_.kind == Rain::shower && s_.mm_per_hour > 8 && frozen(s_.temperature) == 0;
    return pinned("lightning", storm ? std::min(12.0, 3 + .3 * (s_.mm_per_hour - 8)) : 0);
  }
  // Those of the weather and those asked for, in order of time, with their
  // feet on the ground.
  std::vector<Strike> between(const Context& ctx, double from, double to) const {
    const Cloud c = clouds();
    std::vector<Strike> list = strikes(seed_, per_minute(), (ctx.n - 1) / 2.0, c.base > 0 ? c.base : 1000, from, to);
    for (Strike& s : list) {
      // Within reach of the map, the highest ground about draws it.
      const double most = ctx.n - 1;
      if (s.ground && s.x > -30 && s.z > -30 && s.x < most + 30 && s.z < most + 30) {
        const double x0 = s.x, z0 = s.z;
        double best = -1e9;
        for (int j = -6; j <= 6; ++j)
          for (int i = -6; i <= 6; ++i) {
            const double x = clamp(x0 + i * 5, 0, most), z = clamp(z0 + j * 5, 0, most), h = ctx.height(x, z);
            if (h > best) best = h, s.x = x, s.z = z;
          }
      }
      s.y = foot(ctx, s.x, s.z);
    }
    for (const Strike& s : called_)
      if (s.time >= from && s.time <= to) list.push_back(s);
    std::sort(list.begin(), list.end(), [](const Strike& a, const Strike& b) { return a.time < b.time; });
    return list;
  }
  static double foot(const Context& ctx, double x, double z) {
    return ctx.find("terrain.height") ? ctx.height(clamp(x, 0, ctx.n - 1), clamp(z, 0, ctx.n - 1)) : 0;
  }
  // The flash to be seen now, the latest if there are two.
  bool flashing(const Context& ctx, Strike& s, Flash& f) const {
    const double now = shown(ctx);
    for (const Strike& q : between(ctx, now - kFlash, now + kLeader))
      if (const Flash g = flash_at(q, now - q.time); g.live) s = q, f = g;
    return f.live;
  }

  Json strike(Context& ctx, const Json& a) {
    const double middle = (ctx.n - 1) / 2.0;
    Strike s;
    s.x = a.num("x", middle), s.z = a.num("z", middle), s.ground = a.flag("ground", true);
    s.strength = a.num("strength", 1);
    const double after = a.num("after", 0);
    if (!(std::fabs(s.x - middle) < 2e4 && std::fabs(s.z - middle) < 2e4)) throw Error("x and z must lie within 20 km of the map");
    if (!(s.strength >= .1 && s.strength <= 1)) throw Error("strength must be 0.1..1");
    if (!(after >= 0 && after <= 60)) throw Error("after must be 0..60");
    const double now = shown(ctx);
    std::erase_if(called_, [now](const Strike& q) { return q.time < now - 60 || q.time > now + 60; });
    s.time = now + after, s.seed = uint32_t(seed_ * 31 + called_.size() * 7919 + uint32_t(int64_t(s.x * 8)) * 131 + uint32_t(int64_t(s.z * 8)) * 137);
    const Cloud c = clouds();
    Rng r(s.seed);
    const double base = c.base > 0 ? c.base : 1000, lean = 2 * M_PI * r(), off = .25 * base * r();
    s.y = foot(ctx, s.x, s.z), s.top = std::max(base, s.y + 200) + 120, s.top_x = s.x + off * std::cos(lean), s.top_z = s.z + off * std::sin(lean);
    called_.push_back(s);
    publish(ctx);
    return heard(ctx, s, {middle, foot(ctx, middle, middle) + 1.7, middle});
  }
  Json heard(const Context& ctx, const Strike& s, V3 ear) const {
    Json o = Json::object();
    const V3 foot{s.x, s.ground ? s.y : s.top, s.z}, top{s.top_x, s.top, s.top_z};
    o["in"] = s.time - shown(ctx), o["ground"] = s.ground, o["strength"] = s.strength;
    o["foot"] = Json::list(std::vector<double>{foot.x, foot.y, foot.z}), o["top"] = Json::list(std::vector<double>{top.x, top.y, top.z});
    // Sound first comes from the nearest part of the channel and rolls on until
    // the farthest has been heard.
    const V3 d = foot - top;
    const double u = dot(d, d) > 0 ? clamp(dot(ear - top, d) / dot(d, d), 0, 1) : 0;
    const double near = len(ear - top - d * u), far = std::max(len(ear - top), len(ear - foot)), pace = 331.3 + .606 * s_.temperature;
    o["distance"] = near, o["thunder_in"] = s.time - shown(ctx) + near / pace, o["thunder_lasts"] = (far - near) / pace + .8;
    return o;
  }
  Json coming(Context& ctx, const Json& a) const {
    const double seconds = a.num("seconds", 10), before = a.num("before", 0), middle = (ctx.n - 1) / 2.0;
    if (!(seconds >= 0 && seconds <= 600)) throw Error("seconds must be 0..600");
    if (!(before >= 0 && before <= 60)) throw Error("before must be 0..60");
    V3 ear{middle, foot(ctx, middle, middle) + 1.7, middle};
    if (a.has("at")) {
      const Json& v = a.get("at");
      if (v.size() != 3) throw Error("at must be [x,y,z]");
      ear = {v[0].number(), v[1].number(), v[2].number()};
    }
    Json list = Json::array();
    for (const Strike& s : between(ctx, shown(ctx) - before, shown(ctx) + seconds)) list.push(heard(ctx, s, ear));
    Json r = Json::object();
    r["strikes"] = list, r["per_minute"] = per_minute();
    return r;
  }
  static Json clear_sky(const Context& ctx, const Json& a) {
    auto way = [](const Json& v) {
      if (v.size() != 3) throw Error("directions must be [x,y,z]");
      const V3 d{v[0].number(), v[1].number(), v[2].number()};
      if (!(len(d) > 1e-9)) throw Error("directions must not be zero");
      return unit(d);
    };
    const SkyState now = sky(ctx);
    const V3 sun = a.has("sun") ? way(a.get("sun")) : V3{now.sun[0], now.sun[1], now.sun[2]};
    if (a.get("rays").size() > 100000) throw Error("at most 100000 rays");
    const Sky air(sun.y);
    Json out = Json::array();
    for (const Json& v : a.get("rays").items()) {
      const V3 d = way(v);
      double c[3];
      air.at(d.y, dot(d, sun), c);
      out.push(Json::list(std::vector<double>(c, c + 3)));
    }
    const Daylight light = daylight_at(sun.y);
    double beam[3];
    sunbeam(sun.y, beam);
    Json r = Json::object();
    r["radiance"] = out, r["beam"] = Json::list(std::vector<double>(beam, beam + 3)), r["glow"] = light.glow;
    return r;
  }

  // The channel of a strike that comes down, as a mesh that gives off light.
  // It is as wide as it looks: far ones are drawn wider, to stay in sight.
  void channel(const Context& ctx, Scene& scene) const {
    Strike s;
    Flash f;
    if (!flashing(ctx, s, f) || !s.ground) return;
    const double middle = (ctx.n - 1) / 2.0, away = std::hypot(s.x - middle, s.z - middle), width = clamp(away * .0011, .12, 3);
    Mesh m;
    m.name = "weather.lightning", m.double_sided = true, m.casts_shadow = false, m.glows = true;
    for (const Bolt& q : bolt(s)) {
      if (q.ta >= f.leader) continue;
      const double part = q.level ? .35 + .65 * f.channel : 1, bright = 5 * f.channel * part * q.power;
      if (bright < .15 || q.b.y > s.top - 100) continue;  // the top is hidden in the cloud
      const V3 b = q.a + (q.b - q.a) * std::min(1.0, (f.leader - q.ta) / std::max(1e-9, q.tb - q.ta));
      const V3 d = unit(b - q.a), u = unit(cross(d, std::fabs(d.y) < .9 ? V3{0, 1, 0} : V3{1, 0, 0})), w = cross(d, u);
      const double thick = width * (q.level ? .25 + .5 * q.power : 1);
      const uint32_t at = uint32_t(m.positions.size() / 3);
      for (const V3& end : {q.a - d * (thick * .4), b + d * (thick * .4)})
        for (int k = 0; k < 3; ++k) {
          const V3 out = u * std::cos(k * 2 * M_PI / 3) + w * std::sin(k * 2 * M_PI / 3), p = end + out * thick;
          m.positions.insert(m.positions.end(), {float(p.x), float(p.y), float(p.z)});
          m.normals.insert(m.normals.end(), {float(out.x), float(out.y), float(out.z)});
          m.colors.insert(m.colors.end(), {float(.84 * bright), float(.89 * bright), float(bright)});
        }
      for (uint32_t k = 0; k < 3; ++k) {
        const uint32_t n = (k + 1) % 3;
        m.indices.insert(m.indices.end(), {at + k, at + n, at + 3 + k, at + n, at + 3 + n, at + 3 + k});
      }
    }
    if (!m.indices.empty()) scene.add(std::move(m));
  }

  // Falling rain streaks or snow flakes in a box over the map, animated by
  // the clock; the count follows the intensity.
  void precipitation(const Context& ctx, Scene& scene) const {
    if (s_.rain <= .02) return;
    bool snow = frozen(s_.temperature) >= .5;
    MeshBuilder b;
    double white[3] = {.92, .94, 1}, blue[3] = {.62, .7, .82};
    const double* c = snow ? white : blue;
    if (snow) {
      for (double a : {0.0, M_PI / 2}) {  // two crossed flakes
        double ux = std::cos(a) * .1, uz = std::sin(a) * .1;
        b.vertex(-ux, -.1, -uz, c), b.vertex(ux, -.1, uz, c), b.vertex(ux, .1, uz, c), b.vertex(-ux, .1, -uz, c);
      }
    } else {
      for (double a : {0.0, M_PI / 2}) {
        double ux = std::cos(a) * .035, uz = std::sin(a) * .035;
        b.vertex(-ux, -.6, -uz, c), b.vertex(ux, -.6, uz, c), b.vertex(ux, .6, uz, c), b.vertex(-ux, .6, -uz, c);
      }
    }
    for (uint32_t q = 0; q < 2; ++q) b.m.indices.insert(b.m.indices.end(), {q * 4, q * 4 + 1, q * 4 + 2, q * 4, q * 4 + 2, q * 4 + 3});
    Mesh m = b.done(snow ? "snowflake" : "raindrop");
    m.double_sided = true, m.casts_shadow = false;
    std::string id = m.name;
    scene.add(std::move(m));
    auto& list = scene.instances[id];
    const int n = ctx.n;
    int count = int(std::lround(s_.rain * std::min(2400.0, n * n * .08)));
    double t = ctx.clock.t / std::max(1e-6, ctx.clock.scale), fall = snow ? 1.1 : 9, span = 26;
    Rng r(seed_ ^ 0x9e37u);
    for (int i = 0; i < count; ++i) {
      double x = r() * (n - 1), z = r() * (n - 1), phase = r() * span;
      double drop = std::fmod(phase + t * fall, span);
      double drift = snow ? drop / fall : drop / fall * .4;  // seconds in the air times wind share
      x = std::fmod(x + s_.wind_x * drift * (snow ? .5 : .15) + 4 * n, n - 1);
      z = std::fmod(z + s_.wind_z * drift * (snow ? .5 : .15) + 4 * n, n - 1);
      Instance in;
      in.x = float(x), in.z = float(z), in.y = float(ctx.height(x, z) + span - drop);
      in.yaw = float(r() * 6.28);
      list.push_back(in);
    }
  }

  static Place place(const Context& ctx) {
    Place p;
    auto it = ctx.records.find("planet.state");
    if (it == ctx.records.end() || !it->second.is_object()) return p;
    p.latitude = it->second.num("latitude", 45), p.elevation = it->second.num("elevation", 0);
    p.heading = it->second.num("heading", 0), p.band = it->second.text("climate", "");
    return p;
  }
  static std::string season(const Context& ctx) {
    double year = ctx.clock.year_days, d = ctx.clock.day_of_year() / year * 365;
    if (place(ctx).latitude < 0) d = std::fmod(d + 182.5, 365);  // southern hemisphere
    return d < 80 || d >= 355 ? "winter" : d < 172 ? "spring" : d < 266 ? "summer" : "autumn";
  }
  double pinned(const char* f, double natural) const {
    auto it = pins_.find(f);
    return it == pins_.end() ? natural : it->second;
  }

  // Sun and moon now. planet.state may still hold those of an earlier hour.
  static SkyState sky(const Context& ctx) {
    const Place p = place(ctx);
    Orbit o;
    auto it = ctx.records.find("planet.state");
    if (it != ctx.records.end() && it->second.is_object()) {
      o.tilt = it->second.num("tilt", o.tilt), o.moon = it->second.flag("moon_enabled", o.moon);
      o.moon_days = it->second.num("moon_days", o.moon_days);
    }
    return sky_at(ctx.clock, p.latitude, p.heading, o);
  }

  // The weather at the time of the clock.
  void look(const Context& ctx) {
    days_.place(seed_, place(ctx), ctx.clock.year_days);
    static_cast<Moment&>(s_) = moment(days_, ctx.clock.days());
    s_.mm_per_hour *= 86400 / ctx.clock.day_seconds;  // a short day brings its water faster
    s_.rain = std::min(1.0, std::pow(s_.mm_per_hour / 12, 2.0 / 3));
    if (pins_.count("rain")) {
      s_.rain = pins_.at("rain"), s_.mm_per_hour = 12 * std::pow(s_.rain, 1.5);
      if (s_.rain <= 0) s_.kind = Rain::none;
      else if (s_.kind == Rain::none) s_.kind = s_.mm_per_hour < .5 ? Rain::drizzle : Rain::steady;
      if (s_.rain > 0) s_.cloud = std::max(s_.cloud, s_.kind == Rain::shower ? .85 : .97);
    }
    s_.humidity = pinned("humidity", s_.humidity), s_.cloud = pinned("cloud", s_.cloud);
    s_.temperature = pinned("temperature", s_.temperature), s_.fog = pinned("fog", s_.fog);
    s_.wind = pinned("wind_speed", s_.wind), s_.toward = pinned("wind_dir", s_.toward);
    s_.wind_x = std::cos(s_.toward) * s_.wind, s_.wind_z = std::sin(s_.toward) * s_.wind;
  }
  // Share of the water that falls as snow.
  static double frozen(double t) { return clamp((2 - t) / 2, 0, 1); }

  // Snow laid and melted since the last time, in steps of an hour; longer
  // ones over many days. The clock is put back where it was.
  void settle(Context& ctx) {
    const double now = ctx.clock.t, span = now - laid_;
    const double from = laid_;
    laid_ = now;
    if (!(span > 0 && span < 86400 * 400)) return;
    const int n = ctx.n, steps = int(std::ceil(std::max(1.0, std::min(span / 3600, 1200.0))));
    const Channel* hc = ctx.find("terrain.height");
    Channel& snow = ctx.channel("weather.snow");
    bool lying = std::any_of(snow.data.begin(), snow.data.end(), [](float v) { return v > 0; });
    const double hours = span / steps / 3600;
    double lowest = 0, highest = 0;
    if (hc) lowest = *std::min_element(hc->data.begin(), hc->data.end()), highest = *std::max_element(hc->data.begin(), hc->data.end());
    std::vector<float> part;
    for (int i = 0; i < steps; ++i) {
      ctx.clock.t = from + span * (i + .5) / steps;
      look(ctx);
      const double half = span / steps / ctx.clock.day_seconds / 2, mid = ctx.clock.days();
      const double mm = pins_.count("rain") ? s_.mm_per_hour * hours : fallen(days_, mid - half, mid + half);
      const bool snows = mm > 0 && s_.temperature - .0065 * highest < 2;
      if (!snows && !(lying && s_.temperature - .0065 * lowest > 0)) continue;
      ground_.shape(ctx, s_.toward);
      if (snows) ground_.share(s_.wind, true, part), lying = true;
      const Melt melt(*this, ctx);
      for (int k = 0; k < n * n; ++k) {
        const double t = s_.temperature - .0065 * (hc ? hc->data[k] : 0);
        double v = snow.data[k];
        if (snows) v += mm * part[k] * frozen(t) * kSnowPerMm;
        if (v > 0) v = std::max(0.0, v - melt.rate(k, t) * hours * kSnowPerMm);
        snow.data[k] = float(v);
      }
    }
    ctx.clock.t = now;
  }
  // Water set free by warmth and by the sun on the slope, mm per hour.
  struct Melt {
    double sun[3], beam = 0;
    const Ground& ground;
    Melt(const Weather& w, const Context& ctx) : ground(w.ground_) {
      const SkyState sky = Weather::sky(ctx);
      for (int i = 0; i < 3; ++i) sun[i] = sky.sun[i];
      if (sun[1] > .02) beam = kSunlight * std::pow(.75, 1 / sun[1]) * (1 - .75 * w.s_.cloud);
    }
    double rate(int k, double t) const {
      if (t <= 0) return 0;
      const double x = ground.slope_x[k], z = ground.slope_z[k];
      const double facing = std::max(0.0, (sun[1] - x * sun[0] - z * sun[2]) / std::sqrt(1 + x * x + z * z));
      return (2.0 / 24 + .0008 * beam * facing) * t;
    }
  };

  // Brings the ground up to the time of the clock and writes the channels.
  void refresh(Context& ctx) {
    settle(ctx);
    look(ctx);
    ground_.shape(ctx, s_.toward);
    const int n = ctx.n;
    const Channel* hc = ctx.find("terrain.height");
    Channel &temp = ctx.channel("weather.temperature"), &snow = ctx.channel("weather.snow"), &rain = ctx.channel("weather.rain"), &wind = ctx.channel("weather.wind", 2);
    const bool falls = s_.mm_per_hour > 0;
    std::vector<float> part;
    if (falls) ground_.share(s_.wind, false, part);
    const Melt melt(*this, ctx);
    // On calm clear nights cold air gathers in the hollows.
    const double pool = 4 * (melt.beam > 0 ? 0 : 1) * (1 - s_.cloud) * clamp(1 - s_.wind / 4, 0, 1);
    for (int k = 0; k < n * n; ++k) {
      double t = s_.temperature - .0065 * (hc ? hc->data[k] : 0);
      rain.data[k] = float((falls ? s_.mm_per_hour * part[k] * (1 - frozen(t)) : 0) + (snow.data[k] > 0 ? melt.rate(k, t) : 0));
      temp.data[k] = float(t - pool * std::max(0.f, ground_.hollow[k]));
      const double to = s_.toward + ground_.turn[k], v = s_.wind * ground_.wind[k];
      wind.data[size_t(k) * 2] = float(std::cos(to) * v), wind.data[size_t(k) * 2 + 1] = float(std::sin(to) * v);
    }
    for (const char* c : {"weather.temperature", "weather.snow", "weather.rain", "weather.wind"}) ctx.touch(c);
    publish(ctx);
  }

  Json climate(Context& ctx, const Json& a) {
    const double years = a.num("years", 0);
    if (!(years >= 0 && years <= 200)) throw Error("years must be 0..200");
    const Place p = place(ctx);
    days_.place(seed_, p, ctx.clock.year_days);
    const Climate& c = days_.climate();
    const bool south = p.latitude < 0;
    Json r = Json::object(), months = Json::array(), made = Json::array();
    auto row = [](int m, double low, double high, double rain, double wet, double cloud, double humidity, double wind) {
      Json o = Json::object();
      o["month"] = m + 1, o["low"] = low, o["high"] = high, o["rain_mm"] = rain, o["wet_days"] = wet;
      o["cloud"] = cloud, o["humidity"] = humidity, o["wind_speed"] = wind;
      return o;
    };
    const double lift = .0065 * p.elevation;
    for (int m = 0; m < 12; ++m) {
      int k = south ? (m + 6) % 12 : m;
      months.push(row(m, c.low[k] - lift, c.high[k] - lift, c.rain[k], c.days[k], c.cloud[k] / 100, c.humidity[k] / 100, c.wind[k]));
    }
    r["months"] = months;
    if (years > 0) {
      struct Sum {
        double n = 0, low = 0, high = 0, rain = 0, wet = 0, cloud = 0, humidity = 0, wind = 0;
      } sum[12];
      const long first = long(std::floor(ctx.clock.days())) / long(std::max(1.0, ctx.clock.year_days)) * long(ctx.clock.year_days);
      const long count = std::min(100000L, long(years * ctx.clock.year_days));
      for (long d = first; d < first + count; ++d) {
        const Day& day = days_.at(d);
        double of = std::fmod(double(d), ctx.clock.year_days);
        Sum& q = sum[month_of(1 + of, ctx.clock.year_days, false)];
        q.n += 1, q.low += day.low, q.high += day.high, q.rain += day.amount, q.wet += day.wet, q.cloud += day.cloud, q.humidity += day.humidity, q.wind += day.wind;
      }
      for (int m = 0; m < 12; ++m) {
        const Sum& q = sum[m];
        const double k = 1 / std::max(1.0, q.n);
        made.push(row(m, q.low * k, q.high * k, q.rain * k * days_in(m), q.wet * k * days_in(m), q.cloud * k, q.humidity * k, q.wind * k));
      }
      r["generated"] = made;
    }
    return r;
  }

  Cloud clouds() const {
    const double lift = clamp(2500 * (1 - s_.humidity), 400, 3500);  // where rising air turns to cloud
    if (s_.kind == Rain::shower) return {"cumulonimbus", std::min(lift, 1000.0), 8000};
    if (s_.kind == Rain::steady) return {"nimbostratus", 600, 3000};
    if (s_.kind == Rain::drizzle) return {"stratus", 300, 400};
    if (s_.cloud > .85) return s_.humidity > .9 ? Cloud{"stratus", 400, 400} : Cloud{"stratocumulus", 900, 500};
    if (s_.cloud > .5) return {"stratocumulus", std::max(900.0, lift), 600};
    if (s_.cloud > .1) return s_.temperature > 8 ? Cloud{"cumulus", lift, 900} : Cloud{"altocumulus", 3000, 400};
    return s_.cloud > .01 ? Cloud{"cirrus", 8000, 300} : Cloud{};
  }
  std::string kind() const {
    if (s_.rain > 0) {
      const double ice = frozen(s_.temperature);
      if (ice > .75) return "snow";
      if (ice > 0) return "sleet";
      return s_.kind == Rain::shower ? s_.mm_per_hour > 8 ? "thunderstorm" : "shower" : s_.kind == Rain::drizzle ? "drizzle" : "rain";
    }
    if (s_.wind > 17.2) return "gale";
    if (s_.fog > .3) return "fog";
    return s_.cloud > .85 ? "overcast" : s_.cloud > .5 ? "cloudy" : s_.cloud > .15 ? "fair" : "clear";
  }

  Json summary(const Context& ctx) const {
    Json o = Json::object();
    o["hour"] = ctx.clock.hour(), o["day_of_year"] = ctx.clock.day_of_year(), o["season"] = season(ctx);
    o["temperature"] = s_.temperature, o["cloud"] = s_.cloud, o["rain"] = s_.rain, o["humidity"] = s_.humidity;
    o["wind_speed"] = s_.wind, o["wind_dir"] = s_.toward, o["fog"] = s_.fog;
    o["kind"] = kind(), o["mm_per_hour"] = s_.mm_per_hour;
    o["snowing"] = s_.rain > 0 && frozen(s_.temperature) >= .5;
    return o;
  }

  void publish(Context& ctx) {
    Json o = summary(ctx);
    o["time"] = ctx.clock.t;
    o["time_scale"] = ctx.clock.scale;
    double scale_ = ctx.clock.scale;
    o["wind"] = Json::list(std::vector<double>{s_.wind_x, s_.wind_z});
    // Liquid rain in metres per simulated second, for hydro.
    double mmh = s_.mm_per_hour * (1 - frozen(s_.temperature));
    o["rain_mm_per_hour"] = mmh;
    o["rain_rate"] = mmh / 1000 / 3600 * scale_;
    const Cloud c = clouds();
    Json sheet = Json::object();
    sheet["type"] = c.type, sheet["base"] = c.base, sheet["thickness"] = c.thickness, sheet["cover"] = c.type == "clear" ? 0 : s_.cloud;
    sheet["visible"] = clouds_, sheet["seed"] = double(seed_ % 1000);
    // Clouds sail with the wind aloft, at the pace of the simulation.
    const double gone = (ctx.clock.t - sailed_) / std::max(1e-6, ctx.clock.scale);
    if (gone > 0 && gone < 86400) sail_x_ += 2 * s_.wind_x * gone, sail_z_ += 2 * s_.wind_z * gone;
    sailed_ = ctx.clock.t;
    sheet["offset"] = Json::list(std::vector<double>{sail_x_, sail_z_});
    o["clouds"] = sheet;
    o["pinned"] = Json::array();
    for (const auto& [k, v] : pins_) o["pinned"].push(k);
    // Sun and moon at the time of the clock, over the planet's place.
    const SkyState over = sky(ctx);
    const double *sun3 = over.sun, *moon3 = over.moon, moon_light = over.moon_light;
    double sx = sun3[0], sy = sun3[1], sz = sun3[2];
    o["sun"] = Json::list(std::vector<double>{sx, sy, sz});
    o["moon"] = Json::list(std::vector<double>{moon3[0], moon3[1], moon3[2]}), o["moon_light"] = moon_light;
    const Daylight air = daylight_at(sy);
    const double day = air.day, dim = 1 - .7 * s_.cloud;
    auto mix3 = [](const double a[3], const double b[3], double t) {
      return std::vector<double>{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
    };
    const double grey[3] = {.55 * day, .58 * day, .62 * day};
    const double moon[3] = {.06 + .12 * moon_light, .08 + .14 * moon_light, .14 + .2 * moon_light};
    auto sky = mix3(air.sky, grey, s_.cloud), fog = mix3(air.horizon, grey, clamp(.1 + .7 * s_.cloud + .4 * s_.rain + .6 * s_.fog, 0, 1));
    const double night_sky[3] = {.05, .07, .14};
    for (size_t i = 0; i < 3; ++i) sky[i] += night_sky[i] * (1 - day), fog[i] += .5 * night_sky[i] * (1 - day);
    std::vector<double> sun(3), between(3);  // between: where no cloud is in the way
    for (size_t i = 0; i < 3; ++i) between[i] = sy > -.005 ? air.beam[i] : moon[i] * (1 - day), sun[i] = between[i] * (sy > -.005 ? dim : 1);
    std::vector<double> ground = {sky[0] * .55 + .08 * day, sky[1] * .5 + .07 * day, sky[2] * .4 + .05 * day};
    Json light = Json::object();
    // A light below the horizon lights nothing; the moon comes from above.
    std::vector<double> night = moon3[1] > .15 ? std::vector<double>{moon3[0], moon3[1], moon3[2]} : std::vector<double>{.2, .9, .3};
    light["sun"] = sy > -.005 ? Json::list(std::vector<double>{sx, std::max(sy, .002), sz}) : Json::list(night);
    light["sun_color"] = Json::list(sun), light["sun_between_clouds"] = Json::list(between), light["sky"] = Json::list(sky), light["ground"] = Json::list(ground);
    light["fog"] = Json::list(fog);
    light["fog_scale"] = 1 + .7 * s_.rain + .25 * s_.humidity * s_.cloud + 2.2 * s_.fog;
    o["light"] = light;
    Strike hit;
    if (Flash f; flashing(ctx, hit, f)) {
      Json q = Json::object();
      const double middle = (ctx.n - 1) / 2.0;
      const V3 here{middle, foot(ctx, middle, middle), middle}, at{(hit.x + hit.top_x) / 2, hit.ground ? (hit.y + hit.top) / 2 : hit.top, (hit.z + hit.top_z) / 2};
      const V3 way = unit(at - here);
      const double fades = 1 / (1 + dot(at - here, at - here) / (1400.0 * 1400));
      q["age"] = shown(ctx) - hit.time, q["ground"] = hit.ground, q["channel"] = f.channel, q["cloud"] = f.cloud;
      q["foot"] = Json::list(std::vector<double>{hit.x, hit.y, hit.z}), q["top"] = Json::list(std::vector<double>{hit.top_x, hit.top, hit.top_z});
      // What it adds to the light of the land: a beam from the channel and a
      // glow from the cloud.
      q["direction"] = Json::list(std::vector<double>{way.x, way.y, way.z});
      const double beam = (hit.ground ? 1.1 * f.channel : 0) * fades, spread = .6 * f.cloud * fades;
      q["beam"] = Json::list(std::vector<double>{.8 * beam, .88 * beam, beam}), q["spread"] = Json::list(std::vector<double>{.75 * spread, .85 * spread, spread});
      Json trunk = Json::array();
      if (hit.ground) {
        const std::vector<Bolt> all = bolt(hit);
        for (size_t i = 0; i < all.size() && all[i].level == 0; ++i)
          if ((i % 12 == 0 || all[i + 1].level) && all[i].ta < f.leader) trunk.push(Json::list(std::vector<double>{all[i].b.x, all[i].b.y, all[i].b.z}));
      }
      q["trunk"] = trunk;
      o["flash"] = q;
    }
    ctx.records["weather.state"] = o;
  }

  Json state(Context& ctx) {
    Json r = ctx.records["weather.state"];
    double snow = 0, cover = 0;
    for (float v : ctx.channel("weather.snow").data) snow = std::max<double>(snow, v), cover += v > .01f;
    r["snow_max"] = snow;
    r["snow_cover"] = cover / (double(ctx.n) * ctx.n);
    return r;
  }
};

}  // namespace
TESSERA_ENGINE(Weather, "weather")
}  // namespace tessera
