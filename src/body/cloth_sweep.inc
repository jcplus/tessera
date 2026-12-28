// Conservative advancement on linearly swept features. A closest-feature
// plane bounds the closing speed of every convex combination until re-query.
namespace {
struct SweepBox {
	V3 lo, hi;
	void include(V3 p) {
		lo = {std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};
		hi = {std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
	}
	bool overlaps(const SweepBox& b) const {
		return lo.x <= b.hi.x && hi.x >= b.lo.x && lo.y <= b.hi.y && hi.y >= b.lo.y
			&& lo.z <= b.hi.z && hi.z >= b.lo.z;
	}
};

struct SweptContact {
	int id[4];
	double w[4];
	V3 normal;
	double gap, cap = .001;
};

bool advance(SweptContact& hit, bool edges, const V3* start, const V3* velocity, double margin) {
	double time = 0;
	for (int iteration = 0; iteration < 24; ++iteration) {
		V3 p[4];
		for (int i = 0; i < 4; ++i)
			p[i] = start[i]+velocity[i]*time;
		auto& w = hit.w;
		if (edges) {
			V3 u = p[1]-p[0], v = p[3]-p[2], d = p[0]-p[2];
			double a = dot(u,u), b = dot(u,v), c = dot(v,v), e = dot(u,d), f = dot(v,d);
			double det = a*c-b*b;
			double s = det > 1e-15*a*c ? clamp((b*f-c*e)/det,0,1) : 0;
			double t = clamp((b*s+f)/std::max(c,1e-24),0,1);
			s = clamp((b*t-e)/std::max(a,1e-24),0,1);
			w[0] = 1-s;
			w[1] = s;
			w[2] = t-1;
			w[3] = -t;
		} else {
			nearest_on(p[0],p[1],p[2],p[3],w+1);
			w[0] = 1;
			for (int k = 1; k < 4; ++k)
				w[k] = -w[k];
		}
		V3 delta{};
		for (int i = 0; i < 4; ++i)
			delta = delta+p[i]*w[i];
		double distance = len(delta);
		if (!(distance > 1e-12))
			return false;
		hit.normal = delta*(1/distance);
		if (iteration > 0)
			hit.cap = std::max(.001,margin+.25*len(velocity[0]-velocity[2]));
		hit.gap = std::min(margin,distance);
		if (distance <= margin+1e-8)
			return true;
		double closing = 0;
		int split = edges ? 2 : 1;
		for (int i = 0; i < split; ++i)
			for (int j = split; j < 4; ++j)
				closing = std::max(closing,dot(hit.normal,velocity[j]-velocity[i]));
		if (closing*(1-time) < distance-margin)
			return false;
		time += (distance-margin)/closing;
	}
	return true;
}
}

void Cloth::sweep(const std::vector<V3>& old, const Shell& shell, int part) {
	const int n = int(old.size());
	std::vector<V3> start(old), end(x_);
	for (size_t i = 0; i < shell.was.size(); ++i) {
		V3 d = (shell.now[i]-shell.was[i])*(1./parts);
		start.push_back(shell.was[i]+d*part);
		end.push_back(shell.was[i]+d*(part+1));
	}
	std::vector<SweepBox> box;
	std::vector<double> inv(start.size());
	for (int i = 0; i < int(start.size()); ++i) {
		box.push_back({start[i],start[i]});
		box.back().include(end[i]);
		if (i < n && held_[i] < 0)
			inv[i] = 1/std::max(mass_[i],5e-6);
	}
	std::vector<SweptContact> contacts;
	auto test = [&](int a, int b, int c, int d, bool edges) {
		if (a == c || a == d || b == c || b == d || (!edges && a == b))
			return;
		SweptContact hit{{a,b,c,d},{},{},0};
		V3 p[4], v[4];
		for (int k = 0; k < 4; ++k) {
			int i = hit.id[k];
			p[k] = start[i];
			v[k] = end[i]-start[i];
		}
		if (advance(hit,edges,p,v,sweep_gap))
			contacts.push_back(hit);
	};
	using Feature = std::array<int,3>;
	std::vector<Feature> faces, edges;
	std::vector<std::vector<int>> seen(start.size());
	auto collect = [&](const auto& indices, int offset) {
		for (size_t i = 0; i < indices.size(); i += 3) {
			Feature f;
			for (int k = 0; k < 3; ++k)
				f[k] = offset+int(indices[i+k]);
			faces.push_back(f);
			for (int k = 0; k < 3; ++k) {
				auto [a,b] = std::minmax(f[k],f[(k+1)%3]);
				auto& row = seen[a];
				if (std::find(row.begin(),row.end(),b) != row.end())
					continue;
				row.push_back(b);
				edges.push_back({a,b,b});
			}
		}
	};
	collect(tris_,0);
	int cloth_edges = int(edges.size());
	collect(shell.tris,n);
	double cell = std::max(.008,edge_*1.6);
	auto broad = [&](const auto& features, bool pair) {
		std::vector<SweepBox> bounds;
		V3 pad{sweep_gap,sweep_gap,sweep_gap};
		for (auto f : features) {
			SweepBox b = box[f[0]];
			for (int k : f) {
				b.include(box[k].lo);
				b.include(box[k].hi);
			}
			bounds.push_back({b.lo-pad,b.hi+pad});
		}
		Cells grid(int(features.size()),cell,[&](int i,V3& lo,V3& hi) {
			lo = bounds[i].lo;
			hi = bounds[i].hi;
			return true;
		});
		std::vector<int> stamp(features.size(),-1);
		for (int i = 0; i < (pair ? cloth_edges : int(start.size())); ++i) {
			SweepBox b = pair ? bounds[i] : box[i];
			auto visit = [&](int j) {
				if (stamp[j] == i || (pair && j <= i) || (!pair && i >= n && features[j][0] >= n))
					return;
				stamp[j] = i;
				if (!bounds[j].overlaps(b))
					return;
				auto f = features[j];
				if (pair)
					test(edges[i][0],edges[i][1],f[0],f[1],true);
				else
					test(i,f[0],f[1],f[2],false);
			};
			for (int x = int(std::floor(b.lo.x/cell)); x <= int(std::floor(b.hi.x/cell)); ++x)
				for (int y = int(std::floor(b.lo.y/cell)); y <= int(std::floor(b.hi.y/cell)); ++y)
					for (int z = int(std::floor(b.lo.z/cell)); z <= int(std::floor(b.hi.z/cell)); ++z)
						grid.near({(x+.5)*cell,(y+.5)*cell,(z+.5)*cell},visit);
		}
	};
	broad(faces,false);
	broad(edges,true);
	for (int pass = 0; pass < 8; ++pass) {
		bool changed = false;
		for (const auto& hit : contacts) {
			double depth = hit.gap, scale = 0;
			for (int k = 0; k < 4; ++k) {
				int i = hit.id[k];
				depth -= hit.w[k]*dot(end[i],hit.normal);
				scale += inv[i]*hit.w[k]*hit.w[k];
			}
			if (depth <= 1e-9 || scale < 30)
				continue;
			changed = true;
			if (!pass)
				++sweep_contacts;
			for (int k = 0; k < 4; ++k) {
				int i = hit.id[k];
				double step = depth*inv[i]*hit.w[k]/scale;
				end[i] = end[i]+hit.normal*clamp(step,-hit.cap,hit.cap);
			}
		}
		if (!changed)
			break;
	}
	// Contact impulses from neighbouring folds can move a vertex through
	// a different body triangle. Refresh its support at the end of the step.
	if (!shell.tris.empty()) {
		const double reach = .013;
		Cells body(int(shell.tris.size()/3),.025,[&](int t,V3& lo,V3& hi) {
			const auto* f = &shell.tris[3*t];
			SweepBox b{end[n+f[0]],end[n+f[0]]};
			b.include(end[n+f[1]]);
			b.include(end[n+f[2]]);
			V3 pad{reach,reach,reach};
			lo = b.lo-pad;
			hi = b.hi+pad;
			return true;
		});
		for (int i = 0; i < n; ++i) {
			if (!inv[i])
				continue;
			V3 p = end[i], direction{}, offset{};
			double best = reach*reach;
			body.near(p,[&](int t) {
				const auto* f = &shell.tris[3*t];
				V3 a = end[n+f[0]], b = end[n+f[1]], c = end[n+f[2]];
				double w[3];
				nearest_on(p,a,b,c,w);
				V3 delta = p-(a*w[0]+b*w[1]+c*w[2]);
				double r = dot(delta,delta);
				if (r < best) {
					best = r;
					offset = delta;
					direction = unit(out_[f[0]]*w[0]+out_[f[1]]*w[1]+out_[f[2]]*w[2]);
				}
			});
			double depth = off_[i]-dot(offset,direction);
			if (best < reach*reach && depth > 0)
				end[i] = p+direction*std::min(.004,depth);
		}
	}
	std::copy_n(end.begin(),n,x_.begin());
}
