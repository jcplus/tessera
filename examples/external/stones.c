/* External engine example in plain C: scatters boulders on the terrain.
 * Build as a shared library and load it with
 *   world.load_engine {"path": "/abs/path/libtessera_example_external.so"}
 * then call "stones.scatter". It only uses tessera.h. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tessera/tessera.h"

typedef struct {
  const ts_host_api* host;
  int count;
  float xyz[512 * 4]; /* x, z, radius, unused */
} Stones;

static char* text(const char* s) {
  char* p = (char*)malloc(strlen(s) + 1);
  strcpy(p, s);
  return p;
}
static double field(const char* json, const char* key, double fallback) {
  char pattern[64];
  snprintf(pattern, sizeof pattern, "\"%s\":", key);
  const char* p = json ? strstr(json, pattern) : NULL;
  return p ? atof(p + strlen(pattern)) : fallback;
}

static char* describe(void) {
  return text("{\"version\":\"0.1.0\",\"summary\":\"Example external engine: boulders.\",\"presents\":true,"
              "\"reads\":[\"terrain.height\"],\"writes\":[],"
              "\"ops\":{\"scatter\":{\"summary\":\"Scatter boulders.\",\"params\":{\"count\":\"default 40\",\"seed\":\"default 1\"}},"
              "\"present\":{\"summary\":\"Render packets.\",\"params\":{}}}}");
}
static void* create(const ts_host_api* host) {
  Stones* s = (Stones*)calloc(1, sizeof(Stones));
  s->host = host;
  return s;
}
static void destroy(void* self) { free(self); }
static void release(char* s) { free(s); }

static char* call(void* self, ts_context* ctx, const char* op, const char* args) {
  Stones* s = (Stones*)self;
  int n = s->host->size(ctx);
  int comps = 0;
  float* h = s->host->channel(ctx, "terrain.height", 0, &comps);
  if (strcmp(op, "reset") == 0) {
    s->count = 0;
    return text("{}");
  }
  if (strcmp(op, "scatter") == 0) {
    int count = (int)field(args, "count", 40);
    unsigned seed = (unsigned)field(args, "seed", 1);
    if (count < 0) count = 0;
    if (count > 512) count = 512;
    for (int i = 0; i < count; ++i) {
      seed = seed * 1664525u + 1013904223u;
      s->xyz[i * 4] = 2 + (seed >> 8) % (unsigned)(n - 4);
      seed = seed * 1664525u + 1013904223u;
      s->xyz[i * 4 + 1] = 2 + (seed >> 8) % (unsigned)(n - 4);
      seed = seed * 1664525u + 1013904223u;
      s->xyz[i * 4 + 2] = 0.4f + (seed >> 8) % 1000 / 1000.0f;
    }
    s->count = count;
    char buf[64];
    snprintf(buf, sizeof buf, "{\"stones\":%d}", count);
    return text(buf);
  }
  if (strcmp(op, "present") == 0) {
    /* One octahedron per stone, in world space. */
    size_t cap = 256 + (size_t)s->count * 400;
    char* out = (char*)malloc(cap * 4);
    size_t len = 0;
    len += sprintf(out + len, "{\"meshes\":[{\"name\":\"boulders\",\"positions\":[");
    for (int i = 0; i < s->count; ++i) {
      float x = s->xyz[i * 4], z = s->xyz[i * 4 + 1], r = s->xyz[i * 4 + 2];
      float y = h ? h[(int)z * n + (int)x] : 0;
      float v[6][3] = {{x + r, y, z}, {x - r, y, z}, {x, y + r * 1.3f, z}, {x, y - r * .3f, z}, {x, y, z + r}, {x, y, z - r}};
      for (int k = 0; k < 6; ++k) len += sprintf(out + len, "%s%.3f,%.3f,%.3f", (i || k) ? "," : "", v[k][0], v[k][1], v[k][2]);
    }
    len += sprintf(out + len, "],\"colors\":[");
    for (int i = 0; i < s->count * 6; ++i) len += sprintf(out + len, "%s0.32,0.31,0.30", i ? "," : "");
    len += sprintf(out + len, "],\"indices\":[");
    static const int f[8][3] = {{0, 2, 4}, {4, 2, 1}, {1, 2, 5}, {5, 2, 0}, {4, 3, 0}, {1, 3, 4}, {5, 3, 1}, {0, 3, 5}};
    for (int i = 0; i < s->count; ++i)
      for (int k = 0; k < 8; ++k) len += sprintf(out + len, "%s%d,%d,%d", (i || k) ? "," : "", i * 6 + f[k][0], i * 6 + f[k][1], i * 6 + f[k][2]);
    len += sprintf(out + len, "]}]}");
    return out;
  }
  return text("{\"error\":\"unknown op\"}");
}

static const ts_engine_api api = {TS_ABI, "stones", describe, create, destroy, call, NULL, release};

TS_API const ts_engine_api* ts_engine_entry(void) { return &api; }
