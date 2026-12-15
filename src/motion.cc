// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.motion;
import std;
export import inbetween.history;
export import inbetween.human;

export namespace ib::motion {
using geo::Vector;
enum class Mode { pose, interval };
struct Boundary {
  double position, velocity{}, acceleration{};
};
struct Contact {
  std::size_t first, last;
  double value;
};
struct Penalty {
  double speed = .0025, acceleration = .00002, jerk = .00000012;
};
struct Window {
  Rate rate;
  Boundary start, finish;
  std::vector<double> goals;
  std::vector<Contact> contacts;
  Penalty penalty{};
  Rational look_ahead() const {
    if (goals.size() < 6)
      throw std::invalid_argument("Two boundary triples required");
    return Rational(goals.size() - 1) / rate.hz();
  }
};
inline double pose(double target, std::optional<double> required = {}) {
  if (!std::isfinite(target) || !std::isfinite(required.value_or(0)))
    throw std::invalid_argument("Invalid pose");
  return required.value_or(target);
}
// Minimize the sum of tracking and derivative costs. All terms share the same integration step.
// Eliminating the locked samples preserves the half-bandwidth of the third difference.
inline std::vector<double> solve(const Window& w, Mode mode = Mode::interval) {
  w.look_ahead();
  auto n = w.goals.size();
  std::vector<std::optional<double>> fixed(n);
  auto pin = [&](std::size_t i, double value) {
    if (!std::isfinite(value) || (fixed[i] && *fixed[i] != value))
      throw std::invalid_argument("Conflicting boundary or contact");
    fixed[i] = value;
  };
  auto hz = w.rate.hz().value();
  for (int i = 0; i < 3; ++i) {
    auto t = i / hz;
    pin(i, w.start.position + w.start.velocity * t + .5 * w.start.acceleration * t * t);
    pin(n - 1 - i, w.finish.position - w.finish.velocity * t + .5 * w.finish.acceleration * t * t);
  }
  for (auto [first, last, value] : w.contacts) {
    if (first > last || last >= n)
      throw std::invalid_argument("Contact outside window");
    for (auto i = first; i <= last; ++i)
      pin(i, value);
  }
  auto b = w.goals;
  for (std::size_t i = 0; i < n; ++i)
    b[i] = pose(b[i], fixed[i]);
  if (mode == Mode::pose)
    return b;
  using Row = std::array<double, 4>;
  std::vector<Row> a(n, Row{1});
  auto add = [&](double weight, auto diff) {
    if (!std::isfinite(weight) || weight < 0)
      throw std::invalid_argument("Invalid derivative penalty");
    for (std::size_t k = 1; k < diff.size(); ++k)
      weight *= hz * hz;
    for (std::size_t s = 0; s + diff.size() <= n; ++s)
      for (std::size_t i = 0; i < diff.size(); ++i) {
        if (fixed[s + i])
          continue;
        for (std::size_t j = 0; j < diff.size(); ++j) {
          double term = weight * diff[i] * diff[j];
          if (fixed[s + j])
            b[s + i] -= term * b[s + j];
          else if (j <= i)
            a[s + i][i - j] += term;
        }
      }
  };
  add(w.penalty.speed, std::array{-1, 1});
  add(w.penalty.acceleration, std::array{1, -2, 1});
  add(w.penalty.jerk, std::array{-1, 3, -3, 1});
  // In-place band Cholesky and triangular solves.
  for (std::size_t i = 0; i < n; ++i) {
    auto first = i > 3 ? i - 3 : 0;
    for (auto j = first; j <= i; ++j) {
      auto& v = a[i][i - j];
      for (auto k = first; k < j; ++k)
        v -= a[i][i - k] * a[j][j - k];
      if (i == j) {
        if (!(v > 0) || !std::isfinite(v))
          throw std::domain_error("Ill-conditioned motion solve");
        v = std::sqrt(v);
      } else {
        v /= a[j][0];
        b[i] -= v * b[j];
      }
    }
    b[i] /= a[i][0];
  }
  for (auto i = n; i-- > 0;) {
    for (auto j = i + 1; j < n && j <= i + 3; ++j)
      b[i] -= a[j][j - i] * b[j];
    b[i] /= a[i][0];
    if (!std::isfinite(b[i]))
      throw std::domain_error("Motion overflow");
  }
  return b;
}

struct Track {
  std::size_t first;
  std::vector<double> samples;
  double at(std::size_t index) const {
    if (samples.empty())
      throw std::invalid_argument("Missing motion samples");
    return samples.at(index <= first ? 0 : std::min(index - first, samples.size() - 1));
  }
};
template <auto Id> double sample(Step step, Previous<Id, double>, const Track& track) {
  return track.at(step.index.value);
}
template <auto Id> auto driver(const Window& w, std::size_t first) {
  return Driver<Id, sample<Id>>{w.rate, w.start.position, {first, solve(w)}, w.look_ahead()};
}

struct Particle {
  double kg;
  Vector position;
};
struct Wrench {
  Vector force{}, moment{};
};
// Include orbital angular momentum via each particle's own lever arm about the same floor origin.
inline Wrench reaction(const std::vector<Particle>& prev, const std::vector<Particle>& now,
                       const std::vector<Particle>& next, Rate rate) {
  if (now.empty() || prev.size() != now.size() || next.size() != now.size())
    throw std::invalid_argument("Mass layout changed");
  Wrench w;
  auto hz = rate.hz().value();
  for (auto [a, b, c] : std::views::zip(prev, now, next)) {
    if (!(b.kg > 0) || !std::isfinite(b.kg) || a.kg != b.kg || b.kg != c.kg || !finite(a.position) ||
        !finite(b.position) || !finite(c.position))
      throw std::invalid_argument("Invalid mass sample");
    auto force = ((c.position - b.position + (a.position - b.position)) * (hz * hz) + Vector{0, 9.81, 0}) * b.kg;
    w.force = w.force + force;
    w.moment = w.moment + cross(b.position, force);
  }
  if (!finite(w.force) || !finite(w.moment))
    throw std::domain_error("Wrench overflow");
  return w;
}
struct Patch {
  double rear, front, left, right;
  double margin(Vector p) const { return std::min({p.x - rear, front - p.x, p.z - left, right - p.z}); }
};
struct Balance {
  Vector center;
  std::optional<Vector> pressure;
  Wrench residual;
  std::array<Vector, 4> reactions{};
};
inline Balance audit(const Patch& p, const std::vector<Particle>& masses, Wrench demand, double friction) {
  if (!(p.front > p.rear && p.right > p.left && friction >= 0) || !std::isfinite(friction) ||
      !std::isfinite(p.front - p.rear) || !std::isfinite(p.right - p.left) || !finite(demand.force) ||
      !finite(demand.moment))
    throw std::invalid_argument("Invalid floor or load");
  Vector center{};
  double kg = 0;
  for (auto m : masses) {
    if (!(m.kg > 0) || !finite(m.position))
      throw std::invalid_argument("Invalid mass");
    center = center + m.position * m.kg;
    kg += m.kg;
  }
  if (!kg || !std::isfinite(kg) || !finite(center))
    throw std::invalid_argument("Missing or invalid mass");
  Balance r{center * (1 / kg), {}, demand};
  double normal = demand.force.y;
  if (normal <= 0)
    return r;
  r.pressure = Vector{demand.moment.z / normal, 0, -demand.moment.x / normal};
  auto x = std::clamp(r.pressure->x, p.rear, p.front), z = std::clamp(r.pressure->z, p.left, p.right);
  auto u = (x - p.rear) / (p.front - p.rear), v = (z - p.left) / (p.right - p.left);
  std::array weights{(1 - u) * (1 - v), (1 - u) * v, u * (1 - v), u * v};
  std::array<Vector, 4> corners{
      {{p.rear, 0, p.left}, {p.rear, 0, p.right}, {p.front, 0, p.left}, {p.front, 0, p.right}}};
  double yaw = demand.moment.y - cross(Vector{x, 0, z}, demand.force).y;
  auto variance = (x - p.rear) * (p.front - x) + (z - p.left) * (p.right - z);
  for (auto [w, c, f] : std::views::zip(weights, corners, r.reactions)) {
    auto shear = Vector{demand.force.x, 0, demand.force.z};
    if (variance > 1.e-14)
      shear = shear + Vector{c.z - z, 0, x - c.x} * (yaw / variance);
    if (auto length = norm(shear); length > friction * normal)
      shear = shear * (friction * normal / length);
    f = (shear + Vector{0, normal, 0}) * w;
    r.residual.force = r.residual.force - f;
    r.residual.moment = r.residual.moment - cross(c, f);
  }
  return r;
}
} // namespace ib::motion
