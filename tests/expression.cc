// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.expression;
import inbetween.bend;
import inbetween.arm;

namespace {
using namespace ib;

struct Sample {
  float value;
};
constexpr Sample offset(const Sample& x, float delta) noexcept {
  return {x.value + delta};
}
constexpr float sum(Sample a, Sample b) {
  return a.value + b.value;
}
int visits = 0;
Sample observe(Sample value) {
  ++visits;
  return value;
}
enum class Source { first, second };
using Ports = Inputs<From<Source::first, Sample>, From<Source::second, Sample>>;
using Builder = expr::Builder<Ports, expr::Operations<offset, sum, observe>, 8>;

consteval auto mixed() {
  Builder b;
  auto x = b.input<Source::first>();
  auto y = b.input<Source::second>();
  auto unused = b.call<observe>(x);
  b.call<sum>(unused, y);
  auto constant = b.call<offset>(b.constant(Sample{2}), b.constant(1.f));
  auto shared = b.defer<observe>(constant);
  auto bias = b.call<sum>(shared, shared);
  return b.finish(b.call<sum>(x, b.call<offset>(y, bias)));
}
consteval auto fixed() {
  Builder b;
  b.call<observe>(b.input<Source::second>());
  return b.finish(b.call<sum>(b.constant(Sample{1}), b.constant(Sample{2})));
}
consteval auto pass() {
  Builder b;
  return b.finish(b.input<Source::second>());
}
inline constexpr auto mixed_plan = mixed();
inline constexpr auto fixed_plan = fixed();
inline constexpr auto pass_plan = pass();
static_assert(mixed_plan.emitted == 6 && mixed_plan.live == 4 && mixed_plan.folded == 1);
static_assert(fixed_plan.live == 0 && fixed_plan.folded == 1);
static_assert(expr::Executor<fixed_plan>::run({{0}}, {{0}}) == 3);
static_assert(expr::Executor<pass_plan>::run({{3}}, {{9}}).value == 9);
static_assert(bend::plan.folded == 1 && bend::plan.live == 5);
static_assert(bend::evaluate(44, 0.f) == 8.f && bend::evaluate(44, 1.f) == 129.f);

void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Expression check failed at line {}", at.line()));
}

void user_functions() {
  check(expr::Executor<mixed_plan>::run({{3}}, {{1}}) == 10);
  check(visits == 1);
  check(expr::Executor<mixed_plan>::run({{4}}, {{2}}) == 12);
  check(visits == 2);
}

void check_sample() {
  for (auto frame : std::views::iota(-frames, frames * 2)) {
    check(angle(frame) == bend_at(phase(frame)));
    for (float amplitude : {0.f, .25f, .5f, 1.f}) {
      float t = phase(frame);
      auto smooth = [](float x) {
        x = std::clamp(x, 0.f, 1.f);
        return x * x * (3 - 2 * x);
      };
      float peak = 121 * amplitude;
      float expected = 8 + peak * smooth((t - .05f) / .38f) - peak * smooth((t - .52f) / .45f);
      check(std::abs(angle(frame, amplitude) - expected) < .0001f);
    }
  }
  Renderer<> renderer;
  const auto& straight = renderer.render({44, angle(44, 0.f)}, {0, 8}, {});
  auto pixels = straight.rgba | std::ranges::to<std::vector>();
  const auto& bent = renderer.render({44, angle(44, 1.f)}, {0, 8}, {});
  check(!std::ranges::equal(bent.rgba, pixels));
  check(renderer.graph.revision<Arm::surface>() == 2);
}
} // namespace
int main() {
  user_functions();
  check_sample();
  std::puts("Typed expressions, constant folding, pruning, shared operations and runtime controls OK");
}
