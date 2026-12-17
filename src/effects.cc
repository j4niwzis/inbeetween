// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.effects;
import std;
export import inbetween.direction;

export namespace ib::direction {
struct Emitter {
  geo::Vector origin, axis;
  double strength = 1;
};

struct EffectFace {
  geo::Vector a, b, c;
  unsigned rgb;
  bool operator==(const EffectFace&) const = default;
};
using EffectMesh = std::vector<EffectFace>;

enum class EffectKind { flame, streaks };
struct Brush {
  EffectKind kind;
  double length, radius, frequency;
  int count;
  unsigned edge, core, seed;
};

namespace detail {
consteval Brush checked(Brush b) {
  constexpr auto valid = [](double x) { return x > 0 && x <= std::numeric_limits<double>::max(); };
  if (!valid(b.length) || !valid(b.radius) || !valid(b.frequency) || b.count < 1 || b.count > 128 ||
      b.edge > 0xffffff || b.core > 0xffffff || (b.kind != EffectKind::flame && b.kind != EffectKind::streaks))
    throw "Invalid brush";
  return b;
}

// Per-strand phases stay fixed when the editor seeks or renders frames out of order.
inline double phase(unsigned seed, unsigned strand) {
  unsigned n = seed + 0x9e3779b9u * (strand + 1);
  n = (n ^ (n >> 16)) * 0x7feb352du;
  n = (n ^ (n >> 15)) * 0x846ca68bu;
  return double(n ^ (n >> 16)) / 4294967296.;
}

inline void emit(EffectMesh& mesh, Brush brush, Emitter source, double seconds) {
  using geo::Vector;
  constexpr double tau = 2 * std::numbers::pi;
  double magnitude = norm(source.axis);
  if (!geo::finite(source.origin) || !(source.strength >= 0 && source.strength <= 1) ||
      !(magnitude > 0 && std::isfinite(magnitude)))
    throw std::domain_error("Invalid effect source");
  if (source.strength == 0)
    return;
  auto axis = source.axis * (1 / magnitude);
  Vector x = cross(axis, std::abs(axis.z) < .92 ? Vector{0, 0, 1} : Vector{0, 1, 0});
  x = x * (1 / norm(x));
  auto y = cross(axis, x);
  const bool fire = brush.kind == EffectKind::flame;
  const double length = brush.length * source.strength;
  const double radius = brush.radius * source.strength;
  constexpr int steps = 18;
  mesh.reserve(brush.count * steps * 8);
  for (int i = 0; i < brush.count; ++i) {
    double offset = phase(brush.seed, i);
    double spin = tau * phase(brush.seed + 11, i);
    double cycles = seconds * brush.frequency * (.86 + .28 * offset) + offset;
    double age = cycles - std::floor(cycles);
    auto side = x * std::cos(spin) + y * std::sin(spin);
    auto up = cross(axis, side);
    double reach = i == 0 ? 1 : .44 + .53 * offset;
    double spread = i == 0 ? 0 : .38 + .47 * offset;
    // A diamond section keeps the streak visible from side cameras too.
    auto ring = [&](double u) {
      double wave = tau * (age - u);
      double distance, width, drift, twist;
      if (fire) {
        distance = u * reach * (.91 + .09 * std::sin(tau * age));
        width = (i == 0 ? .62 : .34) * (1 - u) * (.88 + .25 * std::sin(wave) + .42 * std::sin(u * 4));
        drift = spread * (1 - .63 * u) + u * (.46 * std::sin(wave) + .24 * std::sin(wave * 2 + spin));
        twist = .33 * u * std::cos(wave + spin);
      } else {
        // The entire tapered stroke travels along a curling path and vanishes at wraparound.
        distance = age * .62 + u * .38;
        width = .048 * std::sin(std::numbers::pi * u) * std::sin(std::numbers::pi * age);
        double angle = tau * distance + spin + .6 * std::sin(wave);
        drift = (.26 + .74 * distance) * std::cos(angle);
        twist = (.26 + .74 * distance) * std::sin(angle);
      }
      auto center = source.origin + axis * (length * distance) + (side * drift + up * twist) * radius;
      auto a = side * (radius * width), b = up * (radius * width * .53);
      return std::array{center + a, center + b, center - a, center - b};
    };
    auto last = ring(0);
    for (int k = 1; k <= steps; ++k) {
      auto next = ring(double(k) / steps);
      for (int j = 0; j < 4; ++j) {
        int n = (j + 1) % 4;
        unsigned tint = (fire ? (i == 0 && k <= 12) : j % 2 == 0) ? brush.core : brush.edge;
        if (last[j] != last[n])
          mesh.push_back({last[j], last[n], next[j], tint});
        if (next[n] != next[j])
          mesh.push_back({last[n], next[n], next[j], tint});
      }
      last = next;
    }
  }
}

template <auto& Fn, class Signature = std::remove_reference_t<decltype(Fn)>> struct Emit;
template <auto& Fn, class... In> struct Emit<Fn, Emitter(FrameTime, In...)> {
  template <auto& Story, std::size_t I> static void sample(EffectMesh& out, FrameTime k, In... inputs) {
    constexpr auto part = std::get<I>(Story.parts);
    out.clear();
    if (k.value >= part.clip.first && k.value <= part.clip.last)
      emit(out, part.brush, Fn(k, inputs...), double(k.value - part.clip.first) / part.clip.fps);
  }
};
} // namespace detail

consteval Brush flame(double length, double radius, double hz = 2, int count = 7, unsigned edge = 0xff6419,
                      unsigned core = 0xffed96, unsigned seed = 0) {
  return detail::checked({EffectKind::flame, length, radius, hz, count, edge, core, seed});
}
consteval Brush streaks(double length, double radius, double hz = 2, int count = 5, unsigned edge = 0xbaff00,
                        unsigned core = 0xf9ffac, unsigned seed = 0) {
  return detail::checked({EffectKind::streaks, length, radius, hz, count, edge, core, seed});
}

template <auto Id, auto& Fn> struct Effect {
  using Dependencies = typename graph::Signature<std::remove_reference_t<decltype(Fn)>>::Dependencies;
  Clip clip;
  Brush brush;
  constexpr Clip interval() const { return clip; }
  template <auto& Story, std::size_t I> using Bind = Node<Id, detail::Emit<Fn>::template sample<Story, I>>;
};
template <auto Id, auto& Fn> consteval auto effect(Clip clip, Brush brush) {
  return Effect<Id, Fn>{clip, detail::checked(brush)};
}
} // namespace ib::direction
