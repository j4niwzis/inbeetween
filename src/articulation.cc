// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.articulation;
import std;
export import inbetween.atlas;
import inbetween.constraints;

export namespace ib::rig {
using geo::Vector;
using Angle = constraints::Radians;
struct Body {
  std::size_t index;
  bool operator==(const Body&) const = default;
};
struct Control {
  std::size_t index;
  bool operator==(const Control&) const = default;
};
inline constexpr Body root{0};
inline constexpr Vector x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};

struct Rigid {
  Vector origin{}, i = x, j = y, k = z;
  Vector rotate(Vector a) const { return i * a.x + j * a.y + k * a.z; }
  Vector apply(Vector a) const { return origin + rotate(a); }
  Rigid inverse() const {
    Rigid t{{}, {i.x, j.x, k.x}, {i.y, j.y, k.y}, {i.z, j.z, k.z}};
    t.origin = t.rotate(origin) * -1;
    return t;
  }
  Rigid operator*(const Rigid& b) const { return {apply(b.origin), rotate(b.i), rotate(b.j), rotate(b.k)}; }
  void validate() const {
    if (geo::Frame(origin, i, j, k, 1).reflected())
      throw std::invalid_argument("Reflected joint frame");
  }
};
inline Rigid turn(Vector axis, Angle angle) {
  if (!std::isfinite(angle.value) || !geo::finite(axis) || std::abs(geo::norm(axis) - 1) > 1.e-10)
    throw std::invalid_argument("Invalid rotation");
  auto c = std::cos(angle.value), s = std::sin(angle.value);
  auto rotate = [&](Vector v) { return v * c + geo::cross(axis, v) * s + axis * (geo::dot(axis, v) * (1 - c)); };
  return {{}, rotate(x), rotate(y), rotate(z)};
}
struct Knot {
  double q, value, slope;
};
struct Derivatives {
  double first, second;
};
class Curve {
  std::variant<std::vector<double>, std::vector<Knot>> data_;

 public:
  explicit Curve(std::vector<double> coefficients) : data_(std::move(coefficients)) {
    auto& p = std::get<0>(data_);
    if (p.empty() || !std::ranges::all_of(p, [](double c) { return std::isfinite(c); }))
      throw std::invalid_argument("Invalid polynomial");
  }
  explicit Curve(std::vector<Knot> knots) : data_(std::move(knots)) {
    auto& samples = std::get<1>(data_);
    if (samples.size() < 2)
      throw std::invalid_argument("Short joint curve");
    double prior = -std::numeric_limits<double>::infinity();
    for (auto a : samples) {
      if (!std::isfinite(a.q) || !std::isfinite(a.value) || !std::isfinite(a.slope) || a.q <= prior)
        throw std::invalid_argument("Invalid joint knot");
      prior = a.q;
    }
  }
  double operator()(Angle angle) const {
    double q = angle.value;
    if (!std::isfinite(q))
      throw std::invalid_argument("Invalid coordinate");
    if (auto p = std::get_if<0>(&data_)) {
      double sum = 0;
      for (double c : *p)
        sum = sum * q + c;
      return sum;
    }
    const auto& samples = std::get<1>(data_);
    if (q < samples.front().q || q > samples.back().q)
      throw std::out_of_range("Joint curve domain");
    if (q == samples.front().q)
      return samples.front().value;
    auto b = std::ranges::lower_bound(samples, q, {}, &Knot::q);
    auto a = b - 1;
    double h = b->q - a->q, u = (q - a->q) / h, v = 1 - u;
    return v * v * ((1 + 2 * u) * a->value + h * u * a->slope) + u * u * ((1 + 2 * v) * b->value - h * v * b->slope);
  }
  // At an interior knot use the incoming segment. Endpoints use the adjacent segment.
  Derivatives derivatives(Angle angle) const {
    double q = angle.value;
    if (!std::isfinite(q))
      throw std::invalid_argument("Invalid coordinate");
    if (auto p = std::get_if<0>(&data_)) {
      double value = 0, first = 0, second = 0;
      for (double c : *p) {
        second = second * q + 2 * first;
        first = first * q + value;
        value = value * q + c;
      }
      return {first, second};
    }
    const auto& samples = std::get<1>(data_);
    if (q < samples.front().q || q > samples.back().q)
      throw std::out_of_range("Joint curve domain");
    auto b = std::ranges::lower_bound(samples, q, {}, &Knot::q);
    if (b == samples.begin())
      ++b;
    auto a = b - 1;
    double h = b->q - a->q, u = (q - a->q) / h;
    double secant = (b->value - a->value) / h;
    double quadratic = 3 * secant - 2 * a->slope - b->slope, cubic = a->slope + b->slope - 2 * secant;
    return {a->slope + u * (2 * quadratic + 3 * cubic * u), (2 * quadratic + 6 * cubic * u) / h};
  }
};
struct Range {
  Angle low, high;
  void validate() const {
    if (!std::isfinite(low.value) || !std::isfinite(high.value) || low.value > high.value)
      throw std::invalid_argument("Empty or invalid joint limits");
  }
};
struct Conditional {
  Control driver;
  Curve lower, upper;
};
struct Dof {
  Range limits;
  Angle rest{};
  bool locked = false;
  std::optional<Conditional> conditional{};
};
struct Axis {
  Control control;
  Vector direction;
  Curve law{std::vector<double>{1, 0}};
};
struct Joint {
  Rigid parent{}, child{};
  std::vector<Axis> rotations{}, translations{};
};
using Pose = std::vector<Angle>;
struct Landmark {
  Body body;
  Vector local;
};
struct PathSample {
  Vector position, first, second;
};
struct Frames {
  std::vector<Rigid> world;
  const Rigid& operator[](Body b) const { return world.at(b.index); }
  Vector at(Landmark p) const { return (*this)[p.body].apply(p.local); }
};
class Hierarchy {
  struct Link {
    Body parent;
    Joint joint;
  };
  std::vector<Dof> controls_;
  std::vector<Link> links_;
  Range bounds(std::size_t index, const Pose& q) const {
    const auto& d = controls_[index];
    Range r = d.limits;
    if (auto& rule = d.conditional) {
      auto driver = q.at(rule->driver.index);
      Range window{{rule->lower(driver)}, {rule->upper(driver)}};
      window.validate();
      r.low.value = std::max(r.low.value, window.low.value);
      r.high.value = std::min(r.high.value, window.high.value);
      r.validate();
    }
    if (d.locked) {
      if (d.rest.value < r.low.value || d.rest.value > r.high.value)
        throw std::out_of_range("Locked joint conflict");
      return {d.rest, d.rest};
    }
    return r;
  }

 public:
  Control control(Dof d) {
    d.limits.validate();
    if (!std::isfinite(d.rest.value) || d.rest.value < d.limits.low.value || d.rest.value > d.limits.high.value ||
        (d.conditional && d.conditional->driver.index >= controls_.size()))
      throw std::invalid_argument("Invalid rest coordinate or forward driver");
    controls_.push_back(std::move(d));
    return {controls_.size() - 1};
  }
  Body attach(Body parent, Joint joint) {
    if (parent.index > links_.size())
      throw std::invalid_argument("Unknown parent");
    joint.parent.validate();
    joint.child.validate();
    for (const auto* group : {&joint.rotations, &joint.translations})
      for (auto& axis : *group) {
        if (axis.control.index >= controls_.size() || !geo::finite(axis.direction) ||
            std::abs(geo::norm(axis.direction) - 1) > 1.e-10)
          throw std::invalid_argument("Invalid joint axis");
        auto r = controls_[axis.control.index].limits;
        // A shared driver must respect *every* dependent curve's support.
        for (auto endpoint : {r.low, r.high})
          if (!std::isfinite(axis.law(endpoint)))
            throw std::invalid_argument("Non-finite joint endpoint");
      }
    links_.push_back({parent, std::move(joint)});
    return {links_.size()};
  }
  Pose rest() const {
    Pose p;
    for (auto& c : controls_)
      p.push_back(c.rest);
    validate(p);
    return p;
  }
  void validate(const Pose& q) const {
    if (q.size() != controls_.size())
      throw std::invalid_argument("Wrong coordinate count");
    for (std::size_t i = 0; i < q.size(); ++i) {
      auto r = bounds(i, q);
      if (!std::isfinite(q[i].value) || q[i].value < r.low.value || q[i].value > r.high.value)
        throw std::out_of_range(std::format("Joint coordinate {} outside limits", i));
    }
  }
  void project(Pose& q) const {
    if (q.size() != controls_.size())
      throw std::invalid_argument("Wrong coordinate count");
    for (std::size_t i = 0; i < q.size(); ++i) {
      auto r = bounds(i, q);
      if (!std::isfinite(q[i].value))
        throw std::invalid_argument("Invalid angle");
      q[i].value = std::clamp(q[i].value, r.low.value, r.high.value);
    }
  }
  Range limits(Control c, const Pose& q) const {
    validate(q);
    if (c.index >= controls_.size())
      throw std::out_of_range("Unknown control");
    return bounds(c.index, q);
  }
  // Differentiate the local point up its parent chain. Other controls and the root stay fixed.
  PathSample sample(Landmark point, Control active, const Pose& q) const {
    limits(active, q);
    if (!geo::finite(point.local))
      throw std::invalid_argument("Invalid landmark");
    PathSample p{point.local, {}, {}};
    auto transform = [&](const Rigid& frame) {
      p = {frame.apply(p.position), frame.rotate(p.first), frame.rotate(p.second)};
    };
    for (auto body = point.body; body != root;) {
      const auto& [parent, joint] = links_.at(body.index - 1);
      transform(joint.child.inverse());
      for (const auto& a : joint.rotations | std::views::reverse) {
        auto angle = q[a.control.index];
        transform(turn(a.direction, {a.law(angle)}));
        if (a.control != active)
          continue;
        auto [speed, accel] = a.law.derivatives(angle);
        auto tangent = geo::cross(a.direction, p.position);
        p.second = p.second + geo::cross(a.direction, p.first) * (2 * speed) + tangent * accel +
                   geo::cross(a.direction, tangent) * (speed * speed);
        p.first = p.first + tangent * speed;
      }
      for (const auto& a : joint.translations) {
        auto angle = q[a.control.index];
        p.position = p.position + a.direction * a.law(angle);
        if (a.control != active)
          continue;
        auto [speed, accel] = a.law.derivatives(angle);
        p.first = p.first + a.direction * speed;
        p.second = p.second + a.direction * accel;
      }
      transform(joint.parent);
      body = parent;
    }
    if (!geo::finite(p.position) || !geo::finite(p.first) || !geo::finite(p.second))
      throw std::domain_error("Non-finite path derivative");
    return p;
  }
  Frames forward(const Pose& q, Rigid base = {}) const {
    validate(q);
    base.validate();
    Frames result;
    result.world.reserve(links_.size() + 1);
    result.world.push_back(base);
    for (const auto& [parent, joint] : links_) {
      Rigid delta;
      for (const auto& a : joint.rotations)
        delta = delta * turn(a.direction, {a.law(q[a.control.index])});
      for (const auto& a : joint.translations)
        delta.origin = delta.origin + a.direction * a.law(q[a.control.index]);
      auto body = result[parent] * joint.parent * delta * joint.child.inverse();
      body.validate();
      result.world.push_back(body);
    }
    return result;
  }
};

enum class Support { planted, rolling, free };
struct Sole {
  Vector heel, ball;
};
inline Rigid foot(Sole sole, Rigid flat, Support mode, Angle lift, Rigid free_pose = {}) {
  if (mode == Support::free) {
    free_pose.validate();
    return free_pose;
  }
  flat.validate();
  auto span = sole.ball - sole.heel;
  if (!geo::finite(span) || span.x <= 0 || std::abs(span.y) > 1.e-10 || !std::isfinite(lift.value) || lift.value < 0 ||
      lift.value > std::numbers::pi / 2 || (mode == Support::planted && lift.value != 0))
    throw std::invalid_argument("Invalid foot roll");
  return flat * Rigid{sole.ball} * turn(z, {-lift.value}) * Rigid{sole.ball * -1};
}
struct Solution {
  Pose pose;
  double residual;
  bool reached;
};
// Projected damped least squares for one point. Solve in target space, irrespective of chain length.
inline Solution solve(const Hierarchy& rig, Pose q, Landmark tip, Vector target, Rigid base = {},
                      double tolerance = 1.e-7, std::vector<Control> active = {}) {
  if (!geo::finite(target) || !geo::finite(tip.local) || !std::isfinite(tolerance) || tolerance <= 0)
    throw std::invalid_argument("Invalid IK request");
  if (active.empty()) {
    for (std::size_t i = 0; i < q.size(); ++i)
      active.push_back({i});
  }
  std::vector<bool> movable(q.size());
  for (auto id : active) {
    if (id.index >= q.size() || movable[id.index])
      throw std::invalid_argument("Invalid IK control set");
    movable[id.index] = true;
  }
  auto admissible = [&](Pose& candidate) {
    rig.project(candidate);
    for (std::size_t i = 0; i < q.size(); ++i)
      if (!movable[i] && candidate[i] != q[i])
        return false;
    return true;
  };
  auto point = [&](const Pose& p) { return rig.forward(p, base).at(tip); };
  auto error = target - point(q);
  double damping = 1.e-5;
  for (int iteration = 0; iteration < 96 && geo::norm(error) > tolerance; ++iteration) {
    std::vector<Vector> jacobian;
    Vector a = x * damping, b = y * damping, c = z * damping;
    for (auto [i] : active) {
      auto plus = q, minus = q;
      plus[i].value += 1.e-6;
      minus[i].value -= 1.e-6;
      if (!admissible(plus))
        plus = q;
      if (!admissible(minus))
        minus = q;
      double width = plus[i].value - minus[i].value;
      Vector d = width > 0 ? (point(plus) - point(minus)) * (1 / width) : Vector{};
      jacobian.push_back(d);
      a = a + d * d.x;
      b = b + d * d.y;
      c = c + d * d.z;
    }
    auto bc = geo::cross(b, c);
    auto det = geo::dot(a, bc);
    if (!(det > 0))
      throw std::runtime_error("Singular damped solve");
    Vector step = (bc * error.x + geo::cross(c, a) * error.y + geo::cross(a, b) * error.z) * (1 / det);
    bool improved = false;
    for (double gain = 1; gain >= 1. / 128; gain *= .5) {
      auto next = q;
      for (std::size_t i = 0; i < active.size(); ++i)
        next[active[i].index].value += gain * std::clamp(geo::dot(step, jacobian[i]), -.25, .25);
      if (!admissible(next))
        continue;
      auto candidate = target - point(next);
      if (geo::norm(candidate) < geo::norm(error)) {
        error = candidate;
        q = std::move(next);
        improved = true;
        break;
      }
    }
    if (improved)
      damping = std::max(1.e-7, damping * .5);
    else if ((damping *= 10) > 1)
      break;
  }
  return {std::move(q), geo::norm(error), geo::norm(error) <= tolerance};
}
} // namespace ib::rig
