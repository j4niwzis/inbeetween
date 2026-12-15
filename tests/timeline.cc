// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.time;
import inbetween.bend;

namespace {
using namespace ib;
constexpr SceneTime second{Rational(1)};
constexpr auto hour = SceneTime{Rational(3600)};
constexpr Rate film{24000, 1001};
static_assert(frame_time({79200}, Rate(22)) == hour);
static_assert(frame_time({86400}, Rate(24)) == hour);
static_assert(frame_time({1}, film).seconds == Rational(1001, 24000));
static_assert(frame_time({24000}, film).seconds == Rational(1001));
static_assert(step_at_or_before({Rational(-1, 360)}, Rate(120)).value == -1);
static_assert(step_at_or_before({Rational(-1, 120)}, Rate(120)).value == -1);
static_assert(frame_time({-3}, Rate(24)) == step_time({-15}, Rate(120)));
static_assert(!std::convertible_to<FrameIndex, StepIndex>);
static_assert(!std::convertible_to<Rate, SceneTime>);

constexpr TimeMap shift{{Rational(-1, 2)}, Rational(1)};
constexpr TimeMap pause{second, Rational(0)};
constexpr TimeMap reverse{second, Rational(-1)};
static_assert(shift({}).seconds == Rational(-1, 2));
static_assert(reverse(shift({})).seconds == Rational(3, 2));
static_assert(pause(hour) == second);
static_assert(bend::evaluate_at(second, Rate(24), 1) == bend::evaluate(24, 1));
static_assert(bend::evaluate_at(second, Rate(24), 1) != bend::evaluate_at(second, Rate(12), 1));

constexpr auto max_int = std::numeric_limits<std::int64_t>::max();
constexpr auto min_int = std::numeric_limits<std::int64_t>::min();
static_assert(Rational(min_int, min_int) == Rational(1));
static_assert(Rational(min_int) - Rational(min_int) == Rational{});
static_assert(Rational(max_int, 2) + Rational(max_int, 2) == Rational(max_int));
static_assert(Rational(1, max_int) < Rational(1, max_int - 1));
static_assert(Rational(max_int, 2) * Rational(2, max_int) == Rational(1));

void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Timeline check failed at line {}", at.line()));
}
template <class Error> void rejects(auto test) {
  try {
    test();
  } catch (const Error&) {
    return;
  }
  throw std::runtime_error("Expected a timeline error");
}

double driver(SceneTime at) {
  const auto x = at.seconds.value();
  return x * x;
}
template <class T>
concept HasEvaluator = requires(const T& t) { t.sample(second); };
static_assert(HasEvaluator<Exact<driver>>);
static_assert(!HasEvaluator<Recording<double>>);

void resample() {
  std::vector<Timed<double>> keys;
  for (int i : std::views::iota(0, 121)) {
    const auto at = step_time({i}, Rate(120));
    keys.push_back({at, driver(at)});
  }
  const Recording<double> track(std::move(keys));
  for (int i : std::views::iota(0, 361)) {
    const auto at = step_time({i}, Rate(360));
    const auto a = double(i / 3) / 120;
    const auto b = a + 1. / 120;
    const auto t = double(i) / 360;
    const auto exact = Exact<driver>::sample(at);
    const auto held = track.sample(at, Hold{}, Outside::reject);
    const auto mixed = track.sample(at, Interpolate<linear>{}, Outside::reject);
    check(exact == t * t && held == a * a);
    check(std::abs(mixed - (a * a + (b * b - a * a) * (i % 3) / 3.)) < 1.e-14);
    if (i % 3)
      check(held < exact && exact < mixed);
    else
      check(held == exact && mixed == exact);
  }
  const Recording<double> yaw({{{}, 179}, {second, -179}, {{Rational(2)}, 30, true}});
  auto angle = [&](SceneTime at) { return yaw.sample(at, Interpolate<degrees>{}, Outside::reject); };
  check(angle(frame_time({1}, Rate(2))) == -180);
  check(angle(reverse({})) == -179 && angle(reverse(second)) == 179);
  check(angle({Rational(199, 100)}) == -179 && angle({Rational(2)}) == 30);
  check(yaw.sample(shift({}), Hold{}, Outside::clamp) == 179);
  check(yaw.sample(hour, Hold{}, Outside::clamp) == 30);
  rejects<std::out_of_range>([&] { angle(shift({})); });
  rejects<std::out_of_range>([&] { angle(hour); });
}

void retime() {
  // The integrator runs on its own clock. Moving its input in time
  // changes how long the force acts before a requested instant.
  auto integrate = [](TimeMap input) {
    std::vector<Timed<double>> keys{{{}, 0.}};
    double velocity = 0;
    for (int i : std::views::iota(1, 121)) {
      const auto t = step_time({i}, Rate(120));
      velocity += input(t).seconds.value() / 120;
      keys.push_back({t, velocity});
    }
    return Recording<double>(std::move(keys));
  };
  const TimeMap slow{{}, Rational(1, 2)};
  const auto playback = integrate({}).sample(slow(second), Hold{}, Outside::reject);
  const auto source = integrate(slow).sample(second, Hold{}, Outside::reject);
  check(std::abs(playback - 61. / 480) < 1.e-12);
  check(std::abs(source - 121. / 480) < 1.e-12);
}

void presentation() {
  for (int hz : {24, 60, 144}) {
    PlaybackClock clock;
    clock.reset(0);
    std::int64_t shown = 0;
    for (int i : std::views::iota(1, hz + 1)) {
      if (i > hz / 4 && i < hz * 3 / 4)
        continue;
      shown += clock.advance(double(i) / hz, true);
      check(frame_time({shown}, authored_rate) == frame_time({i * fps / hz}, authored_rate));
    }
    check(shown == fps);
    check(clock.advance(2, false) == 0);
    check(clock.advance(2.5, true) == 12);
    check(clock.advance(3602.5, true) == 86400);
  }
}

void invalid() {
  rejects<std::invalid_argument>([] { Rate(0); });
  rejects<std::invalid_argument>([] { Rate(-24); });
  rejects<std::invalid_argument>([] { Rational(1, 0); });
  rejects<std::invalid_argument>([] { (void)(Rational(1) / Rational{}); });
  rejects<std::overflow_error>([] { (void)(Rational(max_int) + Rational(1)); });
  rejects<std::overflow_error>([] { (void)Rational(min_int, -1); });
  rejects<std::overflow_error>([] { (void)Rational(1, min_int); });
  rejects<std::invalid_argument>([] { Recording<double> empty({}); });
  rejects<std::invalid_argument>([] { Recording<double> repeat({{{}, 1}, {{}, 2}}); });
  rejects<std::invalid_argument>([] { Recording<double> reversed({{second, 1}, {{}, 2}}); });
  rejects<std::out_of_range>([] { PlaybackClock{}.reset(std::numeric_limits<double>::quiet_NaN()); });
}
} // namespace
int main() {
  resample();
  retime();
  presentation();
  invalid();
  std::puts("Exact rates, graph inputs, clock maps, resampling, cuts and stalls OK");
}
