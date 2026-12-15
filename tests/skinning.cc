// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.skinning;

namespace {
using namespace ib;
using namespace ib::rig;
using namespace ib::skinning;
using Points = geo::Positions<geo::Body>;
using Weights = std::vector<std::vector<Influence>>;
void close(Vector a, Vector b, std::source_location at = std::source_location::current()) {
  if (!(norm(a - b) < 1.e-10))
    throw std::runtime_error(std::format("Skinning mismatch at {}", at.line()));
}
void rejects(auto f) {
  try {
    f();
  } catch (const std::invalid_argument&) {
    return;
  }
  throw std::runtime_error("Expected invalid skin");
}
} // namespace
int main() {
  Points p(2), out(2);
  p.set({0}, {x});
  p.set({1}, {y});
  Frames bind{{Rigid{}, Rigid{}}};
  Weights w{{{{0}, 3}, {{1}, 3}}, {{{1}, .2}}};
  Binding<geo::Body> skin(p, bind, w);
  auto pose = bind;
  pose.world[0] = turn(z, {std::numbers::pi / 2});
  pose.world[1] = turn(z, {std::numbers::pi});
  skin.deform(pose, out, Method::linear);
  close(out[{0}].xyz, (y - x) * .5);
  skin.deform(pose, out);
  close(out[{0}].xyz, (y - x) * std::sqrt(.5));
  close(out[{1}].xyz, y * -1);
  // Exercise all largest-component branches, both sides of pi and a moving pivot.
  for (auto a : {x, y, z, Vector{2. / 3, 1. / 3, 2. / 3}}) {
    Rigid source = turn(y, {.7});
    source.origin = {1, 2, -3};
    auto base = Frames{{source, source}};
    Binding<geo::Body> bound(p, base, w);
    for (int j = -80; j <= 80; ++j) {
      auto r = turn(a, {std::numbers::pi * j / 60});
      r.origin = {.1, .2, .3};
      bound.deform({{r * source, r * source}}, out);
      close(out[{0}].xyz, r.apply(x));
      close(out[{1}].xyz, r.apply(y));
    }
  }
  pose.world[0] = turn(x, {3.13});
  pose.world[1] = turn(x, {-3.13});
  pose.world[0].origin = pose.world[1].origin = {1, 2, 3};
  p.set({0}, {y});
  Binding<geo::Body> half(p, bind, w);
  half.deform(pose, out);
  close(out[{0}].xyz, Vector{1, 1, 3});
  rejects([&] {
    Points short_out(1);
    skin.deform(bind, short_out);
  });
  rejects([&] { skin.deform(Frames{}, out); });
  rejects([&] { Binding<geo::Body> bad(p, bind, Weights{}); });
  for (auto invalid :
       std::vector<Influence>{{{0}, 0}, {{0}, -1}, {{2}, 1}, {{1}, std::numeric_limits<double>::quiet_NaN()}}) {
    w[1] = {invalid};
    rejects([&] { Binding<geo::Body> bad(p, bind, w); });
  }
}
