// SPDX-License-Identifier: AGPL-3.0-only
// Fold strokes for the streamed Lines renderer. All lengths are in metres.
export module inbetween.sewn_ink;
import std;
namespace ib::ink {
struct V {
  double x, y, z;
  V operator-(V b) const { return {x - b.x, y - b.y, z - b.z}; }
  V operator+(V b) const { return {x + b.x, y + b.y, z + b.z}; }
  V operator*(double s) const { return {x * s, y * s, z * s}; }
};
double dot(V a, V b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}
V cross(V a, V b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
double norm(V a) {
  return std::sqrt(dot(a, a));
}
double sat(double v) {
  return std::clamp(v, 0., 1.);
}
struct Mark {
  double index, alpha;
  V across, along;
};
struct Coord {
  double u, v, cut;
};
static_assert(sizeof(Mark) == 8 * sizeof(double) && sizeof(V) == 3 * sizeof(double));
struct Graph {
  int n;
  const int *row, *edges;
  const V *x, *normal, *dir;
  const double* curv;
  template <class F> void each(int i, F fn) const {
    for (int p = row[i]; p < row[i + 1]; ++p)
      fn(edges[p]);
  }
};
// Reuse the direction and opacity of surviving marks. No past vertex positions.
int select(const Graph& g, V key, int history, const Mark* prev, Mark* next) {
  std::vector<bool> used(g.n);
  int count = 0;
  auto add = [&](int a, double alpha, V u, V v, double radius) {
    next[count++] = {double(a), alpha, u, v};
    used[a] = true;
    for (int j = 0; j < g.n; j++) {
      auto d = g.x[j] - g.x[a];
      if (dot(d, d) <= radius * radius && dot(g.normal[j], g.normal[a]) > .3)
        used[j] = true;
    }
  };
  for (int i = 0; i < history; i++) {
    auto [id, alpha, old_u, old_v] = prev[i];
    int a = int(id);
    alpha = sat(alpha + (g.curv[a] > 2.7 ? .24 : -.26));
    if (alpha == 0)
      continue;
    auto u = old_u * .64 + g.dir[a] * (dot(g.dir[a], old_u) < 0 ? -.36 : .36);
    u = u - g.normal[a] * dot(g.normal[a], u);
    if (norm(u) < 1.e-8)
      continue;
    u = u * (1 / norm(u));
    auto v = cross(u, g.normal[a]);
    add(a, alpha, u, v * (dot(v, old_v) < 0 ? -1. : 1.), .082);
  }
  std::vector<int> order;
  for (int i = 0; i < g.n; i++)
    if (g.curv[i] >= 4.)
      order.push_back(i);
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return g.curv[a] > g.curv[b]; });
  for (auto a : order) {
    if (used[a] || norm(g.dir[a]) < 1.e-8)
      continue;
    auto u = g.dir[a] * (dot(g.dir[a], key) > 0 ? 1. : -1.);
    auto v = cross(u, g.normal[a]);
    add(a, history ? .22 : 1., u, v * (v.z < 0 ? -1. : 1.), .087);
  }
  return count;
}
struct Brush {
  const Graph& g;
  std::vector<double> dist;
  std::vector<Coord> uv;
  std::vector<int> queue;
  std::vector<bool> seen;
  explicit Brush(const Graph& g) : g(g), dist(g.n), uv(g.n), seen(g.n) {}
  // Geodesic distance along the cloth prevents a stripe jumping across layers.
  void distance(int a) {
    using Item = std::pair<double, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> fringe;
    std::fill(dist.begin(), dist.end(), .24);
    dist[a] = 0;
    fringe.emplace(0, a);
    while (!fringe.empty()) {
      auto [cost, i] = fringe.top();
      fringe.pop();
      if (cost != dist[i])
        continue;
      g.each(i, [&](int j) {
        double d = cost + norm(g.x[j] - g.x[i]);
        if (d < dist[j]) {
          dist[j] = d;
          fringe.emplace(d, j);
        }
      });
    }
  }
  // Estimate the valley depth under a 58 mm chord. Opposing samples
  // cancel a local slope. Use only the cloth connected to this anchor.
  double relief(Mark m) const {
    int a = int(m.index);
    double sum[2]{}, weight[2]{};
    for (int i = 0; i < g.n; ++i) {
      if (dist[i] >= .058)
        continue;
      auto delta = g.x[i] - g.x[a];
      auto across = dot(delta, m.across);
      auto w = sat(1 - std::abs(dot(delta, m.along)) / .019) * sat(1 - std::abs(std::abs(across) - .029) / .015);
      int side = across > 0;
      sum[side] += w * dot(delta, g.normal[a]);
      weight[side] += w;
    }
    // A one-sided patch at an open edge cannot provide a full chord.
    if (weight[0] == 0 || weight[1] == 0)
      return 1.;
    auto depth = .5 * (sum[0] / weight[0] + sum[1] / weight[1]);
    double t = sat((depth - .0015) / .006);
    double confidence = sat(std::min(weight[0], weight[1]));
    return std::lerp(1., .30 + .70 * t * t * (3 - 2 * t), confidence);
  }
  double trace(Mark m) {
    int a = int(m.index);
    double length = .085 + .060 * sat(g.curv[a] / 23), width = .008 + .020 * sat(g.curv[a] / 24);
    distance(a);
    double strength = relief(m);
    std::fill(seen.begin(), seen.end(), false);
    queue.clear();
    auto visit = [&](int i) {
      if (seen[i])
        return;
      auto p = g.x[i] - g.x[a];
      auto cut = std::max({0., (.68 - dot(g.normal[i], g.normal[a])) * 2.4, (dist[i] - length) * 24,
                           (std::abs(dot(p, g.normal[a])) - .024) * 32});
      double u = dot(p, m.along) / length, v = dot(p, m.across) / width;
      // A tangent plane can cover a whole cylinder even though its
      // valley stops near the anchor. Taper along the measured crease
      // as its curvature or principal direction stops agreeing.
      double alignment = sat(std::abs(dot(m.across, g.dir[i])));
      double score = sat(g.curv[i] / std::max(3., .55 * g.curv[a]));
      double agreement = alignment * alignment * score;
      double travel = sat(std::abs(u) * 1.6);
      cut += travel * travel * (3 - 2 * travel) * (1 - agreement) * .78;
      uv[i] = {u, v, cut};
      if (std::abs(u) < 1.2 && std::abs(v) < 1.6 && cut < 1) {
        seen[i] = true;
        queue.push_back(i);
      }
    };
    visit(a);
    double lo = 1., hi = -1.;
    for (std::size_t k = 0; k < queue.size(); k++) {
      int i = queue[k];
      auto [u, v, cut] = uv[i];
      double room = std::min(1 + 1.48 * u, 1 - u) - cut, slope = v + .11 - .18 * u * u;
      if (room > 0 && slope < room && slope > -.2 * room) {
        lo = std::min(lo, u);
        hi = std::max(hi, u);
      }
      g.each(i, visit);
    }
    double t = sat(((hi - lo) * length - .035) / .05);
    return strength * m.alpha * t * t * (3 - 2 * t);
  }
};
extern "C" int fold_strokes(int n, const int* row, const int* edges, const V* x, const V* normals, const V* direction,
                            const double* curv, const V* key, int history, const Mark* prev, Mark* next, int nf,
                            const int* tri, float* paint) noexcept {
  try {
    Graph g{n, row, edges, x, normals, direction, curv};
    int count = select(g, *key, history, prev, next);
    Brush brush(g);
    std::vector<int> slots(nf);
    for (int k = 0; k < count; k++) {
      double alpha = brush.trace(next[k]);
      if (alpha <= 0)
        continue;
      for (int i = 0; i < nf; i++) {
        auto f = tri + std::size_t(i) * 3;
        if (slots[i] >= 3 || !(brush.seen[f[0]] || brush.seen[f[1]] || brush.seen[f[2]]))
          continue;
        auto dest = paint + std::size_t(i) * 37 + 10 + 9 * slots[i]++;
        for (int j = 0; j < 3; j++) {
          auto [u, v, cut] = brush.uv[f[j]];
          *dest++ = float(u);
          *dest++ = float(v);
          *dest++ = float((brush.seen[f[j]] ? cut : std::max(cut, 1.25)) + 1 - alpha);
        }
      }
    }
    return count;
  } catch (...) {
    return -1;
  }
}
} // namespace ib::ink
