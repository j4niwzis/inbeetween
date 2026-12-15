// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.distance;
import std;
export import inbetween.topology;

export namespace ib::collision {
using geo::Vector;
using Triangle = std::array<Vector, 3>;
using Weights = std::array<double, 3>;
struct Motion {
  Triangle start, end;
  Triangle at(double t) const {
    Triangle p;
    for (auto [x, a, b] : std::views::zip(p, start, end))
      x = a + (b - a) * t;
    return p;
  }
};
struct Plane {
  geo::TopologyKey key;
  Vector normal;
  double offset;
  void validate() const {
    if (!finite(normal) || std::abs(norm(normal) - 1) > 1.e-12 || !std::isfinite(offset))
      throw std::invalid_argument("Expected a plane with a unit normal");
  }
  bool operator==(const Plane&) const = default;
};
struct Witness {
  Vector point;
  Weights weights;
};
struct Distance {
  Witness a, b;
  Vector normal;
  double gap;
};
struct Impact {
  double time;
  Distance first, end;
};
struct Policy {
  double clearance = 0;
  double tolerance = 1.e-8;
  unsigned budget = 4096;
  void validate() const {
    if (!std::isfinite(clearance) || clearance < 0 || !std::isfinite(tolerance) || tolerance <= 0 ||
        !std::isfinite(clearance + tolerance) || !budget)
      throw std::invalid_argument("Invalid contact policy");
  }
};
struct Unresolved : std::runtime_error {
  using std::runtime_error::runtime_error;
};
} // namespace ib::collision
namespace ib::collision::detail {
using namespace geo;
constexpr auto corners = std::views::iota(0, 3);
inline Witness vertex(const Triangle& t, int i) {
  Witness w{t[i], {}};
  w.weights[i] = 1;
  return w;
}
inline Witness edge(const Triangle& t, int i, double s) {
  const int j = (i + 1) % 3;
  Witness w{t[i] + (t[j] - t[i]) * s, {}};
  w.weights[i] = 1 - s;
  w.weights[j] = s;
  return w;
}
inline Vector area(const Triangle& t) {
  return cross(t[1] - t[0], t[2] - t[0]);
}
inline std::optional<Witness> face(const Triangle& t, Vector p) {
  const auto u = t[1] - t[0], v = t[2] - t[0], r = p - t[0], n = cross(u, v);
  const auto d = dot(n, n);
  if (!d)
    return {};
  const double y = dot(cross(r, v), n) / d, z = dot(cross(u, r), n) / d, x = 1 - y - z;
  if (x < 0 || y < 0 || z < 0)
    return {};
  return Witness{t[0] + u * y + v * z, {x, y, z}};
}
struct Closest {
  double squared = std::numeric_limits<double>::infinity();
  Witness a{}, b{};
  void consider(Witness p, Witness q, bool swap = false) {
    const auto delta = p.point - q.point;
    const auto d = dot(delta, delta);
    if (d < squared) {
      squared = d;
      a = swap ? q : p;
      b = swap ? p : q;
    }
  }
  void project(const Triangle& p, const Triangle& q, bool swap) {
    const auto n = area(q);
    for (auto i : corners) {
      auto w = vertex(p, i);
      if (auto h = face(q, w.point))
        consider(w, *h, swap);
      for (auto j : corners) {
        const auto v = q[(j + 1) % 3] - q[j];
        const double len = dot(v, v);
        const double s = len ? std::clamp(dot(w.point - q[j], v) / len, 0., 1.) : 0.;
        consider(w, edge(q, j, s), swap);
      }
      // A piercing edge can hit the face interior without hitting any boundary edge.
      const auto d0 = dot(n, p[i] - q[0]), d1 = dot(n, p[(i + 1) % 3] - q[0]);
      if ((d0 < 0 && d1 > 0) || (d0 > 0 && d1 < 0)) {
        auto cut = edge(p, i, d0 / (d0 - d1));
        if (auto h = face(q, cut.point))
          consider(cut, *h, swap);
      }
    }
  }
  void edges(const Triangle& p, const Triangle& q) {
    for (auto i : corners)
      for (auto j : corners) {
        const auto u = p[(i + 1) % 3] - p[i], v = q[(j + 1) % 3] - q[j], r = q[j] - p[i];
        auto n = cross(u, v);
        const auto d = dot(n, n);
        if (!d)
          continue;
        auto s = dot(cross(r, v), n) / d, t = dot(cross(r, u), n) / d;
        if (s > 0 && s < 1 && t > 0 && t < 1)
          consider(edge(p, i, s), edge(q, j, t));
      }
  }
};
inline void validate(const Triangle& p) {
  if (!std::ranges::all_of(p, finite))
    throw std::invalid_argument("Non-finite collision triangle");
  auto n = norm(area(p));
  if (!std::isfinite(n) || !n)
    throw Unresolved("Collapsed collision triangle");
}
inline Distance sample(const Triangle& a, const Triangle& b, double clearance, Vector fallback = {}) {
  validate(a);
  validate(b);
  Closest c;
  c.project(a, b, false);
  c.project(b, a, true);
  c.edges(a, b);
  const auto d = std::sqrt(c.squared);
  if (!std::isfinite(d))
    throw Unresolved("Unrepresentable separation");
  if (fallback == Vector{})
    fallback = area(b) * (1 / norm(area(b)));
  return {c.a, c.b, d > 1.e-14 ? (c.a.point - c.b.point) * (1 / d) : fallback, d - clearance};
}
inline Distance sample(const Triangle& t, const Plane& p, double clearance) {
  validate(t);
  auto i = std::ranges::min(corners, {}, [&](int k) { return dot(p.normal, t[k]); });
  auto d = dot(t[i], p.normal) - p.offset;
  if (!std::isfinite(d))
    throw Unresolved("Unrepresentable plane separation");
  return {vertex(t, i), {t[i] - p.normal * d, {}}, p.normal, d - clearance};
}
// A fixed axis separates every interpolated pair if it separates all
// corner pairs at both ends. The closest direction need not stay fixed.
inline bool separated(const Triangle& a, const Triangle& b, Vector axis, double limit) {
  double low = dot(a[0] - b[0], axis), high = 0;
  for (auto i : corners) {
    low = std::min(low, dot(a[i] - b[0], axis));
    high = std::max(high, dot(b[i] - b[0], axis));
  }
  return low - high > limit;
}
struct Search {
  const Motion& a;
  const Motion& b;
  Policy policy;
  double speed;
  unsigned remaining;
  std::optional<std::pair<double, Distance>> visit(double lo, double hi, const Distance& left, unsigned depth) {
    if (left.gap <= 0)
      return std::pair{lo, left};
    if (!remaining || depth > 60)
      throw Unresolved("Continuous collision refinement limit");
    --remaining;
    const auto reach = speed * (hi - lo);
    // Relative corner speed bounds movement of every barycentric pair.
    if (left.gap > reach + policy.tolerance * .125)
      return {};
    if (reach <= policy.tolerance && left.gap <= policy.tolerance)
      return std::pair{lo, left};
    auto mid = (lo + hi) * .5;
    auto centre = sample(a.at(mid), b.at(mid), policy.clearance, left.normal);
    if (centre.gap > reach * .5 + policy.tolerance * .125)
      return {};
    auto clear = [&](double t) {
      return separated(a.at(t), b.at(t), centre.normal, policy.clearance + policy.tolerance * .125);
    };
    if (centre.gap > 0 && clear(lo) && clear(hi))
      return {};
    if (auto first = visit(lo, mid, left, depth + 1))
      return first;
    return visit(mid, hi, centre, depth + 1);
  }
};
} // namespace ib::collision::detail
export namespace ib::collision {
struct Capsule {
  Vector start, end;
  double radius;
};
inline double clearance(const Capsule& a, const Capsule& b) {
  for (auto& c : {a, b})
    if (!finite(c.start) || !finite(c.end) || !(c.radius > 0) || !std::isfinite(c.radius))
      throw std::invalid_argument("Invalid capsule");
  Triangle p{a.start, a.end, a.end}, q{b.start, b.end, b.end};
  detail::Closest nearest;
  nearest.project(p, q, false);
  nearest.project(q, p, true);
  nearest.edges(p, q);
  if (!std::isfinite(nearest.squared))
    throw Unresolved("Invalid axis separation");
  return std::sqrt(nearest.squared) - a.radius - b.radius;
}
// The segment has one nonzero edge in each direction. The feature search
// already handles zero-length edges and skips faces of zero area.
inline Distance distance(const Triangle& a, const Capsule& b) {
  detail::validate(a);
  if (!finite(b.start) || !finite(b.end) || !(b.radius > 0) || !std::isfinite(b.radius))
    throw std::invalid_argument("Invalid capsule");
  Triangle axis{b.start, b.end, b.end};
  detail::Closest c;
  c.project(a, axis, false);
  c.project(axis, a, true);
  c.edges(a, axis);
  auto len = std::sqrt(c.squared);
  if (!std::isfinite(len))
    throw Unresolved("Invalid capsule distance");
  auto n = detail::area(a);
  auto normal = len > 1.e-14 ? (c.a.point - c.b.point) * (1 / len) : n * (1 / norm(n));
  c.b.weights[1] += c.b.weights[2];
  c.b.weights[2] = 0;
  c.b.point = c.b.point + normal * b.radius;
  return {c.a, c.b, normal, len - b.radius};
}
inline Distance distance(const Triangle& a, const Triangle& b, double clearance = 0) {
  Policy{clearance}.validate();
  return detail::sample(a, b, clearance);
}
inline Distance distance(const Triangle& a, const Plane& b, double clearance = 0) {
  Policy{clearance}.validate();
  b.validate();
  return detail::sample(a, b, clearance);
}
inline std::optional<Impact> sweep(const Motion& a, const Plane& b, Policy policy = {}) {
  policy.validate();
  auto first = distance(a.start, b, policy.clearance), end = distance(a.end, b, policy.clearance);
  if (first.gap <= 0)
    return Impact{0, first, end};
  if (end.gap > 0)
    return {};
  double time = 1;
  for (auto i : detail::corners) {
    const auto f = [&](Vector x) { return dot(x, b.normal) - b.offset - policy.clearance; };
    const auto start = f(a.start[i]), finish = f(a.end[i]);
    if (finish <= 0)
      time = std::min(time, start / (start - finish));
  }
  return Impact{time, detail::sample(a.at(time), b, policy.clearance), end};
}
inline std::optional<Impact> sweep(const Motion& a, const Motion& b, Policy policy = {}) {
  policy.validate();
  const auto start = distance(a.start, b.start, policy.clearance);
  const auto end = detail::sample(a.end, b.end, policy.clearance, start.normal);
  double speed = 0;
  for (auto i : detail::corners)
    for (auto j : detail::corners)
      speed = std::max(speed, norm((a.end[i] - a.start[i]) - (b.end[j] - b.start[j])));
  if (!std::isfinite(speed))
    throw Unresolved("Unrepresentable relative motion");
  if (speed == 0) {
    if (start.gap <= policy.tolerance)
      return Impact{0, start, end};
    return {};
  }
  detail::Search search{a, b, policy, speed, policy.budget};
  if (auto result = search.visit(0, 1, start, 0))
    return Impact{result->first, result->second, end};
  return {};
}
} // namespace ib::collision
