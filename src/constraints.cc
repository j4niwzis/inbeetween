// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.constraints;
import std;
export import inbetween.exchange;

export namespace ib::constraints {
using geo::Vector;
struct Id {
  std::uint64_t value;
  auto operator<=>(const Id&) const = default;
};
struct Metres {
  double value;
  bool operator==(const Metres&) const = default;
};
struct Radians {
  double value;
  bool operator==(const Radians&) const = default;
};
struct Interval {
  SceneTime begin, end;
  bool operator==(const Interval&) const = default;
  bool contains(SceneTime t) const { return begin <= t && t < end; }
  void validate() const {
    if (!(begin < end))
      throw std::invalid_argument("Empty constraint interval");
  }
};
struct SplitAt : std::domain_error {
  SceneTime time;
  explicit SplitAt(SceneTime t) : std::domain_error("Step straddles a constraint boundary"), time(t) {}
};
struct Bone {
  Id id;
  Metres length;
};
struct Limits {
  Id id;
  Radians min, max;
};
struct Chain {
  Bone upper, lower;
  Limits bend;
  Metres length_tolerance{1.e-9};
  Radians angle_tolerance{1.e-8};
};
enum class Tier { required, unilateral, reach, comfort, artistic };
struct Plant {
  static constexpr Tier tier = Tier::required;
  Vector tip;
};
struct Support {
  static constexpr Tier tier = Tier::unilateral;
  collision::Plane plane;
  double friction;
};
template <Tier Priority> struct Goal {
  static constexpr Tier tier = Priority;
  Vector target;
  double weight;
  Metres scale;
};
using Reach = Goal<Tier::reach>;
using Comfort = Goal<Tier::comfort>;
using Silhouette = Goal<Tier::artistic>;
struct Row {
  Id id;
  Interval window;
  std::variant<Plant, Support, Reach, Comfort, Silhouette> rule;
  Tier tier() const {
    return std::visit([](const auto& x) { return x.tier; }, rule);
  }
};
struct Request {
  Vector root, free_tip, pole;
};
struct Pose {
  Vector root, joint, tip;
  Radians bend;
  bool operator==(const Pose&) const = default;
};
template <class Unit> struct Error {
  Unit magnitude, scale;
  double normalized() const { return magnitude.value / scale.value; }
  bool operator==(const Error&) const = default;
};
enum class Status { met, relaxed, violated };
struct Residual {
  Id id;
  Tier tier;
  std::variant<Error<Metres>, Error<Radians>> error;
  Status status;
  bool operator==(const Residual&) const = default;
};
struct Report {
  Interval interval;
  std::vector<Residual> rows;
  bool operator==(const Report&) const = default;
  bool feasible() const {
    return std::ranges::none_of(rows, [](const auto& row) { return row.status == Status::violated; });
  }
};
struct Solution {
  Pose pose;
  Report report;
  bool operator==(const Solution&) const = default;
};
struct Conflict : std::runtime_error {
  Report report;
  Pose witness;
  static std::string describe(const Report& report) {
    auto start = report.interval.begin.seconds, end = report.interval.end.seconds;
    auto text = std::format("Infeasible interval [{}/{}, {}/{}) s", start.numerator(), start.denominator(),
                            end.numerator(), end.denominator());
    for (const auto& row : report.rows)
      if (row.status == Status::violated)
        std::visit(
            [&]<class U>(Error<U> error) {
              text += std::format(", constraint {} missed by {:.9g} {}", row.id.value, error.magnitude.value,
                                  std::same_as<U, Metres> ? "m" : "rad");
            },
            row.error);
    return text;
  }
  Conflict(Report r, Pose p) : std::runtime_error(describe(r)), report(std::move(r)), witness(p) {}
};
} // namespace ib::constraints
namespace ib::constraints::detail {
inline bool positive(double x) {
  return std::isfinite(x) && x > 0;
}
inline Vector direction(Vector v, Vector fallback) {
  auto length = norm(v);
  if (!std::isfinite(length))
    throw std::overflow_error("Invalid direction");
  return length > 0 ? v * (1 / length) : fallback;
}
inline Vector tangent(Vector v, Vector axis) {
  return cross(axis, cross(v, axis));
}
inline Vector perpendicular(Vector axis) {
  return direction(cross(axis, std::abs(axis.x) < .75 ? Vector{1, 0, 0} : Vector{0, 1, 0}), {});
}
inline double radius(double outer, double along) {
  return std::sqrt(std::max(0., (outer - along) * (outer + along)));
}
struct Shell {
  double inner, outer;
  // Project first onto the spherical shell. If the result violates the
  // half-space, the nearest feasible point lies on its planar annulus.
  Vector nearest(Vector target, Vector root, const Support* floor) const {
    const auto v = target - root;
    const auto d = norm(v);
    const auto axis = direction(v, floor ? floor->plane.normal : Vector{1, 0, 0});
    auto point = d >= inner && d <= outer ? target : root + axis * std::clamp(d, inner, outer);
    if (!floor)
      return point;
    const auto& plane = floor->plane;
    const auto n = plane.normal;
    if (dot(point, n) >= plane.offset)
      return point;
    const auto h = plane.offset - dot(root, n);
    if (h >= outer)
      return root + n * outer;
    auto lateral = tangent(v, n);
    const auto r = std::clamp(norm(lateral), radius(inner, h), radius(outer, h));
    return root + n * h + direction(lateral, perpendicular(n)) * r;
  }
};
// Rescale weights by their largest logarithm. Even a very large artistic
// weight must stay local to its tier and must not overflow the centroid.
struct Mean {
  double largest{}, total{};
  Vector centre{};
  void add(Vector p, double log_weight) {
    if (!total || log_weight > largest) {
      total *= std::exp(total ? largest - log_weight : 0.);
      largest = log_weight;
    }
    const double w = std::exp(log_weight - largest);
    total += w;
    centre = centre + (p - centre) * (w / total);
  }
  Vector value(Vector fallback) const { return total ? centre : fallback; }
};
struct Selection {
  const Plant* anchor{};
  const Support* floor{};
  Mean reach, comfort, art;
  void add(const Plant& p) { anchor = &p; }
  void add(const Support& s) { floor = &s; }
  template <Tier T> void add(const Goal<T>& goal) {
    auto& mean = T == Tier::reach ? reach : (T == Tier::comfort ? comfort : art);
    mean.add(goal.target, std::log(goal.weight) - 2 * std::log(goal.scale.value));
  }
  Vector preferred(Vector centre, Vector axis, Vector pole) const {
    // At a folded equal-length chain the joint locus is a sphere.
    auto project = [&](Vector x) { return axis == Vector{} ? x : tangent(x, axis); };
    auto pick = [&](const Mean& m) {
      const auto offset = m.centre - centre;
      const auto v = project(offset);
      return m.total && norm(v) > 32 * std::numeric_limits<double>::epsilon() * norm(offset) ? v : Vector{};
    };
    auto v = pick(comfort);
    if (v == Vector{})
      v = pick(art);
    if (v == Vector{})
      v = project(pole);
    return direction(v, axis == Vector{} ? Vector{1, 0, 0} : perpendicular(axis));
  }
};
inline Pose solve(const Chain& chain, Request request, const Selection& targets) {
  const auto a = chain.upper.length.value, b = chain.lower.length.value;
  auto extent = [&](Radians angle) {
    if (angle.value == 0)
      return a + b;
    if (angle.value == std::numbers::pi)
      return std::abs(a - b);
    return std::hypot(a - b, 2 * std::sqrt(a * b) * std::cos(angle.value * .5));
  };
  Shell shell{extent(chain.bend.max), extent(chain.bend.min)};
  const auto root = request.root;
  const auto desired = targets.anchor ? targets.anchor->tip : targets.reach.value(request.free_tip);
  const auto tip = shell.nearest(desired, root, targets.floor);
  auto axis = direction(tip - root, {});
  // Reconstruct from the admissible radius. Rounding a translated tip
  // inward by one ulp must not open a fully locked straight elbow.
  const double d = std::clamp(norm(tip - root), shell.inner, shell.outer);
  const double along = d ? std::clamp(.5 * (d + (a - b) * (a + b) / d), -a, a) : 0;
  auto centre = root + axis * along;
  auto height = radius(a, along);
  if (d > 0 && (d == shell.inner || d == shell.outer)) {
    const auto angle = d == shell.outer ? chain.bend.min.value : chain.bend.max.value;
    height = angle == std::numbers::pi ? 0 : a * b * std::sin(angle) / d;
  }
  auto joint = centre + targets.preferred(centre, axis, request.pole) * height;
  auto u = joint - root, v = tip - joint;
  return {root, joint, tip, {std::atan2(norm(cross(u, v)), dot(u, v))}};
}
inline void validate(const Plant& p) {
  if (!finite(p.tip))
    throw std::invalid_argument("Invalid planted point");
}
inline void validate(const Support& s) {
  s.plane.validate();
  if (!std::isfinite(s.friction) || s.friction < 0)
    throw std::invalid_argument("Invalid friction");
}
template <Tier T> void validate(const Goal<T>& g) {
  if (!finite(g.target) || !positive(g.scale.value) || !positive(g.weight))
    throw std::invalid_argument("Invalid soft constraint");
}
template <class U> void record(Report& out, Id id, Tier tier, U error, U scale) {
  Error<U> value{error, scale};
  if (!std::isfinite(value.normalized()))
    throw std::overflow_error("Non-finite residual");
  const auto status =
      value.normalized() <= 1 ? Status::met : (tier <= Tier::unilateral ? Status::violated : Status::relaxed);
  out.rows.push_back({id, tier, value, status});
}
inline void measure(Report& out, const Chain& chain, const Pose& p) {
  auto length = [&](Bone bone, Vector delta) {
    record(out, bone.id, Tier::required, Metres{std::abs(norm(delta) - bone.length.value)}, chain.length_tolerance);
  };
  length(chain.upper, p.joint - p.root);
  length(chain.lower, p.tip - p.joint);
  const auto bend = std::clamp(p.bend.value, chain.bend.min.value, chain.bend.max.value);
  record(out, chain.bend.id, Tier::required, Radians{std::abs(p.bend.value - bend)}, chain.angle_tolerance);
}
} // namespace ib::constraints::detail
export namespace ib::constraints {
class Program {
  Chain chain_;
  std::vector<Row> rows_;
  std::vector<SceneTime> cuts_;

  detail::Selection select(Interval interval) const {
    interval.validate();
    const auto cut = std::ranges::upper_bound(cuts_, interval.begin);
    if (cut != cuts_.end() && *cut < interval.end)
      throw SplitAt(*cut);
    detail::Selection targets;
    for (const auto& row : rows_)
      if (row.window.contains(interval.begin))
        std::visit([&](const auto& value) { targets.add(value); }, row.rule);
    return targets;
  }

 public:
  Program(Chain chain, std::vector<Row> rows) : chain_(chain), rows_(std::move(rows)) {
    if (!detail::positive(chain.upper.length.value) || !detail::positive(chain.lower.length.value) ||
        !std::isfinite(chain.upper.length.value + chain.lower.length.value) ||
        !detail::positive(chain.length_tolerance.value) || !detail::positive(chain.angle_tolerance.value) ||
        !(0 <= chain.bend.min.value && chain.bend.min.value <= chain.bend.max.value &&
          chain.bend.max.value <= std::numbers::pi))
      throw std::invalid_argument("Invalid chain limits or units");
    std::set<Id> ids;
    auto insert = [&](Id id) {
      if (!ids.insert(id).second)
        throw std::invalid_argument(std::format("Duplicate constraint {}", id.value));
    };
    insert(chain.upper.id);
    insert(chain.lower.id);
    insert(chain.bend.id);
    // Canonical reduction order is independent of scene declaration order.
    std::ranges::sort(rows_, {}, [](const Row& x) { return std::pair{x.tier(), x.id}; });
    std::array<std::vector<Interval>, 2> exclusive;
    for (const auto& row : rows_) {
      insert(row.id);
      row.window.validate();
      cuts_.push_back(row.window.begin);
      cuts_.push_back(row.window.end);
      std::visit([](const auto& x) { detail::validate(x); }, row.rule);
      if (row.tier() <= Tier::unilateral)
        exclusive[std::size_t(row.tier())].push_back(row.window);
    }
    for (auto& windows : exclusive) {
      std::ranges::sort(windows, {}, &Interval::begin);
      for (auto [a, b] : windows | std::views::pairwise)
        if (a.end > b.begin)
          throw std::invalid_argument("Overlapping anchors or support planes");
    }
    std::ranges::sort(cuts_);
    cuts_.erase(std::ranges::unique(cuts_).begin(), cuts_.end());
  }
  exchange::Constraint contact(Interval interval, const collision::Motion& target) const {
    auto floor = select(interval).floor;
    if (!floor)
      return exchange::Inactive{};
    return exchange::touching(collision::sweep(target, floor->plane), floor->friction);
  }
  Solution solve(Interval interval, Request request) const {
    if (!finite(request.root) || !finite(request.free_tip) || !finite(request.pole))
      throw std::invalid_argument("Invalid pose input");
    auto pose = detail::solve(chain_, request, select(interval));
    Report report{interval, {}};
    detail::measure(report, chain_, pose);
    for (const auto& row : rows_)
      if (row.window.contains(interval.begin)) {
        auto measure = [&]<class T>(const T& spec) {
          auto add = [&](double error, Metres scale) { detail::record(report, row.id, T::tier, Metres{error}, scale); };
          if constexpr (std::same_as<T, Plant>)
            add(norm(pose.tip - spec.tip), chain_.length_tolerance);
          else if constexpr (std::same_as<T, Support>)
            add(std::max(0., spec.plane.offset - dot(spec.plane.normal, pose.tip)), chain_.length_tolerance);
          else
            add(norm((T::tier == Tier::reach ? pose.tip : pose.joint) - spec.target), spec.scale);
        };
        std::visit(measure, row.rule);
      }
    if (!report.feasible())
      throw Conflict(std::move(report), pose);
    return {pose, std::move(report)};
  }
};
} // namespace ib::constraints
