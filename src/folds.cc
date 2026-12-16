// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.folds;

export namespace ib::folds {
struct Vector {
  float x{}, y{}, z{};
  constexpr Vector operator+(Vector b) const { return {x + b.x, y + b.y, z + b.z}; }
  constexpr Vector operator-(Vector b) const { return {x - b.x, y - b.y, z - b.z}; }
  constexpr Vector operator*(float s) const { return {x * s, y * s, z * s}; }
};
constexpr float dot(Vector a, Vector b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}
constexpr Vector cross(Vector a, Vector b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
constexpr float peak(float a, float b) {
  return a > b ? a : b;
}
constexpr float sat(float x) {
  return x < 0 ? 0 : x > 1 ? 1 : x;
}
constexpr float smooth(float x) {
  x = sat(x);
  return x * x * (3 - 2 * x);
}
inline float length(Vector v) {
  return __builtin_sqrtf(dot(v, v));
}
inline Vector unit(Vector v) {
  return v * (1.f / peak(1.e-12f, length(v)));
}

struct Ridge {
  Vector direction;
  float curvature;
};

// Fit the change of the surface normal in a tangent basis. The most
// positive eigenvalue measures a valley with outward-facing normals.
struct Patch {
  Vector n, u, v;
  float xx{}, xy{}, yy{}, ax{}, ay{}, bx{}, by{};
  explicit Patch(Vector normal) : n(normal) {
    u = unit(cross(n, n.z * n.z < .8f ? Vector{0, 0, 1} : Vector{0, 1, 0}));
    v = cross(n, u);
  }
  void add(Vector edge, Vector normal) {
    float x = dot(edge, u), y = dot(edge, v);
    float a = -dot(normal, u), b = -dot(normal, v);
    float w = sat(dot(n, normal)) / peak(1.e-7f, dot(edge, edge));
    xx += w * x * x;
    xy += w * x * y;
    yy += w * y * y;
    ax += w * a * x;
    ay += w * a * y;
    bx += w * b * x;
    by += w * b * y;
  }
  Ridge solve() const {
    float det = xx * yy - xy * xy;
    if (det < 1.e-5f)
      return {};
    float a = (ax * yy - ay * xy) / det;
    float c = (by * xx - bx * xy) / det;
    float b = .5f * (ay * xx - ax * xy + bx * yy - by * xy) / det;
    float k = .5f * (a + c + __builtin_sqrtf((a - c) * (a - c) + 4 * b * b));
    return {unit(a > c ? u * (k - c) + v * b : u * b + v * (k - a)), k};
  }
};

struct Sample {
  float curvature{}, slope{}, drop{};
};
struct Profile {
  Ridge center;
  float positive{}, negative{}, wp{}, wn{};
  void add(Vector edge, float other) {
    float d = dot(edge, center.direction);
    float w = d * d / peak(1.e-9f, dot(edge, edge));
    w *= w;
    if (d > 0) {
      positive += w * other;
      wp += w;
    } else {
      negative += w * other;
      wn += w;
    }
  }
  Sample solve() const {
    if (wp < .015f || wn < .015f)
      return {center.curvature, 0, 0};
    float a = negative / wn, b = positive / wp;
    return {center.curvature, .5f * (b - a), 2 * center.curvature - a - b};
  }
};

// Principal directions have arbitrary signs. Bring all slopes into the
// same orientation before interpolation, including across a UV seam.
inline Sample orient(Sample s, Vector ref, Vector direction) {
  if (dot(ref, direction) < 0)
    s.slope = -s.slope;
  return s;
}
struct Paint {
  float ink{}, shadow{}, light{};
};
inline Paint style(Sample s) {
  float contrast = smooth((s.curvature - .45f) * .10f);
  float relief = smooth((s.drop - .04f) * .93f);
  float distance = peak(s.slope, -s.slope) / peak(.35f, s.drop);
  float ink = contrast * relief * smooth(1.24f - 2.45f * distance);
  return {ink, smooth((s.curvature - 4.5f) * .2f), smooth((-s.curvature - 18) * .09f)};
}

// The caller owns all scratch storage. Supply positions in metres and outward unit normals.
// Only connected neighbours contribute, even where opposite sides of a pleat touch.
inline void analyze(const auto& x, const auto& n, const auto& neighbours, auto& ridge, auto& field) {
  for (unsigned i = 0; i < x.size(); ++i) {
    Patch fit(n[i]);
    for (auto j : neighbours[i])
      fit.add(x[j] - x[i], n[j]);
    ridge[i] = fit.solve();
  }
  // Diffuse along the fold before differentiating across it.
  for (unsigned i = 0; i < x.size(); ++i) {
    float total = 1.3f, value = total * ridge[i].curvature;
    for (auto j : neighbours[i]) {
      Vector delta = unit(x[j] - x[i]);
      float a = dot(delta, ridge[i].direction), b = dot(delta, ridge[j].direction);
      float w = sat(1.f - .5f * (a * a + b * b));
      w = w * w * w * sat(dot(n[i], n[j]));
      total += w;
      value += w * ridge[j].curvature;
    }
    field[i].curvature = value / total;
  }
  for (unsigned i = 0; i < x.size(); ++i)
    ridge[i].curvature = field[i].curvature;
  for (unsigned i = 0; i < x.size(); ++i) {
    Profile profile{ridge[i]};
    for (auto j : neighbours[i])
      profile.add(x[j] - x[i], ridge[j].curvature);
    field[i] = profile.solve();
  }
}
struct Triangle {
  Sample a, b, c;
  Paint operator()(float w, float u, float v) const {
    return style({a.curvature * w + b.curvature * u + c.curvature * v, a.slope * w + b.slope * u + c.slope * v,
                  a.drop * w + b.drop * u + c.drop * v});
  }
};
inline Triangle triangle(const auto& r, const auto& f, unsigned i, unsigned j, unsigned k) {
  auto axis = r[i].direction;
  return {f[i], orient(f[j], axis, r[j].direction), orient(f[k], axis, r[k].direction)};
}
} // namespace ib::folds
