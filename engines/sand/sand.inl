// Shared sand physics laws compiled for CPU, Metal, and (via shader_twin.py) Vulkan.
SAND_LAWS(
static inline float s_ramp(float a, float b, float v) {
  float t = clamp((v - a) / (b - a), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}
static inline float s_mix(float a, float b, float t) { return a + (b - a) * t; }
static inline float s_bond(float moisture) { return s_ramp(0.03f, 0.20f, moisture); }
static inline float s_cohesion(float moisture, float w) {
  return 1000.0f * s_bond(moisture) * (w >= 0.0f ? s_mix(1.0f, 0.3f, min(w, 1.0f)) : s_mix(1.0f, 2.5f, min(-w, 1.0f)));
}
static inline float s_steepest(float c, float wall, float repose) {
  if (c <= 1.0f) return repose;
  float phi = atan(repose);
  float x = max(wall, 0.0f) * 16900.0f / (4.0f * c * cos(phi));
  float a = 1.0f + x * sin(phi), b = x * cos(phi);
  float angle = 3.14159265f - asin(min(x / sqrt(a * a + b * b), 1.0f)) - atan2(b, a);
  return min(tan(clamp(angle, phi, 1.5533f)), 12.0f);
}
static inline float2 s_strength(float moisture, float w, float wall, float above, float depth) {
  float under = s_ramp(0.004f, 0.025f, depth);
  float soaked = max(s_ramp(0.84f, 0.985f, moisture), under);
  float perched = s_ramp(0.5f, 0.65f, above);
  float repose = s_mix(0.675f, s_mix(0.31f, 0.675f, perched), soaked) * (1.0f - 0.1f * max(w, 0.0f));
  float crit = s_steepest(s_cohesion(moisture, w) * (1.0f - soaked * (1.0f - 0.4f * perched)), wall, repose);
  float rate = s_mix(s_mix(0.20f, 0.07f, soaked), 0.016f, under);
  return float2(crit, rate);
}
static inline float s_retained(float above) {
  return 0.0286f + 0.9714f * pow(1.0f + pow(max(3.5f * above, 1e-6f), 4.5f), -0.42f);
}
static inline float s_surface_moisture(float above) {
  return min(s_retained(above), s_mix(0.9f, 0.7f, s_ramp(0.015f, 0.1f, above))) * (1.0f - s_ramp(0.45f, 0.9f, above));
}
static inline float s_bared_moisture(float above, float above_before, float dug) {
  float skin = 0.01f + 0.07f * s_ramp(0.3f, 1.2f, above_before);
  return max(min(s_retained(above), 0.8f), s_ramp(0.0f, -0.05f, above)) * s_ramp(skin, skin + 0.03f, dug);
}
static inline float s_bedload(float speed, float depth) {
  if (speed < 0.05f || depth < 0.0006f) return 0.0f;
  float shields = 0.00433f / pow(max(depth, 0.003f), 0.33333334f) * speed * speed / 0.00486f;
  float excess = max(shields - 0.06f, 0.0f);
  float rate = 1.67e-4f * excess * sqrt(excess);
  float limit = 0.1f * min(depth, 0.12f) * speed;
  return rate * limit / (rate + limit + 1e-12f) * s_ramp(0.0006f, 0.004f, depth);
}
static inline float s_windload(float speed, float moisture, float depth) {
  if (depth > 0.002f) return 0.0f;
  float thresh = 4.5f + 9.0f * s_bond(moisture);
  if (speed <= thresh) return 0.0f;
  float ex = speed - thresh;
  return min(2.5e-5f * ex * ex * ex, 0.02f) * (1.0f - s_ramp(0.0005f, 0.002f, depth));
}
static inline float s_exchange(float table, float ground, float depth, float moisture) {
  float head = table - (ground + depth);
  if (head > 0.0f) return min(0.05f * head * s_ramp(0.0f, 0.02f, head), 0.012f);
  return -s_mix(0.0026f, 0.0011f, s_ramp(0.1f, 0.8f, moisture)) * s_ramp(0.0f, 0.09f, ground - table) * s_mix(0.4f, 1.0f, s_ramp(0.03f, 0.01f, depth));
}
)
