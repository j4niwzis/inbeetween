// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.binding;
import std;
export import inbetween.topology;

export namespace ib::geo {
namespace detail {
template <std::size_t N, class D> const auto& cells(const Geometry<D>& geometry) {
  static_assert(N == 3 || N == 4);
  if constexpr (N == 3)
    return geometry.triangles;
  else
    return geometry.tetrahedra;
}

// Compute weights in rest space once. A point off the triangle plane
// cannot be represented by its three vertices without losing its moment.
template <class D, std::size_t N>
std::array<double, N> weights(const Positions<D>& points, const Element<D, N>& cell, Point<World> point) {
  const auto& [id, v] = cell;
  auto a = points[v[0]].xyz;
  auto u = points[v[1]].xyz - a, w = points[v[2]].xyz - a, r = point.xyz - a;
  auto normal = cross(u, w);
  std::array<double, N> b{};
  constexpr double tolerance = 1.e-9;
  if constexpr (N == 3) {
    const auto area = norm(normal);
    if (std::abs(dot(normal, r)) > tolerance * area * std::max(norm(u), norm(w)))
      throw std::invalid_argument(std::format("Point off triangle {}", id.value));
    b[1] = dot(cross(r, w), normal) / dot(normal, normal);
    b[2] = dot(cross(u, r), normal) / dot(normal, normal);
    b[0] = 1 - b[1] - b[2];
  } else {
    auto t = points[v[3]].xyz - a;
    const auto det = dot(normal, t);
    b[1] = dot(cross(r, w), t) / det;
    b[2] = dot(cross(u, r), t) / det;
    b[3] = dot(normal, r) / det;
    b[0] = 1 - b[1] - b[2] - b[3];
  }
  for (double value : b)
    if (!std::isfinite(value) || value < -tolerance || value > 1 + tolerance)
      throw std::invalid_argument(std::format("Point outside element {}", id.value));
  return b;
}
} // namespace detail

template <class Source, class Target, std::size_t N> class Binding {
  using V = Vertex<Target>;
  using C = Cell<Source, N>;
  struct Row {
    Index<C> host;
    std::array<double, N> weights;
  };
  Rest<Source> source_;
  Rest<Target> target_;
  Attribute<V, Row> rows_;

  void check(const Rest<Source>& source, const Rest<Target>& target) const {
    // Equal revision numbers alone cannot authorize an index into a rebuilt mesh.
    if (source != source_ || target != target_)
      throw std::invalid_argument("Binding belongs to different rest geometry");
  }
  void visit(Index<V> i, auto&& fn) const {
    const auto& row = rows_[i];
    const auto& host = detail::cells<N>(source_.geometry())[row.host];
    for (auto [index, weight] : std::views::zip(host.vertices, row.weights))
      fn(index, weight);
  }

 public:
  Binding(Rest<Source> source, Rest<Target> target, const Attribute<V, Index<C>>& hosts)
      : source_(std::move(source)), target_(std::move(target)) {
    const auto& geometry = source_.geometry();
    const auto& points = target_.geometry().positions;
    const auto& cells = detail::cells<N>(geometry);
    if (hosts.size() != points.size())
      throw std::invalid_argument("Missing binding hosts");
    rows_.reserve(points.size());
    for (auto i : points.indices()) {
      auto host = hosts[i];
      if (host.value >= cells.size())
        throw std::invalid_argument(
            std::format("Invalid host {} at target vertex {}", host.value, target_.geometry().ids[i].value));
      rows_.append({host, detail::weights(geometry.positions, cells[host], points[i])});
    }
  }

  std::size_t bytes() const { return rows_.bytes(); }
  Id<C> element(Index<V> i) const { return detail::cells<N>(source_.geometry())[rows_[i].host].id; }
  void update(const Pose<Source>& source, Pose<Target>& target) const {
    check(source.rest(), target.rest());
    if constexpr (std::same_as<Source, Target>)
      if (&source == &target)
        throw std::invalid_argument("Binding update requires separate storage");
    for (auto i : rows_.indices()) {
      Vector x{};
      visit(i, [&](auto j, double w) { x = x + source.positions()[j].xyz * w; });
      target.set(i, {x});
    }
  }
  // Apply the transpose of the same interpolation operator. Accumulate so
  // several contacts can act on the same host without losing a contribution.
  void scatter(const Pose<Source>& source, const Pose<Target>& target, Index<V> point, Vector force,
               Attribute<Vertex<Source>, Vector>& forces) const {
    check(source.rest(), target.rest());
    if (!finite(force) || forces.size() != source.positions().size())
      throw std::invalid_argument("Invalid load field");
    visit(point, [&](auto j, double w) { forces[j] = forces[j] + force * w; });
  }
};
} // namespace ib::geo
