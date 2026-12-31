// Planet engine: the body the map sits on.
//
// Virtual mode (the default) builds no geometry. It places the map on a
// planet (latitude, longitude, heading, altitude) and answers what that
// place implies: sun and moon directions on the shared clock, day length,
// tide and sea level, the open ocean beyond the map (drift current, sea
// temperature, how rich it is in fish), gravity, climate band, and the
// curvature of the ground. Weather, hydro, fauna, render and the world's
// curvature read planet.state.
// Real mode adds a land of its own to the whole globe (globe.hpp): the map
// takes its piece of it, and the rest is shown around the map to the far side.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

#include "globe.hpp"
#include "tessera/kernel.hpp"

namespace tessera {
namespace {

constexpr double kG = 6.674e-11;
constexpr double kRad = M_PI / 180;

struct Band {
  const char* name;
  double latitude;
};
const Band kBands[] = {{"equatorial", 2},   {"tropical", 12},  {"desert", 24},   {"subtropical", 30},
                       {"mediterranean", 38}, {"temperate", 47}, {"boreal", 58},   {"snowy", 64},
                       {"subarctic", 66},   {"polar", 78}};

std::string band_of(double latitude) {
  double a = std::fabs(latitude);
  return a < 8 ? "equatorial" : a < 20 ? "tropical" : a < 33 ? "subtropical" : a < 50 ? "temperate" : a < 66 ? "boreal" : "polar";
}

class Planet : public Engine {
 public:
  std::string name() const override { return "planet"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "planet";
    d["version"] = kVersion;
    d["summary"] = "The planet under the map: place on the globe, sun, moon, tides, gravity, climate band, curvature; in real mode also the land of the whole globe, in which the map lies.";
    d["reads"] = Json::list(std::vector<std::string>{"game clock", "terrain.height", "terrain.cover (real mode: the border of the map)", "hydro.depth (real mode: colour at the border)", "hydro.shore (real mode: colour at the border)", "sand.depth (real mode: colour at the border)", "sand.moisture (real mode: colour at the border)", "weather.snow (real mode: colour at the border)", "weather.wet (real mode: colour at the border)", "flora.turf (real mode: colour at the border)", "settlement.spill (real mode: colour at the border)"});
    declare(d, R"J({
      "planet.state":{"kind":"object","for":"engines","holds":{"sun":"[x,y,z] towards the sun","moon":"[x,y,z] towards the moon","sun_altitude":"degrees",
        "moon_altitude":"degrees","declination":"of the sun, degrees","daylight_hours":"h","moon_phase":"0 new .. 0.5 full .. 1",
        "moon_light":"share of the disc that is lit","tide":"m over the mean sea level","mode":"virtual | real","relief?":"real: m from the sea to the highest land","sea_share?":"real: share of the globe under water","radius":"m","gravity":"m/s2","tilt":"of the axis, degrees",
        "moon_enabled":"true | false","moon_days":"from new moon to new moon","latitude":"degrees","longitude":"degrees",
        "heading":"degrees the map is turned against north","elevation":"of the map's datum over the sea, m","climate":"id","climate_id":"index of the climate band",
        "uplift":"0..1, how mountainous the region is","coast":"{coastal, distance_km, side}","atmosphere":"{pressure_hpa, solar_wm2, sea_breeze_ms}",
        "population":"{density 0..1, class, pinned}","hemisphere":"north | south","mean_sea_level":"m in the heights of the map","sea_level":"the same with the tide",
        "hour":"0..24","day_of_year":"from 1","day_hours":"length of the day in hours of the clock","year_days":"length of the year",
        "curvature":"{on, centre, edge_drop, corner_drop}, m the land sinks away",
        "ocean":"{current [x,z] m/s, speed, tide_rate m per game second, flood, temperature degC, fish 0..1}"},
        "when":"every operation, and each tick of the clock"},
      "planet.land":{"kind":"channel","for":"engines","holds":["real mode: height of the land of the globe under the map, m in the heights of the map"],
        "when":"planet.configure and planet.anchor"}})J", {"game clock (day length, year length)"});
    d["presents"] = true;
    Json& o = d["ops"];
    o["configure"] = op_spec("Shape of the planet. Defaults are Earth at 1:1.", Json::parse(R"J({
      "mode":"virtual: only what the place implies; real: a land for the whole globe, shown around the map; terrain.generate preset planet takes the piece under the map",
      "relief":"real: metres from the sea to the highest land, default a fiftieth of the radius, at most 8000","sea":"real: share of the globe under water, 0..1, default 0.6",
      "gullies":"real: 0..1, how deep water has cut the slopes, default 0.7","seed":"real: default the world seed","detail":"real: cells round the horizon, 64..1024, default 320","radius":"metres, 50..1e10, default 6371000",
      "gravity":"m/s2, default 9.81","mass":"kg; sets gravity from radius instead","day_hours":"length of a day in real hours, default 24",
      "year_days":"days per year, default 365","tilt":"axial tilt in degrees, default 23.44","moon":"bool, default true",
      "moon_days":"days from new moon to new moon, default 29.53","tide":"spring tide amplitude in metres, default 0.6",
      "curvature":"bend the ground with the planet when presenting, default true",
      "ocean_current":"[east, north] drift of the open sea in m/s, or \"auto\" for the drift of the latitude band"})J"));
    o["anchor"] = op_spec("Place the map centre on the planet, by coordinates or by climate.", Json::parse(R"J({
      "latitude":"degrees -90..90","longitude":"degrees -180..180","heading":"degrees the map turns clockwise from north, default 0",
      "elevation":"altitude of map height 0 above mean sea level, metres, default 0; in real mode by default the height of the land there",
      "climate":"equatorial|tropical|desert|subtropical|mediterranean|temperate|boreal|snowy|subarctic|polar; picks a latitude",
      "hemisphere":"north|south, with climate, default north","seed":"longitude seed with climate",
      "population":"0..1 how built-up the place is, or \"auto\" from the place on the globe"})J"));
    o["locate"] = op_spec("Map point to globe or globe to map point.", Json::parse(R"({"x":"metres","z":"metres","latitude":"or degrees","longitude":"degrees"})"));
    o["sky"] = op_spec("Sun, moon and tide at another time without changing the clock.", Json::parse(R"({"hour":"0..24","day_of_year":"1..year"})"));
    o["state"] = op_spec("Everything the planet publishes.", Json::object());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    if (op == "configure") {
      Config c = c_;
      std::string mode = a.text("mode", c.real ? "real" : "virtual");
      if (mode != "virtual" && mode != "real") throw Error("mode must be virtual or real");
      c.real = mode == "real";
      c.radius = a.num("radius", c.radius);
      if (c.radius < 50 || c.radius > 1e10) throw Error("radius must be 50..1e10 metres");
      double half = (ctx.n - 1) * M_SQRT2 / 2;
      if (half > c.radius * .5) throw Error("the map is too large for this planet: radius must be at least " + std::to_string(int(std::ceil(half * 2))) + " m");
      if (!c.real)
        for (const char* k : {"relief", "sea", "gullies", "seed", "detail"})
          if (a.has(k)) throw Error(std::string(k) + " needs mode real");
      if (a.has("relief")) c.relief = a.num("relief", 0);
      if (!(c.relief <= 0 && !a.has("relief")) && !(c.relief >= 1 && c.relief <= c.radius / 5)) throw Error("relief must be 1 metre .. a fifth of the radius");
      c.sea = a.num("sea", c.sea), c.gullies = a.num("gullies", c.gullies);
      if (!(c.sea >= 0 && c.sea <= 1)) throw Error("sea must be 0..1");
      if (!(c.gullies >= 0 && c.gullies <= 1)) throw Error("gullies must be 0..1");
      c.seed = a.num("seed", c.seed < 0 ? ctx.seed : c.seed);
      if (!(c.seed >= 0 && c.seed <= 4294967295.)) throw Error("seed out of range");
      c.detail = a.integer("detail", c.detail);
      if (c.detail < 64 || c.detail > 1024) throw Error("detail must be 64..1024");
      if (a.has("mass")) {
        double m = a.num("mass", 0);
        if (m <= 0) throw Error("mass must be positive");
        c.gravity = kG * m / (c.radius * c.radius);
      } else c.gravity = a.num("gravity", c.gravity);
      if (c.gravity < .001 || c.gravity > 1000) throw Error("gravity must be 0.001..1000 m/s2");
      c.tilt = a.num("tilt", c.tilt);
      if (c.tilt < 0 || c.tilt > 90) throw Error("tilt must be 0..90 degrees");
      c.moon = a.flag("moon", c.moon);
      c.moon_days = a.num("moon_days", c.moon_days);
      if (c.moon_days < 1 || c.moon_days > 1000) throw Error("moon_days must be 1..1000");
      c.tide = a.num("tide", c.tide);
      if (c.tide < 0 || c.tide > 20) throw Error("tide must be 0..20 metres");
      c.curvature = a.flag("curvature", c.curvature);
      if (a.has("ocean_current")) {
        const Json& v = a.get("ocean_current");
        if (v.is_string() && v.string() == "auto") c.drift_auto = true;
        else if (v.is_array() && v.size() == 2 && v[0].is_number() && v[1].is_number() && std::hypot(v[0].number(), v[1].number()) <= 5)
          c.drift_auto = false, c.drift_east = v[0].number(), c.drift_north = v[1].number();
        else throw Error("ocean_current must be [east, north] in m/s (at most 5) or \"auto\"");
      }
      double day_hours = a.num("day_hours", ctx.clock.day_seconds / 3600), year = a.num("year_days", ctx.clock.year_days);
      if (day_hours < .1 || day_hours > 1e4) throw Error("day_hours must be 0.1..10000");
      if (year < 1 || year > 1e5) throw Error("year_days must be 1..100000");
      c_ = c;
      // Keep the hour and day while the lengths change.
      double h = ctx.clock.hour(), dy = ctx.clock.day_of_year();
      ctx.clock.day_seconds = day_hours * 3600, ctx.clock.year_days = year;
      ctx.clock.set(h, std::min(dy, year));
      if (c_.real && p_.on_land) p_.elevation = land_here();
      lay(ctx);
      return publish(ctx);
    }
    if (op == "anchor") {
      Anchor p = p_;
      if (a.has("climate")) {
        std::string want = a.text("climate", "");
        const Band* hit = nullptr;
        for (const auto& b : kBands)
          if (want == b.name) hit = &b;
        if (!hit) throw Error("unknown climate '" + want + "'");
        std::string hemi = a.text("hemisphere", "north");
        if (hemi != "north" && hemi != "south") throw Error("hemisphere must be north or south");
        p.latitude = hit->latitude * (hemi == "south" ? -1 : 1);
        Rng r(uint32_t(a.num("seed", ctx.seed * 131 + 7)));
        p.longitude = r() * 360 - 180;
        p.band = hit->name;
      } else if (a.has("latitude")) p.band.clear();
      if (a.has("population")) {
        if (a.get("population").is_string() && a.text("population", "") == "auto") p.population = -1;
        else if (a.get("population").is_number() && a.num("population", 0) >= 0 && a.num("population", 0) <= 1) p.population = a.num("population", 0);
        else throw Error("population must be 0..1 or \"auto\"");
      }
      p.latitude = a.num("latitude", p.latitude), p.longitude = a.num("longitude", p.longitude);
      if (a.has("elevation")) p.on_land = false;
      else if (a.has("latitude") || a.has("longitude") || a.has("climate")) p.on_land = true;
      p.heading = a.num("heading", p.heading), p.elevation = a.num("elevation", p.elevation);
      if (p.latitude < -90 || p.latitude > 90) throw Error("latitude must be -90..90");
      if (p.longitude < -180 || p.longitude > 180) throw Error("longitude must be -180..180");
      if (p.elevation < -11000 || p.elevation > 1e6) throw Error("elevation out of range");
      p.heading = std::fmod(std::fmod(p.heading, 360) + 360, 360);
      p_ = p;
      if (c_.real && p_.on_land) p_.elevation = land_here();
      lay(ctx);
      return publish(ctx);
    }
    if (op == "locate") return locate(ctx, a);
    if (op == "sky") {
      Clock c = ctx.clock;
      double h = a.num("hour", c.hour()), dy = a.num("day_of_year", c.day_of_year());
      if (h < 0 || h > 24 || dy < 1 || dy > c.year_days + 1) throw Error("hour must be 0..24 and day_of_year 1..year");
      c.set(h, dy);
      Json r = sky_json(sky_at(c, p_.latitude, p_.heading, orbit()));
      r["hour"] = h, r["day_of_year"] = dy;
      return r;
    }
    if (op == "state") return publish(ctx);
    throw Error("planet has no op '" + op + "'");
  }

  bool tick(Context& ctx, double) override {
    publish(ctx);
    return false;
  }

  void present(Context& ctx, Scene& scene) override {
    if (!c_.real) return;
    const planet::Globe& g = globe();
    const int n = ctx.n;
    if (!ctx.find("terrain.height")) ctx.channel("terrain.height");
    const Mesh ground = ground_mesh(ctx);
    planet::Rim rim;
    rim.n = n;
    const double level = -p_.elevation;
    uint64_t mark = 1469598103934665603ull;
    const auto note = [&](float v) {
      uint32_t bits;
      std::memcpy(&bits, &v, 4);
      mark = (mark ^ bits) * 1099511628211ull;
    };
    for (int i = 0; i < 4 * (n - 1); ++i) {
      const int s = i / (n - 1), t = i % (n - 1);
      const int x = s == 0 ? t : s == 1 ? n - 1 : s == 2 ? n - 1 - t : 0, z = s == 0 ? 0 : s == 1 ? t : s == 2 ? n - 1 : n - 1 - t;
      const size_t k = size_t(z) * n + x;
      rim.height.push_back(std::max(ground.positions[k * 3 + 1], ground.positions[k * 3 + 1] < level ? float(level) : -1e9f));
      note(rim.height.back());
      for (size_t c = 0; c < 3; ++c) rim.colour.push_back(ground.colors[k * 3 + c]), note(rim.colour.back());
    }
    const std::string key = std::to_string(mark) + " " + std::to_string(p_.latitude) + " " + std::to_string(p_.longitude) + " " + std::to_string(p_.heading) + " " + std::to_string(p_.elevation) + " " + std::to_string(c_.detail);
    if (key != shown_) around_ = planet::surroundings(g, seat(), rim, p_.elevation, c_.detail), shown_ = key;
    scene.meshes.push_back(around_);
  }

  Json save(const Context&) const override {
    Json s = Json::object();
    s["radius"] = c_.radius, s["gravity"] = c_.gravity, s["tilt"] = c_.tilt, s["moon"] = c_.moon;
    s["moon_days"] = c_.moon_days, s["tide"] = c_.tide, s["curvature"] = c_.curvature;
    s["drift_auto"] = c_.drift_auto, s["drift_east"] = c_.drift_east, s["drift_north"] = c_.drift_north;
    s["latitude"] = p_.latitude, s["longitude"] = p_.longitude, s["heading"] = p_.heading, s["elevation"] = p_.elevation;
    s["band"] = p_.band, s["population"] = p_.population;
    s["real"] = c_.real, s["relief"] = c_.relief, s["sea"] = c_.sea, s["gullies"] = c_.gullies, s["globe_seed"] = c_.seed, s["detail"] = c_.detail, s["on_land"] = p_.on_land;
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    if (s.is_object()) {
      c_.radius = s.num("radius", c_.radius), c_.gravity = s.num("gravity", c_.gravity), c_.tilt = s.num("tilt", c_.tilt);
      c_.moon = s.flag("moon", c_.moon), c_.moon_days = s.num("moon_days", c_.moon_days), c_.tide = s.num("tide", c_.tide);
      c_.curvature = s.flag("curvature", c_.curvature);
      c_.drift_auto = s.flag("drift_auto", true), c_.drift_east = s.num("drift_east", 0), c_.drift_north = s.num("drift_north", 0);
      p_.latitude = s.num("latitude", p_.latitude), p_.longitude = s.num("longitude", p_.longitude);
      p_.heading = s.num("heading", p_.heading), p_.elevation = s.num("elevation", p_.elevation);
      p_.band = s.text("band", ""), p_.population = s.num("population", -1);
      c_.real = s.flag("real", false), c_.relief = s.num("relief", 0), c_.sea = s.num("sea", c_.sea), c_.gullies = s.num("gullies", c_.gullies);
      c_.seed = s.num("globe_seed", -1), c_.detail = s.integer("detail", c_.detail), p_.on_land = s.flag("on_land", true);
    }
    publish(ctx);
  }

 private:
  struct Config {
    double radius = 6371000, gravity = 9.81, tilt = 23.44, moon_days = 29.53, tide = .6;
    bool moon = true, curvature = true;
    bool drift_auto = true;
    double drift_east = 0, drift_north = 0;  // m/s when not auto
    bool real = false;
    double relief = 0, sea = .6, gullies = .7, seed = -1;  // relief 0: by the radius; seed -1: that of the world
    int detail = 320;
  } c_;
  struct Anchor {
    double latitude = 45, longitude = 0, heading = 0, elevation = 0;
    std::string band;         // climate named at anchoring, else from latitude
    bool on_land = true;     // real mode: the map lies on the land wherever it is put
    double population = -1;  // pinned 0..1, or -1 for the globe's own
  } p_;

  double relief() const { return c_.relief > 0 ? c_.relief : std::min(8000., c_.radius / 50); }
  const planet::Globe& globe() {
    planet::GlobeForm f;
    f.radius = c_.radius, f.relief = relief(), f.sea = c_.sea, f.gullies = c_.gullies, f.seed = uint32_t(c_.seed);
    if (!globe_ || !(globe_->form() == f)) globe_ = std::make_unique<planet::Globe>(f), shown_.clear();
    return *globe_;
  }
  Seat seat() const { return Seat::at(p_.latitude, p_.longitude, p_.heading, c_.radius); }
  // On the sea the map lies level with it.
  double land_here() { return std::max(0., std::round(globe().at(seat().up, 1).height * 10) / 10); }
  // The land under the map, for whoever shapes the ground.
  void lay(Context& ctx) {
    if (!c_.real) {
      ctx.channels.erase("planet.land");
      return;
    }
    const planet::Globe& g = globe();
    const Seat s = seat();
    const int n = ctx.n;
    const double mid = (n - 1) / 2.;
    auto& to = ctx.channel("planet.land").data;
    for (int k = 0; k < n * n; ++k) to[size_t(k)] = float(g.at(s.under(k % n - mid, k / n - mid), 1).height - p_.elevation);
    ctx.touch("planet.land");
  }

  // How built-up the place is: a few large clusters of towns and cities on
  // the globe, thinned in hard climates and high up.
  double population() const {
    if (p_.population >= 0) return p_.population;
    auto hash = [](int i, int j) {
      uint32_t h = uint32_t(i) * 374761393u + uint32_t(j) * 668265263u;
      h = (h ^ (h >> 13)) * 1274126177u;
      return double((h ^ (h >> 16)) & 0xffffff) / 0xffffff;
    };
    auto noise = [&](double x, double y) {
      int i = int(std::floor(x)), j = int(std::floor(y));
      double u = x - i, v = y - j;
      u = u * u * (3 - 2 * u), v = v * v * (3 - 2 * v);
      double a = hash(i, j) + (hash(i + 1, j) - hash(i, j)) * u, b = hash(i, j + 1) + (hash(i + 1, j + 1) - hash(i, j + 1)) * u;
      return a + (b - a) * v;
    };
    double x = (p_.longitude + 180) / 6, y = (p_.latitude + 90) / 5;
    double v = .55 * noise(x, y) + .3 * noise(x * 2.7, y * 2.7) + .15 * noise(x * 7.3, y * 7.3);
    std::string c = climate();
    double hard = c == "polar" || c == "subarctic" ? .15 : c == "snowy" ? .3 : c == "desert" ? .4 : c == "boreal" ? .6 : 1;
    return clamp(std::pow(v, 1.8) * 1.9 * hard * std::exp(-std::max(0.0, p_.elevation) / 1800), 0, 1);
  }
  std::string climate() const { return p_.band.empty() ? band_of(p_.latitude) : p_.band; }

  Orbit orbit() const {
    Orbit o;
    o.tilt = c_.tilt, o.moon = c_.moon, o.moon_days = c_.moon_days, o.tide = c_.tide;
    return o;
  }

  static Json sky_json(const SkyState& s) {
    Json r = Json::object();
    r["sun"] = Json::list(std::vector<double>{s.sun[0], s.sun[1], s.sun[2]});
    r["moon"] = Json::list(std::vector<double>{s.moon[0], s.moon[1], s.moon[2]});
    r["sun_altitude"] = s.sun_altitude, r["moon_altitude"] = s.moon_altitude;
    r["declination"] = s.declination, r["daylight_hours"] = s.daylight_hours;
    r["moon_phase"] = s.moon_phase, r["moon_light"] = s.moon_light, r["tide"] = s.tide;
    return r;
  }

  // Drop of the ground below the tangent plane at distance d from the centre.
  double drop(double d) const {
    double R = c_.radius;
    return d >= R ? R : R - std::sqrt(R * R - d * d);
  }

  // Map offsets (x east, z south before heading) to east/north metres; the
  // rotation is its own inverse.
  void turn(double a, double b, double& u, double& v) const {
    double h = p_.heading * kRad, c = std::cos(h), s = std::sin(h);
    u = a * c - b * s, v = -a * s - b * c;
  }

  Json locate(Context& ctx, const Json& a) {
    const double R = c_.radius, mid = (ctx.n - 1) / 2.0, lat0 = p_.latitude * kRad;
    Json r = Json::object();
    if (a.has("latitude") || a.has("longitude")) {
      double lat = a.num("latitude", p_.latitude), lon = a.num("longitude", p_.longitude);
      if (lat < -90 || lat > 90 || lon < -180 || lon > 180) throw Error("latitude must be -90..90 and longitude -180..180");
      double dl = std::remainder(lon - p_.longitude, 360.0);
      double north = (lat - p_.latitude) * kRad * R, east = dl * kRad * R * std::cos(lat0);
      double x, z;
      turn(east, north, x, z);
      r["x"] = mid + x, r["z"] = mid + z;
      r["inside"] = mid + x >= 0 && mid + x <= ctx.n - 1 && mid + z >= 0 && mid + z <= ctx.n - 1;
      r["distance"] = std::hypot(east, north);
      return r;
    }
    double x = a.num("x", mid), z = a.num("z", mid), east, north;
    turn(x - mid, z - mid, east, north);
    double lat = p_.latitude + north / R / kRad;
    double lon = std::remainder(p_.longitude + east / (R * std::max(1e-9, std::cos(lat0))) / kRad, 360.0);
    r["latitude"] = std::clamp(lat, -90.0, 90.0), r["longitude"] = lon;
    r["altitude"] = p_.elevation + ctx.height(std::clamp(x, 0.0, ctx.n - 1.0), std::clamp(z, 0.0, ctx.n - 1.0)) - drop(std::hypot(x - mid, z - mid));
    return r;
  }

  // The open sea beyond the map. The drift follows the latitude band: west
  // in the trade winds, east in the westerlies, west again near the poles.
  // The tide's rise or fall gives flood and ebb.
  Json ocean(const Context& ctx, const SkyState& sky) const {
    double lat = std::fabs(p_.latitude), east = c_.drift_east, north = c_.drift_north;
    if (c_.drift_auto) east = lat < 30 ? -.25 : lat < 60 ? .15 : -.08, north = 0;
    double x, z;
    turn(east, north, x, z);
    Clock later = ctx.clock;
    later.t += 600;
    double rate = (sky_at(later, p_.latitude, p_.heading, orbit()).tide - sky.tide) / 600;  // metres per game second
    double day = ctx.clock.day_of_year(), year = ctx.clock.year_days;
    double mean = 28 - .0065 * lat * lat, swing = .08 * lat;
    double season = std::cos(2 * M_PI * (day - 65) / year) * (p_.latitude < 0 ? -1 : 1);  // sea lags the air by weeks
    Json o = Json::object();
    o["current"] = Json::list(std::vector<double>{x, z});
    o["speed"] = std::hypot(east, north);
    o["tide_rate"] = rate;
    o["flood"] = rate > 0;
    o["temperature"] = std::max(-1.8, mean - swing * season);
    o["fish"] = .35 + .65 * std::exp(-std::pow((lat - 50) / 22, 2));  // richest in cool temperate seas
    return o;
  }

  static int band_id(const std::string& name) {
    for (int i = 0; i < int(std::size(kBands)); ++i)
      if (name == kBands[i].name) return i;
    return 5;  // temperate
  }

  // Deterministic regional uplift (0..1) and nearest coast hint from globe coordinates.
  double uplift() const {
    const double a = p_.latitude * kRad, b = p_.longitude * kRad;
    const double ridge = std::fabs(std::sin(a * 3.1 + b * 2.3) * std::cos(a * 1.9 - b * 3.7));
    return clamp(.15 + .65 * ridge + clamp(p_.elevation / 2500.0, 0.0, .35), 0.0, 1.0);
  }
  Json coast() const {
    const double a = p_.latitude * kRad, b = p_.longitude * kRad;
    const double gx = std::cos(b * 2.1 + a * 1.3), gz = std::sin(a * 2.7 - b * 1.7);
    const double land = .5 + .5 * std::sin(a * 2.4 + b * 1.8) * std::cos(a * 1.5 - b * 2.2);
    const double dist_km = p_.elevation > 400 ? 80.0 + p_.elevation * .2 : std::max(0.0, (land - .32) * 320.0);
    const bool coastal = p_.elevation <= 120 && dist_km < 25.0;
    const char* side = "none";
    if (coastal) side = std::fabs(gx) >= std::fabs(gz) ? (gx >= 0 ? "east" : "west") : (gz >= 0 ? "south" : "north");
    Json c = Json::object();
    c["coastal"] = coastal, c["distance_km"] = std::round(dist_km * 10) / 10, c["side"] = side;
    return c;
  }

  std::unique_ptr<planet::Globe> globe_;
  std::string shown_;  // what the surroundings were built for
  Mesh around_;

  Json publish(Context& ctx) {
    SkyState sky = sky_at(ctx.clock, p_.latitude, p_.heading, orbit());
    Json s = sky_json(sky);
    s["mode"] = c_.real ? "real" : "virtual";
    if (c_.real) s["relief"] = relief(), s["sea_share"] = c_.sea;
    s["radius"] = c_.radius, s["gravity"] = c_.gravity, s["tilt"] = c_.tilt, s["moon_enabled"] = c_.moon, s["moon_days"] = c_.moon_days;
    s["latitude"] = p_.latitude, s["longitude"] = p_.longitude, s["heading"] = p_.heading, s["elevation"] = p_.elevation;
    const std::string clim = climate();
    s["climate"] = clim;
    s["climate_id"] = band_id(clim);
    s["uplift"] = uplift();
    Json cinfo = coast();
    s["coast"] = cinfo;
    // Regional atmosphere: barometric pressure (hPa), peak solar irradiance (W/m^2),
    // and coastal sea-breeze bias (m/s).
    Json atmo = Json::object();
    const double pressure_hpa = 1013.25 * std::exp(-std::max(0.0, p_.elevation) / 8434.5);
    const double solar_wm2 = std::max(0.0, sky.sun[1]) * 1050.0 * std::exp(-.12 / std::max(.15, sky.sun[1]));
    const double breeze = cinfo.flag("coastal", false) ? (sky.sun[1] > .05 ? 2.2 : -1.1) : 0.0;
    atmo["pressure_hpa"] = std::round(pressure_hpa * 100) / 100;
    atmo["solar_wm2"] = std::round(solar_wm2 * 10) / 10;
    atmo["sea_breeze_ms"] = breeze;
    s["atmosphere"] = atmo;
    double pop = population();
    Json people = Json::object();
    people["density"] = pop;
    people["class"] = pop < .2 ? "rural" : pop < .45 ? "village" : pop < .7 ? "town" : "city";
    people["pinned"] = p_.population >= 0;
    s["population"] = people;
    s["hemisphere"] = p_.latitude < 0 ? "south" : "north";
    // Sea level in map heights: mean sea sits at -elevation; tide moves it.
    s["mean_sea_level"] = -p_.elevation;
    s["sea_level"] = -p_.elevation + sky.tide;
    s["hour"] = ctx.clock.hour(), s["day_of_year"] = ctx.clock.day_of_year();
    s["day_hours"] = ctx.clock.day_seconds / 3600, s["year_days"] = ctx.clock.year_days;
    double mid = (ctx.n - 1) / 2.0;
    Json curve = Json::object();
    curve["on"] = c_.curvature;
    curve["centre"] = Json::list(std::vector<double>{mid, mid});
    curve["edge_drop"] = drop(mid), curve["corner_drop"] = drop(mid * M_SQRT2);
    s["curvature"] = curve;
    s["ocean"] = ocean(ctx, sky);
    ctx.records["planet.state"] = s;
    ctx.touch("planet.state");
    return s;
  }
};

}  // namespace
TESSERA_ENGINE(Planet, "planet")
}  // namespace tessera
