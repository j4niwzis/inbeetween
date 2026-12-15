// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.human;
import std;
export import inbetween.articulation;

export namespace ib::rig {
// Synthetic control rig. Metres, X forward, Y up, Z right.
// The portable fixture has its own motion laws and independent toes.
struct Dimensions {
  atlas::Lengths leg;
  double hip_width = .18, torso = .51, upper_arm = .3, forearm = .25, foot_length = .24;
  // Preserve the original torso-relative width unless a profile supplies a socket distance.
  std::optional<double> shoulders{};
  double socket_height = .12, socket_forward = .01;
  double shoulder_width() const { return shoulders.value_or(.68 * torso); }
};
// Use socket-to-socket distances, even when the two bones have different local bases.
inline Dimensions fit_dimensions(Dimensions base, const atlas::Leg& leg) {
  auto lengths = atlas::Lengths{leg.femur.length(), leg.tibia.length()};
  leg.validate();
  base.leg = lengths;
  return base;
}
struct Digit {
  Control curl;
  Body first, last;
};
struct Limb {
  Control hip, adduction, rotation, knee, ankle, bank, toe;
  Body femur, tibia, patella, foot, toes;
  Control raise, spread, swivel, elbow, twist, wrist;
  Body clavicle, scapula, upper, ulna, radius, hand;
  std::array<Digit, 5> digits;
};
struct Cervical {
  double lower_share{};
};
struct Human {
  Hierarchy rig;
  Dimensions dimensions;
  Control tilt, bend, twist;
  Body pelvis, spine;
  Limb left, right;
  Body neck, head;
  Control nod, turn_head, lean;
  Rigid socket() const {
    return Rigid{{dimensions.socket_forward, .77 * dimensions.torso + dimensions.socket_height, 0}};
  }
  Rigid lower_socket() const {
    return Rigid{{.24 * dimensions.socket_forward, .77 * dimensions.torso + .36 * dimensions.socket_height, 0}};
  }
  Rigid upper_socket() const { return lower_socket().inverse() * socket(); }
  // Place the whole hierarchy from a single prescribed support, preserving all relative joint transforms.
  Frames supported(Pose q, const Limb& leg, Rigid flat, Support mode, Angle lift = {}, Rigid free_pose = {}) const {
    if (mode != Support::free)
      q.at(leg.toe.index) = lift;
    auto target = foot(sole(), flat, mode, lift, free_pose);
    auto raw = rig.forward(q);
    return rig.forward(q, target * raw[leg.foot].inverse());
  }
  Sole sole() const { return {{-.25 * dimensions.foot_length, -.06, 0}, {.52 * dimensions.foot_length, -.06, 0}}; }
};
inline Human human(Dimensions d, Cervical bend = {}) {
  if (!(bend.lower_share >= 0 && bend.lower_share <= 1))
    throw std::invalid_argument("Invalid cervical split");
  for (double size : {d.leg.femur, d.leg.tibia, d.hip_width, d.torso, d.upper_arm, d.forearm, d.foot_length,
                      d.shoulder_width(), d.socket_height})
    if (!(size > 0) || !std::isfinite(size))
      throw std::invalid_argument("Invalid body dimension");
  if (!std::isfinite(d.socket_forward))
    throw std::invalid_argument("Invalid head position");
  Human h{};
  h.dimensions = d;
  auto& r = h.rig;
  auto range = [&](double lo, double hi) { return r.control({{{lo}, {hi}}}); };
  auto poly = [](std::initializer_list<double> p) { return Curve{std::vector<double>(p)}; };
  auto hinge = [&](Body parent, Vector origin, Control coordinate, Vector axis) {
    return r.attach(parent, {Rigid{origin}, {}, {{coordinate, axis}}});
  };
  h.tilt = range(-.55, .55);
  h.bend = range(-.45, 1.05);
  h.twist = range(-.65, .65);
  h.pelvis = hinge(root, {}, h.tilt, z);
  h.spine = r.attach(h.pelvis, {Rigid{y * (.17 * d.torso)}, {}, {{h.bend, z * -1}, {h.twist, y}}});
  auto side = [&](double sign) {
    Limb l{};
    l.hip = range(-.5, 2.4);
    l.adduction = range(-.65, .45);
    l.rotation = range(-.6, .6);
    l.knee = range(0, 2.35);
    // Example pose-dependent range for dorsiflexion, not a measured clinical limit.
    l.ankle = r.control({{{-.8}, {.85}}, {}, false, Conditional{l.knee, poly({-.8}), poly({.12, .53})}});
    l.bank = range(-.35, .35);
    l.toe = range(-.35, 1.35);
    l.femur = r.attach(
        h.pelvis,
        {Rigid{z * (sign * .5 * d.hip_width)}, {}, {{l.hip, z}, {l.adduction, x * sign}, {l.rotation, y * sign}}});
    auto distal = Rigid{y * (-d.leg.femur)};
    l.tibia = r.attach(l.femur, {distal,
                                 {},
                                 {{l.knee, z * -1}, {l.knee, y, poly({-.025 * sign, .11 * sign, 0})}},
                                 {{l.knee, x, poly({-.0035, -.001, 0})}, {l.knee, y, poly({.0015, 0, 0})}}});
    l.patella = r.attach(l.femur, {distal,
                                   {},
                                   {{l.knee, z, poly({-.72, 0})}},
                                   {{l.knee, x, poly({-.012, 0, .045})}, {l.knee, y, poly({-.032, .02})}}});
    l.foot = r.attach(l.tibia, {Rigid{y * (-d.leg.tibia)}, {}, {{l.ankle, z}, {l.bank, x * sign}}});
    l.toes = hinge(l.foot, h.sole().ball, l.toe, z);

    l.raise = range(-.45, 2.9);
    l.spread = range(-.45, 1.4);
    l.swivel = range(-1.6, 1.6);
    l.elbow = range(0, 2.55);
    l.twist = range(-1.35, 1.35);
    l.wrist = range(-.85, .85);
    l.clavicle = r.attach(h.spine, {Rigid{y * (.77 * d.torso)}, {}, {{l.raise, x, poly({-.08 * sign, 0})}}});
    l.scapula = r.attach(l.clavicle, {Rigid{z * (sign * (.5 * d.shoulder_width() - .08 * d.torso))},
                                      {},
                                      {{l.raise, z, poly({.26, 0})}},
                                      {{l.raise, y, poly({.012, 0})}}});
    l.upper = r.attach(l.scapula, {Rigid{z * (sign * .08 * d.torso)},
                                   {},
                                   {{l.raise, z, poly({.74, 0})}, {l.spread, x * -sign}, {l.swivel, y * sign}}});
    l.ulna = hinge(l.upper, y * (-d.upper_arm), l.elbow, z);
    l.radius = hinge(l.ulna, {}, l.twist, y * sign);
    l.hand = hinge(l.radius, y * (-d.forearm), l.wrist, z);
    for (std::size_t n = 0; n < l.digits.size(); ++n) {
      auto& digit = l.digits[n];
      digit.curl = range(0, 1.45);
      Vector base{.018 * (2. - n), n == 0 ? -.04 : -.08, 0};
      digit.first = hinge(l.hand, base, digit.curl, n == 0 ? z : x * sign);
      digit.last = r.attach(digit.first, {Rigid{y * (-.036)}, {}, {{digit.curl, x * sign, poly({.78, 0})}}});
    }
    return l;
  };
  h.left = side(-1);
  h.right = side(1);
  h.nod = range(-.88, .88);
  h.turn_head = range(-1.35, 1.35);
  h.lean = range(-.62, .62);
  // Split pitch before turning the head. The two rotations sum to the requested pitch.
  h.neck = r.attach(h.spine, {h.lower_socket(), {}, {{h.nod, z, poly({bend.lower_share, 0})}}});
  h.head = r.attach(
      h.neck, {h.upper_socket(), {}, {{h.nod, z, poly({1 - bend.lower_share, 0})}, {h.turn_head, y}, {h.lean, x}}});
  return h;
}
} // namespace ib::rig
