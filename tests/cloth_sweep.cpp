#include "tessera/body/cloth.hpp"
#include <cassert>
#include <stdexcept>

using namespace tessera;
using namespace tessera::body;

int main() {
	// Both endpoints miss the other sheet. The interior of the step crosses.
	for (bool enabled : {false,true}) {
		Cloth c;
		c.sweep_gap = enabled ? .001 : 0;
		c.parts = 1;
		c.sweeps = 0;
		const auto& f = *fabric("cotton");
		c.lay_mesh({{0,.014,0},{.01,.014,0},{0,.014,.01}}, {0,1,2}, f);
		c.go({0,-3,0});
		Shell body;
		body.was = {{-.04,0,-.04},{-.04,0,.08},{.08,0,-.04}};
		body.now = body.was;
		body.tris = {0,1,2};
		c.step(.01,{},body,[](V3){return V3{};});
		assert((c.at()[0].y > 0) == enabled);
		assert((c.sweep_contacts > 0) == enabled);
	}
	// Two narrow crossing edges: no vertex lands inside the opposite face.
	Cloth pair;
	pair.parts = 1;
	pair.sweeps = 0;
	pair.sweep_gap = .0008;
	const auto& f = *fabric("cotton");
	pair.lay_mesh({{-.03,0,0},{.03,0,0},{.03,0,.002}}, {0,1,2}, f);
	pair.lay_mesh({{0,.01,-.03},{0,.01,.03},{.002,.01,.03}}, {0,1,2}, f);
	for (int i = 0; i < 3; ++i)
		pair.hold(i);
	pair.go({0,-2,0});
	pair.step(.01,{{-.03,0,0},{.03,0,0},{.03,0,.002}},{},[](V3){return V3{};});
	assert(pair.sweep_contacts && pair.at()[3].y+pair.at()[4].y > 0);
	Cloth c;
	try {
		c.lay_mesh({{},{},{}},{0,1,2},*fabric("cotton"));
		assert(false);
	} catch (const std::runtime_error&) {
		assert(c.at().empty());
	}
}
