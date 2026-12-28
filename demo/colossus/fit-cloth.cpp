// Relax independently drafted panels with their shared seam lines held.
#include "tessera/body/cloth.hpp"
#include <iostream>
#include <map>
#include <algorithm>
#include <cmath>
using namespace tessera;
using namespace tessera::body;
int main() {
	std::string name;
	int count, triangles;
	while (std::cin >> name >> count >> triangles) {
		const Fabric* f = fabric(name);
		if (!f || count <= 0 || triangles <= 0)
			return 1;
		std::vector<V3> pattern(count);
		std::vector<uint32_t> faces(3*triangles);
		std::map<std::pair<int,int>,int> edges;
		std::vector<bool> sewn(count);
		for (int i = 0; i < count; i++) {
			auto &p = pattern[i];
			std::cin >> p.x >> p.y >> p.z;
		}
		for (auto& v : faces)
			if (!(std::cin >> v) || v >= pattern.size())
				return 2;
		for (int j = 0; j < triangles*3; j += 3)
			for (int k = 0; k < 3; k++)
				++edges[std::minmax(faces[j+k],faces[j+(k+1)%3])];
		for (const auto& [edge, amount] : edges)
			if (amount != 2)
				sewn[edge.first] = sewn[edge.second] = true;
		Cloth cloth;
		cloth.lay_mesh(pattern,faces,*f);
		std::vector<V3> held;
		for (int i = 0; i < count; i++) {
			cloth.near(i,f->thickness*.5);
			if (sewn[i]) {
				cloth.hold(i);
				held.push_back(pattern[i]);
			}
		}
		Shell shell;

		cloth.sweep_gap = f->thickness*.5;
		cloth.step(1./30,held,shell,[](V3){return V3{};});
		for (int i = 0; i < count; i++) {
			const auto delta = cloth.at()[i]-pattern[i];
			auto tangent = delta;
			if (!std::isfinite(len(tangent)))
				return 3;
			tangent = tangent*std::min(1.,.003/std::max(1e-12,len(tangent)));
			std::cout << tangent.x << " " << tangent.y << " " << tangent.z << " " << f->thickness << " " << sewn[i] << "\n";
		}
	}
}
