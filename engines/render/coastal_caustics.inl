// Two spatial inference passes. The first produces eight signed features;
// the second gathers its 5x5 neighborhood and decodes irradiance.
COAST_FN int coast_neighbor(int i, int x, int z, int n) {
	return clamp(i / n + z, 0, n - 1) * n + clamp(i % n + x, 0, n - 1);
}

COAST_FN float coast_softplus(float a) { return log(1.f + exp(clamp(a, -24.f, 24.f))); }

COAST_FN void coast_caustic_features(int i COAST_ARGS) {
	int n = int(meta[0]), stride = 6;
	float level = cells[stride * i + 1], depth = (level - cells[stride * i]) * meta[1];
	float d = clamp(depth, .08f, 1.5f);
	for (int j = 0; j < 8; ++j) {
		float v = coeff[200+j] + coeff[192+j] * (d - .6f);
		if (depth > 0.f) {
			int k = 0;
			for (int z = -2; z <= 2; ++z) for (int x = -2; x <= 2; ++x) {
				if (x == 0 && z == 0) continue;
				int p = stride * coast_neighbor(i,x,z,n);
				float h = cells[p+1] > cells[p] ? cells[p+1] : level;
				v += (h - level) * meta[1] * (d * 60.f) * coeff[(k++)*8+j];
			}
		}
		features[i*8+j] = v / (1.f + abs(v));
	}
}

COAST_FN void coast_caustic_light(int i COAST_ARGS) {
	int n = int(meta[0]), at = i*6;
	float depth = (cells[at+1] - cells[at]) * meta[1];
	if (depth <= 0.f) { result[i] = 1.f; return; }
	float d = clamp(depth, .08f, 1.5f);
	float a[16];
	for (int j = 0; j < 16; ++j)
		a[j] = coeff[3424+j] + coeff[3408+j] * (d - .6f);
	int k = 0;
	for (int z = -2; z <= 2; ++z) for (int x = -2; x <= 2; ++x) {
		int p = 8 * coast_neighbor(i,x,z,n);
		for (int c = 0; c < 8; ++c) {
			float v = features[p+c];
			for (int j = 0; j < 16; ++j) a[j] += v * coeff[208+16*k+j];
			++k;
		}
	}
	float light = coeff[3456];
	for (int j = 0; j < 16; ++j) light += coeff[3440+j] * a[j] / (1.f + abs(a[j]));
	result[i] = coast_softplus(light);
}
