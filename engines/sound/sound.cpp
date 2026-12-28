// Sound engine: gives a voice to what the other engines say has happened.
// Feet come down, bodies strike and go into water, lightning thunders, wind,
// rain, running water and fires go on. All of it is worked out as it is
// needed and mixed for one pair of ears, a block of samples each tick.
// Writes table sound.block.
#include <algorithm>
#include <cmath>
#include <deque>
#include <fstream>
#include <memory>
#include <set>

#include "sound.hpp"

namespace tessera {
namespace {

using namespace sound;

constexpr size_t kVoices = 96;    // sounds at once; the faintest give way
constexpr int kNew = 24;          // that begin in one tick at most
constexpr double kPace = 340;     // m/s in air without a weather
constexpr double kReachWater = 24;  // metres about the ear in which water is listened for

struct Voice {
  std::string kind;
  std::vector<float> samples;
  double level = 0;       // at a metre; at the ear for one that is everywhere
  V3 at;
  bool about = false;     // comes from too far off to have a distance of its own
  double wait = 0;        // samples until it is heard
  size_t next = 0;
  double left = -1, right = -1;  // gains of the last block
};

class Sound : public Engine {
 public:
  std::string name() const override { return "sound"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = name(), d["version"] = kVersion;
    d["summary"] = "Sound made as it is needed, without recordings: footsteps by ground, blows by material, splashes, doors, thunder, wind, rain, running water and fires, mixed for one listener.";
    d["reads"] = Json::list(std::vector<std::string>{"people.steps", "physics.contacts", "physics.splash", "physics.bodies", "weather.state", "weather.wind", "weather.rain", "fire.fires", "hydro.depth", "hydro.current",
                                                     "hydro.foam", "terrain.height", "terrain.cover", "settlement.edge", "weather.snow", "stone.face", "sand.depth", "flora.turf"});
    declare(d, R"J({"sound.block":{"kind":"table","for":"host","holds":["left ear, -1..1","right ear, -1..1"],"when":"each tick once sound.listen was called: the samples of that tick, one after another"}})J");
    d["presents"] = false;
    Json& o = d["ops"];
    o["listen"] = op_spec("Put the ears somewhere and begin to make sound; without it nothing is worked out. Fields that are left out stay as they are. Returns the settings.",
                          Json::parse(R"({"at":"[x,y,z] m","yaw":"degrees they face, 0 along +z","rate":"samples a second, 8000..96000, default 48000; asked for again it starts over","full":"dB over 20 uPa that come out as loud as can be, 50..130, default 80; less makes all louder","keep":"seconds of what was made that sound.take can give, 0..600, default 0","off":"true to stop making sound"})"));
    o["play"] = op_spec("Make one sound, for what the host moves itself, such as a door. Returns its level at the ear and when it is heard.", spec("at", R"("[x,y,z] m, default the place of the ears")"));
    o["sample"] = op_spec("One sound alone, a metre off and without the world, as a WAV file. Its loudest moment is as loud as `level` says against `full`.",
                          spec("path", R"("write a WAV file here")", "encode", R"("base64 to return it inline")", "seed", R"("which of its variants, default 1")"));
    o["take"] = op_spec("What was made since the last sound.take, as far back as sound.listen keeps it, as a WAV file.", Json::parse(R"({"path":"write a WAV file here","encode":"base64 to return it inline"})"));
    o["state"] = op_spec("Settings, the sounds under way and the levels of what runs on, dB at the ear.", Json::object());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    if (op == "listen") return listen(ctx, a);
    if (op == "state") return state();
    if (op == "play") {
      if (!on_) throw Error("sound.listen comes first");
      const Cause c = cause(a);
      const V3 at = a.has("at") ? place(a.get("at")) : ear_;
      Made made = sound::make(c, seed(ctx), rate_);
      if (a.has("level")) made.level = level(a);
      Json r = Json::object();
      const double far = std::max(1., len(at - ear_));
      r["level"] = made.level - 20 * std::log10(far), r["in"] = len(at - ear_) / pace_, r["lasts"] = double(made.samples.size()) / rate_;
      begin(c.kind, std::move(made), at, 0);
      return r;
    }
    if (op == "sample") {
      const Cause c = cause(a);
      const double rate = on_ ? rate_ : 48000;
      Made made = sound::make(c, uint32_t(a.num("seed", 1)) * 2654435761u, rate);
      if (a.has("level")) made.level = level(a);
      const float k = float(loudness(made.level, full_));
      std::vector<float> both;
      for (float v : made.samples) both.push_back(round_off(v * k)), both.push_back(both.back());
      Json r = file(a, both, rate);
      r["level"] = made.level;
      return r;
    }
    if (op == "take") {
      if (keep_ <= 0) throw Error("sound.listen with keep comes first");
      std::vector<float> all(kept_.begin(), kept_.end());
      kept_.clear();
      return file(a, all, rate_);
    }
    throw Error("sound has no op '" + op + "'");
  }

  bool tick(Context& ctx, double dt) override {
    if (!on_) return false;
    now_ += dt;
    const Json& weather = ctx.record("weather.state");
    if (weather.is_object()) pace_ = 331.3 + .606 * weather.num("temperature", 15);
    events(ctx, weather);
    owed_ += clamp(dt, 0, 1) * rate_;
    const size_t count = size_t(owed_);
    owed_ -= double(count);
    std::vector<float> out(count * 2, 0.f);
    mix(out);
    beds(ctx, weather, out);
    for (float& v : out) v = round_off(v);
    if (keep_ > 0) {
      kept_.insert(kept_.end(), out.begin(), out.end());
      const size_t most = size_t(keep_ * rate_) * 2;
      if (kept_.size() > most) kept_.erase(kept_.begin(), kept_.end() - long(most));
    }
    Table& t = ctx.tables["sound.block"];
    t.comps = 2, t.data = std::move(out);
    return false;
  }

  Json save(const Context&) const override {
    Json s = Json::object();
    s["on"] = on_, s["at"] = Json::list<double>({ear_.x, ear_.y, ear_.z}), s["yaw"] = yaw_, s["rate"] = rate_, s["full"] = full_, s["keep"] = keep_;
    s["made"] = double(made_), s["step"] = step_, s["now"] = now_, s["struck"] = struck_;
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    voices_.clear(), kept_.clear(), fires_.clear(), levels_.clear(), owed_ = 0, ctx.tables.erase("sound.block");
    wind_ = Bed(1), gale_ = Bed(2), howl_ = Bed(3), rain_ = Bed(4), drops_ = Bed(5), water_ = Bed(6), surf_ = Bed(7);
    on_ = s.is_object() && s.flag("on", false);
    if (!s.is_object()) return;
    if (const Json& at = s.get("at"); at.size() == 3) ear_ = {at[0].number(), at[1].number(), at[2].number()};
    yaw_ = s.num("yaw", 0), rate_ = clamp(s.num("rate", 48000), 8000, 96000), full_ = clamp(s.num("full", 80), 50, 130), keep_ = clamp(s.num("keep", 0), 0, 600);
    made_ = uint32_t(clamp(s.num("made", 0), 0, 4e9)), step_ = s.num("step", 0), now_ = s.num("now", 0), struck_ = s.num("struck", -1e9);
  }

 private:
  static Json spec(const char* k1, const char* v1, const char* k2 = nullptr, const char* v2 = nullptr, const char* k3 = nullptr, const char* v3 = nullptr) {
    std::string which, matter;
    for (const auto& k : sound::kinds()) which += (which.empty() ? "" : " | ") + k;
    for (const auto& k : sound::materials()) matter += (matter.empty() ? "" : " | ") + k;
    std::string s = R"({"kind":")" + which + R"(","a":"what strikes, or what a door is of: )" + matter + R"(; default wood","b":"what is struck, or the ground of a step; default earth","mass":"kg of what strikes, default 1","speed":"m/s of it, or of who walks, default 1","size":"m: length of a sole, radius of what goes into water, default 0.27","seconds":"of a creak, 0.05..8, default 0.8","level":"dB a metre off, 0..130, default from the rest")";
    for (const auto& [k, v] : {std::pair{k1, v1}, {k2, v2}, {k3, v3}})
      if (k) s += std::string(",\"") + k + "\":" + v;
    return Json::parse(s + "}");
  }
  static V3 place(const Json& v) {
    if (v.size() != 3) throw Error("at must be [x,y,z]");
    for (size_t i = 0; i < 3; ++i)
      if (!v[i].is_number() || !std::isfinite(v[i].number())) throw Error("at must be [x,y,z]");
    return {v[0].number(), v[1].number(), v[2].number()};
  }
  static double within(const Json& a, const char* key, double fallback, double lo, double hi) {
    const double v = a.num(key, fallback);
    if (!(v >= lo && v <= hi)) throw Error(std::string(key) + " is out of range");
    return v;
  }
  static double level(const Json& a) { return within(a, "level", 0, 0, 130); }
  static Cause cause(const Json& a) {
    Cause c;
    c.kind = a.text("kind", ""), c.a = a.text("a", "wood"), c.b = a.text("b", "earth");
    const auto known = [](const std::vector<std::string>& list, const std::string& v) { return std::find(list.begin(), list.end(), v) != list.end(); };
    if (!known(sound::kinds(), c.kind)) throw Error("sound knows no kind '" + c.kind + "'");
    for (const std::string& m : {c.a, c.b})
      if (!known(sound::materials(), m)) throw Error("sound knows no material '" + m + "'");
    c.mass = within(a, "mass", 1, 1e-4, 1e7), c.speed = within(a, "speed", 1, 0, 500), c.size = within(a, "size", .27, .01, 20), c.seconds = within(a, "seconds", .8, .05, 8);
    return c;
  }
  static float round_off(double v) {  // what is beyond full scale bends instead of breaking
    const double a = std::fabs(v);
    return float(a <= .7 ? v : std::copysign(.7 + .3 * std::tanh((a - .7) / .3), v));
  }
  uint32_t seed(const Context& ctx) { return (ctx.seed * 7919u + ++made_) * 2654435761u; }

  Json listen(Context& ctx, const Json& a) {
    const V3 at = a.has("at") ? place(a.get("at")) : ear_;
    const double yaw = within(a, "yaw", yaw_, -1e6, 1e6), rate = within(a, "rate", rate_, 8000, 96000), full = within(a, "full", full_, 50, 130), keep = within(a, "keep", keep_, 0, 600);
    if (a.flag("off", false)) {
      on_ = false, voices_.clear(), kept_.clear(), levels_.clear(), ctx.tables.erase("sound.block");
      return state();
    }
    if (rate != rate_) voices_.clear(), kept_.clear(), owed_ = 0;
    if (!on_) {  // what happened before is not heard
      if (const auto& steps = ctx.record("people.steps").items(); !steps.empty()) step_ = steps.back()[0].number();
    }
    ear_ = at, yaw_ = yaw, rate_ = rate, full_ = full, keep_ = keep, on_ = true;
    return state();
  }
  Json state() const {
    Json r = Json::object(), voices = Json::object();
    std::map<std::string, int> count;
    for (const Voice& v : voices_) ++count[v.kind];
    for (const auto& [k, n] : count) voices[k] = n;
    r["on"] = on_, r["at"] = Json::list<double>({ear_.x, ear_.y, ear_.z}), r["yaw"] = yaw_, r["rate"] = rate_, r["full"] = full_, r["keep"] = keep_;
    r["kept"] = double(kept_.size() / 2) / rate_, r["sounds"] = voices, r["begun"] = double(made_);
    Json levels = Json::object();
    for (const auto& [k, v] : levels_) levels[k] = v;
    r["levels"] = levels;
    return r;
  }
  Json file(const Json& a, const std::vector<float>& both, double rate) const {
    double sum = 0, most = 0;
    for (float v : both) sum += double(v) * v, most = std::max(most, std::fabs(double(v)));
    std::vector<uint8_t> wav;
    const auto put = [&](uint32_t v, int bytes) {
      for (int i = 0; i < bytes; ++i) wav.push_back(uint8_t(v >> (8 * i)));
    };
    const auto tag = [&](const char* t) { wav.insert(wav.end(), t, t + 4); };
    const uint32_t size = uint32_t(both.size() * 2), hz = uint32_t(std::lround(rate));
    tag("RIFF"), put(36 + size, 4), tag("WAVE"), tag("fmt "), put(16, 4), put(1, 2), put(2, 2), put(hz, 4), put(hz * 4, 4), put(4, 2), put(16, 2), tag("data"), put(size, 4);
    for (float v : both) put(uint32_t(uint16_t(int16_t(std::lround(clamp(v, -1, 1) * 32767)))), 2);
    Json r = Json::object();
    r["seconds"] = double(both.size() / 2) / rate, r["rate"] = rate, r["peak"] = most, r["rms"] = both.empty() ? 0 : std::sqrt(sum / double(both.size()));
    if (a.has("path")) {
      const std::string path = a.text("path", "");
      std::ofstream f(path, std::ios::binary);
      if (!f) throw Error("cannot write " + path);
      f.write(reinterpret_cast<const char*>(wav.data()), std::streamsize(wav.size()));
      r["path"] = path;
    }
    if (a.text("encode", "") == "base64") r["wav_base64"] = io::base64(wav.data(), wav.size());
    return r;
  }

  // Starts a sound at a place, `ago` seconds before the end of this tick.
  void begin(const std::string& kind, Made&& made, V3 at, double after) {
    const double far = std::max(1., len(at - ear_));
    if (made.level - 20 * std::log10(far) < full_ - 85 || made.samples.empty()) return;
    // Air takes the high notes on the way.
    if (far > 8) {
      Filter air;
      air.set(Filter::Low, 18000 / (1 + far / 60), .7, rate_);
      for (float& v : made.samples) v = float(air(v));
    }
    Voice v;
    v.kind = kind, v.samples = std::move(made.samples), v.level = made.level, v.at = at, v.wait = (after + len(at - ear_) / pace_) * rate_;
    add(std::move(v));
  }
  double heard(const Voice& v) const { return v.about ? v.level : v.level - 20 * std::log10(std::max(1., len(v.at - ear_))); }
  void add(Voice&& v) {
    if (voices_.size() >= kVoices) {
      const auto faint = std::min_element(voices_.begin(), voices_.end(), [&](const Voice& a, const Voice& b) { return heard(a) < heard(b); });
      if (heard(*faint) >= heard(v)) return;
      voices_.erase(faint);
    }
    voices_.push_back(std::move(v));
  }
  // Where something is to the side of the ears, -1 left .. 1 right. Facing +z, left is +x.
  double side(V3 at) const {
    const double dx = at.x - ear_.x, dz = at.z - ear_.z, y = yaw_ * kPi / 180, across = -(std::cos(y) * dx - std::sin(y) * dz);
    return across / std::max(1., len(at - ear_));
  }

  void events(const Context& ctx, const Json& weather) {
    struct Told {
      double level;
      Cause cause;
      V3 at;
      double after;
    };
    std::vector<Told> told;
    const auto tell = [&](Cause c, V3 at, double after, double rough) { told.push_back({rough - 20 * std::log10(std::max(1., len(at - ear_))), std::move(c), at, after}); };
    const auto& steps = ctx.record("people.steps").items();
    if (!steps.empty() && steps.back()[0].number() < step_) step_ = 0;  // counted anew
    for (const Json& s : steps) {
      if (s.size() < 11 || s[0].number() <= step_) continue;
      step_ = s[0].number();
      Cause c;
      c.kind = "step", c.b = s[10].string(), c.speed = s[7].number(), c.size = clamp(s[8].number(), .05, 1);
      tell(c, {s[3].number(), s[4].number(), s[5].number()}, 0, 50);
    }
    const Json& bodies = ctx.record("physics.bodies");
    const auto body = [&](int id) -> const Json* {
      for (const Json& b : bodies.items())
        if (b.integer("id", -1) == id) return &b;
      return nullptr;
    };
    std::map<int, double> rests;
    for (const Json& h : ctx.record("physics.contacts").items()) {
      const std::string with = h.text("with", "ground");
      const int id = h.integer("body", -1);
      const double speed = h.num("speed", 0), blow = h.num("impulse", 0);
      const Json* b = body(id);
      if (with == "water" || speed < .25 || blow <= 0 || !b) continue;
      if (const auto last = touched_.find(id); last != touched_.end() && now_ - last->second < .06) continue;
      const Json& p = h.get("point");
      const V3 at{p[0].number(), p[1].number(), p[2].number()};
      Cause c;
      // What takes part in the blow, not all of what is behind it.
      c.kind = "hit", c.a = b->text("material", "wood"), c.speed = speed, c.mass = clamp(blow / speed, 1e-4, 1e7);
      const Json* other = with == "body" ? body(h.integer("id", -1)) : nullptr;
      c.b = other ? other->text("material", "wood") : with == "ground" ? underfoot(ctx, at.x, at.y, at.z) : with == "stone" ? "stone" : with == "person" || with == "animal" ? "flesh" : with == "aircraft" ? "metal" : "wood";
      rests[id] = now_;
      tell(c, at, clamp(h.num("after", 0), 0, 1), 66 + 10 * std::log10(std::max(1e-6, .5 * blow * speed)));
    }
    for (const auto& [id, t] : rests) touched_[id] = t;
    std::erase_if(touched_, [&](const auto& e) { return now_ - e.second > 1; });
    for (const Json& s : ctx.record("physics.splash").items()) {
      const double push = std::fabs(s[5].number());
      if (push < .02) continue;
      Cause c;
      c.kind = "splash", c.size = clamp(s[3].number(), .01, 20), c.mass = push, c.speed = 1;
      const double x = s[1].number(), z = s[2].number();
      tell(c, {x, ctx.height(clamp(x, 0, ctx.n - 1), clamp(z, 0, ctx.n - 1)) + ctx.depth(clamp(x, 0, ctx.n - 1), clamp(z, 0, ctx.n - 1)), z}, 0, 62 + 12 * std::log10(push));
    }
    std::stable_sort(told.begin(), told.end(), [](const Told& a, const Told& b) { return a.level > b.level; });
    if (told.size() > size_t(kNew)) told.resize(size_t(kNew));
    for (Told& t : told) begin(t.cause.kind, sound::make(t.cause, seed(ctx), rate_), t.at, t.after);

    const Json& flash = weather.get("flash");
    if (!flash.is_object()) return;
    const double struck = now_ - flash.num("age", 0);
    // While the leader still comes down the channel is not whole.
    if (flash.num("age", 0) < 0 || std::fabs(struck - struck_) < .1) return;
    struck_ = struck;
    std::vector<V3> channel;
    const Json &foot = flash.get("foot"), &top = flash.get("top");
    const V3 low{foot[0].number(), flash.flag("ground", true) ? foot[1].number() : top[1].number(), foot[2].number()}, high{top[0].number(), top[1].number(), top[2].number()};
    channel.push_back(high);
    if (flash.flag("ground", true)) {
      std::vector<V3> way;
      for (const Json& p : flash.get("trunk").items()) way.push_back({p[0].number(), p[1].number(), p[2].number()});
      std::sort(way.begin(), way.end(), [](V3 a, V3 b) { return a.y > b.y; });
      channel.insert(channel.end(), way.begin(), way.end());
    }
    channel.push_back(low);
    Thunder t = thunder(channel, ear_, pace_, seed(ctx), rate_);
    if (t.heard.samples.empty() || t.heard.level < full_ - 85) return;
    Voice v;
    v.kind = "thunder", v.samples = std::move(t.heard.samples), v.level = t.heard.level, v.about = true, v.at = (low + high) * .5;
    v.wait = std::max(0., t.first - flash.num("age", 0)) * rate_;
    add(std::move(v));
  }

  void mix(std::vector<float>& out) {
    const size_t count = out.size() / 2;
    if (!count) return;
    for (Voice& v : voices_) {
      if (v.wait >= double(count)) {
        v.wait -= double(count);
        continue;
      }
      double l, r;
      ears(side(v.at) * (v.about ? .4 : 1), l, r);
      const double k = loudness(heard(v), full_), l0 = v.left < 0 ? l * k : v.left, r0 = v.right < 0 ? r * k : v.right;
      size_t i = size_t(v.wait);
      v.wait = 0;
      for (; i < count && v.next < v.samples.size(); ++i, ++v.next) {
        const double u = double(i) / double(count), s = v.samples[v.next];
        out[i * 2] += float(s * (l0 + (l * k - l0) * u)), out[i * 2 + 1] += float(s * (r0 + (r * k - r0) * u));
      }
      v.left = l * k, v.right = r * k;
    }
    std::erase_if(voices_, [](const Voice& v) { return v.next >= v.samples.size(); });
  }

  // What runs on: its levels follow the wind, rain, water and fires about the ears.
  void beds(const Context& ctx, const Json& weather, std::vector<float>& out) {
    levels_.clear();
    const auto run = [&](Bed& bed, const char* name, Filter::Kind kind, double hz, double q, double level, double pan = 0, double spread = .6) {
      if (level > 0) {
        double& l = levels_.emplace(name, 0).first->second;
        l = std::max(l, level);
      }
      bed.run(out, kind, hz, q, level > 0 ? level : -1e3, full_, rate_, pan, spread);
    };
    const double x = clamp(ear_.x, 0, ctx.n - 1), z = clamp(ear_.z, 0, ctx.n - 1);
    double wind = 0, rain = 0;
    if (weather.is_object()) {
      wind = weather.num("wind_speed", 0);
      if (const Channel* w = ctx.find("weather.wind"); w && w->n == ctx.n && w->comps == 2) wind = std::hypot(w->cell(ctx.index(x, z))[0], w->cell(ctx.index(x, z))[1]);
      wind *= Gusts(weather).wind(x, z);
      if (const Channel* r = ctx.find("weather.rain"); r && r->n == ctx.n) {  // about the ear, as one drop is heard from some way off
        int cells = 0;
        for (int j = -4; j <= 4; j += 2)
          for (int i = -4; i <= 4; i += 2) rain += r->data[size_t(ctx.index(clamp(x + i, 0, ctx.n - 1), clamp(z + j, 0, ctx.n - 1)))], ++cells;
        rain /= cells;
      }
    }
    const double blows = wind > .4 ? 10 + 40 * std::log10(1 + wind) : 0;  // 34 dB in a breeze of 3 m/s, 58 in a gale of 15
    run(wind_, "wind", Filter::Low, 150 + 9 * wind, .7, blows), run(gale_, "wind", Filter::Band, 260 + 26 * wind, .7, blows - 5);
    run(howl_, "wind", Filter::Band, 430 + 22 * wind, 11, wind > 5 ? blows - 18 + 1.2 * std::min(wind - 5, 8.) : 0);
    const double falls = rain > .05 ? 42 + 13 * std::log10(rain) : 0;  // 42 dB at 1 mm/h, 64 at 50
    run(rain_, "rain", Filter::Band, 4200, .45, falls, 0, 1), run(drops_, "rain", Filter::Band, 900, .6, rain > 2 ? falls - 9 : 0, 0, 1);
    water(ctx, run);
    fires(ctx, run, out);
  }

  template <class Run>
  void water(const Context& ctx, Run& run) {
    const Channel *depth = ctx.find("hydro.depth"), *flow = ctx.find("hydro.current"), *foam = ctx.find("hydro.foam");
    double runs = 0, breaks = 0, pull = 0;
    if (depth && depth->n == ctx.n) {
      const int cx = int(std::lround(ear_.x)), cz = int(std::lround(ear_.z)), reach = int(kReachWater);
      for (int j = std::max(0, cz - reach); j <= std::min(ctx.n - 1, cz + reach); j += 2)
        for (int i = std::max(0, cx - reach); i <= std::min(ctx.n - 1, cx + reach); i += 2) {
          const int k = j * ctx.n + i;
          const double deep = depth->data[size_t(k)];
          if (deep < .03) continue;
          const V3 at{double(i), ctx.height(i, j) + deep, double(j)};
          const double d = std::max(1., len(at - ear_)), near = 4 / (d * d);
          const double speed = flow && flow->n == ctx.n && flow->comps == 2 ? std::hypot(flow->cell(k)[0], flow->cell(k)[1]) : 0, white = foam && foam->n == ctx.n ? clamp(foam->cell(k)[0], 0, 1) : 0;
          const double here = near * std::pow(std::max(0., speed - .15), 3), there = near * white;
          runs += here, breaks += there, pull += (here + there) * side(at);
        }
    }
    const double pan = runs + breaks > 0 ? pull / (runs + breaks) : 0;
    run(water_, "water", Filter::Band, 780, .5, runs > 1e-5 ? 46 + 10 * std::log10(runs) : 0, pan), run(surf_, "water", Filter::Low, 1500, .7, breaks > 1e-4 ? 52 + 10 * std::log10(breaks) : 0, pan);
  }

  // A fire roars low and even; what crackles is wood that bursts.
  template <class Run>
  void fires(const Context& ctx, Run& run, std::vector<float>& out) {
    std::set<int> burning;
    for (const Json& f : ctx.record("fire.fires").items()) {
      const double kw = f.num("kw", 0);
      const V3 at{f.num("x", 0), f.num("y", 0), f.num("z", 0)};
      const double far = std::max(1., len(at - ear_)), level = 44 + 10 * std::log10(std::max(.01, kw / 10)) - 20 * std::log10(far);
      const int id = f.integer("id", 0);
      if (f.num("out", -1) >= 0 || level < full_ - 70 || burning.size() >= 8) continue;
      burning.insert(id);
      auto& fire = fires_.try_emplace(id, uint32_t(id) * 40503u + 11).first->second;
      run(fire.roar, "fire", Filter::Low, 240, .7, level, side(at), .3);
      const double each = (3 + 5 * std::log10(1 + kw)) / rate_ * double(out.size() / 2);  // bursts in this block
      for (double left = each; left > 0; --left) {
        if (fire.dice() >= left) continue;
        const double hz = 1300 + fire.dice() * 3600, loud = loudness(level + 6 - 14 * fire.dice(), full_);
        const size_t from = size_t(fire.dice() * double(out.size() / 2)), count = size_t((.006 + .02 * fire.dice()) * rate_);
        // The rest of one that runs over the block goes on as a voice.
        Voice v;
        v.kind = "fire", v.about = true, v.at = at, v.level = level, v.wait = double(from);
        Filter band;
        band.set(Filter::Band, hz, 2.5, rate_);
        const double gain = 1 / std::sqrt(kPi / 2 * hz / 2.5 / (rate_ / 2) / 3);
        for (size_t i = 0; i < count; ++i) v.samples.push_back(float(band(fire.dice() * 2 - 1) * gain * std::exp(-5. * double(i) / double(count)) * loud / loudness(level, full_)));
        add(std::move(v));
      }
    }
    std::erase_if(fires_, [&](const auto& e) { return !burning.count(e.first); });
  }

  struct Burning {
    Bed roar;
    Rng dice;
    explicit Burning(uint32_t seed) : roar(seed), dice(seed * 31 + 7) {}
  };

  bool on_ = false;
  V3 ear_{0, 1.6, 0};
  double yaw_ = 0, rate_ = 48000, full_ = 80, keep_ = 0;
  double pace_ = kPace, now_ = 0, owed_ = 0, step_ = 0, struck_ = -1e9;
  uint32_t made_ = 0;
  std::vector<Voice> voices_;
  std::deque<float> kept_;
  std::map<int, double> touched_;  // when a body last struck something
  std::map<int, Burning> fires_;
  std::map<std::string, double> levels_;
  Bed wind_{1}, gale_{2}, howl_{3}, rain_{4}, drops_{5}, water_{6}, surf_{7};
};

}  // namespace
TESSERA_ENGINE(Sound, "sound")
}  // namespace tessera
