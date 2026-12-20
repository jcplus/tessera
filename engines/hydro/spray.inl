// Falling and splashing water as particles on a box of cells (moving least
// squares material points), written once in the language the CPU and Metal
// compilers share; tools/shader_twin.py writes the Vulkan twin.
//
//   p  0..2 nodes along x, y, z; 3 metres to a cell; 4 seconds to a step;
//      5 gravity; 6 square of the speed of sound; 7 kinematic viscosity, m2/s;
//      8 particles the table holds; 9 scale of the fixed point sums; 10 how
//      fast the water below the surface stops what plunges into it, 1/s;
//      11 speed below which water that has come to rest joins the flow, m/s;
//      12 blocks worked
//   s  16 numbers to a particle: place in cells (0..2); share of its volume
//      left (3), 0 for an empty slot; velocity, m/s (4..6); its velocity
//      gradient, 1/s (7..15), row by row
//   g  4 sums to a node, fixed point: mass, then momentum along x, y, z;
//      nought between steps
//   v  4 to a node: velocity, m/s, and the mass
//   e  2 to a column of nodes: height of the ground and of the water surface
//      of the flow below, both in cells over the bottom of the box
//   o  1 to a column: particles that joined the flow there
//   b  the blocks of 8 by 8 by 8 nodes that are worked, by number
SPRAY_LAWS(
HELP int node(FIELDS int x, int y, int z) { return (z * int(p[1]) + y) * int(p[0]) + x; }

// The node that a thread of a block works on, or -1 past the edge of the box.
HELP int place(FIELDS int id) {
  int nx = int(p[0]), ny = int(p[1]), nz = int(p[2]), bx = (nx + 7) / 8, by = (ny + 7) / 8;
  int at = b[id / 512], l = id % 512;
  int x = at % bx * 8 + l % 8, y = at / bx % by * 8 + l / 8 % 8, z = at / (bx * by) * 8 + l / 64;
  return x < nx && y < ny && z < nz ? node(HERE x, y, z) : -1;
}

// Quadratic weights of the three nodes about a place along one axis.
HELP float weight(FIELDS float f, int i) {
  return i == 0 ? .5f * (1.5f - f) * (1.5f - f) : i == 1 ? .75f - (f - 1.f) * (f - 1.f) : .5f * (f - .5f) * (f - .5f);
}

HELP int whole(FIELDS float x) { return int(floor(clamp(x, -30000.f, 30000.f) * p[9] + .5f)); }

// Each particle hands its mass and momentum to the 27 nodes about it, with the
// pressure of how far it is squeezed and the drag of its shear.
HELP void p2g(FIELDS int id) {
  int k = id * 16;
  if (s[k + 3] <= 0.f) return;
  float px = s[k], py = s[k + 1], pz = s[k + 2], live = s[k + 3];
  int bx = int(px - .5f), by = int(py - .5f), bz = int(pz - .5f);
  float fx = px - float(bx), fy = py - float(by), fz = pz - float(bz);
  float dx = p[3], dt = p[4];
  // Water does not pull: a particle that has spread out has no pressure.
  float squeeze = min(live - 1.f, 0.f);
  float m = dt * 4.f / (dx * dx);
  float a[9];
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c)
      a[r * 3 + c] = s[k + 7 + r * 3 + c] - m * (p[7] * (s[k + 7 + r * 3 + c] + s[k + 7 + c * 3 + r]) + (r == c ? p[6] * squeeze : 0.f));
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      for (int l = 0; l < 3; ++l) {
        float w = weight(HERE fx, i) * weight(HERE fy, j) * weight(HERE fz, l);
        float ox = (float(i) - fx) * dx, oy = (float(j) - fy) * dx, oz = (float(l) - fz) * dx;
        int n = node(HERE bx + i, by + j, bz + l) * 4;
        ADD(g, n, whole(HERE w));
        ADD(g, n + 1, whole(HERE w * (s[k + 4] + a[0] * ox + a[1] * oy + a[2] * oz)));
        ADD(g, n + 2, whole(HERE w * (s[k + 5] + a[3] * ox + a[4] * oy + a[5] * oz)));
        ADD(g, n + 3, whole(HERE w * (s[k + 6] + a[6] * ox + a[7] * oy + a[8] * oz)));
      }
}

// Height of the ground at a column, and the way the ground faces there.
HELP float3 facing(FIELDS int x, int z) {
  int nx = int(p[0]), nz = int(p[2]);
  int x0 = max(x - 1, 0), x1 = min(x + 1, nx - 1), z0 = max(z - 1, 0), z1 = min(z + 1, nz - 1);
  float sx = (e[(z * nx + x1) * 2] - e[(z * nx + x0) * 2]) / float(max(x1 - x0, 1));
  float sz = (e[(z1 * nx + x) * 2] - e[(z0 * nx + x) * 2]) / float(max(z1 - z0, 1));
  return normalize(float3(-sx, 1.f, -sz));
}

// Velocity of a node: momentum over mass, gravity, the ground it may not
// enter and the flow below that takes up what plunges into it.
HELP void grid(FIELDS int at) {
  if (at >= int(p[12]) * 512) return;
  int id = place(HERE at);
  if (id < 0) return;
  int nx = int(p[0]), ny = int(p[1]), x = id % nx, y = id / nx % ny, z = id / (nx * ny), c = z * nx + x;
  // The sums are read and left at nought for the next step.
  float mass = float(LOAD(g, id * 4)) / p[9];
  v[id * 4 + 3] = mass;
  if (mass <= 0.f) {
    v[id * 4] = 0.f, v[id * 4 + 1] = 0.f, v[id * 4 + 2] = 0.f;
    return;
  }
  float3 u = float3(float(LOAD(g, id * 4 + 1)), float(LOAD(g, id * 4 + 2)), float(LOAD(g, id * 4 + 3))) * (1.f / (p[9] * mass));
  for (int i = 0; i < 4; ++i) STORE(g, id * 4 + i, 0);
  u.y -= p[5] * p[4];
  float ground = e[c * 2], surface = e[c * 2 + 1];
  if (float(y) < surface && surface > ground + .5f) u = u * exp(-p[10] * p[4] * min(surface - float(y), 2.f));
  if (float(y) <= ground + .5f) {
    float3 n = facing(HERE x, z);
    float into = dot(u, n);
    if (into < 0.f) {
      u = u - n * into;
      // Friction takes off as much speed along the ground as the push into it.
      float3 along = u;
      float slide = sqrt(dot(along, along));
      u = slide > 0.f ? u * (max(slide + .5f * into, 0.f) / slide) : u;
    }
  }
  v[id * 4] = u.x, v[id * 4 + 1] = u.y, v[id * 4 + 2] = u.z;
}

// Each particle takes its velocity and its gradient back from the nodes and
// moves. Water that comes to rest on the ground or sinks below the surface of
// the flow, or leaves the box, joins the flow at its column.
HELP void g2p(FIELDS int id) {
  int k = id * 16;
  if (s[k + 3] <= 0.f) return;
  float px = s[k], py = s[k + 1], pz = s[k + 2];
  int bx = int(px - .5f), by = int(py - .5f), bz = int(pz - .5f);
  float fx = px - float(bx), fy = py - float(by), fz = pz - float(bz);
  float dx = p[3], dt = p[4];
  float3 u = float3(0.f, 0.f, 0.f);
  float grad[9];
  for (int i = 0; i < 9; ++i) grad[i] = 0.f;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      for (int l = 0; l < 3; ++l) {
        float w = weight(HERE fx, i) * weight(HERE fy, j) * weight(HERE fz, l);
        int n = node(HERE bx + i, by + j, bz + l) * 4;
        float3 nu = float3(v[n], v[n + 1], v[n + 2]) * w;
        float off[3];
        off[0] = float(i) - fx, off[1] = float(j) - fy, off[2] = float(l) - fz;
        u = u + nu;
        for (int c = 0; c < 3; ++c) grad[c] += nu.x * off[c], grad[3 + c] += nu.y * off[c], grad[6 + c] += nu.z * off[c];
      }
  for (int i = 0; i < 9; ++i) s[k + 7 + i] = grad[i] * 4.f / dx;
  float live = clamp(s[k + 3] * (1.f + dt * (s[k + 7] + s[k + 11] + s[k + 15])), .2f, 1.f);
  px += u.x * dt / dx, py += u.y * dt / dx, pz += u.z * dt / dx;
  int nx = int(p[0]), ny = int(p[1]), nz = int(p[2]);
  int cx = min(max(int(px + .5f), 0), nx - 1), cz = min(max(int(pz + .5f), 0), nz - 1), c = cz * nx + cx;
  float ground = e[c * 2], surface = e[c * 2 + 1];
  if (py < ground) py = ground, u.y = max(u.y, 0.f);
  float speed = sqrt(dot(u, u));
  bool gone = px < 1.5f || pz < 1.5f || py < 1.5f || px > float(nx) - 2.5f || py > float(ny) - 2.5f || pz > float(nz) - 2.5f;
  bool sunk = surface > ground + .5f && py < surface - 1.f && speed < 4.f * p[11];
  bool still = py < ground + 1.f && speed < p[11];
  if (gone || sunk || still) {
    ADD(o, c, 1);
    s[k + 3] = 0.f;
    return;
  }
  s[k] = px, s[k + 1] = py, s[k + 2] = pz, s[k + 3] = live;
  s[k + 4] = u.x, s[k + 5] = u.y, s[k + 6] = u.z;
}
)
