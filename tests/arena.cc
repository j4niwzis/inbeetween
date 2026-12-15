// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.frame;
namespace {
using namespace ib;
enum class Signal { input, view, t0, t1, t2, shared, a, b };
using enum Signal;
struct alignas(64) Big {
  std::array<int, 16> x;
};
struct Small {
  std::vector<int> values;
};
void first(Big& out, From<input, int> in) {
  void* p = &out;
  auto bytes = sizeof(Big);
  if (!std::align(alignof(Big), bytes, p, bytes))
    throw std::runtime_error("Misaligned scratch slot");
  out.x.fill(in.value);
}
int second(From<t0, Big> x) {
  return x.value.x[15] * 3;
}
void third(Small& out, From<t1, int> x) {
  out.values = {x.value, x.value + 1};
}
Big common(From<t2, Small> x) {
  Big out;
  out.x.fill(x.value.values[1]);
  return out;
}
int left(From<shared, Big> x, From<view, int> y) {
  return x.value.x[0] + y.value;
}
int right(From<shared, Big> x) {
  return 2 * x.value.x[13];
}
// The two intermediates can reuse an address. One owns heap storage,
// the other needs stricter alignment. A resize can change cache mode.
using TestGraph = FrameGraph<Inputs<From<input, int>, From<view, int>>, Node<b, right>, Node<a, left>, Node<t2, third>,
                             Node<shared, common>, Node<t1, second>, Node<t0, first>>;
struct Scene {
  std::array<int, 39> values{};
  int angle{};
  std::size_t n = 39;
};
} // namespace
int main() {
  Publisher<Scene> store(Scene{});
  std::mt19937 rng(31);
  for (auto limit : {640u, 768u, 1024u, 2048u, 8192u}) {
    TestGraph graph(OutputBudget{limit}, 4);
    for (auto k : std::views::iota(0, 200)) {
      auto next = store.modify([&](Scene& s) {
        if (k % 9 == 0)
          s.n = rng() % 40;
        if (k % 2 == 0)
          s.values[rng() % 39] = rng() % 1000;
        if (k % 3 == 0)
          s.angle = rng() % 1000;
      });
      auto& s = next.get();
      graph.evaluate(
          next, [](auto& state) { return state.n; },
          [](const Scene& scene, auto i) { return std::tie(scene.values[i], scene.angle); });
      if (graph.memory().bytes() > limit)
        throw std::runtime_error("Exceeded output budget");
      for (auto i : std::views::iota(std::size_t{}, s.n)) {
        auto value = 3 * s.values[i] + 1;
        if (graph.get<a>(i) != value + s.angle || graph.get<b>(i) != value * 2)
          throw std::runtime_error("Output differs from scalar reference");
      }
    }
  }
  std::puts("1000 evaluations, 5 budgets, 4 workers OK");
}
