// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.skinning;
import std;
export import inbetween.articulation;

namespace ib::skinning::detail {
using rig::Vector;
struct Quaternion {
  double w;
  Vector v;
  Quaternion operator+(Quaternion a) const { return {w + a.w, v + a.v}; }
  Quaternion operator*(double k) const { return {w * k, v * k}; }
  Quaternion operator*(Quaternion a) const { return {w * a.w - dot(v, a.v), a.v * w + v * a.w + cross(v, a.v)}; }
  double inner(Quaternion a) const { return w * a.w + dot(v, a.v); }
};
inline Quaternion rotation(const rig::Rigid& t) {
  // Select the largest component to handle half turns without dividing by the trace.
  auto [p, i, j, k] = t;
  std::array c{1 + i.x + j.y + k.z, 1 + i.x - j.y - k.z, 1 - i.x + j.y - k.z, 1 - i.x - j.y + k.z};
  auto m = std::ranges::max_element(c);
  double s = .5 / std::sqrt(*m);
  switch (m - c.begin()) {
  case 0:
    return Quaternion{*m, {j.z - k.y, k.x - i.z, i.y - j.x}} * s;
  case 1:
    return Quaternion{j.z - k.y, {*m, i.y + j.x, k.x + i.z}} * s;
  case 2:
    return Quaternion{k.x - i.z, {i.y + j.x, *m, j.z + k.y}} * s;
  default:
    return Quaternion{i.y - j.x, {k.x + i.z, j.z + k.y, *m}} * s;
  }
}
struct Dual {
  Quaternion real, dual;
  Vector apply(Vector p) const {
    // The component of dual parallel to real cancels in the vector part.
    auto n = real.inner(real);
    if (!(n > 1.e-16))
      throw std::domain_error("Ambiguous rotation blend");
    Quaternion conjugate{real.w, real.v * -1};
    return (((real * Quaternion{0, p}) + dual * 2) * conjugate).v * (1 / n);
  }
};
} // namespace ib::skinning::detail

export namespace ib::skinning {
struct Influence {
  rig::Body joint;
  double weight;
};
enum class Method { linear, dual_quaternion };

// The fitted bind frames describe the mesh pose, including its axis conventions.
// The solver can therefore start in a different pose and use different local axes.
template <class Domain> class Binding {
  using Points = geo::Positions<Domain>;
  Points rest_;
  std::vector<rig::Rigid> inverse_;
  std::vector<std::size_t> offsets_{0};
  std::vector<Influence> influences_;

 public:
  Binding(Points rest, const rig::Frames& bind, std::span<const std::vector<Influence>> weights)
      : rest_(std::move(rest)) {
    if (weights.size() != rest_.size())
      throw std::invalid_argument("Weight count mismatch");
    for (auto& t : bind.world) {
      t.validate();
      inverse_.push_back(t.inverse());
    }
    for (auto& row : weights) {
      double total = 0;
      for (auto [joint, w] : row) {
        if (joint.index >= inverse_.size() || !(w >= 0))
          throw std::invalid_argument("Invalid skin influence");
        if (w > 0)
          influences_.push_back({joint, w});
        total += w;
      }
      if (!(total > 0 && std::isfinite(total)))
        throw std::invalid_argument("Unweighted vertex or weight overflow");
      auto first = influences_.begin() + offsets_.back();
      for (auto it = first; it != influences_.end(); ++it)
        it->weight /= total;
      // Pick a stable hemisphere reference once, independent of animation time.
      std::iter_swap(first,
                     std::max_element(first, influences_.end(), [](auto a, auto b) { return a.weight < b.weight; }));
      offsets_.push_back(influences_.size());
    }
  }
  void deform(const rig::Frames& pose, Points& out, Method method = Method::dual_quaternion) const {
    if (out.size() != rest_.size() || pose.world.size() != inverse_.size())
      throw std::invalid_argument("Skin shape changed");
    std::vector<rig::Rigid> palette;
    std::vector<detail::Dual> dual;
    palette.reserve(inverse_.size());
    if (method == Method::dual_quaternion)
      dual.reserve(inverse_.size());
    for (auto&& [frame, inv] : std::views::zip(pose.world, inverse_)) {
      frame.validate();
      auto t = frame * inv;
      if (method == Method::linear)
        palette.push_back(t);
      else {
        auto q = detail::rotation(t);
        dual.push_back({q, (detail::Quaternion{0, t.origin} * q) * .5});
      }
    }
    for (auto i : rest_.indices()) {
      auto start = offsets_[i.value];
      auto row = std::span(influences_).subspan(start, offsets_[i.value + 1] - start);
      auto p = rest_[i].xyz;
      if (method == Method::linear) {
        rig::Vector result{};
        for (auto [joint, w] : row)
          result = result + palette[joint.index].apply(p) * w;
        out.set(i, {result});
      } else {
        auto reference = dual[row.front().joint.index].real;
        detail::Dual sum{};
        for (auto [joint, w] : row) {
          auto q = dual[joint.index];
          auto signed_weight = reference.inner(q.real) < 0 ? -w : w;
          sum.real = sum.real + q.real * signed_weight;
          sum.dual = sum.dual + q.dual * signed_weight;
        }
        out.set(i, {sum.apply(p)});
      }
    }
  }
};
} // namespace ib::skinning
