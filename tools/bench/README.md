# Compiling the bend expression

[The sample](../../src/bend.cc) uses one expression inside the existing renderer.
The input ports carry the frame number and the amplitude multiplier. The default
multiplier is 1. At frame 44, the values 0, 0.5 and 1 give 8°, 68.5° and 129°.
The editor still uses its own keyframes whenever the user sets any.

## What executes when

1. A `consteval` builder checks port identities and operation signatures. A
   `Value<T>` refers to its builder. Passing it to another builder is an error.
2. `call` evaluates a function immediately when every operand is a literal.
   The sample folds the difference of the two limits into 121°. With dynamic
   operands the builder emits a typed instruction and returns a slot.
   Use `defer` for a runtime function even when all its arguments are literals.
3. `finish` walks backwards from one output and keeps only reachable instructions.
   The instruction array uses an opcode and a union of typed arguments. Input
   slots and instruction slots are distinct. Values become available in emission
   order, so this pass needs no graph sort.
4. `Executor<plan>` expands the live instructions into typed calls. The sample
   computes the cycle phase once, scales the amplitude, evaluates two ramps
   and combines them. A second consumer of the same handle uses its first result.
   Separate calls with equal arguments remain separate.

All operations must be safe to drop when their result is unused. Constant folding
is eager, so even a discarded literal expression must be valid at compile time.
No analysis looks inside an opaque user function. The [tests](../../tests/expression.cc)
include user records, a runtime-only function, two dead instructions, one shared
result, constant output, pass-through and real rendered frames.

## Scope

The operation registry and the instruction capacity are declared per expression.
The capacity counts emitted instructions before pruning. Use small trivially
copyable operands or handles. The executor generates a step for each live call.
Large expressions can still hit compiler limits. This prototype does not schedule
stateful simulations, perform cross-frame caching or generate GPU kernels.
The outer renderer retains its own mesh and camera caches.

## Reproduce the comparison

On Linux x86-64, select Clang and its matching libc++ module source. Run from
the repository root. The script builds separate module files under
`build/bench-bend` without fetching the UI dependencies.

```sh
CXX=clang++ python3 tools/bench/measure.py --std /path/to/libc++/v1/std.cppm --runs 9
```

The script prebuilds the shared modules, measures the expression library once,
warms each case, then alternates the order of the two rebuilds. Each sample
includes producing a module interface and compiling that interface to an object.
Peak RSS is the larger of those two compiler invocations. The timing excludes
linking, the renderer and the separate assembly probe. Clang emits both probe
functions into `build/bench-bend/probe.s` using the same options. Inspect that
file for instruction scheduling and registers. The counts are static and do
not measure frame time.

A reference run on x86-64 with Clang 22.1.8, libc++ and `-std=c++26 -O3` gave
the following medians over nine runs. The project targets Clang 23 or newer.
The benchmark used the locally available native Clang with libc++.

| Module | Rebuild | Peak RSS | Probe instructions | Calls | Jumps |
| --- | ---: | ---: | ---: | ---: | ---: |
| Direct formula | 84.0 ms | 111.4 MiB | 57 | 0 | 2 |
| Compiled expression | 217.0 ms | 139.3 MiB | 57 | 0 | 2 |

The separate library build took 235.5 ms and 147.3 MiB. Both probes contain the
constant 121 and two conditional jumps in the ramps. The order of instructions
differs. The final stress case compiles one chain of 256 dependent calls to
assembly. That single compile took 1.46 s and 197.5 MiB.
