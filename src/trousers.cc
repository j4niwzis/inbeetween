// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.trousers;
import std;
export import inbetween.tailoring;
export import inbetween.simulation;

export namespace ib::trousers {
using namespace ib::sew;
inline Vector axis(Vector v) {
  if (!finite(v) || norm(v) < 1.e-7)
    throw std::invalid_argument("Invalid joint axes");
  return v * (1 / norm(v));
}
struct Leg {
  Vector hip, knee, ankle, forward;
};
struct Pose {
  std::array<Leg, 2> legs;
  Vector up;
};
inline Pose between(Pose a, Pose b, double t) {
  auto mix = [t](Vector p, Vector q) { return p + (q - p) * t; };
  for (int i = 0; i < 2; ++i) {
    auto& p = a.legs[i];
    auto& q = b.legs[i];
    p = {mix(p.hip, q.hip), mix(p.knee, q.knee), mix(p.ankle, q.ankle), axis(mix(p.forward, q.forward))};
  }
  a.up = axis(mix(a.up, b.up));
  return a;
}
inline Pose standing(Pose pose) {
  auto origin = (pose.legs[0].hip + pose.legs[1].hip) * .5;
  pose.up = {0, 0, 1};
  for (int i = 0; i < 2; i++) {
    auto side = 2 * i - 1;
    auto h = origin + Vector{side * .090, 0, 0};
    pose.legs[i] = {h, h + Vector{side * .045, 0, -.428}, h + Vector{side * .05, 0, -.84}, {0, 1, 0}};
  }
  return pose;
}
struct Line {
  double width, offset, front, back;
};
inline constexpr int rows = 35, crotch = 9, base_columns = 8;
struct Block {
  double waist_x, waist_y, rise, elastic, knee_ease;
  std::array<Line, rows + 1> layout;
  int divisions = base_columns;
  double thigh_length = 0, shin_length = 0, seat_ease = 0;
};
struct Design {
  Textile material;
  Block cut;
};
inline Design read(std::istream& s) {
  Design design{};
  auto& m = design.material;
  auto& c = design.cut;
  s >> m.density >> m.crosswise >> m.lengthwise >> m.shear >> m.bending >> m.skin >> m.friction >> m.self_friction >>
      m.damping >> m.passes;
  s >> c.waist_x >> c.waist_y >> c.rise >> c.elastic >> c.knee_ease;
  if (!s || !(c.waist_x > 0 && c.waist_y > 0 && c.rise > 0 && c.elastic > 0 && c.knee_ease >= 0 && c.knee_ease <= .05))
    throw std::invalid_argument("Invalid waist");
  m.validate();
  int last = -1, k;
  Line p;
  if ((s >> std::ws).peek() == 'f') {
    std::string option;
    if (!(s >> option >> c.thigh_length >> c.shin_length >> c.seat_ease) || option != "fit" || c.thigh_length < 0 ||
        c.thigh_length > .09 || c.shin_length < 0 || c.shin_length > .12 || c.seat_ease < 0 || c.seat_ease > .04)
      throw std::invalid_argument("Invalid fit allowance");
  }
  if ((s >> std::ws).peek() == 'r') {
    std::string option;
    if (!(s >> option >> m.refinement) || option != "refine")
      throw std::invalid_argument("Invalid refinement");
    m.validate();
  }
  if ((s >> std::ws).peek() == 'm') {
    std::string option;
    if (!(s >> option >> c.divisions) || option != "mesh" || c.divisions < 6 || c.divisions > 32)
      throw std::invalid_argument("Invalid panel resolution");
  }
  while (s >> k) {
    if (k <= last || k > rows || (last < 0 && k != 0) || !(s >> p.width >> p.offset >> p.front >> p.back) ||
        p.width <= 0)
      throw std::invalid_argument("Invalid paper outline");
    c.layout[k] = p;
    if (last >= 0) {
      auto q = c.layout[last];
      for (int j = last + 1; j < k; j++) {
        double t = double(j - last) / (k - last);
        c.layout[j] = {std::lerp(q.width, p.width, t), std::lerp(q.offset, p.offset, t), std::lerp(q.front, p.front, t),
                       std::lerp(q.back, p.back, t)};
      }
    }
    last = k;
  }
  if (last != rows || !s.eof())
    throw std::invalid_argument("Incomplete outline");
  return design;
}
struct Belt {
  unsigned id;
  double x, y;
};
struct Suit {
  Assembly cloth;
  std::vector<Belt> belt;
  Design design;
  Pose start;
  std::array<std::vector<unsigned>, 2> hems;
};
inline Suit sew_panels(Design design, Pose first) {
  auto rest = standing(first);
  auto center = (rest.legs[0].hip + rest.legs[1].hip) * .5;
  Suit suit{{}, {}, design, rest, {}};
  auto& a = suit.cloth;
  auto& c = design.cut;
  int columns = c.divisions;
  constexpr int knee = 21, seat = 5;
  // Match identical notches. Each piece keeps its own paper coordinates.
  // Cut edges only share a spatial degree of freedom after sewing.
  std::map<std::array<int, 4>, unsigned> seams;
  for (int side : {-1, 1})
    for (int front : {-1, 1}) {
      unsigned panel = (side + 1) + (front + 1) / 2;
      std::vector ids(rows + 1, std::vector<unsigned>(columns + 1));
      std::vector paper(rows + 1, std::vector<UV>(columns + 1));
      for (int j = 0; j <= rows; j++)
        for (int i = 0; i <= columns; i++) {
          double t = double(i) / columns;
          auto line = c.layout[j];
          double drop = .028 * std::min(j, 9) + .0268 * std::max(0, j - 9);
          // Grade the paper on both sides of the knee. Dressing starts with
          // the hems clear of the feet, so surplus length gathers under gravity.
          double length = drop + c.thigh_length * std::clamp(double(j - crotch) / (knee - crotch), 0., 1.) +
                          c.shin_length * std::max(0., double(j - knee) / (rows - knee));
          paper[j][i] = {line.offset + line.width * t, length + t * (front > 0 ? line.front : line.back)};
          // Side seam, inseam, and the mirrored center front/back curves meet
          // at a single saddle vertex. Waist and hems remain boundaries.
          int half = (i == columns && j <= crotch) ? 0 : side;
          int face = (i == 0 || (i == columns && j >= crotch)) ? 0 : front;
          auto [it, inserted] = seams.try_emplace(std::array{half, face, j, i}, a.fitting.size());
          ids[j][i] = it->second;
          if (!inserted)
            continue;
          if (j == rows)
            suit.hems[side > 0].push_back(it->second);
          double theta = std::numbers::pi * t;
          auto waist =
              Vector{side * c.waist_x * std::cos(theta * .5), front * c.waist_y * std::sin(theta * .5), c.rise};
          if (!j)
            suit.belt.push_back({it->second, waist.x, waist.y});
          double u = std::clamp((j - 4.) / (crotch - 4), 0., 1.);
          double leg_x = std::min(.14, .11 + .002 * (j - crotch));
          double radius = std::min(leg_x, line.width / std::numbers::pi + .004);
          double w = std::min(1., j / 4.);
          Vector top{side * std::lerp(c.waist_x, .182, w) * std::cos(theta * .5),
                     front * std::lerp(c.waist_y, .112, w) * std::sin(theta * .5), c.rise - drop};
          Vector leg{side * (leg_x + std::lerp(radius, leg_x, std::clamp((12. - j) / 3, 0., 1.)) * std::cos(theta)),
                     front * radius * std::sin(theta), c.rise - drop * .938};
          a.fitting.push_back(center + top * (1 - u) + leg * u);
        }
      for (int j = 0; j < rows; j++)
        for (int i = 0; i < columns; i++) {
          auto tri = [&](int p, int q, int r) {
            if (side * front < 0)
              std::swap(q, r);
            auto id = [&](int k) { return ids[j + k / 2][i + k % 2]; };
            // Curved cuts have matching arc lengths where the two front
            // pieces meet. Add ease over the kneecap without increasing
            // the side or inseam length. Keep one shared row after sewing.
            bool yoke = front < 0 && c.seat_ease > 0;
            bool shaped = front > 0 && c.knee_ease > 0;
            auto uv = [&](int k) {
              int row = j + k / 2, col = i + k % 2;
              auto flat = paper[row][col];
              if (shaped) {
                double t = double(col) / columns;
                double reach = std::max(0., 1 - std::abs(row - knee) / 9.);
                flat.y += (j < knee ? 1. : -1.) * reach * c.knee_ease * 4 * t * (1 - t);
              }
              if (yoke) {
                double t = double(col) / columns;
                double reach = std::max(0., 1 - std::abs(row - seat) / double(seat));
                // Mirror across the sloping seam chord so corresponding
                // segments are isometric, including the center back rise.
                auto line = c.layout[seat];
                double h =
                    (j < seat ? 1. : -1.) * reach * c.seat_ease * 4 * t * (1 - t) / std::hypot(line.width, line.back);
                flat.x -= h * line.back;
                flat.y += h * line.width;
              }
              return flat;
            };
            auto piece = shaped && j >= knee ? 4u + (side > 0) : panel;
            if (yoke && j < seat)
              piece = 6u + (side > 0);
            a.elements.push_back(element({id(p), id(q), id(r)}, {uv(p), uv(q), uv(r)}, piece));
          };
          if ((j + i) % 2) {
            tri(0, 1, 2);
            tri(1, 3, 2);
          } else {
            tri(0, 1, 3);
            tri(0, 3, 2);
          }
        }
    }
  a.finish(design.material.density);
  return suit;
}
inline Drive drive(const Suit& suit, Pose pose) {
  Drive d;
  auto h = (pose.legs[0].hip + pose.legs[1].hip) * .5;
  // Belt follows the pelvis. The supplied upper-body direction includes spinal flexion.
  auto pelvis = axis(pose.up * .32 + Vector{0, 0, .68});
  auto y = axis(cross(pelvis, pose.legs[1].hip - pose.legs[0].hip)), x = axis(cross(y, pelvis));
  auto& c = suit.design.cut;
  // Keep the integrated stiffness of the waistband independent of resolution.
  for (auto b : suit.belt)
    d.supports.push_back({b.id, h + x * b.x + y * b.y + pelvis * c.rise, c.elastic * base_columns / c.divisions});
  auto add = [&](Vector p, double r, Vector tangent) { d.body.push_back({p, r, axis(tangent)}); };
  // Separate garment fit from collision dimensions. No fabric vertex is kinematic.
  for (int i = -2; i <= 2; ++i) {
    add(h + x * (i * .033) + pelvis * .015, .091 - .004 * std::abs(i), pelvis);
    add(h + x * (i * .024) + pelvis * .107, .079 - .004 * std::abs(i), pelvis);
  }
  for (auto& [hip, knee, ankle, forward] : pose.legs) {
    auto upper = hip - knee, lower = ankle - knee;
    auto plane = axis(axis(upper) - axis(lower));
    add(knee, .049, plane);
    // Compress the facing surfaces symmetrically about the bisector.
    // The opposite pole of a compressed section stays in place.
    for (int i = 1; i <= 15; i++) {
      double t = i / 15.;
      auto part = [&](Vector bone, Vector n, double r) {
        auto p = bone * t;
        double compression = std::max(0., r + .011 - dot(p, n));
        add(knee + p + n * (compression * .5), r - compression * .5, bone);
      };
      part(upper, plane, std::lerp(.049, .077, t));
      part(lower, plane * (-1), t < .35 ? std::lerp(.049, .053, t / .35) : std::lerp(.053, .031, (t - .35) / .65));
    }
    auto foot_up = axis(cross(x, forward));
    for (int k = 0; k <= 4; k++)
      add(ankle + forward * (.04 * k) - foot_up * .054, .048 - .003 * k, forward);
  }
  return d;
}
enum class Channel { trousers };
struct Control {
  std::shared_ptr<const Suit> suit;
  Recording<Pose> motion;
};
inline cloth::State advance(Step step, Previous<Channel::trousers, cloth::State> prior, const Control& c) {
  auto sample = [&](SceneTime t) { return drive(*c.suit, c.motion.sample(t, Interpolate<between>{}, Outside::clamp)); };
  return sew::step(c.suit->cloth, c.suit->design.material, prior.value,
                   sample({step.time.seconds - step.seconds_per_step}), sample(step.time),
                   step.seconds_per_step.value());
}
using Track = Driver<Channel::trousers, advance>;
inline Track track(Control c, Rate hz = Rate(132)) {
  auto& suit = *c.suit;
  auto initial = c.motion.sample({}, Interpolate<between>{}, Outside::clamp);
  cloth::State s{suit.cloth.fitting, Points(suit.cloth.fitting.size())};
  auto before = drive(suit, suit.start);
  int steps = int(std::ceil(.7 * hz.hz().value()));
  for (int k = 1; k <= steps; k++) {
    double u = std::clamp((double(k) / steps - .15) / .70, 0., 1.);
    auto now = drive(suit, between(suit.start, initial, u * u * (3 - 2 * u)));
    s = sew::step(suit.cloth, suit.design.material, s, before, now, 1 / hz.hz().value());
    before = std::move(now);
  }
  return {hz, std::move(s), std::move(c)};
}
} // namespace ib::trousers
