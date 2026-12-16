// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.raster;

import std;
import inbetween.geometry;
import inbetween.math;

import inbetween.skeleton;

export namespace ib {
inline constexpr int width = 960, height = 640;
struct Frame {
  std::array<std::uint8_t, width * height * 4> rgba;
  // All backends consume the same RGBA byte order regardless of host endianness.
  void put(int at, unsigned color) {
    for (int i : std::views::iota(0, 4))
      rgba[4 * at + i] = static_cast<std::uint8_t>(color >> (8 * i));
  }
};
inline constexpr int W = width, H = height;
using Color = unsigned;
Color rgb(unsigned c) {
  return 0xff000000 | (c >> 16) | ((c & 255) << 16) | (c & 0xff00);
}
inline constexpr unsigned palette[][4] = {{0x151b31, 0x293654, 0x475a79, 0x657d98}, // shell
                                          {0x0d1528, 0x1b253e, 0x303e55, 0x455975}, // knit
                                          {0x913b36, 0xc5583c, 0xf2784c, 0xffac69}, // tab
                                          {0x9f5146, 0xc88067, 0xf4b999, 0xffd5af}, // skin
                                          {0x0f1729, 0x172037, 0x232e48, 0x303958}, // seam
                                          {0x337481, 0x4a9b9d, 0x81d0c0, 0xb7e6cb}};
struct Camera {
  Vec3 right, up, forward, focus;
  float scale;
  Vec3 project(Vec3 a) const {
    a = a - focus;
    return {W * .5f + scale * dot(a, right), H * .5f - scale * dot(a, up), dot(a, forward)};
  }
};

struct View {
  float yaw, pitch;
  bool operator==(const View&) const = default;
};
Camera aim(const Pose& rig, const View& angles) {
  const float yaw = angles.yaw * rad, pitch = angles.pitch * rad;
  Vec3 right = {std::cos(yaw), 0, -std::sin(yaw)}, flat = {std::sin(yaw), 0, std::cos(yaw)};
  Vec3 up = Vec3{0, std::cos(pitch), 0} - flat * std::sin(pitch);
  Vec3 forward = flat * std::cos(pitch) + Vec3{0, std::sin(pitch), 0};
  float flatness = std::cos(rig.upper + rig.bend);
  float lift = ease((1 - flatness) * .65f);
  Vec3 center = Vec3{0, -45 + 145 * lift, 0} + Vec3{rig.wrist.x * .66f, 0, 0};
  return {right, up, forward, center, .73f + .30f * lift};
}
struct Display {
  bool outline = true, bones = false, wire = false;
  bool operator==(const Display&) const = default;
};

struct Target {
  Frame px;
  std::array<float, W * H> depth;
  std::array<unsigned char, W * H> fabrics;
  Display options;
  void clear() {
    for (int y : std::views::iota(0, H))
      for (int x : std::views::iota(0, W)) {
        int i = y * W + x;
        int light = 10 * (H - y) / H;
        int d = (x % 40 == 0 || y % 40 == 0) ? -7 : 0;
        if ((x % 80 == 0 && (y + 3) % 80 < 7) || (y % 80 == 0 && (x + 3) % 80 < 7))
          d = -27;
        px.put(i, rgb(0xd1dadb + (light + d) * 0x10101));
        depth[i] = -10000;
        fabrics[i] = 255;
      }
  }
  void dot2(Vec3 a, int radius, Color color) {
    int x = int(a.x + .5f), y = int(a.y + .5f);
    for (int j : std::views::iota(-radius, radius + 1))
      for (int k : std::views::iota(-radius, radius + 1))
        if (j * j + k * k <= radius * radius && unsigned(x + k) < W && unsigned(y + j) < H)
          px.put((y + j) * W + x + k, rgb(color));
  }
  void line(Vec3 a, Vec3 b, int radius, Color color) {
    int n = int(std::max(std::abs(a.x - b.x), std::abs(a.y - b.y))) + 1;
    for (int k : std::views::iota(0, n + 1))
      dot2(a + (b - a) * (float(k) / n), radius, color);
  }
  // Barycentric rasterization. Keep analytic depth per sample, including the back side.
  struct Point {
    Vec3 p;
    float light;
  };
  void tri(Point A, Point B, Point C, int mat, int edges) {
    shade_triangle(A, B, C, mat, edges, [](unsigned color, float, float, float) { return color; });
  }
  void shade_triangle(Point A, Point B, Point C, int mat, int edges, const auto& shade) {
    Vec3 a = A.p, b = B.p, c = C.p;
    float ax = b.x - a.x, ay = b.y - a.y, bx = c.x - a.x, by = c.y - a.y;
    float det = ax * by - ay * bx;
    if (std::abs(det) < .0001f)
      return;
    float inv = 1 / det;
    int x0 = int(std::max(0.f, std::min(a.x, std::min(b.x, c.x)))),
        x1 = int(std::min(W - 1.f, std::max(a.x, std::max(b.x, c.x))));
    int y0 = int(std::max(0.f, std::min(a.y, std::min(b.y, c.y)))),
        y1 = int(std::min(H - 1.f, std::max(a.y, std::max(b.y, c.y))));
    if (x1 < x0 || y1 < y0)
      return;
    for (int y : std::views::iota(y0, y1 + 1))
      for (int x : std::views::iota(x0, x1 + 1)) {
        float dx = x + .5f - a.x, dy = y + .5f - a.y;
        float u = (dx * by - dy * bx) * inv, v = (dy * ax - dx * ay) * inv, w = 1 - u - v;
        if (std::min(u, std::min(v, w)) < -.00001f)
          continue;
        int i = y * W + x;
        float z = a.z * w + b.z * u + c.z * v;
        if (z <= depth[i])
          continue;
        float l = A.light * w + B.light * u + C.light * v;
        int band = (l > -.29f) + (l > .16f) + (l > .83f);
        unsigned color = shade(palette[mat][band], w, u, v);
        if ((options.wire) && (((edges & 1) && v < .085f) || ((edges & 2) && u < .085f)))
          color = 0x70f3d9;
        px.put(i, rgb(color));
        depth[i] = z;
        fabrics[i] = mat;
      }
  }
  void stroke() {
    for (int y : std::views::iota(1, H - 1))
      for (int x : std::views::iota(1, W - 1)) {
        int i = y * W + x;
        if (fabrics[i] == 255)
          continue;
        float z = depth[i];
        float low = std::min(std::min(depth[i - 1], depth[i + 1]), std::min(depth[i - W], depth[i + W]));
        if (z - low > 15 || (fabrics[i] != fabrics[i - 1] && fabrics[i - 1] != 255 && z > depth[i - 1] - 1))
          px.put(i, rgb(fabrics[i] == 3 ? 0x522f37 : 0x101729));
      }
  }

  std::vector<Point> projected;
  void project_vertices(const Camera& cam, const Mesh& shape, Vec3 light);
  void paint(const Camera& cam, const Mesh& shape, const Pose& rig, Display layers) {
    options = layers;
    clear();
    const auto light = unit(Vec3{-.46f, .84f, .48f});
    project_vertices(cam, shape, light);
    for (auto [a, b, c, d, mat] : shape.faces) {
      tri(projected[a], projected[b], projected[c], mat, 3);
      tri(projected[d], projected[c], projected[b], mat, 3);
    }
    if (options.outline)
      stroke();
    if (options.bones) {
      Vec3 a = cam.project(rig.shoulder), b = cam.project(rig.elbow), c = cam.project(rig.wrist);
      line(a, b, 3, 0x18202d);
      line(b, c, 3, 0x18202d);
      line(a, b, 1, 0x96ffe4);
      line(b, c, 1, 0x96ffe4);
      for (int i : std::views::iota(0, 3)) {
        Vec3 p = i == 0 ? a : i == 1 ? b : c;
        dot2(p, 8, 0x122338);
        dot2(p, 6, i == 1 ? 0xff844e : 0x96ffe4);
        dot2(p, 2, 0x192638);
      }
    }
  }
};
struct NoOverlay {
  bool operator==(const NoOverlay&) const = default;
  void draw(Frame&) const {}
};
} // namespace ib
