// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.bend;

import inbetween.expression;
import inbetween.time;
import inbetween.math;

export namespace ib::bend {
enum class Control { time, rate, strength };
struct Interval {
  float start, duration;
};

constexpr float difference(float high, float low) {
  return high - low;
}
constexpr float scale(float amplitude, float strength) {
  return amplitude * strength;
}
constexpr float ramp(float t, Interval window) {
  return ease((t - window.start) / window.duration);
}
constexpr float combine(float base, float strength, float rise, float fall) {
  return base + strength * rise - strength * fall;
}

using Controls = Inputs<From<Control::time, SceneTime>, From<Control::rate, Rate>, From<Control::strength, float>>;
using Operations = expr::Operations<phase_at, difference, scale, ramp, combine>;

consteval auto scene(float low, float high) {
  expr::Builder<Controls, Operations, 8> b;
  auto t = b.call<phase_at>(b.input<Control::time>(), b.input<Control::rate>());
  auto base = b.constant(low);
  auto amplitude = b.call<difference>(b.constant(high), base);
  auto strength = b.call<scale>(amplitude, b.input<Control::strength>());
  auto rise = b.call<ramp>(t, b.constant(Interval{.05f, .38f}));
  auto fall = b.call<ramp>(t, b.constant(Interval{.52f, .45f}));
  return b.finish(b.call<combine>(base, strength, rise, fall));
}

inline constexpr auto plan = scene(8.f, 129.f);

constexpr float evaluate_at(SceneTime time, Rate rate, float strength) {
  return expr::Executor<plan>::run({time}, {rate}, {strength});
}
constexpr float evaluate(int frame, float strength) {
  return evaluate_at(frame_time({frame}, authored_rate), authored_rate, strength);
}
} // namespace ib::bend
