// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.wardrobe;

import std;
export import inbetween.cloth;
export import inbetween.simulation;
export import inbetween.geometry;
import inbetween.math;

export namespace ib::wardrobe {
using geo::Vector;
struct Limb {
  Vector root, hinge, end;
};
inline Limb blend(Limb a, Limb b, double u) {
  return {a.root + (b.root - a.root) * u, a.hinge + (b.hinge - a.hinge) * u, a.end + (b.end - a.end) * u};
}
inline Vector direction(Vector v) {
  if (!finite(v) || norm(v) < 1.e-8)
    throw std::invalid_argument("Invalid limb frame");
  return v * (1 / norm(v));
}
// Reference frame transported from the first pose. Recomputing a cross
// product against a world axis at each tick can flip both bound seams.
inline Vector carry(Vector x, Vector from, Vector to) {
  auto k = cross(from, to);
  if (dot(from, to) < -.999999)
    throw std::invalid_argument("Limb reversed from reference");
  return x + cross(k, x) + cross(k, cross(k, x)) * (1 / (1 + dot(from, to)));
}
struct Cut {
  int rows = 30, sides = 16;
  double start = .12, finish = .92;
  double top = .088, middle = .069, cuff = .049;
  double upper_body = .073, joint = .049, lower_body = .051, wrist = .029;
  double ease = .035, density = .34, dart = 0;
  double radius(double t) const { return t <= .5 ? std::lerp(top, middle, t * 2) : std::lerp(middle, cuff, 2 * t - 1); }
  void validate() const {
    if (rows < 6 || sides < 6 || rows > 256 || sides > 128 || !(start >= 0 && start < .9 && finish > .1 && finish <= 1))
      throw std::invalid_argument("Invalid cut");
    for (double d : {top, middle, cuff, upper_body, joint, lower_body, wrist, 1 + ease, 1 + dart, density})
      if (!std::isfinite(d) || d <= 0)
        throw std::invalid_argument("Invalid fabric dimensions");
  }
};
struct Pull {
  double row, width;
  Vector axis;
  Recording<double> strength;
};
class Panel {
  Limb rest_;
  Cut cut_;
  Vector up_, down_, across_;
  cloth::Pattern pattern_;
  double length_, upper_;
  unsigned id(int row, int side) const { return row * cut_.sides + side % cut_.sides; }
  Vector anchor(Limb pose, int row, int side) const {
    double t = double(row) / cut_.rows;
    double s = t * length_ - upper_;
    auto a = direction(pose.hinge - pose.root), b = direction(pose.end - pose.hinge);
    auto origin = pose.hinge + (s < 0 ? a : b) * s;
    double u = std::clamp(.5 + s / (3.4 * cut_.middle), 0., 1.);
    auto tangent = direction(a * (1 - u) + b * u);
    auto across = carry(across_, direction(up_ + down_), tangent);
    auto theta = 2 * std::numbers::pi * side / cut_.sides;
    return origin + (across * std::cos(theta) + cross(tangent, across) * std::sin(theta)) * cut_.radius(t);
  }

 public:
  Panel(Limb rest, Cut cut) : rest_(rest), cut_(cut) {
    cut.validate();
    up_ = direction(rest.hinge - rest.root);
    down_ = direction(rest.end - rest.hinge);
    auto axis = direction(up_ + down_);
    Vector ref = std::abs(axis.x) < .9 ? Vector{1, 0, 0} : Vector{0, 1, 0};
    across_ = direction(ref - axis * dot(ref, axis));
    upper_ = norm(rest.hinge - rest.root) * (1 - cut.start);
    length_ = upper_ + norm(rest.end - rest.hinge) * cut.finish;
    // Material distances come from the cut, independent of the initial joint angle.
    double pitch = length_ * (1 + cut.ease) / cut.rows;
    // Add material to the outside of a bent joint in pattern space.
    // The dart is fixed before solving and never follows a pose key.
    auto outer = up_ - down_;
    if (norm(outer) > 1.e-7)
      outer = direction(outer);
    auto warp_length = [&](int row, int side) {
      auto theta = 2 * std::numbers::pi * side / cut.sides;
      auto radial = across_ * std::cos(theta) + cross(axis, across_) * std::sin(theta);
      auto u = ((row + .5) / cut.rows - upper_ / length_) / .24;
      return pitch * (1 + cut.dart * std::max(0., dot(outer, radial)) * std::exp(-.5 * u * u));
    };
    for (int j = 0; j <= cut.rows; ++j) {
      auto r = cut.radius(double(j) / cut.rows);
      auto chord = 2 * r * std::sin(std::numbers::pi / cut.sides);
      for (int i = 0; i < cut.sides; ++i) {
        auto a = id(j, i), b = id(j, i + 1), c = id(j + 1, i), d = id(j + 1, i + 1);
        pattern_.inverse_mass.push_back(j && j < cut.rows ? 1 / (pitch * chord * cut.density) : 0.);
        using enum cloth::Mode;
        auto& edges = pattern_.links;
        edges.push_back({a, b, chord, weft});
        edges.push_back({a, id(j, i + 2), 2 * r * std::sin(2 * std::numbers::pi / cut.sides), bend});
        if (j == cut.rows)
          continue;
        auto stride = warp_length(j, i);
        edges.push_back({a, c, stride, warp});
        auto diagonal = std::hypot(.5 * (stride + warp_length(j, i + 1)), chord);
        edges.push_back({a, d, diagonal, shear});
        edges.push_back({b, c, diagonal, shear});
        if (j + 2 <= cut.rows)
          edges.push_back({a, id(j + 2, i), stride + warp_length(j + 1, i), bend});
        pattern_.faces.push_back({a, b, c});
        pattern_.faces.push_back({b, d, c});
      }
    }
  }
  const cloth::Pattern& pattern() const { return pattern_; }
  // Dress the limb open. In a closed starting pose the two panels could
  // otherwise be threaded through each other before the first solver tick.
  Limb fitting(double u) const {
    auto axis = direction(up_ + down_);
    auto tangent = [&](Vector v) { return direction(axis * (1 - u) + v * u); };
    return {rest_.hinge - tangent(up_) * norm(rest_.root - rest_.hinge), rest_.hinge,
            rest_.hinge + tangent(down_) * norm(rest_.end - rest_.hinge)};
  }
  cloth::State initial(Limb start) const {
    cloth::State s;
    for (int j = 0; j <= cut_.rows; ++j)
      for (int i = 0; i < cut_.sides; ++i)
        s.x.push_back(anchor(start, j, i));
    s.velocity.resize(s.x.size());
    return s;
  }
  cloth::Drive drive(Limb pose, Limb previous, SceneTime time, const std::vector<Pull>& pulls) const {
    auto size = pattern_.inverse_mass.size();
    cloth::Drive d{cloth::Points(size), cloth::Points(size, Vector{0, 0, -9.81}), {}};
    for (int row : {0, cut_.rows})
      for (int i = 0; i < cut_.sides; ++i)
        d.pins[id(row, i)] = anchor(pose, row, i);
    for (auto& pull : pulls) {
      if (!(pull.width > 0) || !finite(pull.axis))
        throw std::invalid_argument("Invalid cloth pull");
      auto strength = pull.strength.sample(time, Interpolate<linear>{}, Outside::clamp);
      for (int j = 1; j < cut_.rows; ++j) {
        double u = (double(j) / cut_.rows - pull.row) / pull.width;
        auto force = pull.axis * (strength * std::exp(-.5 * u * u));
        for (int i = 0; i < cut_.sides; ++i) {
          auto& acc = d.acceleration[id(j, i)];
          acc = acc + force;
        }
      }
    }
    // Reserve room for two cloth layers between compressed body proxies.
    auto plane = direction(direction(pose.root - pose.hinge) - direction(pose.end - pose.hinge));
    for (int side : {1, -1}) {
      auto point = [side](Limb p, double t) { return p.hinge + ((side == 1 ? p.root : p.end) - p.hinge) * t; };
      for (int k = 0; k < 6; ++k) {
        double a = k / 6., b = (k + 1) / 6., t = (a + b) * .5;
        auto r = side == 1 ? std::lerp(cut_.joint, cut_.upper_body, t)
                           : (t < .34 ? std::lerp(cut_.joint, cut_.lower_body, t / .34)
                                      : std::lerp(cut_.lower_body, cut_.wrist, (t - .34) / .66));
        auto n = plane * side;
        d.body.push_back({{point(pose, a), point(pose, b), r},
                          {point(previous, a), point(previous, b), r},
                          n,
                          pose.hinge + n * .008});
      }
    }
    d.body.push_back({{pose.hinge, pose.hinge, cut_.joint}, {previous.hinge, previous.hinge, cut_.joint}});
    return d;
  }
  void append(Mesh& mesh, const cloth::State& s, unsigned char material) const {
    auto base = static_cast<unsigned>(mesh.vertices.size());
    auto cast = [](Vector v) { return Vec3{float(v.x), float(v.y), float(v.z)}; };
    for (int j = 0; j <= cut_.rows; ++j)
      for (int i = 0; i < cut_.sides; ++i) {
        auto p = [&](int row, int side) { return s.x.at(id(row, side)); };
        auto n =
            cross(p(j, i + 1) - p(j, i + cut_.sides - 1), p(std::min(j + 1, cut_.rows), i) - p(std::max(j - 1, 0), i));
        mesh.vertices.push_back({cast(p(j, i)), unit(cast(n))});
        if (j)
          mesh.faces.push_back(
              {base + id(j - 1, i), base + id(j - 1, i + 1), base + id(j, i), base + id(j, i + 1), material});
      }
  }
};

enum class Channel { garment };
struct Controls {
  std::shared_ptr<const Panel> panel;
  cloth::Fabric fabric;
  Recording<Limb> motion;
  std::vector<Pull> pulls;
};
inline cloth::State advance(Step step, Previous<Channel::garment, cloth::State> prior, const Controls& c) {
  auto sample = [&](SceneTime t) { return c.motion.sample(t, Interpolate<blend>{}, Outside::clamp); };
  auto now = sample(step.time), before = sample({step.time.seconds - step.seconds_per_step});
  return cloth::solve(c.panel->pattern(), c.fabric, prior.value, c.panel->drive(now, before, step.time, c.pulls),
                      step.seconds_per_step.value());
}
using Track = Driver<Channel::garment, advance>;
inline Track track(Controls c, Rate rate = Rate(132)) {
  if (!c.panel || rate.hz() > Rational(10000))
    throw std::invalid_argument("Invalid wardrobe track");
  auto previous = c.panel->fitting(0);
  auto state = c.panel->initial(previous);
  double dt = 1 / rate.hz().value();
  int steps = int(std::ceil(.85 / dt));
  for (int k = 1; k <= steps; ++k) {
    double u = std::min(1., k / (.84 * steps));
    auto pose = c.panel->fitting(u * u * (3 - 2 * u));
    auto drive = c.panel->drive(pose, previous, SceneTime{}, {});
    state = cloth::solve(c.panel->pattern(), c.fabric, state, drive, dt);
    previous = pose;
  }
  return {rate, std::move(state), std::move(c)};
}

// A scrub backwards or an edit always refits from the authored inputs.
// Never serialize solver output into an animation track.
class Playback {
  Controls controls_;
  Rate rate_;
  std::unique_ptr<Simulation<Track>> simulation_;
  bool rewind(SceneTime time) const {
    auto head = simulation_->acquire();
    return head.get().time > time;
  }

 public:
  explicit Playback(Controls controls, Rate rate = Rate(132)) : controls_(std::move(controls)), rate_(rate) {}
  void edit(Controls controls) {
    controls_ = std::move(controls);
    simulation_.reset();
  }
  auto seek(SceneTime time) {
    if (time < SceneTime{})
      throw std::invalid_argument("Negative garment time");
    if (!simulation_ || rewind(time))
      simulation_ = std::make_unique<Simulation<Track>>(track(controls_, rate_));
    return simulation_->advance_to(time);
  }
};
} // namespace ib::wardrobe
