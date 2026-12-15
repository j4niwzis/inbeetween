export module inbetween.arm;

import std;

export namespace ib {
inline constexpr int width = 960, height = 640, frames = 96;
struct Frame {
  std::array<std::uint8_t, width * height * 4> rgba;
  // All backends consume the same RGBA byte order regardless of host endianness.
  void put(int at, unsigned color) {
    for (int i = 0; i < 4; ++i)
      rgba[4 * at + i] = static_cast<std::uint8_t>(color >> (8 * i));
  }
};
} // namespace ib
namespace ib::detail {
constexpr float pi = 3.14159265f, rad = pi / 180;
float min(float a, float b) {
  return a < b ? a : b;
}
float max(float a, float b) {
  return a > b ? a : b;
}
float sat(float v) {
  return min(1, max(v, 0));
}
float absf(float f) {
  return f < 0 ? -f : f;
}
float ease(float x) {
  x = sat(x);
  return x * x * (3 - 2 * x);
}
float bell(float x) {
  float q = sat(1 - x * x);
  return q * q;
}
struct V {
  float x, y, z;
  V operator+(V b) const { return {x + b.x, y + b.y, z + b.z}; }
  V operator-(V b) const { return {x - b.x, y - b.y, z - b.z}; }
  V operator*(float b) const { return {x * b, y * b, z * b}; }
};
float dot(V a, V b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}
V cross(V a, V b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
V unit(V a) {
  return a * (1 / std::sqrt(max(1.e-10f, dot(a, a))));
}
V along(float a) {
  return {std::sin(a), -std::cos(a), 0};
}
V inward(float a) {
  return {std::cos(a), std::sin(a), 0};
}
constexpr V zaxis{0, 0, 1};
constexpr int W = width, H = height;
using Color = unsigned;
Color rgb(unsigned c) {
  return 0xff000000 | (c >> 16) | ((c & 255) << 16) | (c & 0xff00);
}
constexpr unsigned palette[][4] = {{0x151b31, 0x293654, 0x475a79, 0x657d98}, // shell
                                   {0x0d1528, 0x1b253e, 0x303e55, 0x455975}, // knit
                                   {0x913b36, 0xc5583c, 0xf2784c, 0xffac69}, // tab
                                   {0x9f5146, 0xc88067, 0xf4b999, 0xffd5af}, // skin
                                   {0x0f1729, 0x172037, 0x232e48, 0x303958}, // seam
                                   {0x337481, 0x4a9b9d, 0x81d0c0, 0xb7e6cb}};
Frame px;
float depth[W * H];
unsigned char fabrics[W * H];
struct Camera {
  V right, up, forward, focus;
  float scale;
  V project(V a) const {
    a = a - focus;
    return {W * .5f + scale * dot(a, right), H * .5f - scale * dot(a, up), dot(a, forward)};
  }
};
Camera cam;
int flags;
void clear() {
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      int i = y * W + x;
      int light = 10 * (H - y) / H;
      int d = (x % 40 == 0 || y % 40 == 0) ? -7 : 0;
      if ((x % 80 == 0 && (y + 3) % 80 < 7) || (y % 80 == 0 && (x + 3) % 80 < 7)) d = -27;
      px.put(i, rgb(0xd1dadb + (light + d) * 0x10101));
      depth[i] = -10000;
      fabrics[i] = 255;
    }
}
void dot2(V a, int radius, Color color) {
  int x = int(a.x + .5f), y = int(a.y + .5f);
  for (int j = -radius; j <= radius; ++j)
    for (int k = -radius; k <= radius; ++k)
      if (j * j + k * k <= radius * radius && unsigned(x + k) < W && unsigned(y + j) < H)
        px.put((y + j) * W + x + k, rgb(color));
}
void line(V a, V b, int radius, Color color) {
  int n = int(max(absf(a.x - b.x), absf(a.y - b.y))) + 1;
  for (int k = 0; k <= n; ++k)
    dot2(a + (b - a) * (float(k) / n), radius, color);
}
// Barycentric rasterization. Keep analytic depth per sample, including the back side.
struct Point {
  V p;
  float light;
};
void tri(Point A, Point B, Point C, int mat, int edges) {
  V a = A.p, b = B.p, c = C.p;
  float ax = b.x - a.x, ay = b.y - a.y, bx = c.x - a.x, by = c.y - a.y;
  float det = ax * by - ay * bx;
  if (absf(det) < .0001f) return;
  float inv = 1 / det;
  int x0 = int(max(0, min(a.x, min(b.x, c.x)))), x1 = int(min(W - 1, max(a.x, max(b.x, c.x))));
  int y0 = int(max(0, min(a.y, min(b.y, c.y)))), y1 = int(min(H - 1, max(a.y, max(b.y, c.y))));
  for (int y = y0; y <= y1; ++y)
    for (int x = x0; x <= x1; ++x) {
      float dx = x + .5f - a.x, dy = y + .5f - a.y;
      float u = (dx * by - dy * bx) * inv, v = (dy * ax - dx * ay) * inv, w = 1 - u - v;
      if (min(u, min(v, w)) < -.00001f) continue;
      int i = y * W + x;
      float z = a.z * w + b.z * u + c.z * v;
      if (z <= depth[i]) continue;
      float l = A.light * w + B.light * u + C.light * v;
      int band = (l > -.29f) + (l > .16f) + (l > .83f);
      unsigned color = palette[mat][band];
      if ((flags & 4) && (((edges & 1) && v < .085f) || ((edges & 2) && u < .085f))) color = 0x70f3d9;
      px.put(i, rgb(color));
      depth[i] = z;
      fabrics[i] = mat;
    }
}
void stroke() {
  for (int y = 1; y < H - 1; ++y)
    for (int x = 1; x < W - 1; ++x) {
      int i = y * W + x;
      if (fabrics[i] == 255) continue;
      float z = depth[i];
      float low = min(min(depth[i - 1], depth[i + 1]), min(depth[i - W], depth[i + W]));
      if (z - low > 15 || (fabrics[i] != fabrics[i - 1] && fabrics[i - 1] != 255 && z > depth[i - 1] - 1))
        px.put(i, rgb(fabrics[i] == 3 ? 0x522f37 : 0x101729));
    }
}
// Closed rings, constant index correspondence between samples.
constexpr int N = 40, rows = 190;
V vertices[rows][N];
Point projected[rows][N];
int material[rows][N];
void surface(int count, int sides) {
  const auto light = unit(V{-.46f, .84f, .48f});
  for (int j = 0; j < count; ++j)
    for (int i = 0; i < sides; ++i) {
      auto normal = unit(cross(vertices[j][(i + 1) % sides] - vertices[j][(i + sides - 1) % sides],
                               vertices[j + 1 < count ? j + 1 : j][i] - vertices[j ? j - 1 : j][i]));
      projected[j][i] = {cam.project(vertices[j][i]), dot(normal, light)};
    }
  for (int j = 1; j < count; ++j)
    for (int i = 0; i < sides; ++i) {
      int t = (i + 1) % sides;
      auto a = projected[j - 1][i], b = projected[j - 1][t], c = projected[j][i], d = projected[j][t];
      tri(a, b, c, material[j][i], 3);
      tri(d, c, b, material[j][i], 3);
    }
}
struct Rig {
  float upper, bend;
  V shoulder, elbow, wrist;
  V path(float s, float &theta, float u) const {
    // A circular fillet keeps inner offsets ordered even in a deep fold.
    // Inside requires a larger fillet than the outside of the sleeve.
    float R = 19.f + 52 * max(u, 0);
    float reach = R * std::sin(bend * .5f) / std::cos(bend * .5f);
    theta = upper + (s >= 0 ? bend : 0);
    if (absf(s) >= reach || reach < .001f) return elbow + along(theta) * s;
    theta = upper + bend * .5f * (1 + s / reach);
    return elbow - along(upper) * reach + (inward(upper) - inward(theta)) * R;
  }
};
Rig rig;
void sleeve() {
  const float h = rig.bend / 2, compression = std::sin(h);
  int j = 0;
  auto sample = [&](float s, float radius, int mat) {
    for (int i = 0; i < N; ++i) {
      float p = i * (2 * pi / N), u = std::cos(p), v = std::sin(p);
      float a;
      V axis = rig.path(s, a, u);
      float r = radius;
      if (s > -273 && s < 207) {
        float side = std::sin(p + .55f);
        float inner = ease((u + .58f) * .76f);
        float f = s + side * 22 + u * 7;
        // Asymmetric darts emerging on the compression side.
        float fold = bell((f + 50) / 18) - 1.12f * bell((f + 24) / 10) + .85f * bell((f - 8) / 15) -
                     bell((f - 23) / 9) + .95f * bell((f - 45) / 17) - .8f * bell((f - 67) / 11);
        r += compression * inner * fold * 7;
        // Broader diagonal compression folds away from the seam.
        float g = s + u * 41 + v * 12;
        float darts = bell((g + 106) / 10) - 1.3f * bell((g + 93) / 9) + bell((g - 97) / 14) - bell((g - 114) / 10);
        r += darts * (2 + 3 * compression) * v * v;
        r += 3 * bell((s + 195 + v * 37) / 11) * u * u;
        r += 2.9f * std::sin(4 * p + .023f * s) * ease((s + 275) / 58) * ease((208 - s) / 32);
        r += bell((s - 182 + 14 * v) / 13) * 4.4f - bell((s - 162 + 18 * v) / 9) * 3.3f;
      }
      vertices[j][i] = axis + inward(a) * (r * u) + zaxis * (r * v * .94f);
      int col = mat;
      if (mat == 0 && s > -240 && s < 206 && (i == 16 || i == 24)) col = 1;
      if (s > -235 && s <= -185 && ((i >= 6 && i <= 12) || (i >= 27 && i <= 33))) {
        col = 1;
        if (s >= -223 && s <= -205) col = 5;
        if (i == 6 || i == 33) col = 2;
      }
      material[j][i] = col;
    }
    ++j;
  };
  sample(-336, 0, 0);
  sample(-333, 19, 0);
  sample(-325, 36, 0);
  sample(-311, 51, 0);
  sample(-292, 61, 0);
  sample(-274, 64, 0);
  sample(-271, 63, 4);
  sample(-268, 65, 0);
  for (int k = 0; k < 155; ++k) {
    float s = -265 + k * 3.f;
    float r = 63 - 11 * ease((s + 240) / 219) + 4 * bell((s - 66) / 76) - 13 * ease((s - 70) / 140);
    sample(s, r, 0);
  }
  sample(201, 42, 0);
  sample(205, 39, 0);
  sample(207, 34, 4);
  sample(209, 33, 1);
  sample(216, 32, 1);
  sample(219, 32, 2);
  sample(240, 31, 1);
  sample(243, 30, 4);
  sample(243, 0, 1);
  surface(j, N);
}
void hand(float t) {
  float a = rig.upper + rig.bend - .06f * std::cos(t * 2 * pi);
  V f = along(a), u = inward(a), v = zaxis;
  float twist = .79f + .14f * std::cos(t * 2 * pi);
  V across = u * std::cos(twist) + v * std::sin(twist);
  V palm = v * std::cos(twist) - u * std::sin(twist);
  // Ring angle advances from the thumb side toward the back of the hand.
  auto ring = [](int j, V center, V x, V y, float rx, float ry) {
    for (int i = 0; i < 16; ++i) {
      float p = i * (2 * pi / 16);
      vertices[j][i] = center + x * (rx * std::cos(p)) + y * (ry * std::sin(p));
      material[j][i] = 3;
    }
  };
  V w = rig.wrist;
  ring(0, w - f * 22, across, palm, 24, 18);
  ring(1, w, across, palm, 24, 17);
  ring(2, w + f * 26, across, palm, 32, 18);
  ring(3, w + f * 54, across, palm, 37, 15);
  ring(4, w + f * 71, across, palm, 36, 13);
  ring(5, w + f * 79, across, palm, 32, 9);
  ring(6, w + f * 81, across, palm, 0, 0);
  surface(7, 16);
  for (int i = 0; i < 5; ++i) {
    bool thumb = i == 4;
    float offset = 26 - i * 17;
    float size = thumb ? 1.12f : 1 - .05f * i;
    V pos = thumb ? w + f * 14 + across * 20 + palm * 3 : w + f * (69 - i * 1.7f) + across * offset;
    float fan = thumb ? .98f : offset * .0045f;
    V lateral = across * std::cos(fan) - f * std::sin(fan);
    V base = f * std::cos(fan) + across * std::sin(fan);
    float curl = .36f + .14f * i + .31f * ease((rig.bend - .8f) / 1.4f) + .047f * std::sin(4 * pi * t - .21f * i);
    curl = thumb ? .31f : -.78f * curl;
    float len = thumb ? 63 : (i == 0 ? 77 : i == 1 ? 85 : i == 2 ? 79 : 64);
    ring(0, pos, lateral, palm, 9 * size, 9 * size);
    V axis{}, back{};
    for (int j = 0; j < 3; ++j) {
      float ang = curl * (j == 0 ? .23f : j == 1 ? .76f : 1.04f);
      if (thumb && j == 1) {
        base = f * std::cos(.18f) + across * std::sin(.18f);
        lateral = across * std::cos(.18f) - f * std::sin(.18f);
      }
      axis = base * std::cos(ang) - palm * std::sin(ang);
      back = palm * std::cos(ang) + base * std::sin(ang);
      float bone = len * (j == 0 ? .45f : j == 1 ? .31f : .24f);
      float r = (9.1f - j * .9f) * size;
      ring(j * 2 + 1, pos + axis * (bone * .48f), lateral, back, r * .91f, r * .93f);
      pos = pos + axis * bone;
      ring(j * 2 + 2, pos, lateral, back, r, r);
    }
    ring(7, pos + axis * 4, lateral, back, 5 * size, 5 * size);
    ring(8, pos + axis * 6, lateral, back, 0, 0);
    surface(9, 16);
  }
}
float bend_at(float t) {
  return 8 + 121 * ease((t - .05f) / .38f) - 121 * ease((t - .52f) / .45f);
}
void draw(float t, float degrees, float yaw, float pitch, int mask) {
  flags = mask;
  rig.upper = rad * (-9 + 13 * std::sin(2 * pi * (t - .15f)));
  rig.bend = rad * degrees;
  rig.elbow = {0, 0, 0};
  rig.shoulder = along(rig.upper) * -280;
  rig.wrist = along(rig.upper + rig.bend) * 250;
  V right = {std::cos(yaw), 0, -std::sin(yaw)}, flat = {std::sin(yaw), 0, std::cos(yaw)};
  V up = V{0, std::cos(pitch), 0} - flat * std::sin(pitch);
  V forward = flat * std::cos(pitch) + V{0, std::sin(pitch), 0};
  float flatness = std::cos(rig.upper + rig.bend);
  float lift = ease((1 - flatness) * .65f);
  V center = V{0, -45 + 145 * lift, 0} + V{rig.wrist.x * .66f, 0, 0};
  cam = {right, up, forward, center, .73f + .30f * lift};
  clear();
  sleeve();
  hand(t);
  if (flags & 1) stroke();
  if (flags & 2) {
    V a = cam.project(rig.shoulder), b = cam.project(rig.elbow), c = cam.project(rig.wrist);
    line(a, b, 3, 0x18202d);
    line(b, c, 3, 0x18202d);
    line(a, b, 1, 0x96ffe4);
    line(b, c, 1, 0x96ffe4);
    for (int i = 0; i < 3; ++i) {
      V p = i == 0 ? a : i == 1 ? b : c;
      dot2(p, 8, 0x122338);
      dot2(p, 6, i == 1 ? 0xff844e : 0x96ffe4);
      dot2(p, 2, 0x192638);
    }
  }
}
} // namespace ib::detail
export namespace ib {
float angle(int frame) {
  return ib::detail::bend_at((frame % frames) / float(frames));
}
Frame &render(int frame, float bend, float yaw, float pitch, int mask) {
  ib::detail::draw((frame % frames) / float(frames), ib::detail::min(135, ib::detail::max(0, bend)),
                   yaw * ib::detail::rad, pitch * ib::detail::rad, mask);
  return ib::detail::px;
}
} // namespace ib
