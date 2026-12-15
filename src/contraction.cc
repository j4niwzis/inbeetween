// SPDX-License-Identifier: AGPL-3.0-only
module;
#include <Eigen/Core>

module inbetween.tensor;
import std;

namespace ib::tensor::detail {
void multiply(float* out, const float* left, const float* right, std::size_t rows, std::size_t inner,
              std::size_t columns) {
  using Matrix = Eigen::Matrix<float, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;
  Eigen::Map<Matrix> result(out, rows, columns);
  result.noalias() = Eigen::Map<const Matrix>(left, rows, inner) * Eigen::Map<const Matrix>(right, inner, columns);
}
} // namespace ib::tensor::detail
