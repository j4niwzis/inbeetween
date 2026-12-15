// SPDX-License-Identifier: AGPL-3.0-only
module;
#include <Eigen/Core>

module inbetween.raster;
import std;
import inbetween.geometry;
import inbetween.math;

namespace ib {
void Target::project_vertices(const Camera& cam, const Mesh& shape, Vec3 light) {
  using Eigen::Array4f;
  // Each lane is a dot product. The first three use the camera-relative
  // position, the fourth uses the normal. No mesh repacking or padding.
  const Array4f x{cam.right.x, cam.up.x, cam.forward.x, light.x};
  const Array4f y{cam.right.y, cam.up.y, cam.forward.y, light.y};
  const Array4f z{cam.right.z, cam.up.z, cam.forward.z, light.z};
  const Array4f scale{cam.scale, -cam.scale, 1, 1};
  const Array4f origin{width * .5f, height * .5f, 0, 0};
  projected.resize(shape.vertices.size());
  std::ranges::transform(shape.vertices, projected.begin(), [&](const Vertex& v) {
    const auto p = v.position - cam.focus;
    const auto n = v.normal;
    const Array4f dots =
        Array4f{p.x, p.x, p.x, n.x} * x + Array4f{p.y, p.y, p.y, n.y} * y + Array4f{p.z, p.z, p.z, n.z} * z;
    const Array4f result = origin + scale * dots;
    return Point{{result[0], result[1], result[2]}, result[3]};
  });
}
} // namespace ib
