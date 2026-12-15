# Solver exchange

A cluster is one scheduled group with several typed ports. Each port holds a solver and an initial state. The outer simulation owns the clock and publishes all results at an instant together. The cluster solves its internal feedback before returning a candidate.

## A two-body example

```cpp
import std;
import inbetween.exchange;

enum class Id { wrist, cuff, pair };

int main() {
  using namespace ib;
  using namespace ib::exchange;
  using enum Id;
  Clock tick{Rate(120)};
  auto group = cluster<pair>(
      Rules{1.e-11, 64},
      std::tuple{port<wrist>(tick, Particle{2}, {{}, {3, 0, 0}}),
                 port<cuff>(tick, Particle{1}, {{}, {-1, 0, 0}})},
      link<wrist, cuff>(Influence{.5}));
  Simulation scene(group);
  auto pin = scene.advance_to({Rational(1, 120)});
  const auto& state = pin.get().get<pair>();
  std::cout << state.get<wrist>().velocity.x << ' '
            << state.transfers[0].artistic_work << '\n';
}
```

This prints `2.2 4.16`. These are illustrative masses and velocities. The example uses one translating point for each object. The default link matches velocity in three dimensions. It preserves an existing offset when both points use the same integrator. It does not repair initial position errors.

## Influence and units

The source has velocity u and inverse mass a. The target has velocity v and inverse mass b. The weight w sets the fraction of reaction reaching the source. One velocity correction transfers J = (u − v) / (b + wa) to the target and −wJ to the source.

| Link | Source sample | Feedback | Effect |
| --- | --- | ---: | --- |
| `Drive{}` or `Influence{0}` | Current | 0 | Target follows. Source receives no reaction. |
| `Lag{}` | Previous committed state, starting with the explicit initial state | 0 | Delays the dependency by one tick. |
| `Mutual{}` or `Influence{1}` | Current | 1 | Impulses are equal and opposite. |
| `Influence{w}`, 0 < w < 1 | Current | w | The source receives a partial reaction. |

Lengths are in metres, time in local seconds and mass in kilograms. Integrate a `Force` in newtons over the local step exactly once to obtain an `Impulse` in N·s. Boundary sweeps use impulses directly. At the end each solver receives the sum of its corrections once.

Each link records impulses, residual speed, sweep count and three work terms in joules. For each correction let U and V be the average pre/post velocities of source and target. The internal pair contributes (V − U) · J to `relative_work`. Compensating the missing source reaction contributes (1 − w) U · J. This is `driver_work` at zero feedback and `artistic_work` at partial feedback. At full feedback both external terms vanish. The sum equals the kinetic energy change due to exchange for translating particles. It excludes forces applied during prediction. Matching velocities can dissipate energy even when total momentum is conserved.

## Implementing a port

Provide a model with a value-semantic `State`, a static integer `schema` and four const operations. The network exposes schema numbers in port order. The scene codec owns serialization.

1. `predict(Step, const State&)` returns a candidate after local loads. The step gives the end time, scheduler tick and local duration.
2. `boundary(const State&)` returns a velocity and a finite nonnegative scalar inverse mass. A prescribed trajectory uses zero and can only be an active one-way source.
3. `correct(Step, State&, Impulse)` applies the accumulated impulse to the candidate and finishes the local advance.
4. `validate(const State&)` throws if the resulting state is invalid. The coordinator checks actual velocities against the boundary solution, then recomputes all link residuals after rounding.

State must be independent of prior mutable storage. Keep models and laws free of external side effects. An exception discards the candidate and all other drafts at that scheduler instant. Earlier publications remain valid.

A custom link law receives the local step and the two predicted states, using the previous source for a lag. It returns `Together`, `Inactive` or `Normal`. The selection is frozen for the solve. For a frictionless normal directed from source to target, the accumulated scalar impulse is clamped at zero. Separating motion is allowed. Tangential motion passes through. With a [collision query](contacts.md), use the target as surface A and the source as B. The `touching` adapter accepts an initial contact. A later impact raises `SplitRequired` with the witness data and time fraction. For [Coulomb friction](constraints.md), pass a coefficient as the second argument to `touching`. Automatic subdivision and general position correction remain separate work.

## Scheduling and failure

Ports in one cluster must agree on rate, local offset and positive time scale. Read reversed or frozen animation upstream when needed. The cluster rejects incompatible clocks before stepping. Independent groups can still run at different rates.

The plan computes mutual reachability once from the declared edges. A nonzero feedback link adds a reverse edge. A lag adds no current dependency. Components run in topological order, with port order breaking ties and link declaration order inside each sweep. Each feedback component requires an explicit positive sweep limit. All components use the same finite positive velocity tolerance in m/s. A zero limit permits one pass only on acyclic graphs.

Each complete sweep checks the worst remaining speed error. A `Failure` carries the step, failing edge, both port slots and the transfer report. An incompatible clock or missing iteration policy fails during construction. A user solver exception also aborts publication.

## Verification

Run the [exchange tests](../tests/exchange.cc) with the native target or the WebAssembly build.

```sh
cmake --build build/desktop --target exchange_test
ctest --test-dir build/desktop -R '^exchange$' --output-on-failure
```

The tests use an absolute comparison tolerance of 1e-10 in the stated units and a convergence threshold of 1e-11 m/s. The two-body case checks ±8/3 N·s at full feedback and 4.16 J of artistic work at half feedback. A three-body chain converges in 20 sweeps. With only one sweep it fails at the second tick with a 0.75 m/s residual and leaves the previous snapshot unchanged. A constant 6 N load transfers 2 N·s to the follower over one second at 30, 120 and 240 Hz. A floor fixture tests approach, rest, separation and a crossing at 6% of the proposed step.
