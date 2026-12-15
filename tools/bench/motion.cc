// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.reach;
int main() {
  using namespace ib;
  auto h = rig::human({{.42, .39}});
  std::println("stance,interval,t,px,py,pz,com,cop,rear,front,margin,static,force,moment,heel,drift,gap,clearance,wx,"
               "wy,wz,hx,hy,kx,ky,ax,ay,sx,sy,ex,ey");
  for (auto s : {reach::Stance::flat, reach::Stance::early, reach::Stance::raised})
    for (auto mode : {motion::Mode::pose, motion::Mode::interval}) {
      reach::Trial a{s, mode};
      auto frames = a.run(h);
      auto m = reach::measure(a, h, frames);
      std::println(std::cerr,
                   "{} {}   speed {:.4f} acc {:.3f} jerk {:.2f}  boundary {:.6g} {:.6g} touch {:.6g}  wrist {:.6f} "
                   "shoulder {:.6f} finger {:.2g}   gap {:.2g} drift {:.2g} heel {:.5f} space {:.5f} margin {:.5f} "
                   "force {:.3g} moment {:.3g}",
                   int(s), int(mode), m.speed, m.acceleration, m.jerk, m.entry, m.exit, m.touch_jump, m.wrist_travel,
                   m.shoulder_travel, m.finger_error, m.gap, m.drift, m.heel, m.clearance, m.margin, m.force, m.moment);
      for (auto [i, b] : std::views::zip(std::views::iota(0), frames)) {
        auto& r = b.balance;
        auto p = r.pressure.value_or(geo::Vector{std::numeric_limits<double>::quiet_NaN(), 0, 0});
        auto wrist = b.frames[h.left.hand].origin;
        std::print("{},{},{}", int(s), int(mode), double(i) / a.hz);
        for (double x : {b.finger.x, b.finger.y, b.finger.z, r.center.x, p.x, b.patch.rear, b.patch.front,
                         b.patch.margin(p), b.patch.margin(r.center), norm(r.residual.force), norm(r.residual.moment),
                         b.heel, b.drift, b.gap, b.clearance, wrist.x, wrist.y, wrist.z})
          std::print(",{}", x);
        for (auto id : {h.left.femur, h.left.tibia, h.left.foot, h.left.upper, h.left.ulna}) {
          auto v = b.frames[id].origin;
          std::print(",{},{}", v.x, v.y);
        }
        std::println("");
      }
    }
}
