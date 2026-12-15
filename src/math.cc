// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.math;

import std;

export namespace ib {

inline constexpr float pi = std::numbers::pi_v<float>, rad = pi / 180;
constexpr float sat(float x) {
  return std::clamp(x, 0.f, 1.f);
}
constexpr float ease(float x) {
  x = sat(x);
  return x * x * (3 - 2 * x);
}
float bell(float x) {
  float q = sat(1 - x * x);
  return q * q;
}
struct Vec3 {
  float x, y, z;
  Vec3 operator+(Vec3 b) const { return {x + b.x, y + b.y, z + b.z}; }
  Vec3 operator-(Vec3 b) const { return {x - b.x, y - b.y, z - b.z}; }
  Vec3 operator*(float b) const { return {x * b, y * b, z * b}; }
};
float dot(Vec3 a, Vec3 b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}
Vec3 cross(Vec3 a, Vec3 b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 unit(Vec3 a) {
  return a * (1 / std::sqrt(std::max(1.e-10f, dot(a, a))));
}
Vec3 along(float a) {
  return {std::sin(a), -std::cos(a), 0};
}
Vec3 inward(float a) {
  return {std::cos(a), std::sin(a), 0};
}
inline constexpr Vec3 zaxis{0, 0, 1};

// The columns are the local axes in parent space.
struct Basis {
  Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
  Vec3 apply(Vec3 v) const { return x * v.x + y * v.y + z * v.z; }
  Basis compose(const Basis& child) const { return {apply(child.x), apply(child.y), apply(child.z)}; }
};
struct Transform {
  Vec3 origin{};
  Basis axes{};
  Vec3 apply(Vec3 v) const { return origin + axes.apply(v); }
  Transform compose(const Transform& local) const { return {apply(local.origin), axes.compose(local.axes)}; }
};

} // namespace ib
