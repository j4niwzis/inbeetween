// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.differentiation;

namespace {
using namespace ib;
using namespace ib::tensor;
using namespace ib::ad;
struct Sample : Axis<> {};
struct Bone : Axis<> {};
struct Row : Axis<4> {};
struct Col : Axis<4> {};
using Scalar = Tensor<double>;
using Series = Tensor<double, Sample>;
using Weights = Tensor<double, Sample, Bone>;
using Matrices = Tensor<double, Bone, Row, Col>;
using Rest = Tensor<double, Sample, Col>;
using Posed = Tensor<double, Sample, Row>;
void check(bool ok, std::source_location at = std::source_location::current()) {
  if (!ok)
    throw std::runtime_error(std::format("Check failed at line {}", at.line()));
}
void close(double a, double b, double tolerance = 1.e-11, std::source_location at = std::source_location::current()) {
  if (!(std::abs(a - b) <= tolerance * (1 + std::abs(b))))
    throw std::runtime_error(std::format("Line {} got {} expected {}", at.line(), a, b));
}
template <class A> void same(const A& a, const A& b, double tolerance = 1.e-11) {
  check(a.sizes() == b.sizes());
  for (auto [x, y] : std::views::zip(a.values(), b.values()))
    close(x, y, tolerance);
}
template <class A> double dot(const A& a, const A& b) {
  check(a.sizes() == b.sizes());
  return std::inner_product(a.values().begin(), a.values().end(), b.values().begin(), 0.);
}
template <class A> auto fill(A x, double phase) {
  for (auto i : std::views::iota(std::size_t{}, x.values().size()))
    x.data()[i] = typename A::Scalar(std::sin(double(i) * .53 + phase));
  return x;
}
template <class A> A shifted(A x, const A& v, double h) {
  for (auto i : std::views::iota(std::size_t{}, x.values().size()))
    x.data()[i] += h * v.values()[i];
  return x;
}
template <class A, class B>
void verify(Tape<double>& tape, Value<B> out, Parameter<A> in, const A& direction, const B& seed, auto reference) {
  auto x = in.value.tensor();
  auto d = tape.jvp(out, in, direction);
  auto back = tape.vjp(out, in, seed);
  close(dot(d, seed), dot(direction, back));
  same(out.tensor(), reference(x));
  for (double h : {1.e-3, 1.e-4, 1.e-5, 1.e-6}) {
    auto hi = reference(shifted(x, direction, h)), lo = reference(shifted(x, direction, -h));
    const auto tol = 2 * h * h + 2.e-14 / h;
    for (auto [a, b, y] : std::views::zip(hi.values(), lo.values(), d.values()))
      close((a - b) / (2 * h), y, tol);
    close((dot(hi, seed) - dot(lo, seed)) / (2 * h), dot(back, direction), tol);
  }
}
template <bool Fused> auto skin() {
  Tape<double> tape;
  auto w = tape.parameter({1}, fill(Weights({7, 3}), 0.));
  auto m = tape.parameter({2}, fill(Matrices({3}), .7));
  auto x = tape.parameter({3}, fill(Rest({7}), -.3));
  auto blend = contract<Sample, Row, Col>(w.value, m.value);
  auto run = [&] {
    if constexpr (Fused) {
      auto expr = contract<Sample, Row>(blend, x.value);
      static_assert(decltype(expr)::kernel == Kernel::stream);
      return tape.record(expr);
    } else
      return tape.record(contract<Sample, Row>(tape.record(blend), x.value));
  };
  auto y = run();
  auto seed = fill(Posed({7}), 1.1);
  auto reference = [](const Weights& weights, const Matrices& matrices, const Rest& positions) {
    Posed p({7});
    for (auto i : std::views::iota(0, 7))
      for (auto j : std::views::iota(0, 4))
        for (auto k : std::views::iota(0, 4))
          for (auto b : std::views::iota(0, 3))
            p.data()[i * 4 + j] +=
                weights.data()[i * 3 + b] * matrices.data()[b * 16 + 4 * j + k] * positions.data()[i * 4 + k];
    return p;
  };
  verify(tape, y, w, fill(Weights({7, 3}), .4), seed,
         [&](auto a) { return reference(a, m.value.tensor(), x.value.tensor()); });
  verify(tape, y, m, fill(Matrices({3}), -.1), seed,
         [&](auto a) { return reference(w.value.tensor(), a, x.value.tensor()); });
  verify(tape, y, x, fill(Rest({7}), .91), seed,
         [&](auto a) { return reference(w.value.tensor(), m.value.tensor(), a); });
  auto back = tape.vjp(y, m, seed);
  auto memory = tape.usage();
  check(memory.nodes == (Fused ? 4 : 5));
  return std::tuple{y.tensor(), back, memory};
}

void contractions() {
  auto [eager, pull, large] = skin<false>();
  auto [fused, adjoint, small] = skin<true>();
  same(eager, fused);
  same(pull, adjoint);
  check(large.values - small.values == 7 * 4 * 4 * sizeof(double));
  std::cout << std::format("Skin primal storage {} B eager, {} B fused\n", large.values, small.values);
  Tape<double> tape;
  auto x = tape.parameter({7}, Series({3}, {0., -2., 3.}));
  auto square = tape.record(contract<>(x.value, x.value));
  same(tape.vjp(square, x, Scalar({}, {1})), Series({3}, {0, -4, 6}));
  auto total = tape.record(contract<>(x.value));
  same(tape.vjp(total, x, Scalar({}, {3})), Series({3}, {3, 3, 3}));
  auto empty = tape.parameter({8}, Weights({2, 0}));
  auto out = tape.record(contract<Sample>(empty.value));
  same(out.tensor(), Series({2}));
  check(tape.vjp(out, empty, Series({2}, {1, 2})).values().empty());
  auto a = tape.parameter({9}, Weights({2, 3}, {1, 0, 3, 4, 0, 6}));
  auto product = tape.record(contract<Bone, Sample>(a.value, a.value, a.value));
  auto seed = Tensor<double, Bone, Sample>({3, 2}, {1, 2, 3, 4, 5, 6});
  same(tape.vjp(product, a, seed), Weights({2, 3}, {3, 0, 135, 96, 0, 648}));
}

struct SoftBend {
  double operator()(double x) const { return std::log1p(std::exp(x)); }
  auto partials(double x) const { return std::array{1. / (1 + std::exp(-x))}; }
};
void arm() {
  Tape<double> tape;
  auto a = tape.parameter({1}, Series({4}, {.4, -.31, .1, -.2}));
  auto b = tape.parameter({2}, Series({4}, {.6, .7, 1.2, 1.1}));
  auto length = tape.parameter({3}, Scalar({}, {.25}));
  auto fixed = tape.constant(Scalar({}, {.28}));
  auto angle = tape.apply({10}, Add{}, a.value, b.value);
  auto coordinate = [&](auto fn, unsigned id) {
    auto upper = tape.record(contract<Sample>(fixed, tape.apply({id}, fn, a.value)));
    auto lower = tape.record(contract<Sample>(length.value, tape.apply({id + 1}, fn, angle)));
    return tape.apply({id + 2}, Add{}, upper, lower);
  };
  auto x = coordinate(Cosine{}, 20), y = coordinate(Sine{}, 30);
  Series dx({4}, {-.1, .2, .3, -.4}), seed({4}, {1, -.2, .7, -1});
  auto reference = [&](const Series& alpha, const Series& beta, double l, auto fn) {
    Series result({4});
    for (auto [i, u, v] : std::views::zip(std::views::iota(0), alpha.values(), beta.values()))
      result.data()[i] = .28 * fn(u) + l * fn(u + v);
    return result;
  };
  verify(tape, x, a, dx, seed, [&](auto u) { return reference(u, b.value.tensor(), .25, Cosine{}); });
  verify(tape, y, b, dx, seed, [&](auto v) { return reference(a.value.tensor(), v, .25, Sine{}); });
  verify(tape, y, length, Scalar({}, {.12}), seed,
         [&](auto l) { return reference(a.value.tensor(), b.value.tensor(), l.data()[0], Sine{}); });
  auto bend = tape.apply({41}, SoftBend{}, angle);
  verify(tape, bend, b, dx, seed, [&](auto v) {
    for (auto i : std::views::iota(0, 4))
      v.data()[i] = SoftBend{}(v.data()[i] + a.value.data()[i]);
    return v;
  });
  auto dy = tape.jvp(y, a, dx);
  for (auto i : std::views::iota(0, 4))
    close(dy.data()[i], dx.data()[i] * x.data()[i]);
}
template <class E> void rejects(auto test) {
  try {
    test();
  } catch (const E&) {
    return;
  }
  throw std::runtime_error("Expected derivative error");
}
void clocks() {
  constexpr SceneTime when{Rational(1, 4)};
  for (auto scale : {Rational(1), Rational(3, 2), Rational(-2), Rational(0)}) {
    TimeMap map{{Rational(1, 8)}, scale};
    Tape<double> tape;
    auto clock = tape.time({1}, when, map);
    auto angle = tape.apply({2}, Sine{}, clock.value);
    auto length = tape.parameter({3}, Scalar({}, {.28}));
    auto position = tape.record(contract<>(angle, length.value));
    const auto t = .125 + scale.value() * .25;
    check(clock.local == map(when) && clock.scene == when);
    close(position.data()[0], .28 * std::sin(t));
    auto velocity = tape.velocity(position).data()[0];
    close(velocity, .28 * std::cos(t) * scale.value());
    close(tape.jvp(position, length, Scalar({}, {1})).data()[0], std::sin(t));
    auto point = [&](Rational u) { return .28 * std::sin(map({u}).seconds.value()); };
    Rational h(1, 100000);
    close(velocity, (point(when.seconds + h) - point(when.seconds - h)) / (2 * h.value()), 1.e-9);
  }
  Tape<double> tape;
  auto t = tape.time({4}, when, TimeMap{});
  auto u = tape.time({5}, when, TimeMap{{Rational(3)}, Rational(-2)});
  auto y = tape.record(contract<>(t.value, u.value));
  close(tape.velocity(y, t).data()[0], 2.5);
  close(tape.velocity(y, u).data()[0], -.5);
  close(tape.velocity(y).data()[0], 2.);
  for (auto event : {Event::cut, Event::contact, Event::active_set}) {
    auto stopped = tape.discontinuity({91}, event, y);
    try {
      tape.velocity(stopped, t);
      check(false);
    } catch (const Unavailable& error) {
      check(error.source.value == 4 && error.operation.value == 91 && error.reason == event);
    }
  }
}
void diagnostics() {
  Tape<double> tape;
  auto a = tape.parameter({17}, Series({3}, {-.2, 0, 1.}));
  auto b = tape.parameter({19}, Series({3}, {2., 3., 4.}));
  auto opaque = [](double x) { return std::atan(x); };
  auto unknown = tape.apply({123}, opaque, a.value);
  auto y = tape.record(contract<Sample>(unknown, b.value));
  auto seed = Series({3}, {1., 1., 1.});
  same(tape.jvp(y, b, seed), unknown.tensor());
  same(tape.vjp(y, b, seed), unknown.tensor());
  for (bool reverse : {false, true}) {
    try {
      if (reverse)
        tape.vjp(y, a, seed);
      else
        tape.jvp(y, a, seed);
      check(false);
    } catch (const Unavailable& e) {
      check(e.reason == Event::opaque && e.operation.value == 123 && e.source.value == 17);
    }
  }
  auto rule = WithPartials{opaque, [](double x) { return std::array{1. / (1 + x * x)}; }};
  auto custom = tape.apply({124}, rule, a.value);
  verify(tape, custom, a, seed, seed, [&](auto x) {
    for (auto i : std::views::iota(0, 3))
      x.data()[i] = opaque(x.data()[i]);
    return x;
  });
  auto clamped = tape.apply({125}, Clamp{-1., 1.}, a.value);
  try {
    tape.vjp(clamped, a, seed);
    check(false);
  } catch (const Unavailable& e) {
    check(e.operation.value == 125 && e.source.value == 17 && e.reason == Event::clamp && e.element == 2);
  }
  auto flat = tape.apply({126}, Clamp{-.1, .5}, a.value);
  same(tape.jvp(flat, a, seed), Series({3}, {0., 1., 0.}));
  same(tape.jvp(flat, b, seed), Series({3}));
  rejects<std::invalid_argument>([&] { tape.jvp(y, b, Series({2})); });
  rejects<std::invalid_argument>([&] { tape.vjp(y, b, Series({5})); });
  rejects<std::invalid_argument>([&] { tape.parameter({17}, Scalar{}); });
  Tape<double> other;
  auto foreign = other.parameter({19}, seed);
  rejects<std::invalid_argument>([&] { tape.vjp(y, foreign, seed); });
  auto before = tape.usage().nodes;
  rejects<std::invalid_argument>([&] { tape.record(contract<Sample>(contract<Sample>(a.value), foreign.value)); });
  check(tape.usage().nodes == before);
}
void fit() {
  constexpr std::size_t n = 32;
  Series angles({n}), goal_x({n}), goal_y({n});
  for (auto i : std::views::iota(std::size_t{}, n)) {
    angles.data()[i] = .04 + .06 * i;
    goal_x.data()[i] = .25 * std::cos(angles.data()[i]);
    goal_y.data()[i] = .25 * std::sin(angles.data()[i]);
  }
  double guess = .16;
  Usage bytes{};
  for (auto k : std::views::iota(0, 32)) {
    Tape<double> tape;
    auto l = tape.parameter({1}, Scalar({}, {guess}));
    auto theta = tape.constant(angles);
    auto loss = [&](auto fn, const Series& goal, unsigned op) {
      auto point = tape.record(contract<Sample>(l.value, tape.apply({op}, fn, theta)));
      auto delta = tape.apply({op + 1}, Subtract{}, point, tape.constant(goal));
      return tape.record(contract<>(delta, delta));
    };
    auto x = loss(Cosine{}, goal_x, 10);
    auto y = loss(Sine{}, goal_y, 20);
    auto objective = tape.apply({30}, Add{}, x, y);
    double gradient = tape.vjp(objective, l, Scalar({}, {1.})).data()[0];
    close(gradient, 2 * n * (guess - .25));
    guess -= .25 * gradient / n;
    bytes = tape.usage();
    check(bytes.nodes == 13 && bytes.partials && bytes.workspace);
  }
  close(guess, .25, 1.e-10);
  std::cout << std::format(
      "32-sample fit {:.12f} m, {} nodes, {} B values + {} B partials + {} B layout = {} B retained, {} B workspace\n",
      guess, bytes.nodes, bytes.values, bytes.partials, bytes.layout, bytes.retained(), bytes.workspace);
}
// A local inverse-kinematics check, away from branch changes and singularities.
// Only the two angles are unknown. Both bone lengths stay fixed.
void wrist() {
  struct Joint : Axis<2> {};
  struct Segment : Axis<2> {};
  using Angles = Tensor<double, Joint>;
  const auto target_x = .28 * std::cos(.4) + .25 * std::cos(1.7);
  const auto target_y = .28 * std::sin(.4) + .25 * std::sin(1.7);
  Angles q({}, {.15, .95});
  double start = 0;
  for (auto step : std::views::iota(0, 10)) {
    Tape<double> tape;
    auto angles = tape.parameter({1}, q);
    auto chain = tape.constant(Tensor<double, Segment, Joint>({}, {1, 0, 1, 1}));
    auto lengths = tape.constant(Tensor<double, Segment>({}, {.28, .25}));
    auto absolute = tape.record(contract<Segment>(chain, angles.value));
    auto x = tape.record(contract<>(lengths, tape.apply({2}, Cosine{}, absolute)));
    auto y = tape.record(contract<>(lengths, tape.apply({3}, Sine{}, absolute)));
    const double dx = target_x - x.data()[0], dy = target_y - y.data()[0], error = std::hypot(dx, dy);
    if (!step)
      start = error;
    if (error < 1.e-12) {
      same(q, Angles({}, {.4, 1.3}));
      std::cout << std::format("Wrist error {:.6f} -> {:.3e} m in {} updates, angles {:.6f}, {:.6f} rad\n", start,
                               error, step, q.data()[0], q.data()[1]);
      return;
    }
    auto a = tape.vjp(x, angles, Scalar({}, {1}));
    auto b = tape.vjp(y, angles, Scalar({}, {1}));
    auto det = a.data()[0] * b.data()[1] - a.data()[1] * b.data()[0];
    check(std::abs(det) > 1.e-8);
    q.data()[0] += (dx * b.data()[1] - dy * a.data()[1]) / det;
    q.data()[1] += (dy * a.data()[0] - dx * b.data()[0]) / det;
  }
  throw std::runtime_error("Wrist fit failed to converge");
}
void packed() {
  Tape<float> tape;
  auto w = tape.parameter({1}, Tensor<float, Sample, Bone>({2, 1}, {1, 2}));
  auto m = tape.constant(Tensor<float, Bone, Row, Col>({1}, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}));
  auto p = tape.constant(Tensor<float, Sample, Col>({2}, {1, 2, 3, 4, 5, 6, 7, 8}));
  auto tree = contract<Sample, Row>(contract<Sample, Row, Col>(w.value, m), p);
  static_assert(decltype(tree)::kernel == Kernel::apply_four);
  auto result = tape.record(tree);
  auto cot = tape.vjp(result, w, Tensor<float, Sample, Row>({2}, {1, 1, 1, 1, 1, 1, 1, 1}));
  check(cot == Tensor<float, Sample, Bone>({2, 1}, {10, 26}));
}
} // namespace
int main() {
  contractions();
  packed();
  arm();
  clocks();
  diagnostics();
  fit();
  wrist();
  std::puts("Central differences, adjoint identity, source diagnostics and time maps OK");
}
