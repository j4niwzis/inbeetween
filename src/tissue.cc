// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.tissue;
import std;
export import inbetween.human;
import inbetween.exchange;
export import inbetween.history;

export namespace ib::tissue {
using geo::Vector;
using Points = std::vector<Vector>;
enum class Quality { interactive, preview, final };
struct Budget {
  unsigned depth, length, width, rows, columns, iterations, sweeps;
};
inline Budget budget(Quality q) {
  switch (q) {
  case Quality::interactive:
    return {2, 6, 2, 7, 3, 14, 4};
  case Quality::preview:
    return {3, 10, 4, 12, 5, 36, 9};
  case Quality::final:
    return {5, 16, 6, 19, 8, 90, 18};
  }
  throw std::invalid_argument("Unknown tissue profile");
}
struct Material {
  double shear = 4500, bulk = 27000, fiber = 12500, shortening = .12;
  bool operator==(const Material&) const = default;
};
struct Region {
  double depth = .044, length = .144, width = .056, base = .074, fat = .010;
  bool operator==(const Region&) const = default;
};
struct Model {
  Quality quality = Quality::preview;
  Region region{};
  Material material{};
  std::uint64_t rest_revision = 1, solver_revision = 1;
  bool operator==(const Model&) const = default;
};
struct Loading {
  rig::Rigid calf;
  double stretch{}, activation{};
};
inline Loading load(const rig::Human& h, const rig::Frames& pose, const rig::Limb& side, double stretch = 0,
                    double activation = 0) {
  auto knee = pose[side.femur] * rig::Rigid{rig::y * (-h.dimensions.leg.femur)};
  return {knee.inverse() * pose[side.tibia], stretch, activation};
}
struct Volume {
  double rest{}, current{}, minimum_ratio = std::numeric_limits<double>::infinity();
  unsigned inverted{};
  void add(double v, double reference) {
    if (!std::isfinite(v))
      throw std::domain_error("Non-finite volume");
    rest += reference;
    current += v;
    minimum_ratio = std::min(minimum_ratio, v / reference);
    inverted += v <= 0;
  }
  double change() const { return current / rest - 1; }
};
struct Report {
  Vector tendon_on_tibia{}; // Newtons in the distal femur frame.
  Volume muscle, fat;
  double force_rms{}, last_correction{}, slip{}, penetration{}, attachment_error{}, fiber_stretch{}, route_length{},
      tension{}, compression{}, boundary_error{};
};
struct State {
  Model key;
  Points muscle, skin, velocity;
  bool operator==(const State&) const = default;
};
struct Potential {
  double joules;
  Points gradient;
};
struct Surface {
  unsigned rows, columns;
  Points vertices;
  std::vector<std::array<std::size_t, 3>> triangles;
};
} // namespace ib::tissue
namespace ib::tissue::detail {
using geo::cross;
using geo::dot;
using geo::norm;
using Tet = std::array<std::size_t, 4>;
struct Grid {
  unsigned nx, ny, nz;
  std::size_t id(unsigned i, unsigned j, unsigned k) const { return (i * (ny + 1) + j) * (nz + 1) + k; }
  std::size_t size() const { return id(nx, ny, nz) + 1; }
  template <class F> void each(F f) const {
    for (unsigned i = 0; i <= nx; i++)
      for (unsigned j = 0; j <= ny; j++)
        for (unsigned k = 0; k <= nz; k++)
          f(id(i, j, k), i, j, k);
  }
  // Freudenthal split. Adjacent bricks use the same diagonal on every shared face.
  template <class F> void tetrahedra(F f) const {
    std::array<std::size_t, 3> strides{id(1, 0, 0), id(0, 1, 0), 1};
    for (unsigned i = 0; i < nx; i++)
      for (unsigned j = 0; j < ny; j++)
        for (unsigned k = 0; k < nz; k++) {
          auto start = id(i, j, k);
          for (unsigned a = 0; a < 3; a++)
            for (unsigned b = 0; b < 3; b++)
              if (a != b) {
                Tet v{start, start + strides[a], start + strides[a] + strides[b], id(i + 1, j + 1, k + 1)};
                if (b != (a + 1) % 3)
                  std::swap(v[1], v[2]);
                f(v);
              }
        }
  }
  Vector sample(const Points& p, unsigned layer, double u, double v) const {
    if (!(u >= 0 && u <= 1 && v >= 0 && v <= 1))
      throw std::invalid_argument("Bad patch coordinates");
    double a = u * ny, b = v * nz;
    auto j = std::min(unsigned(a), ny - 1), k = std::min(unsigned(b), nz - 1);
    a -= j;
    b -= k;
    // Match the triangular faces of the rest split.
    return p[id(layer, j, k)] * (1 - std::max(a, b)) + p[id(layer, j + 1, k + 1)] * std::min(a, b) +
           (a > b ? p[id(layer, j + 1, k)] * (a - b) : p[id(layer, j, k + 1)] * (b - a));
  }
};
struct Basis {
  Vector a, b, c;
  Vector apply(Vector p) const { return a * p.x + b * p.y + c * p.z; }
  Basis cofactors() const { return {cross(b, c), cross(c, a), cross(a, b)}; }
  double determinant() const { return dot(a, cross(b, c)); }
};
inline Basis edges(const Points& p, Tet t) {
  auto o = p[t[0]];
  return {p[t[1]] - o, p[t[2]] - o, p[t[3]] - o};
}
struct Element {
  Tet v;
  double volume;
  std::array<Vector, 4> gradients;
  Vector fiber;
  Element(Tet indices, const Points& rest) : v(indices), fiber(rig::y) {
    auto d = edges(rest, v);
    auto det = d.determinant();
    if (!(det > 0))
      throw std::invalid_argument("Bad rest tetrahedron");
    volume = det / 6;
    auto [a, b, c] = d.cofactors();
    gradients = {(a + b + c) * (-1 / det), a * (1 / det), b * (1 / det), c * (1 / det)};
  }
  Basis deformation(const Points& p) const {
    Basis f{};
    for (unsigned k = 1; k < 4; k++) {
      auto u = p[v[k]] - p[v[0]];
      f.a = f.a + u * gradients[k].x;
      f.b = f.b + u * gradients[k].y;
      f.c = f.c + u * gradients[k].z;
    }
    return f;
  }
};
struct Gap {
  double distance;
  Vector normal;
};
inline Gap gap(Vector p, const Loading& drive) {
  auto a = drive.calf.origin;
  auto axis = drive.calf.j * -1;
  auto radial = p - a - axis * std::clamp(dot(p - a, axis), 0., .29);
  auto d = norm(radial);
  if (!(d > 1.e-10))
    throw std::domain_error("Undefined calf normal");
  return {d - .042, radial * (1 / d)};
}
struct Edge {
  std::size_t a, b;
  double length;
};
} // namespace ib::tissue::detail
export namespace ib::tissue {
class Patch {
  Model model_;
  Budget b_;
  detail::Grid core_, shell_;
  Points rest_, skin_rest_;
  std::vector<detail::Element> elements_;
  std::vector<double> diagonal_;
  std::vector<detail::Edge> seams_;
  std::vector<detail::Tet> outer_;
  std::size_t insertion_;
  static constexpr double dt = 1. / 120;
  static constexpr double contact_stiffness = 1.5e6;
  static constexpr double tendon_stiffness = 95;
  static constexpr Vector guide{-.044, .021, .018}, anchor{-.019, -.056, .018};
  double slack_;
  double area() const { return model_.region.length * model_.region.width / ((b_.rows + 1) * (b_.columns + 1)); }
  bool fixed(std::size_t i) const { return i >= core_.id(b_.depth, 0, 0); }
  Vector target(std::size_t i, const Loading& d) const {
    auto p = rest_[i];
    p.y += d.stretch * (p.y - model_.region.base);
    return p;
  }
  double path(const Points& p, const Loading& d) const {
    return norm(p[insertion_] - guide) + norm(d.calf.apply(anchor) - guide);
  }
  // Compressible neo-Hookean density plus a tension-only material fiber.
  double energy(const Points& p, const Loading& d, Points* gradient, Report* report = nullptr) const {
    const auto& m = model_.material;
    if (gradient)
      std::ranges::fill(*gradient, Vector{});
    double e = 0;
    for (const auto& el : elements_) {
      auto f = el.deformation(p);
      auto j = f.determinant();
      if (!(j > 1.e-6))
        return std::numeric_limits<double>::infinity();
      double logj = std::log(j);
      auto along = f.apply(el.fiber);
      double stretch = norm(along);
      auto strain = std::max(0., stretch - 1 + m.shortening * d.activation);
      e += .5 * el.volume *
           (m.shear * (dot(f.a, f.a) + dot(f.b, f.b) + dot(f.c, f.c) - 3 - 2 * logj) + m.bulk * logj * logj +
            m.fiber * strain * strain);
      if (report) {
        report->muscle.add(j * el.volume, el.volume);
        report->fiber_stretch += stretch * el.volume;
      }
      if (!gradient)
        continue;
      auto cof = f.cofactors();
      auto pressure = (m.bulk * logj - m.shear) / j;
      auto active = along * (strain * m.fiber / stretch);
      for (unsigned k = 0; k < 4; k++) {
        auto g = el.gradients[k];
        auto stress = f.apply(g) * m.shear + cof.apply(g) * pressure + active * dot(el.fiber, g);
        auto& out = (*gradient)[el.v[k]];
        out = out + stress * el.volume;
      }
    }
    double extension = std::max(0., path(p, d) - slack_);
    e += .5 * tendon_stiffness * extension * extension;
    if (gradient && extension > 0) {
      auto line = p[insertion_] - guide;
      (*gradient)[insertion_] = (*gradient)[insertion_] + line * (tendon_stiffness * extension / norm(line));
    }
    double stiffness =
        contact_stiffness * model_.region.length * model_.region.width / ((b_.length + 1) * (b_.width + 1));
    for (std::size_t i = 0; i < core_.id(1, 0, 0); i++) {
      auto [distance, n] = detail::gap(p[i], d);
      double overlap = std::max(0., model_.region.fat * .65 - distance);
      e += .5 * stiffness * overlap * overlap;
      if (gradient)
        (*gradient)[i] = (*gradient)[i] - n * (stiffness * overlap);
    }
    return e;
  }
  void muscle(Points& p, const Loading& d, Report& report) const {
    Points g(p.size()), trial(p.size());
    for (std::size_t i = 0; i < p.size(); i++)
      if (fixed(i))
        p[i] = target(i, d);
    for (unsigned it = 0; it < b_.iterations; it++) {
      auto e = energy(p, d, &g);
      if (!std::isfinite(e))
        throw std::domain_error("Invalid FEM iterate");
      bool accepted = false;
      for (double scale = 1; scale > 1.e-6; scale *= .5) {
        for (std::size_t i = 0; i < p.size(); i++)
          trial[i] = fixed(i) ? p[i] : p[i] - g[i] * (scale / diagonal_[i]);
        if (energy(trial, d, nullptr) <= e) {
          p.swap(trial);
          accepted = true;
          break;
        }
      }
      if (!accepted)
        break;
    }
    if (!std::isfinite(energy(p, d, &g, &report)))
      throw std::domain_error("Invalid FEM state");
    report.fiber_stretch /= report.muscle.rest;
    report.route_length = path(p, d);
    report.tension = std::max(0., report.route_length - slack_) * tendon_stiffness;
    if (report.tension > 0) {
      auto towards = guide - d.calf.apply(anchor);
      if (norm(towards) < 1.e-10)
        throw std::domain_error("Collapsed tendon segment");
      report.tendon_on_tibia = towards * (report.tension / norm(towards));
    }
    unsigned free = 0;
    for (std::size_t i = 0; i < p.size(); i++) {
      if (fixed(i))
        report.attachment_error = std::max(report.attachment_error, norm(p[i] - target(i, d)));
      else {
        report.force_rms += dot(g[i], g[i]);
        free++;
      }
      report.penetration = std::max(report.penetration, -detail::gap(p[i], d).distance);
      report.compression = std::max(report.compression, p[i].x - rest_[i].x);
    }
    report.force_rms = std::sqrt(report.force_rms / free);
  }
  void outer(State& state, const Loading& d, Report& report) const {
    auto& p = state.skin;
    const auto before = p;
    const auto n = shell_.id(1, 0, 0);
    const auto& r = model_.region;
    double mass = 930 * area() * r.fat;
    double w = 1 / mass;
    // Each fascia sample is a prescribed boundary on the fat mesh.
    using Plan = exchange::Plan<2, 1>;
    static constexpr Plan plan{{{{0, 1, 0, false}}}, {1.e-10, 1}};
    for (unsigned j = 0; j <= b_.rows; j++)
      for (unsigned k = 0; k <= b_.columns; k++) {
        auto i = shell_.id(0, j, k);
        auto fascia = core_.sample(state.muscle, 0, double(j) / b_.rows, double(k) / b_.columns);
        Plan::Boundaries predicted{{{(fascia - p[n + i]) * (1 / dt), 0}, {{}, w}}};
        auto result = plan.solve({{}, {}, Rational(1, 120)}, predicted, predicted, {exchange::Together{}});
        report.boundary_error = std::max(report.boundary_error, result[0].residual);
        p[n + i] = p[n + i] + predicted[1].velocity * dt;
        p[i] = p[i] + state.velocity[i] * (dt * .82);
      }
    auto faces = [&](auto visit) {
      collision::Capsule calf{d.calf.origin, d.calf.apply({0, -.29, 0}), .042};
      for (unsigned j = 1; j <= b_.rows; j++)
        for (unsigned k = 1; k <= b_.columns; k++) {
          auto a = shell_.id(0, j - 1, k - 1), b = shell_.id(0, j, k);
          for (auto middle : {a + 1, b - 1}) {
            std::array ids{a, middle, b};
            auto hit = collision::distance({p[a], p[middle], p[b]}, calf);
            if (hit.gap < 0)
              visit(ids, hit);
          }
        }
    };
    std::vector<double> lambda(3 * n + seams_.size() + outer_.size());
    const double v0 = r.fat * r.width * r.length / (6 * b_.rows * b_.columns);
    for (unsigned it = 0; it < b_.sweeps; it++) {
      std::size_t next = 0;
      auto previous = p;
      report.last_correction = 0;
      auto correct = [&](std::size_t i, Vector delta) { p[i] = p[i] + delta; };
      auto project = [&](double value, double compliance, double weight) {
        auto& l = lambda[next++];
        auto alpha = compliance / (dt * dt);
        double dl = (-value - alpha * l) / (weight + alpha);
        l += dl;
        return dl;
      };
      for (std::size_t i = 0; i < n; i++) {
        for (auto axis : {rig::x, rig::y, rig::z}) {
          auto diff = p[i] - p[i + n] + rig::x * r.fat;
          double stiffness = area() * (axis == rig::x ? 320000. : 19000.);
          correct(i, axis * (w * project(dot(diff, axis), 1 / stiffness, w)));
        }
      }
      for (auto edge : seams_) {
        auto line = p[edge.a] - p[edge.b];
        double len = norm(line);
        if (!(len > 1.e-10))
          throw std::domain_error("Collapsed skin edge");
        auto dl = project(len - edge.length, 1. / 175, 2 * w);
        correct(edge.a, line * (dl * w / len));
        correct(edge.b, line * (-dl * w / len));
      }
      for (auto tet : outer_) {
        auto e = detail::edges(p, tet);
        auto [a, b, c] = e.cofactors();
        double factor = 1 / (6 * v0);
        std::array<Vector, 4> gradients{(a + b + c) * -factor, a * factor, b * factor, c * factor};
        double weight = 0;
        for (unsigned k = 0; k < 4; k++)
          if (tet[k] < n)
            weight += w * dot(gradients[k], gradients[k]);
        double dl = project(e.determinant() * factor - 1, 1 / (6000 * v0), weight);
        for (unsigned k = 0; k < 4; k++)
          if (tet[k] < n)
            correct(tet[k], gradients[k] * (w * dl));
      }
      for (std::size_t i = 0; i < n; i++) {
        auto [distance, normal] = detail::gap(p[i], d);
        if (distance < 0)
          correct(i, normal * (-distance));
        report.last_correction = std::max(report.last_correction, norm(p[i] - previous[i]));
      }
    }
    // Even if all vertices clear a convex obstacle a coarse triangle can cut through it.
    for (unsigned pass = 0; pass < 4; ++pass) {
      bool any = false;
      faces([&](auto ids, const auto& hit) {
        if (hit.gap >= -1.e-9)
          return;
        any = true;
        double sum = 0;
        for (double a : hit.a.weights)
          sum += a * a;
        for (auto [i, weight] : std::views::zip(ids, hit.a.weights))
          p[i] = p[i] + hit.normal * (-hit.gap * weight / sum);
      });
      if (!any)
        break;
    }
    faces([&](auto, const auto& hit) { report.penetration = std::max(report.penetration, -hit.gap); });
    for (auto t : outer_)
      report.fat.add(detail::edges(p, t).determinant() / 6, v0);
    for (std::size_t i = 0; i < n; i++) {
      state.velocity[i] = (p[i] - before[i]) * (1 / dt);
      auto diff = p[i] - p[n + i];
      report.slip = std::max(report.slip, std::hypot(diff.y, diff.z));
      for (auto v : {p[i], p[n + i]})
        report.penetration = std::max(report.penetration, -detail::gap(v, d).distance);
    }
  }

 public:
  explicit Patch(Model m)
      : model_(m), b_(budget(m.quality)), core_{b_.depth, b_.length, b_.width}, shell_{1, b_.rows, b_.columns},
        rest_(core_.size()), skin_rest_(shell_.size()), diagonal_(rest_.size()) {
    auto& r = m.region;
    auto& mat = m.material;
    for (double v : {r.depth, r.length, r.width, r.fat, r.base, mat.shear, mat.bulk, mat.fiber, mat.shortening})
      if (!(v > 0) || !std::isfinite(v))
        throw std::invalid_argument("Invalid tissue parameters");
    if (mat.shortening >= 1)
      throw std::invalid_argument("Invalid shortening");
    core_.each([&](auto v, unsigned i, unsigned j, unsigned k) {
      rest_[v] = {-.014 - r.depth * (1 - double(i) / b_.depth), r.base + r.length * j / b_.length,
                  r.width * (double(k) / b_.width - .5)};
    });
    insertion_ = core_.id(0, 0, b_.width / 2);
    slack_ = path(rest_, {}) * .99;
    core_.tetrahedra([&](auto t) {
      auto& e = elements_.emplace_back(t, rest_);
      for (unsigned k = 0; k < 4; k++)
        diagonal_[t[k]] += e.volume * (2 * mat.shear + mat.bulk + mat.fiber) * dot(e.gradients[k], e.gradients[k]);
    });
    shell_.each([&](auto v, unsigned i, unsigned j, unsigned k) {
      skin_rest_[v] = core_.sample(rest_, 0, double(j) / b_.rows, double(k) / b_.columns) - rig::x * (i ? 0 : r.fat);
      if (i)
        return;
      auto seam = [&](auto other) { seams_.push_back({v, other, norm(skin_rest_[v] - skin_rest_[other])}); };
      if (j)
        seam(shell_.id(0, j - 1, k));
      if (k)
        seam(shell_.id(0, j, k - 1));
      if (j && k)
        seam(shell_.id(0, j - 1, k - 1));
    });
    shell_.tetrahedra([&](auto t) { outer_.push_back(t); });
  }
  static Vector tibial_anchor() { return anchor; }
  const Model& model() const { return model_; }
  State initial() const { return {model_, rest_, skin_rest_, Points(shell_.id(1, 0, 0))}; }
  void validate(const State& state) const {
    if (state.key != model_ || state.muscle.size() != rest_.size() || state.skin.size() != skin_rest_.size() ||
        state.velocity.size() != shell_.id(1, 0, 0))
      throw std::invalid_argument("Incompatible tissue state");
    for (const auto* p : {&state.muscle, &state.skin, &state.velocity})
      if (!std::ranges::all_of(*p, geo::finite))
        throw std::invalid_argument("Non-finite tissue state");
  }
  void validate(const Loading& d) const {
    d.calf.validate();
    if (!(d.stretch >= -.1 && d.stretch <= .15 && d.activation >= 0 && d.activation <= 1))
      throw std::invalid_argument("Invalid tissue drive");
  }
  Potential evaluate(const State& state, const Loading& d) const {
    validate(state);
    validate(d);
    Points gradient(rest_.size());
    double value = energy(state.muscle, d, &gradient);
    if (!std::isfinite(value) || !std::ranges::all_of(gradient, geo::finite))
      throw std::domain_error("Invalid muscle potential");
    return {value, std::move(gradient)};
  }
  Report advance(State& state, const Loading& d) const {
    validate(state);
    validate(d);
    auto draft = state;
    Report report;
    muscle(draft.muscle, d, report);
    outer(draft, d, report);
    validate(draft);
    if (report.fat.inverted || report.muscle.inverted)
      throw std::domain_error(std::format("Rejected tissue step, minimum ratios {} and {}", report.muscle.minimum_ratio,
                                          report.fat.minimum_ratio));
    state = std::move(draft);
    return report;
  }
  Vector fascia(const State& state, double u, double v) const {
    validate(state);
    return core_.sample(state.muscle, 0, u, v);
  }
  Vector surface(const State& state, double u, double v) const {
    validate(state);
    return shell_.sample(state.skin, 0, u, v);
  }
  Surface render(const State& state, unsigned rows, unsigned columns) const {
    validate(state);
    if (!rows || !columns || rows > 4096 || columns > 4096)
      throw std::invalid_argument("Invalid surface sampling");
    Surface out{rows, columns, {}, {}};
    for (unsigned j = 0; j <= rows; j++)
      for (unsigned k = 0; k <= columns; k++) {
        auto i = out.vertices.size();
        out.vertices.push_back(shell_.sample(state.skin, 0, double(j) / rows, double(k) / columns));
        if (j && k) {
          out.triangles.push_back({i - columns - 2, i - columns - 1, i});
          out.triangles.push_back({i - columns - 2, i, i - 1});
        }
      }
    return out;
  }
};
} // namespace ib::tissue
export namespace ib::tissue {
struct Codec {
  static constexpr std::uint64_t schema = 1;
  using Values = std::tuple<State>;
  static void write(CheckpointWriter& out, const Values& values) {
    const auto& s = std::get<0>(values);
    auto [q, r, m, geometry, solver] = s.key;
    out.word(std::to_underlying(q));
    out.word(geometry);
    out.word(solver);
    for (auto a : {r.depth, r.length, r.width, r.base, r.fat, m.shear, m.bulk, m.fiber, m.shortening})
      out.real(a);
    for (auto points : {&s.muscle, &s.skin, &s.velocity}) {
      out.word(points->size());
      for (auto v : *points) {
        out.real(v.x);
        out.real(v.y);
        out.real(v.z);
      }
    }
  }
  static Values read(CheckpointReader& in) {
    auto index = in.word();
    if (index > std::to_underlying(Quality::final))
      throw std::invalid_argument("Invalid profile");
    Model model;
    model.quality = Quality(index);
    model.rest_revision = in.word();
    model.solver_revision = in.word();
    model.region = {in.real(), in.real(), in.real(), in.real(), in.real()};
    model.material = {in.real(), in.real(), in.real(), in.real()};
    auto b = budget(model.quality);
    auto read_points = [&](std::size_t n) {
      if (in.word() != n)
        throw std::invalid_argument("Unexpected tissue checkpoint size");
      Points out(n);
      for (auto& p : out) {
        p = {in.real(), in.real(), in.real()};
        if (!geo::finite(p))
          throw std::invalid_argument("Invalid checkpoint coordinates");
      }
      return out;
    };
    auto count = (b.rows + 1) * (b.columns + 1);
    return Values{State{model, read_points((b.depth + 1) * (b.length + 1) * (b.width + 1)), read_points(count * 2),
                        read_points(count)}};
  }
};
enum class Channel { tissue };
struct Sequence {
  std::shared_ptr<const Patch> patch;
  std::shared_ptr<const std::vector<Loading>> samples;
};
inline State advance(Step step, Previous<Channel::tissue, State> prior, const Sequence& sequence) {
  if (step.seconds_per_step != Rational(1, 120))
    throw std::invalid_argument("Unexpected tissue step");
  auto draft = prior.value;
  sequence.patch->advance(draft, sequence.samples->at(step.index.value - 1));
  return draft;
}
// Bind a fresh cache family on a structural edit, even for equal vertex counts.
class Study {
  using Track = Driver<Channel::tissue, advance>;
  using Cache = History<Codec, Track>;
  HistoryBudget limit_;
  Sequence sequence_;
  static Cache create(HistoryBudget limit, const Sequence& seq) {
    return make_history<Codec>(std::move(limit), Track{Rate(120), seq.patch->initial(), seq});
  }
  Cache history_;

 public:
  Study(Model key, std::vector<Loading> inputs, HistoryBudget limit)
      : limit_(std::move(limit)),
        sequence_{std::make_shared<const Patch>(key), std::make_shared<const std::vector<Loading>>(std::move(inputs))},
        history_(create(limit_, sequence_)) {}
  const Patch& patch() const { return *sequence_.patch; }
  void configure(Model key) {
    if (key == patch().model())
      return;
    Sequence next{std::make_shared<const Patch>(key), sequence_.samples};
    history_ = create(limit_, next);
    sequence_ = std::move(next);
  }
  auto seek(SceneTime t) const { return history_.seek(t); }
};
} // namespace ib::tissue
