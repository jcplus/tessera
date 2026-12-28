#include "physics.hpp"
#include <numeric>
#include <ranges>
#include <unordered_map>

namespace tessera::physics {

Bodies standing(const std::vector<Obstacle>& what) {
  Bodies result;
  for (const Obstacle& o : what) {
    Body b;
    static_cast<Solid&>(b) = o.solid;
    b.kind = o.stone ? With::Stone : With::Building, b.of = o.id;
    result.push_back(b);
  }
  return result;
}

namespace {

// Clips triangle (v0,v1,v2) to y <= water_y and adds signed tetrahedron volume
// and weighted centroid relative to O = (ref_x, water_y, ref_z).
// Because O lies on y = water_y, the cap on the water surface contributes 0 volume.
void clip_submerged_tri(V v0, V v1, V v2, V O, double water_y, double& vol, V& mom) {
  V pts[3] = {v0, v1, v2};
  double d[3] = {v0.y - water_y, v1.y - water_y, v2.y - water_y};
  V poly[4];
  int cnt = 0;
  for (int i = 0; i < 3; ++i) {
    int j = (i + 1) % 3;
    if (d[i] <= 0) poly[cnt++] = pts[i];
    if ((d[i] < 0) != (d[j] < 0)) {
      double t = d[i] / (d[i] - d[j]);
      poly[cnt++] = pts[i] + (pts[j] - pts[i]) * t;
    }
  }
  for (int i = 1; i + 1 < cnt; ++i) {
    V a = poly[0] - O, b = poly[i] - O, c = poly[i + 1] - O;
    double v6 = dot(a, cross(b, c));
    vol += v6 / 6.0;
    mom = mom + (a + b + c) * (v6 / 24.0);
  }
}

// Exact submerged volume and centre of buoyancy for any supported shape, under
// water that slopes by (gx, gz) about the middle of the body. Boxes and convex
// bodies are sheared upright by the slope, which keeps volumes, and cut level.
void submerged(const Body& b, double water_y, double gx, double gz, double& v_sub, V& cob) {
  auto shear = [&](V v, double way) { return V{v.x, v.y + way * (gx * (v.x - b.p.x) + gz * (v.z - b.p.z)), v.z}; };
  v_sub = 0;
  cob = b.p;
  const V lo = b.least(), hi = b.most();
  const double tilt = std::abs(gx) * std::max(b.p.x - lo.x, hi.x - b.p.x) + std::abs(gz) * std::max(b.p.z - lo.z, hi.z - b.p.z);
  if (lo.y - tilt >= water_y) return;
  if (hi.y + tilt <= water_y) {
    v_sub = b.volume;
    return;
  }
  if (b.shape == Shape::Sphere) {
    double r = b.half.x;
    double d = clamp(water_y - (b.p.y - r), 0, 2 * r);
    double u = d / (2 * r);
    v_sub = b.volume * (u * u * (3 - 2 * u));
    double cy = (b.p.y - r) + d * (4 * r - d) / std::max(1e-9, 4 * (3 * r - d));
    cob = {b.p.x, cy, b.p.z};
    return;
  }
  if (b.shape == Shape::Capsule) {
    constexpr int N = 16;
    double r = b.half.x, hh = b.half.y, full = hh + r;
    V axis = b.q.rotate({0, 1, 0});
    double ds = (2 * full) / N;
    V mom;
    for (int i = 0; i < N; ++i) {
      double s = -full + (i + .5) * ds;
      double rad = std::abs(s) <= hh ? r : std::sqrt(std::max(0.0, r * r - (std::abs(s) - hh) * (std::abs(s) - hh)));
      double slice_v = std::numbers::pi * rad * rad * ds;
      V c = b.p + axis * s;
      // Vertical radius of tilted disk slice.
      double sin_t = std::sqrt(std::max(0.0, 1.0 - axis.y * axis.y));
      double vy = std::max(1e-4, rad * sin_t + .5 * ds * std::abs(axis.y));
      double frac = clamp((water_y - (c.y - vy)) / (2 * vy), 0, 1);
      if (frac <= 0) continue;
      double sv = slice_v * frac;
      v_sub += sv;
      mom = mom + V{c.x, c.y - vy * (1 - frac) * .5, c.z} * sv;
    }
    v_sub = std::min(v_sub, b.volume);
    if (v_sub > 1e-9) cob = mom * (1.0 / v_sub);
    return;
  }
  V O{b.p.x, water_y, b.p.z};
  V mom;
  if (b.shape == Shape::Convex && !b.faces.empty()) {
    for (const HullFace& f : b.faces) {
      V v0 = shear(b.p + b.q.rotate(b.hull[f.a]), -1);
      V v1 = shear(b.p + b.q.rotate(b.hull[f.b]), -1);
      V v2 = shear(b.p + b.q.rotate(b.hull[f.c]), -1);
      clip_submerged_tri(v0, v1, v2, O, water_y, v_sub, mom);
    }
  } else {
    // Box: 8 corners and 12 outward triangles.
    V c[8];
    for (int i = 0; i < 8; ++i)
      c[i] = shear(b.p + b.q.rotate({(i & 1 ? 1 : -1) * b.half.x, (i & 2 ? 1 : -1) * b.half.y, (i & 4 ? 1 : -1) * b.half.z}), -1);
    static const int tris[12][3] = {
        {0, 2, 3}, {0, 3, 1}, {4, 5, 7}, {4, 7, 6},  // -z, +z
        {0, 1, 5}, {0, 5, 4}, {2, 6, 7}, {2, 7, 3},  // -y, +y
        {0, 4, 6}, {0, 6, 2}, {1, 3, 7}, {1, 7, 5},  // -x, +x
    };
    for (auto& t : tris) clip_submerged_tri(c[t[0]], c[t[1]], c[t[2]], O, water_y, v_sub, mom);
  }
  v_sub = clamp(v_sub, 0, b.volume);
  if (v_sub > 1e-9) cob = shear(O + mom * (1.0 / v_sub), 1);
}

}  // namespace

// Buoyancy, righting torque and drag from exact submerged volume; shared by both backends.
Afloat water(const Context& ctx, const WaterSurface& top, Body& b, double gravity, double dt) {
  constexpr double density = 1000;
  if (clear_of(top,b)) return {};
  const Water at = water_under(ctx,top,b);
  const double depth = at.depth, ground = at.ground;
  if (depth <= 0) return {};
  double v_sub = 0;
  V cob = b.p;
  submerged(b, at.level, at.gx, at.gz, v_sub, cob);
  double wet = b.volume > 1e-9 ? clamp(v_sub / b.volume, 0, 1) : 0;
  if (wet <= 0) return {};

  double mass = 1 / b.inverseMass, heavier = mass + .5 * density * v_sub;
  const double gx = at.gx, gz = at.gz;
  V buoy = V{-1.5*gx, 1, -1.5*gz} * (density * v_sub * gravity * dt);
  // Apply buoyant impulse at centre of buoyancy so tilted floaters right themselves.
  b.kick(buoy, cob - b.p);

  const V flow  = at.flow;
  constexpr double rough = .0006;
  double h      = b.extent({0,1,0});
  double mean   = std::max(std::log(1+std::max(depth,.005)/rough)-1,1.);
  double middle = std::max(b.p.y-ground,.5*h);
  V along       = b.velocity-flow*std::min(1.,std::log(1+middle/rough)/mean);
  auto slow = [&](double v, double area, double share = 1) { return v/(1+dt*share*.5*density*area*wet*std::abs(v)/heavier); };
  const int bow = b.half.x > b.half.z ? 0 : 2;  // it goes the long way
  V left;
  if (b.shape == Shape::Sphere) {
    double v = length(along);
    left     = along*(v > 0 ? slow(v,.55*std::numbers::pi*b.half.x*b.half.x)/v : 1);
  } else {
    const double area[] = {4*b.half.y*b.half.z,4*b.half.x*b.half.z,4*b.half.x*b.half.y};
    for (int i = 0; i < 3; ++i) {
      V axis = b.q.rotate(basis[i]);
      left   = left+axis*slow(dot(along,axis),1.45*area[i],i == bow ? 1-b.streamline : 1);
    }
  }
  double edge = 4*wet*(1-wet), size = std::cbrt(b.volume);
  // What heaves or tilts sends out waves, and they carry its motion off; a hull
  // that moves the water of the grid feels them come back a little late.
  const double share = hull_share(b), waves = edge*std::sqrt(density*gravity*size*size/heavier);
  const double carried = b.rise+b.velocity.x*gx+b.velocity.z*gz;
  left.y      = carried+(left.y-carried)/(1+dt*(.5*wet+waves*(.5+4*share)));
  b.velocity  = b.velocity+left-along;
  const double stir = 5*wet/std::max(1.,size);
  const V up = b.q.rotate(basis[1]), tilts = b.sway-up*dot(b.sway,up);
  double yaw = dot(b.spin,up);
  b.spin = tilts+(b.spin-up*yaw-tilts)*std::exp(-(stir+waves*share)*dt);
  // A hull turns about with little to stop it but the water it sweeps aside
  // along its length. Where it goes ahead aslant, that water turns it farther:
  // this is what brings a ship round once the rudder has set it off.
  const double run = std::max(b.half.x,b.half.z), wide = std::min(b.half.x,b.half.z), held = dot(up,b.inertiaResponse(up));
  yaw *= std::exp(-stir*(1-.9*share)*dt);
  yaw /= 1+share*1.2*.5*density*v_sub*run*run*run/(8*wide)*held*std::abs(yaw)*dt;
  const V over = b.velocity-flow;
  yaw -= share*(1-wide/run)*density*v_sub*dot(over,b.q.rotate(basis[bow]))*dot(over,cross(up,b.q.rotate(basis[bow])))*held*dt*mass/heavier;
  b.spin = b.spin+up*yaw;
  if (b.ballast > 0) b.spin = b.spin+b.inertiaResponse(cross(b.q.rotate({0,-b.ballast,0}),{0,-mass*gravity*dt,0}));
  if (b.keel > 0) {
    // A fin fore and aft: moving ahead it lifts against the way it slips to,
    // and it is dragged broadside. It holds the course and stops the drift.
    const V fore = b.q.rotate(basis[bow]), side = b.q.rotate(basis[2-bow]);
    const double reach = .3*dot(b.half,basis[bow]);
    for (double end : {-reach, reach}) {
      const V arm    = fore*end, over = b.velocity+cross(b.spin,arm)-flow;
      const double v = dot(over,side), ahead = std::abs(dot(over,fore));
      const double k = .5*density*(b.keel*.5)*wet*(1.6*ahead+1.2*std::abs(v))*dt;
      const V turn   = cross(arm,side);
      b.kick(side*(-v*k/(1+k*(2*b.inverseMass+dot(turn,b.inertiaResponse(turn))))),arm);
    }
  }
  return {wet, cob, flow};
}

bool stirs(const Body& b, V gained, double dt) {
  const double more = std::hypot(gained.x,gained.z)/dt;
  return b.afloat > 0 ? more > .0005 || b.urge > .0001 : more > .1;
}

#ifndef TESSERA_WITH_JOLT
static void integrate(const Context& ctx, const WaterSurface& top, const Air& air, Body& b, double gravity, double dt) {
  b.velocity.y -= gravity*dt;
  if (b.upright && b.footing) {
    const double x = b.walk[0]-b.velocity.x, z = b.walk[1]-b.velocity.z, more = std::hypot(x,z);
    const double share = more > 1e-9 ? std::min(1.,b.grip*dt/more) : 0;
    b.velocity.x += x*share, b.velocity.z += z*share;
  }
  b.footing = false;
  if (b.going) strive(b,dt);
  push(ctx,top,air,b,gravity,dt);
  b.spin = b.spin*std::exp(-.25*dt);
  b.p    = b.p+b.velocity*dt;
  b.q.advance(b.spin,dt);
}

// Terrain does not change during a physics tick. Keep only geometry named by integer
// grid coordinates, never a contact or a height interpolated at a moving point.
class GroundGrid {
	static constexpr uint32_t slots = 256;
	struct Face { int key = -1; V normal; };
	const float* const heights;
	const int n;
	std::array<Face, slots> faces;

public:
	explicit GroundGrid(const Context& ctx) : heights([&] {
		const Channel* h = land_of(ctx);
		return h ? h->data.data() : nullptr;
	}()), n(ctx.n) {}

	double height(double x, double z) const {
		return heights ? surface(heights,n,x,z) : 0;
	}

	bool clears(V lo, V hi, double margin) {
		if (!heights) return false;
		const auto cell = [&](double v) { return std::clamp(int(std::floor(v)),0,n-1); };
		const int x0 = cell(lo.x), x1 = std::min(n-1,cell(hi.x)+1);
		const int z0 = cell(lo.z), z1 = std::min(n-1,cell(hi.z)+1);
		float top = -1e30f;
		for (int z = z0; z <= z1; ++z)
			for (int x = x0; x <= x1; ++x) top = std::max(top,heights[z*n+x]);
		return lo.y > top+margin;
	}

	V normal(double x, double z) {
		if (!heights) return {-0.0,1,-0.0};
		const double cx = clamp(x,0,n-1.00001), cz = clamp(z,0,n-1.00001);
		const int i = int(cx), j = int(cz);
		const bool far = cx-i+cz-j > 1;
		const int cell = j*n+i, key = 2*cell+int(far);
		Face& face = faces[(uint32_t(key)*0x9e3779b1u) >> 24];
		if (face.key != key) {
			const float* c = heights+cell;
			const double gx = far ? c[n+1]-c[n] : c[1]-c[0];
			const double gz = far ? c[n+1]-c[1] : c[n]-c[0];
			const V up{-gx,1,-gz};
			face = {key, up*(1/length(up))};
		}
		return face.normal;
	}
};

// Where a body stands on the land: its corners, and the ground that rises
// between them. Those that reach about as deep as the deepest bear it
// together, at their middle, so that it comes to lie along a slope.
static bool ground(GroundGrid& land, Body& b, Meetings& meetings) {
  constexpr double even = .03;  // m
  V lo, hi;
  if (b.shape == Shape::Convex) {
    lo = b.least(), hi = b.most();
  } else {
    // Boxes, spheres and capsules have equal reach along opposite axes.
    const V reach{b.extent(basis[0]), b.extent(basis[1]), b.extent(basis[2])};
    lo = b.p-reach, hi = b.p+reach;
  }
  if (land.clears(lo,hi,even)) return false;
  struct Spot { V p, n; double depth; };
  static thread_local std::vector<Spot> spots;
  spots.clear();
  double deepest = -even;
  // The face is looked up only for points near enough to the ground to count.
  const auto stand = [&](V p, double height, const V* given = nullptr) {
    const double over = height-p.y;
    if (over < -.5 || (over >= 0 && over <= deepest-even)) return;
    const V n = given ? *given : land.normal(p.x,p.z);
    const double depth = over*n.y;
    if (depth <= deepest-even) return;
    deepest = std::max(deepest,depth), spots.push_back({p,n,depth});
  };
  if (b.shape == Shape::Sphere || b.shape == Shape::Capsule) {
    const V axis = b.shape == Shape::Capsule ? b.q.rotate({0,b.half.y,0}) : V{};
    for (int side = -1; side <= (b.shape == Shape::Capsule ? 1 : -1); side += 2) {
      const V end = b.p+axis*side, n = land.normal(end.x,end.z);
      const V p = end-n*b.half.x;
      stand(p,land.height(p.x,p.z),&n);
    }
  } else {
    const auto corner = [&](V local) {
      const V p = b.p+b.q.rotate(local);
      stand(p,land.height(p.x,p.z));
    };
    if (b.shape == Shape::Convex) for (const V& v : b.hull) corner(v);
    else for (int i = 0; i < 8; ++i) corner({i&1 ? b.half.x : -b.half.x,i&2 ? b.half.y : -b.half.y,i&4 ? b.half.z : -b.half.z});
    const int nx = std::clamp(int(hi.x-lo.x),1,8), nz = std::clamp(int(hi.z-lo.z),1,8);
    if (nx > 1 && nz > 1) for (const Columns through(b); int j : std::views::iota(1,nz))
      for (int i = 1; i < nx; ++i) {
        const double x = lo.x+(hi.x-lo.x)*i/nx, z = lo.z+(hi.z-lo.z)*j/nz, y = land.height(x,z);
        double low, high;
        if (y > lo.y-even && through.at(x,z,low,high)) stand({x,low,z},y);
      }
  }
  if (deepest < -1e-8) return false;
  V point, n;
  double sum = 0;
  for (const Spot& s : spots)
    if (const double share = s.depth-deepest+even; share > 0) point = point+s.p*share, n = n+s.n*share, sum += share;
  Body floor;
  floor.kind = With::Ground;
  meetings.meet(b,floor,resolve(b,floor,n*(1/length(n)),point*(1/sum),std::max(0.,deepest)));
  return true;
}

struct Aabb {
  double x0, x1, y0, y1, z0, z1;
  bool overlaps(const Aabb& o) const {
    return x0 <= o.x1 && x1 >= o.x0 && y0 <= o.y1 && y1 >= o.y0 && z0 <= o.z1 && z1 >= o.z0;
  }
};

static Aabb aabb_of(const Body& b) {
  if (b.shape == Shape::Convex && !b.hull.empty()) {
    // All three ways at once, as least() and most() have them one by one.
    const V x = b.q.inv_rotate(basis[0]), y = b.q.inv_rotate(basis[1]), z = b.q.inv_rotate(basis[2]);
    V lo, hi;
    for (const V& v : b.hull) {
      const V p{dot(x,v),dot(y,v),dot(z,v)};
      lo = {std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)}, hi = {std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
    }
    return {b.p.x+lo.x, b.p.x+hi.x, b.p.y+lo.y, b.p.y+hi.y, b.p.z+lo.z, b.p.z+hi.z};
  }
  const V lo = b.least(), hi = b.most();
  return {lo.x, hi.x, lo.y, hi.y, lo.z, hi.z};
}

bool simulate(Context& ctx, const WaterSurface& top, Bodies& bodies, double dt, Meetings& meetings, Splashes& splashes, std::vector<BoxAxes>& box_axes) {
  if (bodies.empty()) return false;
  if (!std::isfinite(dt) || dt <= 0 || dt > 60) throw Error("physics tick must be in (0,60] seconds");
  auto planet = ctx.records.find("planet.state");
  double g    = planet == ctx.records.end() ? 9.81 : planet->second.num("gravity",9.81);
  const Air air = air_of(ctx);
  GroundGrid land(ctx);
  std::vector<std::array<double, 4>> about;  // where bodies are and may come to
  for (const Body& b : bodies) {
    const Aabb a = aabb_of(b);
    const double r = 1 + length(b.velocity) * dt + .5 * g * dt * dt;
    about.push_back({a.x0 - r, a.z0 - r, a.x1 + r, a.z1 + r});
  }
  auto walls = standing(buildings(ctx, about));
  for (Body& b : standing(boulders(ctx))) walls.push_back(std::move(b));
  for (Body& b : bystanders(ctx,bodies,dt)) walls.push_back(std::move(b));
  std::vector<Aabb> wall_boxes(walls.size());
  for (size_t i = 0; i < walls.size(); ++i) wall_boxes[i] = aabb_of(walls[i]);
  const int steps = std::clamp(int(std::ceil(dt * 120)), 1, 1600);
  dt /= steps;
  const size_t count = bodies.size();
  std::vector<V> previous(count);
  std::vector<Aabb> boxes(count);
  std::vector<char> moves(count);
  std::vector<size_t> order(count), next_moving(count + 1, count);
  std::iota(order.begin(), order.end(), 0);
  struct Pair { size_t i, j; V* apart; int box; };
  std::vector<Pair> pairs;
  constexpr int max_cached_boxes = 4096;
  const std::vector<Joint> ties = joints_of(ctx,bodies);
  Body world;  // what a body is tied to that is tied to no other
  for (size_t i = 0; i < count; ++i) boxes[i] = aabb_of(bodies[i]);
  std::unordered_map<uint64_t, V> apart;  // what told two from each other last; walls count on after the bodies
  Body was;  // keeps its room from one body to the next

  // Takes those that move on by h, among the others as they stand; false when all of them rest.
  const auto advance = [&](double h, const std::vector<size_t>& moving, bool ccd_only) {
    for (size_t i : moving) {
      previous[i] = bodies[i].p;
      was = bodies[i];
      integrate(ctx,top,air,bodies[i],g,h);
      if ((was.sleeping() || was.afloat > 0) && stirs(bodies[i],bodies[i].velocity-was.velocity,h)) bodies[i].quiet = 0;
      wade(ctx,top,bodies[i],was,h,meetings,splashes);
      boxes[i] = aabb_of(bodies[i]);
    }
    // Sweep-and-prune broadphase along X.
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return boxes[a].x0 < boxes[b].x0; });
		// Skip runs of stationary bodies without changing the order of contacts.
		for (size_t a = count; a-- > 0;)
			next_moving[a] = moves[order[a]] ? a : next_moving[a + 1];
    pairs.clear();
    int used_boxes = 0;
    for (size_t a = 0; a < order.size(); ++a) {
      size_t i = order[a];
		const bool moving = moves[i];
		for (size_t b = moving ? a + 1 : next_moving[a + 1]; b < count; b = moving ? b + 1 : next_moving[b + 1]) {
        size_t j = order[b];
        if (boxes[j].x0 > boxes[i].x1) break;
        if (boxes[i].y0 <= boxes[j].y1 && boxes[i].y1 >= boxes[j].y0 &&
            boxes[i].z0 <= boxes[j].z1 && boxes[i].z1 >= boxes[j].z0) {
					// Contact impulses do not change orientation within this substep; joints can.
					if (bodies[i].shape == Shape::Box && bodies[j].shape == Shape::Box) {
						int ix = -1;
						if (ties.empty() && used_boxes < max_cached_boxes) {
							ix = used_boxes++;
							if (size_t(ix) == box_axes.size()) box_axes.emplace_back();
							box_axes[ix].ready = 0;
						}
						pairs.push_back({i, j, nullptr, ix});
					} else {
						pairs.push_back({i, j, &apart[uint64_t(std::min(i,j)) << 32 | std::max(i,j)], -1});
					}
				}
      }
    }
    for (int pass = 0; pass < 4; ++pass) {
      // A flight pass which changes no body would repeat exactly the same tests.
      bool empty = ccd_only && pairs.empty() && ties.empty();
      for (const Pair& p : pairs)
        collide(bodies[p.i], bodies[p.j], meetings, p.apart, p.box < 0 ? nullptr : &box_axes[p.box]);
      for (size_t i : moving) {
        Body& b = bodies[i];
        for (size_t w = 0; w < walls.size(); ++w)
          if (boxes[i].overlaps(wall_boxes[w])) {
            empty = false;
            collide(b, walls[w], meetings, &apart[uint64_t(i) << 32 | (count + w)]);
          }
        const bool grounded = ground(land,b,meetings);
        if (grounded) empty = false;
        if (grounded && !pass && !b.upright && !b.going) {
          b.velocity = b.velocity*std::exp(-b.mat.friction*h);
          b.spin     = b.spin*std::exp(-2*b.mat.friction*h);
        }
      }
      if (empty) break;
      // Along the row one way and then the other, so that chains draw taut from both ends.
      const auto tie = [&](const Joint& j) {
        if (moves[size_t(j.a)] || (j.b >= 0 && moves[size_t(j.b)])) hold(j,bodies[size_t(j.a)],j.b < 0 ? world : bodies[size_t(j.b)]);
      };
      if (pass & 1) for (const Joint& j : ties) tie(j);
      else for (const Joint& j : ties | std::views::reverse) tie(j);
    }
    bool active = false;
    for (size_t i : moving) {
      Body& b = bodies[i];
      bool asleep = b.sleeping();
      double limit = std::min(.025,g*h*.25);
      if (length(b.velocity) > limit || length(b.spin) > .035 ||
          (asleep && length(b.p-previous[i]) > .001))
        b.quiet = 0;
      else
        b.quiet = std::min(.5,b.quiet+h);
      if (!b.sleeping()) {
        active = true;
        continue;
      }
      if (asleep) b.p = previous[i];
      b.velocity = b.spin = {};
    }
    return active;
  };

  std::vector<char> fast(count);
  std::vector<size_t> fast_moving, slow_moving;
  slow_moving.reserve(count);
  for (int step = 0; step < steps; ++step) {
    // What would cross much of its own width in a step goes first, in as many
    // small ones as it takes not to pass through anything. The rest does not
    // wait for it: a shell in the air costs a ship nothing.
    int parts = 1;
    fast_moving.clear();
    for (size_t i = 0; i < count; ++i) {
      const Body& b = bodies[i];
      const double wide = std::max(.05, std::min({b.half.x, b.half.y, b.half.z}));
      const double needs = b.sleeping() ? 0 : length(b.velocity) * dt / (.4 * wide);
      fast[i] = needs > 1;
      if (fast[i]) {
        fast_moving.push_back(i);
        parts = std::max(parts, int(std::min(1600., std::ceil(needs))));
      }
    }
    bool active = false;
    if (parts > 1) {
      moves = fast;
      for (int part = 0; part < parts; ++part) {
        meetings.within(part * dt / parts);
        active = advance(dt / parts, fast_moving, true);
      }
      meetings.within(0);
    }
    slow_moving.clear();
    for (size_t i = 0; i < count; ++i) {
      moves[i] = !fast[i] && !bodies[i].pinned;
      if (moves[i]) slow_moving.push_back(i);
    }
    active = advance(dt, slow_moving, false) || active;
    meetings.step(bodies,dt);
    if (!active) return false;
  }
  return true;
}

#endif
}  // namespace tessera::physics
