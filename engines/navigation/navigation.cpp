// Navigation engine: walkable grid and paths over the world.
// Reads terrain.height, hydro.depth, settlement.sites, stone.instances. Writes
// navigation.blocked.
#include <algorithm>
#include <cmath>
#include <queue>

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
    d["summary"] = "Walkable grid from terrain, water, buildings and large stones; shortest paths and reachability.";
    d["reads"] = Json::list(std::vector<std::string>{"terrain.height", "hydro.depth", "settlement.sites", "stone.instances"});
    d["writes"] = Json::list(std::vector<std::string>{"navigation.blocked"});
    d["presents"] = false;
    const char* rules = R"("max_step":"highest climb between cells, default 1.65","max_depth":"deepest wadeable water, default 0.08","diagonal":"8-way moves, default true")";
    Json& o = d["ops"];
    o["build"] = op_spec("Rebuild the walkable grid (also done by every query).", Json::parse(std::string("{") + rules + "}"));
    o["path"] = op_spec("Shortest walkable path.", Json::parse(std::string(R"({"from":"[x,z]","to":"[x,z]","slope_cost":"extra cost per metre climbed, default 0.5",)") + rules + "}"));
    o["reach"] = op_spec("Which points can be reached from a start.", Json::parse(std::string(R"({"from":"[x,z]","points":"[[x,z],...]",)") + rules + "}"));
    return d;
  }

  Json call(Context& ctx, const std::string& op, const Json& a) override {
    ctx.ensure_size();
    double step = a.num("max_step", 1.65), wade = a.num("max_depth", .08);
    bool diagonal = a.flag("diagonal", true);
    build(ctx, wade);
    if (op == "build" || op == "reset") {
      Json r = Json::object();
      r["blocked_cells"] = int(std::count(blocked_.begin(), blocked_.end(), 1));
      return r;
    }
    auto point = [&](const char* key) {
      const Json& p = a.get(key);
      if (!p.is_array() || p.size() < 2) throw Error(std::string(key) + " must be [x,z]");
      return ctx.index(p[0].number(), p[1].number());
    };
    if (op == "path") {
      int from = point("from"), to = point("to");
      auto prev = search(ctx, from, to, step, diagonal, a.num("slope_cost", .5));
      Json r = Json::object();
      r["found"] = prev[to] >= 0;
      Json path = Json::array();
      double length = 0;
      if (prev[to] >= 0) {
        auto cells = trace_path(prev, from, to);
        for (size_t i = 0; i < cells.size(); ++i) {
          int k = cells[i];
          path.push(Json::list(std::vector<double>{double(k % ctx.n), ctx.height(k % ctx.n, k / ctx.n), double(k / ctx.n)}));
          if (i) length += std::hypot(k % ctx.n - cells[i - 1] % ctx.n, k / ctx.n - cells[i - 1] / ctx.n);
        }
      }
      r["points"] = path;
      r["length"] = length;
      if (blocked_[from]) r["note"] = "start is blocked (water, building or stone)";
      return r;
    }
    if (op == "reach") {
      int from = point("from");
      auto prev = search(ctx, from, -1, step, diagonal, 0);
      Json r = Json::object(), list = Json::array();
      int count = 0;
      for (const auto& p : read_path(a.get("points"))) {
        bool ok = prev[ctx.index(p.x, p.z)] >= 0;
        list.push(ok);
        count += ok;
      }
      r["reachable"] = list;
      r["count"] = count;
      return r;
    }
    throw Error("navigation has no op '" + op + "'");
  }

 private:
  std::vector<uint8_t> blocked_;

  void build(Context& ctx, double wade) {
    blocked_ = walk_mask(ctx, wade);
    Channel& out = ctx.channel("navigation.blocked");
    for (size_t k = 0; k < blocked_.size(); ++k) out.data[k] = blocked_[k];
  }
  std::vector<int> search(Context& ctx, int from, int to, double max_step, bool diagonal, double slope_cost) {
    return grid_search(ctx, blocked_, from, to, max_step, diagonal, slope_cost);
  }
};

}  // namespace
TESSERA_ENGINE(Navigation, "navigation")
}  // namespace tessera
