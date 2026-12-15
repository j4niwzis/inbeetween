// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.reach;
import inbetween.distance;

namespace {
using namespace ib;
void check(bool valid, std::source_location loc = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Motion check failed at line {}", loc.line()));
}
void invalid(auto op) {
  try {
    op();
  } catch (const std::invalid_argument&) {
    return;
  }
  check(false);
}
enum class Id { phase };
struct Codec {
  static constexpr std::uint64_t schema = 1;
  static void write(CheckpointWriter& out, const std::tuple<double>& v) { out.real(std::get<0>(v)); }
  static std::tuple<double> read(CheckpointReader& in) { return {in.real()}; }
};
void replay(bool wrist) {
  auto h = rig::human({{.42, .39}});
  auto trial = reach::Trial{reach::Stance::raised, motion::Mode::interval};
  auto w = trial.window();
  constexpr auto id = Id::phase;
  auto at = [](int step) { return SceneTime{Rational(step, 60)}; };
  auto drive = [&] {
    auto d = motion::driver<id>(w, 180);
    if (wrist) {
      auto clip = trial.run(h, w.goals);
      for (auto [sample, b] : std::views::zip(d.control.samples, clip))
        sample = b.frames[h.left.hand].origin.y;
      d.initial = d.control.samples.front();
    }
    return d;
  };
  auto build = [&] { return make_history<Codec>({250000, 0, 1, {}}, drive()); };
  auto old = build();
  auto value = [](auto result) { return std::get<0>(result.snapshot.get().values); };
  old.seek(at(360));
  auto before = value(old.seek(at(229)));
  w.goals[55] += .22;
  auto edited = old.fork<id>({at(235)}, drive().control);
  auto cold = build();
  auto after = edited.seek(at(229));
  check(after.from < at(55) && std::abs(value(after) - before) > 1.e-5);
  std::vector<double> reference;
  for (int i = 0; i <= 360; ++i)
    reference.push_back(value(cold.seek(at(i))));
  for (int i : {360, 190, 228, 235, 330, 170, 230, 260, 229, 203, 300})
    check(value(edited.seek(at(i))) == reference[i]);
  check(value(old.seek(at(229))) == before);
}
void trajectory() {
  using namespace motion;
  Window w{Rate(10), {0, 1}, {1, 1}, std::vector<double>(11), {{4, 6, .5}}};
  auto u = solve(w);
  check(u[0] == 0 && u[1] == .1 && u[2] == .2 && u[8] == .8 && u[9] == .9 && u[10] == 1);
  check(u[4] == .5 && u[5] == .5 && u[6] == .5 && u[3] > 0);
  check(solve(w, Mode::pose)[3] == 0);
  w.contacts.push_back({6, 7, 0});
  invalid([&] { solve(w); });
  w.contacts = {{2, 2, .4}};
  invalid([&] { solve(w); });
  w.contacts = {{1, 11, 0}};
  invalid([&] { solve(w); });
  w.contacts.clear();
  w.penalty = {0, 0, 0};
  check(solve(w) == solve(w, Mode::pose));
  w.penalty.jerk = -1;
  invalid([&] { solve(w); });
  w.penalty = {};
  w.goals[2] = std::numeric_limits<double>::quiet_NaN();
  invalid([&] { solve(w); });
  w.goals.resize(5);
  invalid([&] { solve(w); });
}
void loading() {
  using namespace motion;
  Patch p{-.1, .1, -.1, .1};
  std::vector<Particle> m{{2, {0, 1, 0}}};
  auto r = audit(p, m, reaction(m, m, m, Rate(10)), .5);
  check(r.pressure && norm(*r.pressure) == 0 && norm(r.residual.force) < 1.e-12);
  for (auto f : r.reactions)
    check(std::abs(f.y - 4.905) < 1.e-10);
  auto next = m;
  next[0].position.x = .1;
  auto demand = reaction(m, m, next, Rate(10));
  r = audit(p, m, demand, .5);
  check(p.margin(r.center) > 0 && p.margin(*r.pressure) < 0);
  check(r.residual.force.x > 10 && r.residual.moment.z < -17);
  check(!audit(p, m, {{0, -1, 0}, {}}, .5).pressure);
  auto yaw = audit(p, m, {{0, 100, 0}, {0, 1, 0}}, .5);
  check(norm(yaw.residual.moment) < 1.e-10);
  invalid([&] { audit(p, m, demand, -.1); });
  invalid([&] { reaction(m, m, {}, Rate(60)); });
  using collision::Capsule;
  Capsule a{{-1, 0, 0}, {1, 0, 0}, .1};
  check(std::abs(clearance(a, Capsule{{0, 1, 0}, {0, -1, 0}, .2}) + .3) < 1.e-12);
  check(std::abs(clearance(a, Capsule{{2, 0, 0}, {2, 0, 0}, .1}) - .8) < 1.e-12);
}
void crouch(int hz, reach::Stance s) {
  using namespace reach;
  auto h = rig::human({{.42, .39}});
  Trial t{s, motion::Mode::interval, hz};
  auto early = t.request_touch(h, hz);
  check(!early.reached && early.residual > .25);
  check(t.request_touch(h, t.contact()).reached);
  auto a = t.run(h);
  auto r = measure(t, h, a);
  check(r.gap < 1.e-11 && r.drift < 1.e-11 && r.clearance > 0);
  check(r.finger_error < 1.e-7 && r.wrist_travel < .01 && r.shoulder_travel > .005);
  check(r.entry < 1.e-10 && r.exit < 1.e-4);
  for (auto& b : a | std::views::take(t.contact()))
    check(b.finger.y > 0);
  if (s == Stance::early) {
    check(r.margin < -.1 && r.moment > 60);
    return;
  }
  check(r.margin > .005 && r.force < 1.e-8 && r.moment < 1.e-8);
  check(s == Stance::flat ? r.heel < 1.e-10 : r.heel > .05);
  t.mode = motion::Mode::pose;
  auto q = measure(t, h, t.run(h));
  check(q.acceleration > r.acceleration && q.jerk > r.jerk && q.touch_jump > r.touch_jump);
}
} // namespace
int main() {
  trajectory();
  loading();
  replay(false);
  replay(true);
  for (auto hz : {60, 120})
    for (auto s : {reach::Stance::flat, reach::Stance::early, reach::Stance::raised})
      crouch(hz, s);
  std::println("Window boundaries, branch replay, pressure, contact and clearance OK");
}
