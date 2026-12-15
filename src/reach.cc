// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.reach;
import std;
export import inbetween.motion;
import inbetween.distance;

export namespace ib::reach {
using geo::Vector;
enum class Stance { flat, early, raised };
struct Posture {
  rig::Pose q;
  rig::Rigid base;
};
struct Direction {
  double tilt{}, spread{}, swivel{}, nod{};
  std::optional<Vector> head_center{};
  double roll_bias{};
};
inline Posture descent(const rig::Human& h, Stance stance, double u, double correction = 0, Direction direction = {}) {
  using namespace rig;
  auto q = h.rig.rest();
  auto ease = [](double t) {
    t = std::clamp(t, 0., 1.);
    return t * t * t * (10 + t * (-15 + 6 * t));
  };
  double lift = stance == Stance::early    ? .38 * std::pow(std::max(0., (u - .45) / .55), 2)
                : stance == Stance::raised ? .32 * ease((u - .69) / .31)
                                           : 0;
  auto knee = .16 + 2.13 * u;
  auto ankle = .09 + .66 * u - .48 * lift;
  if (stance == Stance::raised)
    ankle =
        .09 + .66 * u + .160 * ease((u - .04) / .59) - .12 * ease((u - .56) / .44) - (.86 + direction.roll_bias) * lift;
  for (auto& l : {h.left, h.right}) {
    q[l.knee.index] = {knee};
    q[l.ankle.index] = {ankle + correction};
    q[l.toe.index] = {lift};
  }
  // Recover the ankle-to-hip offset in foot space before banking the foot.
  // Align it to the sagittal plane, then unwind each mirrored limb from its fixed sole.
  auto raw = h.rig.forward(q);
  auto& r = h.right;
  auto offset = raw[r.foot].inverse().apply(raw[r.femur].origin);
  auto bank = std::atan2(offset.z, offset.y);
  auto flat = Rigid{{0, .06, .5 * h.dimensions.hip_width}};
  auto goal = foot(h.sole(), flat, lift > 0 ? Support::rolling : Support::planted, {lift});
  auto rotation = goal * turn(x, {-bank}) * raw[r.foot].inverse();
  double tilt = (-.33 + direction.tilt) * u;
  for (auto& l : {h.left, h.right}) {
    q[l.bank.index] = {bank};
    q[l.hip.index] = {std::atan2(-rotation.j.x, rotation.j.y) - tilt};
    q[l.adduction.index] = {std::asin(rotation.j.z)};
    q[l.rotation.index] = {std::atan2(-rotation.i.z, rotation.k.z)};
  }
  q[h.tilt.index] = {tilt};
  q[h.bend.index] = {.03 + .99 * u};
  q[r.raise.index] = {.3 + .5 * u};
  q[r.elbow.index] = {2.3 - .35 * u};
  q[r.spread.index] = {.19 + direction.spread * u};
  q[h.left.swivel.index] = {direction.swivel * u};
  q[h.nod.index] = {direction.nod * u};
  q[h.left.raise.index] = {.10 + 1.05 * u};
  q[h.left.spread.index] = {.12};
  q[h.left.elbow.index] = {.32};
  auto base = Rigid{goal.origin - h.rig.forward(q)[r.foot].origin};
  return {std::move(q), base};
}
inline rig::Landmark tip(const rig::Human& h) {
  return {h.left.digits[2].last, {0, -.025, 0}};
}
inline rig::Solution touch(const rig::Human& h, Posture p, Vector goal) {
  auto& l = h.left;
  return rig::solve(h.rig, std::move(p.q), tip(h), goal, p.base, 1.e-8, {l.raise, l.spread, l.elbow, l.wrist});
}
inline std::vector<motion::Particle> particles(const rig::Human& h, const rig::Frames& f,
                                               std::optional<Vector> head = {}) {
  auto torso = h.dimensions.torso;
  std::vector<motion::Particle> m{{8, f[h.pelvis].origin},
                                  {16, f[h.spine].apply({.035, .4 * torso, 0})},
                                  {5, head ? f[h.head].apply(*head) : f[h.spine].apply({.04, 1.1 * torso, 0})}};
  auto segment = [&](double kg, rig::Body a, rig::Body b) { m.push_back({kg, (f[a].origin + f[b].origin) * .5}); };
  for (auto& l : {h.left, h.right}) {
    segment(6, l.femur, l.tibia);
    segment(3, l.tibia, l.foot);
    segment(1, l.foot, l.toes);
    segment(1.7, l.upper, l.ulna);
    segment(1.2, l.ulna, l.hand);
    segment(.5, l.hand, l.digits[2].last);
  }
  return m;
}
inline double clearance(const rig::Human& h, const rig::Frames& f) {
  using collision::Capsule;
  auto minimum = std::numeric_limits<double>::infinity();
  for (auto& arm : {h.left, h.right}) {
    auto a = f[arm.upper].origin, b = f[arm.ulna].origin, c = f[arm.hand].origin,
         d = f[arm.digits[2].last].apply({0, -.025, 0});
    for (auto& leg : {h.left, h.right}) {
      auto e = f[leg.femur].origin, g = f[leg.tibia].origin, k = f[leg.foot].origin;
      for (auto x : {Capsule{a, b, .037}, Capsule{b, c, .028}, Capsule{c, d, .026}})
        for (auto y : {Capsule{e, g, .058}, Capsule{g, k, .042}})
          minimum = std::min(minimum, collision::clearance(x, y));
    }
  }
  return minimum;
}
struct Sample {
  rig::Frames frames;
  std::vector<motion::Particle> masses;
  motion::Patch patch;
  motion::Balance balance;
  double clearance, drift, gap, heel;
  Vector finger;
};
struct Trial {
  Stance stance;
  motion::Mode mode;
  int hz = 60;
  Vector goal{.42, 0, -.31};
  Direction direction{};
  std::size_t contact() const {
    if (hz < 10 || hz > 1000)
      throw std::invalid_argument("Invalid study frequency");
    return 2 * hz;
  }
  motion::Window window() const {
    auto first = contact();
    motion::Window w{Rate(hz), {0}, {1}, {}, {{first, std::size_t(3 * hz), 1}}};
    for (int i = 0; i <= 3 * hz; ++i) {
      double t = double(i) / hz;
      w.goals.push_back(t < .2    ? 0
                        : t < .8  ? .6 * (t - .2)
                        : t < 1.6 ? .36 + .7 * (t - .8)
                        : t < 2   ? .92 + .2 * (t - 1.6)
                                  : 1.);
    }
    return w;
  }
  rig::Solution request_touch(const rig::Human& h, std::size_t index) const {
    auto phase = motion::solve(window(), mode);
    return touch(h, descent(h, stance, phase.at(index), 0, direction), goal);
  }

 private:
  // Linearize sagittal motion about the ankle line. Recompute the full bank and twist each pass.
  // A central difference couples only three samples in the pressure constraint.
  void transfer(const std::vector<Sample>& out, const rig::Human& h, std::vector<double>& delta) const {
    auto n = contact();
    struct Row {
      double upper{};
      Vector rhs{};
    };
    std::vector<Row> rows(n + 1);
    auto derivative = [&](const Sample& b, Vector v) {
      auto pivot = b.frames[h.left.foot].origin;
      return Vector{v.y - pivot.y, pivot.x - v.x, 0};
    };
    for (std::size_t i = 3; i < n; ++i) {
      auto& a = out[i - 1];
      auto& b = out[i];
      auto& c = out[i + 1];
      auto t = std::clamp((double(i) / hz - .30) / .96, 0., 1.);
      Vector point{.04 + .11 * t * t * (3 - 2 * t), 0, 0};
      double lower = 0, diag = 0, upper = 0, residual = 0;
      for (auto [prev, now, next] : std::views::zip(a.masses, b.masses, c.masses)) {
        auto p = now.position - point;
        auto d = derivative(b, now.position);
        auto k = now.kg * hz * hz;
        auto load = (next.position - now.position + (prev.position - now.position)) * k + Vector{0, 9.81 * now.kg, 0};
        residual += cross(p, load).z;
        lower += k * cross(p, derivative(a, prev.position)).z;
        diag += cross(d, load).z - 2 * k * cross(p, d).z;
        upper += k * cross(p, derivative(c, next.position)).z;
      }
      auto pivot = diag - lower * rows[i - 1].upper;
      if (!(pivot > 1.e-10))
        throw std::domain_error("Singular pressure correction");
      // Allow two smooth changes to the pressure target to match both boundary velocities.
      // Carry the particular solution and both response columns through one elimination.
      auto time = double(i) / hz;
      auto pulse = [](double t) {
        auto a = std::max(0., 1 - t * t);
        return a * a;
      };
      Vector rhs{-residual, pulse((time - .33) / .30), pulse((time - 1.74) / .26)};
      rows[i] = {upper / pivot, (rhs - rows[i - 1].rhs * lower) * (1 / pivot)};
    }
    for (auto i = n; i-- > 3;)
      rows[i].rhs = rows[i].rhs - rows[i + 1].rhs * rows[i].upper;
    auto weights = cross(rows[3].rhs, rows[n - 1].rhs);
    if (std::abs(weights.x) < 1.e-18)
      throw std::domain_error("Insufficient pressure controls");
    for (std::size_t i = 4; i < n - 1; ++i)
      delta[i] += dot(rows[i].rhs, weights) / weights.x;
  }

 public:
  std::vector<Sample> run(const rig::Human& h) const { return run(h, window().goals); }
  std::vector<Sample> run(const rig::Human& h, const std::vector<double>& goals) const {
    auto w = window();
    if (goals.size() != w.goals.size())
      throw std::invalid_argument("Incomplete reach goals");
    w.goals = goals;
    auto phase = motion::solve(w, mode);
    auto end = touch(h, descent(h, stance, phase[contact()], 0, direction), goal);
    if (!end.reached)
      throw std::domain_error("Unreachable water contact");
    auto& l = h.left;
    auto initial = descent(h, stance, 0, 0, direction);
    std::vector<Sample> out;
    std::vector<double> delta(phase.size());
    auto passes = stance == Stance::raised && mode == motion::Mode::interval ? 3 : 0;
    for (int pass = 0; pass <= passes; ++pass) {
      out.clear();
      for (std::size_t i = 0; i < phase.size(); ++i) {
        auto u = phase[i];
        auto p = descent(h, stance, u, delta[i], direction);
        for (auto [j] : {l.raise, l.spread, l.elbow, l.wrist})
          p.q[j].value = std::lerp(initial.q[j].value, end.pose[j].value, u);
        if (i >= contact()) {
          // The shoulder keeps moving during the reach hold. Resolve the arm in world space.
          double t = double(i - contact()) / hz;
          p.q[h.bend.index].value += .018 * t * t * t * (10 + t * (-15 + 6 * t));
          auto locked = touch(h, p, goal);
          if (!locked.reached)
            throw std::domain_error("Water hold infeasible");
          p.q = std::move(locked.pose);
        }
        auto f = h.rig.forward(p.q, p.base);
        auto sole = h.sole();
        double drift = 0, gap = 0, heel = 0;
        constexpr double toe = .055;
        for (auto leg_ptr : {&h.left, &h.right}) {
          auto& leg = *leg_ptr;
          auto foot = f[leg.foot], toes = f[leg.toes];
          Vector anchor{sole.ball.x, 0, (leg_ptr == &h.left ? -.5 : .5) * h.dimensions.hip_width};
          auto ball = foot.apply(sole.ball), front = toes.apply({toe, 0, 0});
          drift = std::max({drift, norm(ball - anchor), norm(front - (anchor + Vector{toe, 0, 0}))});
          double height = foot.apply(sole.heel).y;
          heel = std::max(heel, height);
          gap = std::max({gap, std::abs(ball.y), std::abs(front.y), -height, stance == Stance::flat ? height : 0.});
        }
        auto side = h.dimensions.hip_width * .5;
        motion::Patch patch{heel > 1.e-9 ? sole.ball.x : sole.heel.x, sole.ball.x + toe, -side, side};
        auto masses = particles(h, f, direction.head_center);
        auto finger = f.at(tip(h));
        auto space = clearance(h, f);
        out.push_back({std::move(f), std::move(masses), patch, {}, space, drift, gap, heel, finger});
      }
      if (pass < passes)
        transfer(out, h, delta);
    }
    for (std::size_t i = 0; i < out.size(); ++i) {
      auto& s = out[i];
      auto force =
          motion::reaction(out[i ? i - 1 : i].masses, s.masses, out[std::min(i + 1, out.size() - 1)].masses, w.rate);
      s.balance = motion::audit(s.patch, s.masses, force, .65);
    }
    return out;
  }
};

struct Report {
  double speed{}, acceleration{}, jerk{}, entry{}, exit{}, touch_jump{}, wrist_travel{}, finger_error{},
      shoulder_travel{}, gap{}, drift{}, heel{}, force{}, moment{};
  double clearance = std::numeric_limits<double>::infinity(), margin = clearance;
};
inline Report measure(const Trial& t, const rig::Human& h, const std::vector<Sample>& a) {
  Report r;
  auto k = t.contact();
  if (a.size() != std::size_t(3 * t.hz + 1))
    throw std::invalid_argument("Incomplete motion study");
  auto wrist = [&](auto i) { return a[i].frames[h.left.hand].origin; };
  auto speed = [&](auto i) { return (wrist(i + 1) - wrist(i)) * double(t.hz); };
  auto acceleration = [&](auto i) { return (speed(i + 1) - speed(i)) * double(t.hz); };
  r.entry = norm(speed(0));
  r.exit = norm(speed(a.size() - 2));
  r.touch_jump = norm(speed(k) - speed(k - 1));
  for (std::size_t i = 0; i < a.size(); ++i) {
    auto& b = a[i];
    if (i + 1 < a.size())
      r.speed = std::max(r.speed, norm(speed(i)));
    if (i + 2 < a.size())
      r.acceleration = std::max(r.acceleration, norm(acceleration(i)));
    if (i + 3 < a.size())
      r.jerk = std::max(r.jerk, norm(acceleration(i + 1) - acceleration(i)) * t.hz);
    if (i >= k) {
      r.wrist_travel = std::max(r.wrist_travel, norm(wrist(i) - wrist(k)));
      r.shoulder_travel =
          std::max(r.shoulder_travel, norm(b.frames[h.left.upper].origin - a[k].frames[h.left.upper].origin));
      r.finger_error = std::max(r.finger_error, norm(b.finger - t.goal));
    }
    r.gap = std::max(r.gap, b.gap);
    r.drift = std::max(r.drift, b.drift);
    r.heel = std::max(r.heel, b.heel);
    r.clearance = std::min(r.clearance, b.clearance);
    r.force = std::max(r.force, norm(b.balance.residual.force));
    r.moment = std::max(r.moment, norm(b.balance.residual.moment));
    r.margin = b.balance.pressure ? std::min(r.margin, b.patch.margin(*b.balance.pressure))
                                  : -std::numeric_limits<double>::infinity();
  }
  return r;
}
} // namespace ib::reach
