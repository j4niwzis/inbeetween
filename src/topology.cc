// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.topology;
import std;

export namespace ib::geo {
struct Render {};
struct Proxy {};
struct Body {};
struct Local {};
struct World {};

template <class Domain> struct Vertex {};
template <class Domain, std::size_t N> struct Cell {};
template <class Entity> struct Index {
  std::uint32_t value;
  auto operator<=>(const Index&) const = default;
};
template <class Entity> struct Id {
  std::uint64_t value;
  auto operator<=>(const Id&) const = default;
};
struct TopologyKey {
  std::uint64_t asset, revision;
  bool operator==(const TopologyKey&) const = default;
};

template <class Entity, class T> class Attribute {
  std::vector<T> values_;

 public:
  Attribute() = default;
  explicit Attribute(std::size_t size) : values_(size) {}
  void reserve(std::size_t n) { values_.reserve(n); }
  void append(T v) { values_.push_back(std::move(v)); }
  std::size_t size() const { return values_.size(); }
  std::size_t bytes() const { return values_.capacity() * sizeof(T); }
  auto indices() const {
    return std::views::iota(std::size_t{}, size()) |
           std::views::transform([](auto i) { return Index<Entity>{static_cast<std::uint32_t>(i)}; });
  }
  const T& operator[](Index<Entity> i) const { return values_.at(i.value); }
  T& operator[](Index<Entity> i) { return values_.at(i.value); }
};

struct Vector {
  double x{}, y{}, z{};
  Vector operator+(Vector b) const { return {x + b.x, y + b.y, z + b.z}; }
  Vector operator-(Vector b) const { return {x - b.x, y - b.y, z - b.z}; }
  Vector operator*(double s) const { return {x * s, y * s, z * s}; }
  bool operator==(const Vector&) const = default;
};
inline double dot(Vector a, Vector b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}
inline Vector cross(Vector a, Vector b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline double norm(Vector a) {
  return std::sqrt(dot(a, a));
}
inline bool finite(Vector a) {
  return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
}
template <class Space> struct Point {
  Vector xyz;
};

// Columns map the asset's positive X, Y and Z directions into world space.
// Restrict imports to orthonormal frames and a uniform unit conversion.
class Frame {
  Vector origin_, x_, y_, z_;
  double scale_;
  Vector rotate(Vector a) const { return x_ * a.x + y_ * a.y + z_ * a.z; }
  Vector inverse(Vector a) const { return {dot(x_, a), dot(y_, a), dot(z_, a)}; }

 public:
  Frame(Vector origin, Vector x, Vector y, Vector z, double metres_per_unit)
      : origin_(origin), x_(x), y_(y), z_(z), scale_(metres_per_unit) {
    constexpr double eps = 1.e-10;
    if (!finite(origin) || !finite(x) || !finite(y) || !finite(z) || !std::isfinite(scale_) || scale_ <= 0 ||
        std::abs(dot(x, x) - 1) > eps || std::abs(dot(y, y) - 1) > eps || std::abs(dot(z, z) - 1) > eps ||
        std::abs(dot(x, y)) > eps || std::abs(dot(x, z)) > eps || std::abs(dot(y, z)) > eps)
      throw std::invalid_argument("Invalid coordinate frame");
  }
  bool reflected() const { return dot(cross(x_, y_), z_) < 0; }
  Point<World> world(Point<Local> p) const { return {origin_ + rotate(p.xyz) * scale_}; }
  Point<Local> local(Point<World> p) const { return {inverse(p.xyz - origin_) * (1. / scale_)}; }
  Vector world_normal(Vector v) const { return rotate(v); }
  Vector local_normal(Vector v) const { return inverse(v); }
};

template <class Domain, class Space = World> class Positions {
  using V = Vertex<Domain>;
  Attribute<V, double> x_, y_, z_;

 public:
  explicit Positions(std::size_t count = 0) : x_(count), y_(count), z_(count) {}
  auto indices() const { return x_.indices(); }
  std::size_t size() const { return x_.size(); }
  std::size_t bytes() const { return x_.bytes() + y_.bytes() + z_.bytes(); }
  Point<Space> operator[](Index<V> i) const { return {{x_[i], y_[i], z_[i]}}; }
  void set(Index<V> i, Point<Space> p) {
    if (!finite(p.xyz))
      throw std::invalid_argument("Non-finite point");
    x_[i] = p.xyz.x;
    y_[i] = p.xyz.y;
    z_[i] = p.xyz.z;
  }
};

template <class Domain, std::size_t N> struct Element {
  static_assert(N == 3 || N == 4);
  Id<Cell<Domain, N>> id;
  std::array<Index<Vertex<Domain>>, N> vertices;
  bool operator==(const Element&) const = default;
};

template <class D, class Space = World> struct Geometry {
  Positions<D, Space> positions;
  Attribute<Vertex<D>, Id<Vertex<D>>> ids;
  Attribute<Vertex<D>, Vector> normals;
  Attribute<Cell<D, 3>, Element<D, 3>> triangles;
  Attribute<Cell<D, 4>, Element<D, 4>> tetrahedra;
  std::size_t bytes() const {
    return positions.bytes() + ids.bytes() + normals.bytes() + triangles.bytes() + tetrahedra.bytes();
  }
};

namespace detail {
template <class To, class D, class From>
Geometry<D, To> convert(const Geometry<D, From>& source, const Frame& frame, auto point, auto normal) {
  Geometry<D, To> out{Positions<D, To>(source.positions.size()), source.ids, source.normals, source.triangles,
                      source.tetrahedra};
  for (auto i : out.positions.indices())
    out.positions.set(i, point(source.positions[i]));
  for (auto i : out.normals.indices())
    out.normals[i] = normal(source.normals[i]);
  if (frame.reflected()) {
    auto flip = [](auto& elements) {
      for (auto i : elements.indices())
        std::swap(elements[i].vertices[1], elements[i].vertices[2]);
    };
    flip(out.triangles);
    flip(out.tetrahedra);
  }
  return out;
}

template <class Entity> void unique(std::size_t count, auto ids, std::pmr::memory_resource* scratch) {
  if (count > std::numeric_limits<std::uint32_t>::max())
    throw std::length_error("Geometry index overflow");
  std::pmr::vector<Id<Entity>> sorted(scratch);
  sorted.reserve(count);
  for (auto id : ids)
    sorted.push_back(id);
  std::ranges::sort(sorted);
  if (auto duplicate = std::ranges::adjacent_find(sorted); duplicate != sorted.end())
    throw std::invalid_argument(std::format("Duplicate geometry ID {}", duplicate->value));
}

template <class D, std::size_t N>
void validate(const Positions<D>& points, const Attribute<Cell<D, N>, Element<D, N>>& elements,
              std::pmr::memory_resource* scratch) {
  unique<Cell<D, N>>(elements.size(),
                     elements.indices() | std::views::transform([&](auto i) { return elements[i].id; }), scratch);
  for (auto i : elements.indices()) {
    const auto& [id, v] = elements[i];
    for (auto j : v)
      if (j.value >= points.size())
        throw std::invalid_argument(std::format("Element {} has invalid vertex {}", id.value, j.value));
    const auto a = points[v[0]].xyz;
    const auto u = points[v[1]].xyz - a, w = points[v[2]].xyz - a;
    const auto normal = cross(u, w);
    double scale = std::max(norm(u), norm(w)), measure = norm(normal);
    if constexpr (N == 4) {
      const auto t = points[v[3]].xyz - a;
      scale = std::max(scale, norm(t));
      measure = std::abs(dot(normal, t));
    }
    const auto tolerance = 1.e-12 * scale * scale * (N == 4 ? scale : 1.);
    if (!std::isfinite(measure) || measure <= tolerance)
      throw std::invalid_argument(std::format("Degenerate element {}", id.value));
  }
}
} // namespace detail

template <class D> Geometry<D> to_world(const Geometry<D, Local>& local, const Frame& f) {
  return detail::convert<World>(
      local, f, [&](auto p) { return f.world(p); }, [&](auto n) { return f.world_normal(n); });
}
template <class D> Geometry<D, Local> to_local(const Geometry<D>& world, const Frame& f) {
  return detail::convert<Local>(
      world, f, [&](auto p) { return f.local(p); }, [&](auto n) { return f.local_normal(n); });
}

template <class D> class Rest {
  struct Data {
    TopologyKey key;
    Geometry<D> geometry;
  };
  std::shared_ptr<const Data> data_;

 public:
  Rest(TopologyKey key, Geometry<D> geometry, std::pmr::memory_resource* scratch = std::pmr::get_default_resource()) {
    const auto n = geometry.positions.size();
    if (!n || geometry.ids.size() != n || (geometry.normals.size() && geometry.normals.size() != n))
      throw std::invalid_argument("Inconsistent vertex attributes");
    detail::unique<Vertex<D>>(
        n, geometry.ids.indices() | std::views::transform([&](auto i) { return geometry.ids[i]; }), scratch);
    for (auto i : geometry.normals.indices()) {
      const auto v = geometry.normals[i];
      if (!finite(v) || std::abs(norm(v) - 1) > 1.e-5)
        throw std::invalid_argument(std::format("Invalid normal at vertex {}", geometry.ids[i].value));
    }
    detail::validate(geometry.positions, geometry.triangles, scratch);
    detail::validate(geometry.positions, geometry.tetrahedra, scratch);
    data_ = std::make_shared<const Data>(key, std::move(geometry));
  }
  TopologyKey key() const { return data_->key; }
  const Geometry<D>& geometry() const& { return data_->geometry; }
  bool operator==(const Rest&) const = default;
};

template <class D> class Pose {
  Rest<D> rest_;
  Positions<D> positions_;

 public:
  explicit Pose(Rest<D> rest) : rest_(std::move(rest)), positions_(rest_.geometry().positions) {}
  const Rest<D>& rest() const& { return rest_; }
  const Positions<D>& positions() const& { return positions_; }
  void set(Index<Vertex<D>> i, Point<World> point) { positions_.set(i, point); }
};
} // namespace ib::geo
