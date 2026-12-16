// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.cloth;

import std;
export import inbetween.distance;

export namespace ib::cloth {
using geo::Vector;
using Face = std::array<unsigned, 3>;
using Points = std::vector<Vector>;

// SI units. Compliance is in m/N, with a separate value for each spring family.
enum class Mode { warp, weft, shear, bend };
struct Fabric {
  double warp = .00045, weft = .0006, shear = .002, bend = .012;
  double drag = 5, friction = .43, self_friction = .36, gap = .005;
  int iterations = 10;
  double compliance(Mode kind) const {
    switch (kind) {
    case Mode::warp:
      return warp;
    case Mode::weft:
      return weft;
    case Mode::shear:
      return shear;
    case Mode::bend:
      return bend;
    }
    throw std::invalid_argument("Unknown cloth spring");
  }
  void validate() const {
    for (double v : {warp, weft, shear, bend, drag, friction, self_friction, gap})
      if (!std::isfinite(v) || v < 0)
        throw std::invalid_argument("Invalid fabric");
    if (iterations < 1)
      throw std::invalid_argument("No projection iterations");
  }
};
struct Link {
  unsigned a, b;
  double length;
  Mode mode;
};
struct Pattern {
  std::vector<Face> faces;
  std::vector<Link> links;
  std::vector<double> inverse_mass; // Zero marks a binding to the rig.
  void validate() const {
    auto valid = [&](unsigned i) { return i < inverse_mass.size(); };
    for (auto m : inverse_mass)
      if (!std::isfinite(m) || m < 0)
        throw std::invalid_argument("Invalid inverse mass");
    for (auto& f : faces)
      if (!std::ranges::all_of(f, valid) || f[0] == f[1] || f[0] == f[2] || f[1] == f[2])
        throw std::invalid_argument("Invalid cloth face");
    for (auto& e : links)
      if (!valid(e.a) || !valid(e.b) || e.a == e.b || !std::isfinite(e.length) || e.length <= 0)
        throw std::invalid_argument("Invalid cloth rest length or endpoint");
  }
};
struct State {
  Points x, velocity;
  unsigned self_contacts{}, body_contacts{};
};
// Clip the inside of a capsule against a separating plane in a deep flexion.
// An absent plane gives a complete capsule. The old endpoints carry surface motion.
struct Body {
  collision::Capsule now, before;
  Vector plane_normal{}, plane_origin{};
};
struct Drive {
  Points pins, acceleration;
  std::vector<Body> body;
};

inline Vector traction(Vector relative, Vector normal, double push, double mu) {
  auto slip = relative - normal * dot(relative, normal);
  return normal * push - slip * std::min(1., mu * push / std::max(norm(slip), 1.e-15));
}
inline bool collide(Vector& x, Vector old, const Body& b, double skin, double mu) {
  auto axis = b.now.end - b.now.start;
  double u = std::clamp(dot(x - b.now.start, axis) / std::max(dot(axis, axis), 1.e-18), 0., 1.);
  Vector center = b.now.start + axis * u;
  auto r = x - center;
  double h = norm(r), push = b.now.radius + skin - h;
  if (push <= 0)
    return false;
  auto n = h > 1.e-12 ? r * (1 / h) : Vector{1, 0, 0};
  if (b.plane_normal != Vector{}) {
    auto cut = dot(x - b.plane_origin, b.plane_normal) + skin;
    if (cut <= 0)
      return false;
    if (cut < push) {
      push = cut;
      n = b.plane_normal * -1;
    }
  }
  auto move = center - (b.before.start + (b.before.end - b.before.start) * u);
  x = x + traction(x - old - move, n, push, mu);
  return true;
}
} // namespace ib::cloth

namespace ib::cloth::detail {
struct Contact {
  std::array<unsigned, 6> ids;
  std::array<double, 6> weights;
  Vector normal;
  double separation;
  bool solve(const Pattern& pattern, const Points& old, Points& x, const Fabric& f) const {
    Vector delta{}, start{};
    double mass = 0;
    for (auto [i, w] : std::views::zip(ids, weights)) {
      delta = delta + x[i] * w;
      start = start + old[i] * w;
      mass += pattern.inverse_mass[i] * w * w;
    }
    auto push = f.gap - dot(delta, normal);
    if (push <= 0 || !mass)
      return false;
    auto impulse = traction(delta - start, normal, push, f.self_friction) * (1 / mass);
    for (auto [i, w] : std::views::zip(ids, weights))
      x[i] = x[i] + impulse * (w * pattern.inverse_mass[i]);
    return true;
  }
};
struct Box {
  Face face;
  Vector lo, hi;
};
// Use the last accepted side of contact, including when a prediction crosses
// the opposing face. Grow the search by the predicted relative travel.
inline auto pairs(const Pattern& pattern, const Points& old, const Points& predicted, double gap) {
  std::vector<Contact> out;
  if (gap == 0)
    return out;
  double travel = 0;
  for (auto [x, y] : std::views::zip(old, predicted))
    travel = std::max(travel, norm(y - x));
  double pad = 1.5 * gap + 2 * travel;
  std::vector<Box> boxes;
  boxes.reserve(pattern.faces.size());
  for (auto t : pattern.faces) {
    auto a = old[t[0]], b = old[t[1]], c = old[t[2]];
    boxes.push_back({t,
                     {std::min({a.x, b.x, c.x}), std::min({a.y, b.y, c.y}), std::min({a.z, b.z, c.z})},
                     {std::max({a.x, b.x, c.x}), std::max({a.y, b.y, c.y}), std::max({a.z, b.z, c.z})}});
  }
  std::ranges::sort(boxes, {}, [](const Box& b) { return std::pair(b.lo.z, b.face); });
  auto triangle = [&](Face t) { return collision::Triangle{old[t[0]], old[t[1]], old[t[2]]}; };
  for (std::size_t i = 0; i < boxes.size(); ++i) {
    auto [a, l, h] = boxes[i];
    for (auto j = i + 1; j < boxes.size(); ++j) {
      auto [b, p, q] = boxes[j];
      if (p.z > h.z + pad)
        break;
      if (p.x > h.x + pad || p.y > h.y + pad || l.x > q.x + pad || l.y > q.y + pad)
        continue;
      if (std::ranges::any_of(a, [&](unsigned k) { return std::ranges::contains(b, k); }))
        continue;
      auto d = collision::distance(triangle(a), triangle(b));
      if (d.gap > pad)
        continue;
      auto [u, v, w] = d.a.weights;
      auto [r, s, t] = d.b.weights;
      out.push_back({{a[0], a[1], a[2], b[0], b[1], b[2]}, {u, v, w, -r, -s, -t}, d.normal, d.gap});
    }
  }
  return out;
}
} // namespace ib::cloth::detail

export namespace ib::cloth {
inline auto contacts(const Pattern& pattern, const Points& start, const Points& prediction, double gap) {
  return detail::pairs(pattern, start, prediction, gap);
}
inline std::size_t crossings(const Pattern& pattern, const State& s) {
  pattern.validate();
  if (s.x.size() != pattern.inverse_mass.size())
    throw std::invalid_argument("Invalid surface size");
  auto close = detail::pairs(pattern, s.x, s.x, 1.e-8);
  return std::ranges::count_if(close, [](auto& c) { return c.separation < 1.e-9; });
}
inline State solve(const Pattern& pattern, const Fabric& f, const State& old, const Drive& drive, double dt) {
  f.validate();
  pattern.validate();
  auto& mass = pattern.inverse_mass;
  auto count = mass.size();
  if (!(dt > 0) || !std::isfinite(dt) || old.x.size() != count || old.velocity.size() != count ||
      drive.acceleration.size() != count || drive.pins.size() != count)
    throw std::invalid_argument("Invalid cloth step");
  State result{old.x, Points(count)};
  auto& x = result.x;
  auto indices = std::views::iota(std::size_t{}, count);
  auto decay = std::exp(-dt * f.drag);
  for (auto i : indices)
    x[i] = mass[i] ? x[i] + old.velocity[i] * (dt * decay) + drive.acceleration[i] * (dt * dt) : drive.pins[i];
  auto contacts = detail::pairs(pattern, old.x, x, f.gap);
  std::vector<double> lambda(pattern.links.size());
  for (int pass = 0; pass < f.iterations; ++pass) {
    for (std::size_t j = 0; j < lambda.size(); ++j) {
      auto k = pass % 2 ? lambda.size() - 1 - j : j;
      auto [a, b, length, mode] = pattern.links[k];
      auto diff = x[b] - x[a];
      double d = norm(diff), alpha = f.compliance(mode) / (dt * dt);
      if (d < 1.e-12 || mass[a] + mass[b] == 0)
        continue;
      double dl = (length - d - alpha * lambda[k]) / (mass[a] + mass[b] + alpha);
      lambda[k] += dl;
      auto impulse = diff * (dl / d);
      x[a] = x[a] - impulse * mass[a];
      x[b] = x[b] + impulse * mass[b];
    }
    for (auto i : indices)
      if (mass[i])
        for (auto& b : drive.body)
          result.body_contacts += collide(x[i], old.x[i], b, f.gap * .5, f.friction);
    for (auto& c : contacts)
      result.self_contacts += c.solve(pattern, old.x, x, f);
  }
  for (auto i : indices) {
    if (!finite(x[i]))
      throw std::runtime_error("Unstable cloth step");
    result.velocity[i] = (x[i] - old.x[i]) * (1 / dt);
  }
  return result;
}
} // namespace ib::cloth
