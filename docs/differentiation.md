# Differentiating tensor residuals

A recording captures one evaluation at fixed inputs. It supports repeated directional and reverse products without constructing a dense Jacobian. Record again after changing the parameter values. Use `double` for fitting and verification.

## A moving endpoint

```cpp
import std;
import inbetween.differentiation;

int main() {
  using namespace ib;
  using namespace ib::tensor;
  using Scalar = Tensor<double>;
  ad::Tape<double> tape;
  auto length = tape.parameter({1}, Scalar({}, {.25}));
  auto clock = tape.time({2}, {Rational(1, 4)}, TimeMap{{Rational(1, 8)}, Rational(2)});
  auto angle_sine = tape.apply({10}, ad::Sine{}, clock.value);
  auto y = tape.record(contract<>(length.value, angle_sine));
  Scalar one({}, {1});
  std::cout << y.data()[0] << ' '
            << tape.jvp(y, length, one).data()[0] << ' '
            << tape.vjp(y, length, one).data()[0] << ' '
            << tape.velocity(y).data()[0] << '\n';
}
```

Here the angle advances by one radian per local second. The local sample time is 0.625 s. The first number is the vertical coordinate in metres. The two middle numbers are the derivative with respect to length. The last is the velocity in metres per scene second. The clock scale enters the velocity even when the offset is nonzero.

- `jvp(y, x, v)` returns Jv with the axes of y. Supply the axes and dynamic extents of x.
- `vjp(y, x, u)` returns Jᵀu with the axes of x. Supply the axes and dynamic extents of y.
- `velocity(y, clock)` follows one recorded clock. `velocity(y)` shifts all scene samples together and adds the contributions. Each sample stores the source time, rational map and local time. Negative scale reverses the sign. Zero scale freezes a smooth branch. Parameter derivatives remain available during a freeze.

## Recording and shapes

Input tensors are copied at recording time. A parameter or clock needs a unique source ID within the tape. A constant can supply a factor without becoming a derivative source. Handles carry their named axes and reference the owning tape. Keep the tape alive, and follow the regular borrowing rules for lvalues in lazy tensor expressions. Use `.tensor()` to make an independent copy. One tape is for one thread.

Pass handles to the regular `contract` builder. Recording the inner contraction separately creates a materialized node. Recording the whole tree preserves eligible two-node fusion. A fused pair uses the existing primal kernel and one derivative instruction with the producer's reduction strides and the side operand's broadcast strides. Derivatives use scalar prefix and suffix products, including at zero factors. Repeated inputs and broadcast axes accumulate by addition. A fused derivative can round differently from a materialized derivative.

`apply` records a scalar operation element by element on tensors with identical axes and shape. A functor can supply `partials(x...)` returning an array in argument order. Use `ad::WithPartials{fn, rule}` to add partials to an existing callable. For example, the derivative of atan(x) is 1 / (1 + x²). The [tests](../tests/differentiation.cc) exercise both forms, including a smooth joint penalty.

## Events and missing rules

Only nodes on a path from the requested source to the output participate. An entirely independent source gives a zero product. An opaque operation on a participating path throws `ad::Unavailable` with its operation ID, source ID, reason and element index. This happens even with a zero seed. Other independent branches can still be differentiated.

`ad::Clamp` has slope one in the interior and zero outside. At either bound it reports an event. Custom operations can return an optional event from `event(x...)`. At a timeline cut, contact switch or active-set change, pass the affected value through `tape.discontinuity(id, event, value)` and use the returned handle downstream. The caller must identify such switches. A flagged element currently blocks the whole tensor product on that path. There is no automatic differentiation through the contact or pose solvers.

## Verification and storage

```sh
cmake --build build/desktop --target differentiation_test
ctest --test-dir build/desktop -R '^differentiation$' --output-on-failure
```

The test compares double-precision wrist transforms, matrix blending, skinning and a smooth residual against independent central differences at steps from 1e-3 to 1e-6. It verifies the adjoint identity ⟨Jv,u⟩ = ⟨v,Jᵀu⟩. A separate float case exercises the four-component kernel. A planar two-angle Newton test fits an initially displaced wrist in five updates from a nonsingular pose. This fixture has no active limits or contact switches.

For seven vertices and three bones, recording two contractions retained 1,896 bytes of primal values. Fusion retained 1,000 bytes by dropping the 7 × 4 × 4 double buffer. The table covers a separate 32-sample least-squares fit. Starting at 0.16 m, the recovered segment length was 0.249999999979 m after 32 updates. Each update records 13 nodes and runs one reverse product.

| Target | Values (B) | Local partials (B) | Layout (B) | Retained (B) | Reverse workspace (B) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Linux x86-64 | 2,336 | 1,552 | 2,784 | 6,672 | 1,421 |
| WebAssembly | 2,336 | 1,552 | 1,648 | 5,536 | 1,257 |

`usage()` measures recording buffer capacities, including node slots, parent lists and stride data. Workspace counts the last derivative pass's reachability flags, work vectors and largest product scratch arrays. It excludes returned tensor storage, stack frames, allocator overhead and primal construction temporaries. These figures depend on the toolchain and pointer width. Workspace is allocated per query and recorded values stay resident until the tape is destroyed.
