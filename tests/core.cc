// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.arm;
import inbetween.math;

namespace {
using namespace ib;
enum class Clip { idle, walk, weight, mixed };
struct SamplePose {
  float angle;
  bool operator==(const SamplePose&) const = default;
};
template <auto A, auto B, auto W>
SamplePose blend(From<A, SamplePose> a, From<B, SamplePose> b, From<W, float> weight) {
  return {std::lerp(a.value.angle, b.value.angle, weight.value)};
}
using enum Clip;
using Clips = Inputs<From<walk, SamplePose>, From<idle, SamplePose>, From<weight, float>>;
using Mixer = Node<mixed, blend<idle, walk, weight>>;
using graph::Error;
using graph::Plan;
static_assert(Plan<Clips, Mixer>::layout.status == Error::none);
static_assert(Plan<Inputs<>, Mixer>::layout.status == Error::missing_input);
static_assert(Plan<Clips, Mixer, Mixer>::layout.status == Error::duplicate_writer);
static_assert(Plan<Inputs<From<walk, SamplePose>, From<idle, float>, From<weight, float>>, Mixer>::layout.status ==
              Error::type_mismatch);
static_assert(Plan<Inputs<From<weight, float>, From<walk, SamplePose>>, Mixer,
                   Node<idle, blend<walk, mixed, weight>>>::layout.status == Error::cycle);

void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Check failed at line {}", at.line()));
}
void mixing() {
  Pipeline<Clips, Mixer> graph;
  SamplePose resting{20}, walking{100};
  graph.evaluate({walking}, {resting}, {.25f});
  check(graph.get<mixed>().angle == 40);
  graph.evaluate({walking}, {resting}, {.25f});
  check(graph.revision<mixed>() == 1);
  resting.angle = 40;
  graph.evaluate({walking}, {resting}, {.25f});
  check(graph.get<mixed>().angle == 55);
  graph.evaluate({walking}, {resting}, {.75f});
  check(graph.get<mixed>().angle == 85 && graph.revision<mixed>() == 3);
}
void clocks() {
  for (int hz : {24, 60, 144}) {
    PlaybackClock clock;
    clock.reset(0);
    std::int64_t ticks = 0;
    for (int i : std::views::iota(1, 4 * hz + 1))
      ticks += clock.advance(double(i) / hz, true);
    check(ticks == 96);
    check(clock.advance(10, false) == 0);
    check(clock.advance(10, true) == 0);
    check(clock.advance(20, true) == 240);
    check(clock.advance(1, true) == 0);
  }
}
void projection() {
  const Camera camera{{.6f, 0, -.8f}, {0, 1, 0}, {.8f, 0, .6f}, {7, -13, 30}, 1.75f};
  const auto light = unit(Vec3{-.46f, .84f, .48f});
  auto target = std::make_unique<Target>();
  Mesh mesh;
  mesh.vertices = {{{1, 2, 3}, {1, 0, 0}}, {camera.focus, {0, -1, 0}}, {{-6, -7, 8}, {0, 0, 1}}};
  target->project_vertices(camera, mesh, light);
  check(target->projected.size() == mesh.vertices.size());
  for (const auto& [vertex, result] : std::views::zip(mesh.vertices, target->projected)) {
    const auto delta = result.p - camera.project(vertex.position);
    check(dot(delta, delta) < 1.e-8f);
    check(std::abs(result.light - dot(vertex.normal, light)) < 1.e-6f);
  }
  mesh.clear();
  target->project_vertices(camera, mesh, light);
  check(target->projected.empty());
}
void cameras() {
  Renderer<> x;
  Renderer<> y{ArmPipeline<NoOverlay>(2)};
  const auto& original = x.render({17, 45}, {12, 8}, {});
  auto pixels = original.rgba | std::ranges::to<std::vector>();
  const auto& other = y.render({17, 45}, {-91, 8}, {});
  check(std::ranges::equal(original.rgba, pixels) && other.rgba != original.rgba);
  x.render({17, 45}, {12, 8}, {});
  check(x.graph.revision<Arm::image>() == 1);
  x.render({17, 45}, {-91, 8}, {});
  check(x.graph.revision<Arm::surface>() == 1 && x.graph.revision<Arm::pose>() == 1 &&
        x.graph.revision<Arm::image>() == 2 && x.graph.revision<Arm::camera>() == 2);
  check(other.rgba == original.rgba);
  x.render({17, 45}, {-91, 8}, {true, false, true});
  check(x.graph.revision<Arm::surface>() == 1 && x.graph.revision<Arm::camera>() == 2 &&
        x.graph.revision<Arm::image>() == 3);
  for (int i : std::views::iota(0, frames)) {
    const auto& serial = x.render({i, angle(i)}, {0, 8}, {});
    const auto& parallel = y.render({i, angle(i)}, {0, 8}, {});
    check(serial.rgba == parallel.rgba);
    auto& p = x.graph.get<Arm::pose>();
    auto len = [](Vec3 v) { return std::sqrt(dot(v, v)); };
    check(std::abs(len(p.shoulder - p.elbow) - 280) < 0.001f && std::abs(len(p.wrist - p.elbow) - 250) < 0.001f);
  }
  x.render({17, 45}, {12, 8}, {});
  check(std::ranges::equal(original.rgba, pixels));
}
} // namespace
int main() {
  mixing();
  clocks();
  projection();
  cameras();
  std::puts("checks passed");
}
