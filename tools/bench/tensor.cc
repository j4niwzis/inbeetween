// SPDX-License-Identifier: AGPL-3.0-only
import inbetween.tensor;
using namespace ib::tensor;
struct Vertex : Axis<> {};
struct Bone : Axis<> {};
struct Row : Axis<4> {};
struct Col : Axis<4> {};
using Weights = Tensor<float, Vertex, Bone>;
using Matrices = Tensor<float, Bone, Row, Col>;
using Positions = Tensor<float, Vertex, Col>;
auto skin(const Weights& w, const Matrices& m, const Positions& p) {
  return einsum<Vertex, Row>(einsum<Vertex, Row, Col>(w, m), p);
}
