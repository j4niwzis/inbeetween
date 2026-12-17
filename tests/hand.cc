// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.hand;

namespace {
using namespace ib::hand;
void check(bool value, std::source_location at = std::source_location::current()) {
  if (!value)
    throw std::runtime_error(std::format("Hand check failed at {}", at.line()));
}
void rejects(auto f) {
  try {
    f();
  } catch (const std::invalid_argument&) {
    return;
  }
  throw std::runtime_error("Expected invalid hand input");
}
void lengths(const Model& model, const Result& pose) {
  for (auto [shape, skeleton] : std::views::zip(model, pose.skeleton))
    for (unsigned i = 0; i < 3; i++)
      check(std::abs(norm(skeleton.joint(i + 1) - skeleton.joint(i)) - shape.lengths[i]) < 1e-12);
}
} // namespace
int main() {
  constexpr auto model = standard();
  constexpr auto start = open();
  auto flat = evaluate(model, start);
  lengths(model, flat);
  check(flat.closest.gap > 0);
  auto crossed = start;
  crossed[0].spread = -.25;
  crossed[1].spread = .25;
  check(evaluate(model, crossed).closest.gap < 0);
  rejects([&] { advance(model, crossed, start); });
  auto blocked = advance(model, start, crossed, {}, Side::left, .0001);
  check(blocked.closest.gap >= .0001 && blocked.closest.gap < .000101);
  check(blocked.fraction > 0 && blocked.fraction < 1);
  check(blocked.closest.a == Finger::index && blocked.closest.b == Finger::middle);
  lengths(model, blocked);
  // Both endpoints are clear. A test of only the final pose would
  // allow two fingers to exchange places through each other.
  auto wide = model;
  wide[0].socket.x += .024;
  auto before = start;
  before[0] = {-.4, 0, -.32};
  before[1] = {.4, 0, .32};
  auto after = before;
  std::swap(after[0].root, after[1].root);
  check(evaluate(wide, before).closest.gap > 0 && evaluate(wide, after).closest.gap > 0);
  auto stop = advance(wide, before, after);
  check(stop.fraction > 0 && stop.fraction < .5 && stop.closest.gap >= 0);
  auto bent = start;
  for (unsigned i = 0; i < 4; i++)
    bent[i] = {.12 - .08 * i, 0, .4, .7, .5};
  auto frame = ib::rig::turn(ib::rig::x, {.61});
  frame.origin = {.1, .2, .3};
  auto left = advance(model, start, bent, frame);
  auto right = advance(model, start, bent, frame, Side::right);
  check(left.fraction == 1 && right.fraction == 1);
  for (auto [a, b] : std::views::zip(left.skeleton, right.skeleton)) {
    auto p = frame.inverse().apply(a.tip), q = frame.inverse().apply(b.tip);
    check(norm(p - ib::geo::Vector{-q.x, q.y, q.z}) < 1.e-12);
  }
  for (int i = 0; i <= 64; i++) {
    auto q = bent;
    q[4].twist = -1.2 + 2.4 * i / 64;
    lengths(model, evaluate(model, q, frame));
  }
  auto q = start;
  q[3].end = 3.0;
  rejects([&] { evaluate(model, q); });
  check(project(model, q)[3].end == model[3].high.end);
  q[0].twist = std::numeric_limits<double>::quiet_NaN();
  rejects([&] { project(model, q); });
  auto invalid = model;
  invalid[1].lengths[2] = 0;
  rejects([&] { evaluate(invalid, start); });
  invalid = model;
  invalid[0].radius = -.1;
  rejects([&] { evaluate(invalid, start); });
  rejects([&] { advance(model, start, start, {}, Side::left, -1); });
  std::println("Hand: fixed lengths, mirror, limits and contact passed");
}
