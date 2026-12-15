# Geometry and attachments

The simulation works in a right-handed world in metres. The editor sample still builds and shades a float mesh in millimetres. Use the adapter at the boundary. The camera has no effect on simulation positions or attachment weights.

## Ownership and CPU layout

Import `inbetween.topology` and use the types in `ib::geo`.

- Choose separate domains for independent representations. `Body`, `Render` and `Proxy` are available, and a caller may use its own tag.
- Each `Index<Entity>` is a zero-based 32-bit slot. An `Id<Entity>` is a 64-bit identifier unique within one asset and entity kind. A vertex index cannot address a triangle or a different domain. Keep IDs for surviving features across reordering. Resolve slots again after replacement.
- `TopologyKey` records the asset and revision. The producer increments the revision for changes to rest shape, ordering, connectivity or identity. Make a new `Rest<D>` and rebuild dependent bindings. Copies of one rest handle share immutable data. Creating a second handle from identical arrays with the same key still invalidates old slot assumptions.
- `Geometry<D>` owns separate contiguous arrays for X, Y and Z (binary64), vertex IDs, optional per-vertex unit normals (triples of doubles), triangles and tetrahedra. Each element stores its ID and three or four ordered vertex slots. `Pose<D>` retains the source rest handle and owns a fresh copy of the position arrays. The normals describe the rest shape only.
- Validation uses one temporary sorted ID array at a time. It checks attribute lengths, uniqueness, indices and rest measures. A triangle's doubled area or a tetrahedron's absolute sixfold volume must exceed 1e-12 times the corresponding power of its longest edge from the first vertex. Diagnostics include the offending element ID. A valid rest shape does not guarantee a closed surface or prevent inversion under deformation.

## Conversions

Supply a `Frame` with the local origin in world metres, three orthonormal local axes expressed in world space and a positive metres-per-unit scale. `to_world` and `to_local` apply the scale and translation only to positions. A reflection swaps the second and third corners of triangles and tetrahedra to preserve orientation. Bake shear and nonuniform scaling into input geometry before conversion, including the corresponding normal transform.

`inbetween.ring_surface` converts the sample's quads once at rest. The triangles use the rasterizer's diagonal, with IDs twice the quad slot plus the half index. The fan caps repeat a centre point. The adapter merges only endpoints of exactly collapsed quad edges and uses the lowest original vertex slot as the proxy vertex ID. It skips a collapsed triangle while keeping the other half of the quad. It rejects a fully collapsed quad. Disconnected coincident vertices remain separate.

Every update checks the topology key, indexed faces and all merged positions before writing the pose. Use `proxy(render_slot)` to recover each render vertex's position. The [96-frame test](../tests/topology.cc) checks 7,712 original vertices against 7,544 proxy vertices and verifies that all 14,976 retained triangles have positive area on each frame. This conversion is exercised in the test. The editor still renders the original mesh.

## Transferring motion and forces

Import `inbetween.binding`. Supply one source cell slot per target vertex in target order. For an existing body and surface the call sequence is

```cpp
// body and surface are Rest<Body> and Rest<Render>.
// hosts is an Attribute<Vertex<Render>, Index<Cell<Body, 3>>>.
Binding<Body, Render, 3> binding(body, surface, hosts);
Pose<Body> pose(body);
Pose<Render> output(surface);
Attribute<Vertex<Body>, Vector> loads(body.geometry().positions.size());
// Edit pose, then evaluate the target before applying its loads.
binding.update(pose, output);
binding.scatter(pose, output, {0}, {0, 0, -1}, loads);
```

Each row stores the host slot and three or four double barycentric weights computed once at rest. Use four for a point inside a tetrahedron. The caller chooses the host. A point outside the cell or away from the triangle plane is rejected beyond a tolerance of 1e-9 in weights or relative plane distance. There is no implicit snapping or thickness offset.

For a target point p = Σ wᵢ xᵢ, scatter adds wᵢ F to vertex i. The weights sum to one, so the total force is F and the moment about the origin is p × F. This assumes the target still matches the evaluated pose. Clear the load field between steps. Accumulation is serial and concurrent calls must use independent buffers. The binding does not find contacts or resolve penetration.

## Measuring memory

Build the native benchmark and run each resolution in a fresh Linux process.

```sh
cmake --build build/desktop --target topology_bench
build/desktop/topology_bench 64
build/desktop/topology_bench 256
```

The [benchmark](../tools/bench/topology.cc) splits each square into two triangles and binds one target at each centroid. It inclines the plane, checks every point and scatters a unit load per target. One run with Clang 22.1.8, libc++ and `-O3` on Linux gave the following results.

| Cells | Source vertices | Targets | Resident payload (B) | Temporary hosts (B) | Validation total (B) | Validation peak (B) | Process peak (KiB) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 64 × 64 | 4,225 | 8,192 | 1,255,504 | 32,768 | 164,872 | 65,536 | 4,128 |
| 256 × 256 | 66,049 | 131,072 | 19,963,984 | 524,288 | 2,625,544 | 1,048,576 | 22,420 |

Resident payload counts allocated buffer capacities for both rest shapes, two poses, the bindings and the force field. Each run made three temporary validation allocations through the supplied memory resource. The separate host table remains alive during validation and is released before creating the poses. These counts exclude allocator metadata and object headers. Linux VmHWM covers the entire process and varies across runs.
