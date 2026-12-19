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

const char* kFields[] = {"hour", "day_of_year", "cloud", "rain", "temperature", "wind_speed", "wind_dir", "humidity", "fog"};

class Weather : public Engine {
 public:
  std::string name() const override { return "weather"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "weather";
    d["version"] = kVersion;
    d["summary"] = "Weather that follows the climate of the place: dry and wet spells, drizzle, steady rain, showers, thunder, snow, fog, wind shaped by the land, snow cover, light.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "planet.state", "game clock"});
    d["writes"] = Json::list(std::vector<std::string>{"weather.state", "weather.temperature", "weather.snow", "weather.rain", "weather.wind"});
    d["presents"] = true;
    Json& o = d["ops"];
    o["reset"] = op_spec("Restart the clock and the weather; clears snow and pinned fields.", Json::parse(R"({"hour":"0..24, default 9","day_of_year":"1..365, default 120","time_scale":"game seconds per simulated second, default 60","seed":"weather seed, default world seed"})"));
    o["set"] = op_spec("Pin fields; give a field the value \"auto\" to release it. Also sets time_scale and clouds_visible.",
                       Json::parse(R"({"hour":"0..24","day_of_year":"1..365","cloud":"0..1","rain":"precipitation 0..1; 1 is 12 mm per hour","temperature":"deg C at height 0","wind_speed":"m/s","wind_dir":"radians, direction the wind blows towards","humidity":"0..1","fog":"0..1","time_scale":"game seconds per simulated second","clouds_visible":"bool"})"));
    o["advance"] = op_spec("Advance the clock in coarse steps, also snow cover.", Json::parse(R"({"hours":"game hours, default 1"})"));
    o["forecast"] = op_spec("The coming hours, as they will be unless fields are pinned or the place changes.", Json::parse(R"({"hours":"default 24","step":"hours between entries, default 3"})"));
    o["climate"] = op_spec("Monthly means of the place: temperatures, rain in mm, wet days, cloud, humidity, wind. With years, the same counted from that many generated years.",
                           Json::parse(R"({"years":"0..200, default 0"})"));
    o["state"] = op_spec("Current weather.", Json::object());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    if (op == "reset") {
      pins_.clear();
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

  void present(Context& ctx, Scene& scene) override { precipitation(ctx, scene); }

  Json save(const Context&) const override {
    Json s = Json::object();
    s["laid"] = laid_, s["seed"] = double(seed_), s["clouds"] = clouds_;
    s["sail"] = Json::list(std::vector<double>{sailed_, sail_x_, sail_z_});
    Json pins = Json::object();
    for (const auto& [k, v] : pins_) pins[k] = v;
    s["pins"] = pins;
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    if (!s.is_object()) return;
    laid_ = s.num("laid", ctx.clock.t), seed_ = uint32_t(s.num("seed", 1));
    clouds_ = s.flag("clouds", true);
    if (const Json& v = s.get("sail"); v.size() == 3) sailed_ = v[0].number(), sail_x_ = v[1].number(), sail_z_ = v[2].number();
    pins_.clear();
    for (const auto& [k, v] : s.get("pins").members()) pins_[k] = v.number();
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
    double day = clamp(sy * 4 + .4, 0, 1), low = clamp(1 - sy * 3, 0, 1), dim = 1 - .7 * s_.cloud;
    auto mix3 = [](const double a[3], const double b[3], double t) {
      return std::vector<double>{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
    };
    const double night_sky[3] = {.05, .07, .14}, day_sky[3] = {.62, .78, 1.0}, grey[3] = {.55, .58, .62};
    const double noon_sun[3] = {1.05, .98, .9}, dusk_sun[3] = {1.1, .62, .35};
    const double moon[3] = {.06 + .12 * moon_light, .08 + .14 * moon_light, .14 + .2 * moon_light};
    auto sky = mix3(night_sky, mix3(day_sky, grey, s_.cloud).data(), day);
    auto sun = sy > 0 ? mix3(noon_sun, dusk_sun, low) : std::vector<double>{moon[0], moon[1], moon[2]};
    for (double& v : sun) v *= sy > 0 ? clamp(sy * 6, 0, 1) : 1;
    const std::vector<double> between = sun;  // where no cloud is in the way
    for (double& v : sun) v *= sy > 0 ? dim : 1;
    std::vector<double> ground = {sky[0] * .55 + .08 * day, sky[1] * .5 + .07 * day, sky[2] * .4 + .05 * day};
    auto fog = mix3(sky.data(), grey, std::min(1.0, .3 + .4 * s_.rain + .6 * s_.fog));
    Json light = Json::object();
    // A light below the horizon lights nothing; the moon comes from above.
    std::vector<double> night = moon3[1] > .15 ? std::vector<double>{moon3[0], moon3[1], moon3[2]} : std::vector<double>{.2, .9, .3};
    light["sun"] = sy > 0 ? Json::list(std::vector<double>{sx, sy, sz}) : Json::list(night);
    light["sun_color"] = Json::list(sun), light["sun_between_clouds"] = Json::list(between), light["sky"] = Json::list(sky), light["ground"] = Json::list(ground);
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
