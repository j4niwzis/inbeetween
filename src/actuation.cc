// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.actuation;
import std;
export import inbetween.tissue;

export namespace ib::actuation {
using geo::Vector;
struct Moment {
  double nm{};
};
struct Force {
  Vector newtons;
  rig::Landmark point;
};
// Single free knee with a fixed femur. Only the routed tendon load crosses this interface.
inline Force tendon_load(const tissue::Report& report, const rig::Frames& pose, const rig::Limb& side) {
  return {pose[side.femur].rotate(report.tendon_on_tibia), {side.tibia, tissue::Patch::tibial_anchor()}};
}
struct Mass {
  double kg;
  rig::Landmark center;
};
struct Lever {
  double metres;
};
struct Path {
  std::vector<rig::Landmark> points;
};
struct Bounds {
  double low = 0, high = 1;
};
struct Muscle {
  std::variant<Lever, Path> route;
  double maximum_newtons;
  Bounds limits{};
  double weight = 1;
};
struct Joint {
  rig::Control control;
  double rotor_inertia;
  std::vector<Mass> masses;
  std::vector<Muscle> muscles;
  Vector gravity{0, -9.81, 0};
  rig::Angle neutral{};
  double stiffness{}, damping{};
};
struct State {
  rig::Angle angle;
  double speed;
};
struct Target {
  State state;
  double acceleration;
};
struct Balance {
  double inertia{}, bias{};
  Moment gravity, external, spring, damper;
  Moment passive() const { return {spring.nm + damper.nm}; }
  Moment required(double acceleration) const {
    return {inertia * acceleration + bias - gravity.nm - external.nm - passive().nm};
  }
  double acceleration(Moment effort) const { return (effort.nm - required(0).nm) / inertia; }
};
struct Channel {
  double arm, maximum_newtons;
  Bounds limits;
  double weight;
  double gain() const { return arm * maximum_newtons; }
};
struct Sample {
  Balance balance;
  std::vector<Channel> channels;
};
inline double arm(const rig::Hierarchy& h, const rig::Pose& pose, rig::Control control, const Path& path) {
  if (path.points.size() < 2)
    throw std::invalid_argument("Short muscle path");
  auto a = h.sample(path.points.front(), control, pose);
  double result = 0;
  for (auto p : path.points | std::views::drop(1)) {
    auto b = h.sample(p, control, pose);
    auto line = b.position - a.position;
    auto length = geo::norm(line);
    if (!(length > 1.e-10))
      throw std::invalid_argument("Collapsed muscle path");
    result -= geo::dot(line, b.first - a.first) / length;
    a = b;
  }
  return result;
}
inline void validate(const Channel& c, double value);
inline Sample sample(const rig::Hierarchy& h, const rig::Pose& pose, const Joint& model, double speed,
                     const std::vector<Force>& loads = {}) {
  auto domain = h.limits(model.control, pose);
  if (domain.low == domain.high && speed != 0)
    throw std::invalid_argument("Locked coordinate has velocity");
  if (!std::isfinite(speed) || !geo::finite(model.gravity) || !std::isfinite(model.neutral.value))
    throw std::invalid_argument("Invalid joint state");
  for (double value : {model.rotor_inertia, model.stiffness, model.damping})
    if (!std::isfinite(value) || value < 0)
      throw std::invalid_argument("Invalid joint properties");
  Sample result{};
  auto& terms = result.balance;
  terms.inertia = model.rotor_inertia;
  terms.spring.nm = -model.stiffness * (pose[model.control.index].value - model.neutral.value);
  terms.damper.nm = -model.damping * speed;
  for (auto mass : model.masses) {
    if (!(mass.kg > 0) || !std::isfinite(mass.kg))
      throw std::invalid_argument("Invalid point mass");
    auto p = h.sample(mass.center, model.control, pose);
    terms.inertia += mass.kg * geo::dot(p.first, p.first);
    terms.bias += mass.kg * geo::dot(p.first, p.second) * speed * speed;
    terms.gravity.nm += mass.kg * geo::dot(p.first, model.gravity);
  }
  for (auto load : loads) {
    auto p = h.sample(load.point, model.control, pose);
    terms.external.nm += geo::dot(p.first, load.newtons);
  }
  if (!(terms.inertia > 0) || !std::isfinite(terms.inertia) || !std::isfinite(terms.required(0).nm))
    throw std::invalid_argument("Invalid balance");
  for (const auto& m : model.muscles) {
    auto distance = std::visit(
        [&](const auto& route) {
          if constexpr (std::same_as<std::remove_cvref_t<decltype(route)>, Lever>)
            return route.metres;
          else
            return arm(h, pose, model.control, route);
        },
        m.route);
    result.channels.push_back({distance, m.maximum_newtons, m.limits, m.weight});
    validate(result.channels.back(), m.limits.low);
  }
  return result;
}
struct Estimate {
  double activation, newtons;
  Moment contribution;
  Bounds compatible;
};
struct Recruitment {
  Moment requested, minimum, maximum, produced, residual;
  std::vector<Estimate> estimates;
  double objective{};
  bool feasible{}, ambiguous{};
};
using Activations = std::vector<double>;
inline void validate(const Channel& c, double value) {
  if (!(0 <= c.limits.low && c.limits.low <= value && value <= c.limits.high && c.limits.high <= 1) ||
      !(c.weight > 0 && c.maximum_newtons > 0) || !std::isfinite(c.weight) || !std::isfinite(c.gain()))
    throw std::invalid_argument("Invalid muscle bounds, drive or capacity");
}
inline Moment torque(const std::vector<Channel>& channels, const Activations& input) {
  if (input.size() != channels.size())
    throw std::invalid_argument("Wrong activation count");
  Moment total;
  for (auto [c, value] : std::views::zip(channels, input)) {
    validate(c, value);
    total.nm += value * c.gain();
  }
  if (!std::isfinite(total.nm))
    throw std::overflow_error("Non-finite moment");
  return total;
}
// First minimize unserved moment, then minimize weighted deviation from the authored drive.
inline Recruitment recruit(const std::vector<Channel>& channels, Moment requested, const Activations& preferred) {
  if (!std::isfinite(requested.nm))
    throw std::invalid_argument("Invalid desired moment");
  auto baseline = torque(channels, preferred);
  Recruitment out{};
  out.requested = requested;
  double extent = 0;
  for (const auto& c : channels) {
    auto g = c.gain();
    auto a = c.limits.low * g, b = c.limits.high * g;
    out.minimum.nm += std::min(a, b);
    out.maximum.nm += std::max(a, b);
    if (g != 0)
      extent = std::max(extent, c.weight / std::abs(g));
  }
  if (!std::isfinite(extent) || !std::isfinite(out.minimum.nm) || !std::isfinite(out.maximum.nm))
    throw std::overflow_error("Unrepresentable recruitment bounds");
  double goal = std::clamp(requested.nm, out.minimum.nm, out.maximum.nm);
  out.feasible = goal == requested.nm;
  auto drive = [](Channel c, double pref, double multiplier) {
    return std::clamp(pref + multiplier * c.gain() / c.weight, c.limits.low, c.limits.high);
  };
  double lo = goal < baseline.nm ? -extent : 0, hi = goal > baseline.nm ? extent : 0;
  for (int iteration = 0; iteration < 96 && lo != hi; iteration++) {
    double mid = std::midpoint(lo, hi), value = 0;
    if (mid == lo || mid == hi)
      break;
    for (auto [c, p] : std::views::zip(channels, preferred))
      value += c.gain() * drive(c, p, mid);
    if (value < goal)
      lo = mid;
    else
      hi = mid;
  }
  for (auto [c, p] : std::views::zip(channels, preferred)) {
    auto g = c.gain();
    auto value = drive(c, p, std::midpoint(lo, hi));
    auto range = c.limits;
    if (g != 0) {
      // Fix the total and let all other controls span their full intervals.
      auto a = g * range.low, b = g * range.high;
      double x = (goal - (out.maximum.nm - std::max(a, b))) / g;
      double y = (goal - (out.minimum.nm - std::min(a, b))) / g;
      range = {std::clamp(std::min(x, y), range.low, range.high), std::clamp(std::max(x, y), range.low, range.high)};
      if (goal == out.minimum.nm)
        value = g > 0 ? range.low : range.high;
      if (goal == out.maximum.nm)
        value = g > 0 ? range.high : range.low;
    }
    out.ambiguous |= range.high - range.low > 1.e-10;
    out.objective += c.weight * (value - p) * (value - p);
    out.produced.nm += value * g;
    out.estimates.push_back({value, value * c.maximum_newtons, {value * g}, range});
  }
  out.residual = {requested.nm - out.produced.nm};
  if (!std::isfinite(out.objective) || std::abs(out.produced.nm - goal) > 1.e-10 * std::max(1., std::abs(goal)))
    throw std::runtime_error("Recruitment failed to resolve requested precision");
  return out;
}
struct Prescribe {
  Target target;
};
struct Activate {
  Activations drive;
};
struct Track {
  Target target;
  Activations preferred;
  double position_gain, velocity_gain;
};
using Command = std::variant<Prescribe, Activate, Track>;
struct Response {
  State evaluated, next;
  Sample model;
  std::optional<Target> requested;
  Activations authored;
  std::optional<Recruitment> estimate;
  Moment tracking, active, prescribed;
  double acceleration{}, stop_impulse{};
};
// Least-norm point force whose virtual work would cover the missing moment.
// A stationary point cannot provide a nonzero generalized force.
inline std::optional<Force> missing_force(const rig::Hierarchy& h, const rig::Pose& pose, rig::Control control,
                                          rig::Landmark point, Moment residual) {
  auto j = h.sample(point, control, pose).first;
  auto squared = geo::dot(j, j);
  if (!std::isfinite(residual.nm))
    throw std::invalid_argument("Invalid residual");
  if (squared < 1.e-20 && residual.nm != 0)
    return {};
  return Force{residual.nm == 0 ? Vector{} : j * (residual.nm / squared), point};
}
inline Response step(const rig::Hierarchy& h, rig::Pose pose, const Joint& model, State state, const Command& command,
                     const std::vector<Force>& loads, Rational dt) {
  if (dt <= Rational{})
    throw std::invalid_argument("Invalid time step");
  Response r{};
  auto index = model.control.index;
  std::visit(
      [&](const auto& input) {
        using T = std::remove_cvref_t<decltype(input)>;
        if constexpr (std::same_as<T, Activate>)
          r.authored = input.drive;
        else {
          auto target = input.target;
          pose.at(index) = target.state.angle;
          auto domain = h.limits(model.control, pose);
          if (domain.low == domain.high && (target.state.speed != 0 || target.acceleration != 0))
            throw std::invalid_argument("Locked target derivatives");
          if (!std::isfinite(target.state.speed) || !std::isfinite(target.acceleration))
            throw std::invalid_argument("Invalid target derivatives");
          r.requested = target;
          if constexpr (std::same_as<T, Prescribe>)
            state = target.state;
          else
            r.authored = input.preferred;
        }
      },
      command);
  r.evaluated = state;
  pose.at(index) = state.angle;
  r.model = sample(h, pose, model, state.speed, loads);
  auto& balance = r.model.balance;
  if (auto* prescribed = std::get_if<Prescribe>(&command)) {
    r.acceleration = prescribed->target.acceleration;
    r.prescribed = balance.required(r.acceleration);
    if (!std::isfinite(r.prescribed.nm))
      throw std::overflow_error("Non-finite prescribed moment");
    r.next = state;
    return r;
  }
  if (auto* mix = std::get_if<Track>(&command)) {
    if (!(mix->position_gain >= 0 && mix->velocity_gain >= 0))
      throw std::invalid_argument("Invalid tracking gains");
    auto& goal = mix->target;
    r.tracking.nm = balance.inertia * (mix->position_gain * (goal.state.angle.value - state.angle.value) +
                                       mix->velocity_gain * (goal.state.speed - state.speed));
    Moment desired{balance.required(goal.acceleration).nm + r.tracking.nm};
    r.estimate = recruit(r.model.channels, desired, r.authored);
    r.active = r.estimate->produced;
  } else
    r.active = torque(r.model.channels, r.authored);
  r.acceleration = balance.acceleration(r.active);
  auto limits = h.limits(model.control, pose);
  double velocity = state.speed + r.acceleration * dt.value();
  double next = state.angle.value + velocity * dt.value();
  if (!std::isfinite(next))
    throw std::overflow_error("Unrepresentable step");
  r.next = {{std::clamp(next, limits.low.value, limits.high.value)}, velocity};
  if ((next <= limits.low.value && velocity < 0) || (next >= limits.high.value && velocity > 0)) {
    r.stop_impulse = -balance.inertia * velocity;
    r.next.speed = 0;
  }
  pose[index] = r.next.angle;
  h.validate(pose);
  return r;
}
} // namespace ib::actuation
