// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.profile;
import std;
export import inbetween.human;

export namespace ib::profile {
using geo::Vector;
struct Pixel {
  double x, y;
};
struct Camera {
  rig::Rigid frame;
  Pixel origin;
  double scale;
  Pixel project(Vector v) const {
    auto p = frame.inverse().apply(v);
    auto x = origin.x + scale * p.x, y = origin.y - scale * p.y;
    if (!(scale > 0) || !std::isfinite(x) || !std::isfinite(y))
      throw std::invalid_argument("Invalid projection");
    return {x, y};
  }
};
// Known orthographic view orientation. Calibrate pixel pitch and translation on independent marks.
inline Camera calibrate(rig::Rigid frame, Vector a, Vector b, Pixel start, Pixel end) {
  frame.validate();
  auto v = frame.inverse().rotate(b - a);
  auto scale = ((end.x - start.x) * v.x - (end.y - start.y) * v.y) / (v.x * v.x + v.y * v.y);
  auto at = Camera{frame, {}, scale}.project(a);
  Camera c{frame, {start.x - at.x, start.y - at.y}, scale};
  auto check = c.project(b);
  if (std::hypot(check.x - end.x, check.y - end.y) > 1.e-6)
    throw std::invalid_argument("Inconsistent scale marks");
  return c;
}
struct Observation {
  rig::Landmark point;
  std::optional<Pixel> seen;
  double confidence = 1;
};
enum class Role { training, validation };
struct View {
  Camera camera;
  Role role;
  rig::Pose pose;
  rig::Rigid base;
  std::vector<Observation> points;
};
enum class Measure {
  femur,
  tibia,
  hip_width,
  torso,
  upper_arm,
  forearm,
  shoulders,
  socket_height,
  socket_forward,
  count
};
using Values = std::array<double, std::size_t(Measure::count)>;
struct Bounds {
  Values low, high;
  double prior_weight;
  void validate(const Values& v) const {
    if (!(prior_weight > 0) || !std::isfinite(prior_weight))
      throw std::invalid_argument("Missing profile prior");
    for (auto [lo, x, hi] : std::views::zip(low, v, high))
      if (!std::isfinite(lo) || !std::isfinite(hi) || !(lo <= x && x <= hi))
        throw std::invalid_argument("Invalid dimension or limit");
  }
};
inline Values values(const rig::Dimensions& d) {
  return {d.leg.femur, d.leg.tibia,        d.hip_width,     d.torso,         d.upper_arm,
          d.forearm,   d.shoulder_width(), d.socket_height, d.socket_forward};
}
inline rig::Dimensions dimensions(const Values& v, double foot_length) {
  auto [f, t, w, l, u, r, s, h, x] = v;
  return {{f, t}, w, l, u, r, foot_length, s, h, x};
}
struct Edit {
  Measure measure;
  double metres;
};
struct Profile {
  rig::Dimensions reference;
  Bounds bounds;
  Values fitted;
  std::vector<Edit> edits;
  rig::Dimensions current() const {
    auto v = fitted;
    for (auto [key, x] : edits)
      v.at(std::size_t(key)) = x;
    bounds.validate(v);
    auto result = dimensions(v, reference.foot_length);
    rig::human(result);
    return result;
  }
  Profile with(Edit change) const {
    auto copy = *this;
    copy.edits.push_back(change);
    copy.current();
    return copy;
  }
  Values delta() const {
    auto d = values(current());
    for (auto [x, base] : std::views::zip(d, values(reference)))
      x -= base;
    return d;
  }
};
struct Residual {
  std::vector<std::optional<double>> pixels;
  std::optional<double> rms;
};
inline std::vector<Pixel> predict(const rig::Human& h, const View& view) {
  view.camera.frame.validate();
  auto f = h.rig.forward(view.pose, view.base);
  std::vector<Pixel> p;
  for (auto& o : view.points)
    p.push_back(view.camera.project(f.at(o.point)));
  return p;
}
inline Residual evaluate(const rig::Human& h, const View& view) {
  auto p = predict(h, view);
  Residual r;
  double weight = 0, total = 0;
  for (auto [a, o] : std::views::zip(p, view.points)) {
    if (!(o.confidence >= 0 && o.confidence <= 1))
      throw std::invalid_argument("Invalid observation confidence");
    if (!o.seen) {
      r.pixels.push_back({});
      continue;
    }
    auto e = std::hypot(a.x - o.seen->x, a.y - o.seen->y);
    if (!std::isfinite(e))
      throw std::invalid_argument("Invalid landmark");
    r.pixels.push_back(e);
    weight += o.confidence;
    total += o.confidence * e * e;
  }
  if (weight > 0)
    r.rms = std::sqrt(total / weight);
  return r;
}
// For fixed poses and cameras, changing lengths only changes translations.
// Probe the affine map once per dimension, then solve the box-constrained quadratic in metres.
inline Profile fit(rig::Dimensions ref, Bounds bounds, const std::vector<View>& views) {
  auto initial = values(ref);
  bounds.validate(initial);
  auto base = rig::human(ref);
  rig::human(dimensions(bounds.low, ref.foot_length));
  rig::human(dimensions(bounds.high, ref.foot_length));
  constexpr auto n = std::tuple_size_v<Values>;
  std::array<Values, n> hessian{};
  Values rhs{}, offset{};
  for (std::size_t j = 0; j < n; ++j)
    hessian[j][j] = bounds.prior_weight;
  bool observed = false;
  for (auto& view : views) {
    if (view.role != Role::training)
      continue;
    if (!evaluate(base, view).rms)
      continue;
    observed = true;
    auto p = predict(base, view);
    std::array<std::vector<Pixel>, n> columns;
    for (std::size_t j = 0; j < n; ++j) {
      auto v = initial;
      v[j] += .01;
      columns[j] = predict(rig::human(dimensions(v, ref.foot_length)), view);
    }
    for (std::size_t i = 0; i < p.size(); ++i) {
      auto& o = view.points[i];
      if (!o.seen || o.confidence == 0)
        continue;
      auto row = [&](auto field) {
        Values d{};
        for (std::size_t j = 0; j < n; ++j)
          d[j] = (columns[j][i].*field - p[i].*field) * 100 / view.camera.scale;
        double goal = ((*o.seen).*field - p[i].*field) / view.camera.scale;
        for (std::size_t j = 0; j < n; ++j) {
          rhs[j] += o.confidence * d[j] * goal;
          for (std::size_t k = 0; k < n; ++k)
            hessian[j][k] += o.confidence * d[j] * d[k];
        }
      };
      row(&Pixel::x);
      row(&Pixel::y);
    }
  }
  if (!observed)
    throw std::invalid_argument("No training landmarks");
  for (int sweep = 0; sweep < 4096; ++sweep) {
    double step = 0;
    for (std::size_t j = 0; j < n; ++j) {
      double r = rhs[j];
      for (std::size_t k = 0; k < n; ++k)
        if (k != j)
          r -= hessian[j][k] * offset[k];
      auto x = std::clamp(r / hessian[j][j], bounds.low[j] - initial[j], bounds.high[j] - initial[j]);
      if (!std::isfinite(x))
        throw std::domain_error("Non-finite profile update");
      step = std::max(step, std::abs(x - offset[j]));
      offset[j] = x;
    }
    if (step < 1.e-12) {
      auto result = initial;
      for (std::size_t j = 0; j < n; ++j)
        result[j] = std::clamp(initial[j] + offset[j], bounds.low[j], bounds.high[j]);
      return {ref, bounds, result, {}};
    }
  }
  throw std::domain_error("Profile fit did not converge");
}
} // namespace ib::profile

export namespace ib::profile {
// Bind in the neutral head socket. Only the relative rotation is blended.
// Translation of the spine carries every ring, including the collar, exactly once.
struct Neck {
  double collar, skull;
  double weight(double height) const {
    if (!(collar < skull) || !std::isfinite(skull - collar) || !std::isfinite(height))
      throw std::invalid_argument("Invalid neck span");
    auto u = std::clamp((height - collar) / (skull - collar), 0., 1.);
    return u * u * (3 - 2 * u);
  }
};
class NeckPose {
  Neck binding_;
  rig::Rigid socket_;
  double scalar_;
  Vector vector_;

 public:
  NeckPose(Neck binding, rig::Rigid socket, rig::Rigid head) : binding_(binding), socket_(socket) {
    socket.validate();
    head.validate();
    binding.weight(0);
    auto r = socket.inverse() * head;
    if (norm(r.origin) > 1.e-8)
      throw std::invalid_argument("Detached head pivot");
    auto trace = 1 + r.i.x + r.j.y + r.k.z;
    if (!(trace > 1.e-10))
      throw std::invalid_argument("Ambiguous neck half turn");
    scalar_ = .5 * std::sqrt(trace);
    vector_ = Vector{r.j.z - r.k.y, r.k.x - r.i.z, r.i.y - r.j.x} * (.25 / scalar_);
  }
  Vector apply(Vector local) const {
    if (!finite(local))
      throw std::invalid_argument("Invalid neck vertex");
    double w = binding_.weight(local.y);
    auto v = vector_ * w;
    auto s = std::lerp(1., scalar_, w);
    auto t = cross(v, local);
    return socket_.apply(local + (t * s + cross(v, t)) * (2 / (s * s + dot(v, v))));
  }
};
} // namespace ib::profile
