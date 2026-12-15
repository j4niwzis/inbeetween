// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.atlas;

namespace {
using namespace ib::atlas;
namespace geo = ib::geo;
void check(bool valid, std::source_location at = std::source_location::current()) {
  if (!valid)
    throw std::runtime_error(std::format("Atlas check failed at line {}", at.line()));
}
void rejects(auto operation) {
  try {
    operation();
  } catch (const std::invalid_argument&) {
    return;
  }
  throw std::runtime_error("Expected atlas rejection");
}
void close(Vector a, Vector b) {
  check(geo::norm(a - b) < 1.e-11);
}
constexpr Part thigh{Bone::femur, Side::right}, shin{Bone::tibia, Side::right};

void registration() {
  // Synthetic, asymmetric millimetre landmarks. Calibrate units independently of pose.
  geo::Frame units{{}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, .001};
  geo::Frame reference{{.07, -.2, .43}, {0, .6, .8}, {-1, 0, 0}, {0, -.8, .6}, 1};
  Correspondence data{thigh, thigh, {}};
  for (Vector v : std::array<Vector, 4>{{{1, 8, 2}, {16, 7, 9}, {12, 31, -7}, {0, -2, -56}}}) {
    auto point = units.world({v}).xyz;
    data.landmarks.push_back({{data.landmarks.size()}, point, reference.world({point}).xyz});
  }
  for (Part part : std::array<Part, 5>{
           {{Bone::pelvis, Side::midline}, thigh, shin, {Bone::patella, Side::left}, {Bone::foot, Side::right}}}) {
    data.source = data.target = part;
    auto r = align(data);
    check(r.part == part && !r.transform.reflected() && r.fit.maximum < 1.e-12 && r.second_to_first > 0);
    geo::Geometry<geo::Body, geo::Local> surface;
    surface.positions = geo::Positions<geo::Body, geo::Local>(3);
    for (unsigned i = 0; i < 3; i++) {
      surface.ids.append({11 + i});
      surface.normals.append({0, 0, 1});
    }
    surface.triangles.append({{7}, {{{0}, {1}, {2}}}});
    surface.positions.set({1}, {{.25, .08, -.13}});
    surface.positions.set({2}, {{.21, .12, -.13}});
    surface.positions.set({0}, {{.21, .08, -.13}});
    auto mapped = geo::to_world(surface, r.transform);
    for (auto i : mapped.positions.indices()) {
      close(mapped.positions[i].xyz, reference.world(surface.positions[i]).xyz);
      close(mapped.normals[i], reference.world_normal({0, 0, 1}));
      check(mapped.ids[i] == surface.ids[i]);
    }
    check(mapped.triangles[{0}] == surface.triangles[{0}]);
    close(r.transform.world_normal({0, 1, 0}), {-1, 0, 0});
  }
  auto fourth = data.landmarks.back();
  data.landmarks.pop_back();
  auto r = align(data);
  fourth.target.x += .003;
  auto err = measure(r.transform, {fourth});
  check(err.worst == fourth.id && std::abs(err.rms - .003) < 1.e-12);
  data.landmarks.push_back(fourth);
  auto noisy = align(data);
  check(noisy.fit.rms > 0 && noisy.fit.rms < .0015);
  std::ranges::reverse(data.landmarks);
  check(std::abs(align(data).fit.rms - noisy.fit.rms) < 1.e-12);
  for (auto& p : data.landmarks)
    p.target.x *= -1;
  check(!align(data).transform.reflected() && align(data).fit.rms > 1.e-4);
  data.source.side = Side::left;
  rejects([&] { align(data); });
  data.source = data.target;
  data.landmarks[0].id = data.landmarks[1].id;
  rejects([&] { align(data); });
  data.landmarks = {{{1}, {}, {0, 0, 0}}, {{2}, {1, 0, 0}, {0, 1, 0}}, {{3}, {2, 0, 0}, {0, 0, 1}}};
  rejects([&] { align(data); });
  data.landmarks.pop_back();
  rejects([&] { align(data); });
}

void proportions() {
  Leg rest{{thigh, {.1, .2, 0}, {.4, -.2, 0}}, {shin, {.01, 0, 0}, {.01, 0, .4}}};
  auto changed = rest.resized({.6, .3});
  close(changed.femur.distal(), {.46, -.28, 0});
  close(changed.tibia.distal(), {.01, 0, .3});
  close(rest.femur.distal(), {.4, -.2, 0});
  auto origin = rest.femur.bind({.25, 0, .031});
  auto insertion = rest.tibia.bind({.045, .02, .1});
  close(changed.femur.resolve(origin), {.28, -.04, .031});
  close(changed.tibia.resolve(insertion), {.045, .02, .075});
  for (auto [segment, attachment] : {std::pair{changed.femur, origin}, std::pair{changed.tibia, insertion}}) {
    auto recovered = segment.bind(segment.resolve(attachment));
    close(recovered.offset, attachment.offset);
    check(std::abs(recovered.fraction - attachment.fraction) < 1.e-12);
  }
  rejects([&] { changed.femur.resolve(insertion); });
  rejects([&] { rest.resized({.6, 0}); });
  rejects([&] { rest.resized({std::numeric_limits<double>::quiet_NaN(), .3}); });
  rejects([&] { Segment{thigh, {}, {}}; });
  rejects([&] { Leg{rest.femur, {{Bone::tibia, Side::left}, {}, {0, 0, 1}}}.resized({1, 1}); });
}
} // namespace
int main() {
  registration();
  proportions();
}
