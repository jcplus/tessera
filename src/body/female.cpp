#include "shell.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <set>
#include <type_traits>
#include <vector>

namespace tessera::body {
namespace {
#include "female_base.inc"

template<class T> T read(const unsigned char* p) {
	T value;
	std::memcpy(&value, p, sizeof(T));
	return value;
}

template<class T> V3 axes(const unsigned char* p) {
	return {double(read<T>(p)), double(read<T>(p+2*sizeof(T))), -double(read<T>(p+sizeof(T)))};
}

struct Link {
	V3 from, to;
	Q turn_to;
	double scale;
	uint8_t joint;
};
}

// Fit both the guide field and the hair cap to the same cranial envelope.
void fit_scalp(Shell& shell, const Human& h) {
	double crown = 0;
	for (const auto& v : h.points[0])
		crown = std::max(crown, v.p.y);
	const V3 pivot = h.rig.bones.at(h.rig.find("head")).head;
	const double size = (crown - pivot.y) / .19;
	const V3 center{0, crown - .084*size, pivot.z + .042*size};
	for (Point& v : shell.p) {
		const V3 r = v.rest;
		if (r.y < 1.48)
			continue;
		const V3 n = unit(V3{r.x/.08, (r.y-1.617)/.092, (r.z-.012)/.098});
		const V3 skull = center + V3{n.x*.081, n.y*.087, n.z*.092}*size;
		const double w = .64*smooth(ramp(hairline(r,0),-.042,0));
		v.p = v.p*(1-w) + skull*w;
		v.n = unit(v.n*(1-w)+n*w);
	}
}

// Leaves one vertex of those that lie together in a cell and face the same way,
// as it was, with its bones, colour and share in the morphs. Cells are finer
// from the height `face` up. With `numbers` all vertices stay where they are in
// the list, used or not, for those who know them by number.
static void thin_out(Painter& out, double fine, double coarse, double face, bool numbers) {
	Mesh& m = out.m;
	const size_t n = m.positions.size()/3;
	std::map<std::array<int,5>,std::vector<uint32_t>> cells;
	for (size_t i=0;i<n;++i) {
		const float *p = &m.positions[3*i], *d = &m.normals[3*i];
		const bool upper = p[1] > face;
		const double cell = upper ? fine : coarse;
		int way = 0;
		for (int k=1;k<3;++k) if (std::fabs(d[k]) > std::fabs(d[way])) way = k;
		cells[{int(std::floor(p[0]/cell)),int(std::floor(p[1]/cell)),int(std::floor(p[2]/cell)),way*2+(d[way]<0),upper}].push_back(uint32_t(i));
	}
	std::vector<uint32_t> of(n);
	for (const auto& [_, all] : cells) {
		V3 mid{};
		for (uint32_t i : all) mid = mid + V3{m.positions[3*i],m.positions[3*i+1],m.positions[3*i+2]}*(1./double(all.size()));
		uint32_t best = all[0];
		double least = 1e9;
		for (uint32_t i : all) {
			const V3 off = V3{m.positions[3*i],m.positions[3*i+1],m.positions[3*i+2]}-mid;
			if (dot(off,off) < least) least = dot(off,off), best = i;
		}
		for (uint32_t i : all) of[i] = best;
	}
	std::vector<uint32_t> kept, tris;
	std::vector<int> id(n,-1);
	std::set<std::array<uint32_t,3>> seen;
	for (size_t t=0;t<m.indices.size();t+=3) {
		const uint32_t a = of[m.indices[t]], b = of[m.indices[t+1]], c = of[m.indices[t+2]];
		if (a==b || b==c || c==a) continue;
		std::array<uint32_t,3> key{a,b,c};
		std::rotate(key.begin(),std::min_element(key.begin(),key.end()),key.end());
		if (!seen.insert(key).second) continue;
		if (numbers) {
			tris.insert(tris.end(),{a,b,c});
			continue;
		}
		for (uint32_t v : {a,b,c}) {
			if (id[v] < 0) id[v] = int(kept.size()), kept.push_back(v);
			tris.push_back(uint32_t(id[v]));
		}
	}
	if (numbers) {
		m.indices = std::move(tris);
		return;
	}
	const auto pick = [&](auto& values, size_t each) {
		std::remove_reference_t<decltype(values)> left;
		for (uint32_t v : kept) left.insert(left.end(),values.begin()+long(v*each),values.begin()+long((v+1)*each));
		values = std::move(left);
	};
	pick(m.positions,3), pick(m.normals,3), pick(m.colors,3), pick(m.materials,4);
	pick(out.from,1), pick(out.share,1), pick(out.skin->joint_ids,4), pick(out.skin->weights,4);
	m.indices = std::move(tris);
	for (Morph& morph : out.skin->morphs) {
		Morph left;
		left.name = morph.name;
		for (size_t k=0;k<morph.at.size();++k) {
			if (id[morph.at[k]] < 0) continue;
			left.at.push_back(uint32_t(id[morph.at[k]]));
			left.move.insert(left.move.end(),morph.move.begin()+long(3*k),morph.move.begin()+long(3*k+3));
			left.turn.insert(left.turn.end(),morph.turn.begin()+long(3*k),morph.turn.begin()+long(3*k+3));
		}
		morph = std::move(left);
	}
}

// From middling distance on it is made of fewer triangles.
void female_skin(Painter& out, const Design& d, const Human& h, int level) {
	const Rig& rig = h.rig;
	const auto joint = [&](const std::string& name) {
		const int id = rig.find(name);
		if (id < 0 || id > 255) throw Error("missing joint: " + name);
		return uint8_t(id);
	};
	const auto anchor = [&](uint8_t j) { return rig.bones.at(j).head; };
	const auto head = joint("head"), neck = joint("neck"), chest = joint("chest");
	const bool dressed = d.get("clothes") > .5;
	const double scale = h.got[kStature] / 1.588;
	const double hip_width = d.get("hip"), waist_width = d.get("waist");
	const bool short_sleeves = d.get("sleeves") < .5;
	const Material skin{.68f, 0, .08f, .22f};
	double crown = 0;
	for (const auto& v : h.points[0]) crown = std::max(crown, v.p.y);
	const double size = (crown - anchor(head).y) / .19;
	const V3 origin{0, crown - .134*size, anchor(head).z + .021*size};
	// Both skins share a throat profile and joint weights across their overlap.
	// Coordinates are metres relative to the neutral head before stature scaling.
	const auto throat = [&](Point& v, V3& dir, V3 local, V3 radial, bool upper) {
		const double y = local.y;
		const double blend = upper ? smooth(ramp(-y,.081,.105)) : smooth(ramp(y,-.171,-.137));
		const double sink = upper ? smooth(ramp(-y,.113,.137)) : smooth(ramp(y,-.12,-.098));
		// The jaw narrows into the throat, then fans out over the clavicles.
		const double flare = ramp(-y,.104,.166);
		const double width = .029 + .028*flare*flare - .014*sink;
		const double depth = .030 + .006*flare*flare - .014*sink;
		const V3 axis{0, y, .010 + .32*(y+.093)};
		const V3 ring = axis + V3{radial.x*width,0,radial.z*depth};
		const double release = smooth(ramp(-y,.085,.175));
		v.p = origin + (local*(1-blend)+ring*blend)*size + V3{0,h.headDrop*release,0};
		const double slope = (radial.x*radial.x*.056 + radial.z*radial.z*.012)*flare/.062;
		const V3 normal = unit(V3{radial.x*depth/width,slope-.32*radial.z,radial.z});
		dir = unit(dir*(1-blend)+normal*blend);
		const double turn = smooth(ramp(y,-.128,-.076));
		const double base = smooth(ramp(-y,.128,.16));
		v.joint = {head,neck,chest};
		v.weight = {float(turn),float(1-turn-base),float(base)};
	};
	const auto* p = k_female_base;
	Morph lids[2];
	lids[0].name = "lid_close_r";
	lids[1].name = "lid_close_l";
	Link arms[2][3]{};
	Q hand_turn[2];
	const auto spine = joint("spine");
	const uint8_t legs[2][3] = {{joint("thigh_r"),joint("shin_r"),joint("foot_r")},
		{joint("thigh_l"),joint("shin_l"),joint("foot_l")}};
	while (p < k_female_base + sizeof(k_female_base)-1) {
		const uint32_t section = read<uint32_t>(p);
		const uint32_t kind = section == 4 ? 1 : section;
		const uint32_t n = read<uint32_t>(p+4), count = read<uint32_t>(p+8);
		p += 12;
		if (kind == 2) {
			for (int side = 0; side < 2; ++side) {
				const std::string suffix = side ? "_l" : "_r";
				uint8_t ids[] = {joint("upperarm"+suffix), joint("forearm"+suffix), joint("hand"+suffix), joint("middle1"+suffix)};
				for (int i = 0; i < 3; ++i) {
					const V3 a = axes<double>(p), b = axes<double>(p+24);
					const V3 axis = anchor(ids[i+1])-anchor(ids[i]);
					arms[side][i] = {a, anchor(ids[i]), between(b-a,axis), i == 2 ? scale : len(axis)/len(b-a), ids[i]};
					p += 24;
				}
				hand_turn[side] = between({side ? .034 : -.034,-.055,.007},anchor(ids[3])-anchor(ids[2]));
				p += 24;
			}
		}
		const auto* normal = p + n*(kind == 1 ? 6 : 12);
		const auto* color = normal + n*(kind == 3 ? 12 : 6);
		const auto* weight = color + 4*n;
		const auto* indices = weight + (kind == 2 ? 12*n : 0);
		const auto first = uint32_t(out.m.positions.size()/3);
		std::vector<bool> visible(n,true);
		for (uint32_t i=0; i<n; ++i) {
			Point v{};
			const auto* rgb = color + i*4;
			Colour paint = colour_of(uint32_t(rgb[0])<<16 | uint32_t(rgb[1])<<8 | rgb[2]);
			V3 dir = kind == 3 ? axes<float>(normal+12*i) : axes<int16_t>(normal+6*i)*(1./32767);
			if (kind == 1) {
				V3 q = axes<int16_t>(p+6*i)*(1./118000);
				if (q.y < -.081) {
					const V3 radial = unit(V3{q.x,0,q.z-.009});
					throat(v,dir,q,radial,true);
				} else {
					v.p = origin + q*size;
					v.joint[0] = head;
					v.weight[0] = 1;
				}
				if (section == 4) {
					const V3 delta = axes<int16_t>(indices+count*2+6*i)*(size*1e-6);
					if (dot(delta,delta) > 0) {
						Morph& lid = lids[q.x > 0];
						lid.at.push_back(first+i);
						lid.move.insert(lid.move.end(),{float(delta.x),float(delta.y),float(delta.z)});
						lid.turn.insert(lid.turn.end(),{0,0,0});
					}
				}
			} else {
				const V3 q = axes<float>(p+12*i);
				const int side = q.x>0;
				const auto& arm = arms[side];
				if (kind == 3) {
					const V3 wrist{side ? .318 : -.318,.899,.063};
					const Q rotation = hand_turn[side];
					v.p = arm[2].to + turn(rotation,q-wrist)*scale;
					dir = turn(rotation,dir);
					v.joint[0] = arm[2].joint;
					v.weight[0] = 1;
				} else {
					const auto* w = weight+4*i;
					const double total = std::max(255,int(w[0])+w[1]+w[2]);
					const double limb = (w[0]+w[1]+w[2])/total;
					const double up = smooth(ramp(q.y,1.245,1.335));
					const double hip = 1-smooth(ramp(q.y,.78,.89));
					const double waist = smooth(ramp(q.y,.78,.89))*(1-smooth(ramp(q.y,.94,1.12)));
					const double width = 1+hip*(hip_width-1)+waist*(waist_width-1);
					const V3 trunk{q.x*scale*width,q.y*scale,(q.z-.055)*scale*std::sqrt(width)};
					// Match the two overlapping neck rings below the jaw.
					const V3 upperTrunk = origin + V3{0,h.headDrop,0} + V3{q.x*.73,q.y-1.454,(q.z-.066)*.52-.009}*size;
					v.p = (trunk*(1-up)+upperTrunk*up)*(1-limb);
					if (dressed && q.y > 1.245 && limb < .2)
						paint = mix(paint,colour_of(0xe8c1a7),smooth(ramp(q.y,1.245,1.30)));
					if (dressed && limb < .2 && q.y > 1.245)
						v.p.z -= .026*scale*smooth(ramp(std::abs(q.x),.038,.074));
					v.joint[0] = q.y>1.285 ? neck : q.y>1.02 ? chest : q.y>.83 ? spine : legs[side][q.y>.5 ? 0 : q.y>.1 ? 1 : 2];
					v.weight[0] = float(1-limb);
					V3 normal_sum = dir*(1-limb);
					for (int k=0;k<3;++k) {
						const Link& a = arm[k];
						const double part = w[k]/total;
						v.p = v.p + (a.to+turn(a.turn_to,q-a.from)*a.scale)*part;
						normal_sum = normal_sum+turn(a.turn_to,dir)*part;
						v.joint[k+1] = a.joint;
						v.weight[k+1] = float(part);
					}
					dir = normal_sum;
					if (q.y > 1.283 && limb == 0 && std::abs(q.x)<.075) {
						V3 local = (v.p-origin-V3{0,h.headDrop,0})*(1./size);
						const V3 radial = unit(V3{q.x,0,q.z-.069});
						throat(v,dir,local,radial,false);
					}
					// Keep only exposed skin. The open hands replace the closed pose.
					visible[i] = w[2]<150 && (!dressed || (q.y>1.255 && std::abs(q.x)<.067) ||
						(limb>.5 && (short_sleeves || w[2]>55)));
					if (!dressed && limb<.2 && ((q.y>.69 && q.y<.9) || (q.y>1.05 && q.y<1.245)))
						paint = colour_of(d.color("trousers"));
				}
			}
			out.vertex(v,v.p,unit(dir),paint,skin);
		}
		for (uint32_t i=0;i<count;i+=3) {
			const auto* t = indices+2*i;
			const auto a=read<uint16_t>(t), b=read<uint16_t>(t+2), c=read<uint16_t>(t+4);
			if (visible[a] || visible[b] || visible[c])
				out.m.indices.insert(out.m.indices.end(),{first+a,first+b,first+c});
		}
		p = indices+count*2+(section == 4 ? n*6 : 0);
	}
	for (auto& lid : lids) out.skin->morphs.push_back(std::move(lid));
	if (level > 0) thin_out(out,(level == 1 ? .003 : .024)*scale,(level == 1 ? .006 : .036)*scale,origin.y-.12*size,level == 1);
}
}
