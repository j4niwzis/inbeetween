// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.atlas;

namespace {
using namespace ib::atlas;
Part part_of(const std::string& name) {
  static const std::map<std::string, Part> parts{{"pelvis", {Bone::pelvis, Side::midline}},
                                                 {"femur_r", {Bone::femur, Side::right}},
                                                 {"tibia_r", {Bone::tibia, Side::right}},
                                                 {"patella_r", {Bone::patella, Side::right}},
                                                 {"calcn_r", {Bone::foot, Side::right}}};
  return parts.at(name);
}
Vector point() {
  Vector p;
  if (!(std::cin >> p.x >> p.y >> p.z) || !ib::geo::finite(p))
    throw std::invalid_argument("Invalid point");
  return p;
}
struct Group {
  std::vector<std::string> labels;
  std::vector<Pair> pairs;
  Group() {
    std::size_t count;
    if (!(std::cin >> count) || !count || count > 10000)
      throw std::invalid_argument("Invalid group size");
    for (std::size_t i = 0; i < count; ++i) {
      std::cin >> labels.emplace_back();
      pairs.push_back({{i}, point(), point()});
    }
  }
  void report(std::string_view kind, Error error) const {
    std::cout << std::format("  {} n={} rms={:.6f} mm max={:.6f} mm at {}\n", kind, pairs.size(), 1000 * error.rms,
                             1000 * error.maximum, labels.at(error.worst.value));
  }
};

void resize(Part part, const Group& paths) {
  auto proximal = point();
  Segment rest{part, proximal, point()};
  auto changed = rest.resized(rest.length() * (part.bone == Bone::femur ? 1.1 : .95));
  double fraction_error = 0, offset_error = 0;
  for (const auto& p : paths.pairs) {
    auto local = rest.bind(p.source);
    auto rebound = changed.bind(changed.resolve(local));
    fraction_error = std::max(fraction_error, std::abs(local.fraction - rebound.fraction));
    offset_error = std::max(offset_error, ib::geo::norm(local.offset - rebound.offset));
  }
  std::cout << std::format("  socket distance {:.3f} -> {:.3f} mm, max fraction error {:.3g}, offset error {:.3g} m\n",
                           rest.length() * 1000, changed.length() * 1000, fraction_error, offset_error);
  if (fraction_error > 1.e-12 || offset_error > 1.e-12)
    throw std::runtime_error("Attachment drift");
}
} // namespace
int main() try {
  std::string name;
  while (std::cin >> name) {
    Part part = part_of(name);
    Group landmarks, paths, sockets;
    auto fit = align({part, part, landmarks.pairs});
    std::cout << std::format("{} second/first {:.4g}\n", name, fit.second_to_first);
    landmarks.report("fit", fit.fit);
    paths.report("paths", measure(fit.transform, paths.pairs));
    sockets.report("sockets", measure(fit.transform, sockets.pairs));
    // The adapter verifies equal local orientations and mesh scales in both documents.
    for (auto axis : std::array<Vector, 3>{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}})
      if (ib::geo::norm(fit.transform.world_normal(axis) - axis) > 1.e-10)
        throw std::runtime_error("Body axes differ from the expected shared basis");
    if (part.bone == Bone::femur || part.bone == Bone::tibia)
      resize(part, paths);
  }
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
