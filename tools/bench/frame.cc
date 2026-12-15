// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.frame;
import inbetween.tensor;

namespace {
using namespace ib;
using namespace ib::tensor;
struct Vertex : Axis<> {};
struct Bone : Axis<16> {};
struct Row : Axis<4> {};
struct Col : Axis<4> {};
using Matrices = Tensor<float, Bone, Row, Col>;
using Rig = Blocks<Matrices, 1>;
struct Point {
  float x, y, z;
};
constexpr std::size_t width = 512, blocks = 128;
using Points = Blocks<Point, width>;
// Keep the actual deformed vertices inside the output budget.
using Tile = std::array<Point, width>;
struct Scene {
  Points rest;
  Rig pose;
  float yaw{};
};
enum class Port { rest, pose, yaw, skin, left, right };
using enum Port;

void deform(Tile& out, From<rest, Points::Block> vertices, From<pose, Rig::Block> matrices) {
  const auto& input = vertices.value.values();
  const auto n = input.size();
  Tensor<float, Vertex, Bone> weights({n});
  Tensor<float, Vertex, Col> p({n});
  for (auto v : std::views::iota(std::size_t{}, n)) {
    const auto& a = input[v];
    std::ranges::copy(std::array{a.x, a.y, a.z, 1.f}, p.data() + 4 * v);
    for (auto b : std::views::iota(0, 16))
      weights.data()[16 * v + b] = float(1 + (v + b) % 16) / 136;
  }
  const auto blend = contract<Vertex, Row, Col>(weights, matrices.value.values().front());
  const auto positions = contract<Vertex, Row>(blend, p).evaluate();
  if (n != width)
    throw std::logic_error("The benchmark expects full blocks");
  for (auto v : std::views::iota(std::size_t{}, n))
    out[v] = {positions.values()[4 * v], positions.values()[4 * v + 1], positions.values()[4 * v + 2]};
}
float project(From<skin, Tile> vertices, From<yaw, float> angle) {
  const auto c = std::cos(angle.value), s = std::sin(angle.value);
  float checksum = 0;
  for (auto v : vertices.value)
    checksum += v.x * c + v.z * s;
  return checksum;
}
float side(From<skin, Tile> vertices) {
  float checksum = 0;
  for (auto v : vertices.value)
    checksum += v.y + v.z;
  return checksum;
}
using Graph = FrameGraph<Inputs<From<rest, Points::Block>, From<pose, Rig::Block>, From<yaw, float>>,
                         Node<skin, deform>, Node<left, project>, Node<right, side>>;
void evaluate(Graph& graph, SnapshotHandle<Scene> snapshot) {
  graph.evaluate(
      snapshot, [](const Scene& scene) { return scene.rest.count(); },
      [](const Scene& scene, auto i) { return std::tie(scene.rest.block(i), scene.pose.block(0), scene.yaw); });
}
auto runs(const Graph& graph) {
  std::uint64_t total = 0;
  for (auto i : std::views::iota(std::size_t{}, blocks))
    total += graph.revision<skin>(i);
  return total;
}
void measure(Graph& graph, Publisher<Scene>& scene, const char* label, std::size_t expected, auto edit) {
  std::array<double, 31> times;
  for (auto& time : times) {
    auto before = runs(graph);
    auto next = edit(scene);
    auto start = std::chrono::steady_clock::now();
    evaluate(graph, next);
    time = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    if (runs(graph) - before != expected)
      throw std::logic_error("Unexpected number of deformed blocks");
  }
  std::ranges::sort(times);
  std::printf("%s: %.1f us (deformed blocks = %zu)\n", label, times[times.size() / 2], expected);
}
auto trial(std::size_t workers, OutputBudget budget = {}) {
  Matrices matrices;
  for (auto i : std::views::iota(std::size_t{}, matrices.values().size()))
    matrices.data()[i] = std::sin(float(i));
  Publisher<Scene> scene({Points(std::vector<Point>(blocks * width, {1, 2, 3})), Rig({matrices}), 0});
  // Two cheap projections of a single dirty block cost less than waking the team.
  Graph graph(budget, workers, 4);
  evaluate(graph, scene.acquire());
  auto memory = graph.memory();
  if (memory.bytes() > budget.bytes)
    throw std::logic_error("Output budget exceeded");
  std::printf("workers = %zu, resident = %zu B, scratch = %zu B, batch = %zu\n", workers, memory.resident_bytes,
              memory.scratch_bytes, memory.batch);
  measure(graph, scene, "full", blocks, [](auto& source) {
    return source.modify([](Scene& draft) {
      draft.pose.modify(0, 1, [](auto, Matrices m) {
        m.data()[0] += .01f;
        return m;
      });
    });
  });
  measure(graph, scene, "one vertex", 1, [](auto& source) {
    return source.modify([](Scene& draft) {
      draft.rest.modify(600, 1, [](auto, Point p) {
        p.x += .1f;
        return p;
      });
    });
  });
  measure(graph, scene, "camera", graph.retained<skin>() ? 0 : blocks,
          [](auto& source) { return source.modify([](Scene& draft) { draft.yaw += .01f; }); });
  measure(graph, scene, "unchanged", 0, [](auto& source) { return source.acquire(); });
  std::array<std::array<float, 2>, blocks> result;
  for (auto i : std::views::iota(std::size_t{}, blocks))
    result[i] = {graph.get<left>(i), graph.get<right>(i)};
  return result;
}
} // namespace
int main() {
  const auto one = trial(1);
  if (one != trial(4) || one != trial(4, OutputBudget{64 * 1024}) || one != trial(4, OutputBudget{256 * 1024}))
    throw std::logic_error("Serial and parallel results differ");
}
