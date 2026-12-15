# Pose priorities and friction

The two-link fixture solves a single 3D pose at a fixed root. Its middle joint can swivel around the root-to-tip axis. Use the same timed support rule for geometric clearance and for the [exchange solver](exchange.md). The geometry and velocity solves have separate inputs and outputs.

## Pinning a wrist

```cpp
import std;
import inbetween.constraints;

int main() {
  using namespace ib;
  using namespace ib::constraints;
  Chain arm{{{1}, {.28}}, {{2}, {.25}}, {{3}, {0}, {2.1}}};
  Interval hold{{Rational(2, 120)}, {Rational(3, 120)}};
  Program plan(arm, {
      {{4}, hold, Plant{{0, 0, 0}}},
      {{5}, hold, Support{{{70, 1}, {0, 0, 1}, 0}, .5}},
      {{6}, hold, Silhouette{{.1, .2, .15}, 1, {.01}}}
  });
  for (double height : {.40, .61}) {
    try {
      auto result = plan.solve(hold, {{0, 0, height}, {}, {0, 1, 0}});
      std::cout << result.pose.tip.z << '\n';
    } catch (const Conflict& blocked) {
      std::cout << blocked.what() << '\n';
    }
  }
}
```

At 40 cm the tip stays at the origin. At 61 cm even a straight arm falls 8 cm short. The error identifies the interval, constraint 4 and its residual in metres. The failed solve provides a diagnostic `witness`. Only a successful `Solution` is suitable for publication. Let `Conflict` propagate out of a simulation update so the scheduler keeps the last committed pose.

## Compiling constraints

Give every bone, limit and authored row a unique ID. Windows are half-open in rational scene time. A step crossing an edit or phase boundary raises `SplitAt` with the earliest interior cut. Adjacent windows can share an endpoint. Only one anchor and one support plane may be active at a time. Overlapping windows of either kind are rejected at construction.

| Tier | Rule | Tested quantity |
| --- | --- | --- |
| Required | Bone lengths, bend limits and an active `Plant` | Absolute deviations in metres or radians |
| Unilateral | `Support` | Tip penetration into a forbidden half-space in metres |
| Reach | `Reach` | Distance to a desired tip in metres |
| Comfort | `Comfort` | Distance to a preferred joint position in metres |
| Artistic | `Silhouette` | Distance to a world-space joint guide in metres |

Required and unilateral violations beyond their tolerances block publication. For an incompatible anchor and plane, the diagnostic pose stays on the allowed side whenever possible and reports the unmet pin. An unreachable plane also generates a violation. Each residual retains its physical magnitude and scale. Soft errors larger than their scale are marked relaxed.

Rows are reduced in tier and stable ID order. A tier minimizes the sum of weighted squared distances divided by each scale squared. Its unconstrained optimum is a centroid with coefficients proportional to weight divided by scale squared. The centroid is computed with rescaled log weights. A lower tier can only use freedom left by a higher one. A pinned tip overrides reach. Without a pin or reach, the request supplies a free tip. Soft goals are pose preferences with no time-dependent spring law.

## Geometry

Zero bend means full extension. With lengths a and b the tip distance at bend θ is √((a − b)² + 4ab cos²(θ/2)). The two limits bound a spherical shell. Project the requested tip onto it. If this crosses the support plane, project onto the annulus where the plane intersects the shell.

The joint lies on the intersection of two spheres around the root and tip. Project the comfort centroid onto that circle. If this leaves the swivel undetermined, use the artistic centroid, then the requested pole direction and finally a deterministic perpendicular. Equal lengths at a fully folded coincident tip give a sphere of feasible joints. A fixed straight bend has zero circle radius. Reconstruct the radius from the limit angle at a bound to avoid spurious flexion from rounding.

## Friction

`Program::contact` evaluates the active plane against a swept triangle in world metres. Outside its window it returns `Inactive`. At an initial hit it returns a normal with the plane's friction coefficient. A later impact raises `exchange::SplitRequired` with the first hit for subdivision. See [contact queries](contacts.md) for sign conventions.

Each sweep first clamps the accumulated normal impulse to a nonnegative load. The tangential impulse is projected onto the disk of radius μ times that load. Both use the same isotropic inverse mass. The convergence check measures the change after reprojecting in velocity units. Sliding at the friction limit is compatible with a nonzero slip speed.

`Transfer::phase` reports free, sticking or sliding at the solver velocity tolerance. A separating point receives no attractive impulse. The coefficient defaults to zero. This model uses one coefficient for both static and sliding contact. The [fixture](../tests/constraints.cc) uses a 2 kg point, 2 N·s normal impulse per step and μ = 0.5. Starting at 1.5 m/s, tangential speed falls to 1, then 0.5, then zero. The fourth step stays at rest and the fifth has no support.

## Checks

```sh
cmake --build build/desktop --target constraints_test exchange_test
ctest --test-dir build/desktop -R '^(constraints|exchange)$' --output-on-failure
```

The test compares pose and diagnostic fields with exact equality over 720 orderings and exercises 8,000 locked bends. It checks an impossible pin inside the scheduler, floor clearance, sliding on an oblique plane and impulse balance. The chain is a geometric test fixture with one bend limit. Full-body anatomy, contact patches and motion optimization across intervals remain separate stages.
