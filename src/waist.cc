// SPDX-License-Identifier: AGPL-3.0-only
module;
#include <Eigen/Sparse>
module inbetween.actor;
import std;
import inbetween.drape;
namespace ib::illustration {
// Soft support directions avoid a discontinuous choice of a single plane at the waist.
// The local edge solve retains lengths while enforcing the support half spaces.
void fit_waist(Points& x, const Model& m, const Points& pants, V center) {
  using namespace drape;
  Indices slot(m.bind.size(), -1), ids, active;
  for (auto f : m.suit)
    for (int i : f.id)
      slot[i] = -2;
  Scalars ramp;
  for (int i = 0; i < int(slot.size()); i++)
    if (slot[i] == -2) {
      auto& w = m.weights[i];
      auto z = m.bind[i].z;
      slot[i] = -1;
      if (z >= 202 || w[0] + w[1] + w[2] + w[3] <= .38)
        continue;
      if (z < 196) {
        slot[i] = int(active.size());
        active.push_back(int(ids.size()));
      }
      ids.push_back(i);
      ramp.push_back(std::clamp((196 - z) / 80, 0., 1.));
    }
  auto support = [&](V n) {
    double h = -std::numeric_limits<double>::infinity();
    for (auto p : pants)
      h = std::max(h, dot(p, n));
    return h;
  };
  Points directions, normals;
  Scalars hull, lower;
  for (int i = 0; i < 16; i++)
    for (int j = 0; j < 48; j++) {
      double az = j * std::numbers::pi / 24, el = -.25 + 1.81 * i / 15;
      V v{std::cos(az) * std::cos(el), std::sin(az) * std::cos(el), std::sin(el)};
      directions.push_back(v);
      hull.push_back(support(v) + .009);
    }
  int n = int(ids.size()), count = int(active.size());
  if (!count)
    return;
  std::vector<std::vector<std::pair<int, double>>> neighbours(n);
  for (int i = 0; i < n; i++) {
    auto p = x[ids[i]], q = p + unit(p - center) * .020;
    Scalars bias;
    for (std::size_t j = 0; j < hull.size(); j++)
      bias.push_back(dot(q, directions[j]) - hull[j]);
    double best = std::ranges::max(bias);
    V a{};
    for (std::size_t j = 0; j < hull.size(); j++)
      a = a + directions[j] * std::exp((bias[j] - best) / .016);
    a = unit(a);
    normals.push_back(a);
    lower.push_back(support(a) + .0065 - dot(a, p));
    double total = 0;
    for (int j = 0; j < n; j++) {
      auto d = x[ids[j]] - p;
      double r = dot(d, d);
      if (r > .035 * .035)
        continue;
      double w = std::exp(-.5 * r / (.014 * .014));
      neighbours[i].emplace_back(j, w);
      total += w;
    }
    for (auto& [j, w] : neighbours[i])
      w /= total;
  }
  Points delta(n), next(n);
  for (int k = 0; k < 80; k++) {
    for (int i = 0; i < n; i++) {
      V p{};
      for (auto [j, w] : neighbours[i])
        p = p + delta[j] * w;
      p = p * (.996 * ramp[i]);
      next[i] = p + normals[i] * (std::max(0., lower[i] - dot(p, normals[i])) * ramp[i]);
    }
    delta.swap(next);
  }
  struct Edge {
    int a, b;
    V d;
    double rest, weight;
  };
  std::set<std::pair<int, int>> pairs;
  for (auto f : m.suit)
    for (int i : f.id)
      for (int j : f.id)
        if (i < j && (slot[i] >= 0 || slot[j] >= 0))
          pairs.emplace(i, j);
  std::vector<Edge> edges;
  std::vector<Eigen::Triplet<double>> entries;
  for (auto [i, j] : pairs) {
    auto d = x[j] - x[i];
    double len = length(d);
    if (len <= 1e-6)
      continue;
    double w = std::clamp(.006 / len, .35, 4.);
    int a = slot[i], b = slot[j];
    edges.push_back({a, b, d, len, w});
    if (a >= 0)
      entries.emplace_back(a, a, w);
    if (b >= 0)
      entries.emplace_back(b, b, w);
    if (a >= 0 && b >= 0) {
      entries.emplace_back(a, b, -w);
      entries.emplace_back(b, a, -w);
    }
  }
  constexpr double stiffness = .20;
  Points p, dual(count), residual(edges.size()), projection(count), target(edges.size());
  Scalars retain;
  for (int i : active) {
    p.push_back(delta[i]);
    retain.push_back(.0009 + .005 * (1 - ramp[i]) * (1 - ramp[i]));
    entries.emplace_back(slot[ids[i]], slot[ids[i]], retain.back() + stiffness);
  }
  Eigen::SparseMatrix<double> matrix(count, count);
  matrix.setFromTriplets(entries.begin(), entries.end());
  Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>> solver(matrix);
  require(solver.info() == Eigen::Success, "Waist factorization failed");
  auto project = [&](int i, V v) {
    int j = active[i];
    auto a = normals[j];
    return v + a * std::max(0., lower[j] - dot(v, a));
  };
  auto edge = [&](Edge e) { return (e.b < 0 ? V{} : p[e.b]) - (e.a < 0 ? V{} : p[e.a]); };
  Eigen::MatrixX3d rhs(count, 3);
  for (int k = 0; k < 110; k++) {
    Points sum(count);
    for (std::size_t i = 0; i < edges.size(); i++) {
      auto e = edges[i];
      auto d = edge(e) + e.d + residual[i];
      double r = std::max(1e-12, length(d));
      target[i] = d * (std::clamp(r, .945 * e.rest, 1.05 * e.rest) / r) - e.d;
      auto q = (target[i] - residual[i]) * e.weight;
      if (e.a >= 0)
        sum[e.a] = sum[e.a] - q;
      if (e.b >= 0)
        sum[e.b] = sum[e.b] + q;
    }
    for (int i = 0; i < count; i++) {
      projection[i] = project(i, p[i] + dual[i]);
      auto v = sum[i] + (projection[i] - dual[i]) * stiffness + delta[active[i]] * retain[i];
      rhs.row(i) << v.x, v.y, v.z;
    }
    Eigen::MatrixX3d solved = solver.solve(rhs);
    for (int i = 0; i < count; i++) {
      p[i] = {solved(i, 0), solved(i, 1), solved(i, 2)};
      dual[i] = dual[i] + (p[i] - projection[i]);
    }
    for (std::size_t i = 0; i < edges.size(); i++)
      residual[i] = residual[i] + (edge(edges[i]) - target[i]);
  }
  for (int i = 0; i < count; i++) {
    auto& v = x[ids[active[i]]];
    v = v + project(i, p[i]);
  }
}
} // namespace ib::illustration
