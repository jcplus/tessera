// Weather engine: seasons, light, clouds, wind, rain, snow and temperature.
//
// The sky evolves from a seeded front (a slow random walk) plus daily and
// yearly cycles on the shared game clock. Climate follows the latitude and
// altitude from planet.state; without a planet the map sits at 45 degrees
// north at sea level. Any field can be pinned with "set". Other engines read
// the "weather.state" record: hydro adds rain, render takes light and fog.
// Channels written: weather.temperature (deg C), weather.snow (metres).
#include <cmath>
#include <map>

#include "tessera/kernel.hpp"

namespace tessera {
namespace {

const char* kFields[] = {"hour", "day_of_year", "cloud", "rain", "temperature", "wind_speed", "wind_dir", "humidity", "fog"};

class Weather : public Engine {
 public:
  std::string name() const override { return "weather"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "weather";
    d["version"] = kVersion;
    d["summary"] = "Day and season clock, sun light, clouds, wind, rain, snow cover and temperature.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "planet.state", "game clock"});
    d["writes"] = Json::list(std::vector<std::string>{"weather.state", "weather.temperature", "weather.snow"});
    d["presents"] = true;
    Json& o = d["ops"];
    o["reset"] = op_spec("Restart the clock and the sky.", Json::parse(R"({"hour":"0..24, default 9","day_of_year":"1..365, default 120","time_scale":"game seconds per simulated second, default 60","seed":"front seed, default world seed"})"));
    o["set"] = op_spec("Pin fields; give a field the value \"auto\" to release it. Also sets time_scale and clouds_visible.",
                       Json::parse(R"({"hour":"0..24","day_of_year":"1..365","cloud":"0..1","rain":"precipitation 0..1","temperature":"deg C at height 0","wind_speed":"m/s","wind_dir":"radians, direction the wind blows towards","humidity":"0..1","fog":"0..1","time_scale":"game seconds per simulated second","clouds_visible":"bool"})"));
    o["advance"] = op_spec("Advance the clock in coarse steps, also snow cover.", Json::parse(R"({"hours":"game hours, default 1"})"));
    o["forecast"] = op_spec("Predict the coming hours without changing the state.", Json::parse(R"({"hours":"default 24","step":"hours between entries, default 3"})"));
    o["state"] = op_spec("Current weather.", Json::object());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    if (op == "reset") {
      s_ = Sky();
      pins_.clear();
      s_.seed = uint32_t(a.num("seed", ctx.seed * 7919u + 17));
      ctx.clock.set(clamp(a.num("hour", 9), 0, 24), clamp(a.num("day_of_year", 120), 1, ctx.clock.year_days));
      ctx.clock.scale = clamp(a.num("time_scale", 60), 0, 1e5);
      seen_ = ctx.clock.t;
      ctx.channel("weather.snow").data.assign(size_t(ctx.n) * ctx.n, 0.f);
      evolve(ctx, 0);
      return state(ctx);
    }
    if (op == "set") {
      for (const char* f : kFields) {
        if (!a.has(f)) continue;
        const Json& v = a.get(f);
        if (v.is_string() && v.string() == "auto") {
          pins_.erase(f);
          continue;
        }
        if (!v.is_number()) throw Error(std::string(f) + " must be a number or \"auto\"");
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
        if (std::string(f) == "wind_speed") x = clamp(x, 0, 60);
        if (std::string(f) == "temperature") x = clamp(x, -60, 60);
        pins_[f] = x;
      }
      if (a.has("time_scale")) ctx.clock.scale = clamp(a.num("time_scale", 60), 0, 1e5);
      if (a.has("clouds_visible")) clouds_ = a.flag("clouds_visible", true);
      evolve(ctx, 0);
      return state(ctx);
    }
    if (op == "advance") {
      double hours = clamp(a.num("hours", 1), 0, 24 * 365);
      for (double t = 0; t < hours; t += 1.0 / 6) {
        double sec = std::min(1.0 / 6, hours - t) * 3600;
        ctx.clock.t += sec, seen_ = ctx.clock.t;
        evolve(ctx, sec);
      }
      return state(ctx);
    }
    if (op == "forecast") {
      double hours = clamp(a.num("hours", 24), 0, 24 * 30), step = clamp(a.num("step", 3), .25, 24);
      Sky keep = s_;
      Clock clock = ctx.clock;
      std::vector<float> snow = ctx.channel("weather.snow").data, temp = ctx.channel("weather.temperature").data;
      Json list = Json::array();
      for (double t = 0; t <= hours + 1e-9; t += step) {
        if (t > 0)
          for (double u = 0; u < step; u += 1.0 / 6) {
            double sec = std::min(1.0 / 6, step - u) * 3600;
            ctx.clock.t += sec;
            advance_sky(ctx, sec);
          }
        list.push(summary(ctx));
      }
      s_ = keep, ctx.clock = clock;
      ctx.channel("weather.snow").data = snow, ctx.channel("weather.temperature").data = temp;
      evolve(ctx, 0);
      Json r = Json::object();
      r["entries"] = list;
      return r;
    }
    if (op == "state") return state(ctx);
    throw Error("weather has no op '" + op + "'");
  }

  bool tick(Context& ctx, double) override {
    // Follow the shared clock, however far it moved.
    double sec = ctx.clock.t - seen_;
    seen_ = ctx.clock.t;
    evolve(ctx, sec > 0 && sec < 86400 * 400 ? sec : 0);
    return false;  // weather never settles; it does not hold bake open
  }

  void present(Context& ctx, Scene& scene) override {
    precipitation(ctx, scene);
    if (!clouds_ || s_.cloud < .08) return;
    const Channel* hc = ctx.find("terrain.height");
    double top = 0;
    if (hc)
      for (float v : hc->data) top = std::max<double>(top, v);
    MeshBuilder b;
    Rng r(5);
    b.lobe(0, 0, 0, 7, 2.6, 5, 0xc9d0da, 0xffffff, r, 10);
    b.lobe(5, .8, 1, 5, 2.4, 4, 0xc9d0da, 0xffffff, r, 10);
    b.lobe(-5, .4, -.6, 4.4, 2, 3.6, 0xc9d0da, 0xffffff, r, 10);
    scene.add(b.done("cloud")).casts_shadow = false;  // the light is already dimmed by the cloud cover
    auto& list = scene.instances["cloud"];
    int count = int(std::lround(s_.cloud * 14));
    Rng place(s_.seed ^ 0x5bd1u);
    double grey = 1 - .55 * s_.rain, n = ctx.n;
    for (int i = 0; i < count; ++i) {
      double x = place() * n, z = place() * n, k = .7 + place() * .9;
      // Clouds drift with the wind and wrap around the map.
      x = std::fmod(x + s_.wind_x * ctx.clock.t * .02, n), z = std::fmod(z + s_.wind_z * ctx.clock.t * .02, n);
      if (x < 0) x += n;
      if (z < 0) z += n;
      Instance in;
      in.x = float(x), in.z = float(z), in.y = float(top + 22 + place() * 10);
      in.yaw = float(place() * 6.28);
      in.sx = in.sz = float(k), in.sy = float(k * .8);
      in.r = in.g = in.b = float(grey);
      list.push_back(in);
    }
  }

  Json save(const Context&) const override {
    Json s = Json::object();
    s["seen"] = seen_, s["seed"] = double(s_.seed);
    s["front"] = s_.front, s["veer"] = s_.veer, s["gust"] = s_.gust, s["clouds"] = clouds_;
    s["rng"] = double(s_.rng);
    Json pins = Json::object();
    for (const auto& [k, v] : pins_) pins[k] = v;
    s["pins"] = pins;
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    if (!s.is_object()) return;
    seen_ = s.num("seen", ctx.clock.t);
    s_.seed = uint32_t(s.num("seed", 1)), s_.front = s.num("front", 0), s_.veer = s.num("veer", 0), s_.gust = s.num("gust", 0);
    s_.rng = uint32_t(s.num("rng", 1));
    clouds_ = s.flag("clouds", true);
    pins_.clear();
    for (const auto& [k, v] : s.get("pins").members()) pins_[k] = v.number();
    evolve(ctx, 0);
  }

 private:
  struct Sky {
    uint32_t seed = 1, rng = 0;
    double front = 0, veer = 0, gust = 0;  // slow random walks
    // Derived
    double cloud = 0, rain = 0, humidity = .5, fog = 0, temperature = 12, wind_speed = 3, wind_dir = 0, wind_x = 0, wind_z = 0;
  } s_;
  std::map<std::string, double> pins_;
  double seen_ = 0;  // clock time the sky was last evolved to
  bool clouds_ = true;

  // Falling rain streaks or snow flakes in a box over the map, animated by
  // the clock; the count follows the intensity.
  void precipitation(const Context& ctx, Scene& scene) const {
    if (s_.rain <= .02) return;
    bool snow = s_.temperature < .5;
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
    Rng r(s_.seed ^ 0x9e37u);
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

  // Place on the planet: from planet.state, else 45 N at sea level.
  struct Place {
    double latitude = 45, elevation = 0, heading = 0;
    bool planet = false;
  };
  static Place place(const Context& ctx) {
    Place p;
    auto it = ctx.records.find("planet.state");
    if (it == ctx.records.end() || !it->second.is_object()) return p;
    p.latitude = it->second.num("latitude", 45), p.elevation = it->second.num("elevation", 0);
    p.heading = it->second.num("heading", 0), p.planet = true;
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

  // Random walks pulled back to zero; time in game seconds.
  void advance_sky(const Context& ctx, double sec) {
    if (s_.rng == 0) s_.rng = s_.seed | 1;
    Rng r(s_.rng);
    double hours = sec / 3600;
    for (double* w : {&s_.front, &s_.veer, &s_.gust}) {
      double pull = w == &s_.gust ? 2.0 : .12, noise = w == &s_.gust ? 1.2 : .35;
      *w += -*w * std::min(1.0, pull * hours) + (r() - .5) * 2 * noise * std::sqrt(std::max(hours, 0.0));
    }
    s_.front = clamp(s_.front, -1.6, 1.6);
    s_.rng = r.s;
    derive(ctx);
  }
  void derive(const Context& ctx) {
    double h = ctx.clock.hour(), doy = ctx.clock.day_of_year();
    // Climate: warm at the equator, cold and seasonal towards the poles,
    // seasons flipped south of the equator, 6.5 degrees cooler per km up.
    Place p = place(ctx);
    double lat = std::fabs(p.latitude), mean = 28 - .0075 * lat * lat, swing = 1 + .22 * lat;
    double seasonal = mean - (p.latitude < 0 ? -1 : 1) * swing * std::cos(2 * M_PI * (doy - 20) / ctx.clock.year_days) - .0065 * p.elevation;
    double daily = 4.5 * std::sin(2 * M_PI * (h - 9) / 24);
    s_.humidity = pinned("humidity", clamp(.55 + .3 * s_.front, 0, 1));
    s_.cloud = pinned("cloud", clamp(.35 + .45 * s_.front + .2 * (s_.humidity - .5), 0, 1));
    s_.rain = pinned("rain", clamp((s_.cloud - .68) / .3, 0, 1));
    s_.temperature = pinned("temperature", seasonal + daily * (1 - .6 * s_.cloud) - 2.5 * s_.rain);
    s_.wind_speed = pinned("wind_speed", clamp(2.5 + 5 * std::fabs(s_.front) + 2.5 * s_.gust, 0, 40));
    s_.wind_dir = pinned("wind_dir", .6 + 1.4 * s_.veer);
    s_.wind_x = std::cos(s_.wind_dir) * s_.wind_speed, s_.wind_z = std::sin(s_.wind_dir) * s_.wind_speed;
    // Fog: damp, still air, thickest in the early morning.
    double morning = h > 4 && h < 10 ? 1 : .35;
    s_.fog = pinned("fog", clamp((s_.humidity - .68) / .25, 0, 1) * clamp(1 - s_.wind_speed / 6, 0, 1) * morning);
  }

  void evolve(Context& ctx, double sec) {
    if (sec > 0) advance_sky(ctx, sec);
    else derive(ctx);
    const int n = ctx.n;
    const Channel* hc = ctx.find("terrain.height");
    Channel& temp = ctx.channel("weather.temperature");
    Channel& snow = ctx.channel("weather.snow");
    double hours = sec / 3600;
    for (int k = 0; k < n * n; ++k) {
      double t = s_.temperature - .0065 * (hc ? hc->data[k] : 0);
      temp.data[k] = float(t);
      float& s = snow.data[k];
      if (t < .5 && s_.rain > 0) s += float(.03 * s_.rain * hours);  // metres of snow per hour at full intensity
      else if (t > 1 && s > 0) s = std::max(0.f, s - float(.004 * (t - 1) * hours));
    }
    publish(ctx);
  }

  Json summary(const Context& ctx) const {
    Json o = Json::object();
    o["hour"] = ctx.clock.hour(), o["day_of_year"] = ctx.clock.day_of_year(), o["season"] = season(ctx);
    o["temperature"] = s_.temperature, o["cloud"] = s_.cloud, o["rain"] = s_.rain, o["humidity"] = s_.humidity;
    o["wind_speed"] = s_.wind_speed, o["wind_dir"] = s_.wind_dir, o["fog"] = s_.fog;
    o["snowing"] = s_.rain > 0 && s_.temperature < .5;
    return o;
  }

  void publish(Context& ctx) {
    Json o = summary(ctx);
    o["time"] = ctx.clock.t;
    o["time_scale"] = ctx.clock.scale;
    double scale_ = ctx.clock.scale;
    o["wind"] = Json::list(std::vector<double>{s_.wind_x, s_.wind_z});
    // Liquid rain in metres per simulated second, for hydro.
    double mmh = s_.temperature >= .5 ? 12 * s_.rain : 0;
    o["rain_mm_per_hour"] = mmh;
    o["rain_rate"] = mmh / 1000 / 3600 * scale_;
    o["pinned"] = Json::array();
    for (const auto& [k, v] : pins_) o["pinned"].push(k);
    // Sun and moon: from the planet, else the same sky at the default place.
    double sun3[3], moon3[3], moon_light = 0;
    auto pl = ctx.records.find("planet.state");
    if (pl != ctx.records.end() && pl->second.is_object() && pl->second.get("sun").size() == 3) {
      for (int i = 0; i < 3; ++i) sun3[i] = pl->second.get("sun")[i].number(), moon3[i] = pl->second.get("moon")[i].number();
      moon_light = pl->second.num("moon_light", 0);
    } else {
      Place p = place(ctx);
      SkyState sky = sky_at(ctx.clock, p.latitude, p.heading, Orbit());
      for (int i = 0; i < 3; ++i) sun3[i] = sky.sun[i], moon3[i] = sky.moon[i];
      moon_light = sky.moon_light;
    }
    double sx = sun3[0], sy = sun3[1], sz = sun3[2];
    o["sun"] = Json::list(std::vector<double>{sx, sy, sz});
    double day = clamp(sy * 4 + .4, 0, 1), low = clamp(1 - sy * 3, 0, 1), dim = 1 - .7 * s_.cloud;
    auto mix3 = [](const double a[3], const double b[3], double t) {
      return std::vector<double>{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
    };
    const double night_sky[3] = {.05, .07, .14}, day_sky[3] = {.62, .78, 1.0}, grey[3] = {.55, .58, .62};
    const double noon_sun[3] = {1.05, .98, .9}, dusk_sun[3] = {1.1, .62, .35};
    const double moon[3] = {.06 + .12 * moon_light, .08 + .14 * moon_light, .14 + .2 * moon_light};
    auto sky = mix3(night_sky, mix3(day_sky, grey, s_.cloud).data(), day);
    auto sun = sy > 0 ? mix3(noon_sun, dusk_sun, low) : std::vector<double>{moon[0], moon[1], moon[2]};
    for (double& v : sun) v *= sy > 0 ? dim * clamp(sy * 6, 0, 1) : 1;
    std::vector<double> ground = {sky[0] * .55 + .08 * day, sky[1] * .5 + .07 * day, sky[2] * .4 + .05 * day};
    auto fog = mix3(sky.data(), grey, std::min(1.0, .3 + .4 * s_.rain + .6 * s_.fog));
    Json light = Json::object();
    // A light below the horizon lights nothing; the moon comes from above.
    std::vector<double> night = moon3[1] > .15 ? std::vector<double>{moon3[0], moon3[1], moon3[2]} : std::vector<double>{.2, .9, .3};
    light["sun"] = sy > 0 ? Json::list(std::vector<double>{sx, sy, sz}) : Json::list(night);
    light["sun_color"] = Json::list(sun), light["sky"] = Json::list(sky), light["ground"] = Json::list(ground);
    light["fog"] = Json::list(fog);
    light["fog_scale"] = 1 + .7 * s_.rain + .25 * s_.humidity * s_.cloud + 2.2 * s_.fog;
    o["light"] = light;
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
