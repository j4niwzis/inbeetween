// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.actor;
import std;
export import inbetween.drape;
export import inbetween.ink;

export namespace ib::illustration {
using namespace drape;
using Indices = std::vector<int>;
using Matrix = std::array<V, 3>;
struct Transform {
  double a[3][4];
  V axis(int i) const { return {a[0][i], a[1][i], a[2][i]}; }
  V rotate(V p) const { return axis(0) * p.x + axis(1) * p.y + axis(2) * p.z; }
  V inverse(V p) const { return {dot(axis(0), p), dot(axis(1), p), dot(axis(2), p)}; }
  V point(V p) const { return rotate(p) + axis(3); }
};
V apply_matrix(const Matrix& m, V p) {
  return {dot(m[0], p), dot(m[1], p), dot(m[2], p)};
}
V rotate(V p, V axis, double rad) {
  if (std::abs(rad) < 1.e-14)
    return p;
  return p * std::cos(rad) + cross(axis, p) * std::sin(rad) + axis * (dot(axis, p) * (1 - std::cos(rad)));
}
struct Arm {
  V shoulder, elbow, wrist;
  Matrix align;
  V twist, lateral;
  Matrix hand;
};
struct Action {
  Transform world, trunk;
  Matrix hair;
  std::array<Transform, 22> joints;
  std::array<Arm, 2> arms;
};
struct Model {
  Points bind;
  std::vector<std::array<double, 22>> weights;
  std::array<V, 22> bones;
  Faces body, suit;
  std::array<Indices, 2> loops;
  std::array<Points, 2> hands;
  std::array<std::vector<std::array<int, 2>>, 2> layers;
  Faces jacket;
  std::vector<ink::V> rest;
  Points flutes;
  std::vector<float> tone;
  std::vector<ink::Tri> triangles;
  std::vector<ink::Point> lines;
  std::vector<unsigned char> texture;
};
struct Take {
  Model model;
  int first;
  std::vector<Action> track;
  const Action& at(int k) const {
    require(k >= first && std::size_t(k - first) < track.size(), "Frame outside take");
    return track[k - first];
  }
};
struct Character {
  Surface mesh;
  Transform head;
};
void fit_waist(Points& x, const Model& m, const Points& pants, V center);
void hands(Points& x, const Model& model, const Action& action, int side) {
  auto& arm = action.arms[side];
  auto& loop = model.loops[side];
  auto w = arm.wrist, z = unit(w - arm.elbow), u = unit(arm.lateral - z * dot(z, arm.lateral)), v = cross(z, u);
  auto start = x.size();
  for (auto p : model.hands[side]) {
    auto h = ramp(0, 33, 16 - p.z);
    x.push_back(w + apply_matrix(arm.hand, p) + (z - apply_matrix(arm.hand, {0, 0, 1})) * (h * p.z));
  }
  auto d = x[start] - x[start + 20];
  auto ex = unit(d - z * dot(d, z));
  double twist = std::atan2(dot(ex, v), dot(ex, u));
  constexpr double tau = 2 * std::numbers::pi;
  for (int k = 0; k < 40; k++) {
    double a = k * tau / 40;
    x[start + k] = w - z * 19 + ex * (20 * std::cos(a)) + cross(z, ex) * ((side ? 14 : -14) * std::sin(a));
  }
  for (std::size_t k = 0; k < loop.size(); k++) {
    double a = k * tau / loop.size();
    x[loop[k]] = w - z * 60 + u * (43 * std::cos(a)) + v * (44 * std::sin(a));
  }
  constexpr V rings[] = {{-52, 42, 0},   {-46, 38, 0},   {-44, 36, 0},   {-42, 37, 0},  {-39, 38, 0}, {-23, 36, 0},
                         {-10, 34, 0},   {-9, 33, 0},    {-7, 34, 0},    {-5, 33, 0},   {-4, 30, 0},  {-6, 26, 0},
                         {-10, 25, .12}, {-14, 24, .32}, {-17, 23, .55}, {-19, 22, .8}, {-20, 21, 1}};
  for (auto [offset, r, turn] : rings)
    for (int i = 0; i < 36; i++) {
      double a = i * tau / 36 + twist * turn;
      x.push_back(w + z * offset + (u * std::cos(a) + v * std::sin(a)) * r);
    }
}
void jacket(Points& x, const Model& m, const Action& action) {
  double gain[2];
  for (int i = 0; i < 2; i++) {
    auto& a = action.arms[i];
    gain[i] = .84 + .28 * (1 - dot(unit(a.elbow - a.shoulder), unit(a.wrist - a.elbow)));
  }
  for (auto& layer : m.layers)
    for (auto [a, b] : layer)
      x.push_back((x[a] + x[b]) * .5);
  auto normal = normals(x, m.jacket, 1, true);
  Points sum(x.size());
  Indices degree(x.size());
  for (auto f : m.jacket)
    for (int k = 0; k < 3; k++) {
      int i = f.id[k];
      sum[i] = sum[i] + normal[f.id[(k + 1) % 3]];
      degree[i]++;
    }
  for (std::size_t i = 0; i < x.size(); i++) {
    auto [seam, fold, blend] = m.flutes[i];
    if (degree[i])
      x[i] = x[i] + unit(normal[i] + sum[i] / degree[i]) * ((seam + fold * gain[m.rest[i].x >= 0]) * blend);
  }
}
Character pose_actor(const Model& m, const Action& action, int k, const Points& pants) {
  auto& world = action.world;
  auto& joints = action.joints;
  Points x(m.bind.size());
  x.reserve(m.rest.size());
  auto wind = apply_matrix(action.hair,
                           {3.1 * (std::sin(k * .129) + .29 * std::sin(.217 * k + .5)), 1.3 * std::sin(k * .133), 0});
  auto sat = [](double t) { return std::clamp(t, 0., 1.); };
  for (std::size_t i = 0; i < x.size(); i++) {
    auto p = m.bind[i];
    auto& w = m.weights[i];
    auto& q = x[i];
    for (int j = 0; j < 22; j++)
      if (w[j] != 0)
        q = q + joints[j].point(p) * w[j];
    if (i < 25373 && w[5] > .4) {
      q = q + wind * (ramp(43, 61, std::abs(p.x)) * ramp(0, 81, 431 - p.z) * ramp(267, 307, p.z));
      if (w[5] >= .6)
        q = q + apply_matrix(action.hair, {0, 0, 7.5}) * (sat((p.y - 44) / 9) * sat((455 - p.z) / 48) *
                                                          sat((p.z - 379) / 11) * sat((46 - std::abs(p.x)) / 14));
    }
    for (int side = 0; side < 2; side++) {
      int j = 7 + 4 * side;
      if (w[j] + w[j + 1] + w[j + 2] <= .79 || p.z >= 164 || p.z <= -20)
        continue;
      auto& a = action.arms[side];
      auto local = p - m.bones[j + 1];
      double h = ramp(0, 90, 45 - local.z);
      auto base = joints[j].rotate(local), end = apply_matrix(a.align, joints[j + 1].rotate(local));
      q = a.elbow + rotate(base * (1 - h) + end * h, unit(a.twist), length(a.twist) * h);
    }
  }
  for (int pass = 0; pass < 3; pass++) {
    Points sum(x.size());
    Indices n(x.size());
    for (auto f : m.body)
      for (int i : f.id)
        for (int j : f.id)
          if (i != j) {
            sum[i] = sum[i] + x[j];
            n[i]++;
          }
    for (std::size_t i = 0; i < x.size(); i++) {
      double z = m.bind[i].z;
      if (z < 262 && n[i] >= 4 && (z > 0 || z < -130))
        x[i] = x[i] + (sum[i] / n[i] - x[i]) * .54;
    }
  }
  for (int side = 0; side < 2; side++)
    hands(x, m, action, side);
  auto up = unit(world.rotate(action.trunk.axis(2))), pelvis = unit(up * .32 + V{0, 0, .68}), axis = cross(up, pelvis);
  double angle = std::atan2(length(axis), dot(up, pelvis));
  axis = world.inverse(unit(axis));
  auto pivot = action.trunk.axis(3) * 1000;
  for (std::size_t i = 0; i < m.bind.size(); i++) {
    auto& w = m.weights[i];
    double h = ramp(0, 128, 188 - m.bind[i].z) * sat(w[0] + w[1] + w[2] + w[3]);
    if (h > .001)
      x[i] = pivot + rotate(x[i] - pivot, axis, angle * h);
  }
  for (auto& p : x)
    p = world.point(p * .001);
  fit_waist(x, m, pants, world.point(action.trunk.axis(3)));
  for (auto& p : x)
    p = world.inverse(p - world.axis(3)) * 1000;
  jacket(x, m, action);
  for (auto& p : x)
    p = world.point({float(p.x * .001), float(p.y * .001), float(p.z * .001)});
  Character result{{std::move(x), {}}, {}};
  for (int j = 0; j < 4; j++) {
    auto a = world.rotate(joints[5].axis(j)) * .001;
    if (j == 3)
      a = a + world.axis(3);
    result.head.a[0][j] = a.x;
    result.head.a[1][j] = a.y;
    result.head.a[2][j] = a.z;
  }
  for (auto t : m.triangles)
    result.mesh.faces.push_back({int(t.i), int(t.j), int(t.k)});
  return result;
}
} // namespace ib::illustration
