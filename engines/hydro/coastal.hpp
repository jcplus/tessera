#pragma once

#include <array>
#include <vector>

#include "surf.hpp"
#include "tessera/kernel/json.hpp"
#include "tessera/kernel/gpu.hpp"

namespace tessera::hydro {

class Coastal {
 public:
	static constexpr float model_scale = 32.f;  // one-metre grid over the model's 1/32 m grid
	static bool built_in();
	static std::unique_ptr<Coastal> make_default();

	explicit Coastal(const Json& model);
	void clear();
	void sea_level(float level) { sea_level_ = level; }
	Json save(bool include_model = true) const;
	void seed(int n, float gravity, const std::vector<float>& depth, const std::vector<Pair>& face_speed);
	void load(const Json& state, size_t cells);

	// depth and bed in m, flow in m²/s across the positive edge of each cell.
	double advance(int n, float gravity, float seconds, const std::vector<float>& bed,
		const std::vector<Pair>& barriers, std::vector<float>& depth, std::vector<Pair>& flow,
			std::vector<Pair>& speed, std::vector<float>& foam);
	double advance_gpu(int n, float gravity, float seconds, const std::vector<float>& bed,
		const std::vector<Pair>& barriers, std::vector<float>& depth, std::vector<Pair>& flow,
		std::vector<Pair>& speed, std::vector<float>& foam);

 private:
	float sea_level_ = 0;
	struct Layer {
		int in, out;
		std::vector<float> weights, bias;
	};
	struct Cell { float h, b, e, w; Pair u; };
	struct Face { float mass = 0, normal = 0, along = 0, air = 0, left = 0, right = 0; };
	std::array<Layer, 3> layers_;
	std::shared_ptr<gpu::Program> program_;
	std::array<std::shared_ptr<gpu::Buffer>, 8> buffers_;
	std::vector<Pair> momentum_, next_;
	std::vector<Face> east_, south_;
	std::vector<Cell> cells_;
	std::vector<float> donor_, depth_, foam_, crest_depth_, crest_foam_;

	std::array<float, 6> infer(const std::array<float, 18>& x) const;
	Face face(Cell a, Cell b, Cell c, Cell d, Cell bu, Cell bd, Cell cu, Cell cd, float wall) const;
};
}
