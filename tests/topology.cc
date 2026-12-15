// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.arm;
import inbetween.garment;
import inbetween.binding;
import inbetween.ring_surface;

namespace {
using namespace ib::geo;
void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Geometry check failed at line {}", at.line()));
}
void rejects(std::string_view message, auto test) {
  try {
    test();
  } catch (const std::invalid_argument& e) {
    check(std::string_view(e.what()).contains(message));
    return;
  }
  throw std::runtime_error("Expected a geometry error");
}
void close(Vector a, Vector b, double tolerance = 1.e-11) {
  check(norm(a - b) <= tolerance);
}
static_assert(!std::convertible_to<Index<Vertex<Render>>, Index<Vertex<Proxy>>>);
static_assert(!std::convertible_to<Index<Vertex<Body>>, Index<Cell<Body, 3>>>);
static_assert(!std::convertible_to<Id<Vertex<Body>>, Index<Vertex<Body>>>);
static_assert(!std::convertible_to<Point<Local>, Point<World>>);

template <class D, class Space = World> Geometry<D, Space> geometry(std::initializer_list<Vector> points) {
  Geometry<D, Space> g;
  g.positions = Positions<D, Space>(points.size());
  for (auto i : g.positions.indices()) {
    g.positions.set(i, {points.begin()[i.value]});
    g.ids.append({404 + i.value * 31});
  }
  return g;
}
template <class Space> auto block() {
  auto g = geometry<Body, Space>({{0, 0, 0}, {2, 0, 0}, {0, 3, 0}, {0, 0, 5}});
  g.triangles.append({{703}, {{{0}, {1}, {2}}}});
  g.tetrahedra.append({{931}, {{{0}, {1}, {2}, {3}}}});
  return g;
}
void coordinates() {
  auto source = block<Local>();
  for (auto i : source.positions.indices())
    source.normals.append(i.value == 3 ? Vector{.6, .8, 0} : Vector{0, 0, 1});
  const Frame mirror({.5, -1, 3}, {0, 1, 0}, {0, 0, 1}, {-1, 0, 0}, .001);
  check(mirror.reflected());
  const auto world = to_world(source, mirror);
  close(world.positions[{1}].xyz, {.5, -.998, 3});
  close(world.positions[{3}].xyz, {.495, -1, 3});
  close(world.normals[{3}], {0, .6, .8});
  const auto& nodes = world.triangles[{0}].vertices;
  auto edge = [&](auto i) { return world.positions[nodes[i]].xyz - world.positions[nodes[0]].xyz; };
  check(dot(cross(edge(1), edge(2)), world.normals[{0}]) > 0);
  check(world.tetrahedra[{0}].vertices[1].value == 2);
  const auto round = to_local(world, mirror);
  check(round.triangles[{0}] == source.triangles[{0}] && round.tetrahedra[{0}] == source.tetrahedra[{0}]);
  for (auto i : round.positions.indices()) {
    close(round.positions[i].xyz, source.positions[i].xyz);
    close(round.normals[i], source.normals[i]);
    check(round.ids[i] == source.ids[i]);
  }
  const Frame rotated({3, 2, 1}, {.6, .8, 0}, {-.8, .6, 0}, {0, 0, 1}, .01);
  check(!rotated.reflected());
  auto other = to_local(world, rotated);
  check(other.triangles[{0}] == world.triangles[{0}]);
  auto again = to_world(other, rotated);
  for (auto i : world.positions.indices()) {
    close(again.positions[i].xyz, world.positions[i].xyz);
    close(again.normals[i], world.normals[i]);
  }
  rejects("frame", [] { Frame bad({}, {1, 0, 0}, {1, 0, 0}, {0, 0, 1}, 1); });
  rejects("frame", [] { Frame bad({}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 0); });
}
void invalid() {
  auto test = [](auto change) {
    auto g = block<World>();
    change(g);
    Rest<Body> bad({1, 1}, std::move(g));
  };
  rejects("703", [&] { test([](auto& g) { g.triangles[{0}].vertices[1] = {7}; }); });
  rejects("931", [&] { test([](auto& g) { g.tetrahedra[{0}].vertices[1] = {99}; }); });
  rejects("703", [&] { test([](auto& g) { g.positions.set({2}, {{1, 0, 0}}); }); });
  rejects("931", [&] { test([](auto& g) { g.positions.set({3}, {{.1, .2, 0}}); }); });
  rejects("404", [&] { test([](auto& g) { g.ids[{2}] = g.ids[{0}]; }); });
  rejects("931", [&] { test([](auto& g) { g.tetrahedra.append(g.tetrahedra[{0}]); }); });
  rejects("Non-finite",
          [&] { test([](auto& g) { g.positions.set({3}, {{0, std::numeric_limits<double>::infinity(), 1}}); }); });
}

template <class Target, std::size_t N> void transfer(Vector p) {
  Rest<Body> driver({10, 2}, block<World>());
  Rest<Target> output({30, 7}, geometry<Target>({p, {0, 0, 0}}));
  Attribute<Vertex<Target>, Index<Cell<Body, N>>> hosts(2);
  Binding<Body, Target, N> map(driver, output, hosts);
  check(map.element({0}).value == (N == 3 ? 703 : 931));
  Pose<Body> pose(driver);
  Pose<Target> bound(output);
  auto exercise = [&](auto transform) {
    const auto& initial = driver.geometry().positions;
    for (auto i : initial.indices())
      pose.set(i, {transform(initial[i].xyz)});
    map.update(pose, bound);
    close(bound.positions()[{0}].xyz, transform(p));
    close(bound.positions()[{1}].xyz, transform({}));
    const Vector force{3, -7, 11}, second{-2, .5, 1};
    Attribute<Vertex<Body>, Vector> forces(initial.size());
    map.scatter(pose, bound, {0}, force, forces);
    map.scatter(pose, bound, {1}, second, forces);
    Vector total{}, moment{};
    for (auto i : initial.indices()) {
      total = total + forces[i];
      moment = moment + cross(pose.positions()[i].xyz, forces[i]);
    }
    close(total, force + second);
    close(moment, cross(transform(p), force) + cross(transform({}), second));
    close(initial[{1}].xyz, {2, 0, 0});
  };
  exercise([](Vector x) { return x; });
  exercise([](Vector x) { return Vector{4 - x.y, 3 + x.x, .5 + x.z}; });
  exercise([](Vector x) { return Vector{.7 + x.x * 2 + x.y * .5, 5 + x.y * .4 + x.z, 1 + x.z * 3}; });
  auto replacement = block<World>();
  std::swap(replacement.triangles[{0}].vertices[1], replacement.triangles[{0}].vertices[2]);
  std::swap(replacement.tetrahedra[{0}].vertices[1], replacement.tetrahedra[{0}].vertices[2]);
  Rest<Body> edited({10, 3}, std::move(replacement));
  rejects("different", [&] { map.update(Pose<Body>(edited), bound); });
  Attribute<Vertex<Body>, Vector> loads(edited.geometry().positions.size());
  rejects("different", [&] { map.scatter(Pose<Body>(edited), bound, {0}, {1, 0, 0}, loads); });
  for (auto i : loads.indices())
    close(loads[i], {});
  Rest<Target> alias(output.key(), output.geometry());
  Pose<Target> rebuilt(alias);
  rejects("different", [&] { map.update(pose, rebuilt); });
  Binding<Body, Target, N> fresh(edited, alias, hosts);
  fresh.update(Pose<Body>(edited), rebuilt);
  close(rebuilt.positions()[{0}].xyz, p);
  auto wrong = [&](Vector x) {
    Rest<Target> outside({1, 1}, geometry<Target>({x, p}));
    Binding<Body, Target, N> bad(driver, outside, hosts);
  };
  rejects("outside", [&] { wrong({10, 0, 0}); });
  if constexpr (N == 3)
    rejects("off triangle", [&] { wrong({0, 0, 1}); });
  hosts[{0}] = {37};
  rejects("37", [&] { Binding<Body, Target, N> bad(driver, output, hosts); });
}

void rings() {
  ib::Mesh mesh;
  auto generate = [&](int i) { ib::shape_arm(mesh, ib::solve_pose({i, ib::angle(i)})); };
  generate(0);
  const TopologyKey key{81, 4};
  RingSurface surface(key, mesh);
  Pose<Proxy> posed(surface.rest());
  const auto& g = surface.rest().geometry();
  check(g.triangles.size() == 2 * mesh.faces.size() - 176);
  check(g.positions.size() == mesh.vertices.size() - (176 - 8));
  for (int frame : std::views::iota(0, ib::frames)) {
    generate(frame);
    surface.update(key, mesh, posed);
    for (std::uint32_t i = 0; i < mesh.vertices.size(); ++i) {
      auto p = mesh.vertices[i].position;
      close(posed.positions()[surface.proxy({i})].xyz, Vector{p.x, p.y, p.z} * .001);
    }
    for (auto i : g.triangles.indices()) {
      auto [a, b, c] = g.triangles[i].vertices;
      auto x = posed.positions()[a].xyz;
      check(norm(cross(posed.positions()[b].xyz - x, posed.positions()[c].xyz - x)) > 0);
    }
  }
  std::cout << g.positions.size() << " proxy vertices and " << g.triangles.size() << " triangles across " << ib::frames
            << " frames\n";
  rejects("topology", [&] { surface.update({81, 5}, mesh, posed); });
  mesh.vertices[1].position.x += 1;
  rejects("ring vertex", [&] { surface.update(key, mesh, posed); });
  mesh.faces[0].a = 99;
  rejects("topology", [&] { surface.update(key, mesh, posed); });
}
} // namespace
int main() {
  coordinates();
  invalid();
  transfer<Render, 3>({.5, 1.5, 0});
  transfer<Proxy, 4>({.2, .9, 2.});
  rings();
  std::puts("Frames, winding, rest identity, affine bindings, resultant and moment OK");
}
