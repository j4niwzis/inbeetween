// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.hair;
import std;
export import inbetween.articulation;
export import inbetween.distance;
export import inbetween.simulation;

export namespace ib::hair {
using collision::Capsule;
using geo::Vector;
using Points = std::vector<Vector>;
// Each control point is in skull space. Width bounds every rendered section.
struct Lock {
  Points rest;
  Vector side;
  double width, depth;
};
struct Groom {
  std::vector<Lock> locks;
  double bend = .26, root = .65, drag = 8.;
  unsigned iterations = 10;
};
struct Boundary {
  rig::Rigid skull;
  std::vector<Capsule> obstacles;
  Vector air{}, gravity{0, 0, -9.81};
};
struct Guide {
  Points position, velocity;
  bool operator==(const Guide&) const = default;
};
using State = std::vector<Guide>;
struct Section {
  Vector center, side, normal;
  Vector point(double u, double v) const { return center + side * u + normal * v; }
  bool operator==(const Section&) const = default;
};
using Surface = std::vector<std::vector<Section>>;
} // namespace ib::hair

namespace ib::hair::detail {
inline Vector unit(Vector v) {
  auto n = norm(v);
  if (!(n > 1.e-10 && std::isfinite(n)))
    throw std::invalid_argument("Degenerate hair axis");
  return v * (1 / n);
}
inline Vector across(Vector axis, Vector side) {
  return unit(side - axis * dot(side, axis));
}
// Parallel transport using the shortest arc. At a reversal keep the width axis.
inline Vector transport(Vector side, Vector a, Vector b) {
  auto v = cross(a, b);
  auto d = 1 + dot(a, b);
  if (d > 1.e-9)
    side = side + cross(v, side) + cross(v, cross(v, side)) * (1 / d);
  return across(b, side);
}
inline void validate(const Boundary& input) {
  input.skull.validate();
  if (!finite(input.air) || !finite(input.gravity))
    throw std::invalid_argument("Invalid hair forces");
  for (auto& c : input.obstacles)
    if (!finite(c.start) || !finite(c.end) || !(c.radius > 0 && std::isfinite(c.radius)))
      throw std::invalid_argument("Invalid hair obstacle");
}
// Closest pair on the two axes. Clamp the guide parameter again when
// the obstacle witness falls beyond a cap. A zero length obstacle is a sphere.
inline void contact(Vector& a, Vector& b, bool pinned, double radius, const Capsule& c) {
  auto u = b - a, v = c.end - c.start, w = a - c.start;
  auto uu = dot(u, u), uv = dot(u, v), vv = dot(v, v), uw = dot(u, w), vw = dot(v, w);
  auto det = uu * vv - uv * uv;
  auto clamp = [](double t) { return std::clamp(t, 0., 1.); };
  double s = det > 1.e-14 * uu * vv ? clamp((uv * vw - vv * uw) / det) : 0.;
  double t = vv > 0 ? clamp((vw + uv * s) / vv) : 0.;
  s = uu > 0 ? clamp((uv * t - uw) / uu) : 0.;
  auto delta = w + u * s - v * t;
  auto d2 = dot(delta, delta), r = radius + c.radius;
  if (d2 >= r * r)
    return;
  auto left = pinned ? 0. : 1 - s;
  double weight = left * left + s * s;
  if (weight < 1.e-12 || d2 < 1.e-24)
    throw collision::Unresolved("Hair contact at a pinned root or coincident axes");
  auto correction = delta * ((r / std::sqrt(d2) - 1) / weight);
  a = a + correction * left;
  b = b + correction * s;
}
inline void solve(const Lock& lock, const Groom& groom, const Boundary& input, Guide& guide, double dt) {
  auto& p = guide.position;
  auto& v = guide.velocity;
  auto& rest = lock.rest;
  auto old = p;
  p[0] = input.skull.apply(rest[0]);
  auto decay = std::exp(-groom.drag * dt);
  for (std::size_t i = 1; i < p.size(); ++i)
    p[i] = p[i] + (input.air + (v[i] - input.air) * decay + input.gravity * dt) * dt;
  for (unsigned pass = 0; pass < groom.iterations; ++pass) {
    // Match the groom's discrete curvature, with a clamped root tangent.
    p[1] = p[1] + (input.skull.apply(rest[1]) - p[1]) * groom.root;
    for (std::size_t i = 1; i + 1 < p.size(); ++i) {
      auto target = input.skull.rotate(rest[i - 1] + rest[i + 1] - rest[i] * 2);
      auto error = (p[i - 1] + p[i + 1] - p[i] * 2 - target) * (groom.bend / (i == 1 ? 5. : 6.));
      if (i != 1)
        p[i - 1] = p[i - 1] - error;
      p[i] = p[i] + error * 2;
      p[i + 1] = p[i + 1] - error;
    }
    for (std::size_t i = 1; i < p.size(); ++i) {
      auto delta = p[i] - p[i - 1];
      auto error = (delta - unit(delta) * norm(rest[i] - rest[i - 1])) * (i == 1 ? 1. : .5);
      if (i != 1)
        p[i - 1] = p[i - 1] + error;
      p[i] = p[i] - error;
    }
    for (auto& c : input.obstacles)
      for (std::size_t i = 1; i < p.size(); ++i)
        contact(p[i - 1], p[i], i == 1, lock.width, c);
  }
  for (std::size_t i = 0; i < p.size(); ++i)
    v[i] = (p[i] - old[i]) * (1 / dt);
}
} // namespace ib::hair::detail

export namespace ib::hair {
inline State bind(const Groom& groom, const Boundary& input) {
  detail::validate(input);
  if (groom.locks.empty() || !groom.iterations ||
      !(groom.bend >= 0 && groom.bend <= 1 && groom.root >= 0 && groom.root <= 1 && groom.drag >= 0 &&
        std::isfinite(groom.drag)))
    throw std::invalid_argument("Invalid groom");
  State result;
  for (auto& lock : groom.locks) {
    auto& p = lock.rest;
    if (p.size() < 3 || !(lock.depth > 0 && lock.depth <= lock.width && std::isfinite(lock.width)))
      throw std::invalid_argument("Invalid lock");
    auto& guide = result.emplace_back();
    for (std::size_t i = 0; i < p.size(); ++i) {
      if (i)
        detail::unit(p[i] - p[i - 1]);
      guide.position.push_back(input.skull.apply(p[i]));
    }
    detail::across(detail::unit(p[1] - p[0]), lock.side);
    guide.velocity.resize(p.size());
    for (auto& c : input.obstacles)
      for (std::size_t i = 1; i < p.size(); ++i)
        if (collision::clearance({guide.position[i - 1], guide.position[i], lock.width}, c) < -1.e-10)
          throw std::invalid_argument("Bind hair outside contact proxies");
  }
  return result;
}

inline void deform(Surface& out, const Groom& groom, const State& state, rig::Rigid skull) {
  if (state.size() != groom.locks.size())
    throw std::invalid_argument("Wrong guide count");
  out.resize(groom.locks.size());
  for (std::size_t i = 0; i < out.size(); ++i) {
    auto& lock = groom.locks[i];
    auto& p = state.at(i).position;
    if (p.size() < 3 || p.size() != lock.rest.size())
      throw std::invalid_argument("Wrong guide size");
    auto& sections = out[i];
    sections.resize(p.size());
    auto axis = detail::unit(skull.rotate(lock.rest[1] - lock.rest[0]));
    auto side = detail::across(axis, skull.rotate(lock.side));
    for (std::size_t j = 0; j < p.size(); ++j) {
      auto next = detail::unit(p[std::min(j + 1, p.size() - 1)] - p[j ? j - 1 : 0]);
      side = detail::transport(side, axis, next);
      axis = next;
      auto taper = 1. - .94 * std::pow(double(j) / (p.size() - 1), 2);
      sections[j] = {p[j], side * (lock.width * taper), cross(axis, side) * (lock.depth * taper)};
    }
  }
}

struct Control {
  Groom groom;
  SceneTime start;
};
template <auto Id, auto& Sample> State advance(Step step, Previous<Id, State> prior, const Control& control) {
  auto input = Sample(SceneTime{control.start.seconds + step.time.seconds});
  detail::validate(input);
  auto state = prior.value;
  for (auto [lock, guide] : std::views::zip(control.groom.locks, state))
    detail::solve(lock, control.groom, input, guide, step.seconds_per_step.value());
  return state;
}
template <auto Id, auto& Sample> using Track = Driver<Id, advance<Id, Sample>>;
template <auto Id, auto& Sample> Track<Id, Sample> track(Groom groom, Rate rate, SceneTime start = {}) {
  auto initial = hair::bind(groom, Sample(start));
  return {rate, std::move(initial), {std::move(groom), start}};
}
} // namespace ib::hair
