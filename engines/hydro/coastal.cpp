#include "coastal.hpp"
#include "water_model.inc"

#include <algorithm>
#include <cmath>

#include "tessera/kernel/crew.hpp"

namespace tessera::hydro {
namespace {

constexpr float kScale = Coastal::model_scale;
constexpr float kGravity = 9.81f;
constexpr float kModelHz = 120.f;
constexpr float kMaxWeight = 100.f;
constexpr float kStill = 1e-7f;

float smooth(float a, float b, float v) {
	const float t = std::clamp((v - a) / (b - a), 0.f, 1.f);
	return t * t * (3.f - 2.f * t);
}

float squared(Pair u) { return u.x * u.x + u.z * u.z; }

std::vector<float> coefficients(const Json& json, size_t count) {
	if (!json.is_array() || json.size() != count)
		throw Error("coastal layer coefficient count does not match its shape");
	std::vector<float> values;
	values.reserve(count);
	for (const Json& v : json.items()) {
		if (!v.is_number() || !(std::abs(v.number()) <= kMaxWeight))
			throw Error("coastal layer coefficients must be finite and in [-100,100]");
		values.push_back(float(v.number()));
	}
	return values;
}

}  // namespace

Coastal::Coastal(const Json& model) {
	constexpr int widths[] = {18, 28, 28, 6};
	if (!model.is_array() || model.size() != layers_.size())
		throw Error("coastal flux model must have layers 18 → 28 → 28 → 6");
	for (size_t i = 0; i < layers_.size(); ++i) {
		const auto& layer = model[i];
		const int in = widths[i], out = widths[i + 1];
		if (!layer.is_object() || layer.num("i", 0) != in || layer.num("o", 0) != out)
			throw Error("coastal flux model must have layers 18 → 28 → 28 → 6");
		layers_[i] = {in, out, coefficients(layer.get("w"), size_t(in * out)), coefficients(layer.get("b"), size_t(out))};
	}
}

void Coastal::clear() { momentum_.clear(); }

bool Coastal::built_in() { return !water_model::flux.empty(); }

std::unique_ptr<Coastal> Coastal::make_default() {
	if (!built_in())
		return {};
	static const Json layers = Json::parse(std::string(water_model::flux));
	return std::make_unique<Coastal>(layers);
}

void Coastal::seed(int n, float gravity, const std::vector<float>& depth, const std::vector<Pair>& speed) {
	momentum_.resize(depth.size());
	const float time = std::sqrt(kScale * kGravity / gravity);
	for (size_t i = 0; i < depth.size(); ++i) {
		const float h = depth[i] / kScale;
		// Cell momentum is model depth times model velocity. The shallow
		// denominator belongs only to the inverse conversion in the flux stencil.
		const float unit = h * time / kScale;
		const float vx = (speed[i].x + (i % n ? speed[i - 1].x : speed[i].x)) * .5f;
		const float vz = (speed[i].z + (i >= size_t(n) ? speed[i - n].z : speed[i].z)) * .5f;
		momentum_[i] = h > 0 ? Pair{vx * unit, vz * unit} : Pair{};
	}
}

Json Coastal::save(bool include_model) const {
	Json r = Json::object(), model = Json::array();
	if (include_model) for (const Layer& l : layers_) {
		Json layer = Json::object();
		layer["i"] = l.in;
		layer["o"] = l.out;
		layer["w"] = Json::list(l.weights);
		layer["b"] = Json::list(l.bias);
		model.push(std::move(layer));
	}
	if (include_model) r["layers"] = std::move(model);
	std::vector<float> momentum;
	momentum.reserve(momentum_.size() * 2);
	for (const auto q : momentum_) {
		momentum.push_back(q.x);
		momentum.push_back(q.z);
	}
	r["momentum"] = Json::list(momentum);
	return r;
}

void Coastal::load(const Json& state, size_t cells) {
	if (!state.is_array() || (state.size() != 0 && state.size() != cells * 2))
		throw Error("invalid coastal momentum grid");
	std::vector<Pair> momentum(state.size() / 2);
	for (size_t i = 0; i < momentum.size(); ++i) {
		const double x = state[2 * i].number(), z = state[2 * i + 1].number();
		if (!std::isfinite(x) || !std::isfinite(z) || std::abs(x) + std::abs(z) > 1e5)
			throw Error("invalid coastal momentum");
		momentum[i] = {float(x), float(z)};
	}
	momentum_ = std::move(momentum);
}

std::array<float, 6> Coastal::infer(const std::array<float, 18>& x) const {
	std::array<float, 28> scratch[2]{};
	std::copy(x.begin(), x.end(), scratch[0].begin());
	for (size_t l = 0; l < layers_.size(); ++l) {
		const Layer& layer = layers_[l];
		const auto& from = scratch[l & 1];
		auto& to = scratch[1 - (l & 1)];
		std::copy(layer.bias.begin(), layer.bias.end(), to.begin());
		for (int i = 0; i < layer.in; ++i)
			for (int o = 0; o < layer.out; ++o)
				to[o] += from[i] * layer.weights[size_t(i * layer.out + o)];
		if (l + 1 < layers_.size())
			for (int o = 0; o < layer.out; ++o)
				to[o] /= 1.f + std::abs(to[o]);
	}
	std::array<float, 6> out{};
	std::copy_n(scratch[1].begin(), out.size(), out.begin());
	return out;
}

Coastal::Face Coastal::face(Cell a, Cell b, Cell c, Cell d, Cell bu, Cell bd, Cell cu, Cell cd, float wall) const {
	const float top = std::max({b.b, c.b, wall});
	const float left = std::max(0.f, b.e - top), right = std::max(0.f, c.e - top);
	if (std::max(left, right) <= 0)
		return {};
	const float tl = ((bu.e - b.e) * bu.w - (bd.e - b.e) * bd.w) * b.w;
	const float tr = ((cu.e - c.e) * cu.w - (cd.e - c.e) * cd.w) * c.w;
	std::array<float, 18> x{
		(right - left) * 6, (b.e - a.e) * a.w * b.w * 6, (d.e - c.e) * d.w * c.w * 6, tl * 3,
		tr * 3, a.u.x, b.u.x, c.u.x, d.u.x, b.u.z, c.u.z, (bu.u.z - bd.u.z + cu.u.z - cd.u.z) * .25f,
	};
	float mag2 = 0;
	for (int i = 0; i < 12; ++i) mag2 += x[i] * x[i];
	if (!(mag2 > kStill * kStill))
		return {};
	const float m = std::sqrt(mag2 + 1e-6f);
	for (int i = 0; i < 12; ++i) x[i] /= m;
	auto root = [](float h) { return std::sqrt(std::max(h, 0.f) + 1e-4f) - .01f; };
	x[12] = root(left);
	x[13] = root(right);
	x[14] = root(b.h);
	x[15] = root(c.h);
	x[16] = std::min(m, 3.f);
	x[17] = std::clamp((b.b - c.b) * 4, -1.5f, 1.5f);
	const auto y = infer(x);
	const float r = (.26666667f * m), v = r * std::max(left, right);
	const float mass = v * y[0], blend = 1.f / (1.f + std::exp(-3.f * y[2]));
	return { mass, v * y[1] * .5f, mass * (b.u.z * blend + c.u.z * (1.f - blend)),
		std::max(0.f, y[5]) * m / kModelHz, r * b.h * y[3], r * c.h * y[4] };
}

double Coastal::advance(int n, float gravity, float dt, const std::vector<float>& bed, const std::vector<Pair>& barriers,
	std::vector<float>& depth, std::vector<Pair>& flow, std::vector<Pair>& speed, std::vector<float>& foam) {
	const size_t count = depth.size();
	momentum_.resize(count);
	next_.resize(count);
	cells_.resize(count);
	east_.resize(count);
	south_.resize(count);
	donor_.resize(count);
	depth_.resize(count);
	foam_.resize(count);
	crest_depth_.resize(count);
	crest_foam_.resize(count);
	const float clock = std::sqrt(kScale * kGravity / gravity);
	const float step = (dt * kModelHz) / clock;
	const int passes = std::max(1, int(std::ceil(step)));
	const float part = step / float(passes);
	const float flux_mps = kScale * passes / dt;
	double peak = 0;
	// A datum near the bottom keeps the model invariant to world elevation offsets.
	const float datum = bed.front();
	const Face zero{};
	for (int p = 0; p < passes; ++p) {
		share_out(n, 12, [&](int from, int to) {
			for (int i = from * n; i < to * n; ++i) {
				const float h = depth[i] / kScale, b = (bed[i] - datum) / kScale;
				const float v = 2.f * h / (h * h + std::max(1e-4f, h * h));
				cells_[i] = {h, b, h + b, std::clamp(h / .02f, 0.f, 1.f), {v * momentum_[i].x, v * momentum_[i].z}};
			}
		});
		auto cell = [&](int x, int z, bool turn = false) {
			Cell c = cells_[std::clamp(z, 0, n - 1) * n + std::clamp(x, 0, n - 1)];
			if (turn)
				std::swap(c.u.x, c.u.z);
			return c;
		};
		share_out(n, 12, [&](int from, int to) {
			for (int z = from; z < to; ++z) for (int x = 0; x < n; ++x) {
				const int i = z * n + x;
				east_[i] = x + 1 == n ? zero : face(cell(x-1,z), cell(x,z), cell(x+1,z), cell(x+2,z),
					cell(x,z+1), cell(x,z-1), cell(x+1,z+1), cell(x+1,z-1), (barriers[i].x - datum) / kScale);
				south_[i] = z + 1 == n ? zero : face(cell(x,z-1,true), cell(x,z,true), cell(x,z+1,true), cell(x,z+2,true),
					cell(x+1,z,true), cell(x-1,z,true), cell(x+1,z+1,true), cell(x-1,z+1,true), (barriers[i].z - datum) / kScale);
			}
		});
		share_out(n, 12, [&](int from, int to) {
			for (int i = from * n; i < to * n; ++i) {
				const float outgoing = std::max(east_[i].mass, 0.f) + std::max(south_[i].mass, 0.f)
					+ (i % n ? std::max(-east_[i - 1].mass, 0.f) : 0.f) + (i >= n ? std::max(-south_[i - n].mass, 0.f) : 0.f);
				donor_[i] = outgoing > 0 ? std::min(1.f, cells_[i].h / (outgoing * part)) : 1.f;
			}
		});
		share_out(n, 12, [&](int from, int to) {
			for (int i = from * n; i < to * n; ++i) {
				auto limit = [&](Face f, int a, int b) {
					const float k = part * (f.mass == 0 ? 1.f : donor_[f.mass > 0 ? a : b]);
					f.mass *= k;
					f.normal *= k;
					f.along *= k;
					return f;
				};
				const bool west = i % n != 0, north = i >= n, east = i % n + 1 < n, south = i + n < n * n;
				const Face a = east ? limit(east_[i], i, i + 1) : zero, l = west ? limit(east_[i - 1], i - 1, i) : zero;
				const Face b = south ? limit(south_[i], i, i + n) : zero, u = north ? limit(south_[i - n], i - n, i) : zero;
				const float h = std::max(0.f, cells_[i].h - (a.mass - l.mass + b.mass - u.mass));
				Pair q{momentum_[i].x - (a.normal - l.normal + b.along - u.along) + part * (a.left + l.right),
					momentum_[i].z - (b.normal - u.normal + a.along - l.along) + part * (b.left + u.right)};
				if (h > .05f) {
					float sum = 0, wet = 0;
					Pair mean{};
					for (int k : {east ? i+1 : i, west ? i-1 : i, south ? i+n : i, north ? i-n : i}) {
						if (cells_[k].h <= .03f)
							continue;
						sum += cells_[k].e;
						mean.x += momentum_[k].x;
						mean.z += momentum_[k].z;
						wet += 1.f;
					}
					if (wet >= 3.f) {
						const float residual = std::abs(h + cells_[i].b - sum/wet);
						const float relax = .9f * std::clamp((residual-.09f)/.09f,0.f,1.f);
						q.x += (mean.x/wet-q.x)*relax;
						q.z += (mean.z/wet-q.z)*relax;
					}
					const float still = (sea_level_-datum)/kScale - cells_[i].b;
					if (still > 0 && std::abs(h-still) > .60f && std::abs(h-still) > std::abs(cells_[i].h-still)) {
						q.x *= .5f;
						q.z *= .5f;
					}
				}
				const float cap = (h > 1e-5f) ? std::min(1.f, 3 * h / std::sqrt(squared(q) + 1e-6f)) : 0;
				next_[i] = {q.x * cap, q.z * cap};
				depth_[i] = h * kScale;
				flow[i] = {a.mass * flux_mps, b.mass * flux_mps};
				speed[i] = {flow[i].x / std::max(depth_[i], .001f), flow[i].z / std::max(depth_[i], .001f)};

				auto tracer = [&](float f, int from, int to) { return f == 0 ? 0.f : f * foam[2 * (f > 0 ? from : to)]; };
				const float old = cells_[i].h;
				float c = (foam[2 * i] * old - (tracer(a.mass, i, i + 1) - tracer(l.mass, i - 1, i)
					+ tracer(b.mass, i, i + n) - tracer(u.mass, i - n, i))) / std::max(h, .002f);
				const int x = i % n, z = i / n;
				const Pair gb{(cell(x + 1, z).b - cell(x - 1, z).b) * 16.f, (cell(x, z + 1).b - cell(x, z - 1).b) * 16.f};
				const float slope = std::sqrt(squared(gb)), rise = (h - old) * kModelHz / part;
				const float run = (momentum_[i].x * gb.x + momentum_[i].z * gb.z) / (std::max(old, .02f) * (.15f + slope));
				const float hit = std::max(smooth(.35f, 1.3f, slope) * smooth(.10f, .60f, run),
					smooth(.5f, 1.6f, slope) * smooth(.10f, .42f, rise) * .8f) * smooth(.006f, .03f, old);
				const float adv = smooth(-.10f, .03f, rise), back = smooth(.4f, .08f, old) * smooth(.03f, .25f, -run) * (1.f - adv);
				c = std::clamp(c + part * (26.f * (a.air + l.air + b.air + u.air) * adv + hit * 5.5f / kModelHz) * (1 - c), 0.f, 1.f);
				c *= std::max(0.f, 1.f - part * (back * 1.6f + smooth(.010f, .002f, h) * 5 + 1.f / 1.6f) / kModelHz);
				foam_[i] = std::isfinite(c) ? c : 0;
			}
		});
		auto crest_face = [&](int a, int b) {
			const float l = depth_[a]/kScale, r = depth_[b]/kScale;
			if (std::min(l,r)<.022f) return 0.f;
			const float wall = b == a+1 ? barriers[a].x : barriers[a].z;
			if ((wall-datum)/kScale >= std::max(l+cells_[a].b,r+cells_[b].b))
				return 0.f;
			const float jump = (l-r)+(cells_[a].b-cells_[b].b);
			const float move = smooth(.026f,.090f,std::abs(jump))*std::abs(jump)*.24f*part;
			return jump >= 0 ? std::min(move,.22f*l) : -std::min(move,.22f*r);
		};
		share_out(n, 12, [&](int from, int to) {
			for (int i = from*n; i < to*n; ++i) {
				const float old = depth_[i]/kScale;
				if (old < .022f) {
					crest_depth_[i] = depth_[i];
					crest_foam_[i] = foam_[i];
					momentum_[i] = next_[i];
					continue;
				}
				const int east = i%n+1<n ? i+1 : i, west = i%n ? i-1 : i;
				const int north = i>=n ? i-n : i, south = i+n<n*n ? i+n : i;
				const float a = crest_face(i,east), b = crest_face(i,south), l = crest_face(west,i), u = crest_face(north,i);
				const float keep = old-std::max(a,0.f)-std::max(b,0.f)+std::min(l,0.f)+std::min(u,0.f);
				const float incoming[] = {-std::min(a,0.f),-std::min(b,0.f),std::max(l,0.f),std::max(u,0.f)};
				const int around[] = {east,south,west,north};
				float h = keep, wet_foam = keep*foam_[i];
				Pair q{next_[i].x*(keep/old),next_[i].z*(keep/old)};
				for (int j=0;j<4;++j) {
					const int k = around[j];
					h += incoming[j];
					const float take = incoming[j] / std::max(depth_[k]/kScale,.022f);
					q.x += next_[k].x*take;
					q.z += next_[k].z*take;
					wet_foam += foam_[k]*incoming[j];
				}
				const float damp = 1.f-.42f*smooth(.015f,.10f,(std::abs(a)+std::abs(b)+std::abs(l)+std::abs(u))/old);
				momentum_[i] = {q.x*damp,q.z*damp};
				crest_depth_[i] = h*kScale;
				crest_foam_[i] = wet_foam/std::max(h,1e-6f);
				flow[i].x += a*flux_mps;
				flow[i].z += b*flux_mps;
			}
		});
		for (size_t i = 0; i < count; ++i) {
			peak = std::max(peak, double(std::abs(crest_depth_[i] - depth[i])));
			foam[2 * i] = crest_foam_[i];
			speed[i] = {flow[i].x/std::max(crest_depth_[i],.001f),flow[i].z/std::max(crest_depth_[i],.001f)};
		}
		depth.swap(crest_depth_);
	}
	return peak;
}

}  // namespace tessera::hydro
