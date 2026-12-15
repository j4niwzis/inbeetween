// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.tensor;

namespace {
using namespace ib::tensor;
struct Vertex : Axis<> {};
struct Bone : Axis<16> {};
struct Row : Axis<4> {};
struct Col : Axis<4> {};

void trial(std::size_t n) {
  Tensor<float, Vertex, Bone> weights({n});
  Tensor<float, Bone, Row, Col> matrices;
  Tensor<float, Vertex, Col> vectors({n});
  for (auto i : std::views::iota(std::size_t{}, matrices.values().size()))
    matrices.data()[i] = std::sin(float(i));
  for (auto i : std::views::iota(std::size_t{}, vectors.values().size()))
    vectors.data()[i] = std::cos(float(i));
  for (auto v : std::views::iota(std::size_t{}, n))
    for (auto b : std::views::iota(0, 16))
      weights.data()[16 * v + b] = float(1 + (v + b) % 16) / 136;
  auto eager = [&] { return einsum<Vertex, Row>(einsum<Vertex, Row, Col>(weights, matrices), vectors); };
  auto fused = [&] { return contract<Vertex, Row>(contract<Vertex, Row, Col>(weights, matrices), vectors).evaluate(); };
  auto direct = [&] { return einsum<Vertex, Row>(weights, matrices, vectors); };
  const auto reference = eager();
  float max_error = 0;
  auto sample = [&](auto compute) {
    const auto start = std::chrono::steady_clock::now();
    const auto result = compute();
    const auto elapsed = std::chrono::steady_clock::now() - start;
    for (auto [x, y] : std::views::zip(reference.values(), result.values())) {
      const auto error = std::abs(x - y);
      if (!(error <= 1.e-5f))
        throw std::logic_error("Skinning results diverged");
      max_error = std::max(max_error, error);
    }
    return std::chrono::duration<double, std::micro>(elapsed).count();
  };
  // Rotate the order to share cache warmup costs.
  std::array<std::array<double, 21>, 3> times;
  for (auto i : std::views::iota(0, 21))
    for (auto j : std::views::iota(0, 3)) {
      const auto variant = (i + j) % 3;
      times[variant][i] = variant == 0 ? sample(eager) : variant == 1 ? sample(fused) : sample(direct);
    }
  for (auto& row : times)
    std::ranges::sort(row);
  std::printf("%zu vertices: eager %.2f us, fused %.2f us, direct %.2f us, max abs error %.3g\n", n, times[0][10],
              times[1][10], times[2][10], max_error);
}
} // namespace
int main() {
  trial(512);
  trial(65536);
}
