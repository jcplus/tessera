// Lays the locks of the explorer on her head, and the band and the brows on
// them. Reads nothing; writes parts as text: name, counts, points in metres
// with linear colours, triangles.
#include "tessera/body/locks.hpp"

#include <cmath>
#include <cstdio>
#include <functional>

using namespace tessera;
using namespace tessera::body;

namespace {
Tint hex(int c) {
	const auto f = [](int v) { return std::pow(v / 255., 2.2); };
	return {f(c >> 16 & 255), f(c >> 8 & 255), f(c & 255)};
}
Tint mix(Tint a, Tint b, double t) { return {a.r+(b.r-a.r)*t, a.g+(b.g-a.g)*t, a.b+(b.b-a.b)*t}; }

// How far from `from` the ray along `way` meets the hair, or a miss below 0.
double hit(const LockMesh& m, V3 from, V3 way) {
	double best = -1;
	for (size_t i = 0; i < m.tris.size(); i += 3) {
		const V3 a = m.points[m.tris[i]].at, e = m.points[m.tris[i+1]].at-a, f = m.points[m.tris[i+2]].at-a, p = cross(way,f);
		const double d = dot(e,p);
		if (std::fabs(d) < 1e-14)
			continue;
		const V3 t = from-a, q = cross(t,e);
		const double u = dot(t,p)/d, v = dot(way,q)/d, s = dot(f,q)/d;
		if (u >= 0 && v >= 0 && u+v <= 1 && s > 0 && (best < 0 || s < best))
			best = s;
	}
	return best;
}
// A closed strip: its face, its back `thick` below, and the rim between.
LockMesh strip(int rows, int cols, double thick, const std::function<LockVertex(double,double)>& f) {
	LockMesh m;
	const uint32_t w = cols+1, n = w*(rows+1);
	for (int side = 0; side < 2; side++)
		for (int j = 0; j <= rows; j++)
			for (int i = 0; i <= cols; i++) {
				LockVertex v = f(double(i)/cols,double(j)/rows);
				if (side)
					v.at = v.at-v.out*thick, v.color = mix(v.color,{0,0,0},.5);
				m.points.push_back(v);
			}
	const auto quad = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t d) { m.tris.insert(m.tris.end(),{a,b,c,a,c,d}); };
	for (uint32_t j = 0; j < uint32_t(rows); j++)
		for (uint32_t i = 0; i < uint32_t(cols); i++) {
			const uint32_t a = j*w+i;
			quad(a,a+w,a+w+1,a+1), quad(n+a,n+a+1,n+a+w+1,n+a+w);
		}
	for (uint32_t i = 0; i < uint32_t(cols); i++)
		quad(i,i+1,n+i+1,n+i), quad(rows*w+i+1,rows*w+i,n+rows*w+i,n+rows*w+i+1);
	for (uint32_t j = 0; j < uint32_t(rows); j++)
		quad(j*w+w,j*w,n+j*w,n+j*w+w), quad(j*w+cols,j*w+w+cols,n+j*w+w+cols,n+j*w+cols);
	return m;
}
void write(const char* name, const LockMesh& m) {
	std::printf("%s %zu %zu\n",name,m.points.size(),m.tris.size()/3);
	for (const auto& v : m.points)
		std::printf("%.6f %.6f %.6f %.4f %.4f %.4f\n",v.at.x,v.at.y,v.at.z,v.color.r,v.color.g,v.color.b);
	for (uint32_t i : m.tris)
		std::printf("%u ",i);
	std::printf("\n");
}
}

int main() {
	// The measure of her design sheet: metres to a point of the drawing.
	constexpr double unit_ = .00059;
	const auto place = [](double x, double y, double z) { return V3{x*unit_,1.309-(y-28)*unit_,.007+z*unit_}; };
	LockForm form;
	form.middle = place(0,165,-10), form.side = 138*unit_, form.high = 151*unit_, form.front = 160*unit_, form.back = 158*unit_;
	form.fall = 206*unit_, form.flare = .26, form.tuck = .34;
	LockCut cut;
	cut.length = form.turn(3.14159)+form.fall, cut.fringe = form.turn(0)+38*unit_, cut.temple = form.turn(1)+150*unit_, cut.density = .62;
	LockPaint& p = cut.paint;
	p.top = hex(0xc28676), p.middle = hex(0xa36865), p.tip = hex(0x553a5c), p.ink = hex(0x45242f), p.shine = hex(0xf2c9b2);
	p.from = place(0,60,0).y, p.half = place(0,215,0).y, p.to = place(0,335,0).y;
	LockMesh roots = mesh_coat(form,cut), fringe, firm = roots;
	for (const Lock& l : lay_locks(form,cut)) {
		const bool thin = l.layer == Layer::loose, front = l.section == Section::fringe || l.section == Section::temple;
		const LockMesh m = mesh_lock(form,cut,l,thin?40:front?28:38,thin?3:l.layer==Layer::under?7:11);
		(front?fringe:roots).add(m);
		if (!thin)
			firm.add(m);
	}
	// Brows show through the fringe.
	for (const double side : {-1.,1.})
		fringe.add(strip(2,24,.0002,[&](double u, double v) {
			const double x = 32+57*u, y = 156-8*std::sin(3.14159*u)+(v-.5)*2.3*std::sqrt(std::max(0.,std::sin(3.14159*u)));
			V3 q = place(side*x,y,260);
			const double far = hit(firm,q,{0,0,-1});
			q.z -= far-.0006;
			return LockVertex{q,{0,0,1},{1,0,0},u,v,mix(hex(0x52242a),hex(0x793733),u),true};
		}));
	const LockMesh band = strip(10,112,.0016,[&](double u, double v) {
		const double a = (u-.5)*3.39, s = std::sin(a), slim = .18+.82*std::pow(std::max(0.,1-std::pow(std::fabs(a)/1.70,2.4)),.8), q = .66+.225*(v-.5)*slim;
		const V3 from = place(0,165,-7+(v-.5)*34*s*s*slim), way = unit(V3{std::sin(a),std::cos(q)*std::cos(a),std::sin(q)*std::cos(a)});
		const double far = hit(firm,from+way*.18,way*-1), ends = std::max(0.,(std::fabs(a)-1.43)/.265);
		// Its two ends go under the locks beside the face.
		const V3 at = from+way*(.18-far+.0011+.0006*std::sin(v*3.14159)-.0036*ends*ends);
		Tint c = mix(hex(0x8c1428),hex(0xdc2c3c),std::pow(std::max(0.,std::sin(3.14159*v)),.4));
		const double gleam = std::exp(-std::pow((v-.40-.10*std::cos(a*2))/.10,4))*(std::exp(-std::pow(a/.26,4))+.6*std::exp(-std::pow((std::fabs(a)-.62)/.07,4)));
		return LockVertex{at,way,{1,0,0},u,v,mix(c,hex(0xf88a88),.8*gleam),true};
	});
	write("roots",roots), write("fringe",fringe), write("headband",band);
}
