// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.trousers;

namespace {
using namespace ib;
using namespace ib::sew;
void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Tailoring check failed at {}", at.line()));
}
void angle_gradient() {
  Fold edge{{0, 1, 2, 3}, 1, false};
  Points x{{.1, .2, .3}, {1., .4, .28}, {.12, .84, .05}, {.33, -.57, .82}};
  auto a = dihedral(x, edge);
  for (unsigned i = 0; i < 4; i++)
    for (auto dir : {Vector{1, 0, 0}, Vector{0, 1, 0}, Vector{0, 0, 1}}) {
      auto l = x, r = x;
      l[i] = l[i] - dir * 1.e-6;
      r[i] = r[i] + dir * 1.e-6;
      auto fd = (dihedral(r, edge).radians - dihedral(l, edge).radians) / 2.e-6;
      check(std::abs(fd - dot(dir, a.gradient[i])) < 1.e-7);
      auto energy_coord = [&](const Points& x) {
        auto [theta, g] = dihedral(x, edge);
        return bend_constraint(theta, .065, g);
      };
      auto gradient = a.gradient;
      bend_constraint(a.radians, .065, gradient);
      double nonlinear = (energy_coord(r) - energy_coord(l)) / 2.e-6;
      check(std::abs(nonlinear - dot(dir, gradient[i])) < 1.e-7);
    }
}
void fold_projection() {
  Fold edge{{0, 1, 2, 3}, 1, false};
  std::vector<double> inv{1, 1, 1, 1};
  // Exercise both orientations and check free internal projection preserves the centroid.
  for (auto sign : {-1., 1.}) {
    Points x{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, .95, .1 * sign}};
    auto sum = [](const Points& p) { return p[0] + p[1] + p[2] + p[3]; };
    auto center = sum(x);
    auto previous = std::abs(dihedral(x, edge).radians);
    check(previous > fold_limit);
    for (int pass = 0; pass < 12; pass++) {
      limit_fold(x, inv, edge, .45);
      auto now = std::abs(dihedral(x, edge).radians);
      check(now <= previous + 1.e-12);
      previous = now;
    }
    check(previous < fold_limit && norm(sum(x) - center) < 1.e-12);
    Points flat{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, -1, .1 * sign}};
    auto before = flat;
    limit_fold(flat, inv, edge, .45);
    check(flat == before);
  }
}
void coupled_contact() {
  // Project a heavily folded pair of triangles next to a moving contact patch.
  Points p{{0, 0, 0}, {.04, 0, 0}, {0, .04, 0}, {0, .038, .01249}};
  Assembly a{p,
             {element({0, 1, 2}, {UV{0, 0}, UV{.04, 0}, UV{0, .04}}, 0),
              element({1, 0, 3}, {UV{.04, 0}, UV{0, 0}, UV{0, -.04}}, 0)}};
  a.finish(.32);
  Drive d;
  d.skin = {{{-.1, -.1, -.001}, {.2, -.1, -.001}, {-.1, .2, -.001}}, {{0, 1, 2}}, {0}};
  auto prev = d;
  for (auto& q : prev.skin.x)
    q.x -= .001;
  Textile m;
  m.coupled = true;
  m.refinement = 48;
  cloth::State initial{p, Points(4)};
  auto simulate = [&]() { return step(a, m, initial, prev, d, 1. / 132); };
  auto out = simulate();
  check(out.x == simulate().x);
  // Initially inside the contact margin and above the angular target.
  // The closest point changes corners during the first projection.
  check(min_gap(out.x, a, d, .01) > 0);
  check(std::abs(dihedral(out.x, a.folds[0]).radians) < std::abs(dihedral(p, a.folds[0]).radians));
  auto next = step(a, m, out, d, d, 1. / 132);
  check(min_gap(next.x, a, d, .01) > m.skin - 1.e-5);
  check(std::abs(dihedral(next.x, a.folds[0]).radians) < fold_limit);
  check(out.body_contacts > 0 && out.x != initial.x);
  m.friction = 0;
  check(simulate().x != out.x);
}
void paper() {
  auto t = element({0, 1, 2}, {UV{1, .5}, UV{3, 2}, UV{2, 4}}, 0);
  Points x{{0, 1, .5}, {0, 3, 2}, {0, 2, 4}};
  check(norm(interpolate(x, t.face, t.u) - Vector{0, 1, 0}) < 1.e-10);
  check(norm(interpolate(x, t.face, t.v) - Vector{0, 0, 1}) < 1.e-10);
  Assembly a{x, {t}};
  a.finish(.4);
  check(std::abs(3 / a.surface.inverse_mass[0] - .4 * t.area) < 1.e-10);
  auto state = cloth::State{x, Points(3)};
  auto s = step(a, Textile{}, state, {}, {}, .01);
  for (int i = 0; i < 3; i++)
    check(norm(s.x[i] - x[i] - Vector{0, 0, -.000981}) < 1.e-10);
  a.elements.push_back(element({1, 0, 3}, {UV{.25, .25}, UV{0, 0}, UV{0, 1}}, 1));
  a.fitting.push_back({0, 0, 2});
  bool rejected = false;
  try {
    a.finish(.4);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  check(rejected);
}
void body() {
  Points x{{-.2, -.2, 0}, {.2, -.2, 0}, {0, .2, 0}};
  Assembly a{x, {element({0, 1, 2}, {UV{-.2, -.2}, UV{.2, -.2}, UV{0, .2}}, 0)}};
  a.finish(.4);
  Drive d{{Ball{{0, 0, -.04}, .05}}, {}};
  check(std::abs(min_gap(x, a, d, .03) + .01) < 1.e-10);
  auto old = x;
  check(separate(x, old, a.surface.inverse_mass, {{0, 1, 2}, 0}, d, d, Textile{}));
  check(min_gap(x, a, d, .03) > .001);
}
void constrained_refinement() {
  // A displaced triangle must relieve its stretch while sliding over a sphere.
  Points x{{-.12, -.1, 0}, {.12, -.1, 0}, {0, .15, 0}};
  Assembly a{x, {element({0, 1, 2}, {UV{-.1, -.1}, UV{.1, -.1}, UV{0, .1}}, 0)}};
  a.finish(.32);
  Drive d{{Ball{{0, 0, -.045}, .05}}, {}};
  Textile m;
  m.passes = 1;
  cloth::State old{x, Points(3)};
  auto before = step(a, m, old, d, d, 1. / 132);
  m.refinement = 16;
  auto after = step(a, m, old, d, d, 1. / 132);
  check(min_gap(after.x, a, d, .01) > .0019);
  auto strain = [&](const cloth::State& state) {
    auto& t = a.elements.front();
    return std::max(norm(interpolate(state.x, t.face, t.u)), norm(interpolate(state.x, t.face, t.v)));
  };
  check(strain(after) <= strain(before) + 1.e-8 && strain(after) < 1.036);
  check(step(a, m, old, d, d, 1. / 132).x == after.x);
}
void skin_contact() {
  // Move a small patch underneath the interior of a larger cloth face.
  // None of the cloth vertices is directly over the obstacle.
  Points x{{-.2, -.2, 0}, {.2, -.2, 0}, {0, .2, 0}};
  Assembly a{x, {element({0, 1, 2}, {UV{-.2, -.2}, UV{.2, -.2}, UV{0, .2}}, 0)}};
  a.finish(.32);
  Drive d;
  d.skin = {{{-.01, -.01, -.001}, {.01, -.01, -.001}, {0, .01, -.001}}, {{0, 1, 2}}, {0}};
  auto prev = d;
  for (auto& p : prev.skin.x)
    p.x -= .002;
  check(std::abs(min_gap(x, a, d, .01) - .001) < 1.e-10);
  auto contacts = SkinIndex(d.skin).contacts(a, x, x, prev.skin, .003);
  check(contacts.size() == 1);
  auto moved = x;
  check(contacts[0].solve(moved, x, a.surface.inverse_mass, Textile{}));
  check(moved[2].x > 0 && moved[2].z > 0);
  auto loose = x;
  Textile m;
  m.friction = 0;
  check(contacts[0].solve(loose, x, a.surface.inverse_mass, m));
  check(std::abs(loose[2].x) < 1.e-12 && loose[2].z > 0);
  auto next = step(a, m, cloth::State{x, Points(3)}, prev, d, 1. / 132);
  check(min_gap(next.x, a, d, .01) > .0019);
  std::istringstream shoe("4 4 0 0 0 1 0 0 0 1 0 0 0 1 0 2 1 0 1 3 1 2 3 2 0 3");
  check(ib::trousers::read_shoe(shoe).faces.size() == 4);
  bool rejected = false;
  try {
    std::istringstream bad("4 4 0 0 0 1 0 0 0 1 0 0 0 1 0 2 1 0 1 3 1 2 3 1 2 3");
    ib::trousers::read_shoe(bad);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  check(rejected);
}
void grading() {
  using namespace ib::trousers;
  auto pattern = [](std::string options) {
    std::istringstream input("0.33 2600 3500 140 0.00018 0.00165 0.13 0.15 5 26 "
                             "0.132 0.093 0.137 60 0.028 " +
                             options +
                             " 0 0.193 0.000 0.007 -0.075 "
                             "5 0.293 -0.024 0.003 -0.036 "
                             "9 0.318 -0.030 0 0 "
                             "22 0.234 0.000 0 0 "
                             "35 0.167 0.040 0 0");
    return sew_panels(read(input), Pose{});
  };
  auto base = pattern("");
  auto wool = pattern("coupled 192 0.70 grain 1.65 1.5 .065 skin");
  auto& m = wool.design.material;
  check(m.warp_bend == 1.65 && m.seam_bend == 1.5 && m.hardening == .065);
  check(pattern("skin").cloth.fitting == wool.cloth.fitting);
  for (auto& f : base.cloth.folds) {
    check(f.warp_share >= 0 && f.warp_share <= 1);
    check(bend_scale(base.design.material, f) == (f.seam ? 2 : 1));
  }
  // The actual cut is tapered. Test exact axes with two rectangular swatches.
  for (bool rotated : {false, true}) {
    UV u = rotated ? UV{0, 1} : UV{1, 0}, v = rotated ? UV{-1, 0} : UV{0, 1};
    Assembly patch{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, -1, 0}},
                   {element({0, 1, 2}, {UV{}, u, v}, 0), element({1, 0, 3}, {u, UV{}, UV{-v.x, -v.y}}, 0)}};
    patch.finish(.33);
    check(patch.folds.size() == 1);
    check(bend_scale(m, patch.folds.front()) == (rotated ? 1 : 1.65));
    patch.folds.front().seam = true;
    check(bend_scale(m, patch.folds.front()) == (rotated ? 1 : 1.65) * 1.5);
  }
  for (auto invalid : {"grain 0 1 0", "grain 1 -2 0", "grain 1 2 -.1", "grain x"}) {
    bool rejected = false;
    try {
      pattern(invalid);
    } catch (const std::invalid_argument&) {
      rejected = true;
    }
    check(rejected);
  }
  auto joint = pattern("coupled 192 0.60 skin");
  check(joint.design.material.coupled && joint.design.material.refinement == 192);
  check(joint.design.material.minimum_ratio == .6 && !base.design.material.coupled);
  check(joint.design.cut.anatomical);
  // The pattern is wide enough for the inner seams to touch at the
  // centre plane. One shared crotch vertex must not fuse the legs below.
  auto roomy = joint.design;
  for (int j = crotch; j <= crotch + 3; ++j)
    roomy.cut.layout[j].width = .347;
  auto wide = sew_panels(roomy, Pose{});
  auto& cloth_mesh = wide.cloth;
  check(cloth::crossings(cloth_mesh.surface, {cloth_mesh.fitting, Points(cloth_mesh.fitting.size())}) == 0);
  auto actor = pattern("fit .038 .040 .018 refine 48 skin");
  auto body = drive(actor, actor.start);
  check(body.body.empty() && !body.skin.faces.empty() && body.skin.region.size() == body.skin.faces.size());
  check(min_gap(actor.cloth.fitting, actor.cloth, body, .005) > .001);
  auto stance = actor.start;
  stance.legs[0].knee.y += .045;
  auto shifted = drive(actor, stance);
  check(shifted.skin.faces == body.skin.faces && shifted.skin.x != body.skin.x);
  // At deep flexion compressed rings keep curved sides and the same
  // clearance. The cut and unconstrained fitting points stay identical.
  auto rounded = pattern("fit .038 .040 .018 refine 48 skin rounded");
  check(rounded.design.cut.rounded && !actor.design.cut.rounded);
  check(rounded.cloth.fitting == actor.cloth.fitting);
  auto deep = actor.start;
  for (auto& leg : deep.legs) {
    leg.knee = leg.hip + Vector{0, .41, .12};
    leg.ankle = leg.knee + Vector{0, -.35, -.22};
  }
  auto flat = drive(actor, deep).skin;
  auto curved = drive(rounded, deep).skin;
  check(curved.faces == flat.faces && curved.region == flat.region);
  bool changed = false;
  auto knee = deep.legs[0].knee;
  auto normal = axis(axis(deep.legs[0].hip - knee) - axis(deep.legs[0].ankle - knee));
  for (unsigned i = 0; i < curved.faces.size(); ++i) {
    int region = curved.region[i];
    for (auto j : curved.faces[i]) {
      auto point = curved.x[j];
      check(finite(point));
      if (region != 1 && region != 2) {
        check(point == flat.x[j]);
        continue;
      }
      changed |= norm(point - flat.x[j]) > .001;
      // The synthetic legs are mirror images about x = 0.
      check(dot(point - knee, normal) * (region == 1 ? 1 : -1) >= .009 - 1.e-10);
    }
  }
  check(changed);
  auto spread = pattern("fit .038 .040 .018 refine 48 skin rounded spread");
  check(spread.design.cut.redistribute && !rounded.design.cut.redistribute);
  check(spread.cloth.fitting == rounded.cloth.fitting);
  auto full = drive(spread, deep).skin;
  check(full.faces == curved.faces && full.region == curved.region);
  // Integrate closed triangle shells separately. The proxy sections
  // overlap at the joints and their sum would count that overlap twice.
  auto volume = [](const Skin& skin, unsigned part) {
    double sum = 0;
    for (unsigned i = 0; i < skin.faces.size(); ++i)
      if (skin.region[i] == part) {
        auto [a, b, c] = skin.faces[i];
        sum += dot(skin.x[a], cross(skin.x[b], skin.x[c]));
      }
    return std::abs(sum) / 6;
  };
  auto straight = deep;
  for (auto& leg : straight.legs) {
    leg.knee = leg.hip - Vector{0, 0, norm(leg.hip - leg.knee)};
    leg.ankle = leg.knee - Vector{0, 0, std::hypot(.35, .22)};
  }
  auto rest = drive(spread, straight).skin;
  for (unsigned part : {1u, 2u}) {
    double reference = volume(rest, part);
    check(volume(full, part) > volume(curved, part));
    check(volume(full, part) > .88 * reference && volume(full, part) < 1.05 * reference);
  }
  for (unsigned i = 0; i < full.faces.size(); ++i)
    for (auto j : full.faces[i]) {
      int region = full.region[i];
      if (region == 1 || region == 2)
        check(dot(full.x[j] - knee, normal) * (region == 1 ? 1 : -1) >= .009 - 1.e-10);
      else
        check(full.x[j] == curved.x[j]);
    }
  auto fitted = pattern("fit .038 .040 .018 refine 48");
  check(base.design.material.refinement == 0 && fitted.design.material.refinement == 48);
  check(fitted.cloth.fitting == base.cloth.fitting);
  std::set<unsigned> panels;
  for (auto& t : fitted.cloth.elements)
    panels.insert(t.panel);
  check(panels.size() == 8);
  // Alternate triangulation may redistribute mass, but must preserve
  // the paper boundary, the cloth area of every piece and the supports.
  auto lattice = pattern("fit .038 .040 .018 refine 48 lattice");
  check(lattice.design.cut.staggered && !fitted.design.cut.staggered);
  check(lattice.cloth.fitting.size() == fitted.cloth.fitting.size());
  check(lattice.cloth.elements.size() == fitted.cloth.elements.size());
  check(lattice.hems == fitted.hems && lattice.belt.size() == fitted.belt.size());
  std::array<double, 8> areas{};
  for (auto& t : fitted.cloth.elements)
    areas.at(t.panel) += t.area;
  std::vector<std::set<unsigned>> neighbors(lattice.cloth.fitting.size());
  for (auto& t : lattice.cloth.elements) {
    areas.at(t.panel) -= t.area;
    for (auto i : t.face)
      for (auto j : t.face)
        if (i != j)
          neighbors[i].insert(j);
  }
  for (auto difference : areas)
    check(std::abs(difference) < 1.e-12);
  for (auto& f : fitted.cloth.folds)
    if (f.seam)
      for (auto i : {f.id[0], f.id[1]})
        check(fitted.cloth.fitting[i] == lattice.cloth.fitting[i]);
  for (auto& hem : lattice.hems)
    for (auto i : hem)
      check(fitted.cloth.fitting[i] == lattice.cloth.fitting[i]);
  for (auto& b : fitted.belt)
    check(fitted.cloth.fitting[b.id] == lattice.cloth.fitting[b.id]);
  // The first panel is enumerated row by row before the seams are shared.
  for (int j = 1; j < rows; ++j)
    for (int i = 1; i < base_columns; ++i)
      check(neighbors[j * (base_columns + 1) + i].size() == 6);
  // A shaped rear seam shortens only the back. Its removed area is
  // twice the integral of a sampled parabola along each knee chord.
  auto bent = pattern("fit .038 .040 .018 knee .03 refine 48 lattice");
  check(bent.cloth.fitting == lattice.cloth.fitting);
  double removed = 0;
  unsigned back_seams = 0;
  for (auto& f : bent.cloth.folds)
    back_seams += f.seam;
  for (auto& f : lattice.cloth.folds)
    back_seams -= f.seam;
  check(back_seams == 2 * base_columns);
  for (unsigned i = 0; i < lattice.cloth.elements.size(); i++) {
    auto& t = lattice.cloth.elements[i];
    auto& other = bent.cloth.elements[i];
    check(t.face == other.face);
    if (t.panel != 0 && t.panel != 2)
      check(t.area == other.area);
    removed += t.area - other.area;
  }
  double chord = bent.design.cut.layout[21].width;
  check(std::abs(removed - 4 * chord * .03 * (2. / 3) * (1. - 1. / (base_columns * base_columns))) < 1.e-10);
  // At both knee notches, take in 12 mm from each half of the paper.
  // The cut must leave the centre of each panel and the dressing pose alone.
  auto dart = pattern("fit .038 .040 .018 knee .03 dart .012 refine 48 lattice");
  check(dart.cloth.fitting == bent.cloth.fitting);
  unsigned checked = 0;
  for (unsigned i = 0; i < dart.cloth.elements.size(); ++i) {
    auto& a = bent.cloth.elements[i];
    auto& b = dart.cloth.elements[i];
    check(a.face == b.face && a.panel == b.panel);
    auto row = i / (2 * base_columns) % rows;
    for (unsigned j = 0; j < 3; ++j) {
      auto id = b.face[j];
      check(b.paper[j].x == a.paper[j].x);
      double delta = b.paper[j].y - a.paper[j].y;
      if (row < 15 || row >= 27)
        check(delta == 0);
      if (id / (base_columns + 1) != 21)
        continue;
      auto col = id % (base_columns + 1);
      double u = 2. * col / base_columns - 1;
      check(std::abs(delta - (row == 20 ? -.012 : .012) * u * u) < 1.e-10);
      ++checked;
    }
  }
  check(checked >= 2 * (base_columns + 1));
  check(pattern("dart .012 mesh 12").cloth.elements.size() == 4 * 35 * 24);
  auto drive0 = drive(fitted, fitted.start);
  auto fine = pattern("fit .038 .040 .018 refine 48 mesh 12");
  auto tension = [](const Drive& d) {
    double sum = 0;
    for (auto b : d.supports)
      sum += b.stiffness;
    return sum;
  };
  check(fine.hems[0].size() == 24 && fine.hems[1].size() == 24);
  check(std::abs(tension(drive0) - tension(drive(fine, fine.start))) < 1.e-9);
  std::set<unsigned> unique;
  for (auto& hem : fitted.hems) {
    check(hem.size() == 2 * base_columns);
    for (auto i : hem) {
      check(unique.insert(i).second);
      check(std::ranges::none_of(drive0.supports, [i](Anchor b) { return b.id == i; }));
    }
  }
  for (unsigned i = 0; i < fitted.cloth.elements.size(); ++i) {
    auto& t = fitted.cloth.elements[i];
    for (int k = 0; k < 3; ++k)
      if (unique.contains(t.face[k]))
        check(std::abs(t.paper[k].y - base.cloth.elements[i].paper[k].y - .078) < 1.e-10);
  }
  for (auto str :
       {"fit -.02 0 0", "fit 0 0 .1", "mesh 0", "mesh 33", "latticeX", "knee -.001", "knee .051", "dart -.01",
        "dart .031", "dart x", "skin roundedX", "skin rounded spreadX", "refine -1", "fit 0 .02 0 refine -2"}) {
    bool caught = false;
    try {
      pattern(str);
    } catch (const std::invalid_argument&) {
      caught = true;
    }
    check(caught);
  }
}
void assembled() {
  using namespace ib::trousers;
  std::istringstream input("0.33 2600 3500 140 0.00018 0.00165 0.13 0.15 5 26 "
                           "0.132 0.093 0.137 60 0.028 "
                           "0 0.179 0.000 0.007 -0.075 "
                           "9 0.318 -0.030 0 0 "
                           "22 0.234 0.000 0 0 "
                           "35 0.167 0.040 0 0");
  auto suit = sew_panels(read(input), Pose{});
  auto& a = suit.cloth;
  std::map<std::pair<unsigned, unsigned>, int> uses;
  std::set<unsigned> pieces;
  for (auto& t : a.elements) {
    pieces.insert(t.panel);
    for (int i = 0; i < 3; i++)
      ++uses[std::minmax(t.face[i], t.face[(i + 1) % 3])];
  }
  check(pieces.size() == 6);
  // One connected surface with three boundary circles has Euler number -1.
  check(a.fitting.size() + a.elements.size() + 1 == uses.size());
  std::map<unsigned, std::vector<unsigned>> rim;
  for (auto [e, count] : uses)
    if (count == 1) {
      rim[e.first].push_back(e.second);
      rim[e.second].push_back(e.first);
    }
  std::set<unsigned> visited;
  unsigned loops = 0;
  for (auto& [seed, neighbors] : rim)
    if (!visited.contains(seed)) {
      ++loops;
      auto i = seed, prev = seed;
      do {
        auto& adj = rim.at(i);
        check(adj.size() == 2 && visited.insert(i).second);
        auto next = adj[0] == prev ? adj[1] : adj[0];
        prev = i;
        i = next;
      } while (i != seed);
    }
  check(loops == 3);
  check(std::ranges::all_of(a.surface.inverse_mass, [](double w) { return w > 0; }));
  auto n = transport({1, 0, 0}, {1, 0, 0}, {0, 1, 0});
  check(norm(n - Vector{0, 1, 0}) < 1.e-10);
}
} // namespace
int main() {
  assembled();
  grading();
  skin_contact();
  constrained_refinement();
  angle_gradient();
  fold_projection();
  coupled_contact();
  paper();
  body();
  std::println("Grading, free hems, yoke, dihedral finite differences, paper metric, free fall, seam rejection and "
               "interior contact OK");
}
