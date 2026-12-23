#include "physics.hpp"

namespace tessera::physics {
namespace {
Json local(const Body& b, V v) {
  V p = Rotation{b.q.v*(-1),b.q.w}.rotate(v);
  return Json::list<double>({p.x,p.y,p.z});
}

Json existing(const Context& ctx) {
  auto it = ctx.records.find(joints);
  return it == ctx.records.end() ? Json::array() : it->second;
}

void store(Context& ctx, Json list) {
  ctx.records[joints] = std::move(list);
  ctx.touch(joints);
}
}  // namespace

Json constrain(Context& ctx, const Bodies& bodies, const Json& args) {
  Body world;
  auto find = [&](int id) -> const Body& {
    if (id == 0) return world;
    for (auto& body : bodies)
      if (body.id == id) return body;
    throw Error("constraint references unknown body");
  };
  auto type = args.text("type","");
  auto& a   = find(args.integer("a",0));
  auto& b   = find(args.integer("b",0));
  if (a.pinned && (b.pinned || !b.id)) throw Error("a constraint needs a body that can move");
  if (!a.id || a.id == b.id) throw Error("constraint needs distinct bodies and a dynamic first body");
  if (type != "fixed" && type != "hinge" && type != "point" && type != "distance" && type != "rope")
    throw Error("invalid constraint type");
  Json list = existing(ctx);
  Json j    = Json::object();
  j["id"]   = list.size() ? list[list.size()-1].integer("id",0)+1 : 1;
  j["type"] = type;
  j["a"]    = a.id;
  j["b"]    = b.id;
  V p = args.has("anchor") ? vectorArg(args.get("anchor")) : a.p;
  V q = p;
  if (type == "distance" || type == "rope") {
    if (!b.id && !args.has("anchor_b")) throw Error(type+" to world needs anchor_b");
    q = args.has("anchor_b") ? vectorArg(args.get("anchor_b")) : b.p;
    double distance = args.num("length",length(p-q));
    if (distance < .0001 || distance > 1e8 || (type == "distance" && length(p-q) < 1e-8)) throw Error("invalid constraint distance");
    j["length"] = distance;
  }
  // Local frames survive save/load and rebuilding the broad phase.
  j["pa"] = local(a,p-a.p);
  j["pb"] = local(b,q-b.p);
  if (type == "hinge" || type == "fixed") {
    V x = type == "hinge" ? vectorArg(args.get("axis")) : basis[0];
    if (length(x) < 1e-8) throw Error("zero hinge axis");
    x = x*(1/length(x));
    V y = cross(x,std::abs(x.y) < .9 ? basis[1] : basis[0]);
    y       = y*(1/length(y));
    j["xa"] = local(a,x);
    j["xb"] = local(b,x);
    j["ya"] = local(a,y);
    j["yb"] = local(b,y);
  }
  list.push(j);
  store(ctx,std::move(list));
  return j;
}

void detach(Context& ctx, int id, bool byBody) {
  Json list = existing(ctx), keep = Json::array();
  for (const auto& j : list.items()) {
    bool match = byBody ? j.integer("a",0) == id || j.integer("b",0) == id : j.integer("id",0) == id;
    if (!match) keep.push(j);
  }
  if (keep.size() != list.size()) store(ctx,std::move(keep));
  else if (!byBody) throw Error("unknown constraint id");
}
}  // namespace tessera::physics
