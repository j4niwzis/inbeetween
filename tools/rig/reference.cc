// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.articulation;

namespace {
using namespace ib::rig;
namespace geo = ib::geo;
template <class T = double> T read() {
  T value;
  if (!(std::cin >> value))
    throw std::runtime_error("Truncated model comparison");
  return value;
}
Vector point() {
  return {read(), read(), read()};
}
Rigid offset() {
  auto p = point(), r = point();
  return Rigid{p} * turn(x, {r.x}) * turn(y, {r.y}) * turn(z, {r.z});
}
Curve law() {
  int count = read<int>();
  if (!count || count > 32 || count < -128)
    throw std::invalid_argument("Invalid joint function");
  if (count > 0) {
    std::vector<double> p;
    for (int i = 0; i < count; ++i)
      p.push_back(read());
    return Curve{std::move(p)};
  }
  std::vector<Knot> knots;
  for (int i = 0; i < -count; ++i)
    knots.push_back({read(), read(), read()});
  return Curve{std::move(knots)};
}
Joint coupled(Control q) {
  Joint joint{offset(), offset()};
  for (auto list : {&joint.rotations, &joint.translations})
    for (int i = 0; i < 3; ++i)
      list->push_back({q, point(), law()});
  return joint;
}
struct Pin {
  Body body;
  Control angle;
};
Pin pin(Hierarchy& h, Body parent) {
  Joint joint{offset(), offset()};
  auto c = h.control({{{read()}, {read()}}, {read()}, read<bool>()});
  joint.rotations.push_back({c, z});
  return {h.attach(parent, std::move(joint)), c};
}
} // namespace
int main() try {
  Hierarchy h;
  Range domain{{read()}, {read()}};
  auto knee = h.control({domain});
  auto tibia = h.attach(root, coupled(knee));
  auto patella = h.attach(root, coupled(knee));
  auto ankle = pin(h, tibia);
  auto foot = pin(h, ankle.body);
  auto toes = pin(h, foot.body);
  auto q = h.rest();
  for (auto locked : {foot.angle, toes.angle}) {
    auto p = q;
    p[locked.index].value += .01;
    try {
      h.validate(p);
      throw std::runtime_error("Unlocked model coordinate");
    } catch (const std::out_of_range&) {
    }
  }
  for (auto angle : {domain.low.value - 1.e-6, domain.high.value + 1.e-6}) {
    auto p = q;
    p[knee.index] = {angle};
    try {
      h.forward(p);
      throw std::runtime_error("Accepted extrapolation");
    } catch (const std::out_of_range&) {
    }
  }
  std::array<double, 5> position{}, orientation{};
  double inverse_error = 0;
  for (int s = 0; s < 41; s++) {
    q[knee.index] = {read()};
    q[ankle.angle.index] = {read()};
    auto frames = h.forward(q);
    std::size_t n = 0;
    for (auto b : {tibia, patella, ankle.body, foot.body, toes.body}) {
      Rigid ref{point(), point(), point(), point()};
      ref.validate();
      auto t = frames[b];
      position[n] = std::max(position[n], geo::norm(t.origin - ref.origin));
      for (auto axis : {x, y, z})
        orientation[n] = std::max(orientation[n], geo::norm(t.rotate(axis) - ref.rotate(axis)));
      ++n;
    }
    auto seed = q;
    seed[knee.index].value += s < 20 ? .1 : -.1;
    seed[ankle.angle.index].value -= .04;
    Landmark toe{toes.body, {.05, 0, 0}};
    auto answer = solve(h, seed, toe, frames.at(toe));
    if (!answer.reached)
      throw std::runtime_error(std::format("IK sample {} residual {}", s, answer.residual));
    inverse_error = std::max({inverse_error, std::abs(answer.pose[knee.index].value - q[knee.index].value),
                              std::abs(answer.pose[ankle.angle.index].value - q[ankle.angle.index].value)});
  }
  for (auto n : std::views::iota(0, 5))
    std::cout << std::format("body {} origin {:.6g} m axis {:.6g}\n", n, position[n], orientation[n]);
  std::cout << std::format("41 poses, max IK angle error {:.6g} rad\n", inverse_error);
  return std::ranges::max(position) > 1.e-8 || std::ranges::max(orientation) > 1.e-8 || inverse_error > 1.e-5;
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
