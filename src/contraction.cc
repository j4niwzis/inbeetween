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

// A fixed row of the first product stays local until its vector is consumed.
// Four adjacent columns fit one 128-bit packet on the web target.
void apply_four(float* out, const float* weights, const float* matrices, const float* vectors, std::size_t rows,
                std::size_t inner) {
  using Matrix = Eigen::Matrix<float, 4, 4, Eigen::RowMajor>;
  using Vector = Eigen::Vector4f;
  for (std::size_t i = 0; i < rows; ++i) {
    Matrix sum = Matrix::Zero();
    for (std::size_t j = 0; j < inner; ++j)
      sum += weights[i * inner + j] * Eigen::Map<const Matrix>(matrices + 16 * j);
    Eigen::Map<Vector> target(out + 4 * i);
    target.noalias() = sum * Eigen::Map<const Vector>(vectors + 4 * i);
  }
}
} // namespace ib::tensor::detail
