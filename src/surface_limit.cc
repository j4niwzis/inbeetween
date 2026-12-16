// SPDX-License-Identifier: AGPL-3.0-only
// Swept triangle bounds for render subdivision. Positions in metres.
export module inbetween.surface_limit;
export namespace ib::surface {
struct V {
  double x, y, z;
  V operator-(V b) const { return {x - b.x, y - b.y, z - b.z}; }
};
V cross(V a, V b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
double dot(V a, V b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}
double lo(double a, double b) {
  return a < b ? a : b;
}
double hi(double a, double b) {
  return a > b ? a : b;
}
struct Face {
  int id[3];
};
struct Mesh {
  const V *x, *goal;
};
struct Tri {
  V x[3], g[3], edge[3], n;
  Tri(Mesh m, Face f) {
    for (int i = 0; i < 3; i++) {
      x[i] = m.x[f.id[i]];
      g[i] = m.goal[f.id[i]];
    }
    for (int i = 0; i < 3; i++)
      edge[i] = x[(i + 1) % 3] - x[i];
    n = cross(edge[0], edge[1]);
  }
};
// Keep a separating axis for the whole sweep. Every pair of projected
// corners must remain separated, even if a neighbour later moves less.
double allowed(const Tri& a, const Tri& b, double clearance) {
  double best = 0;
  auto axis = [&](V u) {
    double sq = dot(u, u);
    if (sq < 1.e-32)
      return;
    double l = dot(u, a.x[0]), h = l, r = dot(u, b.x[0]), s = r;
    double x[3] = {l}, y[3] = {r};
    for (int i = 1; i < 3; i++) {
      x[i] = dot(u, a.x[i]);
      y[i] = dot(u, b.x[i]);
      l = lo(l, x[i]);
      h = hi(h, x[i]);
      r = lo(r, y[i]);
      s = hi(s, y[i]);
    }
    if (l <= s && r <= h)
      return;
    double sign = l > s ? 1 : -1;
    double gap = hi(l - s, r - h);
    double margin = lo(clearance * __builtin_sqrt(sq), .5 * gap);
    double limit = 1, dy[3];
    for (int j = 0; j < 3; j++)
      dy[j] = hi(0, sign * (dot(u, b.g[j]) - y[j]));
    for (int i = 0; i < 3; i++) {
      double dx = hi(0, sign * (x[i] - dot(u, a.g[i])));
      for (int j = 0; j < 3; j++) {
        double reduce = dx + dy[j], span = sign * (x[i] - y[j]) - margin;
        if (reduce > span)
          limit = lo(limit, span / reduce);
      }
    }
    best = hi(best, limit);
  };
  axis(a.n);
  if (best == 1)
    return 1;
  axis(b.n);
  if (best == 1)
    return 1;
  for (V v : a.edge)
    for (V w : b.edge) {
      axis(cross(v, w));
      if (best == 1)
        return 1;
    }
  // In-plane axes also cover pairs of disjoint coplanar faces.
  for (V v : a.edge) {
    axis(cross(v, a.n));
    if (best == 1)
      return 1;
  }
  for (V w : b.edge) {
    axis(cross(w, b.n));
    if (best == 1)
      return 1;
  }
  return best;
}
struct Box {
  V l, h;
  bool overlaps(const Box& b) const {
    return l.x <= b.h.x && b.l.x <= h.x && l.y <= b.h.y && b.l.y <= h.y && l.z <= b.h.z && b.l.z <= h.z;
  }
};
static_assert(sizeof(V) == 3 * sizeof(double) && sizeof(Face) == 3 * sizeof(int) && sizeof(Box) == 6 * sizeof(double));
template <bool Self>
int traverse(int na, const V* x, const V* goal, const Face* a, const Box* query, int count, const V* y, const V* end,
             const Face* b, const Box* tree, const int* ids, double* weights, double clearance) {
  int touched = 0;
  for (int rank = 0; rank < (Self ? count : na); ++rank) {
    int i = Self ? ids[rank] : rank;
    if (i < 0)
      continue;
    Tri t({x, goal}, a[i]);
    int stack[64], depth = 0;
    if constexpr (Self) {
      // The right siblings on this path partition all later leaves.
      // Each unordered pair is visited once, even with padding or equal Morton keys.
      for (int node = count + rank; node > 1; node /= 2)
        if (node % 2 == 0)
          stack[depth++] = node + 1;
    } else {
      stack[depth++] = 1;
    }
    while (depth) {
      int node = stack[--depth];
      if (!query[i].overlaps(tree[node]))
        continue;
      if (node < count) {
        stack[depth++] = 2 * node;
        stack[depth++] = 2 * node + 1;
        continue;
      }
      int j = ids[node - count];
      if (j < 0)
        continue;
      if constexpr (Self) {
        bool adjacent = false;
        for (int p : a[i].id)
          for (int q : b[j].id)
            adjacent |= (p == q);
        if (adjacent)
          continue;
      }
      // Preserve the original axis evaluation order independently of spatial order.
      Tri u({y, end}, b[j]);
      double fraction = Self && i > j ? allowed(u, t, clearance) : allowed(t, u, clearance);
      if (fraction >= 1)
        continue;
      ++touched;
      for (int p : a[i].id)
        weights[p] = lo(weights[p], fraction);
      if constexpr (Self)
        for (int q : b[j].id)
          weights[q] = lo(weights[q], fraction);
    }
  }
  return touched;
}
extern "C" int restrict_surface(int na, const V* x, const V* goal, const Face* a, const Box* query, int count,
                                const V* y, const V* end, const Face* b, const Box* tree, const int* ids,
                                double* weights, int same, double clearance) {
  if (same)
    return traverse<true>(na, x, goal, a, query, count, y, end, b, tree, ids, weights, clearance);
  return traverse<false>(na, x, goal, a, query, count, y, end, b, tree, ids, weights, clearance);
}
} // namespace ib::surface
