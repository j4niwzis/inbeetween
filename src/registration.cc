// SPDX-License-Identifier: AGPL-3.0-only
module;
#include <Eigen/LU>
#include <Eigen/SVD>

module inbetween.atlas;
import std;

namespace ib::atlas {
Error measure(const geo::Frame& transform, const std::vector<Pair>& points) {
  if (points.empty())
    throw std::invalid_argument("Missing landmarks");
  Error error{0, 0, points.front().id};
  double sum = 0;
  for (const auto& p : points) {
    auto delta = transform.world({p.source}).xyz - p.target;
    double squared = geo::dot(delta, delta);
    if (squared > error.maximum * error.maximum) {
      error.maximum = std::sqrt(squared);
      error.worst = p.id;
    }
    sum += squared;
  }
  if (!std::isfinite(sum))
    throw std::invalid_argument("Invalid landmark error");
  error.rms = std::sqrt(sum / points.size());
  return error;
}

Registration align(const Correspondence& input) {
  if (input.source != input.target || (input.source.bone == Bone::pelvis) != (input.source.side == Side::midline))
    throw std::invalid_argument("Bone or side mismatch");
  const auto& points = input.landmarks;
  if (points.size() < 3)
    throw std::invalid_argument("Need three landmarks");
  auto as_column = [](Vector p) { return Eigen::Vector3d{p.x, p.y, p.z}; };
  auto as_vector = [](const Eigen::Vector3d& p) { return Vector{p[0], p[1], p[2]}; };
  Eigen::Vector3d a = Eigen::Vector3d::Zero(), b = Eigen::Vector3d::Zero();
  std::set<geo::Id<Landmark>> names;
  for (const auto& p : points) {
    if (!names.insert(p.id).second || !geo::finite(p.source) || !geo::finite(p.target))
      throw std::invalid_argument("Ambiguous or invalid landmark");
    a += as_column(p.source);
    b += as_column(p.target);
  }
  a /= points.size();
  b /= points.size();
  Eigen::Matrix3d covariance = Eigen::Matrix3d::Zero();
  for (const auto& p : points)
    covariance.noalias() += (as_column(p.target) - b) * (as_column(p.source) - a).transpose();
  if (!covariance.allFinite())
    throw std::invalid_argument("Invalid covariance");
  Eigen::JacobiSVD<Eigen::Matrix3d> svd(covariance, Eigen::ComputeFullU | Eigen::ComputeFullV);
  auto s = svd.singularValues();
  // Planar landmarks determine a proper rotation. Collinear ones leave a free twist.
  if (svd.info() != Eigen::Success || !s.allFinite() || s[1] <= 1.e-10 * s[0])
    throw std::invalid_argument("Unresolved landmark orientation");
  auto u = svd.matrixU();
  if (u.determinant() * svd.matrixV().determinant() < 0)
    u.col(2) *= -1;
  Eigen::Matrix3d rotation = u * svd.matrixV().transpose();
  geo::Frame frame{as_vector(b - rotation * a), as_vector(rotation.col(0)), as_vector(rotation.col(1)),
                   as_vector(rotation.col(2)), 1};
  return {input.source, frame, measure(frame, points), s[1] / s[0]};
}
} // namespace ib::atlas
