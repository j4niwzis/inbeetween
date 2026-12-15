// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.geometry;

import std;
import inbetween.math;

export namespace ib {

// A Quad keeps its material on the face so a seam can share vertices.
struct Vertex {
  Vec3 position, normal;
};
struct Quad {
  unsigned a, b, c, d;
  unsigned char material;
};
struct Mesh {
  std::vector<Vertex> vertices;
  std::vector<Quad> faces;
  void clear() {
    vertices.clear();
    faces.clear();
  }
};

// Ragged surfaces can share a Mesh. Only the circumference wraps.
template <int Rows, int Sides> struct Rings {
  std::array<std::array<Vec3, Sides>, Rows> points;
  std::array<std::array<unsigned char, Sides>, Rows> materials;
  void append(Mesh& out) const {
    const auto base = static_cast<unsigned>(out.vertices.size());
    const auto first = out.faces.size();
    out.vertices.resize(base + Rows * Sides);
    out.faces.resize(first + (Rows - 1) * Sides);
    auto at = [base](int j, int i) { return base + j * Sides + i; };
    for (int j : std::views::iota(0, Rows)) {
      for (int i : std::views::iota(0, Sides)) {
        const int next = (i + 1) % Sides;
        auto normal = unit(cross(points[j][next] - points[j][(i + Sides - 1) % Sides],
                                 points[std::min(j + 1, Rows - 1)][i] - points[std::max(j - 1, 0)][i]));
        out.vertices[at(j, i)] = {points[j][i], normal};
        if (j)
          out.faces[first + (j - 1) * Sides + i] = {at(j - 1, i), at(j - 1, next), at(j, i), at(j, next),
                                                    materials[j][i]};
      }
    }
  }
};

} // namespace ib
