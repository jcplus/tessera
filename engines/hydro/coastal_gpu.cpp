#include "coastal.hpp"
#include "coastal_shader.inc"

#include <algorithm>
#include <cmath>
#include <mutex>

namespace tessera::hydro {
namespace {

const std::string kSource = std::string(R"(
#include <metal_stdlib>
using namespace metal;
#define INLINE inline
#define V2 float2
#define V4 float4
#define OUT(T) thread T&
#define COAST_DECL const device V4* params, const device V4* modelBed, const device V4* inputState, const device float* weights, device V4* faces, device float* budget, device V4* outputState, device V2* discharge
#define COAST_READ , COAST_DECL
#define COAST_USE ,params,modelBed,inputState,weights,faces,budget,outputState,discharge
#define C_AT(dx,dz) coast_at(x+(dx),z+(dz),n)
#define C_NODE(dx,dz,turn) coast_cell(C_AT(dx,dz), turn COAST_USE)
)") +
kCoastalCompute + R"(
#define COAST_BIND const device V4* params [[buffer(0)]], const device V4* modelBed [[buffer(1)]], const device V4* inputState [[buffer(2)]], const device float* weights [[buffer(3)]], device V4* faces [[buffer(4)]], device float* budget [[buffer(5)]], device V4* outputState [[buffer(6)]], device V2* discharge [[buffer(7)]]
kernel void run_coast_faces(COAST_BIND, uint i [[thread_position_in_grid]]) {
  if (i < uint(params[0].x * params[0].x)) coast_faces(int(i) COAST_USE);
}
kernel void run_coast_budget(COAST_BIND, uint i [[thread_position_in_grid]]) {
  if (i < uint(params[0].x * params[0].x)) coast_budget(int(i) COAST_USE);
}
kernel void run_coast_update(COAST_BIND, uint i [[thread_position_in_grid]]) {
  if (i < uint(params[0].x * params[0].x)) coast_update(int(i) COAST_USE);
}
kernel void run_coast_crest(COAST_BIND, uint i [[thread_position_in_grid]]) {
  if (i < uint(params[0].x * params[0].x)) coast_crest(int(i) COAST_USE);
}
)";

using Quad = std::array<float, 4>;
constexpr float kScale = Coastal::model_scale;

}  // namespace

double Coastal::advance_gpu(int n, float gravity, float dt, const std::vector<float>& bed,
	const std::vector<Pair>& barriers, std::vector<float>& depth, std::vector<Pair>& flow,
	std::vector<Pair>& speed, std::vector<float>& foam) {
	const size_t count = depth.size();
	if (!program_) {
		static std::mutex mutex;
		static std::shared_ptr<gpu::Program> compiled;
		std::lock_guard lock(mutex);
		if (!compiled) {
			std::string error;
			compiled = gpu::compile(kSource, &error, "coastal");
			if (!compiled)
				throw Error(error);
		}
		program_ = compiled;
	}
	const std::array<size_t, 8> sizes{
		sizeof(Quad), count * sizeof(Quad), count * sizeof(Quad), 1518 * sizeof(float),
		3 * count * sizeof(Quad), count * sizeof(float), count * sizeof(Quad), count * sizeof(Pair),
	};
	for (size_t i = 0; i < sizes.size(); ++i)
		if (!buffers_[i] || buffers_[i]->bytes != sizes[i])
			buffers_[i] = gpu::buffer(sizes[i]);
	float* weights = static_cast<float*>(buffers_[3]->data);
	for (const Layer& layer : layers_) {
		weights = std::copy(layer.weights.begin(), layer.weights.end(), weights);
		weights = std::copy(layer.bias.begin(), layer.bias.end(), weights);
	}
	const float clock = std::sqrt(kScale * 9.81f / gravity);
	const float step = dt * 120.f / clock;
	const int passes = std::max(1, int(std::ceil(step)));
	const float part = step / float(passes), unit = kScale * passes / dt;
	auto* model = static_cast<Quad*>(buffers_[1]->data);
	auto* state = static_cast<Quad*>(buffers_[2]->data);
	*static_cast<Quad*>(buffers_[0]->data) = {float(n), part, (sea_level_ - bed.front()) / kScale, 0.f};
	momentum_.resize(count);
	for (size_t i = 0; i < count; ++i) {
		const float datum = bed.front();
		model[i] = {(bed[i] - datum) / kScale, (barriers[i].x - datum) / kScale, (barriers[i].z - datum) / kScale, 0.f};
		state[i] = {depth[i] / kScale, momentum_[i].x, momentum_[i].z, foam[2 * i]};
	}
	std::vector<gpu::Buffer*> ready;
	for (auto& b : buffers_)
		ready.push_back(b.get());
	gpu::Batch batch;
	for (int pass = 0; pass < passes; ++pass) {
		batch.dispatch(*program_, "run_coast_faces", ready, count);
		batch.dispatch(*program_, "run_coast_budget", ready, count);
		batch.dispatch(*program_, "run_coast_update", ready, count);
		std::swap(ready[2], ready[6]);
		batch.dispatch(*program_, "run_coast_crest", ready, count);
		std::swap(ready[2], ready[6]);
	}
	batch.run();

	const auto* result = static_cast<const Quad*>(ready[2]->data);
	const auto* across = static_cast<const Pair*>(ready[7]->data);
	double change = 0;
	for (size_t i = 0; i < count; ++i) {
		const Quad v = result[i];
		const float h = v[0] * kScale;
		change = std::max(change, double(std::abs(h - depth[i])));
		depth[i] = h;
		momentum_[i] = {v[1], v[2]};
		foam[2 * i] = v[3];
		flow[i] = {across[i].x * unit, across[i].z * unit};
		speed[i] = {flow[i].x / std::max(h, .001f), flow[i].z / std::max(h, .001f)};
	}
	return change;
}

}  // namespace tessera::hydro
