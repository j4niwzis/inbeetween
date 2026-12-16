// SPDX-License-Identifier: AGPL-3.0-only
#include <cstdio>
import std;
import inbetween.wardrobe;
import inbetween.raster;
import inbetween.math;

namespace {
using namespace ib;
using namespace ib::wardrobe;
SceneTime at(int n) {
  return frame_time({n - 397}, Rate(22));
}
void read(std::istream& f, Vector& v) {
  f >> v.x >> v.y >> v.z;
}
Controls controls(std::istream& rig, std::istream& settings) {
  std::vector<Timed<Limb>> keys;
  int frame;
  while (rig >> frame) {
    Limb pose;
    read(rig, pose.root);
    read(rig, pose.hinge);
    read(rig, pose.end);
    if (!rig)
      throw std::invalid_argument("Incomplete limb key");
    keys.push_back({at(frame), pose});
  }
  Cut c;
  cloth::Fabric f;
  settings >> c.rows >> c.sides >> c.start >> c.finish >> c.top >> c.middle >> c.cuff;
  settings >> c.upper_body >> c.joint >> c.lower_body >> c.wrist >> c.ease >> c.density >> c.dart;
  settings >> f.warp >> f.weft >> f.shear >> f.bend >> f.drag >> f.friction >> f.self_friction >> f.gap >> f.iterations;
  double row, width;
  Vector axis;
  settings >> row >> width;
  read(settings, axis);
  if (!settings || keys.empty())
    throw std::invalid_argument("Missing pattern or motion");
  std::vector<Timed<double>> curve;
  while (settings >> frame) {
    double strength;
    if (!(settings >> strength))
      throw std::invalid_argument("Incomplete pull key");
    curve.push_back({at(frame), strength});
  }
  auto panel = std::make_shared<Panel>(keys.front().value, c);
  return {panel, f, Recording<Limb>(std::move(keys)), {{row, width, axis, Recording<double>(std::move(curve))}}};
}
// Test the surface independently of the constraint passes. A triangle can
// cut through a collider even if all three corners pass the vertex test.
double depth(Vector p, const std::vector<cloth::Body>& bodies) {
  double worst = 0;
  for (const auto& b : bodies) {
    auto ab = b.now.end - b.now.start;
    auto rel = p - b.now.start;
    auto along = dot(ab, ab);
    auto u = along ? std::clamp(dot(rel, ab) / along, 0., 1.) : 0.;
    double inside = b.now.radius - norm(rel - ab * u);
    if (b.plane_normal != Vector{})
      inside = std::min(inside, dot(p - b.plane_origin, b.plane_normal));
    worst = std::max(worst, inside);
  }
  return worst;
}
void audit(const Controls& c) {
  Playback sim(c);
  const auto& pattern = c.panel->pattern();
  std::println("tick,frame,substep,self_pairs,vertex_mm,surface_mm,worst_face,max_stretch,warp_or_weft,peak_a,peak_b");
  for (int tick = 0; tick <= 71 * 6; ++tick) {
    auto time = step_time({tick}, Rate(132));
    auto snapshot = sim.seek(time);
    const auto& s = snapshot.get().get<Channel::garment>();
    auto pose = c.motion.sample(time, Interpolate<blend>{}, Outside::clamp);
    auto drive = c.panel->drive(pose, pose, time, {});
    double vertex = 0, surface = 0, peak = 0;
    for (auto v : s.x)
      vertex = std::max(vertex, depth(v, drive.body));
    unsigned face = 0;
    for (unsigned i = 0; i < pattern.faces.size(); ++i) {
      auto [a, b, d] = pattern.faces[i];
      auto p = s.x[a], q = s.x[b], r = s.x[d];
      for (auto sample : {(p + q) * .5, (p + r) * .5, (q + r) * .5, (p + q + r) * (1. / 3)}) {
        auto value = depth(sample, drive.body);
        if (value > surface) {
          face = i;
          surface = value;
        }
      }
    }
    cloth::Link worst{};
    for (auto e : pattern.links)
      if (e.mode == cloth::Mode::warp || e.mode == cloth::Mode::weft) {
        auto ratio = norm(s.x[e.a] - s.x[e.b]) / e.length;
        if (ratio > peak) {
          worst = e;
          peak = ratio;
        }
      }
    std::println("{},{},{},{},{:.6f},{:.6f},{},{:.6f},{},{},{}", tick, 397 + tick / 6, tick % 6,
                 cloth::crossings(pattern, s), 1000 * vertex, 1000 * surface, face, peak,
                 worst.mode == cloth::Mode::warp ? "warp" : "weft", worst.a, worst.b);
  }
}
void run(Controls c, double yaw, bool render) {
  Playback sim(c);
  auto target = std::make_unique<Target>();
  auto flat = Vec3{float(std::cos(yaw)), float(std::sin(yaw)), 0};
  auto right = cross(zaxis, flat);
  auto up = zaxis * .9928f - flat * .12f;
  std::println(stderr,
               "frame,body_projections,self_projections,stretch_p95,max_stretch,max_speed,crossings,peak_a,peak_b");
  for (int k = 397; k <= 468; ++k) {
    auto snapshot = sim.seek(at(k));
    auto& s = snapshot.get().get<Channel::garment>();
    std::vector<double> stretch;
    cloth::Link peak{};
    double high = 0;
    for (auto e : c.panel->pattern().links)
      if (e.mode == cloth::Mode::warp || e.mode == cloth::Mode::weft) {
        stretch.push_back(norm(s.x[e.a] - s.x[e.b]) / e.length);
        if (stretch.back() > high) {
          peak = e;
          high = stretch.back();
        }
      }
    std::ranges::sort(stretch);
    auto speed = norm(std::ranges::max(s.velocity, {}, geo::norm));
    std::println(stderr, "{},{},{},{:.4f},{:.4f},{:.4f},{},{},{}", k, s.body_contacts, s.self_contacts,
                 stretch[stretch.size() * 95 / 100], stretch.back(), speed, cloth::crossings(c.panel->pattern(), s),
                 peak.a, peak.b);
    if (!render)
      continue;
    Mesh mesh;
    c.panel->append(mesh, s, 0);
    auto pose = c.motion.sample(at(k), Interpolate<blend>{}, Outside::clamp);
    auto center = (pose.root + pose.end + pose.hinge * 2) * .25;
    Vec3 focus{float(center.x), float(center.y), float(center.z)};
    auto zoom = 570.f / float(.18 + norm(pose.root - pose.end));
    zoom = std::min(zoom, 940.f);
    for (auto& vertex : mesh.vertices)
      vertex.position = vertex.position * 1000;
    Camera camera{right, up, cross(right, up), focus * 1000, zoom * .001f};
    target->paint(camera, mesh, {}, Display{});
    auto& bytes = target->px.rgba;
    if (std::fwrite(bytes.data(), 1, bytes.size(), stdout) != bytes.size())
      throw std::runtime_error("Cannot write RGBA frame");
  }
}
} // namespace
int main(int argc, char** argv) {
  if (argc != 4 && argc != 5)
    throw std::invalid_argument("Expected limb file, fabric file, yaw in degrees and optional --metrics or --audit");
  std::ifstream rig(argv[1]), settings(argv[2]);
  if (argc == 5 && std::string_view(argv[4]) == "--audit") {
    audit(controls(rig, settings));
    return 0;
  }
  if (argc == 5 && std::string_view(argv[4]) != "--metrics")
    throw std::invalid_argument("Unknown wardrobe option");
  run(controls(rig, settings), std::stod(argv[3]) * ib::rad, argc == 4);
}
