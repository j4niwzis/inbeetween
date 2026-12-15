// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.garment;

import std;
import inbetween.geometry;
import inbetween.math;

import inbetween.skeleton;

export namespace ib {
namespace sample {
Vec3 path(const Pose& rig, float s, float& theta, float u) {
  // A circular fillet keeps inner offsets ordered even in a deep fold.
  // Inside requires a larger fillet than the outside of the sleeve.
  const auto& [upper, bend, cycle, shoulder, elbow, wrist] = rig;
  float R = 19.f + 52 * std::max(u, 0.f);
  float reach = R * std::sin(bend * .5f) / std::cos(bend * .5f);
  theta = upper + (s >= 0 ? bend : 0);
  if (std::abs(s) >= reach || reach < .001f)
    return elbow + along(theta) * s;
  theta = upper + bend * .5f * (1 + s / reach);
  return elbow - along(upper) * reach + (inward(upper) - inward(theta)) * R;
}
void sleeve(Mesh& out, const Pose& rig) {
  constexpr int N = 40;
  constexpr int body_rows = 155;
  Rings<8 + body_rows + 9, N> cloth;
  auto& [vertices, material] = cloth;
  const float h = rig.bend / 2, compression = std::sin(h);
  int j = 0;
  auto sample = [&](float s, float radius, int mat) {
    for (int i : std::views::iota(0, N)) {
      float p = i * (2 * pi / N), u = std::cos(p), v = std::sin(p);
      float a;
      Vec3 axis = path(rig, s, a, u);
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
      if (mat == 0 && s > -240 && s < 206 && (i == 16 || i == 24))
        col = 1;
      if (s > -235 && s <= -185 && ((i >= 6 && i <= 12) || (i >= 27 && i <= 33))) {
        col = 1;
        if (s >= -223 && s <= -205)
          col = 5;
        if (i == 6 || i == 33)
          col = 2;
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
  for (int k : std::views::iota(0, body_rows)) {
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
  cloth.append(out);
}
void hand(Mesh& out, const Pose& rig) {
  const auto t = rig.cycle;
  float a = rig.upper + rig.bend - .06f * std::cos(t * 2 * pi);
  Vec3 f = along(a), u = inward(a), v = zaxis;
  float twist = .79f + .14f * std::cos(t * 2 * pi);
  Vec3 across = u * std::cos(twist) + v * std::sin(twist);
  Vec3 palm = v * std::cos(twist) - u * std::sin(twist);
  // Ring angle advances from the thumb side toward the back of the hand.
  auto ring = [](auto& surface, int j, Vec3 center, Vec3 x, Vec3 y, float rx, float ry) {
    for (int i : std::views::iota(0, 16)) {
      float p = i * (2 * pi / 16);
      surface.points[j][i] = center + x * (rx * std::cos(p)) + y * (ry * std::sin(p));
      surface.materials[j][i] = 3;
    }
  };
  Vec3 w = rig.wrist;
  Rings<7, 16> hand_surface;
  ring(hand_surface, 0, w - f * 22, across, palm, 24, 18);
  ring(hand_surface, 1, w, across, palm, 24, 17);
  ring(hand_surface, 2, w + f * 26, across, palm, 32, 18);
  ring(hand_surface, 3, w + f * 54, across, palm, 37, 15);
  ring(hand_surface, 4, w + f * 71, across, palm, 36, 13);
  ring(hand_surface, 5, w + f * 79, across, palm, 32, 9);
  ring(hand_surface, 6, w + f * 81, across, palm, 0, 0);
  hand_surface.append(out);
  for (int i : std::views::iota(0, 5)) {
    Rings<9, 16> finger;
    bool thumb = i == 4;
    float offset = 26 - i * 17;
    float size = thumb ? 1.12f : 1 - .05f * i;
    Vec3 pos = thumb ? w + f * 14 + across * 20 + palm * 3 : w + f * (69 - i * 1.7f) + across * offset;
    float fan = thumb ? .98f : offset * .0045f;
    Vec3 lateral = across * std::cos(fan) - f * std::sin(fan);
    Vec3 base = f * std::cos(fan) + across * std::sin(fan);
    float curl = .36f + .14f * i + .31f * ease((rig.bend - .8f) / 1.4f) + .047f * std::sin(4 * pi * t - .21f * i);
    curl = thumb ? .31f : -.78f * curl;
    float len = thumb ? 63 : (i == 0 ? 77 : i == 1 ? 85 : i == 2 ? 79 : 64);
    ring(finger, 0, pos, lateral, palm, 9 * size, 9 * size);
    Vec3 axis{}, back{};
    for (int j : std::views::iota(0, 3)) {
      float ang = curl * (j == 0 ? .23f : j == 1 ? .76f : 1.04f);
      if (thumb && j == 1) {
        base = f * std::cos(.18f) + across * std::sin(.18f);
        lateral = across * std::cos(.18f) - f * std::sin(.18f);
      }
      axis = base * std::cos(ang) - palm * std::sin(ang);
      back = palm * std::cos(ang) + base * std::sin(ang);
      float bone = len * (j == 0 ? .45f : j == 1 ? .31f : .24f);
      float r = (9.1f - j * .9f) * size;
      ring(finger, j * 2 + 1, pos + axis * (bone * .48f), lateral, back, r * .91f, r * .93f);
      pos = pos + axis * bone;
      ring(finger, j * 2 + 2, pos, lateral, back, r, r);
    }
    ring(finger, 7, pos + axis * 4, lateral, back, 5 * size, 5 * size);
    ring(finger, 8, pos + axis * 6, lateral, back, 0, 0);
    finger.append(out);
  }
}

} // namespace sample
void shape_arm(Mesh& out, const Pose& rig) {
  out.clear();
  sample::sleeve(out, rig);
  sample::hand(out, rig);
}

} // namespace ib
