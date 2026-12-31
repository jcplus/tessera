// The few names of the shading language in which the laws shared by CPU and GPU
// are written (the .inl files of render and fire).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace tessera::shared {
using uint = uint32_t;
using std::abs, std::atan2, std::cos, std::exp, std::exp2, std::floor, std::log, std::max, std::min, std::pow, std::sin, std::sqrt;
struct float2 {
  float x, y;
  float2(float a, float b) : x(a), y(b) {}
};
struct float3 {
  float x = 0, y = 0, z = 0;
  float3() = default;
  float3(float a, float b, float c) : x(a), y(b), z(c) {}
};
struct float4 {
  float x = 0, y = 0, z = 0, w = 0;
  float4() = default;
  float4(float a, float b, float c, float d) : x(a), y(b), z(c), w(d) {}
};
inline float3 operator+(float3 a, float3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline float3 operator-(float3 a, float3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline float2 operator+(float2 a, float2 b) { return {a.x + b.x, a.y + b.y}; }
inline float2 operator*(float2 a, float k) { return {a.x * k, a.y * k}; }
inline float3 operator*(float3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float3 operator*(float3 a, float3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline float4 operator+(float4 a, float4 b) { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
inline float4 operator*(float4 a, float k) { return {a.x * k, a.y * k, a.z * k, a.w * k}; }
inline float dot(float2 a, float2 b) { return a.x * b.x + a.y * b.y; }
inline float dot(float3 a, float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float3 cross(float3 a, float3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float3 normalize(float3 a) { return a * (1 / std::sqrt(dot(a, a))); }
inline float clamp(float v, float lo, float hi) { return min(max(v, lo), hi); }
inline float mix(float a, float b, float t) { return a + (b - a) * t; }
inline float3 mix(float3 a, float3 b, float t) { return a + (b - a) * t; }
inline float smoothstep(float a, float b, float v) {
  const float t = clamp((v - a) / (b - a), 0, 1);
  return t * t * (3 - 2 * t);
}
inline float fract(float v) { return v - std::floor(v); }

}  // namespace tessera::shared
