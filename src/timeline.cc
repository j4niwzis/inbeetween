// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.timeline;

import std;

export namespace ib {
// A sum of two signed 64-bit numerators times positive 63-bit denominators
// fits in a signed double-width intermediate. Reduce before narrowing.
class Rational {
  using Wide = __int128;
  using Int = std::int64_t;
  Int n_, d_;

  static constexpr Wide magnitude(Wide x) { return x < 0 ? -x : x; }
  static constexpr Int narrow(Wide x) {
    if (x < std::numeric_limits<Int>::min() || x > std::numeric_limits<Int>::max())
      throw std::overflow_error("Timeline fraction exceeds 64 bits");
    return static_cast<Int>(x);
  }
  struct Reduce {};
  constexpr Rational(Wide n, Wide d, Reduce) {
    if (d == 0)
      throw std::invalid_argument("Zero timeline denominator");
    if (d < 0) {
      d = -d;
      n = -n;
    }
    Wide a = magnitude(n), b = d;
    while (b) {
      const auto r = a % b;
      a = b;
      b = r;
    }
    n_ = narrow(n / a);
    d_ = narrow(d / a);
  }

 public:
  constexpr Rational() : n_(0), d_(1) {}
  constexpr explicit Rational(Int n, Int d = 1) : Rational(n, d, Reduce{}) {}
  constexpr Int numerator() const { return n_; }
  constexpr Int denominator() const { return d_; }
  constexpr Int floor() const { return n_ / d_ - (n_ % d_ < 0); }
  constexpr double value() const { return double(n_) / double(d_); }
  constexpr bool operator==(const Rational&) const = default;
  constexpr auto operator<=>(Rational rhs) const { return Wide(n_) * rhs.d_ <=> Wide(rhs.n_) * d_; }
  constexpr Rational operator+(Rational rhs) const {
    return {Wide(n_) * rhs.d_ + Wide(rhs.n_) * d_, Wide(d_) * rhs.d_, Reduce{}};
  }
  constexpr Rational operator-(Rational rhs) const {
    return {Wide(n_) * rhs.d_ - Wide(rhs.n_) * d_, Wide(d_) * rhs.d_, Reduce{}};
  }
  constexpr Rational operator*(Rational rhs) const { return {Wide(n_) * rhs.n_, Wide(d_) * rhs.d_, Reduce{}}; }
  constexpr Rational operator/(Rational rhs) const { return {Wide(n_) * rhs.d_, Wide(d_) * rhs.n_, Reduce{}}; }
};

class Rate {
  Rational hz_;

 public:
  constexpr explicit Rate(std::int64_t n, std::int64_t d = 1) : hz_(n, d) {
    if (hz_ <= Rational{})
      throw std::invalid_argument("Expected a positive sample rate");
  }
  constexpr Rational hz() const { return hz_; }
  constexpr bool operator==(const Rate&) const = default;
};

struct FrameIndex {
  std::int64_t value;
};
struct StepIndex {
  std::int64_t value;
};
struct SceneTime {
  Rational seconds;
  constexpr auto operator<=>(const SceneTime&) const = default;
};
constexpr SceneTime frame_time(FrameIndex frame, Rate rate) {
  return {Rational(frame.value) / rate.hz()};
}
constexpr SceneTime step_time(StepIndex step, Rate rate) {
  return {Rational(step.value) / rate.hz()};
}
constexpr StepIndex step_at_or_before(SceneTime t, Rate rate) {
  return {(t.seconds * rate.hz()).floor()};
}

// Maps a requested instant to the source timeline. A negative scale
// changes the lookup order, never the direction of a physical step.
struct TimeMap {
  SceneTime offset{};
  Rational scale{1};
  constexpr SceneTime operator()(SceneTime t) const { return {offset.seconds + t.seconds * scale}; }
  constexpr bool operator==(const TimeMap&) const = default;
};

struct Hold {};
template <auto& Blend> struct Interpolate {};
template <auto& Evaluate> struct Exact {
  static constexpr auto sample(SceneTime at) { return Evaluate(at); }
};

template <class T> struct Timed {
  SceneTime time;
  T value;
  bool cut_before = false;
};
enum class Outside { reject, clamp };

// Samples describe committed history. Exact evaluation requires a separate
// callable, even if a particular query happens to land on a stored key.
template <class T> class Recording {
  std::vector<Timed<T>> keys_;

  template <class Policy> T lookup(SceneTime at, Policy policy, Outside outside) const {
    if (at < keys_.front().time || at > keys_.back().time) {
      if (outside == Outside::reject)
        throw std::out_of_range("Time outside recording");
      return at < keys_.front().time ? keys_.front().value : keys_.back().value;
    }
    auto right = std::ranges::lower_bound(keys_, at, {}, &Timed<T>::time);
    if (right->time == at)
      return right->value;
    const auto& left = *std::prev(right);
    if (right->cut_before)
      return left.value;
    return between(left, *right, at, policy);
  }
  static T between(const Timed<T>& left, const Timed<T>&, SceneTime, Hold) { return left.value; }
  template <auto& Blend>
  static T between(const Timed<T>& left, const Timed<T>& right, SceneTime at, Interpolate<Blend>) {
    const auto u = (at.seconds - left.time.seconds) / (right.time.seconds - left.time.seconds);
    return Blend(left.value, right.value, u.value());
  }

 public:
  explicit Recording(std::vector<Timed<T>> keys) : keys_(std::move(keys)) {
    if (keys_.empty() || std::ranges::adjacent_find(keys_, std::greater_equal{}, &Timed<T>::time) != keys_.end())
      throw std::invalid_argument("Expected strictly increasing samples");
  }
  T sample(SceneTime at, Hold policy, Outside outside) const { return lookup(at, policy, outside); }
  template <auto& Blend> T sample(SceneTime at, Interpolate<Blend> policy, Outside outside) const {
    return lookup(at, policy, outside);
  }
};

inline double linear(double a, double b, double u) {
  return std::lerp(a, b, u);
}
inline double degrees(double a, double b, double u) {
  const double delta = std::remainder(b - a, 360.);
  const double angle = a + u * delta;
  return angle - 360. * std::floor((angle + 180.) / 360.);
}
} // namespace ib
