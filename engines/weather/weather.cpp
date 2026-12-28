// Weather engine: wind, cloud, rain, snow, fog and temperature through the
// days and seasons of the place.
//
// Every day is drawn from the monthly means of the climate at the latitude
// and altitude of planet.state (45 degrees north at sea level without one),
// and runs its course on the shared game clock. Any field can be pinned with
// "set". Render takes the light, fog and clouds of "weather.state".
// Channels written: weather.temperature (deg C), weather.snow (metres),
// weather.rain (mm per hour of water reaching the ground, rain, what drips
// from roofs and melting snow), weather.wet (0..1, how wet the surface is) and
// weather.wind (m/s along x and z). Showers fall in shafts that cross the map
// with the clouds; their mean over the region is what the forecast tells.
#include <algorithm>
#include <cmath>
#include <map>

#include "flurry.hpp"
#include "weather.hpp"

namespace tessera {
namespace {

using namespace weather;

constexpr double kSnowPerMm = .005;  // metres of snow that hold a millimetre of water
constexpr double kSunlight = 1368;   // W/m2 above the air

const char* kFields[] = {"hour", "day_of_year", "cloud", "rain", "temperature", "wind_speed", "wind_dir", "humidity", "fog", "ice", "lightning"};

class Weather : public Engine {
 public:
  std::string name() const override { return "weather"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "weather";
    d["version"] = kVersion;
    d["summary"] = "Weather that follows the climate of the place: dry and wet spells, drizzle, steady rain, showers, thunderstorms with lightning, snow, fog, wind shaped by the land, snow cover, light.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "planet.state", "hydro.depth", "hydro.surface", "settlement.roof", "settlement.edge", "stone.face", "flora.instances", "terrain.drifts", "game clock"});
    declare(d, R"J({
      "weather.state":{"kind":"object","for":"engines","holds":{"hour":"0..24","day_of_year":"from 1","season":"id","temperature":"degC at height 0","cloud":"0..1",
        "rain":"0..1","humidity":"0..1","wind_speed":"m/s","wind_dir":"way it blows, radians in map axes","fog":"0..1","ice":"crystals of ice in the air, 0..1","kind":"id of the weather",
        "mm_per_hour":"rain or snow over the region, as water","snowing":"true | false","time":"game seconds","time_scale":"game seconds per simulated second",
        "wind":"[x,z] m/s","rain_mm_per_hour":"liquid rain on the map","rain_rate":"the same in m per simulated second",
        "clouds":"{type, base m, thickness m, cover 0..1, visible, seed, offset [x,z] m}","gusts":"{gone: m the wind has run}",
        "showers?":"{mm_per_hour, lean [x,z]} while rain falls in shafts","pinned":"fields held by weather.set","sun":"[x,y,z] towards the sun",
        "moon":"[x,y,z] towards the moon","moon_light":"0..1","stars":"{pole, spring} axes of the starry sky","pressure_hpa":"hPa",
        "air_density":"against that at sea level","light":"{sun, sun_color, sun_between_clouds, sky, ground, fog, clear, fog_scale, overall_fog} for a renderer",
        "mist?":"{share} of the map in valley mist","flash?":"lightning seen now: {age, ground, channel, cloud, foot, top, direction, beam, spread, trunk}"},
        "when":"every operation, and each tick of the clock"},
      "weather.temperature":{"kind":"channel","for":"engines","holds":["air at the ground, degC"],"when":"every operation, and each game minute, sooner while showers cross"},
      "weather.snow":{"kind":"channel","for":"engines","holds":["snow on the ground, m"],"range":[0,null],"when":"with weather.temperature"},
      "weather.roof_snow":{"kind":"channel","for":"engines","holds":["snow on the roof over the cell, m"],"range":[0,null],"when":"with weather.temperature"},
      "weather.rain":{"kind":"channel","for":"engines","holds":["water that reaches the ground, mm/h: rain, drips from eaves, melting snow"],"range":[0,null],
        "when":"with weather.temperature"},
      "weather.wet":{"kind":"channel","for":"engines","holds":["how wet the surface is"],"range":[0,1],"when":"with weather.temperature"},
      "weather.wind":{"kind":"channel","for":"engines","holds":["wind along x, m/s","along z, m/s"],"when":"with weather.temperature"},
      "weather.mist":{"kind":"channel","for":"engines","holds":["height of the top of the valley mist, m","its density, 1/m"],
        "when":"with weather.temperature; all 0 without mist"}})J");
    d["presents"] = true;
    Json& o = d["ops"];
    o["reset"] = op_spec("Restart the clock and the weather; clears snow and pinned fields.", Json::parse(R"({"hour":"0..24, default 9","day_of_year":"1..365, default 120","time_scale":"game seconds per simulated second, default 60","seed":"weather seed, default world seed"})"));
    o["set"] = op_spec("Pin fields; give a field the value \"auto\" to release it. Also sets rain_kind, time_scale and clouds_visible.",
                       Json::parse(R"({"hour":"0..24","day_of_year":"1..365","cloud":"0..1","rain":"precipitation 0..1; 1 is 12 mm per hour, over the region","rain_kind":"how rain falls: drizzle | steady | shower (moving shafts) | auto","temperature":"deg C at height 0","wind_speed":"m/s","wind_dir":"radians, direction the wind blows towards","humidity":"0..1","fog":"0..1","ice":"ice crystals in the air, 0..1: a ring about the sun and thin high streaks","lightning":"flashes a minute within 3.5 km, 0..15","time_scale":"game seconds per simulated second","clouds_visible":"bool"})"));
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
      pins_.clear(), called_.clear(), falls_as_ = Rain::none;
      seed_ = uint32_t(a.num("seed", ctx.seed * 7919u + 17));
      ctx.clock.set(clamp(a.num("hour", 9), 0, 24), clamp(a.num("day_of_year", 120), 1, ctx.clock.year_days));
      ctx.clock.scale = clamp(a.num("time_scale", 60), 0, 1e5);
      laid_ = ctx.clock.t;
      for (const char* c : {"weather.snow", "weather.roof_snow", "weather.wet"}) ctx.channel(c).data.assign(size_t(ctx.n) * ctx.n, 0.f);
      refresh(ctx);
      return state(ctx);
    }
    if (op == "set") {
      for (const char* f : kFields)
        if (const Json& v = a.get(f); a.has(f) && !v.is_number() && !(v.is_string() && v.string() == "auto"))
          throw Error(std::string(f) + " must be a number or \"auto\"");
      static const std::map<std::string, Rain> kinds = {{"auto", Rain::none}, {"drizzle", Rain::drizzle}, {"steady", Rain::steady}, {"shower", Rain::shower}};
      const auto kind = kinds.find(a.text("rain_kind", "auto"));
      if (kind == kinds.end()) throw Error("rain_kind must be drizzle, steady, shower or auto");
      settle(ctx);  // what has passed keeps the weather it had
      if (a.has("rain_kind")) falls_as_ = kind->second;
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
        if (std::string(f) == "cloud" || std::string(f) == "rain" || std::string(f) == "humidity" || std::string(f) == "fog" || std::string(f) == "ice") x = clamp(x, 0, 1);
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
    // Sooner while showers pass.
    const double gone = (ctx.clock.t - laid_) / std::max(1e-6, ctx.clock.scale);
    if (std::fabs(ctx.clock.t - laid_) >= 60 || (s_.kind == Rain::shower && std::fabs(gone) * 2 * s_.wind > 8)) refresh(ctx);
    else publish(ctx);
    return false;  // weather never settles; it does not hold bake open
  }

  void present(Context& ctx, Scene& scene) override {
    if (frozen(s_.temperature) < .5) {
      if (scene.wants("raindrop")) rainfall(ctx, scene);
    } else {
      const Tops top(ctx);
      flakes(ctx, flurry(ctx), top, [&](double x, double y, double z) { return hard_at(x, y, z); }, scene);
    }
    spindrift(ctx, flurry(ctx), scene);
    if (scene.wants("weather.splash") || scene.wants("weather.ripple")) splashes(ctx, scene);
    channel(ctx, scene);
  }

  Json save(const Context&) const override {
    Json s = Json::object();
    s["laid"] = laid_, s["seed"] = double(seed_), s["clouds"] = clouds_, s["falls_as"] = double(int(falls_as_));
    s["sail"] = Json::list(std::vector<double>{sailed_, sail_x_, sail_z_, blown_});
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
    clouds_ = s.flag("clouds", true), falls_as_ = Rain(std::clamp(int(s.num("falls_as", 0)), 0, int(Rain::shower)));
    if (const Json& v = s.get("sail"); v.size() >= 3) sailed_ = v[0].number(), sail_x_ = v[1].number(), sail_z_ = v[2].number(), blown_ = v.size() > 3 ? v[3].number() : 0;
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
    double ice = 0;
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
  double valley_ = 0;  // share of the fog that lies in the valleys
  double laid_ = 0;  // clock time up to which rain and snow have reached the ground
  bool clouds_ = true;
  double sailed_ = 0, sail_x_ = 0, sail_z_ = 0;  // metres the clouds have moved
  double blown_ = 0;  // metres the air at the ground has moved

  Rain falls_as_ = Rain::none;  // kind of rain asked for
  ShowerField showers_;
  double over_ = 1;  // rain on the map over the mean of the region

  std::vector<Strike> called_;  // strikes asked for

  // Metres drops go along for each metre they fall.
  V3 lean() const { return {s_.wind_x / kDropFall, 0, s_.wind_z / kDropFall}; }
  // Puts the showers where they are at a time of the clock.
  void sail(const Context& ctx, double t) {
    const Cloud c = clouds();
    showers_.set(c.type, s_.cloud, seed_ % 1000);
    const double gone = clamp((t - sailed_) / std::max(1e-6, ctx.clock.scale), -86400, 86400);
    showers_.sail_x = sail_x_ + 2 * s_.wind_x * gone, showers_.sail_z = sail_z_ + 2 * s_.wind_z * gone;
    showers_.lean_x = lean().x, showers_.lean_z = lean().z, showers_.base = c.base;
  }
  // Rain of the showers at every cell over the mean of the region, and the
  // cold air that flows out from under them.
  struct Shafts {
    static constexpr int kStep = 8;
    int m = 0;
    std::vector<V3> at;  // rain and the two parts of the wind
    Shafts(const ShowerField& f, const Context& ctx, double mm) {
      if (!f.moving()) return;
      m = (ctx.n - 1) / kStep + 2;
      for (int j = 0; j < m; ++j)
        for (int i = 0; i < m; ++i) {
          const double x = i * kStep, z = j * kStep, y = ctx.height(std::min(x, ctx.n - 1.0), std::min(z, ctx.n - 1.0));
          const double gx = f.at(x - 120, y, z) - f.at(x + 120, y, z), gz = f.at(x, y, z - 120) - f.at(x, y, z + 120), g = std::hypot(gx, gz);
          const double gust = std::min(9.0, .4 * mm) * g / (g + .8) / std::max(1e-9, g);
          at.push_back({f.at(x, y, z), gx * gust, gz * gust});
        }
    }
    V3 operator()(int x, int z) const {
      if (!m) return {1, 0, 0};
      const int i = x / kStep, j = z / kStep;
      const double u = double(x % kStep) / kStep, v = double(z % kStep) / kStep;
      const V3* a = &at[size_t(j) * m + i];
      return (a[0] * (1 - u) + a[1] * u) * (1 - v) + (a[m] * (1 - u) + a[m + 1] * u) * v;
    }
  };
  static double hardness(double mm) { return std::min(1.0, std::pow(mm / 12, 2.0 / 3)); }

  static double shown(const Context& ctx) { return ctx.clock.t / std::max(1e-6, ctx.clock.scale); }
  double per_minute() const {
    const bool storm = s_.kind == Rain::shower && s_.mm_per_hour > 8 && frozen(s_.temperature) == 0;
    return pinned("lightning", storm ? std::min(12.0, 3 + .3 * (s_.mm_per_hour - 8)) : 0);
  }
  // Those of the weather and those asked for, in order of time, with their
  // feet on the ground or the water.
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
  // Where it ends: on the ground, or on the water over it.
  static double foot(const Context& ctx, double x, double z) {
    x = clamp(x, 0, ctx.n - 1), z = clamp(z, 0, ctx.n - 1);
    const double ground = ctx.height(x, z);
    if (ctx.depth(x, z) <= 0) return ground;
    Bounds here;
    here.add(V3{x, 0, z});
    const auto top = water_surface(ctx, &here).past(x, z);
    return top.sheets ? std::max(ground, top.y) : ground;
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

  // Top of what stands at a point: ground, water or roof.
  struct Tops {
    const Context& ctx;
    const Channel* roof;
    explicit Tops(const Context& c) : ctx(c), roof(c.find("settlement.roof")) {}
    double covered(double x, double z) const { return roof ? roof->data[size_t(ctx.index(x, z))] : 0; }
    double operator()(double x, double z) const { return ctx.height(x, z) + std::max(covered(x, z), ctx.depth(x, z)); }
  };
  static double dice(uint32_t a, uint32_t b) {
    uint32_t h = a * 374761393u + b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u, h = (h ^ (h >> 16)) * 2654435761u;
    return (h ^ (h >> 15)) / 4294967296.0;
  }
  double hard_at(double x, double y, double z) const { return showers_.moving() ? hardness(s_.mm_per_hour * showers_.at(x, y, z)) : s_.rain; }

  // Snow in the air at the moment.
  Flurry flurry(const Context& ctx) const {
    Flurry f;
    f.clock = shown(ctx), f.hard = s_.rain, f.speed = s_.wind, f.seed = seed_ ^ 0x9e37u;
    f.way_x = std::cos(s_.toward), f.way_z = std::sin(s_.toward), f.gone_x = showers_.sail_x / 2, f.gone_z = showers_.sail_z / 2;
    f.loose = eased((1 - s_.temperature) / 3);  // thawing snow sticks together
    return f;
  }

  // Rain streaks over the map, moved by the clock. Each falls along a straight
  // line with the wind until it meets a roof, the ground or water.
  void rainfall(const Context& ctx, Scene& scene) const {
    if (s_.rain <= .02) return;
    const V3 along = lean();
    MeshBuilder b;
    const double blue[3] = {.62, .7, .82}, half = .6, wide = .035;
    const V3 tilt = along * half;
    for (double a : {0.0, M_PI / 2}) {  // two crossed faces
      const double ux = std::cos(a) * wide, uz = std::sin(a) * wide;
      b.vertex(tilt.x - ux, -half, tilt.z - uz, blue), b.vertex(tilt.x + ux, -half, tilt.z + uz, blue);
      b.vertex(ux - tilt.x, half, uz - tilt.z, blue), b.vertex(-ux - tilt.x, half, -uz - tilt.z, blue);
    }
    for (uint32_t q = 0; q < 2; ++q) b.m.indices.insert(b.m.indices.end(), {q * 4, q * 4 + 1, q * 4 + 2, q * 4, q * 4 + 2, q * 4 + 3});
    Mesh m = b.done("raindrop");
    m.double_sided = true, m.casts_shadow = false;
    scene.add(std::move(m));
    auto& list = scene.instances["raindrop"];
    const int n = ctx.n, count = int(std::min(2400.0, n * n * .08));
    const double t = shown(ctx), span = 26;
    const Tops top(ctx);
    const uint32_t key = seed_ ^ 0x9e37u;
    for (int i = 0; i < count; ++i) {
      const double ran = t * kDropFall / span + dice(key, uint32_t(i) * 8), round = std::floor(ran);
      const uint32_t turn = key + uint32_t(int64_t(round)) * 7919u;  // falls somewhere else every time
      const double up = (1 - ran + round) * span, x = dice(turn, uint32_t(i) * 8 + 1) * (n - 1), z = dice(turn, uint32_t(i) * 8 + 2) * (n - 1);
      const double foot = ctx.height(x, z);
      if (i >= count * hard_at(x, foot, z)) {
        if (!showers_.moving()) break;
        continue;
      }
      const double px = x - along.x * up, pz = z - along.z * up;
      if (px < 0 || pz < 0 || px > n - 1 || pz > n - 1) continue;
      bool landed = false;
      for (double s = up; s < span && !landed; s += .5) {
        const double qx = x - along.x * s, qz = z - along.z * s;
        landed = qx >= 0 && qz >= 0 && qx <= n - 1 && qz <= n - 1 && top(qx, qz) > foot + s;
      }
      if (landed) continue;
      Instance in;
      in.x = float(px), in.z = float(pz), in.y = float(foot + up);
      list.push_back(in);
    }
  }

  // Where drops land: a crown of spray on ground and roofs, a ring on water.
  // There are far more of them than of the streaks drawn.
  void splashes(const Context& ctx, Scene& scene) const {
    if (s_.rain <= .02 || frozen(s_.temperature) >= .5) return;
    const double pale[3] = {.66, .72, .78};
    MeshBuilder crown, ring;
    for (int k = 0; k < 6; ++k) {
      const double a = k * M_PI / 3, c = std::cos(a), s = std::sin(a);
      crown.vertex(.03 * c - .02 * s, 0, .03 * s + .02 * c, pale), crown.vertex(.03 * c + .02 * s, 0, .03 * s - .02 * c, pale), crown.vertex(.1 * c, .12, .1 * s, pale);
      crown.m.indices.insert(crown.m.indices.end(), {uint32_t(k * 3), uint32_t(k * 3 + 1), uint32_t(k * 3 + 2)});
    }
    for (uint32_t k = 0; k < 12; ++k) {
      const double a = k * M_PI / 6;
      ring.vertex(std::cos(a), 0, std::sin(a), pale), ring.vertex(.86 * std::cos(a), 0, .86 * std::sin(a), pale);
      const uint32_t p = k * 2, q = (k + 1) % 12 * 2;
      ring.m.indices.insert(ring.m.indices.end(), {p, p + 1, q, q, p + 1, q + 1});
    }
    const int n = ctx.n, count = int(std::min(6000.0, n * n * .2));
    const double t = shown(ctx), life = .32;
    const Tops top(ctx);
    const uint32_t key = seed_ ^ 0x51edu;
    std::vector<Instance> crowns, rings;
    for (int i = 0; i < count; ++i) {
      const double ran = t / life + dice(key, uint32_t(i) * 8), round = std::floor(ran), age = ran - round;
      const uint32_t turn = key + uint32_t(int64_t(round)) * 7919u;
      const double x = dice(turn, uint32_t(i) * 8 + 1) * (n - 1), z = dice(turn, uint32_t(i) * 8 + 2) * (n - 1), y = top(x, z);
      if (i >= count * hard_at(x, y, z)) {
        if (!showers_.moving()) break;
        continue;
      }
      const size_t k = size_t(ctx.index(x, z));
      const bool roofed = top.covered(x, z) > 0;
      if (!roofed && k < ground_.cover.size() && ground_.cover[k] >= 0) continue;  // in the dry
      Instance in;
      in.x = float(x), in.y = float(y + .015), in.z = float(z), in.yaw = float(6.28 * dice(turn, uint32_t(i) * 8 + 3));
      if (!roofed && ctx.depth(x, z) > .03) {
        in.sx = in.sz = float(.05 + .3 * age);
        rings.push_back(in);
      } else {
        const double size = .7 + .6 * dice(turn, uint32_t(i) * 8 + 4);
        in.sx = in.sz = float(size * (.5 + age)), in.sy = float(size * (.15 + 3.4 * age * (1 - age)));
        crowns.push_back(in);
      }
    }
    auto put = [&](MeshBuilder& b, const char* name, std::vector<Instance>& of) {
      if (of.empty()) return;
      Mesh m = b.done(name);
      m.double_sided = true, m.casts_shadow = false;
      scene.add(std::move(m));
      scene.instances[name] = std::move(of);
    };
    put(crown, "weather.splash", crowns), put(ring, "weather.ripple", rings);
  }

  struct Atmo {
    double pressure_hpa = 1013.25, air_density = 1.0, sea_breeze = 0.0;
  };
  static Atmo atmosphere(const Context& ctx) {
    Atmo a;
    auto it = ctx.records.find("planet.state");
    if (it == ctx.records.end() || !it->second.is_object()) return a;
    const Json& at = it->second.get("atmosphere");
    if (!at.is_object()) return a;
    a.pressure_hpa = clamp(at.num("pressure_hpa", 1013.25), 200.0, 1500.0);
    a.air_density = clamp(a.pressure_hpa / 1013.25, 0.2, 1.5);
    a.sea_breeze = at.num("sea_breeze_ms", 0.0);
    return a;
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
    s_.rain = hardness(s_.mm_per_hour);
    if (pins_.count("rain")) {
      s_.rain = pins_.at("rain"), s_.mm_per_hour = 12 * std::pow(s_.rain, 1.5);
      if (s_.rain <= 0) s_.kind = Rain::none;
      else if (s_.kind == Rain::none) s_.kind = s_.mm_per_hour < .5 ? Rain::drizzle : Rain::steady;
    }
    if (s_.rain > 0 && falls_as_ != Rain::none) s_.kind = falls_as_;
    if (s_.rain > 0 && (pins_.count("rain") || falls_as_ != Rain::none)) s_.cloud = std::max(s_.cloud, s_.kind == Rain::shower ? .85 : .97);
    s_.humidity = pinned("humidity", s_.humidity), s_.cloud = pinned("cloud", s_.cloud);
    s_.temperature = pinned("temperature", s_.temperature), s_.fog = pinned("fog", s_.fog);
    // In still damp frost the air glitters; heavy cloud and falling snow hide it.
    s_.ice = pinned("ice", s_.rain > 0 ? 0 : eased((-2 - s_.temperature) / 12) * eased((s_.humidity - .4) / .3) * eased((.75 - s_.cloud) / .3));
    s_.wind = pinned("wind_speed", s_.wind), s_.toward = pinned("wind_dir", s_.toward);
    s_.wind_x = std::cos(s_.toward) * s_.wind, s_.wind_z = std::sin(s_.toward) * s_.wind;
  }
  // Share of the water that falls as snow.
  static double frozen(double t) { return clamp((2 - t) / 2, 0, 1); }

  // Snow laid and melted, and the surface wetted and dried since the last
  // time, in steps of an hour; longer ones over many days. The clock is put
  // back where it was.
  void settle(Context& ctx) {
    const double now = ctx.clock.t, span = now - laid_;
    const double from = laid_;
    laid_ = now;
    if (!(span > 0 && span < 86400 * 400)) return;
    const int n = ctx.n, steps = int(std::ceil(std::max(1.0, std::min(span / 3600, 1200.0))));
    const Channel *hc = ctx.find("terrain.height"), *depth = ctx.find("hydro.depth"), *edge = ctx.find("settlement.edge"), *roof = ctx.find("settlement.roof");
    Channel &snow = ctx.channel("weather.snow"), &roof_snow = ctx.channel("weather.roof_snow"), &wet = ctx.channel("weather.wet");
    auto any = [](const Channel& c) { return std::any_of(c.data.begin(), c.data.end(), [](float v) { return v > 0; }); };
    bool lying = any(snow) || any(roof_snow), damp = any(wet) || (depth && any(*depth));
    const double hours = span / steps / 3600;
    double lowest = 0, highest = 0;
    if (hc) lowest = *std::min_element(hc->data.begin(), hc->data.end()), highest = *std::max_element(hc->data.begin(), hc->data.end());
    std::vector<float> flakes, roof_flakes, drops;
    for (int i = 0; i < steps; ++i) {
      ctx.clock.t = from + span * (i + .5) / steps;
      look(ctx);
      const double half = span / steps / ctx.clock.day_seconds / 2, mid = ctx.clock.days();
      const double mm = pins_.count("rain") ? s_.mm_per_hour * hours : fallen(days_, mid - half, mid + half);
      const bool snows = mm > 0 && s_.temperature - .0065 * highest < 2, melts = lying && s_.temperature - .0065 * lowest > 0;
      // Nothing stays wet for days, so only the last of them count.
      const bool late = now - ctx.clock.t < 3 * 86400, rains = late && mm > 0 && s_.temperature - .0065 * lowest > 0;
      const bool dries = late && (damp || rains || melts);
      if (!snows && !melts && !dries) continue;
      ground_.shape(ctx, s_.toward), ground_.shelter(ctx, lean().x, lean().z);
      if (snows) {
        ground_.share(s_.wind, true, flakes);
        if (roof) roof_flakes = flakes;
        canopy_filter(ctx, flakes, true);
        ground_.roofs(flakes, false);
        lying = true;
      }
      if (rains) {
        rain_on(ctx, mm / hours, drops);
        damp = true;
      }
      const Warmth warm(*this, ctx);
      for (int k = 0; k < n * n; ++k) {
        const double t = s_.temperature - .0065 * (hc ? hc->data[k] : 0);
        double v = snow.data[k], gone = 0;
        if (snows) v += mm * flakes[k] * frozen(t) * kSnowPerMm;
        if (v > 0) gone = std::min(v, warm.melt(k, t) * hours * kSnowPerMm), v -= gone;
        snow.data[k] = float(v);
        if (roof && roof->data[k] > 0) {
          const double rt = s_.temperature - .0065 * roof->data[k];
          double rv = roof_snow.data[k];
          if (snows) rv += mm * roof_flakes[k] * frozen(rt) * kSnowPerMm;
          if (rv > 0) rv = std::max(0.0, rv - warm.melt(k, rt) * hours * kSnowPerMm);
          roof_snow.data[k] = float(rv);
        } else {
          roof_snow.data[k] = 0.f;
        }
        if (!dries) continue;
        // A film of water: paving holds half a millimetre, soil and grass two.
        // It fills more slowly the fuller it is, as more runs off.
        const double full = edge && edge->cell(k)[0] > 0 ? .5 : 2;
        double film = wet.data[k] * full;
        const double in = (rains ? drops[k] * (1 - frozen(t)) : 0) + gone / kSnowPerMm / hours, out = v > 0 ? 0 : warm.dry(k);
        if (in > 0) {
          const double rest = full * (1 - out / in);
          film = rest + (film - rest) * std::exp(-in / full * hours);
        } else film -= out * hours;
        if (depth && depth->data[k] > .01f) film = full;
        wet.data[k] = float(clamp(film / full, 0, 1));
      }
      if (late && !rains && !melts) damp = any(wet);
    }
    ctx.clock.t = now;
  }
  // Tree canopy interception for rain and snow. Evergreen conifers intercept
  // strongly year-round; deciduous broadleaves intercept less when bare in winter.
  void canopy_filter(const Context& ctx, std::vector<float>& out, bool is_snow) const {
    auto flora = ctx.records.find("flora.instances");
    if (flora == ctx.records.end() || !flora->second.size()) return;
    const int n = ctx.n;
    const double dy = ctx.clock.day_of_year(), year = ctx.clock.year_days;
    const bool winter = (dy < 65 || dy > year - 45);
    std::vector<float> pass(size_t(n) * size_t(n), 1.f);
    for (const auto& t : flora->second.items()) {
      const double sz = t.size() > 3 ? t[3].number() : 0;
      if (sz <= 2.0) continue;
      const int kind = int(t[0].number());
      // Conifers (cedar=1, pine=10, spruce=11, fir=12, cypress=13, juniper=17) retain full canopy in winter.
      const bool evergreen = kind == 1 || kind == 10 || kind == 11 || kind == 12 || kind == 13 || kind == 17;
      const double hold = is_snow ? (evergreen ? .60 : (winter ? .18 : .45)) : (evergreen ? .72 : (winter ? .25 : .70));
      const double cx = t[1].number(), cz = t[2].number(), r = clamp(sz * .25, .8, 4.0);
      const int x0 = std::max(0, int(std::floor(cx - r))), x1 = std::min(n - 1, int(std::ceil(cx + r)));
      const int z0 = std::max(0, int(std::floor(cz - r))), z1 = std::min(n - 1, int(std::ceil(cz + r)));
      for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
          const double d = std::hypot(x - cx, z - cz);
          if (d >= r) continue;
          const float through = float(clamp(1.0 - hold * (1.0 - d / r), .2, 1.0));
          float& p = pass[size_t(z) * size_t(n) + size_t(x)];
          p = std::min(p, through);
        }
    }
    for (size_t i = 0; i < out.size(); ++i) out[i] *= pass[i];
  }

  // Rain at every cell, mm per hour, for `mm` over the region at the time of
  // the clock: more on slopes that face the wind, intercepted by tree canopies, none under roofs.
  void rain_on(const Context& ctx, double mm, std::vector<float>& out) {
    sail(ctx, ctx.clock.t);
    ground_.share(s_.wind, false, out);
    const Shafts shafts(showers_, ctx, mm);
    for (int z = 0, k = 0; z < ctx.n; ++z)
      for (int x = 0; x < ctx.n; ++x, ++k) out[size_t(k)] *= float(mm * shafts(x, z).x);
    canopy_filter(ctx, out, false);
    ground_.roofs(out, true);
  }
  // What sun, warmth and wind take from snow and wet ground, mm per hour.
  struct Warmth {
    double sun[3], beam = 0;
    double by_light = 0, by_air = 0, rest = 0;  // evaporation for a W/m2, and for dry air in wind
    const Weather& w;
    Warmth(const Weather& weather, const Context& ctx) : w(weather) {
      const SkyState sky = Weather::sky(ctx);
      for (int i = 0; i < 3; ++i) sun[i] = sky.sun[i];
      if (sun[1] > .02) beam = kSunlight * std::pow(.75, 1 / sun[1]) * (1 - .75 * w.s_.cloud);
      const double t = w.s_.temperature;
      if (t <= 0) return;
      // Penman's equation: kPa of vapour, its slope with warmth, and the two
      // ways water gets the heat to evaporate.
      const double full = .6108 * std::exp(17.27 * t / (t + 237.3)), slope = 4098 * full / ((t + 237.3) * (t + 237.3)), share = 1 / (2.45 * (slope + .066) * 24);
      const double gamma = .066 * Weather::atmosphere(ctx).air_density;
      by_light = slope * .0864 * share, by_air = gamma * 6.43 * full * (1 - w.s_.humidity) * share;
      rest = .12 * beam * std::max(0.0, sun[1]) - 60 * (1 - .75 * w.s_.cloud);  // light from the sky less what the ground gives off
    }
    double facing(int k) const {
      const double x = w.ground_.slope_x[k], z = w.ground_.slope_z[k];
      return std::max(0.0, (sun[1] - x * sun[0] - z * sun[2]) / std::sqrt(1 + x * x + z * z));
    }
    double melt(int k, double t) const { return t <= 0 ? 0 : (2.0 / 24 + .0008 * beam * facing(k)) * t; }
    double dry(int k) const { return std::max(0.0, by_light * (.8 * beam * facing(k) + rest) + by_air * (1 + .536 * w.s_.wind * w.ground_.wind[k])); }
  };

  // Brings the ground up to the time of the clock and writes the channels.
  void refresh(Context& ctx) {
    settle(ctx);
    look(ctx);
    ground_.shape(ctx, s_.toward), ground_.shelter(ctx, lean().x, lean().z);
    const int n = ctx.n;
    const Channel* hc = ctx.find("terrain.height");
    Channel &temp = ctx.channel("weather.temperature"), &snow = ctx.channel("weather.snow"), &rain = ctx.channel("weather.rain"), &wind = ctx.channel("weather.wind", 2);
    const bool falls = s_.mm_per_hour > 0;
    std::vector<float> drops;
    if (falls) rain_on(ctx, s_.mm_per_hour, drops);
    else sail(ctx, ctx.clock.t);
    const Shafts shafts(showers_, ctx, s_.mm_per_hour);
    const Warmth warm(*this, ctx);
    // On calm clear nights cold air gathers in the hollows.
    const double pool = 4 * (warm.beam > 0 ? 0 : 1) * (1 - s_.cloud) * clamp(1 - s_.wind / 4, 0, 1);
    over_ = 0;
    for (int k = 0; k < n * n; ++k) {
      double t = s_.temperature - .0065 * (hc ? hc->data[k] : 0);
      rain.data[k] = float((falls ? drops[k] * (1 - frozen(t)) : 0) + (snow.data[k] > 0 ? warm.melt(k, t) : 0));
      temp.data[k] = float(t - pool * std::max(0.f, ground_.hollow[k]));
      const double to = s_.toward + ground_.turn[k], v = s_.wind * ground_.wind[k];
      const V3 shaft = shafts(k % n, k / n);
      over_ += shaft.x;
      wind.data[size_t(k) * 2] = float(std::cos(to) * v + shaft.y), wind.data[size_t(k) * 2 + 1] = float(std::sin(to) * v + shaft.z);
    }
    over_ /= double(n) * n;
    Channel& mist = ctx.channel("weather.mist", 2);
    valley_ = ground_.mist(ctx, s_.fog, s_.wind, mist.data);
    for (const char* c : {"weather.temperature", "weather.snow", "weather.roof_snow", "weather.rain", "weather.wet", "weather.wind", "weather.mist"}) ctx.touch(c);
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
    o["wind_speed"] = s_.wind, o["wind_dir"] = s_.toward, o["fog"] = s_.fog, o["ice"] = s_.ice;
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
    // Liquid rain on the map; in metres per simulated second, for hydro.
    const double mmh = s_.mm_per_hour * over_ * (1 - frozen(s_.temperature)), hard = hardness(s_.mm_per_hour * over_);
    o["rain_mm_per_hour"] = mmh;
    o["rain_rate"] = mmh / 1000 / 3600 * scale_;
    const Cloud c = clouds();
    Json sheet = Json::object();
    sheet["type"] = c.type, sheet["base"] = c.base, sheet["thickness"] = c.thickness, sheet["cover"] = c.type == "clear" ? 0 : s_.cloud;
    sheet["visible"] = clouds_, sheet["seed"] = double(seed_ % 1000);
    // Clouds sail with the wind aloft, at the pace of the simulation.
    const double gone = (ctx.clock.t - sailed_) / std::max(1e-6, ctx.clock.scale);
    if (gone > 0 && gone < 86400) sail_x_ += 2 * s_.wind_x * gone, sail_z_ += 2 * s_.wind_z * gone, blown_ += s_.wind * gone;
    sailed_ = ctx.clock.t;
    sheet["offset"] = Json::list(std::vector<double>{sail_x_, sail_z_});
    o["clouds"] = sheet;
    o["gusts"]["gone"] = blown_;
    sail(ctx, ctx.clock.t);
    if (showers_.moving() && s_.mm_per_hour > 0) {
      // Shafts of rain under these clouds: the mean over the region, and
      // metres along for each metre of fall.
      Json q = Json::object();
      q["mm_per_hour"] = s_.mm_per_hour, q["lean"] = Json::list(std::vector<double>{showers_.lean_x, showers_.lean_z});
      o["showers"] = q;
    }
    o["pinned"] = Json::array();
    for (const auto& [k, v] : pins_) o["pinned"].push(k);
    // Sun and moon at the time of the clock, over the planet's place.
    const SkyState over = sky(ctx);
    const double *sun3 = over.sun, *moon3 = over.moon, moon_light = over.moon_light;
    double sx = sun3[0], sy = sun3[1], sz = sun3[2];
    o["sun"] = Json::list(std::vector<double>{sx, sy, sz});
    o["moon"] = Json::list(std::vector<double>{moon3[0], moon3[1], moon3[2]}), o["moon_light"] = moon_light;
    o["stars"]["pole"] = Json::list(std::vector<double>{over.pole[0], over.pole[1], over.pole[2]});
    o["stars"]["spring"] = Json::list(std::vector<double>{over.spring[0], over.spring[1], over.spring[2]});
    const Atmo atmo = atmosphere(ctx);
    o["pressure_hpa"] = atmo.pressure_hpa, o["air_density"] = atmo.air_density;
    if (atmo.sea_breeze != 0 && !pins_.count("wind") && !pins_.count("wind_speed") && !pins_.count("wind_dir")) {
      const double ws = std::max(0.0, s_.wind + atmo.sea_breeze * .5);
      o["wind_speed"] = ws;
      o["wind"] = Json::list(std::vector<double>{ws * std::cos(s_.toward), ws * std::sin(s_.toward)});
    }
    const Daylight air = daylight_at(sy);
    const double day = air.day, dim = 1 - .7 * s_.cloud;
    auto mix3 = [](const double a[3], const double b[3], double t) {
      return std::vector<double>{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
    };
    const double grey[3] = {.55 * day, .58 * day, .62 * day};
    const double moon[3] = {.06 + .12 * moon_light, .08 + .14 * moon_light, .14 + .2 * moon_light};
    const double even = s_.fog * (1 - valley_);  // fog that covers everything alike
    const double murk = clamp(.1 + .7 * s_.cloud + .4 * hard + .6 * even, 0, 1);  // share of the far air that is cloud and mist
    auto sky = mix3(air.sky, grey, s_.cloud), fog = mix3(air.horizon, grey, murk);
    const double sky_scale = .55 + .45 * atmo.air_density, beam_scale = 1 + .12 * (1 - atmo.air_density);
    for (size_t i = 0; i < 3; ++i) sky[i] *= sky_scale;
    const double night_sky[3] = {.05, .07, .14};
    for (size_t i = 0; i < 3; ++i) sky[i] += night_sky[i] * (1 - day), fog[i] += .5 * night_sky[i] * (1 - day);
    std::vector<double> sun(3), between(3);  // between: where no cloud is in the way
    for (size_t i = 0; i < 3; ++i) between[i] = sy > -.005 ? air.beam[i] * beam_scale : moon[i] * (1 - day), sun[i] = between[i] * (sy > -.005 ? dim : 1);
    std::vector<double> ground = {sky[0] * .55 + .08 * day, sky[1] * .5 + .07 * day, sky[2] * .4 + .05 * day};
    Json light = Json::object();
    // A light below the horizon lights nothing; the moon comes from above.
    std::vector<double> night = moon3[1] > .15 ? std::vector<double>{moon3[0], moon3[1], moon3[2]} : std::vector<double>{.2, .9, .3};
    light["sun"] = sy > -.005 ? Json::list(std::vector<double>{sx, std::max(sy, .002), sz}) : Json::list(night);
    light["sun_color"] = Json::list(sun), light["sun_between_clouds"] = Json::list(between), light["sky"] = Json::list(sky), light["ground"] = Json::list(ground);
    light["fog"] = Json::list(fog), light["clear"] = (1 - murk) * std::min(1.0, day * 25) * (1 - eased((s_.cloud - .6) / .4));  // how far the air shows where the sun is
    light["fog_scale"] = (1 + .7 * hard + .25 * s_.humidity * s_.cloud + 2.2 * even) * (.45 + .55 * atmo.air_density), light["overall_fog"] = even;
    o["light"] = light;
    if (valley_ > 0) o["mist"]["share"] = valley_;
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
    double wet = 0;
    for (float v : ctx.channel("weather.wet").data) wet += v;
    r["wet"] = wet / (double(ctx.n) * ctx.n);
    return r;
  }
};

}  // namespace
TESSERA_ENGINE(Weather, "weather")
}  // namespace tessera
