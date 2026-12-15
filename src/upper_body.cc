// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.upper_body;
import std;
export import inbetween.profile;

export namespace ib::upper_body {
using geo::Vector;

// Section coordinates are relative to the neutral shoulder line. The front,
// side and back have separate heights to retain the hollow between clavicles.
struct Shape {
  double neck_radius = .041, shoulder_cap = .036, chest_depth = .185;
};
namespace detail {
struct Section {
  double width, front, back, throat, side, nape;
};
// Heights use fractions of the shoulder-to-socket distance. Depth and
// width are fractions of the supplied dimensions, not a medical atlas.
inline Vector guide(const rig::Dimensions& d, Shape s, std::size_t row, double c, double u) {
  double w = d.shoulder_width() * .5 + s.shoulder_cap, r = s.neck_radius, b = s.chest_depth, x = d.socket_forward;
  std::array sections{Section{w * .76, .49 * b, -.41 * b, -1.62, -1.62, -1.62},
                      Section{w * .86, .57 * b, -.46 * b, -1.07, -1.09, -1.12},
                      Section{w * .97, .57 * b, -.48 * b, -.68, -.65, -.70},
                      Section{w, .52 * b, -.45 * b, -.37, -.29, -.34},
                      Section{w * .98, .465 * b, -.412 * b, -.13, -.025, -.054},
                      Section{w * .896, .413 * b, -.37 * b, .005, .117, .127},
                      Section{w * .70, .379 * b, -.34 * b, .082, .226, .255},
                      Section{w * .50, .335 * b, -.30 * b, .139, .325, .364},
                      Section{r * 1.43, .30 * b, -.26 * b, .211, .427, .46},
                      Section{r * 1.13, .37 * x + 1.025 * r, .30 * x - 1.11 * r, .359, .553, .58},
                      Section{r, .63 * x + 1.01 * r, .55 * x - 1.145 * r, .545, .682, .698},
                      Section{r * .955, .8 * x + .97 * r, .79 * x - 1.19 * r, .711, .796, .824},
                      Section{r * .96, x + .94 * r, x - 1.28 * r, .855, .912, .95},
                      Section{r * 1.04, x + .88 * r, x - 1.31 * r, 1.008, 1.052, 1.096},
                      Section{r * .95, x + .69 * r, x - 1.25 * r, 1.181, 1.213, 1.237},
                      Section{r * .77, x + .59 * r, x - r, 1.32, 1.348, 1.38}};
  auto a = sections.at(row);
  double h = std::lerp(a.side, c >= 0 ? a.throat : a.nape, c * c);
  double center = (a.front + a.back) * .5;
  return {center + c * .5 * (a.front - a.back), d.socket_height * h, u * a.width};
}
inline double smooth(double u) {
  u = std::clamp(u, 0., 1.);
  return u * u * (3 - 2 * u);
}
inline Vector interpolate(Vector a, Vector b, Vector c, Vector d, double t) {
  // Chord lengths limit the tangent when the trapezius meets the neck.
  auto tangent = [](Vector p, Vector q) {
    double m = norm(p), n = norm(q);
    if (m * n == 0)
      return Vector{};
    return (p * (1 / m) + q * (1 / n)) * (std::min(m, n) * .5);
  };
  return b + (c - b) * smooth(t) + tangent(b - a, c - b) * (t * (1 - t) * (1 - t)) -
         tangent(c - b, d - c) * (t * t * (1 - t));
}
} // namespace detail
class Surface {
 public:
  using Mesh = geo::Rest<geo::Proxy>;
  static constexpr unsigned sides = 64, steps = 4, rows = 15 * steps + 1;
  static constexpr geo::Index<geo::Vertex<geo::Proxy>> index(unsigned row, unsigned column) {
    return {row * sides + column % sides};
  }

 private:
  struct Bind {
    Vector neutral;
    double shoulder;
  };
  std::vector<Bind> bind_;
  rig::Dimensions dimensions_;
  Mesh mesh_;
  geo::Geometry<geo::Proxy> build(const rig::Human& h, Shape shape) {
    auto& d = h.dimensions;
    if (!(shape.neck_radius > 0 && shape.chest_depth > 0 && shape.shoulder_cap > 0 &&
          shape.neck_radius * 3 < d.shoulder_width() && shape.neck_radius * 2 < shape.chest_depth &&
          std::isfinite(shape.chest_depth + shape.shoulder_cap)))
      throw std::invalid_argument("Invalid shoulder proportions");
    geo::Geometry<geo::Proxy> g;
    g.positions = geo::Positions<geo::Proxy>(sides * rows);
    bind_.reserve(rows * sides);
    auto neutral = h.rig.forward(h.rig.rest());
    for (unsigned j = 0; j < rows; ++j) {
      for (unsigned i = 0; i < sides; ++i) {
        double angle = 2 * std::numbers::pi * i / sides;
        auto guide = [&](int k) {
          return detail::guide(d, shape, std::clamp(int(j / steps) + k, 0, 15), std::cos(angle), std::sin(angle));
        };
        auto p = detail::interpolate(guide(-1), guide(0), guide(1), guide(2), double(j % steps) / steps);
        auto weight = detail::smooth((std::abs(p.z) / d.shoulder_width() - .14) / .34) *
                      detail::smooth((p.y / d.socket_height + 1.5) / 1.2);
        p.y += .77 * d.torso;
        bind_.push_back({p, weight});
        auto v = index(j, i);
        g.ids.append({v.value});
        g.positions.set(v, {neutral[h.spine].apply(p)});
        if (j) {
          auto a = index(j - 1, i), b = index(j, i), c = index(j - 1, i + 1), e = index(j, i + 1);
          g.triangles.append({{g.triangles.size()}, {a, b, c}});
          g.triangles.append({{g.triangles.size()}, {b, e, c}});
        }
      }
    }
    return g;
  }

 public:
  Surface(geo::TopologyKey key, const rig::Human& human, Shape shape = {})
      : dimensions_(human.dimensions), mesh_(key, build(human, shape)) {}
  const Mesh& rest() const& { return mesh_; }
  void update(const rig::Human& h, const rig::Frames& f, geo::Pose<geo::Proxy>& out) const {
    if (out.rest() != mesh_ || profile::values(h.dimensions) != profile::values(dimensions_))
      throw std::invalid_argument("Rebind changed upper body");
    auto& spine = f[h.spine];
    auto low = h.lower_socket(), high = h.upper_socket();
    auto scale = dimensions_.socket_height;
    profile::NeckPose lower({-.37 * scale, .43 * scale}, low, spine.inverse() * f[h.neck]);
    profile::NeckPose upper({-.485 * scale, .07 * scale}, high, f[h.neck].inverse() * f[h.head]);
    auto shift = [&](rig::Body part, double side) {
      return spine.inverse().apply(f[part].origin) -
             Vector{0, .77 * dimensions_.torso, side * .5 * dimensions_.shoulder_width()};
    };
    auto left = shift(h.left.upper, -1), right = shift(h.right.upper, 1);
    for (auto i : out.positions().indices()) {
      auto [p, weight] = bind_[i.value];
      auto on_neck = upper.apply(p - h.socket().origin);
      auto total = lower.apply(on_neck) + (p.z < 0 ? left : right) * weight;
      out.set(i, {spine.apply(total)});
    }
  }
};
} // namespace ib::upper_body

export namespace ib::upper_body {
// A clearance gauge on the moving surface. Its open front keeps the jaw visible.
// The strip follows the skin normals and has no independent cloth degrees of freedom.
class Collar {
 public:
  static constexpr unsigned columns = 61, rows = 13;
  static constexpr geo::Index<geo::Vertex<geo::Proxy>> index(unsigned row, unsigned column) {
    return {row * columns + column};
  }

 private:
  Surface::Mesh support_;
  double ease_;
  Surface::Mesh rest_;
  using Points = geo::Positions<geo::Proxy>;
  Points offset(const Points& surface) const {
    Points points(rows * columns);
    for (unsigned j = 0; j < rows; ++j) {
      double fraction = double(j) / (rows - 1);
      for (unsigned i = 0; i < columns; ++i) {
        auto u = double(i) / (columns - 1);
        double front = std::abs(2 * u - 1);
        auto flare = detail::smooth((front - .62) / .38);
        double angle = 2 + 60 * u + (1 - 2 * u) * fraction * 1.6;
        double height = 27 + fraction * 12 - 3 * flare;
        auto ring = [&](int along, int across) {
          unsigned r = unsigned(int(height) + along), c = unsigned(int(angle) + across);
          auto row = [&](unsigned k) {
            auto a = surface[Surface::index(k, c)].xyz, b = surface[Surface::index(k, c + 1)].xyz;
            return a + (b - a) * (angle - int(angle));
          };
          auto a = row(r), b = row(r + 1);
          return a + (b - a) * (height - int(height));
        };
        auto n = cross(ring(1, 0) - ring(-1, 0), ring(0, 1) - ring(0, -1));
        auto len = norm(n);
        if (!(len > 1.e-12))
          throw std::domain_error("Collapsed collar support");
        points.set(index(j, i), {ring(0, 0) + n * ((ease_ + .004 * fraction * fraction) / len)});
      }
    }
    return points;
  }
  geo::Geometry<geo::Proxy> build() {
    if (!(ease_ > 0 && ease_ <= .012))
      throw std::invalid_argument("Invalid collar ease");
    geo::Geometry<geo::Proxy> g;
    g.positions = offset(support_.geometry().positions);
    for (auto i : g.positions.indices())
      g.ids.append({i.value});
    for (unsigned j = 0; j + 1 < rows; ++j)
      for (unsigned i = 0; i + 1 < columns; ++i) {
        auto a = index(j, i), b = index(j + 1, i), c = index(j, i + 1), d = index(j + 1, i + 1);
        g.triangles.append({{g.triangles.size()}, {a, b, c}});
        g.triangles.append({{g.triangles.size()}, {b, d, c}});
      }
    return g;
  }

 public:
  Collar(geo::TopologyKey key, const Surface& surface, double ease)
      : support_(surface.rest()), ease_(ease), rest_(key, build()) {}
  const Surface::Mesh& rest() const& { return rest_; }
  void update(const geo::Pose<geo::Proxy>& body, geo::Pose<geo::Proxy>& out) const {
    if (out.rest() != rest_ || body.rest() != support_)
      throw std::invalid_argument("Rebind changed collar");
    auto values = offset(body.positions());
    for (auto i : values.indices())
      out.set(i, values[i]);
  }
};
} // namespace ib::upper_body
