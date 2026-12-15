// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.tissue;

namespace {
using namespace ib::tissue;
Quality quality_of(std::string_view name) {
  static const std::map<std::string_view, Quality> table{
      {"interactive", Quality::interactive}, {"preview", Quality::preview}, {"final", Quality::final}};
  return table.at(name);
}
std::string rss() {
  std::ifstream status("/proc/self/status");
  for (std::string line; std::getline(status, line);)
    if (line.starts_with("VmHWM:"))
      return line;
  return "RSS unavailable";
}
void write_point(std::ostream& out, Vector p) {
  out << ' ' << p.x << ' ' << p.y << ' ' << p.z;
}
} // namespace
int main(int argc, char** argv) {
  if (argc != 3)
    return 2;
  std::ofstream out(argv[2]);
  out.exceptions(std::ios::failbit | std::ios::badbit);
  out << std::setprecision(16);
  Patch patch({quality_of(argv[1])});
  auto s = patch.initial();
  auto h = ib::rig::human({{.42, .39}});
  auto pose = h.rig.rest();
  double seconds = 0;
  for (int i = 1; i <= 120; i++) {
    auto stretch = std::clamp(std::min(i, 40 - i) / 20., 0., 1.) * .06;
    auto active = std::clamp(std::min(i - 40, 80 - i) / 20., 0., 1.) * .9;
    pose[h.right.knee.index] = {std::clamp((i - 80) / 40., 0., 1.) * 2 * std::numbers::pi / 3};
    auto d = load(h, h.rig.forward(pose), h.right, stretch, active);
    auto start = std::chrono::steady_clock::now();
    auto r = patch.advance(s, d);
    seconds += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    out << i << ' ' << r.muscle.change() << ' ' << r.fat.change() << ' ' << r.muscle.minimum_ratio << ' '
        << r.fat.minimum_ratio << ' ' << r.force_rms << ' ' << r.last_correction << ' ' << r.slip << ' '
        << r.penetration << ' ' << r.attachment_error << ' ' << r.fiber_stretch << ' ' << r.route_length << ' '
        << r.tension << ' ' << r.compression << ' ' << r.muscle.inverted + r.fat.inverted;
    for (auto p : {d.calf.origin, d.calf.j})
      write_point(out, p);
    for (auto p : patch.render(s, 32, 12).vertices)
      write_point(out, p);
    for (unsigned j = 0; j <= 32; j++)
      write_point(out, patch.fascia(s, j / 32., .5));
    out << '\n';
  }
  out.close();
  ib::CheckpointWriter data;
  Codec::write(data, {s});
  std::cout << std::format("{} average {:.4f} ms, {} B payload, {}\n", argv[1], seconds * 1000 / 120,
                           std::move(data).finish().size(), rss());
}
