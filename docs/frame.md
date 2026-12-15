# Planning a frame

`import inbetween.frame;` brings in the typed graph ports, snapshot store and CPU executor. The sample renderer uses one `FrameGraph` per viewport. Its pose is shared by the camera, surface and draw nodes. It retains the camera and mesh across changes to the overlay. The original `Pipeline` API remains available for serial graphs that retain every output.

## Updating a resource

```cpp
import std;
import inbetween.frame;
using namespace ib;

using Positions = Blocks<float, 512>;
struct Scene {
  Positions x;
  float zoom;
};
Publisher<Scene> scene({Positions(std::vector<float>(1024, 1.f)), 2.f});

auto zoom_in() {
  return scene.modify([](Scene& draft) {
    draft.x.modify(511, 2, [](std::size_t, float x) { return x + 1; });
    draft.zoom = 3;
  });
}
```

A handle from `scene.acquire()` pins one complete version. The writer copies the state, runs the edit and publishes only on success. A separate writer mutex serializes edits, so a reader can still acquire the old version while the writer prepares the new one. Do not call `modify` recursively on the same publisher. State fields must have value semantics or immutable shared ownership. Mutable external objects behind pointers would bypass the snapshot guarantee.

The example edits the last element of block zero and the first element of block one. Only touched blocks copy element storage. Copying a resource still copies its table of block handles. Each changed block has a new identity, even if an edit writes back the same values. Identity comparisons distinguish edits on separate branches with equal revision numbers. Empty range edits leave the resource revision unchanged. Each successful publisher transaction advances the scene revision.

## Scheduling

```cpp
enum class Port { vertices, zoom, total, image };
float sum(From<Port::vertices, Positions::Block> input) {
  const auto& x = input.value.values();
  return std::accumulate(x.begin(), x.end(), 0.f);
}
float project(From<Port::total, float> value, From<Port::zoom, float> factor) {
  return value.value * factor.value;
}
using Graph = FrameGraph<
    Inputs<From<Port::vertices, Positions::Block>, From<Port::zoom, float>>,
    Store<Node<Port::total, sum>, Lifetime::retain>, Node<Port::image, project>>;

void update(Graph& graph, SnapshotHandle<Scene> snapshot) {
  graph.evaluate(snapshot, [](const Scene& s) { return s.x.count(); },
                 [](const Scene& s, std::size_t i) { return std::tie(s.x.block(i), s.zoom); });
}
```

Each row has its own cache and typed storage. Use a row per independent block or a single row for a whole mesh. The binding returns the input values in declaration order. References used by the binder must remain valid until the inputs are copied. For an operation reading adjacent blocks, bind those blocks too. Global reductions need a separate graph or a whole-resource input. The executor does not infer nonlocal reads from the function body.

The planner computes a wave for each operation and the last wave that reads each result. A wave finishes before the next starts. A slot can be reused only for an identical C++ type whose first write comes strictly after the last read. `Graph::layout` exposes levels, last reads, retention flags and physical slot indices in node declaration order. The slots are typed objects. A vector's backing allocation can grow at runtime. There is no global byte budget.

| Policy | Effect |
| --- | --- |
| `automatic` | Keep terminal outputs and values with multiple readers. |
| `retain` | Keep the result available to `get` until the next evaluation. |
| `transient` | Confine the result to the evaluation. A terminal output cannot be transient. |
| `prefer_cache` | Currently keep the result. |
| `prefer_recompute` | Currently recompute intermediates as needed. Terminal results stay available. |

Use `Store<Op, Lifetime::transient, true>` for a dedicated temporary slot. A write-into-output node must fully initialize its logical result even when a previous occupant left data behind. Node inputs are borrowed only during the call. Independent nodes must be safe to run concurrently.

Changed inputs invalidate downstream retained values. A backwards walk from those values also requests any transient ancestors that have to be regenerated. A clean retained ancestor ends the walk. Binding and dirty checks still visit every row. Use block handles for large inputs to avoid comparing all elements.

## Execution and failure

`Graph graph(4, 4);` sets a four-worker limit including the caller. Waves with fewer than four tasks run on the caller. The defaults are one worker and a parallel threshold of two tasks. Native workers persist between evaluations and pull tasks from a shared queue within each wave. The WebAssembly build accepts one worker only.

Use one calling thread per graph. A publisher can be edited concurrently. To render overlapping frames, use separate graphs with separate output storage. A failed operation drains any dispatched work before propagating the exception. Incomplete results cannot be read. The next evaluation rebuilds all rows. Revision counters count completed node executions, including work in a frame that later failed.

## Reproducing the benchmark

```sh
cmake --build build/desktop --target frame_test frame_bench
ctest --test-dir build/desktop -R '^frame$' --output-on-failure
./build/desktop/frame_bench
```

[The benchmark](../tools/bench/frame.cc) skins 65,536 synthetic points with 16 bones in 128 blocks and computes two projection checksums. It measures the median of 31 synchronous evaluations per case after warm-up, excluding snapshot publication. It checks deformation counts and compares both output arrays between one and four workers. It does not rasterize images. The [frame tests](../tests/frame.cc) cover publication during a read, rollback, storage reuse, failure recovery and independent tasks meeting at a barrier.
