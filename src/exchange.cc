// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.exchange;
import std;
export import inbetween.simulation;
export import inbetween.collision;

export namespace ib::exchange {
using geo::Vector;
struct Force {
  Vector value;
};
struct Impulse {
  Vector value;
};
inline Impulse integrate(Force force, Rational duration) {
  if (duration <= Rational{} || !finite(force.value))
    throw std::invalid_argument("Invalid force interval");
  auto j = force.value * duration.value();
  if (!finite(j))
    throw std::overflow_error("Non-finite integrated force");
  return {j};
}
struct Boundary {
  Vector velocity;
  double inverse_mass;
};
struct Clock {
  Rate rate;
  TimeMap local{};
  bool operator==(const Clock&) const = default;
};
struct Rules {
  double velocity_tolerance;
  unsigned max_sweeps;
};
struct Drive {};
struct Mutual {};
struct Influence {
  double feedback;
};
struct Lag {};
using Mode = std::variant<Drive, Mutual, Influence, Lag>;

struct Together {};
struct Inactive {};
enum class Phase { free, sticking, sliding };
struct Normal {
  Vector direction;
  double friction{};
};
using Constraint = std::variant<Together, Inactive, Normal>;

// A future crossing cannot be resolved by a velocity kick at the start
// of the full step. The caller must first advance to the impact boundary.
struct SplitRequired : std::domain_error {
  collision::Impact impact;
  explicit SplitRequired(collision::Impact hit)
      : std::domain_error("Split the proposed step at first contact"), impact(hit) {}
};
inline Constraint touching(const std::optional<collision::Impact>& hit, double friction = 0) {
  if (!hit)
    return Inactive{};
  if (hit->time != 0)
    throw SplitRequired(*hit);
  return Normal{hit->first.normal, friction};
}
struct Match {
  Constraint operator()(Step, const auto&, const auto&) const { return Together{}; }
};

template <auto Id, class Solver> struct Port {
  using Tag = Key<Id>;
  using Model = Solver;
  using State = typename Solver::State;
  Clock clock;
  Solver solver;
  State initial;
};
template <auto Id, class Solver> auto port(Clock clock, Solver solver, typename Solver::State initial) {
  return Port<Id, Solver>{clock, std::move(solver), std::move(initial)};
}
template <auto FromId, auto ToId, class Law> struct Link {
  using Source = Key<FromId>;
  using Target = Key<ToId>;
  Mode mode;
  Law law;
};
template <auto FromId, auto ToId, class Law = Match> auto link(Mode mode, Law law = {}) {
  return Link<FromId, ToId, Law>{mode, std::move(law)};
}

struct Route {
  std::size_t source, target;
  double feedback;
  bool lag;
};
struct Transfer {
  Route route{};
  Impulse on_source{}, on_target{};
  double driver_work{}, artistic_work{}, relative_work{};
  double residual{};
  unsigned sweeps{};
  Phase phase = Phase::free;
};
struct Failure : std::runtime_error {
  Step step;
  std::size_t edge;
  Transfer transfer;
  Failure(Step at, std::size_t i, Transfer report)
      : std::runtime_error(
            std::format("Exchange step {} failed at link {} (port {} to {}) after {} sweeps, residual {} m/s",
                        at.index.value, i, report.route.source, report.route.target, report.sweeps, report.residual)),
        step(at), edge(i), transfer(report) {}
};
} // namespace ib::exchange
namespace ib::exchange::detail {
template <class... Ports> struct Layout {
  template <class Tag> static consteval std::size_t slot() {
    constexpr std::array flags{std::same_as<Tag, typename Ports::Tag>...};
    static_assert(std::ranges::count(flags, true) == 1, "Expected exactly one solver for this port");
    return std::ranges::find(flags, true) - flags.begin();
  }
  template <class Edge> static constexpr auto source = slot<typename Edge::Source>();
  template <class Edge> static constexpr auto target = slot<typename Edge::Target>();
  template <class Edge> static constexpr Route route(const Edge& edge) {
    constexpr auto a = source<Edge>, b = target<Edge>;
    static_assert(a != b, "Use the solver's own state for internal feedback");
    auto weight = std::visit(
        [](auto mode) -> double {
          using M = decltype(mode);
          if constexpr (std::same_as<M, Influence>)
            return mode.feedback;
          else
            return std::same_as<M, Mutual> ? 1. : 0.;
        },
        edge.mode);
    if (!(weight >= 0 && weight <= 1))
      throw std::invalid_argument("Feedback must be in [0,1]");
    return {a, b, weight, std::holds_alternative<Lag>(edge.mode)};
  }
};
inline void validate(Boundary b) {
  if (!finite(b.velocity) || !std::isfinite(b.inverse_mass) || b.inverse_mass < 0)
    throw std::domain_error("Invalid solver boundary");
}
// Project the accumulated impulse. Clamping just the latest correction
// would let multiple sweeps spend the same friction budget repeatedly.
inline Vector contact_impulse(Normal law, Vector proposed) {
  const auto n = law.direction;
  const auto load = dot(proposed, n);
  if (load <= 0)
    return {};
  const auto normal = n * load;
  if (law.friction == 0)
    return normal;
  const auto tangent = proposed - normal;
  const auto magnitude = norm(tangent);
  const auto radius = law.friction * load;
  if (!std::isfinite(radius) || !std::isfinite(magnitude))
    throw std::overflow_error("Non-finite contact impulse");
  return magnitude <= radius ? proposed : normal + tangent * (radius / magnitude);
}
inline double residual(const Constraint& rule, Vector delta, Transfer& record, double mobility, double tolerance) {
  if (std::holds_alternative<Inactive>(rule))
    return 0;
  if (auto* normal = std::get_if<Normal>(&rule)) {
    auto speed = dot(delta, normal->direction);
    auto slip = norm(delta - normal->direction * speed);
    record.phase = speed < -tolerance ? Phase::free : (slip > tolerance ? Phase::sliding : Phase::sticking);
    // A sliding contact may have nonzero tangential velocity at convergence.
    // Test the projected fixed point in velocity units.
    const auto previous = record.on_target.value * mobility;
    return norm(contact_impulse(*normal, previous + delta) - previous);
  }
  return norm(delta);
}
inline void project(const Constraint& rule, Boundary& a, Boundary& b, Transfer& report) {
  if (std::holds_alternative<Inactive>(rule))
    return;
  const auto w = report.route.feedback;
  if (!b.inverse_mass || (w > 0 && !a.inverse_mass))
    throw std::domain_error("A prescribed boundary can only drive a one-way link");
  const auto effective = b.inverse_mass + w * a.inverse_mass;
  if (!std::isfinite(effective))
    throw std::overflow_error("Invalid effective inverse mass");
  const auto relative = a.velocity - b.velocity;
  auto j = Vector{relative.x / effective, relative.y / effective, relative.z / effective};
  if (auto* normal = std::get_if<Normal>(&rule)) {
    const auto prior = report.on_target.value;
    j = contact_impulse(*normal, prior + j) - prior;
  }
  const auto reaction = j * (-w);
  const auto da = reaction * a.inverse_mass, db = j * b.inverse_mass;
  const auto mid_a = a.velocity + da * .5, mid_b = b.velocity + db * .5;
  // Decompose the update into an internal pair and a compensating
  // impulse on the source. Midpoint work accounts for the exact change
  // in translational kinetic energy, including each iterative correction.
  const auto work = dot(mid_a, j) * (1 - w);
  if (w == 0)
    report.driver_work += work;
  else if (w < 1)
    report.artistic_work += work;
  report.relative_work += dot(mid_b - mid_a, j);
  report.on_source.value = report.on_source.value + reaction;
  report.on_target.value = report.on_target.value + j;
  a.velocity = a.velocity + da;
  b.velocity = b.velocity + db;
  validate(a);
  validate(b);
  if (!finite(report.on_source.value) || !finite(report.on_target.value) || !std::isfinite(report.relative_work) ||
      !std::isfinite(report.driver_work) || !std::isfinite(report.artistic_work))
    throw std::overflow_error("Non-finite impulse or work");
}
} // namespace ib::exchange::detail
export namespace ib::exchange {
// A port graph is small and fixed for the lifetime of a binding. Compute
// reachability once, then order the mutually reachable components.
template <std::size_t N, std::size_t M> class Plan {
  std::array<Route, M> routes_;
  std::array<std::size_t, N> rank_{};
  std::array<bool, N> cyclic_{};
  std::size_t count_{};
  Rules rules_;

 public:
  constexpr Plan(std::array<Route, M> routes, Rules rules) : routes_(routes), rules_(rules) {
    if (!(rules.velocity_tolerance > 0 && rules.velocity_tolerance <= std::numeric_limits<double>::max()))
      throw std::invalid_argument("Expected a finite positive velocity tolerance");
    std::array<std::array<bool, N>, N> reaches{};
    constexpr auto slots = std::views::iota(std::size_t{}, N);
    for (auto i : slots)
      reaches[i][i] = true;
    for (auto [a, b, w, lag] : routes_) {
      if (a >= N || b >= N || a == b || !(w >= 0 && w <= 1) || (lag && w != 0))
        throw std::invalid_argument("Invalid exchange route");
      if (!lag)
        reaches[a][b] = true;
      if (w > 0)
        reaches[b][a] = true;
    }
    for (auto k : slots)
      for (auto i : slots)
        if (reaches[i][k])
          for (auto j : slots)
            reaches[i][j] |= reaches[k][j];
    rank_.fill(N);
    for (auto remaining = N; remaining;) {
      auto ready = [&](auto i) {
        if (rank_[i] != N)
          return false;
        for (auto j : slots)
          if (rank_[j] == N && reaches[j][i] && !reaches[i][j])
            return false;
        return true;
      };
      const auto root = *std::ranges::find_if(slots, ready);
      for (auto j : slots)
        if (reaches[root][j] && reaches[j][root]) {
          rank_[j] = count_;
          --remaining;
          if (j != root) {
            cyclic_[count_] = true;
            if (!rules.max_sweeps)
              throw std::invalid_argument(
                  std::format("Feedback on ports {} and {} requires an iteration limit", root, j));
          }
        }
      ++count_;
    }
  }
  constexpr auto component(std::size_t port) const { return rank_.at(port); }
  constexpr bool feedback(std::size_t port) const { return cyclic_[component(port)]; }
  constexpr double tolerance() const { return rules_.velocity_tolerance; }
  using Boundaries = std::array<Boundary, N>;
  using Report = std::array<Transfer, M>;
  Report solve(Step step, Boundaries& predicted, const Boundaries& prior,
               const std::array<Constraint, M>& constraints) const {
    Report result{};
    auto draft = predicted;
    for (auto b : draft)
      detail::validate(b);
    for (auto b : prior)
      detail::validate(b);
    constexpr auto edges = std::views::iota(std::size_t{}, M);
    for (auto i : edges) {
      result[i].route = routes_[i];
      if (auto* normal = std::get_if<Normal>(&constraints[i])) {
        if (!finite(normal->direction) || std::abs(norm(normal->direction) - 1) > 1.e-12)
          throw std::invalid_argument("Expected a unit normal");
        if (!std::isfinite(normal->friction) || normal->friction < 0)
          throw std::invalid_argument("Invalid friction coefficient");
      }
    }
    for (auto k : std::views::iota(std::size_t{}, count_)) {
      auto local = edges | std::views::filter([&](auto i) { return rank_[routes_[i].target] == k; });
      const unsigned limit = std::max(1u, rules_.max_sweeps);
      for (unsigned iteration = 0; iteration < limit; ++iteration) {
        for (auto i : local) {
          auto [a, b, w, lag] = routes_[i];
          auto delayed = prior[a];
          detail::project(constraints[i], lag ? delayed : draft[a], draft[b], result[i]);
          ++result[i].sweeps;
        }
        // Check the whole component after the sweep. Checking immediately
        // after each projection would mask conflicting downstream updates.
        std::optional<std::size_t> worst;
        for (auto i : local) {
          auto [a, b, w, lag] = routes_[i];
          auto delta = (lag ? prior[a] : draft[a]).velocity - draft[b].velocity;
          auto r = detail::residual(constraints[i], delta, result[i], draft[b].inverse_mass + w * draft[a].inverse_mass,
                                    rules_.velocity_tolerance);
          if (!std::isfinite(r))
            throw std::domain_error("Non-finite exchange residual");
          result[i].residual = r;
          if (r > rules_.velocity_tolerance && (!worst || r > result[*worst].residual))
            worst = i;
        }
        if (!worst)
          break;
        if (iteration + 1 == limit)
          throw Failure(step, *worst, result[*worst]);
      }
    }
    predicted = draft;
    return result;
  }
};
} // namespace ib::exchange
export namespace ib::exchange {
template <class Ports, class Edges> class Network;
template <class... Ports, class... Edges> class Network<std::tuple<Ports...>, std::tuple<Edges...>> {
  using Layout = detail::Layout<Ports...>;
  using Schedule = Plan<sizeof...(Ports), sizeof...(Edges)>;
  using Values = std::tuple<typename Ports::State...>;
  Clock clock_;
  std::tuple<typename Ports::Model...> models_;
  std::tuple<Edges...> links_;
  Schedule plan_;
  static constexpr auto indices = std::index_sequence_for<Ports...>{};

  template <std::size_t... I> auto boundaries(const Values& values, std::index_sequence<I...>) const {
    return typename Schedule::Boundaries{std::get<I>(models_).boundary(std::get<I>(values))...};
  }
  template <std::size_t... I> Values predict(Step step, const Values& prior, std::index_sequence<I...>) const {
    return {std::get<I>(models_).predict(step, std::get<I>(prior))...};
  }
  template <class Edge>
  Constraint evaluate(const Edge& edge, Step step, const Values& old, const Values& predicted) const {
    const auto& input = std::holds_alternative<Lag>(edge.mode) ? old : predicted;
    return edge.law(step, std::get<Layout::template source<Edge>>(input),
                    std::get<Layout::template target<Edge>>(predicted));
  }

 public:
  static constexpr std::array<std::uint64_t, sizeof...(Ports)> schemas{Ports::Model::schema...};
  struct State {
    Values values;
    typename Schedule::Report transfers{};
    template <auto Id> const auto& get() const& { return std::get<Layout::template slot<Key<Id>>()>(values); }
  };
  Network(Rules rules, std::tuple<Ports...>& ports, Edges... edges)
      : clock_(std::get<0>(ports).clock),
        models_(std::apply([](auto&... p) { return std::tuple{std::move(p.solver)...}; }, ports)),
        links_(std::move(edges)...),
        plan_(std::apply([](const auto&... e) { return std::array{Layout::route(e)...}; }, links_), rules) {
    static_assert(((Layout::template slot<typename Ports::Tag>() < sizeof...(Ports)) && ...));
    std::size_t i = 0;
    auto check = [&](Clock c) {
      if (c.local.scale <= Rational{})
        throw std::invalid_argument(std::format("Frozen or reversed solver clock on port {}", i));
      if (c != clock_)
        throw std::invalid_argument(std::format("Unsynchronized clocks on ports 0 and {}", i));
      ++i;
    };
    std::apply([&](const auto&... p) { (check(p.clock), ...); }, ports);
  }
  Rate rate() const { return clock_.rate; }
  const Schedule& plan() const& { return plan_; }
  State advance(Step scene, const State& old) const {
    if (scene.seconds_per_step != Rational(1) / clock_.rate.hz() || scene.time != step_time(scene.index, rate()))
      throw std::invalid_argument("Unexpected scheduler interval");
    Step step{clock_.local(scene.time), scene.index, scene.seconds_per_step * clock_.local.scale};
    const auto prior = boundaries(old.values, indices);
    State candidate{predict(step, old.values, indices)};
    auto solved = boundaries(candidate.values, indices);
    auto constraints = std::apply(
        [&](const auto&... e) { return std::array{evaluate(e, step, old.values, candidate.values)...}; }, links_);
    candidate.transfers = plan_.solve(step, solved, prior, constraints);
    // Iterations modify boundary velocities only. Each solver receives one
    // integrated impulse and advances its state exactly once per accepted tick.
    std::array<Impulse, sizeof...(Ports)> total{};
    for (const auto& t : candidate.transfers) {
      auto& a = total[t.route.source].value;
      auto& b = total[t.route.target].value;
      a = a + t.on_source.value;
      b = b + t.on_target.value;
    }
    typename Schedule::Boundaries accepted{};
    auto finish = [&]<std::size_t I>() {
      auto& value = std::get<I>(candidate.values);
      const auto& model = std::get<I>(models_);
      if (!finite(total[I].value))
        throw std::overflow_error("Non-finite total impulse");
      model.correct(step, value, total[I]);
      model.validate(value);
      accepted[I] = model.boundary(value);
      const auto& actual = accepted[I];
      detail::validate(actual);
      if (norm(actual.velocity - solved[I].velocity) > plan_.tolerance())
        throw std::domain_error(std::format("Solver {} rejected the boundary correction", I));
    };
    [&]<std::size_t... I>(std::index_sequence<I...>) { (finish.template operator()<I>(), ...); }(indices);
    // Two individually acceptable rounding errors can add up across an edge.
    for (auto [i, t] : std::views::zip(std::views::iota(std::size_t{}), candidate.transfers)) {
      const auto& route = t.route;
      const auto& a = (route.lag ? prior : accepted)[route.source];
      t.residual =
          detail::residual(constraints[i], a.velocity - accepted[route.target].velocity, t,
                           accepted[route.target].inverse_mass + route.feedback * a.inverse_mass, plan_.tolerance());
      if (!(t.residual <= plan_.tolerance()))
        throw Failure(step, i, t);
    }
    return candidate;
  }
};

template <auto Id, class System> struct Cluster {
  using Output = From<Id, typename System::State>;
  using Dependencies = Inputs<>;
  Rate rate;
  typename System::State initial;
  System system;
  // Simulation owns its binding after the temporary cluster is destroyed.
  System binding() const { return system; }
  static typename System::State run(const System& system, Step step, const typename System::State& old, const auto&) {
    return system.advance(step, old);
  }
};
template <auto Id, class... Ports, class... Edges>
  requires(sizeof...(Ports) > 0 && sizeof...(Edges) > 0)
auto cluster(Rules rules, std::tuple<Ports...> ports, Edges... edges) {
  using System = Network<std::tuple<Ports...>, std::tuple<Edges...>>;
  System system(rules, ports, std::move(edges)...);
  auto values =
      std::apply([](auto&... p) { return std::tuple<typename Ports::State...>{std::move(p.initial)...}; }, ports);
  return Cluster<Id, System>{system.rate(), {std::move(values)}, std::move(system)};
}
} // namespace ib::exchange
export namespace ib::exchange {
// Reference solver for a translating point with constant external force.
struct Particle {
  static constexpr std::uint64_t schema = 1;
  struct State {
    Vector position{}, velocity{};
    bool operator==(const State&) const = default;
  };
  double mass;
  Force force{};
  void validate(const State& state) const {
    if (!(mass > 0) || !std::isfinite(mass) || !finite(state.position) || !finite(state.velocity))
      throw std::domain_error("Invalid particle");
  }
  Boundary boundary(const State& state) const {
    validate(state);
    return {state.velocity, 1 / mass};
  }
  State predict(Step step, State state) const {
    state.velocity = state.velocity + integrate(force, step.seconds_per_step).value * (1 / mass);
    return state;
  }
  void correct(Step step, State& state, Impulse j) const {
    state.velocity = state.velocity + j.value * (1 / mass);
    state.position = state.position + state.velocity * step.seconds_per_step.value();
  }
};
} // namespace ib::exchange
