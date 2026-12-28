// Grime engine: spider webs, slime and dust. Webs hang in corners and moor
// living forms to what is about them, sway with them and tear; slime drips from
// what is slimy, lies on the ground and is smeared about by whoever goes
// there; dust lies on what is old until it is swept off.
//
// A surface grows old step by step in wear.cpp.
//
// Reads terrain.height, physics.bodies, physics.poses, fauna.joints, fauna.spits and what
// stands in the world. Writes grime.wear, grime.worn, grime.film, grime.webs, grime.threads, grime.cobwebs (and their fine ones),
// grime.web_rows, grime.stirs, grime.stirred, grime.strings,
// grime.snaps, grime.marks, grime.marked, grime.window, grime.mire, grime.pulls,
// grime.acid, grime.acid_window, grime.acid_drops, grime.bubbles, grime.fumes, grime.burns.
#include <map>
#include <tuple>
#include <utility>

#include "grime.hpp"
#include "wear.hpp"

namespace tessera {
namespace {

using namespace grime;

class Grime : public Engine {
 public:
  std::string name() const override { return "grime"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = name(), d["version"] = kVersion;
    d["summary"] = "What gathers on things left alone: cobwebs in corners, threads that moor living forms to their surroundings and tear when they are drawn out, slime that drips, lies and is smeared about, and dust with the tracks in it.";
    d["reads"] = Json::list<std::string>({"weather.state", "people.agents", "fauna.animals", "terrain.height", "physics.bodies", "physics.poses", "fauna.joints", "fauna.spits", "settlement.sites","settlement.rooms", "stone.instances", "stone.face"});
    declare(d, R"J({
      "grime.webs":{"kind":"list","for":"host","holds":{"id":"from grime.web","of":"the body in physics.bodies that it moors, 0 for none","lines":"pieces of thread","torn":"how many of them have parted","fine":"finer threads between them","least":"[x,y,z] m, corner of the box about it","most":"[x,y,z] m"},
        "when":"after each operation, and once a second while threads part"},
      "grime.threads":{"kind":"table","for":"host","holds":["x, m","y, m","z, m","radius, m; 0 for a piece that has parted","x of its other end, m","y","z","radius there, m","0 fresh silk .. 0.9 old and dusty"],
        "when":"each tick while a web moves; the same piece stays in the same row until a web is added or removed"},
      "grime.cobwebs":{"kind":"table","for":"host","holds":["x, m","y, m","z, m","radius, m; 0 for a piece that has parted","x of its other end, m","y","z","radius there, m","0 fresh silk .. 0.9 old and dusty"],
        "when":"as grime.threads, for the webs that moor no body"},
      "grime.threads_fine":{"kind":"table","for":"host","holds":["row of grime.threads it hangs from","0..1, how far along that piece","row it goes to","0..1, how far along that","radius, m","its own length, m"],
        "when":"when a web with `dense` is added or removed. A fine thread goes with the two pieces it is tied to and sags by what it is longer than the way between. Where one of them has parted, or it is drawn beyond 2.2 of its length, it hangs from the other (the first, if both are left) by 0.6 of its length; where both have, it is gone"},
      "grime.cobwebs_fine":{"kind":"table","for":"host","holds":["row of grime.cobwebs it hangs from","0..1, how far along that piece","row it goes to","0..1, how far along that","radius, m","its own length, m"],"when":"as grime.threads_fine"},
      "grime.web_rows":{"kind":"table","for":"host","holds":["id","1 if it moors a body: its rows are in grime.threads, else 0: in grime.cobwebs","its first row","how many","its first fine thread","how many"],"when":"when a web is added or removed"},
      "grime.stirs":{"kind":"table","for":"host","holds":["1 for rows of grime.threads, 0 of grime.cobwebs","first row","how many"],"when":"each tick, the webs that moved in it; none while all are still"},
      "grime.stirred":{"kind":"table","for":"host","holds":["x, m","y, m","z, m","radius, m; 0 for a piece that has parted","x of its other end, m","y","z","radius there, m","0 fresh silk .. 0.9 old and dusty"],"when":"the rows that grime.stirs lists, one web after another, so that a host need not take the whole tables again"},
      "grime.strings":{"kind":"table","for":"host","holds":["x, m","y, m","z, m","radius, m","x of its other end, m","y","z","radius there, m","1 for slime"],
        "when":"each tick while something drips; strings first, then drops that fall, then empty rows"},
      "grime.worn":{"kind":"list","for":"engines","holds":{"id":"from grime.wear","shown":"true for the one that grime.wear holds","material":"id","face":"wall | floor","size":"m to a side","cells":"to a side","years":"gone by","steps":"in which they were worked out","bare":"0..1 of it that has lost its skin","cracks":"m of them","dirt":"0..1, mean","rust":"0..1, mean","lime":"0..1, mean","moss":"0..1, mean","wet":"0..1, mean"},"when":"after grime.wear"},
      "grime.wear":{"kind":"table","for":"engines","holds":["1 while the skin is on, 0 bare","0..1, how deep it is eaten","m to the edge of the nearest crack, below 0 within it, never more than three cells","0..1 dirt","0..1 rust","0..1 lime","0..1 moss","0..1 wet","0..1 bleached"],"when":"after grime.wear, the last surface asked for: a row for each cell, along it first, from the top down"},
      "grime.film":{"kind":"table","for":"engines","holds":["id of the slimy body","m, thickness that looks full","m, thickness of the film on its skin there"],"when":"twice a second while a body is slimy; 576 rows for each: rounds of 24 cells about its longest axis, from its left over its back, from the hind end to the head"},
      "grime.snaps":{"kind":"list","for":"host","holds":{"at":"[x,y,z] m","web":"id","body":"the one that tore it, 0 for none"},"when":"in the tick in which threads part, else absent"},
      "grime.marks":{"kind":"table","for":"host","holds":["slime on the ground, m thick","0..1, how much of the dust is swept off"],"when":"up to five times a second while grime.window is on and something changed, x running fastest"},
      "grime.marked":{"kind":"table","for":"host","holds":["first cell of grime.marks along x","first along z","how many along x","how many along z"],"when":"in the tick in which grime.marks is laid out anew: the pieces of it that are other than before, given that what was in sight already stays at its place on the ground; none in other ticks"},
      "grime.mire":{"kind":"table","for":"engines","holds":["id of an upright body","m of slime under it","m/s, the fastest it can walk there"],"when":"each tick, for those who stand in slime"},
      "grime.pulls":{"kind":"table","for":"host","holds":["x of where a string comes out of the slime on the ground, m","y","z","m, its radius at both ends; 0 for none","x of its end on the sole, m","y","z","0..1, radius of its neck against that of its ends","0..1, how far it has drawn back since it parted, 0 while it is whole","id of the body","0 left foot, 1 right"],"when":"each tick for bodies whose soles are given by grime.feet, as many rows each time"},
      "grime.acid":{"kind":"table","for":"host","holds":["acid on the ground, m deep","m of the ground eaten away"],"when":"while acid works, ten times a second, x running fastest; cells are those of grime.acid_window. The ground that bodies stand on keeps its height"},
      "grime.acid_window":{"kind":"table","for":"host","holds":["least x of grime.acid, m","least z, m","size of its cells, m","cells to a side"],"when":"with grime.acid"},
      "grime.acid_moved":{"kind":"table","for":"host","holds":["first cell of grime.acid along x","first along z","how many along x","how many along z"],"when":"in the tick in which grime.acid is laid out anew: the piece of it that may be other than before; none in other ticks"},
      "grime.acid_drops":{"kind":"table","for":"host","holds":["x, m","y","z","m/s along x","along y","along z","radius, m"],"when":"each tick once acid was spat"},
      "grime.bubbles":{"kind":"table","for":"host","holds":["x, m","y of the surface it sits on, m","z","radius, m","0..1 of its life; it grows, and bursts at 1"],"when":"each tick once acid was spat"},
      "grime.fumes":{"kind":"table","for":"host","holds":["x, m","y","z","radius, m","0..1, how thick"],"when":"each tick once acid was spat"},
      "grime.burns":{"kind":"list","for":"host","holds":{"body":"the upright body that acid hit","at":"[x,y,z] m","volume":"m3"},"when":"in the tick in which it hits, else absent"},
      "grime.window":{"kind":"table","for":"host","holds":["least x of grime.marks, m","least z, m","size of its cells, m","cells to a side","0..1, how thick dust lies on all that faces up"],"when":"with grime.marks"}})J");
    d["presents"] = true;
    Json& o = d["ops"];
    o["reset"] = op_spec("Clean everything.", Json::object());
    o["web"] = op_spec("Hang a web. With `of` it moors a body: fans of threads run from places on its skin to what stands about it, some torn ones hang loose and some lie over its skin; they go with the body and with the motion of the form in it, and part when they are drawn out too far. With `at` it is a cobweb in the corner there: threads to the sides, an irregular net between them, lines down to the ground. Bodies that go through it push it aside, tear it and drag what sticks to them: much of it stays on whoever walks upright, for some twenty seconds or more; wind and the wake of whatever goes by stir it, and a strong gust tears it. While grime.window follows a body only webs within 24 m of that one stir in the air, and those far off are worked in longer steps. With `dense` many finer threads run through it, that go with the others. Returns {id, lines, fine}, id 0 where there is no corner.",
                         Json::parse(R"J({"of":"id of a physics body","at":"[x,y,z] m, in the open near a corner","reach":"m, how far its threads go; default 1.5, or the size of the body","count":"moorings to try, default 12","over":"threads that lie over its skin, default 3","rise":"-1..1: whether moorings go up or down, default 0.3","thick":"m, radius of a thread; by default it grows with the reach","strength":"by what share a thread is drawn out before it parts, default 0.3","gale":"m/s of air across a fresh thread at which it parts, old ones at less, default 7","dense":"0..40 fine threads for each piece of the others, default 0","old":"0..1: dusty, slack and torn, default 0.2","seed":"number"})J"));
    o["age"] = op_spec("Let years go by: dust settles on all that faces up, and cobwebs grow in the corners of what stands within a circle.",
                       Json::parse(R"J({"years":"0..1000","x":"m, middle of the circle, default the map's","z":"m","radius":"m, default 20","height":"m above the ground up to which corners are looked for, default 5","webs":"at most how many, default by the years and the circle","reach":"m, of the largest of them, default 1.6","gale":"as for web, default 7","thick":"m, radius of a thread, by default it grows with the reach","dense":"as for web, default 0","seed":"number"})J"));
    o["wear"] = op_spec("Let a surface grow old. It begins as it was made and is worked out step by step, each step from what the one before it left: damp gets in, water runs down and carries dirt, rust and lime from one place to another, cracks go on, skin that has had enough comes off, what is bare is eaten, rusts and grows over. Asked again with its id it goes on from there, in another room if need be. The square repeats without a seam. Lays it out in grime.wear; render.texture draws it.",
                        Json::parse(R"J({"id":"a surface to go on with, or to lay out again when nothing else is given; omit for a new one","material":"concrete | plaster | stone | wood | steel, default concrete","face":"wall | floor (level, as a table top), default wall","size":"m to a side, 0.1..200, default 4","cells":"to a side, 32..1024, default 256","tall":"m of itself that it bears, default its size, 0.2 for a floor","load":"kPa that it bears besides, default 0","damp":"0..1 of the room, default 0.5","open":"0..1 to rain, sun and frost, default 0.3","dust":"0..1, default 0.5","years":"that go by","hours":"in place of years","steps":"to do it in, 1..2000; by default a minute each for hours, a year each for a hundred years, ten for a thousand","seed":"default 1","remove":"bool, with an id or for all"})J"));
    o["slime"] = op_spec("Make a body slimy. Slime is a thick fluid here: it oozes from the skin, creeps down it by its weight where the film is thick enough to give, gathers below, and what the underside cannot bear goes into strings that thin, part and drop, or runs off where the body meets the ground. There it spreads by the same law and dries. No more lands than came. Where the body crawls or rolls it leaves a trail. Called again it starts anew.",
                         Json::parse(R"J({"of":"id of a physics body","much":"0..1, default 0.6","drips":"strings, default 6","thick":"m, radius of the thickest string, by default it grows with the body","pool":"m, size of the patches that lie under it already, by default from its size and height; 0 for none","seed":"number"})J"));
    o["spill"] = op_spec("Put slime on the ground.", Json::parse(R"({"x":"m","z":"m","radius":"m, default 0.5","depth":"m, default 0.01"})"));
    o["acid"] = op_spec("Throw acid: it breaks into drops, spreads where it falls and eats into the ground until it is used up, with bubbles and fumes. fauna.provoke makes living forms spit it.", Json::parse(R"({"at":"[x,y,z] m","velocity":"[x,y,z] m/s, default nought","volume":"m3, 0.00001..10, default 0.003"})"));
    o["feet"] = op_spec("Tell where the soles of an upright body are, each tick or so, so that slime is drawn up by them in strings.", Json::parse(R"({"body":"id","left":"[x,y,z] m","right":"[x,y,z] m"})"));
    o["window"] = op_spec("Give the slime and the swept dust about a place or a body as a fine field for hosts, in grime.marks.", Json::parse(R"({"follow":"id of a physics body it goes with","x":"m","z":"m","size":"m, 4..100, default 48","remove":"bool"})"));
    o["remove"] = op_spec("Take webs away, or let a body dry.", Json::parse(R"({"web":"id, 0 for all","of":"id of a body that is slimy no more"})"));
    o["stats"] = op_spec("Counts of threads, torn ones, strings and drops, and where the slime is, m3: came_m3 is all of on_skin_m3, strings_m3, falling_m3, lying_m3, dried_m3 and elsewhere_m3, which fell on what is not the ground. The same for acid; eaten_m3 is what it took of the ground.", Json::object());
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    Json out = Json::object();
    around_.look(ctx);
    if (op == "reset") {
      filmed_ = -1, webs_.clear(), ++webs_.version, slime_.clear(), mire_.clear(), acid_.clear(), worn_.clear(), now_ = 0, listed_ = -1;
      for (const char* t : {"grime.wear", "grime.film", "grime.threads", "grime.cobwebs", "grime.threads_fine", "grime.cobwebs_fine", "grime.web_rows", "grime.stirs", "grime.stirred", "grime.strings", "grime.marks", "grime.marked", "grime.window", "grime.mire", "grime.pulls", "grime.acid", "grime.acid_window", "grime.acid_drops", "grime.acid_moved", "grime.bubbles", "grime.fumes"}) ctx.tables.erase(t);
      ctx.records.erase("grime.snaps"), ctx.records.erase("grime.burns"), ctx.records.erase("grime.worn");
    } else if (op == "web") {
      out = webs_.add(ctx, around_, a);
    } else if (op == "wear") {
      return wear(ctx, a);
    } else if (op == "age") {
      out = age(ctx, a);
    } else if (op == "slime") {
      out = slime_.add(ctx, around_, a);
    } else if (op == "spill") {
      if (!a.has("x") || !a.has("z")) throw Error("spill needs x and z");
      const double x = number(a, "x", 0, 0, ctx.n - 1), z = number(a, "z", 0, 0, ctx.n - 1), r = number(a, "radius", .5, .05, 50), deep = number(a, "depth", .01, .0005, .1);
      slime_.spill(x, z, r, deep);
    } else if (op == "acid") {
      const V3 at = triple(a.get("at"), "at"), v = a.has("velocity") ? triple(a.get("velocity"), "velocity") : V3{};
      acid_.spit(at, v, number(a, "volume", .003, 1e-5, 10));
      return out;
    } else if (op == "feet") {
      const Around::Thing* t = around_.find(a.integer("body", 0));
      if (!t || !t->upright) throw Error("feet needs an upright body");
      const V3 left = triple(a.get("left"), "left"), right = triple(a.get("right"), "right");
      mire_.feet(t->id, left, right);
      return out;
    } else if (op == "window") {
      if (a.has("follow") && !around_.find(a.integer("follow", 0))) throw Error("no body " + std::to_string(a.integer("follow", 0)));
      out = slime_.window(ctx, a);
      if (a.flag("remove", false)) ctx.tables.erase("grime.marks"), ctx.tables.erase("grime.marked"), ctx.tables.erase("grime.window");
    } else if (op == "remove") {
      if (!a.has("web") && !a.has("of")) throw Error("remove needs a web or a body `of`");
      out["removed"] = a.has("web") ? webs_.remove(a.integer("web", 0)) : slime_.remove(a.integer("of", 0));
    } else if (op == "stats") {
      out = slime_.told(around_), acid_.told(out);
      int lines = 0, torn = 0, count = 0;
      const Json all = webs_.told();
      for (const Json& w : all.items()) lines += w.integer("lines", 0), torn += w.integer("torn", 0), ++count;
      out["webs"] = count, out["lines"] = lines, out["torn"] = torn;
      return out;
    } else throw Error("grime has no op '" + op + "'");
    lay(ctx), slime_.publish(ctx);
    return out;
  }

  bool tick(Context& ctx, double dt) override {
    ctx.records.erase("grime.snaps");
    if (auto t = ctx.tables.find("grime.marked"); t != ctx.tables.end()) t->second.data.clear();
    const auto spits = ctx.records.find("fauna.spits");
    if (webs_.empty() && slime_.empty() && acid_.empty() && spits == ctx.records.end()) return false;
    dt = std::min(dt, .25), now_ += dt;
    around_.look(ctx);
    if (spits != ctx.records.end())
      for (const Json& s : spits->second.items()) acid_.spit(triple(s.get("at"), "at"), triple(s.get("velocity"), "velocity"), s.num("volume", 0));
    std::vector<Snap> snaps;
    // In one step of the host's rate or in several.
    const int parts = std::max(1, int(std::ceil(dt / .07)));
    Draught air(ctx);
    air.people(ctx);
    for (const Around::Thing& t : around_.things())
      if (t.stirs()) air.add(t.solid.p, t.velocity, std::min({t.solid.half.x, t.solid.half.y, t.solid.half.z}), t.solid.half.y + (t.upright ? t.solid.half.x : 0), t.id);
    const Around::Thing* on = slime_.follows() ? around_.find(slime_.follows()) : nullptr;
    for (int k = 0; k < parts; ++k) webs_.step(ctx, around_, air, on ? &on->solid.p : nullptr, dt / parts, now_, snaps), slime_.step(ctx, around_, air, dt / parts, now_), acid_.step(ctx, around_, air, dt / parts);
    mire_.step(ctx, around_, slime_, dt);
    acid_.publish(ctx, on ? on->solid.p.x : ctx.n / 2., on ? on->solid.p.z : ctx.n / 2.);
    if (!snaps.empty()) {
      Json all = Json::array();
      for (const Snap& s : snaps) {
        Json j = Json::object();
        j["at"] = list(s.at), j["web"] = s.web, j["body"] = s.body;
        all.push(std::move(j));
      }
      ctx.records["grime.snaps"] = std::move(all), ctx.touch("grime.snaps"), told_ = true;
    }
    const bool moved = lay(ctx);
    return moved || slime_.dripping() || !acid_.empty();
  }

  void present(Context& ctx, Scene& scene) override {
    if (scene.wants("grime.webs") && !webs_.empty()) {
      Mesh m;
      m.name = "grime.webs", m.material = {.45f, 0, .5f, .5f};
      std::vector<float> all;
      for (const bool moored : {false, true}) {
        std::vector<float> rows, fine;
        webs_.rows(rows, moored), webs_.fine(fine, moored), lay_fine(rows, fine, all);
        all.insert(all.end(), rows.begin(), rows.end());
      }
      tubes(all, false, m);
      if (!m.indices.empty()) scene.add(std::move(m));
    }
    if (scene.wants("grime.strings")) {
      Mesh m;
      m.name = "grime.strings", m.material = {.1f, 0, 0, .5f};
      std::vector<float> rows;
      slime_.rows(rows), mire_.pieces(rows), tubes(rows, true, m);
      m.film.assign(m.positions.size() / 3, 1.f);
      if (!m.indices.empty()) scene.add(std::move(m));
    }
    if (scene.wants("grime.pools")) slime_.pools(ctx, scene);
    if (scene.wants("grime.acid") || scene.wants("grime.acid_drops")) acid_.present(ctx, scene);
  }

  Json save(const Context&) const override {
    Json s = Json::object();
    Json worn = Json::array();
    for (const auto& [id, w] : worn_) worn.push(Json::list(std::vector<Json>{Json(id), w.save()}));
    s["worn"] = std::move(worn);
    s["webs"] = webs_.save(), s["slime"] = slime_.save(), s["mire"] = mire_.save(), s["acid"] = acid_.save(), s["now"] = now_;
    std::vector<double> faces;
    for (const auto& [id, yaw] : around_.headings()) faces.insert(faces.end(), {double(id), yaw});
    s["faces"] = Json::list(faces);
    return s;
  }
  void load(Context& ctx, const Json& s) override {
    worn_.clear();
    for (const Json& j : s.get("worn").items()) worn_.emplace(int(j[0].number()), Wear::load(j[1]));
    if (worn_.empty()) ctx.records.erase("grime.worn"), ctx.tables.erase("grime.wear");
    else lay_worn(ctx, worn_.rbegin()->first);
    webs_.load(s.get("webs")), slime_.load(s.get("slime")), mire_.load(s.get("mire")), acid_.load(s.get("acid")), now_ = s.num("now", 0), listed_ = now_ - 1, filmed_ = -1;
    around_ = {}, face(s.get("faces")), around_.look(ctx), told_ = true, lay(ctx), slime_.publish(ctx);
  }

 private:
  Around around_;
  Webs webs_;
  Slimes slime_;
  Mire mire_;
  Acids acid_;
  std::map<int, Wear> worn_;
  double now_ = 0, listed_ = -1, filmed_ = -1;
  uint32_t laid_ = 0;
  bool told_ = false;  // the list is out of date

  void face(const Json& all) {
    for (size_t i = 0; i + 1 < all.size(); i += 2) around_.face(int(all[i].number()), all[i + 1].number());
  }

  void lay_worn(Context& ctx, int shown) {
    Json all = Json::array();
    for (const auto& [id, w] : worn_) {
      Json j = w.told();
      j["id"] = id, j["shown"] = id == shown, all.push(std::move(j));
    }
    ctx.records["grime.worn"] = std::move(all), ctx.touch("grime.worn");
    Table& t = ctx.tables["grime.wear"];
    t.comps = Wear::kComps, t.data.clear();
    if (const auto it = worn_.find(shown); it != worn_.end()) it->second.rows(t.data);
  }

  Json wear(Context& ctx, const Json& a) {
    const int asked = a.integer("id", 0);
    const auto it = worn_.find(asked);
    if (asked && it == worn_.end()) throw Error("no worn surface " + std::to_string(asked));
    if (a.flag("remove", false)) {
      const size_t had = worn_.size();
      asked ? void(worn_.erase(it)) : worn_.clear();
      Json out = Json::object();
      out["removed"] = int(had - worn_.size());
      if (worn_.empty()) ctx.records.erase("grime.worn"), ctx.tables.erase("grime.wear");
      else lay_worn(ctx, worn_.rbegin()->first);
      return out;
    }
    int id = asked;
    if (asked) {
      for (const char* k : {"material", "face", "size", "cells", "tall", "seed"})
        if (a.has(k)) throw Error(std::string(k) + " of a surface stays as it was made");
      if (a.has("years") || a.has("hours")) it->second.age(a);
    } else {
      if (worn_.size() >= 64) throw Error("64 worn surfaces at the most");
      Wear w(a);
      w.age(a), id = worn_.empty() ? 1 : worn_.rbegin()->first + 1, worn_.emplace(id, std::move(w));
    }
    lay_worn(ctx, id);
    Json out = worn_.at(id).told();
    out["id"] = id;
    return out;
  }

  bool lay(Context& ctx) {
    if (now_ >= filmed_ + .5 || now_ < filmed_) {
      filmed_ = now_;
      std::vector<float> rows;
      slime_.film(rows);
      if (!rows.empty() || ctx.tables.count("grime.film")) {
        Table& t = ctx.tables["grime.film"];
        t.comps = 3, t.data = std::move(rows);
      }
    }
    if (slime_.dripping() || ctx.tables.count("grime.strings")) {
      Table& t = ctx.tables["grime.strings"];
      t.comps = kRow, t.data.clear(), slime_.rows(t.data);
    }
    if (mire_.draws()) {
      Table& t = ctx.tables["grime.pulls"];
      t.comps = kPull, t.data.clear(), mire_.rows(t.data);
    }
    const bool other = laid_ != webs_.version;
    if (!other && webs_.empty() && !told_) return false;
    if (other) {
      for (const bool moored : {true, false}) {
        const std::string name = moored ? "grime.threads" : "grime.cobwebs";
        Table &t = ctx.tables[name], &f = ctx.tables[name + "_fine"];
        t.comps = kRow, t.data.clear(), webs_.rows(t.data, moored);
        f.comps = kFine, f.data.clear(), webs_.fine(f.data, moored);
      }
      Table& plan = ctx.tables["grime.web_rows"];
      plan.comps = 6, plan.data.clear(), webs_.plan(plan.data);
    }
    Table &which = ctx.tables["grime.stirs"], &rows = ctx.tables["grime.stirred"];
    which.comps = 3, which.data.clear(), rows.comps = kRow, rows.data.clear();
    webs_.moved(ctx.tables["grime.threads"].data, ctx.tables["grime.cobwebs"].data, which.data, rows.data), webs_.calm();
    laid_ = webs_.version;
    const bool moved = other || !which.data.empty(), tell = std::as_const(ctx).record("grime.webs").size() != webs_.count() || (told_ && now_ >= listed_ + 1);
    // The list is told anew once a second at most while threads part.
    if (tell) ctx.records["grime.webs"] = webs_.told(), ctx.touch("grime.webs"), listed_ = now_, told_ = false;
    return moved || tell;
  }

  Json age(Context& ctx, const Json& a) {
    const double years = number(a, "years", 20, 0, 1000), x = number(a, "x", ctx.n / 2., 0, ctx.n), z = number(a, "z", ctx.n / 2., 0, ctx.n), radius = number(a, "radius", 20, .5, 500), high = number(a, "height", 5, .2, 500), reach = number(a, "reach", 1.6, .1, 50), gale = number(a, "gale", 7, .1, 200), dense = number(a, "dense", 0, 0, 40);
    const int most = a.integer("webs", int(std::min(300., years * radius * .05)));
    if (most < 0 || most > 1000) throw Error("webs must be 0..1000");
    const double old = 1 - std::exp(-years / 30);
    slime_.dust(1 - std::exp(-years / 25));
    Rng r(uint32_t(a.integer("seed", 17)));
    std::vector<V3> had;
    int made = 0;
    for (int k = 0; k < most * 60 && made < most; ++k) {
      // Low down more often than high up.
      const double q = r() * 2 * M_PI, far = radius * std::sqrt(r());
      V3 at{x + far * std::cos(q), 0, z + far * std::sin(q)};
      if (at.x < 1 || at.z < 1 || at.x > ctx.n - 2 || at.z > ctx.n - 2) continue;
      at.y = ctx.height(at.x, at.z) + .1 + high * r() * r();
      // A corner: sides near by to two ways that are not opposite.
      const V3 ways[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
      double d[6];
      int near = 0;
      for (int i = 0; i < 6; ++i) d[i] = around_.ray(ctx, at, ways[i], reach);
      if (d[0] < .01 || d[1] < .01) continue;  // within something
      for (int i = 0; i < 6; i += 2) near += std::min(d[i], d[i + 1]) < reach * .7;
      if (near < 2) continue;
      bool clear = true;
      for (const V3& o : had) clear = clear && len(o - at) > reach * .8;
      if (!clear) continue;
      const double size = reach * (.45 + .55 * r());
      // Into the corner, but not against its sides.
      for (int i = 0; i < 3; ++i) {
        const double *e = &d[i * 2], gap = std::min(e[0], e[1]), to = gap - size * (.25 + .2 * r());
        if (std::isfinite(gap) && to > 0) at = at + ways[e[0] < e[1] ? i * 2 : i * 2 + 1] * to;
      }
      if (webs_.corner(ctx, around_, at, size, std::min(1., old * (.6 + .8 * r())), r, a.has("thick") ? number(a, "thick", 0, 1e-5, 1) : .0002 + .0001 * size, gale, dense).has("id")) had.push_back(at), ++made;
    }
    told_ = true;
    Json out = Json::object();
    out["webs"] = made, out["dust"] = slime_.dust();
    return out;
  }
};

TESSERA_ENGINE(Grime, "grime")

}  // namespace
}  // namespace tessera
