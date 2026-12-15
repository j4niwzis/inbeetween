// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.ring_surface;
import std;
import inbetween.math;
import inbetween.geometry;
export import inbetween.topology;

export namespace ib::geo {
// This adapter is specific to Rings. Fan caps repeat the centre once per
// sector. Only collapse edges whose endpoints coincide in the rest mesh.
// Coincident points on disconnected surfaces must stay independent.
class RingSurface {
  using Slot = Index<Vertex<Proxy>>;
  Attribute<Vertex<Render>, Slot> mapping_;
  std::vector<Quad> faces_;
  Rest<Proxy> rest_;

  static Point<World> metres(Vec3 p) { return {{p.x * .001, p.y * .001, p.z * .001}}; }
  Geometry<Proxy> convert(const Mesh& mesh) {
    const auto n = mesh.vertices.size();
    if (n > std::numeric_limits<std::uint32_t>::max())
      throw std::length_error("Too many ring vertices");
    std::vector<unsigned> parent(n);
    std::iota(parent.begin(), parent.end(), 0u);
    auto root = [&](unsigned i) {
      while (parent[i] != i) {
        parent[i] = parent[parent[i]];
        i = parent[i];
      }
      return i;
    };
    auto weld = [&](unsigned a, unsigned b) {
      if (metres(mesh.vertices[a].position).xyz == metres(mesh.vertices[b].position).xyz) {
        a = root(a);
        b = root(b);
        parent[std::max(a, b)] = std::min(a, b);
      }
    };
    for (auto [i, face] : std::views::zip(std::views::iota(std::size_t{}), mesh.faces)) {
      const auto [a, b, c, d, material] = face;
      if (std::max({a, b, c, d}) >= n || a == b || a == c || a == d || b == c || b == d || c == d)
        throw std::invalid_argument(std::format("Invalid ring quad {}", i));
      weld(a, b);
      weld(c, d);
      weld(a, c);
      weld(b, d);
    }
    Geometry<Proxy> out;
    mapping_.reserve(n);
    out.ids.reserve(n);
    for (auto i : std::views::iota(0u, static_cast<unsigned>(n))) {
      if (root(i) == i) {
        mapping_.append({static_cast<unsigned>(out.ids.size())});
        out.ids.append({i});
      } else
        mapping_.append(mapping_[{root(i)}]);
    }
    out.positions = Positions<Proxy>(out.ids.size());
    for (auto i : mapping_.indices())
      out.positions.set(mapping_[i], metres(mesh.vertices[i.value].position));
    out.triangles.reserve(mesh.faces.size() * 2);
    std::uint64_t id = 0;
    auto triangle = [&](unsigned a, unsigned b, unsigned c) {
      const auto x = mapping_[{a}], y = mapping_[{b}], z = mapping_[{c}];
      const Id<Cell<Proxy, 3>> key{id++};
      if (x != y && x != z && y != z)
        out.triangles.append({key, {x, y, z}});
    };
    for (auto [a, b, c, d, material] : mesh.faces) {
      const auto before = out.triangles.size();
      triangle(a, b, c);
      triangle(d, c, b);
      if (before == out.triangles.size())
        throw std::invalid_argument(std::format("Collapsed ring quad {}", id / 2 - 1));
    }
    return out;
  }

 public:
  RingSurface(TopologyKey key, const Mesh& mesh) : faces_(mesh.faces), rest_(key, convert(mesh)) {}
  const Rest<Proxy>& rest() const& { return rest_; }
  Slot proxy(Index<Vertex<Render>> i) const { return mapping_[i]; }
  void update(TopologyKey key, const Mesh& mesh, Pose<Proxy>& output) const {
    auto same = [](const Quad& a, const Quad& b) { return a.a == b.a && a.b == b.b && a.c == b.c && a.d == b.d; };
    if (output.rest() != rest_ || key != rest_.key() || mesh.vertices.size() != mapping_.size() ||
        !std::ranges::equal(faces_, mesh.faces, same))
      throw std::invalid_argument("Changed ring topology");
    const auto& original = rest_.geometry().ids;
    for (auto i : mapping_.indices()) {
      auto v = original[proxy(i)].value;
      const auto p = metres(mesh.vertices[i.value].position);
      if (!finite(p.xyz) || p.xyz != metres(mesh.vertices[v].position).xyz)
        throw std::invalid_argument(std::format("Separated or invalid ring vertex {}", i.value));
    }
    for (auto i : original.indices())
      output.set(i, metres(mesh.vertices[original[i].value].position));
  }
};
} // namespace ib::geo
