// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.drape;
import std;
export import inbetween.sewn_morph;
export import inbetween.surface_limit;

export namespace ib::drape {
using morph::Chart;
using morph::Guide;
using morph::ramp;
using surface::Box;
using surface::cross;
using surface::dot;
using surface::Face;
using surface::V;
using Points = std::vector<V>;
using Scalars = std::vector<double>;
using Faces = std::vector<Face>;
using Patterns = std::array<std::vector<Guide>, 3>;
struct Leg {
  V hip, knee, ankle;
};
using Legs = std::array<Leg, 2>;
struct Surface {
  Points points;
  Faces faces;
};
struct Style {
  double strength = 1, cuff_radius = .079, cuff_lift = .010, cuff_strength = .26;
  double clearance = .00065;
  bool operator==(const Style&) const = default;
};
struct Drawing {
  Surface cloth;
  Points normals;
  Scalars displacement;
  std::vector<float> material;
  int self, lower, upper;
};
V operator+(V a, V b) {
  return {a.x + b.x, a.y + b.y, a.z + b.z};
}
V operator*(V a, double s) {
  return {a.x * s, a.y * s, a.z * s};
}
V operator/(V a, double s) {
  return a * (1 / s);
}
double length(V a) {
  return std::sqrt(dot(a, a));
}
V unit(V a) {
  return a / std::max(1.e-12, length(a));
}
bool finite(V a) {
  return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
}
void require(bool ok, const char* why) {
  if (!ok)
    throw std::invalid_argument(why);
}
void validate(const Surface& s) {
  require(!s.faces.empty() && s.faces.size() < 2000000 && s.points.size() < 1000000, "Invalid mesh size");
  for (auto v : s.points)
    require(finite(v), "Invalid position");
  for (auto f : s.faces) {
    for (int i : f.id)
      require(i >= 0 && std::size_t(i) < s.points.size(), "Invalid mesh index");
    auto [a, b, c] = f.id;
    require(a != b && b != c && a != c, "Repeated corner");
  }
}
Points normals(const Points& x, const Faces& faces, double sign = 1, bool weighted = false) {
  Points n(x.size());
  for (auto f : faces) {
    auto [a, b, c] = f.id;
    auto v = cross(x[b] - x[a], x[c] - x[a]);
    if (!weighted)
      v = unit(v);
    for (int i : f.id)
      n[i] = n[i] + v * sign;
  }
  for (auto& v : n)
    v = unit(v);
  return n;
}
struct Graph {
  std::vector<std::vector<int>> row;
  Graph(int n, const Faces& faces) : row(n) {
    for (auto f : faces)
      for (int a : f.id)
        for (int b : f.id)
          if (a != b)
            row[a].push_back(b);
    for (auto& r : row) {
      std::ranges::sort(r);
      r.erase(std::ranges::unique(r).begin(), r.end());
      require(!r.empty(), "Unused vertex");
    }
  }
  template <class T>
  std::vector<T> smooth(std::vector<T> x, int count, double amount = 1, bool normalize = false) const {
    auto y = x;
    for (int k = 0; k < count; k++) {
      for (std::size_t i = 0; i < row.size(); i++) {
        T sum{};
        for (int j : row[i])
          sum = sum + x[j];
        y[i] = x[i] * (1 - amount) + sum * (amount / row[i].size());
        if constexpr (std::same_as<T, V>)
          if (normalize)
            y[i] = unit(y[i]);
      }
      x.swap(y);
    }
    return x;
  }
};
Chart operator+(Chart a, Chart b) {
  return {a.side + b.side, a.row + b.row, a.cosine + b.cosine, a.sine + b.sine};
}
Chart operator*(Chart a, double s) {
  return {a.side * s, a.row * s, a.cosine * s, a.sine * s};
}
// Each level uses one shared edge order for the linear mesh, smooth goal and chart.
struct Refinement {
  struct Edge {
    int a, b;
    std::vector<int> opposite;
  };
  Graph graph;
  std::vector<Edge> edges;
  std::vector<std::vector<int>> border;
  Faces faces;
  Refinement(int n, const Faces& old) : graph(n, old), border(n), faces(old.size() * 4) {
    std::map<std::pair<int, int>, int> ids;
    for (auto f : old)
      for (int k = 0; k < 3; k++)
        ids[std::minmax(f.id[k], f.id[(k + 1) % 3])] = 0;
    for (auto& [key, id] : ids) {
      id = n + int(edges.size());
      edges.push_back({key.first, key.second, {}});
    }
    for (std::size_t i = 0; i < old.size(); i++) {
      auto [a, b, c] = old[i].id;
      auto mid = [&](int p, int q, int r) {
        int j = ids.at(std::minmax(p, q));
        edges[j - n].opposite.push_back(r);
        return j;
      };
      int ab = mid(a, b, c), bc = mid(b, c, a), ca = mid(c, a, b);
      faces[i] = {a, ab, ca};
      faces[i + old.size()] = {ab, b, bc};
      faces[i + 2 * old.size()] = {ca, bc, c};
      faces[i + 3 * old.size()] = {ab, bc, ca};
    }
    for (auto& [a, b, op] : edges) {
      require(op.size() <= 2, "Non-manifold edge");
      if (op.size() == 1) {
        border[a].push_back(b);
        border[b].push_back(a);
      }
    }
    for (auto& r : border)
      require(r.empty() || r.size() == 2, "Non-manifold border");
  }
  template <class T> std::vector<T> apply(const std::vector<T>& x, bool linear) const {
    auto out = x;
    if (!linear)
      for (std::size_t i = 0; i < x.size(); i++) {
        auto& b = border[i];
        auto& r = b.empty() ? graph.row[i] : b;
        double k = b.empty() ? (r.size() == 3 ? .1875 : .375 / r.size()) : .125;
        out[i] = x[i] * (1 - k * r.size());
        for (int j : r)
          out[i] = out[i] + x[j] * k;
      }
    for (auto& [a, b, op] : edges) {
      auto v = (x[a] + x[b]) * .5;
      if (!linear && op.size() == 2)
        v = v * .75 + (x[op[0]] + x[op[1]]) * .125;
      out.push_back(v);
    }
    return out;
  }
};
std::vector<Chart> coordinates(const Surface& s) {
  validate(s);
  auto& f = s.faces;
  require(f.size() % 280 == 0, "Expected four 35-row panels");
  int cols = int(f.size() / 280);
  std::vector<Chart> out(s.points.size());
  for (int i = 0; i < int(f.size()) / 2; i++) {
    int panel = i / (cols * 35), row = i / cols % 35, col = i % cols;
    int side = panel >= 2 ? 1 : -1, front = panel % 2 ? 1 : -1;
    auto a = f[2 * i], b = f[2 * i + 1];
    if (side * front < 0) {
      std::swap(a.id[1], a.id[2]);
      std::swap(b.id[1], b.id[2]);
    }
    bool diag = a.id[0] == b.id[0];
    require(a.id[2] == b.id[diag ? 1 : 2] && b.id[0] == a.id[diag ? 0 : 1], "Invalid panel winding");
    int id[] = {a.id[0], a.id[1], b.id[2], b.id[1]};
    for (int k = 0; k < 4; k++) {
      double phi = (col + k % 2) * front * std::numbers::pi / cols;
      out[id[k]] = {double(side), double(row + k / 2), std::cos(phi), std::sin(phi)};
    }
  }
  for (auto p : out)
    require(p.side != 0, "Missing chart coordinate");
  return out;
}
Box combine(Box a, Box b) {
  return {{std::min(a.l.x, b.l.x), std::min(a.l.y, b.l.y), std::min(a.l.z, b.l.z)},
          {std::max(a.h.x, b.h.x), std::max(a.h.y, b.h.y), std::max(a.h.z, b.h.z)}};
}
// Both endpoints bound the whole motion. Reuse stationary obstacle trees across projections.
struct Tree {
  int size;
  std::vector<int> ids;
  std::vector<Box> boxes, query;
  Tree(const Points& x, const Points& y, const Faces& f)
      : size(std::bit_ceil(unsigned(f.size()))), ids(size, -1), boxes(2 * size), query(f.size()) {
    Box range{};
    for (std::size_t i = 0; i < f.size(); i++) {
      auto p = x[f[i].id[0]];
      Box b{p, p};
      for (int j : f[i].id)
        b = combine(b, combine({x[j], x[j]}, {y[j], y[j]}));
      query[i] = b;
      auto v = b.l + b.h;
      range = i ? combine(range, {v, v}) : Box{v, v};
      ids[i] = int(i);
    }
    auto key = [](double a, double b) {
      unsigned v = unsigned(std::clamp(a / std::max(b, 1.e-10), 0., 1.) * 1023);
      v = (v | v << 16) & 0x030000ff;
      v = (v | v << 8) & 0x0300f00f;
      v = (v | v << 4) & 0x030c30c3;
      return (v | v << 2) & 0x09249249;
    };
    auto d = range.h - range.l;
    std::vector<unsigned> keys;
    for (auto b : query) {
      auto v = b.l + b.h - range.l;
      keys.push_back(key(v.x, d.x) | (key(v.y, d.y) << 1) | (key(v.z, d.z) << 2));
    }
    std::sort(ids.begin(), ids.begin() + f.size(), [&](int a, int b) { return keys[a] < keys[b]; });
    // Padding must not replicate a real triangle down every empty branch.
    constexpr double inf = std::numeric_limits<double>::infinity();
    constexpr Box empty{{inf, inf, inf}, {-inf, -inf, -inf}};
    for (int j = 0; j < size; j++)
      boxes[j + size] = ids[j] < 0 ? empty : query[ids[j]];
    for (int j = size - 1; j > 0; j--)
      boxes[j] = combine(boxes[2 * j], boxes[2 * j + 1]);
  }
};
struct Obstacle {
  const Surface& mesh;
  Tree tree;
  explicit Obstacle(const Surface& s) : mesh(s), tree((validate(s), s.points), s.points, s.faces) {}
};
struct Contacts {
  const Graph& graph;
  const Faces& faces;
  const Obstacle& lower;
  const Obstacle& upper;
  double clearance;
  int limit(const Points& x, const Points& goal, Scalars& weights, const Obstacle* other = nullptr) const {
    return limit(Tree(x, goal, faces), x, goal, weights, other);
  }
  int limit(const Tree& self, const Points& x, const Points& goal, Scalars& weights,
            const Obstacle* other = nullptr) const {
    auto& t = other ? other->tree : self;
    return surface::restrict_surface(
        int(faces.size()), x.data(), goal.data(), faces.data(), self.query.data(), t.size,
        other ? other->mesh.points.data() : x.data(), other ? other->mesh.points.data() : goal.data(),
        other ? other->mesh.faces.data() : faces.data(), t.boxes.data(), t.ids.data(), weights.data(), !other, 0.);
  }
  Points project(const Points& x, const Points& goal, int spread = 5) const {
    Tree self(x, goal, faces);
    Scalars w(x.size(), 1.);
    auto apply = [&](const Tree& t, const Points& y, const Points& end, const Faces& b, bool same) {
      surface::restrict_surface(int(faces.size()), x.data(), goal.data(), faces.data(), self.query.data(), t.size,
                                y.data(), end.data(), b.data(), t.boxes.data(), t.ids.data(), w.data(), same,
                                clearance);
    };
    for (auto o : {&lower, &upper})
      apply(o->tree, o->mesh.points, o->mesh.points, o->mesh.faces, false);
    apply(self, x, goal, faces, true);
    for (int k = 0; k < spread; k++) {
      auto avg = graph.smooth(w, 1);
      for (std::size_t i = 0; i < w.size(); i++)
        w[i] = std::min(w[i], avg[i]);
    }
    auto out = x;
    for (std::size_t i = 0; i < w.size(); i++)
      out[i] = x[i] + (goal[i] - x[i]) * w[i];
    return out;
  }
};
struct Fold {
  double fit, cuff, height;
};
// The chart and guides determine three fixed relief fields. Only their blend depends on the pose.
using Fields = std::array<std::vector<morph::Sample>, 3>;
Fields prepare_fields(const std::vector<Chart>& uv, const Patterns& patterns, double strength) {
  Fields fields;
  require(patterns[0].size() == patterns[1].size() && patterns[1].size() == patterns[2].size(),
          "Unmatched fold guides");
  std::vector<int> sign(patterns[0].size());
  for (int stage = 0; stage < 3; stage++) {
    auto& pat = patterns[stage];
    for (std::size_t j = 0; j < pat.size(); j++) {
      auto g = pat[j];
      for (double v : {g.row0, g.u0, g.row1, g.u1, g.bow, g.width, g.mm})
        require(std::isfinite(v), "Nonfinite guide");
      require(sign[j] * g.mm >= 0, "Fold changed orientation");
      if (g.mm != 0)
        sign[j] = g.mm > 0 ? 1 : -1;
    }
    auto& sample = fields[stage];
    sample.resize(uv.size());
    double full[] = {1, 1};
    require(
        !morph::sewn_morph(int(uv.size()), uv.data(), int(pat.size()), pat.data(), full, 0, 1, strength, sample.data()),
        "Invalid guide");
  }
  return fields;
}
std::vector<Fold> blend(const std::vector<Chart>& uv, const Fields& fields, const Legs& pose) {
  std::array<double, 2> bend;
  for (int k = 0; k < 2; k++) {
    auto [a, b, c] = pose[k];
    auto thigh = b - a, shin = c - b;
    require(finite(a) && finite(b) && finite(c) && length(thigh) > 1e-8 && length(shin) > 1e-8, "Invalid leg");
    bend[k] = std::acos(std::clamp(dot(unit(thigh), unit(shin)), -1., 1.)) * 180 / std::numbers::pi;
  }
  std::vector<morph::Sample> mix(uv.size());
  std::vector<Fold> out(uv.size());
  for (int stage = 0; stage < 3; stage++) {
    auto& sample = fields[stage];
    require(sample.size() == uv.size(), "Invalid fold field");
    for (std::size_t i = 0; i < uv.size(); i++) {
      double angle = bend[uv[i].side > 0], mid = ramp(42, 96, angle), deep = ramp(96, 153, angle);
      double w = std::array{1 - mid, mid - deep, deep}[stage];
      auto& m = mix[i];
      m.weight += w * sample[i].weight;
      m.displacement += w * sample[i].displacement;
      m.valley += w * sample[i].valley;
    }
  }
  for (std::size_t i = 0; i < uv.size(); i++) {
    auto m = mix[i];
    double a = bend[uv[i].side > 0];
    out[i] = {std::sqrt(std::clamp(m.weight * (.31 + .69 * ramp(54, 153, a)), 0., 1.)),
              m.weight * (.16 + .84 * ramp(55, 153, a)),
              .014 * std::tanh((2.72 * m.displacement + .63 * m.valley) / .014)};
  }
  return out;
}
std::vector<Fold> evaluate(const std::vector<Chart>& uv, const Patterns& patterns, const Legs& pose, double strength) {
  return blend(uv, prepare_fields(uv, patterns, strength), pose);
}
V cuff_delta(V x, Chart uv, const Legs& pose, double weight, Style style) {
  auto [side, row, c, s] = uv;
  auto [hip, knee, ankle] = pose[side > 0];
  V lateral = pose[1].hip - pose[0].hip, up{0, 0, 1};
  lateral.z = 0;
  require(length(lateral) > 1e-6, "Degenerate hip axis");
  lateral = unit(lateral);
  auto forward = cross(up, lateral), out = lateral * side, shin = unit(knee - ankle);
  double u = std::atan2(s, c);
  auto rim = out * std::cos(u) + (forward * 1.07 - up * .18) * std::sin(u);
  auto target =
      ankle + shin * (.033 + (35 - row) * .026) + up * style.cuff_lift + forward * .015 + rim * style.cuff_radius;
  auto delta = (target - x) * (weight * style.cuff_strength * ramp(25, 35, row));
  auto rel = x - ankle;
  double rise = std::clamp(.010 + .012 * std::cos(u) - .009 * std::sin(u) - rel.z - delta.z, 0., .079);
  double toe = ramp(.045, .165, dot(rel, forward)), hem = std::clamp((row - 29) / 6, 0., 1.);
  double gain = weight * std::min(style.cuff_strength / .26, 1.);
  delta = delta + (up * .045 - forward * .068) * (gain * toe * ramp(25, 31, row) * ramp(0, .135, .110 - rel.z));
  delta.z += gain * (1 - toe) * hem * (2 - hem) * rise;
  auto centre = knee + (ankle - knee) * std::clamp((row - 21) / 14, 0., 1.);
  return delta - out * (.60 * (style.cuff_strength / .26) * std::clamp(dot(x - centre, out) - .085, 0., .065) *
                        morph::bell((row - 24) / 5) * weight);
}
class Drape {
  Faces original;
  int count;
  Refinement first, second;
  Graph graph;
  std::vector<Chart> uv;
  std::vector<float> panels;
  Points fair(Points x, Points goal, const Contacts& contact) const {
    auto wide = graph.smooth(normals(goal, second.faces, -1), 5, .82, true);
    goal = graph.smooth(goal, 14, .73);
    wide = graph.smooth(graph.smooth(wide, 1, 1, true), 13, .75, true);
    Scalars retreat(x.size());
    for (std::size_t i = 0; i < x.size(); i++)
      retreat[i] = dot(x[i] - goal[i], wide[i]);
    retreat = graph.smooth(retreat, 7);
    for (std::size_t i = 0; i < x.size(); i++)
      goal[i] = goal[i] + wide[i] * std::clamp(.85 * retreat[i], 0., .006);
    for (int k = 8; k > 0; k--) {
      auto target = x;
      for (std::size_t i = 0; i < x.size(); i++)
        target[i] = x[i] + (goal[i] - x[i]) / k;
      x = contact.project(x, target);
    }
    return x;
  }
  Points fit(const Points& x, const std::vector<Fold>& folds, const Legs& pose, Style style,
             const Contacts& contact) const {
    auto n = graph.smooth(normals(x, second.faces, -1), 5, .82, true);
    auto big = graph.smooth(n, 16), goal = graph.smooth(x, 50);
    for (std::size_t i = 0; i < x.size(); i++) {
      auto normal = unit(big[i]), change = goal[i] - x[i];
      change = change + normal * std::clamp(-dot(change, normal), 0., .008);
      goal[i] = x[i] + change * (.82 * folds[i].fit) + cuff_delta(x[i], uv[i], pose, folds[i].cuff, style);
    }
    auto q = x;
    auto relax = [&](Points& y, double amount, int passes) {
      auto avg = graph.smooth(y, passes);
      for (std::size_t i = 0; i < x.size(); i++)
        y[i] = y[i] + (avg[i] - y[i]) * (amount * folds[i].fit);
    };
    for (int k = 10; k > 0; k--) {
      auto delta = q;
      for (std::size_t i = 0; i < x.size(); i++)
        delta[i] = q[i] - x[i];
      auto target = graph.smooth(delta, 6);
      for (std::size_t i = 0; i < x.size(); i++)
        target[i] = q[i] + (goal[i] - q[i]) / k + (target[i] - delta[i]) * (.78 * folds[i].fit);
      if (k <= 2)
        for (int j = 0; j < 7; j++)
          relax(target, .68, 1);
      q = contact.project(q, target, 14);
    }
    for (int j = 0; j < 4; j++) {
      auto target = q;
      relax(target, .82, 5);
      q = contact.project(q, target);
    }
    return q;
  }
  void shade(Drawing& out) const {
    auto& x = out.cloth.points;
    auto& z = out.displacement;
    auto n = graph.smooth(normals(x, second.faces, -1), 1, .56, true), big = graph.smooth(n, 13);
    auto smooth = graph.smooth(z, 13);
    Points slope(n.size());
    for (std::size_t i = 0; i < n.size(); i++) {
      n[i] = unit(n[i] * .58 + unit(big[i]) * .42);
      auto a = uv[i];
      for (int j : graph.row[i]) {
        auto b = uv[j];
        double u = std::atan2(b.sine * a.cosine - b.cosine * a.sine, b.cosine * a.cosine + b.sine * a.sine) * 8 /
                   std::numbers::pi;
        double v = b.row - a.row;
        slope[i] = slope[i] + V{u, v, 0} * ((z[j] - z[i]) * 1000 / std::max(1e-6, u * u + v * v));
      }
      slope[i] = slope[i] / graph.row[i].size();
    }
    slope = graph.smooth(slope, 1, .45);
    out.normals = std::move(n);
    out.material.resize(37 * second.faces.size());
    for (std::size_t f = 0; f < second.faces.size(); f++) {
      auto p = out.material.data() + 37 * f;
      p[3] = panels[f % original.size()];
      p[10] = -2;
      for (int k = 0; k < 3; k++) {
        int i = second.faces[f].id[k];
        p[k] = float(i);
        p[4 + 2 * k] = float(uv[i].row);
        p[5 + 2 * k] = float(uv[i].sine);
        double bend = (smooth[i] - z[i]) * 1000;
        p[11 + k] = float(.52 * std::clamp(-z[i] * 1000, 0., 15.) + .48 * std::max(bend, 0.));
        p[14 + k] = float(.36 * std::clamp(z[i] * 1000, 0., 15.) + .64 * std::max(-bend, 0.));
        p[17 + k] = float(slope[i].x);
        p[20 + k] = float(slope[i].y);
      }
    }
  }

 public:
  explicit Drape(const Surface& raw, std::vector<float> tags = {})
      : original(raw.faces), count(int(raw.points.size())), first((validate(raw), count), original),
        second(count + int(first.edges.size()), first.faces),
        graph(count + int(first.edges.size() + second.edges.size()), second.faces),
        uv(second.apply(first.apply(coordinates(raw), false), false)), panels(std::move(tags)) {
    if (panels.empty())
      panels.resize(original.size(), 10);
    require(panels.size() == original.size(), "Panel tag count");
    for (float t : panels)
      require(t >= 0 && t < 255 && std::floor(t) == t, "Invalid panel tag");
  }
  template <class T> auto diffuse(std::vector<T> field, int iterations) const {
    require(field.size() == uv.size() && iterations >= 0, "Invalid field");
    return graph.smooth(std::move(field), iterations);
  }
  Fields prepare(const Patterns& patterns, double strength) const { return prepare_fields(uv, patterns, strength); }
  Drawing evaluate(const Surface& raw, const Surface& lower, const Surface& upper, const Legs& pose,
                   const Patterns& patterns, Style style = {}) const {
    return evaluate_prepared(raw, lower, upper, pose, prepare(patterns, style.strength), style);
  }
  Drawing evaluate_prepared(const Surface& raw, const Surface& lower, const Surface& upper, const Legs& pose,
                            const Fields& fields, Style style) const {
    require(raw.points.size() == std::size_t(count) && raw.faces.size() == original.size(), "Panel count changed");
    for (std::size_t i = 0; i < original.size(); i++)
      require(std::ranges::equal(original[i].id, raw.faces[i].id), "Panel order changed");
    for (auto v : raw.points)
      require(finite(v), "Invalid cloth");
    require(style.cuff_radius > 0 && style.cuff_radius < .3 && style.cuff_lift >= -.1 && style.cuff_lift <= .2 &&
                style.cuff_strength >= 0 && style.cuff_strength <= 1 && style.clearance >= 0 &&
                std::isfinite(style.clearance),
            "Invalid fit");
    auto folds = blend(uv, fields, pose);
    Obstacle body(lower), actor(upper);
    Contacts contact{graph, second.faces, body, actor, style.clearance};
    // Separate broad fitting from relief so contacts cannot leave detached strokes.
    auto fixed = fair(second.apply(first.apply(raw.points, true), true),
                      second.apply(first.apply(raw.points, false), false), contact);
    auto x = fit(fixed, folds, pose, style, contact);
    auto broad = graph.smooth(graph.smooth(normals(x, second.faces, -1), 3, .82, true), 6);
    Scalars h;
    for (auto fold : folds)
      h.push_back(fold.height);
    h = graph.smooth(h, 1, .3);
    auto q = x;
    for (auto& v : broad)
      v = unit(v);
    for (int k = 3; k > 0; k--) {
      auto goal = q;
      for (std::size_t i = 0; i < x.size(); i++)
        goal[i] = q[i] + (x[i] + broad[i] * h[i] - q[i]) / k;
      q = contact.project(q, goal, 9);
    }
    Drawing out{};
    for (std::size_t i = 0; i < x.size(); i++)
      out.displacement.push_back(dot(q[i] - x[i], broad[i]));
    Scalars weights(x.size(), 1);
    Tree final_tree(q, q, second.faces);
    out.self = contact.limit(final_tree, q, q, weights);
    out.lower = contact.limit(final_tree, q, q, weights, &body);
    out.upper = contact.limit(final_tree, q, q, weights, &actor);
    out.cloth = {std::move(q), second.faces};
    shade(out);
    return out;
  }
};
} // namespace ib::drape
