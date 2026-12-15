// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.tensor;
import inbetween.graph;

namespace {
using namespace ib::tensor;
struct Vertex : Axis<> {};
struct Bone : Axis<> {};
struct Row : Axis<4> {};
struct Col : Axis<4> {};
struct XYZ : Axis<3> {};
using Weights = Tensor<float, Vertex, Bone>;
using Transforms = Tensor<float, Bone, Row, Col>;
using Positions = Tensor<float, Vertex, Col>;
using Skinned = Tensor<float, Vertex, Row>;

template <class W, class M, class P>
concept Skin = requires(const W& w, const M& m, const P& p) {
  { einsum<Vertex, Row>(w, m, p) } -> std::same_as<Skinned>;
};
static_assert(Skin<Weights, Transforms, Positions>);
static_assert(!Skin<Weights, Tensor<float, Vertex, Row, Col>, Positions>);
static_assert(!Skin<Weights, Transforms, Skinned>);
template <class... A>
concept Output = requires(const Positions& p) { einsum<A...>(p); };
static_assert(!Output<Vertex, Vertex> && !Output<XYZ>);
template <class... A>
concept LazyOutput = requires(const Positions& p) { contract<A...>(p); };
static_assert(!LazyOutput<Vertex, Vertex> && !LazyOutput<XYZ>);
template <class T>
concept Compatible = requires(const Positions& p, const T& t) { contract<Vertex, Col>(p, t); };
static_assert(!Compatible<Tensor<double, Col>>);
template <class... A>
concept Valid = requires { typename Tensor<float, A...>; };
static_assert(!Valid<Col, Col>);

void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Tensor check failed at line {}", at.line()));
}
template <class Error> void rejects(auto test) {
  try {
    test();
  } catch (const Error&) {
    return;
  }
  check(false);
}
void shapes() {
  const Positions p({2}, {1, 2, 3, 1, 4, 5, 6, 1});
  const Tensor<float, Col> scale({}, {2, 3, 4, 1});
  check(einsum<Vertex, Col>(p, scale) == Positions({2}, {2, 6, 12, 1, 8, 15, 24, 1}));
  check(einsum<Col, Vertex>(p) == Tensor<float, Col, Vertex>({2}, {1, 4, 2, 5, 3, 6, 1, 1}));
  check(einsum<Vertex>(p, scale) == Tensor<float, Vertex>({2}, {21, 48}));
  check(einsum<Vertex>(p) == Tensor<float, Vertex>({2}, {7, 16}));
  check(einsum<>(p, p).values().front() == 93);
  check(einsum<>(Tensor<double>({}, {2.5}), Tensor<double>({}, {3.})).values().front() == 7.5);
  check(einsum<Vertex, Row>(Weights({0, 2}), Transforms({2}), Positions({0})).values().empty());
  check(einsum<Vertex, Row>(Weights({2, 0}), Transforms({0}), p) == Skinned({2}));
  check(einsum<Vertex, Row, Col>(Weights({2, 0}), Transforms({0})) == Tensor<float, Vertex, Row, Col>({2}));
  rejects<std::invalid_argument>([] { Positions({1}, {1, 2, 3}); });
  rejects<std::invalid_argument>([&] { einsum<Vertex, Row>(Weights({2, 1}), Transforms({2}), p); });
  rejects<std::invalid_argument>([&] { einsum<Vertex, Row>(Weights({1, 2}), Transforms({2}), p); });
  rejects<std::length_error>([] { Positions({std::numeric_limits<std::size_t>::max()}); });
}

enum class Port { weights, matrices, rest, posed };
using enum Port;
using ib::From;
Skinned skin(From<weights, Weights> w, From<matrices, Transforms> m, From<rest, Positions> p) {
  const auto blended = contract<Vertex, Row, Col>(w.value, m.value);
  return contract<Vertex, Row>(blended, p.value).evaluate();
}

void skinning() {
  using Inputs = ib::Inputs<From<weights, Weights>, From<matrices, Transforms>, From<rest, Positions>>;
  ib::Pipeline<Inputs, ib::Node<posed, skin>> graph;
  // Identity and a quarter turn around Z followed by a translation.
  const Transforms m(
      {2}, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -1, 0, 5, 1, 0, 0, -2, 0, 0, 1, 3, 0, 0, 0, 1});
  for (std::size_t n : {1, 3, 137, 0, 9}) {
    Positions p({n});
    Weights w({n, 2});
    Skinned expected({n});
    for (auto v : std::views::iota(std::size_t{}, n)) {
      float t = float(v % 9) / 8;
      float x = float(v) - 7, y = float(v % 5), z = 2;
      w.data()[2 * v] = 1 - t;
      w.data()[2 * v + 1] = t;
      std::ranges::copy(std::array{x, y, z, 1.f}, p.data() + 4 * v);
      std::ranges::copy(std::array{(1 - t) * x + t * (5 - y), (1 - t) * y + t * (x - 2), z + 3 * t, 1.f},
                        expected.data() + 4 * v);
    }
    const auto direct = einsum<Vertex, Row>(w, m, p);
    check(direct.extent<Vertex>() == n && direct.extent<Row>() == 4);
    check(direct == expected);
    graph.evaluate({w}, {m}, {p});
    check(graph.get<posed>() == expected);
    auto revision = graph.revision<posed>();
    graph.evaluate({w}, {m}, {p});
    check(graph.revision<posed>() == revision);
  }
}
void dense_skinning() {
  constexpr std::size_t vertices = 113, bones = 23;
  Weights w({vertices, bones});
  Transforms m({bones});
  Positions p({vertices});
  Skinned expected({vertices});
  for (auto b : std::views::iota(std::size_t{}, bones)) {
    for (auto i : std::views::iota(0, 16))
      m.data()[16 * b + i] = std::sin(float(16 * b + i));
  }
  for (auto v : std::views::iota(std::size_t{}, vertices)) {
    for (auto c : std::views::iota(0, 4))
      p.data()[4 * v + c] = std::cos(float(4 * v + c));
    for (auto b : std::views::iota(std::size_t{}, bones)) {
      float weight = float(1 + (v + b) % bones) * 2 / (bones * (bones + 1));
      w.data()[bones * v + b] = weight;
      for (auto r : std::views::iota(0, 4)) {
        float transformed = 0;
        for (auto c : std::views::iota(0, 4))
          transformed += m.values()[16 * b + 4 * r + c] * p.values()[4 * v + c];
        expected.data()[4 * v + r] += weight * transformed;
      }
    }
  }
  auto compare = [&](const Skinned& result) {
    check(std::ranges::equal(expected.values(), result.values(),
                             [](float a, float b) { return std::abs(a - b) < 1.e-5f; }));
  };
  compare(einsum<Vertex, Row>(einsum<Vertex, Row, Col>(w, m), p));
  compare(skin({w}, {m}, {p}));
  compare(einsum<Vertex, Row>(w, m, p));
}
void streaming() {
  using Grid = Tensor<double, Vertex, Bone>;
  using Scale = Tensor<double, Bone>;
  Grid a({2, 3}, {1, 2, 3, 4, 5, 6});
  const Scale b({3}, {2, 3, 4});
  const auto product = contract<Vertex, Bone>(a, b);
  const auto rows = [&] {
    const auto local = contract<Vertex, Bone>(a, b);
    return contract<Vertex>(local, b);
  }();
  static_assert(decltype(rows)::kernel == Kernel::stream);
  check(rows.evaluate() == einsum<Vertex>(einsum<Vertex, Bone>(a, b), b));
  a.data()[0] = 8;
  check(rows.evaluate() == Tensor<double, Vertex>({2}, {98, 157}));
  // A transpose cannot stream through this schedule.
  const auto transposed = contract<Bone, Vertex>(product, b);
  static_assert(decltype(transposed)::kernel == Kernel::strided);
  check(transposed.evaluate() == einsum<Bone, Vertex>(product.evaluate(), b));
  const auto chain = contract<Vertex>(contract<Vertex, Bone>(product, b), Scale({3}, {1, 1, 1}));
  check(chain.evaluate() == rows.evaluate());
  const auto scalar = contract<>(contract<>(Tensor<double>({}, {4})), Tensor<double>({}, {3}));
  check(scalar.evaluate().values().front() == 12);
  check(contract<>(contract<Vertex, Bone>(a), a).evaluate() == einsum<>(a, a));
  check(contract<Vertex>(contract<Vertex, Bone>(Grid({3, 0})), Scale({0})).evaluate() == Tensor<double, Vertex>({3}));
  const auto owned = contract<Vertex>(contract<Vertex, Bone>(Grid({1, 3}, {4, 5, 6})), Scale({3}, {1, 2, 3}));
  check(owned.evaluate().values().front() == 32);
  rejects<std::invalid_argument>([&] { contract<Vertex>(product, Scale({4})).evaluate(); });
  rejects<std::invalid_argument>([&] { contract<Vertex>(contract<Vertex, Bone>(a, Scale({2})), b).evaluate(); });
}

void schedules() {
  const Weights w({3, 2}, {1, 2, 3, 4, 5, 6});
  const Transforms m({2});
  const Positions p({3});
  const auto blend = contract<Vertex, Row, Col>(w, m);
  const auto skin = contract<Vertex, Row>(blend, p);
  static_assert(decltype(blend)::kernel == Kernel::product);
  static_assert(decltype(skin)::kernel == Kernel::apply_four);
  const auto permuted = contract<Row, Vertex>(blend, p);
  static_assert(decltype(permuted)::kernel == Kernel::strided);
  check(permuted.evaluate() == einsum<Row, Vertex>(blend.evaluate(), p));
  const auto shared = contract<Vertex, Row>(blend, Tensor<float, Col>({}, {1, 2, 3, 4}));
  static_assert(decltype(shared)::kernel == Kernel::stream);
  check(shared.evaluate() == Skinned({3}));
  check(contract<Vertex, Row>(contract<Vertex, Row, Col>(Weights({0, 2}), m), Positions({0})).evaluate() ==
        Skinned({0}));
  check(contract<Vertex, Row>(contract<Vertex, Row, Col>(Weights({3, 0}), Transforms({0})), p).evaluate() ==
        Skinned({3}));
  rejects<std::invalid_argument>([&] { contract<Vertex, Row>(blend, Positions({2})).evaluate(); });
  rejects<std::invalid_argument>(
      [&] { contract<Vertex, Row>(contract<Vertex, Row, Col>(w, Transforms({3})), p).evaluate(); });

  // Rectangular matrices take the scalar streaming path with two reductions.
  const Tensor<float, Bone, XYZ, Col> t({2},
                                        {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 0, 1, 0, 1, 1, 0, 1, 0, 0, 0, 1, 1});
  const Positions vectors({3}, {1, 2, 3, 4, 2, 1, 1, 1, 1, 0, 2, 1});
  const auto rectangular = contract<Vertex, XYZ>(contract<Vertex, XYZ, Col>(w, t), vectors);
  static_assert(decltype(rectangular)::kernel == Kernel::stream);
  check(rectangular.evaluate() == einsum<Vertex, XYZ>(einsum<Vertex, XYZ, Col>(w, t), vectors));
}
} // namespace
int main() {
  shapes();
  skinning();
  dense_skinning();
  streaming();
  schedules();
  std::puts("Named axes, broadcasting, contractions and skinning OK");
}
