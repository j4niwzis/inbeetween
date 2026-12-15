// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.arm;

import std;
export import inbetween.geometry;
export import inbetween.skeleton;
export import inbetween.time;
export import inbetween.raster;
import inbetween.garment;
export import inbetween.frame;
import inbetween.math;
import inbetween.bend;

export namespace ib {
float bend_at(float t) {
  return 8 + 121 * ease((t - .05f) / .38f) - 121 * ease((t - .52f) / .45f);
}

float angle(int frame, float strength = 1.f) {
  return bend::evaluate(frame, strength);
}

// These identifiers belong to the sample. The graph itself knows nothing about arms.
enum class Arm { motion, view, layers, overlay, pose, surface, camera, image };
namespace sample {
Pose animate(From<Arm::motion, Motion> input) {
  return solve_pose(input.value);
}

void deform(Mesh& out, From<Arm::pose, Pose> rig) {
  shape_arm(out, rig.value);
}

Camera focus(From<Arm::pose, Pose> rig, From<Arm::view, View> angles) {
  return aim(rig.value, angles.value);
}

template <class Overlay>
void draw(Target& out, From<Arm::camera, Camera> camera, From<Arm::surface, Mesh> surface, From<Arm::pose, Pose> rig,
          From<Arm::layers, Display> layers, From<Arm::overlay, Overlay> overlay) {
  out.paint(camera.value, surface.value, rig.value, layers.value);
  overlay.value.draw(out.px);
}
} // namespace sample

template <class Overlay = NoOverlay>
using ArmPipeline = FrameGraph<
    Inputs<From<Arm::motion, Motion>, From<Arm::view, View>, From<Arm::layers, Display>, From<Arm::overlay, Overlay>>,
    Node<Arm::image, sample::draw<Overlay>>, Store<Node<Arm::camera, sample::focus>, Lifetime::retain>,
    Store<Node<Arm::surface, sample::deform>, Lifetime::retain>,
    Store<Node<Arm::pose, sample::animate>, Lifetime::retain>>;

template <class Overlay = NoOverlay> struct Renderer {
  ArmPipeline<Overlay> graph;
  const Frame& render(Motion sample, View camera, Display layers, const Overlay& overlay = {}) {
    graph.evaluate({sample}, {camera}, {layers}, {overlay});
    return graph.template get<Arm::image>().px;
  }
};
} // namespace ib
