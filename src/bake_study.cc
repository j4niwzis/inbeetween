// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.bake_study;
import std;
export import inbetween.archive;
import inbetween.arm;
import inbetween.history;
import inbetween.bend;
import inbetween.garment;
import inbetween.math;

export namespace ib::study {
enum class Id { target, elbow };
struct Spring {
  double angle = 8, speed = 0;
};
struct Codec {
  static constexpr std::uint64_t schema = 1;
  static void write(CheckpointWriter& out, const std::tuple<double, Spring>& values) {
    const auto& [target, s] = values;
    out.real(target);
    out.real(s.angle);
    out.real(s.speed);
  }
  static std::tuple<double, Spring> read(CheckpointReader& in) {
    auto target = in.real();
    return {target, Spring{in.real(), in.real()}};
  }
};
inline double drive(Step step, Previous<Id::target, double>) {
  return bend::evaluate_at(step.time, authored_rate, 1);
}
inline Spring follow(Step step, Previous<Id::elbow, Spring> old, Held<Id::target, double> target) {
  auto s = old.value;
  const auto dt = step.seconds_per_step.value();
  s.speed += dt * (484. * (target.value - s.angle) - 42. * s.speed);
  s.angle += dt * s.speed;
  return s;
}
inline auto history_of(std::size_t budget) {
  return make_history<Codec>({budget, 0, 10, {}}, Group<Id::target, drive>{Rate(120), 8.},
                             Group<Id::elbow, follow>{Rate(240), {}});
}
using History = decltype(history_of(0));
inline bake::Key key_of(std::string build, bake::Quality quality = bake::Quality::strict) {
  return {std::move(build),
          "local",
          "cpu",
          "binary64 spring, binary32 mesh",
          1,
          1,
          {{1, 1}, {2, 1}},
          bake::Length::millimetre,
          quality,
          authored_rate,
          {},
          {},
          frames};
}
inline bake::Surface evaluate(const History& history, bake::Request request) {
  auto sample = history.seek(request.source);
  const auto& s = sample.snapshot.get().get<Id::elbow>();
  const int index = static_cast<int>(step_at_or_before(request.source, authored_rate).value % frames);
  const auto pose = solve_pose({index, static_cast<float>(s.angle)});
  bake::Surface surface;
  shape_arm(surface.mesh, pose);
  if (request.quality == bake::Quality::preview) {
    // Exercise a known error budget of 1/32 mm per coordinate.
    for (auto& v : surface.mesh.vertices) {
      auto quantize = [](float x) { return std::round(x * 16.f) / 16.f; };
      v.position = {quantize(v.position.x), quantize(v.position.y), quantize(v.position.z)};
    }
  }
  return surface;
}

// Both views use the same world-space pivot. Playback accepts no history.
inline Camera camera_for(View view) {
  auto camera = aim({}, view);
  camera.focus = {0, -44, 0};
  camera.scale = .70f;
  return camera;
}
inline void paint(Target& target, const bake::Surface& sample, View view) {
  const auto camera = camera_for(view);
  for (const auto& f : sample.mesh.faces)
    if (f.material >= std::size(palette))
      throw std::invalid_argument("Unknown sleeve material");
  target.paint(camera, sample.mesh, {}, {});
}
} // namespace ib::study
