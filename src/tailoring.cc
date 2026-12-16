// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.tailoring;
import std;
export import inbetween.cloth;

export namespace ib::sew {
using cloth::Face;
using cloth::Points;
using geo::Vector;
using Weights = std::array<double, 3>;
struct UV {
  double x, y;
};
struct Element {
  Face face;
  std::array<UV, 3> paper;
  Weights u, v;
  double area;
  unsigned panel;
};
struct Fold {
  std::array<unsigned, 4> id;
  double factor;
  bool seam;
  // Squared projection of the direction across the hinge onto the warp.
  double warp_share = .5;
};
struct Textile {
  // Areal mass [kg/m2], membrane moduli [N/m], flexural rigidity [N m].
  double density = .32, crosswise = 1800, lengthwise = 2600, shear = 135, bending = .00015;
  double skin = .002, friction = .35, self_friction = .32, damping = 6;
  int passes = 16;
  double straight_ratio = 1.035;
  int refinement = 0;
  bool coupled = false;
  double minimum_ratio = .70;
  double warp_bend = 1, seam_bend = 2, hardening = 0;
  void validate() const {
    for (double d : {warp_bend, seam_bend})
      if (!std::isfinite(d) || d <= 0)
        throw std::invalid_argument("Invalid directional rigidity");
    for (double d : {density, crosswise, lengthwise, shear, bending, skin})
      if (!std::isfinite(d) || d <= 0)
        throw std::invalid_argument("Invalid textile");
    for (double d : {friction, self_friction, damping, hardening})
      if (!std::isfinite(d) || d < 0)
        throw std::invalid_argument("Invalid friction or damping");
    if (!(minimum_ratio > 0 && minimum_ratio <= 1) || (coupled && refinement == 0))
      throw std::invalid_argument("Invalid compression target or coupled iteration count");
    if (passes < 1 || refinement < 0 || !std::isfinite(straight_ratio) || straight_ratio < 1)
      throw std::invalid_argument("Invalid solver budget");
  }
};
inline Element element(Face f, std::array<UV, 3> uv, unsigned panel) {
  auto [a, b, c] = uv;
  auto x = b.x - a.x, y = b.y - a.y, z = c.x - a.x, w = c.y - a.y;
  auto det = x * w - z * y;
  if (!std::isfinite(det) || std::abs(det) < 1.e-10)
    throw std::invalid_argument("Degenerate paper triangle");
  return {f, uv, {(y - w) / det, w / det, -y / det}, {(z - x) / det, -z / det, x / det}, std::abs(det) * .5, panel};
}
struct Assembly {
  Points fitting;
  std::vector<Element> elements;
  std::vector<Fold> folds;
  cloth::Pattern surface;
  void finish(double density) {
    surface = {};
    folds.clear();
    auto& inv = surface.inverse_mass;
    inv.resize(fitting.size());
    struct Half {
      unsigned start, opposite, panel;
      double length, area, warp;
      int count;
    };
    std::map<std::pair<unsigned, unsigned>, Half> edges;
    for (auto& t : elements) {
      surface.faces.push_back(t.face);
      for (int i = 0; i < 3; i++) {
        auto a = t.face[i], b = t.face[(i + 1) % 3], c = t.face[(i + 2) % 3];
        inv.at(a) += density * t.area / 3;
        auto p = t.paper[i], q = t.paper[(i + 1) % 3];
        auto l = std::hypot(p.x - q.x, p.y - q.y);
        double warp = (p.x - q.x) / l;
        warp *= warp;
        auto [it, first] = edges.try_emplace(std::minmax(a, b), Half{a, c, t.panel, l, t.area, warp, 1});
        if (first)
          continue;
        auto& e = it->second;
        if (++e.count > 2 || a == e.start)
          throw std::invalid_argument("Inconsistent seam winding");
        if (std::abs(e.length - l) > 1.e-6)
          throw std::invalid_argument("Unequal seam lengths");
        folds.push_back({{a, b, c, e.opposite}, l * l / (t.area + e.area), e.panel != t.panel, .5 * (e.warp + warp)});
      }
    }
    for (auto& m : inv) {
      if (!(m > 0))
        throw std::invalid_argument("Unattached paper vertex");
      m = 1 / m;
    }
    surface.validate();
  }
};
inline Vector interpolate(const Points& x, Face f, Weights w) {
  return x[f[0]] * w[0] + x[f[1]] * w[1] + x[f[2]] * w[2];
}
template <std::size_t N>
inline void project(Points& x, const std::vector<double>& inv, const std::array<unsigned, N>& id,
                    const std::array<Vector, N>& g, double value, double alpha, double& lambda) {
  double denom = alpha;
  for (std::size_t i = 0; i < N; i++)
    denom += dot(g[i], g[i]) * inv[id[i]];
  double delta = (-value - alpha * lambda) / denom;
  lambda += delta;
  for (std::size_t i = 0; i < N; i++)
    x[id[i]] = x[id[i]] + g[i] * (inv[id[i]] * delta);
}
inline void membrane(Points& x, const std::vector<double>& inv, const Element& t, const Textile& fabric, double dt2,
                     Weights& lambda) {
  auto solve = [&](Weights w, double modulus, double& l) {
    auto d = interpolate(x, t.face, w);
    double length = norm(d);
    if (length < 1.e-10)
      throw std::domain_error("Collapsed warp or weft");
    auto dir = d * (1 / length);
    project(x, inv, t.face, {dir * w[0], dir * w[1], dir * w[2]}, length - 1, 1 / (modulus * t.area * dt2), l);
  };
  solve(t.u, fabric.crosswise, lambda[0]);
  solve(t.v, fabric.lengthwise, lambda[1]);
  auto u = interpolate(x, t.face, t.u), v = interpolate(x, t.face, t.v);
  auto g = [&](int i) { return u * t.v[i] + v * t.u[i]; };
  project(x, inv, t.face, {g(0), g(1), g(2)}, dot(u, v), 1 / (fabric.shear * t.area * dt2), lambda[2]);
}
inline double bend_scale(const Textile& t, const Fold& edge) {
  return std::lerp(1., t.warp_bend, edge.warp_share) * (edge.seam ? t.seam_bend : 1.);
}
// C(theta) = theta + h * theta^3. Project its exact derivative so the
// rest tangent stays unchanged while concentrated folds cost more energy.
inline double bend_constraint(double angle, double h, std::array<Vector, 4>& gradient) {
  double b = h * angle * angle;
  for (auto& g : gradient)
    g = g * (1 + 3 * b);
  return angle * (1 + b);
}
struct Angle {
  double radians;
  std::array<Vector, 4> gradient;
};
inline Angle dihedral(const Points& x, const Fold& fold) {
  auto [a, b, c, d] = fold.id;
  auto e = x[b] - x[a], p = x[c] - x[a], q = x[d] - x[a];
  auto n = cross(e, p), m = cross(q, e);
  double l = norm(e), n2 = dot(n, n), m2 = dot(m, m);
  if (l < 1.e-10 || std::min(n2, m2) < 1.e-24)
    throw std::domain_error("Collapsed fold");
  double angle = std::atan2(dot(cross(n, m), e) / l, dot(n, m));
  auto dc = n * (-l / n2), dd = m * (-l / m2);
  auto db = (dc * dot(p, e) + dd * dot(q, e)) * (-1 / (l * l));
  return {angle, {(db + dc + dd) * -1, db, dc, dd}};
}
struct Ball {
  Vector center;
  double radius;
  Vector tangent{0, 0, 1};
};
// A rotating limb carries material points on its surface. Translate and
// transport the old radial direction through the shortest arc of its axis.
inline Vector transport(Vector v, Vector from, Vector to) {
  auto k = cross(from, to);
  auto denom = 1 + dot(from, to);
  if (denom < 1.e-9)
    throw std::invalid_argument("Ambiguous limb turn");
  return v + cross(k, v) + cross(k, cross(k, v)) * (1 / denom);
}
struct Anchor {
  unsigned id;
  Vector goal;
  double stiffness;
};
struct Skin {
  Points x;
  std::vector<Face> faces;
  std::vector<unsigned> region;
};
struct Drive {
  std::vector<Ball> body;
  std::vector<Anchor> supports;
  Skin skin;
};
struct Bounds {
  Vector lo, hi;
  void enclose(Vector p) {
    lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
    hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
  }
  bool near(const Bounds& b, double pad) const {
    return lo.x <= b.hi.x + pad && hi.x >= b.lo.x - pad && lo.y <= b.hi.y + pad && hi.y >= b.lo.y - pad &&
           lo.z <= b.hi.z + pad && hi.z >= b.lo.z - pad;
  }
};
inline Bounds box(const Points& x, Face f) {
  Bounds b{x[f[0]], x[f[0]]};
  b.enclose(x[f[1]]);
  b.enclose(x[f[2]]);
  return b;
}
// Keep the two sets of barycentric coordinates. Friction must subtract
// the motion of the same material point on the skin, including rotation.
struct SkinContact {
  Face face;
  Weights w;
  Vector goal, travel, n;
  bool solve(Points& x, const Points& old, const std::vector<double>& inv, const Textile& m) const {
    auto p = interpolate(x, face, w);
    double push = m.skin - dot(p - goal, n);
    if (push <= 0)
      return false;
    double mass = 0;
    for (int k = 0; k < 3; ++k)
      mass += inv[face[k]] * w[k] * w[k];
    auto corr = cloth::traction(p - interpolate(old, face, w) - travel, n, push, m.friction) * (1 / mass);
    for (int k = 0; k < 3; ++k)
      x[face[k]] = x[face[k]] + corr * (inv[face[k]] * w[k]);
    return true;
  }
};
struct SkinIndex {
  const Skin& skin;
  std::vector<Bounds> leaf, block;
  static constexpr unsigned batch = 16;
  explicit SkinIndex(const Skin& s) : skin(s) {
    for (auto f : s.faces) {
      auto b = box(s.x, f);
      if (leaf.size() % batch == 0)
        block.push_back(b);
      else {
        block.back().enclose(b.lo);
        block.back().enclose(b.hi);
      }
      leaf.push_back(b);
    }
  }
  template <class Visit> void query(const Assembly& a, const Points& x, double pad, Visit visit) const {
    if (block.empty())
      return;
    for (auto f : a.surface.faces) {
      auto b = box(x, f);
      for (unsigned j = 0; j < block.size(); ++j) {
        if (!b.near(block[j], pad))
          continue;
        for (unsigned k = j * batch; k < std::min<std::size_t>((j + 1) * batch, leaf.size()); ++k) {
          if (!b.near(leaf[k], pad))
            continue;
          auto g = skin.faces[k];
          auto c = collision::distance({x[f[0]], x[f[1]], x[f[2]]},
                                       collision::Triangle{skin.x[g[0]], skin.x[g[1]], skin.x[g[2]]});
          if (c.gap < pad)
            visit(f, g, c);
        }
      }
    }
  }
  auto contacts(const Assembly& a, const Points& x, const Points& old, const Skin& prev, double pad) const {
    std::vector<SkinContact> set;
    query(a, x, pad, [&](Face f, Face g, const collision::Distance& c) {
      auto prior = interpolate(prev.x, g, c.b.weights);
      auto delta = interpolate(old, f, c.a.weights) - prior;
      auto n = c.normal;
      if (c.gap < 1.e-7 && norm(delta) > 1.e-9)
        n = delta * (1 / norm(delta));
      else if (dot(delta, n) < 0)
        n = n * (-1);
      set.push_back({f, c.a.weights, c.b.point, c.b.point - prior, n});
    });
    return set;
  }
};
// Closest point over the entire triangle, including the interiors of edges.
inline Weights nearest(Vector p, Vector a, Vector b, Vector c) {
  auto u = b - a, v = c - a;
  auto d1 = dot(u, p - a), d2 = dot(v, p - a);
  if (d1 <= 0 && d2 <= 0)
    return {1, 0, 0};
  auto d3 = dot(u, p - b), d4 = dot(v, p - b);
  if (d3 >= 0 && d4 <= d3)
    return {0, 1, 0};
  double z = d1 * d4 - d3 * d2;
  if (z <= 0 && d1 >= 0 && d3 <= 0) {
    double t = d1 / (d1 - d3);
    return {1 - t, t, 0};
  }
  auto d5 = dot(u, p - c), d6 = dot(v, p - c);
  if (d6 >= 0 && d5 <= d6)
    return {0, 0, 1};
  double y = d5 * d2 - d1 * d6;
  if (y <= 0 && d2 >= 0 && d6 <= 0) {
    double t = d2 / (d2 - d6);
    return {1 - t, 0, t};
  }
  double x = d3 * d6 - d5 * d4;
  if (x <= 0 && d4 >= d3 && d5 >= d6) {
    double t = (d4 - d3) / (d4 - d3 + d5 - d6);
    return {0, 1 - t, t};
  }
  double sum = x + y + z;
  return {x / sum, y / sum, z / sum};
}
struct Pair {
  Face face;
  unsigned body;
};
inline auto candidates(const Points& x, const Assembly& a, const Drive& d, double pad) {
  std::vector<Pair> pairs;
  if (d.body.empty())
    return pairs;
  for (auto f : a.surface.faces) {
    auto p = x[f[0]], q = x[f[1]], r = x[f[2]];
    auto mid = (p + q + r) * (1. / 3);
    double h = std::max({norm(p - mid), norm(q - mid), norm(r - mid)}) + pad;
    for (unsigned i = 0; i < d.body.size(); ++i) {
      auto& b = d.body[i];
      auto off = mid - b.center;
      if (dot(off, off) > (h + b.radius) * (h + b.radius))
        continue;
      auto w = nearest(b.center, p, q, r);
      if (norm(interpolate(x, f, w) - b.center) < b.radius + pad)
        pairs.push_back({f, i});
    }
  }
  return pairs;
}
inline double contact(const Points& x, Pair pair, const Drive& drive, Weights& w, Vector& n) {
  auto [f, i] = pair;
  auto [c, r, tangent] = drive.body[i];
  w = nearest(c, x[f[0]], x[f[1]], x[f[2]]);
  auto delta = interpolate(x, f, w) - c;
  double l = norm(delta);
  if (!(l > 1.e-10))
    throw std::domain_error("Surface passed through body center");
  n = delta * (1 / l);
  return l - r;
}
inline double min_gap(const Points& x, const Assembly& a, const Drive& d, double limit) {
  double result = limit;
  SkinIndex(d.skin).query(a, x, limit,
                          [&](Face, Face, const collision::Distance& c) { result = std::min(result, c.gap); });
  for (auto pair : candidates(x, a, d, limit)) {
    Weights w;
    Vector n;
    result = std::min(result, contact(x, pair, d, w, n));
  }
  return result;
}
inline bool separate(Points& x, const Points& old, const std::vector<double>& inv, const Pair& pair, const Drive& d,
                     const Drive& prev, const Textile& fabric) {
  Weights w;
  Vector n;
  double push = fabric.skin - contact(x, pair, d, w, n);
  if (push <= 0)
    return false;
  auto [f, i] = pair;
  double mass = 0;
  for (int j = 0; j < 3; j++)
    mass += w[j] * w[j] * inv[f[j]];
  auto prior = interpolate(old, f, w) - prev.body[i].center;
  auto slide = interpolate(x, f, w) - d.body[i].center - transport(prior, prev.body[i].tangent, d.body[i].tangent);
  auto corr = cloth::traction(slide, n, push, fabric.friction) * (1 / mass);
  for (int j = 0; j < 3; j++)
    x[f[j]] = x[f[j]] + corr * (inv[f[j]] * w[j]);
  return true;
}
// Woven yarns stiffen once the initial crimp straightens. This inequality
// is unilateral: slack material must still be free to gather into folds.
inline void limit_extension(const Element& t, Points& x, const std::vector<double>& inv, double limit,
                            double minimum = .70) {
  // The maximum stretch can lie along a bias, even with both yarns
  // at rest length. Diagonalise the 2x2 metric in pattern coordinates.
  auto u = interpolate(x, t.face, t.u), v = interpolate(x, t.face, t.v);
  double a = dot(u, u), b = dot(u, v), d = dot(v, v);
  double delta = std::sqrt((a - d) * (a - d) + 4 * b * b);
  double hi = .5 * (a + d + delta), lo = .5 * (a + d - delta);

  if (hi <= limit * limit && lo >= minimum * minimum)
    return;
  double h = a - d;
  double p = delta > 1.e-14 ? std::sqrt(.5 * (1 + h / delta)) : 1.;
  double q = delta > 1.e-14 ? std::copysign(std::sqrt(.5 * (1 - h / delta)), b) : 0.;
  auto constrain = [&](double l, double i, double j, double target) {
    if (l < 1.e-10)
      throw std::domain_error("Singular panel");
    auto n = (u * i + v * j) * (1 / l);
    auto g = [&](int k) { return n * (i * t.u[k] + j * t.v[k]); };
    double lambda = 0;
    project(x, inv, t.face, {g(0), g(1), g(2)}, l - target, 0., lambda);
  };
  if (hi > limit * limit)
    constrain(std::sqrt(hi), p, q, limit);
  if (lo < minimum * minimum)
    constrain(std::sqrt(std::max(lo, 0.)), -q, p, minimum);
}
inline constexpr double fold_limit = 2.35;
// Leave angular room for the contact and metric corrections that follow.
// A hinge changes when either adjacent triangle moves, so evaluate its
// gradient again even if the elastic pass just processed this edge.
inline void limit_fold(Points& x, const std::vector<double>& inv, const Fold& edge, double relaxation) {
  constexpr double target = 2.26;
  auto [i, j, k, l] = edge.id;
  auto e = x[j] - x[i], n = cross(e, x[k] - x[i]), m = cross(x[l] - x[i], e);
  // Reject shallow folds before evaluating the signed angle. The squared
  // cosine threshold is conservative for the target above.
  double pair = dot(n, m);
  if (pair >= 0 || pair * pair <= .39 * dot(n, n) * dot(m, m))
    return;
  auto [theta, g] = dihedral(x, edge);
  if (std::abs(theta) <= target)
    return;
  double guard = 0;
  project(x, inv, edge.id, g, relaxation * (theta - std::copysign(target, theta)), 0., guard);
}
inline cloth::State step(const Assembly& a, const Textile& fabric, const cloth::State& old, const Drive& prev,
                         const Drive& d, double dt) {
  fabric.validate();
  const auto& inv = a.surface.inverse_mass;
  if (d.body.size() != prev.body.size() || inv.size() != old.x.size() || inv.size() != old.velocity.size() || !(dt > 0))
    throw std::invalid_argument("Inconsistent sewn surface");
  double dt2 = dt * dt, decay = std::exp(-dt * fabric.damping);
  cloth::State out{old.x, Points(inv.size())};
  auto& x = out.x;
  for (unsigned i = 0; i < x.size(); i++)
    x[i] = old.x[i] + old.velocity[i] * (dt * decay) + Vector{0, 0, -9.81 * dt2};
  auto self = cloth::contacts(a.surface, old.x, x, 2 * fabric.skin);
  cloth::Fabric f;
  f.gap = 2 * fabric.skin;
  f.self_friction = fabric.self_friction;
  // Orient refreshed features consistently with the last accepted side.
  auto refresh = [&](double gap) {
    auto refreshed = cloth::contacts(a.surface, x, x, gap);
    for (auto& c : refreshed) {
      Vector delta{};
      for (auto [i, w] : std::views::zip(c.ids, c.weights))
        delta = delta + old.x[i] * w;
      if (c.separation < 1.e-7 && norm(delta) > 1.e-9)
        c.normal = delta * (1 / norm(delta));
      else if (dot(c.normal, delta) < 0)
        c.normal = c.normal * (-1);
    }
    return refreshed;
  };
  if (prev.skin.faces != d.skin.faces || prev.skin.x.size() != d.skin.x.size())
    throw std::invalid_argument("Skin topology changed during motion");
  SkinIndex index(d.skin);
  auto contact_set = index.contacts(a, x, old.x, prev.skin, fabric.skin + .007);
  auto project_skin = [&](const Textile& material) {
    for (auto& c : contact_set)
      out.body_contacts += c.solve(x, old.x, inv, material);
  };
  auto pairs = candidates(x, a, d, fabric.skin + .005);
  std::vector<Weights> stretch(a.elements.size());
  std::vector<double> bend(a.folds.size());
  Points anchor(d.supports.size());
  for (int pass = 0; pass < fabric.passes; ++pass) {
    for (unsigned j = 0; j < a.elements.size(); ++j) {
      unsigned k = pass % 2 ? a.elements.size() - 1 - j : j;
      membrane(x, inv, a.elements[k], fabric, dt2, stretch[k]);
    }
    if (pass % 2 == 0)
      for (unsigned k = 0; k < a.folds.size(); ++k) {
        auto& edge = a.folds[k];
        auto [angle, g] = dihedral(x, edge);
        double compliance = 1 / (edge.factor * fabric.bending * bend_scale(fabric, edge) * dt2);
        double value = bend_constraint(angle, fabric.hardening, g);
        project(x, inv, edge.id, g, value, compliance, bend[k]);
        // Finite thickness limits curvature before the signed angle wraps.
        constexpr double limit = fold_limit;
        if (fabric.coupled)
          limit_fold(x, inv, edge, .45);
        else if (std::abs(angle) > limit) {
          double guard = 0;
          project(x, inv, edge.id, g, angle - std::copysign(limit, angle), 0., guard);
        }
      }
    for (unsigned k = 0; k < anchor.size(); ++k) {
      auto [i, p, stiffness] = d.supports[k];
      double alpha = 1 / (stiffness * dt2);
      auto dl = (p - x.at(i) - anchor[k] * alpha) * (1 / (alpha + inv[i]));
      anchor[k] = anchor[k] + dl;
      x[i] = x[i] + dl * inv[i];
    }
    if (pass == fabric.passes / 2) {
      pairs = candidates(x, a, d, fabric.skin + .003);
      self = refresh(f.gap);
      contact_set = index.contacts(a, x, old.x, prev.skin, fabric.skin + .003);
    }
    for (int count = 0; count < 2; count++)
      for (unsigned i = 0; i < a.elements.size(); ++i)
        limit_extension(a.elements[(count + pass) % 2 ? i : a.elements.size() - 1 - i], x, inv, fabric.straight_ratio,
                        fabric.minimum_ratio);
    for (auto& c : self)
      out.self_contacts += c.solve(a.surface, old.x, x, f);
    project_skin(fabric);
    for (auto p : pairs)
      out.body_contacts += separate(x, old.x, inv, p, d, prev, fabric);
  }
  // The main solve already applied Coulomb friction. During positional
  // stabilization, repeated projection of the same tangential travel can
  // lock a pleat against the body. Preserve normal clearance throughout.
  auto stabilization = fabric;
  if (fabric.coupled) {
    stabilization.friction = 0;
    f.self_friction = 0;
  }
  // Iterate the unilateral metric and contact constraints together. The
  // final contact-only solve can otherwise concentrate all the remaining
  // strain in a single triangle. Rebuild the contact set as folds slide.
  for (int pass = 0; pass < fabric.refinement; ++pass) {
    if (pass % (fabric.coupled ? 16 : 24) == 0)
      contact_set = index.contacts(a, x, old.x, prev.skin, fabric.skin + .003);
    if (pass % (fabric.coupled ? 12 : 8) == 0) {
      pairs = candidates(x, a, d, fabric.skin + .004);
      self = refresh(f.gap);
    }
    if (fabric.coupled)
      for (unsigned j = 0; j < a.folds.size(); ++j)
        limit_fold(x, inv, a.folds[pass % 2 ? j : a.folds.size() - 1 - j], .11);
    for (unsigned i = 0; i < a.elements.size(); ++i)
      limit_extension(a.elements[pass % 2 ? i : a.elements.size() - 1 - i], x, inv, fabric.straight_ratio,
                      fabric.minimum_ratio);
    for (auto& c : self)
      out.self_contacts += c.solve(a.surface, old.x, x, f);
    project_skin(stabilization);
    for (auto p : pairs)
      out.body_contacts += separate(x, old.x, inv, p, d, prev, stabilization);
  }
  // Refresh the closest features after the membrane solve. Corrections can
  // shift contact from the interior to an edge in one projection pass.
  for (int sweep = 0; sweep < 10; sweep++) {
    if (sweep >= 4 && cloth::crossings(a.surface, out) == 0)
      break;
    if (sweep == 4)
      pairs = candidates(x, a, d, fabric.skin + .003);
    if (sweep % 2 == 0 || sweep == 3)
      contact_set = index.contacts(a, x, old.x, prev.skin, fabric.skin + .001);
    auto close = refresh(f.gap * .85);
    for (int sub = 0; sub < 4; sub++) {
      if (fabric.coupled && sweep < 3)
        for (auto& t : a.elements)
          limit_extension(t, x, inv, fabric.straight_ratio, fabric.minimum_ratio);
      for (auto& c : close)
        c.solve(a.surface, old.x, x, f);
      project_skin(stabilization);
      for (auto p : pairs)
        separate(x, old.x, inv, p, d, prev, stabilization);
    }
  }
  for (unsigned i = 0; i < x.size(); i++) {
    if (!finite(x[i]))
      throw std::runtime_error("Divergent drape");
    out.velocity[i] = (x[i] - old.x[i]) * (1 / dt);
  }
  return out;
}
} // namespace ib::sew
