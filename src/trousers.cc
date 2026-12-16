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
  bool anatomical = false;
  bool rounded = false;
  bool redistribute = false;
  bool staggered = false;
  double thigh_length = 0, shin_length = 0, seat_ease = 0, knee_intake = 0, side_intake = 0;
};
struct Design {
  Textile material;
  Block cut;
  std::array<Skin, 2> shoes;
};
// A closed rest mesh per foot, in ankle-local metres. Only joint frames
// drive these points. Finite coordinates and a consistently oriented
// two-manifold edge set are required for contact.
inline Skin read_shoe(std::istream& in) {
  Skin shoe;
  unsigned n, m;
  if (!(in >> n >> m) || n < 4 || m < 4 || n > 100000 || m > 200000)
    throw std::invalid_argument("Invalid footwear size");
  shoe.x.resize(n);
  for (auto& p : shoe.x)
    if (!(in >> p.x >> p.y >> p.z) || !finite(p))
      throw std::invalid_argument("Invalid footwear point");
  std::set<std::pair<unsigned, unsigned>> edges;
  shoe.faces.resize(m);
  for (auto& f : shoe.faces) {
    auto& [a, b, c] = f;
    if (!(in >> a >> b >> c) || a >= n || b >= n || c >= n ||
        norm(cross(shoe.x[b] - shoe.x[a], shoe.x[c] - shoe.x[a])) < 1.e-13)
      throw std::invalid_argument("Invalid footwear face");
    for (int j = 0; j < 3; ++j)
      if (!edges.emplace(f[j], f[(j + 1) % 3]).second)
        throw std::invalid_argument("Overlapping footwear edges");
  }
  for (auto [a, b] : edges)
    if (!edges.contains({b, a}))
      throw std::invalid_argument("Open footwear mesh");
  return shoe;
}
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
  if ((s >> std::ws).peek() == 'k') {
    std::string option;
    if (!(s >> option >> c.knee_intake) || option != "knee" || !(c.knee_intake >= 0 && c.knee_intake <= .05))
      throw std::invalid_argument("Invalid back knee intake");
  }
  if ((s >> std::ws).peek() == 'd') {
    std::string option;
    if (!(s >> option >> c.side_intake) || option != "dart" || !(c.side_intake >= 0 && c.side_intake <= .03))
      throw std::invalid_argument("Invalid knee side intake");
  }
  if ((s >> std::ws).peek() == 'c') {
    std::string option;
    if (!(s >> option >> m.refinement >> m.minimum_ratio) || option != "coupled")
      throw std::invalid_argument("Invalid coupled refinement");
    m.coupled = true;
    m.validate();
  } else if ((s >> std::ws).peek() == 'r') {
    std::string option;
    if (!(s >> option >> m.refinement) || option != "refine")
      throw std::invalid_argument("Invalid refinement");
    m.validate();
  }
  if ((s >> std::ws).peek() == 'g') {
    std::string option;
    if (!(s >> option >> m.warp_bend >> m.seam_bend >> m.hardening) || option != "grain")
      throw std::invalid_argument("Invalid grain parameters");
    m.validate();
  }
  if ((s >> std::ws).peek() == 'm') {
    std::string option;
    if (!(s >> option >> c.divisions) || option != "mesh" || c.divisions < 6 || c.divisions > 32)
      throw std::invalid_argument("Invalid panel resolution");
  }
  if ((s >> std::ws).peek() == 'l') {
    std::string option;
    if (!(s >> option) || option != "lattice")
      throw std::invalid_argument("Invalid panel lattice");
    c.staggered = true;
  }
  if ((s >> std::ws).peek() == 's') {
    std::string option;
    if (!(s >> option) || option != "skin")
      throw std::invalid_argument("Invalid body selection");
    c.anatomical = true;
    if ((s >> std::ws).peek() == 'r') {
      if (!(s >> option) || option != "rounded")
        throw std::invalid_argument("Invalid knee profile");
      c.rounded = true;
      if ((s >> std::ws).peek() == 's') {
        if (!(s >> option) || option != "spread")
          throw std::invalid_argument("Invalid knee redistribution");
        c.redistribute = true;
      }
    }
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
  if (c.side_intake > 0 && (c.layout[knee].front != 0 || c.layout[knee].back != 0))
    throw std::invalid_argument("Knee darts require horizontal knee chords");
  // Stagger the interior samples so the long diagonals do not meet at
  // alternating four- and eight-valent vertices. Keep all boundary and
  // shaped seam samples exactly where the pattern maker placed them.
  auto fraction = [&](int row, int col) {
    double offset = 0;
    if (c.staggered && col > 0 && col < columns && row > 0 && row < rows && row != seat && row != knee && row != crotch)
      offset = row % 2 ? -.25 : .25;
    return (col + offset) / columns;
  };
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
          double t = fraction(j, i);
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
          double fork = c.anatomical ? 7.4 : 4.;
          double u = std::clamp((j - fork) / (crotch - fork), 0., 1.);
          double leg_x = std::min(.14, .11 + .002 * (j - crotch));
          double radius = std::min(leg_x, line.width / std::numbers::pi + .004);
          double w = std::min(1., j / 4.);
          Vector top{side * std::lerp(c.waist_x, c.anatomical ? .204 : .182, w) * std::cos(theta * .5),
                     front * std::lerp(c.waist_y, c.anatomical ? .139 : .112, w) * std::sin(theta * .5), c.rise - drop};
          Vector leg{side * (leg_x + std::lerp(radius, leg_x, std::clamp((12. - j) / 3, 0., 1.)) * std::cos(theta)),
                     front * radius * std::sin(theta), c.rise - drop * .938};
          // Wide cuts can place the two distinct inseams on the same
          // point just below the shared crotch. Start them on their own
          // sides with room for contact during the first fitting step.
          // This changes only the initial guess, never the sewn metric.
          if (j > crotch)
            leg.x = side * std::max(side * leg.x, 1.5 * design.material.skin);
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
            bool shaped = front > 0 && (c.knee_ease > 0 || c.side_intake > 0);
            bool intake = front < 0 && (c.knee_intake > 0 || c.side_intake > 0);
            auto uv = [&](int k) {
              int row = j + k / 2, col = i + k % 2;
              auto flat = paper[row][col];
              if (shaped) {
                double t = fraction(row, col);
                double reach = std::max(0., 1 - std::abs(row - knee) / 9.);
                flat.y += (j < knee ? 1. : -1.) * reach * c.knee_ease * 4 * t * (1 - t);
              }
              if (intake) {
                // Shorten the back at flexion by cutting matching concave
                // arcs. The two endpoints and the longitudinal seams stay
                // fixed. Reflect about the chord even for a sloped knee.
                auto line = c.layout[knee];
                double t = fraction(row, col);
                double reach = std::max(0., 1 - std::abs(row - knee) / 9.);
                double h =
                    (j < knee ? -1. : 1.) * reach * c.knee_intake * 4 * t * (1 - t) / std::hypot(line.width, line.back);
                flat.x -= h * line.back;
                flat.y += h * line.width;
              }
              if (c.side_intake > 0) {
                // Reflected edges shorten both longitudinal seams equally.
                // Keep the front and back centre lengths and the hem intact.
                double side_distance = 2 * fraction(row, col) - 1;
                double reach = std::max(0., 1 - std::abs(row - knee) / 6.);
                flat.y += (j < knee ? -1. : 1.) * reach * c.side_intake * side_distance * side_distance;
              }
              if (yoke) {
                double t = fraction(row, col);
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
            if (intake && j >= knee)
              piece = 8u + (side > 0);
            if (yoke && j < seat)
              piece = 6u + (side > 0);
            a.elements.push_back(element({id(p), id(q), id(r)}, {uv(p), uv(q), uv(r)}, piece));
          };
          if ((j + (c.staggered ? 0 : i)) % 2) {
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
struct Section {
  double height, width, depth, offset = 0;
};
template <class Shape>
inline void loft(Skin& s, unsigned part, int count, std::initializer_list<Section> sections, Shape shape) {
  unsigned first = s.x.size();
  for (auto row : sections)
    for (int i = 0; i < count; ++i) {
      double t = i * 2 * std::numbers::pi / count;
      s.x.push_back(shape(row, std::cos(t), std::sin(t)));
    }
  auto tri = [&](unsigned i, unsigned j, unsigned k) {
    s.faces.push_back({i, j, k});
    s.region.push_back(part);
  };
  unsigned last = s.x.size() - count;
  for (unsigned j = first; j < last; j += count)
    for (int i = 0; i < count; ++i) {
      auto a = j + i, b = j + (i + 1) % count;
      tri(a, b, a + count);
      tri(b, b + count, a + count);
    }
  for (int i = 1; i < count - 1; ++i) {
    tri(first, first + i + 1, first + i);
    tri(last, last + i, last + i + 1);
  }
}
inline void mannequin(Skin& s, const std::array<Skin, 2>& shoes, const Pose& pose, Vector h, Vector x, Vector y,
                      Vector pelvis, bool rounded = false, bool redistribute = false) {
  auto compress = [](double v) {
    constexpr double width = .011;
    if (v <= -width)
      return 0.;
    if (v >= width)
      return v;
    return (v + width) * (v + width) / (4 * width);
  };
  // Foot frames stay on the floor when the pelvis rotates.
  auto right = [](Vector f) { return axis(cross(f, Vector{0, 0, 1})); };
  auto heel_clearance = [&](Vector p) {
    for (auto& leg : pose.legs) {
      auto v = leg.forward, u = right(v), z = cross(u, v);
      auto heel = leg.ankle + z * .038 - v * .015;
      auto r = p - heel;
      auto a = dot(r, u) / .103, b = dot(r, v) / .112;
      auto weight = std::clamp(2. - 2 * (a * a + b * b), 0., 1.);
      p = p + z * (weight * compress(-dot(r, z)));
    }
    return p;
  };
  loft(s, 0, 24,
       {{-.077, .063, .041, -.015},
        {-.060, .105, .068, -.015},
        {-.031, .139, .092, -.008},
        {.005, .151, .103, -.006},
        {.045, .148, .098, -.004},
        {.085, .134, .087},
        {.121, .121, .078},
        {.17, .113, .074},
        {.215, .114, .076}},
       [&](Section r, double a, double b) {
         return heel_clearance(h + x * (a * r.width) + y * (r.offset + b * r.depth) + pelvis * r.height);
       });
  int side = 0;
  for (auto [hip, knee, ankle, forward] : pose.legs) {
    auto u = axis(hip - knee), v = axis(ankle - knee), normal = axis(u - v);

    auto radial = axis(cross(normal, x));
    auto segment = [&](Vector bone, Vector n, Section r, double a, double b) {
      auto z = axis(bone), l = axis(cross(z, x)), across = cross(l, z);
      auto p = knee + bone * r.height + across * (a * r.width) + l * (r.offset + b * r.depth);
      // The folds on either side need clearance even at full flexion.
      auto flat = p + n * compress(.009 - dot(p - knee, n));
      if (!rounded)
        return flat;
      // Project each elliptical section onto the contact normal. Compress
      // the entire section, keeping its near edge outside the cloth gap.
      auto wa = across * r.width, wb = l * r.depth;
      double da = dot(wa, n), db = dot(wb, n);
      double radius = std::hypot(da, db);
      if (radius <= .010)
        return flat;
      double center = dot(bone * r.height + l * r.offset, n);
      double shift = compress(.009 - center + radius);
      if (shift == 0)
        return p;
      // The orthogonal diameter can expand without decreasing clearance.
      double low = (a * da + b * db) / radius, lateral = (b * da - a * db) / radius;
      double squeeze = std::min(.50 * shift, .60 * radius);
      auto widened = (wb * da - wa * db) * (lateral * .20 * squeeze / (radius * radius));
      if (redistribute) {
        // Keep the joint end fitted to the patella. Moving the rest of
        // each section away from contact allows a shallower compression.
        // Recover the lost cross-sectional area in the transverse axis
        // up to a bounded increase in width.
        auto w = std::clamp(norm(bone) * r.height / .115, 0., 1.);
        auto mix = w * w * (3 - 2 * w);
        // The opposite end sits inside the pelvis or the boot.
        // Do not move those attachment rings when the knee closes.
        auto end = std::clamp((1. - r.height) / .32, 0., 1.);
        mix *= end * end * (3 - 2 * end);
        double loss = std::min(.20 * shift / radius, .18);
        double expansion = std::lerp(.20 * squeeze / radius, std::min(.15, loss / (1 - loss)), mix);
        squeeze = std::lerp(squeeze, loss * radius, mix);
        widened = (wb * da - wa * db) * (lateral * expansion / radius);
      }
      auto curved = p + n * (shift - squeeze * (1 + low)) + widened;
      double t = std::clamp((radius - .010) / .020, 0., 1.);
      return flat + (curved - flat) * (t * t * (3 - 2 * t));
    };
    loft(s, 1, 16,
         {{.0, .046, .048},
          {.08, .050, .051},
          {.16, .053, .055},
          {.25, .056, .059},
          {.35, .059, .063},
          {.47, .062, .066},
          {.58, .067, .070},
          {.69, .071, .074},
          {.80, .074, .077},
          {.91, .077, .081},
          {1, .075, .079},
          {1.06, .062, .066},
          {1.115, .039, .043},
          {1.14, .014, .016}},
         [&](Section r, double a, double b) { return heel_clearance(segment(hip - knee, normal, r, a, b)); });
    loft(s, 2, 16,
         {{0, .045, .047},
          {.09, .046, .048},
          {.18, .048, .051},
          {.27, .051, .056, .002},
          {.35, .052, .059, .003},
          {.45, .050, .055, .003},
          {.55, .046, .05, .002},
          {.64, .041, .045},
          {.73, .036, .039},
          {.82, .032, .035},
          {.91, .030, .032},
          {1, .029, .03},
          {1.05, .023, .024}},
         [&](Section r, double a, double b) { return segment(ankle - knee, normal * (-1), r, a, b); });
    // A rounded patella bridges the two independently compressed sections.
    loft(s, 3, 16,
         {{-.047, .020, .019},
          {-.033, .039, .038},
          {-.016, .048, .046},
          {.0, .051, .050},
          {.018, .049, .048},
          {.035, .039, .040},
          {.049, .021, .022}},
         [&](Section r, double a, double b) {
           return knee + normal * r.height + cross(radial, normal) * (r.width * a) + radial * (r.depth * b) -
                  radial * .003;
         });
    auto lateral = right(forward), up = cross(lateral, forward);
    auto& rest = shoes[side++];
    if (!rest.faces.empty()) {
      unsigned base = s.x.size();
      for (auto p : rest.x)
        s.x.push_back(ankle + lateral * p.x + forward * p.y + up * p.z);
      for (auto [a, b, c] : rest.faces) {
        s.faces.push_back({base + a, base + b, base + c});
        s.region.push_back(4);
      }
      continue;
    }
    // Horizontal sections fitted to the rest shoe, in metres from the ankle.
    // The top ring joins the ankle instead of including the original trouser cuff.
    auto shoe = [&](Section r, double a, double b) {
      double flare = std::clamp((-r.height - .009) / .042, 0., 1.);
      return ankle + up * r.height + forward * (r.offset + r.depth * b) +
             lateral * (a * r.width * (1. + flare * (.09 * b - .07 * std::cos(2 * std::numbers::pi * b))));
    };
    loft(s, 4, 24,
         {{-.104, .058, .137, .080},
          {-.1, .061, .142, .082},
          {-.084, .061, .143, .082},
          {-.080, .059, .140, .082},
          {-.074, .058, .14, .082},
          {-.060, .056, .138, .081},
          {-.046, .053, .130, .074},
          {-.035, .052, .119, .060},
          {-.024, .05, .093, .033},
          {-.008, .048, .067, .009},
          {.009, .046, .054, .001},
          {.025, .044, .047, -.002},
          {.031, .046, .049, -.003},
          {.038, .044, .047, -.003}},
         shoe);
  }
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
  if (c.anatomical) {
    mannequin(d.skin, suit.design.shoes, pose, h, x, y, pelvis, c.rounded, c.redistribute);
    return d;
  }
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
inline Control read_control(std::istream& l, std::istream& r, std::istream& axes, std::istream& paper,
                            std::istream* footwear, int first, int count, Rate rate) {
  if (first < 0 || count < 1 || count - 1 > std::numeric_limits<int>::max() - first)
    throw std::invalid_argument("Invalid motion range");
  std::vector<Timed<Pose>> keys;
  auto vector = [](auto& f) {
    Vector v;
    if (!(f >> v.x >> v.y >> v.z))
      throw std::runtime_error("Missing joint");
    return v;
  };
  for (int i = 0; i < count; ++i) {
    int k = first + i, a, b, c;
    if (!(l >> a) || !(r >> b) || !(axes >> c) || a != k || b != k || c != k)
      throw std::runtime_error("Missing frame");
    Pose p;
    p.up = vector(axes);
    for (int i = 0; i < 2; ++i) {
      auto& f = i ? r : l;
      p.legs[i] = {vector(f), vector(f), vector(f), vector(axes)};
    }
    keys.push_back({frame_time({i}, rate), p});
  }
  auto design = read(paper);
  if (footwear) {
    if (!design.cut.anatomical)
      throw std::invalid_argument("Footwear requires a skin pattern");
    for (auto& shoe : design.shoes)
      shoe = read_shoe(*footwear);
  }
  return {std::make_shared<Suit>(sew_panels(std::move(design), keys[0].value)), Recording<Pose>(std::move(keys))};
}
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
    // Relax the initial sewing mismatch without carrying fitting
    // displacements into the next prediction as inertial motion.
    if (suit.design.material.coupled && u == 0)
      std::ranges::fill(s.velocity, Vector{});
    before = std::move(now);
  }
  return {hz, std::move(s), std::move(c)};
}
} // namespace ib::trousers
