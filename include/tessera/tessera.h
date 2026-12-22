/* Tessera C ABI.
 *
 * Every host language (C, C++, C#, Python, Rust, GDScript via GDExtension,
 * Unreal C++, Blueprint wrappers) talks to Tessera through these calls.
 * Parameters and results are UTF-8 JSON strings, so the same request works
 * from code, a recipe file, a command line or an agent.
 *
 * Results always have the shape {"ok":true,"result":...,"notes":[...]}
 * or {"ok":false,"error":"..."}. Free every returned string with ts_free.
 */
#ifndef TESSERA_H
#define TESSERA_H

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#define TS_API __declspec(dllexport)
#else
#define TS_API __attribute__((visibility("default")))
#endif

#define TS_ABI 1

typedef struct ts_host ts_host;
typedef struct ts_context ts_context;

TS_API const char* ts_version(void);

/* engine: "world" for the full middleware, or one branch engine id such as
 * "terrain", "hydro", "flora", "settlement", "navigation", "render", or a
 * path to an external engine library. options: JSON or NULL, e.g.
 * {"size":257,"seed":7,"device":"auto"}. Returns NULL on failure and, if
 * error is not NULL, stores an error string to free with ts_free. */
TS_API ts_host* ts_open(const char* engine, const char* options, char** error);
TS_API void ts_close(ts_host* host);

/* op: "engine.op" ("terrain.brush") or a host op: "describe", "export",
 * "save", "load", "devices". args: JSON or NULL. */
TS_API char* ts_call(ts_host* host, const char* op, const char* args);

/* Realtime step in seconds. Returns 1 while any engine is still active. */
TS_API int ts_tick(ts_host* host, double dt);

/* Direct, zero-copy access to a grid channel such as "terrain.height" or
 * "hydro.depth". The pointer stays valid until the next call that resizes
 * the world. Returns NULL when the channel does not exist. */
TS_API float* ts_channel(ts_host* host, const char* name, int* n, int* comps);

/* Rows of 32-bit numbers as they lie in memory: `count` rows of `comps`. They
 * stay valid until the next call or tick. `version` changes when they do. */
typedef struct ts_rows {
  const void* data; /* float; uint32 for "indices" and "ids" */
  int count;
  int comps;
  unsigned int version;
} ts_rows;

/* A list of a mesh that the host op "present" laid out, such as "water" and
 * "positions", or with part NULL a table, such as "physics.poses". Returns 0
 * when there is none. */
TS_API int ts_view(ts_host* host, const char* name, const char* part, ts_rows* out);

TS_API void ts_free(char* text);

/* ---------------------------------------------------------------------
 * External engines. A shared library becomes a Tessera engine by exporting
 * ts_engine_entry. It can be written in any language with a C ABI.
 * ------------------------------------------------------------------- */
/* What an external engine can use from inside call/tick. The host passes
 * this table to create(); engines never link against the host. */
typedef struct ts_host_api {
  int abi;
  int (*size)(ts_context* ctx);
  /* Existing channel, or a new one with create_comps components (0: no create). */
  float* (*channel)(ts_context* ctx, const char* name, int create_comps, int* comps);
  char* (*record)(ts_context* ctx, const char* name); /* JSON; free with free_text */
  void (*set_record)(ts_context* ctx, const char* name, const char* json);
  void (*free_text)(char* text);
} ts_host_api;

typedef struct ts_engine_api {
  int abi;           /* TS_ABI */
  const char* name;  /* engine id */
  char* (*describe)(void);
  void* (*create)(const ts_host_api* host);
  void (*destroy)(void* self);
  char* (*call)(void* self, ts_context* ctx, const char* op, const char* args);
  int (*tick)(void* self, ts_context* ctx, double dt); /* may be NULL */
  void (*release)(char* text);                         /* frees strings returned above */
} ts_engine_api;

typedef const ts_engine_api* (*ts_engine_entry_fn)(void);

#ifdef __cplusplus
}
#endif
#endif
