// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.profile;
import inbetween.reach;

namespace {
using namespace ib;
using namespace ib::profile;
void check(bool valid, std::source_location loc = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Profile test failed at {}", loc.line()));
}
void invalid(auto fn) {
  try {
    fn();
  } catch (const std::invalid_argument&) {
    return;
  }
  check(false);
}
constexpr Bounds limits{
    {.30, .30, .13, .36, .19, .175, .21, .08, -.05}, {.47, .47, .21, .53, .315, .29, .36, .18, .07}, 1.e-7};
void fitting() {
  rig::Dimensions ref{{.36, .41}, .16, .45, .21, .2, .24, .22};
  auto actual = rig::human({{.37, .39}, .175, .42, .24, .22, .24, .28, .13, .004});
  auto q = actual.rig.rest();
  q[actual.left.spread.index] = {.21};
  std::vector<View> views;
  for (auto angle : {0., .78, 1.57, 3.14}) {
    auto base = rig::Rigid{{.2, .7, -.06}};
    auto frame = rig::turn(rig::y, {angle + std::numbers::pi / 2});
    auto c = calibrate(frame, {}, {0, 1, 0}, {222, 700}, {222, 200});
    auto f = actual.rig.forward(q, base);
    View view{c, angle > 3 ? Role::validation : Role::training, q, base, {}};
    for (auto& l : {actual.left, actual.right})
      for (auto b : {l.femur, l.tibia, l.foot, l.upper, l.ulna, l.hand, actual.head}) {
        rig::Landmark point{b, b == actual.head ? Vector{.08, -.02, 0} : Vector{}};
        view.points.push_back({point, c.project(f.at(point)), .7});
      }
    view.points.push_back({{actual.head, {}}, {}, 1});
    view.points.push_back({{actual.head, {}}, Pixel{1.e6, 1.e6}, 0});
    views.push_back(view);
  }
  auto profile = fit(ref, limits, views);
  auto body = rig::human(profile.current());
  auto r = evaluate(body, views.back());
  check(*r.rms < 1.e-4 && !r.pixels[r.pixels.size() - 2]);
  for (auto [a, b] : std::views::zip(profile.fitted, values(actual.dimensions)))
    check(std::abs(a - b) < 1.e-6);
  views.back().points.front().seen = Pixel{1.e6, 0};
  check(fit(ref, limits, views).fitted == profile.fitted);
  auto edited = profile.with({Measure::shoulders, .305});
  check(edited.current().shoulder_width() == .305 && edited.delta()[6] > .08);
  edited.edits.pop_back();
  check(edited.delta() == profile.delta());
  invalid([&] { profile.with({Measure::forearm, -.1}); });
  invalid([&] { fit(ref, limits, {views.back()}); });
  invalid([&] { calibrate({}, {}, {}, {0, 0}, {1, 1}); });
  views.front().points[0].confidence = -1;
  invalid([&] { fit(ref, limits, views); });
  views.front().points[0].confidence = .7;
  auto constrained = limits;
  constrained.high[6] = .255;
  check(fit(ref, constrained, views).fitted[6] == .255);
}
void neck() {
  auto h = rig::human({{.37, .39}});
  auto q = h.rig.rest();
  Neck span{-.094, .008};
  invalid([] { Neck{1, 1}.weight(.1); });
  invalid([&] { NeckPose(span, {}, rig::Rigid{{.01, 0, 0}}); });
  for (double nod : {-.6, 0., .66})
    for (double yaw : {-.9, 0., .9}) {
      q[h.nod.index] = {nod};
      q[h.turn_head.index] = {yaw};
      q[h.lean.index] = {.15};
      q[h.bend.index] = {.83};
      q[h.left.raise.index] = {1.6};
      q[h.right.raise.index] = {.36};
      auto f = h.rig.forward(q, rig::Rigid{{.15, .42, .05}});
      auto socket = f[h.spine] * h.socket();
      NeckPose skin(span, socket, f[h.head]);
      // Share both rims with independently transformed collar and skull caps.
      // Compare their projected outlines in front, profile and oblique views.
      for (double azimuth : {0., .78, 1.57, 3.14}) {
        auto axis = rig::turn(rig::y, {azimuth}).i;
        for (double y : {-.10, .02}) {
          auto cap = y < 0 ? socket : f[h.head];
          double edge = -1.e6, rim = -1.e6;
          for (int i = 0; i < 32; ++i) {
            auto a = i * std::numbers::pi / 16;
            Vector p{.04 * std::cos(a), y, .04 * std::sin(a)};
            edge = std::max(edge, dot(axis, cap.apply(p)));
            rim = std::max(rim, dot(axis, skin.apply(p)));
          }
          check(std::abs(edge - rim) < 1.e-10);
        }
      }
      for (int i = 0; i < 32; ++i) {
        auto angle = i * std::numbers::pi / 16;
        Vector p{.04 * std::cos(angle), -.10, .04 * std::sin(angle)};
        auto prior = skin.apply(p);
        check(norm(prior - socket.apply(p)) < 1.e-10);
        for (int j = 1; j <= 120; ++j) {
          p.y = -.10 + .001 * j;
          auto next = skin.apply(p);
          check(norm(next - prior) < .003 && norm(next - prior) > .0001);
          // Reject local folds and a collapsed circumference between the rims.
          auto phi = angle + std::numbers::pi / 16;
          auto tangent = skin.apply({.04 * std::cos(phi), p.y, .04 * std::sin(phi)}) - next;
          auto radius = next - skin.apply({0, p.y, 0});
          check(dot(cross(next - prior, tangent), radius) > 1.e-10);
          prior = next;
        }
        check(norm(prior - f[h.head].apply(p)) < 1.e-10);
      }
    }
}
void transfer() {
  auto h = rig::human({{.365, .391}, .175, .418, .234, .222, .24, .283, .131, .002});
  for (auto hz : {60, 120})
    for (auto stance : {reach::Stance::flat, reach::Stance::raised}) {
      reach::Trial t{stance, motion::Mode::interval, hz};
      t.direction = {-.06, .4, 1.36, .66, Vector{.013, .079, 0}, .285};
      auto clip = t.run(h);
      auto m = measure(t, h, clip);
      check(m.clearance > .005 && m.margin > .005 && m.finger_error < 1.e-7 && m.drift < 1.e-10);
    }
}
} // namespace
int main() {
  fitting();
  neck();
  transfer();
  std::println("Shared dimensions, held-out view, reversible overrides, neck rings and reach OK");
}
