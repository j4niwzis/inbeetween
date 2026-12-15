// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.actuation;

namespace {
using namespace ib;
using namespace ib::actuation;
Target goal(double time) {
  constexpr double w = std::numbers::pi / 2;
  double s = std::sin(time * w), c = std::cos(time * w);
  return {{{1.6 * s * s * s * s}, 6.4 * w * s * s * s * c}, 6.4 * w * w * (3 * s * s * c * c - s * s * s * s)};
}
struct Case {
  std::string_view name;
  double downward;
  enum class Mode { pose, track, replay } mode;
};
} // namespace
int main() {
  std::cout.exceptions(std::ios::badbit | std::ios::failbit);
  auto human = rig::human({{.42, .39}});
  auto& h = human.rig;
  auto& l = human.right;
  Path flexor{{{l.femur, {-.055, -.29, 0}}, {l.tibia, {-.025, -.09, 0}}}};
  Path extensor{{{l.femur, {.037, -.22, 0}}, {l.patella, {}}, {l.tibia, {.028, -.085, 0}}}};
  rig::Landmark ankle{l.foot, {}};
  Joint knee{l.knee,
             .04,
             {{3., {l.tibia, {0, -.17, 0}}}, {.85, {l.foot, {.04, -.03, 0}}}},
             {{flexor, 235}, {extensor, 370}},
             {0, -9.81, 0},
             {.2},
             1.6,
             .65};
  tissue::Patch patch({tissue::Quality::interactive});
  std::vector<Activations> playback;
  using enum Case::Mode;
  std::cout
      << "mode,t,q,actual,speed,acceleration,load,gravity,external,tendon,passive,prescribed,tracking,active,stop_"
         "impulse,estimated,a0,a1,lower0,upper0,objective,ambiguous,feasible,missing_nm,missing_n,lower1,upper1\n";
  std::cout << std::setprecision(14);
  for (auto run : {Case{"pose", 0, pose}, Case{"nominal", 0, track}, Case{"loaded", 18, track},
                   Case{"overload", 70, track}, Case{"playback", 18, Case::Mode::replay}}) {
    auto state = goal(0).state;
    auto tissue_state = patch.initial();
    auto q = h.rest();
    for (int i = 0; i < 240; i++) {
      double t = double(i) / 120;
      auto target = goal(t);
      if (run.mode == pose)
        state = target.state;
      q[l.knee.index] = state.angle;
      auto frames = h.forward(q);
      auto report = patch.advance(tissue_state, tissue::load(human, frames, l));
      auto tendon = tendon_load(report, frames, l);
      double applied = i >= 48 && i < 192 ? run.downward : 0;
      Force load{{0, -applied, 0}, ankle};
      Command input = Prescribe{target};
      if (run.mode == track)
        input = Track{target, {.06, .06}, 100, 20};
      if (run.mode == Case::Mode::replay)
        input = Activate{playback.at(i)};
      auto result = step(h, q, knee, state, input, {load, tendon}, Rational(1, 120));
      auto& b = result.model.balance;
      auto& estimate = result.estimate;
      Activations a;
      if (estimate) {
        for (auto& channel : estimate->estimates)
          a.push_back(channel.activation);
        if (run.name == "nominal")
          playback.push_back(a);
      } else
        a = result.authored;
      auto reaction = geo::dot(tendon.newtons, h.sample(tendon.point, l.knee, q).first);
      std::cout << run.name << ',' << t << ',' << target.state.angle.value << ',' << state.angle.value << ','
                << state.speed << ',' << result.acceleration << ',' << applied << ',' << b.gravity.nm << ','
                << b.external.nm << ',' << reaction << ',' << b.passive().nm << ',' << result.prescribed.nm << ','
                << result.tracking.nm << ',' << result.active.nm << ',' << result.stop_impulse << ',' << bool(estimate);
      if (!a.empty())
        std::cout << ',' << a[0] << ',' << a[1];
      else
        std::cout << ",,";
      if (estimate) {
        auto residual = missing_force(h, q, l.knee, ankle, estimate->residual);
        auto interval = estimate->estimates.front().compatible;
        std::cout << ',' << interval.low << ',' << interval.high << ',' << estimate->objective << ','
                  << estimate->ambiguous << ',' << estimate->feasible << ',' << estimate->residual.nm << ',';
        if (residual)
          std::cout << norm(residual->newtons);
        auto antagonist = estimate->estimates.back().compatible;
        std::cout << ',' << antagonist.low << ',' << antagonist.high;
      } else
        std::cout << ",,,,,,,,,";
      std::cout << '\n';
      state = result.next;
    }
  }
}
