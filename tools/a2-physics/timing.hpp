#pragma once

#include "physics.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <utility>

namespace tessera::physics::probe {

enum Part : size_t { other, broad, collision_work, joints, contact_age, state_read, state_write, state_publish, size };
inline constexpr std::array names{"other", "broad", "collision_work", "joints", "contact_age", "state_read", "state_write", "state_publish"};
static_assert(names.size() == size);
using Clock = std::chrono::steady_clock;

enum Operation : size_t { impulse, contact_update, shape_test, ground_test, box_edges, operations };
struct Calls {
	uint32_t mix = 0x6f616d19u;
	unsigned count = 0, sampled = 0;
	double ms = 0, clock_ms = 0;
};

struct Sample {
	std::array<Calls, operations> calls;
	std::array<double, size> ms{};
	Clock::time_point last = Clock::now();
	Part part = other;

	void switch_to(Part next) {
		const auto now = Clock::now();
		ms[part] += std::chrono::duration<double, std::milli>(now - last).count();
		part = next;
		last = now;
	}
};

inline thread_local Sample* current = nullptr;
inline thread_local uint32_t step_seed = 0x928c0001;

// Coarse sections charge only the innermost phase.
struct Scope {
	Sample* sample;
	Part previous;
	explicit Scope(Part part) : sample(current && current->part != part ? current : nullptr),
		previous(sample ? sample->part : other) {
		if (sample) sample->switch_to(part);
	}
	~Scope() {
		if (sample) sample->switch_to(previous);
	}
};

// Sample local operations without taking a clock reading on every contact.
struct SampleScope {
	Calls* hit = nullptr;
	Clock::time_point start;
	explicit SampleScope(Operation operation) {
		if (!current) return;
		auto& call = current->calls[operation];
		++call.count;
		call.mix = call.mix * 1664525u + 1013904223u;
		if (call.mix >> 27) return;
		hit = &call;
		++hit->sampled;
		start = Clock::now();
	}
	~SampleScope() { finish(); }
	void finish() {
		if (!hit) return;
		const auto end = Clock::now();
		const auto empty = Clock::now();
		hit->ms += std::chrono::duration<double, std::milli>(end - start).count();
		hit->clock_ms += std::chrono::duration<double, std::milli>(empty - end).count();
		hit = nullptr;
	}
};

struct Tick {
	Context& ctx;
	Sample sample;
	Sample* previous = std::exchange(current, &sample);
	explicit Tick(Context& context) : ctx(context) {
		step_seed = step_seed * 1664525u + 1013904223u;
		sample.calls[impulse].mix ^= step_seed;
		sample.calls[contact_update].mix ^= step_seed ^ 0x92e49584;
		sample.calls[shape_test].mix ^= step_seed ^ 0xca4c55a6;
		sample.calls[ground_test].mix ^= step_seed ^ 0x2a723c3a;
		sample.calls[box_edges].mix ^= step_seed ^ 0x44377eb7;
	}
	~Tick() {
		sample.switch_to(other);
		current = previous;
		Json result = Json::object();
		for (size_t i = 0; i < names.size(); ++i)
			result[names[i]] = sample.ms[i];
		for (auto [part, name] : std::array{std::pair{impulse, "impulse"}, std::pair{contact_update, "contact_update"},
			std::pair{shape_test, "shape_test"}, std::pair{ground_test, "ground_test"}, std::pair{box_edges, "box_edges"}}) {
			const auto& calls = sample.calls[part];
			Json row = Json::object();
			row["count"] = calls.count, row["sampled"] = calls.sampled, row["ms"] = calls.ms, row["clock_ms"] = calls.clock_ms;
			result[name] = std::move(row);
		}
		ctx.records["physics.a2_timing"] = std::move(result);
	}
};

}  // namespace tessera::physics::probe
