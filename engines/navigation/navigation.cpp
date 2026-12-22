// Navigation engine: mover-typed traversal costs, shortest paths, reachability and shared flow fields.
// Reads terrain.height, hydro.depth, sand.depth, settlement.sites, settlement.edge,
// settlement.bridges, stone.instances, physics.bodies, fauna.animals. Writes navigation.blocked, navigation.cost.
#include <algorithm>
#include <cmath>

#include "tessera/kernel.hpp"

namespace tessera {
namespace {

class Navigation : public Engine {
 public:
  std::string name() const override { return "navigation"; }

  Json describe() const override {
    Json d = Json::object();
    d["name"] = "navigation";
    d["version"] = kVersion;
    d["summary"] = "Mover-typed traversal cost grid from terrain, roads, bridges, sand, water, buildings, large stones, bodies that lie about and herds; shortest paths, reachability and shared flow fields.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "hydro.depth", "sand.depth", "settlement.sites", "settlement.edge", "settlement.bridges", "stone.instances", "stone.face", "fire.fires", "physics.bodies", "fauna.animals"});
    declare(d, R"J({
      "navigation.blocked":{"kind":"channel","for":"host","holds":["1 where the mover asked for cannot stand, else 0"],"range":[0,1],
        "when":"navigation.build and world.refresh"},
      "navigation.cost":{"kind":"channel","for":"host","holds":["cost of a metre against open ground at 1; 0 where blocked"],"range":[0,null],
        "when":"with navigation.blocked"}})J");
    d["movers"] = Json::list(nav::mover_ids());
    d["presents"] = false;
    const char* rules = R"("mover":"foot|hoof|paw|wader, default foot","max_step":"highest climb between cells, default by mover","max_depth":"deepest wadeable water, default by mover","diagonal":"8-way moves, default true")";
    Json& o = d["ops"];
    o["build"] = op_spec("Rebuild the walkable and traversal cost grids (also done by every query).", Json::parse(std::string("{") + rules + "}"));
    o["path"] = op_spec("Lowest-cost walkable path, preferring roads and bridges for foot movers.", Json::parse(std::string(R"({"from":"[x,z]","to":"[x,z]","slope_cost":"extra cost per metre climbed, default by mover",)") + rules + "}"));
    o["reach"] = op_spec("Which points can be reached from a start.", Json::parse(std::string(R"({"from":"[x,z]","points":"[[x,z],...]",)") + rules + "}"));
    o["flow"] = op_spec("Build a shared flow field towards a single goal and optionally sample headings at query points.", Json::parse(std::string(R"({"to":"[x,z]","at":"optional [[x,z],...] points to sample","slope_cost":"extra cost per metre climbed, default by mover",)") + rules + "}"));
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    std::string mover_id = a.text("mover", "foot");
    const nav::Mover* mover = nav::mover_of(mover_id);
    if (!mover) throw Error("unknown mover '" + mover_id + "' (foot, hoof, paw, wader)");
    double step = a.num("max_step", mover->max_step);
    double wade = a.num("max_depth", mover->max_depth);
    double slope_cost = a.num("slope_cost", mover->slope_cost);
    bool diagonal = a.flag("diagonal", true);
    if (!(step > 0 && step <= 20)) throw Error("max_step must be in (0, 20]");
    if (!(wade >= 0 && wade <= 20)) throw Error("max_depth must be in [0, 20]");
    if (!(slope_cost >= 0 && slope_cost <= 50)) throw Error("slope_cost must be in [0, 50]");

    if (op != "build" && op != "reset" && op != "path" && op != "reach" && op != "flow")
      throw Error("navigation has no op '" + op + "'");

    build(ctx, *mover, wade);
    if (op == "build" || op == "reset") {
      Json r = Json::object();
      r["mover"] = mover->id;
      r["blocked_cells"] = int(std::count(field_.blocked.begin(), field_.blocked.end(), 1));
      return r;
    }
    auto point = [&](const char* key) {
      const Json& p = a.get(key);
      if (!p.is_array() || p.size() < 2) throw Error(std::string(key) + " must be [x,z]");
      return ctx.index(p[0].number(), p[1].number());
    };
    // A goal inside something is taken as the nearest place to stand.
    auto goal_of = [&](const char* key) {
      int k = point(key);
      double x, z;
      if (field_.blocked[size_t(k)] && nav::nearest_free(field_, k % ctx.n, k / ctx.n, x, z, 8)) k = ctx.index(x, z);
      return k;
    };
    if (op == "path") {
      int from = point("from"), to = goal_of("to");
      auto prev = nav::search_cost(field_, from, to, step, diagonal, slope_cost);
      Json r = Json::object();
      r["mover"] = mover->id;
      r["found"] = prev[size_t(to)] >= 0;
      Json path = Json::array();
      double length = 0, total_cost = 0;
      if (prev[size_t(to)] >= 0) {
        auto cells = trace_path(prev, from, to);
        for (size_t i = 0; i < cells.size(); ++i) {
          int k = cells[i];
          int x = k % ctx.n, z = k / ctx.n;
          path.push(Json::list(std::vector<double>{double(x), double(field_.level[size_t(k)]), double(z)}));
          if (i) {
            int pk = cells[i - 1];
            double seg = std::hypot(x - pk % ctx.n, z - pk / ctx.n);
            length += seg;
            double cc = field_.cost[size_t(k)] > 0.f ? double(field_.cost[size_t(k)]) : 1.0;
            total_cost += seg * cc + slope_cost * std::max(0.f, field_.level[size_t(k)] - field_.level[size_t(pk)]);
          }
        }
      }
      r["points"] = path;
      r["length"] = length;
      r["cost"] = total_cost;
      if (field_.blocked[size_t(from)]) r["note"] = "start is blocked (water, building or stone)";
      return r;
    }
    if (op == "reach") {
      int from = point("from");
      auto prev = nav::search_cost(field_, from, -1, step, diagonal, 0);
      Json r = Json::object(), list = Json::array();
      int count = 0;
      for (const auto& p : read_path(a.get("points"))) {
        bool ok = prev[size_t(ctx.index(p.x, p.z))] >= 0;
        list.push(ok);
        count += ok;
      }
      r["mover"] = mover->id;
      r["reachable"] = list;
      r["count"] = count;
      return r;
    }
    if (op == "flow") {
      int goal = goal_of("to");
      nav::FlowField ff = nav::build_flow(field_, goal, step, slope_cost);
      int reached = 0;
      for (float d : ff.dist)
        if (d < 1e20f) ++reached;
      Json r = Json::object();
      r["mover"] = mover->id;
      r["goal"] = Json::list(std::vector<double>{double(goal % ctx.n), double(goal / ctx.n)});
      r["reachable_cells"] = reached;
      if (a.has("at")) {
        Json samples = Json::array();
        for (const auto& p : read_path(a.get("at"))) {
          double dx = 0, dz = 0;
          bool ok = nav::sample_flow(ff, p.x, p.z, dx, dz);
          size_t k = size_t(ctx.index(p.x, p.z));
          Json s = Json::object();
          s["reachable"] = ff.dist[k] < 1e20f;
          s["dir"] = Json::list(std::vector<double>{ok ? dx : 0.0, ok ? dz : 0.0});
          if (ff.dist[k] < 1e20f) s["cost"] = double(ff.dist[k]);
          samples.push(s);
        }
        r["samples"] = samples;
      }
      return r;
    }
    throw Error("navigation has no op '" + op + "'");
  }

 private:
  nav::CostField field_;

  void build(Context& ctx, const nav::Mover& mover, double wade) {
    field_ = nav::build_cost(ctx, mover, wade);
    // Better around a herd or something that rolls than through it.
    for (const nav::Rover& o : nav::rovers(ctx, true)) {
      const double r = o.radius + 1;
      for (int z = std::max(0, int(std::ceil(o.z - r))); z <= std::min<double>(ctx.n - 1, o.z + r); ++z)
        for (int x = std::max(0, int(std::ceil(o.x - r))); x <= std::min<double>(ctx.n - 1, o.x + r); ++x) {
          const size_t k = size_t(z) * ctx.n + x;
          if (!field_.blocked[k] && std::hypot(x - o.x, z - o.z) <= r) field_.cost[k] = std::max(field_.cost[k], 8.f);
        }
    }
    Channel& blk = ctx.channel("navigation.blocked");
    Channel& cst = ctx.channel("navigation.cost");
    for (size_t k = 0; k < field_.blocked.size(); ++k) {
      blk.data[k] = float(field_.blocked[k]);
      cst.data[k] = field_.cost[k];
    }
  }
};

}  // namespace
TESSERA_ENGINE(Navigation, "navigation")
}  // namespace tessera
