// The march through a box of smoke and flames, written once in the language
// the CPU and Metal compilers share; tools/shader_twin.py writes the Vulkan
// twin.
//
//   k  0..2 eye; 4..6 the way it looks, 8..10 and 12..14 from there to the
//      right and upper rim of the picture; 7 is 1 if views are parallel; 11, 15 width and
//      height; 16..18 least corner of the box, 19 metres to a cell, 20..22
//      cells; 23 share of light that smoke sends on; 24..26 towards the sun;
//      28..30 sunlight, 32..34 light from above, 36..38 from below, 40..42
//      firelight; 44..46 colour of the air before it and 48..50 how much of it
//      there is; 52 how far the fine shapes have risen, metres;
//      53 how much soot makes a flame; 54 rays
//   v  8 to a cell: what smoke takes from a beam, 1/m; share of the sun and of
//      the sky that gets there; what soot in flames takes, 1/m; their light a
//      metre, red, green and blue; firelight
//   s  3 to a ray: the column and row of its pixel, and how far one sees there
SMOKE_LAWS(
HELP float grain(int x, int y, int z) {
  uint h = uint(x) * 73856093u ^ uint(y) * 19349663u ^ uint(z) * 83492791u;
  h = (h ^ (h >> 13)) * 1540483477u;
  h = (h ^ (h >> 15)) * 668265263u;
  return float((h ^ (h >> 16)) & 65535u) / 65535.f;
}
// Three smooth random numbers, -1 to 1.
HELP float3 stirred(float3 at) {
  float fx = floor(at.x), fy = floor(at.y), fz = floor(at.z), u = at.x - fx, o = at.y - fy, t = at.z - fz;
  float3 sum = float3(0.f, 0.f, 0.f);
  u = u * u * (3.f - 2.f * u);
  o = o * o * (3.f - 2.f * o);
  t = t * t * (3.f - 2.f * t);
  for (int e = 0; e < 8; ++e) {
    int x = int(fx) + (e & 1), y = int(fy) + ((e >> 1) & 1), z = int(fz) + (e >> 2);
    float part = ((e & 1) != 0 ? u : 1.f - u) * ((e & 2) != 0 ? o : 1.f - o) * ((e & 4) != 0 ? t : 1.f - t);
    sum = sum + float3(grain(x, y, z), grain(x + 57, y, z), grain(x, y, z + 91)) * part;
  }
  return float3(sum.x * 2.f - 1.f, sum.y * 2.f - 1.f, sum.z * 2.f - 1.f);
}

HELP float4 seen_through(FIELDS int id) {
  float a = (s[id * 3] + .5f) / k[11] * 2.f - 1.f, b = 1.f - (s[id * 3 + 1] + .5f) / k[15] * 2.f;
  float3 eye = float3(k[0], k[1], k[2]), way = float3(k[4], k[5], k[6]);
  float3 off = float3(k[8], k[9], k[10]) * a + float3(k[12], k[13], k[14]) * b;
  if (k[7] > .5f) eye = eye + off;
  else way = way + off;
  // In cells from the least corner; t counts metres along the middle view.
  float3 from = (eye - float3(k[16], k[17], k[18])) * (1.f / k[19]), go = way * (1.f / k[19]);
  float begin = 0.f, end = s[id * 3 + 2];
  for (int i = 0; i < 3; ++i) {
    float o = i == 0 ? from.x : i == 1 ? from.y : from.z, g = i == 0 ? go.x : i == 1 ? go.y : go.z, high = k[20 + i];
    if (abs(g) < 1e-7f) {
      if (o < 0.f || o > high) return float4(0.f, 0.f, 0.f, 0.f);
      continue;
    }
    float p = (0.f - o) / g, q = (high - o) / g;
    begin = max(begin, min(p, q));
    end = min(end, max(p, q));
  }
  if (end <= begin) return float4(0.f, 0.f, 0.f, 0.f);
  float pace = sqrt(dot(go, go)), stretch = sqrt(dot(way, way));
  int steps = min(int((end - begin) * pace * 2.f) + 1, 400);
  float step = (end - begin) / float(steps), metres = step * stretch;
  // How light turns in smoke: mostly on, a little back.
  float along = (way.x * k[24] + way.y * k[25] + way.z * k[26]) / stretch, g2 = 1.16f - .8f * along;
  float turned = min(.7f * .84f / (g2 * sqrt(g2)) + .3f, 1.1f);
  int nx = int(k[20]), ny = int(k[21]);
  float left = 1.f;
  float3 smoke = float3(0.f, 0.f, 0.f), glow = float3(0.f, 0.f, 0.f);
  for (int n = 0; n < steps && left > .004f; ++n) {
    float3 at = from + go * (begin + (float(n) + .5f) * step);
    // Curls finer than the cells, carried up with the gas.
    float3 curl = stirred(float3(at.x * .9f, at.y * .55f - k[52] / k[19] * .55f, at.z * .9f));
    float fade = min(1.f, min(min(min(at.x, k[20] - at.x), min(at.z, k[22] - at.z)), k[21] - at.y) / 5.f);
    at = at + curl * .62f;
    float gx = clamp(at.x - .5f, 0.f, k[20] - 1.001f), gy = clamp(at.y - .5f, 0.f, k[21] - 1.001f), gz = clamp(at.z - .5f, 0.f, k[22] - 1.001f);
    int x = int(gx), y = int(gy), z = int(gz);
    float u = gx - float(x), o = gy - float(y), t = gz - float(z);
    float dense = 0.f, sun = 0.f, sky = 0.f, soot = 0.f, red = 0.f, green = 0.f, blue = 0.f, fire = 0.f;
    for (int e = 0; e < 8; ++e) {
      int c = (((z + (e >> 2)) * ny + y + ((e >> 1) & 1)) * nx + x + (e & 1)) * 8;
      float part = ((e & 1) != 0 ? u : 1.f - u) * ((e & 2) != 0 ? o : 1.f - o) * ((e & 4) != 0 ? t : 1.f - t);
      dense += part * v[c];
      sun += part * v[c + 1];
      sky += part * v[c + 2];
      soot += part * v[c + 3];
      red += part * v[c + 4];
      green += part * v[c + 5];
      blue += part * v[c + 6];
      fire += part * v[c + 7];
    }
    dense = dense * max(0.f, 1.f + .45f * curl.y) * fade;
    if (soot > 0.f) {
      // Flames are sheets that part and close, drawn out upwards.
      float3 lick = stirred(float3(at.x * .62f + 31.f, at.y * .26f - k[52] / k[19] * .3f, at.z * .62f));
      float torn = soot / (soot + k[53]) * 1.5f + lick.x * .75f + curl.x * .3f - .5f;
      torn = clamp(torn * 1.7f, 0.f, 1.5f);
      soot = soot * torn;
      red = red * torn;
      green = green * torn;
      blue = blue * torn;
    }
    float all = dense + soot;
    if (all < 1e-5f) continue;
    float kept = exp(-all * metres), part = left * (1.f - kept) / all;
    float3 lit = float3(k[28], k[29], k[30]) * (sun * turned) + float3(k[32], k[33], k[34]) * sky + float3(k[36], k[37], k[38]) + float3(k[40], k[41], k[42]) * fire;
    smoke = smoke + lit * (part * dense * k[23]);
    glow = glow + float3(red, green, blue) * (part * fade);
    left = left * kept;
  }
  float hides = 1.f - left;
  // Light too strong to show goes pale.
  glow = float3(1.f - exp(-glow.x), 1.f - exp(-glow.y), 1.f - exp(-glow.z));
  return float4((smoke.x + glow.x) * (1.f - k[48]) + k[44] * k[48] * hides, (smoke.y + glow.y) * (1.f - k[49]) + k[45] * k[49] * hides,
                (smoke.z + glow.z) * (1.f - k[50]) + k[46] * k[50] * hides, hides);
}
)
