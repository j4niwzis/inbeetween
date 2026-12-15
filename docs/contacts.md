# Contact queries

A finger can pass through a sheet and finish a step with a positive gap. Use the first impact to decide when to stop or split a proposed step. Use the end gap to assess a corrected pose. Queries leave motion and solver state unchanged.

## One step

Import `inbetween.collision`. In `ib::collision`, supply pairs of [proxy poses](geometry.md) at the start and end of the same simulation interval. The following code assumes that the solver owns the poses.

```cpp
Surface hand(hand_start, hand_end);
Surface thigh(thigh_start, thigh_end);
History history;
Policy policy{.004};
auto nearest = hand.closest(thigh, .5, policy.clearance);
auto trial = hand.against(thigh, policy);
// After the solver accepts the trial, publish its contact history.
history.update(trial, .01);
// On the next step, update both hierarchies before querying again.
hand.refit(hand_end, next_hand);
thigh.refit(thigh_end, next_thigh);
```

- A surface owns the two sets of triangle positions. The bounding volume hierarchy splits at the median along the largest spread of starting centroids. Each leaf encloses both endpoint triangles. Refitting visits parents after children. Replacing the immutable rest handle forces a rebuild. A topology change inside one step is invalid.
- Use distinct asset IDs for two surfaces. Pass the same object twice for self-contact. Each unordered self pair is tested once, excluding triangles with a shared vertex. Seam rules for separately indexed panels still require garment information.
- `closest` samples a fraction in [0, 1] and returns one nearest eligible pair even when the surfaces are apart. Equal distances use face IDs as a tie break. An empty result means there is no eligible pair.
- `against` returns the first impact per candidate pair in stable face-ID order. For the earliest event across a batch, minimize `impact.time` over the contacts. Convert a fraction t to seconds with start + t × step duration. The batch retains the input rest handles or the plane definition. Each feature contains the stable face ID and ordered vertex IDs. Each triangle witness carries the matching barycentric weights.
- A static plane has a unit normal n and offset h in metres. The allowed half-space satisfies n · x ≥ h + clearance. A plane witness is the projected point with zero weights and no triangle feature. The first crossing is the minimum over the three linear vertex heights.

## Distances and motion

For two sheets the normal points from B toward A. The signed gap equals the distance between witnesses minus the combined clearance. At coincidence the direction uses the preceding separation direction when available, otherwise B's winding. A negative gap measures overlap of the clearance layers. Zero-thickness sheets have no inside. For a solid plane the gap is the minimum signed vertex height minus clearance. In either case residual penetration at the proposed endpoint is max(0, −end.gap).

The triangle kernel checks both vertex projections, boundary segments, interior edge pairs and edges piercing faces. Each corner travels linearly between poses. The largest relative speed among all nine corner pairs bounds the speed of every pair of material points. An interval can be discarded when its sampled separation exceeds the maximum approach within it. A common separating direction at both endpoints also excludes the entire interval because projected corner trajectories are affine.

Search visits the earlier half first. The default spatial tolerance is 1e-8 m. A grazing result can be slightly early or represent a near miss within tolerance. The tolerance does not imply a uniform time error at low normal velocity. The default limit is 4,096 interval visits per pair and a maximum depth of 60. A refinement failure or a sampled collapsed triangle throws `Unresolved`. Discard the trial and subdivide or report the failing pair. This implementation uses double arithmetic. It does not certify curved trajectories, intermediate topology quality or exact roots.

## Persistent support

Use one `History` per ordered pair. Update once per accepted step, including empty batches. Keep trial history in the same draft as the simulation state. Transient crossings are visible in the batch even when they have separated by the end. Only endpoints within the release threshold of a reported impact join the active list.

IDs are monotonic within a history. A carry requires the same immutable input assets and clearance, identical or edge-adjacent supports on both sides, a normal dot product at least 0.95 by default and both witness displacements within the supplied world-space radius. The deterministic one-to-one match prefers unchanged faces, then smaller displacement. Save a nonnegative normal impulse with `impulse(id, value)`. A new ID starts at zero. Replacing either mesh, moving the plane or losing support expires the old impulse. The current representation stores one witness pair per face pair and keeps history in memory.

## Reproduction

```sh
cmake --build build/desktop --target collision_test
ctest --test-dir build/desktop -R '^collision$' --output-on-failure
```

The [tests](../tests/collision.cc) use small synthetic shapes with known answers. Coordinates below are in millimetres. Times are fractions of a step rounded to six decimals. No response was applied.

| Fixture | First time | Witness A | Witness B | End gap | Residual |
| --- | ---: | --- | --- | ---: | ---: |
| Fingertip against thigh patch | 0.400000 | (0, 0, 4) | (0, 0, 0) | 30 | 0 |
| Sole against floor | 0.750000 | (0, 0, 0) | (0, 0, 0) | −10 | 10 |
| Sliding cloth edges | 0.450000 | (13.5, 0, 2) | (13.5, 0, 0) | 18 | 0 |

An additional test removes the 4 mm fingertip clearance and checks crossing at 0.45. Isolated tangency, a grazing miss, separation, support transfer, normal reversal and rebuilding are tested separately. Five 16 × 16 pair sets compare the hierarchy with exhaustive calls to the same primitive kernels. Analytic cases independently check those kernels.

On the original arm fixture the test changes a diagnostic plane between queries and holds it fixed within each step. An independent scan of all 1,437,696 face intervals across 96 poses found the same 5,753 hits and first times as the hierarchy. That count includes repeated faces over time. This test measures query correctness on the existing mesh. It does not measure the anatomical accuracy of a crouch.
