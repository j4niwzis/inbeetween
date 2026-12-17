// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.hand;
import std;
export import inbetween.articulation;
import inbetween.distance;

export namespace ib::hand {
using geo::Vector;
using rig::Rigid;
enum class Side { left, right };
enum class Finger : unsigned { index, middle, ring, little, thumb };
struct Angles {
  double spread{}, twist{}, root{}, middle{}, end{};
};
struct Shape {
  Vector socket;
  std::array<double, 3> lengths;
  double radius;
  Angles low, high;
};
using Model = std::array<Shape, 5>;
using Pose = std::array<Angles, 5>;

// Palm coordinates in metres: +Y points to the knuckles, +Z is dorsal.
// The thumb chain starts at the base of its metacarpal.
inline constexpr Model standard() {
  constexpr Angles low{-.46, -.22, -.33, 0, 0}, high{.46, .22, 1.55, 1.95, 1.35};
  return {
      {{{.024, .077, .0013}, {.033, .021, .017}, .0075, low, high},
       {{.008, .078, .0021}, {.036, .022, .018}, .0078, low, high},
       {{-.009, .074, .00125}, {.031, .021, .017}, .0072, low, high},
       {{-.024, .069, -.0017}, {.025, .015, .015}, .0063, low, high},
       {{.025, .034, -.010}, {.023, .023, .017}, .0082, {0, -1.75, -.4, -.22, -.2}, {1.47, 1.75, 1.4, 1.48, 1.32}}}};
}
inline constexpr Pose open() {
  Pose q{};
  q[4] = {.85, .35, .15, .08, .08};
  return q;
}
struct Chain {
  std::array<Rigid, 3> bones;
  Vector tip;
  Vector joint(std::size_t n) const { return n == 3 ? tip : bones.at(n).origin; }
};
using Skeleton = std::array<Chain, 5>;
struct Clearance {
  Finger a{}, b{};
  unsigned bone_a{}, bone_b{};
  double gap = std::numeric_limits<double>::infinity();
};
struct Result {
  Pose angles;
  Skeleton skeleton;
  Clearance closest;
  double fraction;
};
} // namespace ib::hand
namespace ib::hand::detail {
inline constexpr std::array members{&Angles::spread, &Angles::twist, &Angles::root, &Angles::middle, &Angles::end};
inline void validate(const Shape& shape) {
  if (!geo::finite(shape.socket) || !std::isfinite(shape.radius) || shape.radius <= 0)
    throw std::invalid_argument("Invalid finger shape");
  for (double l : shape.lengths)
    if (!(l > 0) || !std::isfinite(l))
      throw std::invalid_argument("Invalid bone length");
  for (auto m : members)
    if (!std::isfinite(shape.low.*m) || !std::isfinite(shape.high.*m) || shape.low.*m > shape.high.*m)
      throw std::invalid_argument("Invalid angular limits");
}
inline Chain chain(const Shape& shape, const Angles& a, Rigid palm, double sign) {
  auto p = shape.socket;
  p.x *= sign;
  auto frame = palm * Rigid{p} * rig::turn(rig::z, {-sign * a.spread}) * rig::turn(rig::y, {sign * a.twist});
  Chain chain{};
  std::size_t n = 0;
  for (double flex : {a.root, a.middle, a.end}) {
    frame = frame * rig::turn(rig::x, {-flex});
    chain.bones[n] = frame;
    frame.origin = frame.apply(rig::y * shape.lengths[n++]);
  }
  chain.tip = frame.origin;
  return chain;
}
inline Clearance closest(const Model& model, const Skeleton& hand) {
  Clearance best;
  for (unsigned i = 0; i < 5; i++)
    for (unsigned j = i; j < 5; j++) {
      for (unsigned a = 0; a < 3; a++)
        for (unsigned b = i == j ? a + 2 : 0; b < 3; b++) {
          auto capsule = [&](unsigned f, unsigned k) {
            return collision::Capsule{hand[f].joint(k), hand[f].joint(k + 1), model[f].radius};
          };
          double gap = collision::clearance(capsule(i, a), capsule(j, b));
          if (gap < best.gap)
            best = {Finger(i), Finger(j), a, b, gap};
        }
    }
  return best;
}
} // namespace ib::hand::detail
export namespace ib::hand {
inline Pose project(const Model& model, Pose pose) {
  for (auto [shape, q] : std::views::zip(model, pose)) {
    detail::validate(shape);
    for (auto m : detail::members) {
      if (!std::isfinite(q.*m))
        throw std::invalid_argument("Non-finite finger angle");
      q.*m = std::clamp(q.*m, shape.low.*m, shape.high.*m);
    }
  }
  return pose;
}
// Evaluate an exact pose. Negative clearance is retained for diagnosis.
inline Result evaluate(const Model& model, Pose pose, Rigid palm = {}, Side side = Side::left) {
  palm.validate();
  Skeleton bones{};
  auto bounded = project(model, pose);
  for (auto [shape, q, a, s] : std::views::zip(model, pose, bounded, bones)) {
    for (auto m : detail::members)
      if (q.*m != a.*m)
        throw std::invalid_argument("Finger angle outside limits");
    s = detail::chain(shape, q, palm, side == Side::left ? 1. : -1.);
  }
  return {pose, bones, detail::closest(model, bones), 1.};
}
// Advance only through certified free space. For any point on the moving
// axis, the angular sweep times downstream length bounds its displacement.
// Rigid palm motion cancels from all pairwise distances.
inline Result advance(const Model& model, Pose start, Pose goal, Rigid palm = {}, Side side = Side::left,
                      double margin = 0) {
  if (!std::isfinite(margin) || margin < 0)
    throw std::invalid_argument("Invalid finger clearance");
  auto result = evaluate(model, start, palm, side);
  if (result.closest.gap < margin)
    throw std::invalid_argument("Initial finger contact");
  goal = project(model, goal);
  double speed = 0;
  for (auto [shape, a, b] : std::views::zip(model, start, goal)) {
    auto [l, m, n] = shape.lengths;
    auto sum = std::abs(a.spread - b.spread) + std::abs(a.twist - b.twist) + std::abs(a.root - b.root);
    speed = std::max(speed, (l + m + n) * sum + (m + n) * std::abs(a.middle - b.middle) + n * std::abs(a.end - b.end));
  }
  if (speed == 0)
    return result;
  result.fraction = 0;
  for (int step = 0; step < 256 && result.fraction < 1; ++step) {
    double safe = (result.closest.gap - margin) / (2 * speed);
    double t = std::min(1., result.fraction + safe);
    if (t - result.fraction < 1.e-9)
      break;
    auto pose = start;
    for (auto [q, a, b] : std::views::zip(pose, start, goal))
      for (auto m : detail::members)
        q.*m = std::lerp(a.*m, b.*m, t);
    auto next = evaluate(model, pose, palm, side);
    if (next.closest.gap < margin)
      break;
    next.fraction = t;
    result = next;
  }
  return result;
}
} // namespace ib::hand
