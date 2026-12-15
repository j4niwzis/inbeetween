// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.skeleton;

import std;
import inbetween.math;

import inbetween.time;

export namespace ib {

struct Motion {
  int frame;
  float bend;
  bool operator==(const Motion&) const = default;
};

// The sample animates the shoulder relative to a fixed elbow. The chain
// itself accepts a shoulder position in the parent coordinate system.
struct Pose {
  float upper, bend, cycle;
  Vec3 shoulder, elbow, wrist;
};
struct ArmChain {
  float upper_length = 280, forearm_length = 250;
  Pose solve(Vec3 shoulder, float upper, float bend, float cycle) const {
    const auto elbow = shoulder + along(upper) * upper_length;
    return {upper, bend, cycle, shoulder, elbow, elbow + along(upper + bend) * forearm_length};
  }
};
Pose solve_pose(const Motion& sample) {
  const float t = phase(sample.frame);
  const float upper = rad * (-9 + 13 * std::sin(2 * pi * (t - .15f)));
  constexpr ArmChain chain;
  return chain.solve(along(upper) * -chain.upper_length, upper, rad * std::clamp(sample.bend, 0.f, 135.f), t);
}

} // namespace ib
