#include "coastal_appearance.hpp"
#include "coastal_sources.inc"
#include "water_model.inc"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <mutex>

#include "tessera/kernel/context.hpp"
#include "tessera/kernel/crew.hpp"
#include "tessera/kernel/gpu.hpp"
#include "tessera/kernel/scene.hpp"

namespace tessera::render {
namespace {
#define COAST_FN inline
#define COAST_ARGS , const float* meta, const float* cells, const float* coeff, float* features, float* result
using std::abs, std::exp, std::log, std::clamp;
#include "coastal_caustics.inl"
#undef COAST_ARGS
#undef COAST_FN

const std::string kCausticMetal = std::string(R"(
#include <metal_stdlib>
using namespace metal;
#define COAST_FN inline
#define COAST_ADDR const device float* meta, const device float* cells, const device float* coeff, device float* features, device float* result
#define COAST_ARGS , COAST_ADDR
)") + kCoastalCaustics + R"(
#define COAST_BIND const device float* meta [[buffer(0)]], const device float* cells [[buffer(1)]], const device float* coeff [[buffer(2)]], device float* features [[buffer(3)]], device float* result [[buffer(4)]]
kernel void coast_caustic_features(COAST_BIND, uint i [[thread_position_in_grid]]) {
	if (i < uint(meta[0]*meta[0])) coast_caustic_features(int(i),meta,cells,coeff,features,result);
}
kernel void coast_caustic_light(COAST_BIND, uint i [[thread_position_in_grid]]) {
	if (i < uint(meta[0]*meta[0])) coast_caustic_light(int(i),meta,cells,coeff,features,result);
}
)";

void caustics(float* cells, int n, float model_scale, bool on_device) {
	const std::array<float, 2> meta{float(n), model_scale};
	const size_t count = size_t(n) * n;
	if (on_device) {
		static std::mutex mutex;
		static std::shared_ptr<gpu::Program> compiled;
		std::shared_ptr<gpu::Program> program;
		{
			std::lock_guard lock(mutex);
			if (!compiled) {
				std::string error;
				compiled = gpu::compile(kCausticMetal, &error, "coastal_optics");
				if (!compiled) throw Error(error);
			}
			program = compiled;
		}
		auto a = gpu::buffer(sizeof(meta)), b = gpu::buffer(count*6*4), w = gpu::buffer(water_model::cau.size()*4),
		     f = gpu::buffer(count*8*4), r = gpu::buffer(count*4);
		std::memcpy(a->data, meta.data(), sizeof(meta));
		std::memcpy(b->data, cells, count*6*4);
		std::memcpy(w->data, water_model::cau.data(), water_model::cau.size()*4);
		gpu::Batch batch;
		const std::vector<gpu::Buffer*> buffers{a.get(),b.get(),w.get(),f.get(),r.get()};
		batch.dispatch(*program, "coast_caustic_features", buffers, count);
		batch.dispatch(*program, "coast_caustic_light", buffers, count);
		batch.run();
		const auto* light = static_cast<const float*>(r->data);
		for (size_t i = 0; i < count; ++i) cells[6*i+5] = light[i];
	} else {
		std::vector<float> features(count*8), light(count);
		share_out(n, 12, [&](int from, int to) {
			for (int i = from*n; i < to*n; ++i)
				coast_caustic_features(i,meta.data(),cells,water_model::cau.data(),features.data(),light.data());
		});
		share_out(n, 12, [&](int from, int to) {
			for (int i = from*n; i < to*n; ++i)
				coast_caustic_light(i,meta.data(),cells,water_model::cau.data(),features.data(),light.data());
		});
		for (size_t i = 0; i < count; ++i) cells[6*i+5] = light[i];
	}
}

}  // namespace

bool coastal_appearance(const Context& ctx, const Mesh& water, Around& around, float metres_per_unit, bool device) {
	if (water_model::water.empty() || water_model::cau.empty()) return false;
	const Channel* bed = ctx.find("terrain.height");
	const Channel* depth = ctx.find("hydro.depth");
	if (!bed || !depth) return false;
	if (water.ids.empty() || water.positions.size() != water.ids.size()*3) return false;
	std::vector<float> level(depth->data.size());
	for (size_t i = 0; i < water.ids.size(); ++i)
		if (water.ids[i] < level.size()) level[water.ids[i]] = water.positions[i*3+1];
	const Channel* colors = ctx.find("terrain.cover"), *sand = ctx.find("sand.depth"), *face = ctx.find("stone.face");
	const Json& boulders = ctx.record("stone.instances");
	const int n = std::min(512,ctx.n);
	const float step = float(ctx.n-1)/float(n-1), optical_scale = .25f*metres_per_unit;
	const size_t base = around.q.size();
	std::vector<float> cells(size_t(n)*n*6);
	share_out(n, 12, [&](int from, int to) {
		for (int z = from; z < to; ++z) for (int x = 0; x < n; ++x) {
			const int ix = int(std::lround(x*step)), iz = int(std::lround(z*step));
			const size_t i = size_t(iz)*ctx.n + ix;
			float* p = &cells[(size_t(z)*n+x)*6];
			p[0] = bed->data[i] + (face && face->comps >= 2 ? .65f*std::max(0.f,face->cell(i)[0]) : 0.f);
			p[1] = depth->data[i] > .015f ? level[i] : p[0];
			for (int c = 0; c < 3; ++c) {
				constexpr float plain[3] = {.40f,.42f,.37f}, beach[3] = {.82f,.71f,.49f};
				const float* coat = colors && colors->comps >= 4 ? colors->cell(i) : nullptr;
				float color = coat ? plain[c]+(coat[c]-plain[c])*std::clamp(coat[3],0.f,1.f) : plain[c];
				if (sand) color += (beach[c]-color)*std::clamp(sand->data[i]/.15f,0.f,1.f);
				p[2+c] = std::pow(std::clamp(color,0.f,1.f),2.2f);
			}
		}
	});
	for (const auto& rock : boulders.items()) {
		const double cx = rock[1].number(), cz = rock[2].number(), radius = rock[3].number()*.5;
		if (radius < .4) continue;
		const int x0 = std::max(0,int(std::floor((cx-radius)/step))), x1 = std::min(n-1,int(std::ceil((cx+radius)/step)));
		const int z0 = std::max(0,int(std::floor((cz-radius)/step))), z1 = std::min(n-1,int(std::ceil((cz+radius)/step)));
		for (int z = z0; z <= z1; ++z) for (int x = x0; x <= x1; ++x) {
			const double dx = (x*step-cx)/radius, dz = (z*step-cz)/radius, r = dx*dx+dz*dz;
			if (r >= 1) continue;
			float* p = &cells[(size_t(z)*n+x)*6];
			const float h = bed->data[size_t(std::lround(z*step))*ctx.n+size_t(std::lround(x*step))];
			p[0] = std::max(p[0], h + float(radius*1.1*std::sqrt(1-r)));
			p[2] = .4f; p[3] = .38f; p[4] = .34f;
		}
	}
	caustics(cells.data(),n,optical_scale,device);
	around.q[32] = float(base); around.q[33] = float(n); around.q[34] = step; around.q[35] = optical_scale;
	around.q.insert(around.q.end(),cells.begin(),cells.end());
	around.q.insert(around.q.end(),water_model::water.begin(),water_model::water.end());
	return true;
}
}  // namespace tessera::render
