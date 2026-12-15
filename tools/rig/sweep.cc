// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.human;

int main() {
  using namespace ib::rig;
  std::cout << std::setprecision(17);
  for (auto dimensions : {Dimensions{{.42, .39}}, Dimensions{{.48, .35}, .2, .56, .31, .23, .26}}) {
    auto h = human(dimensions);
    auto& leg = h.right;
    auto q = h.rig.rest();
    auto sole = h.sole();
    for (int sample = 0; sample <= 40; ++sample) {
      double t = sample / 40.;
      double angle = t * std::numbers::pi * 2 / 3;
      q[leg.hip.index] = {.69 * angle};
      q[leg.adduction.index] = {-.09 * t};
      q[leg.rotation.index] = {-.14 * t};
      q[leg.knee.index] = {angle};
      q[leg.ankle.index] = {.31 * angle};

      Rigid target{y * .06};
      auto pose = h.supported(q, leg, target, Support::planted);
      if (ib::geo::norm(pose.at({leg.foot, sole.ball}) - target.apply(sole.ball)) > 1.e-11 ||
          ib::geo::norm(pose.at({leg.foot, sole.heel}) - target.apply(sole.heel)) > 1.e-11)
        throw std::runtime_error("Support drift");
      std::cout << dimensions.leg.femur << ' ' << dimensions.leg.tibia << ' ' << dimensions.foot_length << ' ' << angle;
      for (auto body : {leg.femur, leg.tibia, leg.patella, leg.foot}) {
        auto r = pose[body];
        for (auto p : {r.origin, r.i, r.j, r.k})
          std::cout << ' ' << p.x << ' ' << p.y << ' ' << p.z;
      }
      std::cout << '\n';
    }
  }
}
