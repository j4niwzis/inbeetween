// SPDX-License-Identifier: AGPL-3.0-only
import std;
import inbetween.arm;
import inbetween.bake_study;

namespace {
using namespace ib;
// The demo's scene, parameters and assets are compiled into this executable.
std::string build_id(const std::filesystem::path& executable) {
  std::ifstream in(executable, std::ios::binary);
  if (!in)
    throw std::runtime_error("Run the demo by path to fingerprint its build");
  const std::string bytes(std::istreambuf_iterator<char>{in}, {});
  return std::format("arm-{:016x}", bake::archive::checksum(bytes));
}

void write(const Frame& frame) {
  std::array<char, width * 4> row;
  for (auto y : std::views::iota(0, height)) {
    auto start = frame.rgba.begin() + row.size() * y;
    std::ranges::transform(start, start + row.size(), row.begin(), [](auto b) { return std::bit_cast<char>(b); });
    if (!std::cout.write(row.data(), row.size()))
      throw std::runtime_error("Frame write failed");
  }
}
auto views(std::uint32_t i, std::uint32_t count) {
  return std::array{View{0, 6}, View{-60.f + 180.f * i / (count - 1), 12}};
}
enum class Mode { create, verify, play };
Mode mode_of(std::string_view name) {
  static constexpr std::array names{std::pair{"create", Mode::create}, std::pair{"verify", Mode::verify},
                                    std::pair{"play", Mode::play}};
  const auto it = std::ranges::find(names, name, [](auto item) { return std::string_view(item.first); });
  if (it == names.end())
    throw std::invalid_argument("Unknown mode");
  return it->second;
}
} // namespace
int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "Usage: bake_demo create|verify|play FILE\n";
    return 2;
  }
  try {
    auto key = study::key_of(build_id(argv[0]));
    key.platform =
        std::format("native-{}-bit-{}", 8 * sizeof(void*), std::endian::native == std::endian::little ? "le" : "be");
    key.floating_point += std::format(", rounding {}", std::fegetround());
    switch (mode_of(argv[1])) {
    case Mode::create: {
      auto history = study::history_of(1 << 20);
      auto clip = bake::capture<study::evaluate>(key, history, 4);
      bake::save(argv[2], clip);
      std::cerr << clip.key().count << " samples, " << clip[0].mesh.vertices.size() << " vertices, "
                << std::filesystem::file_size(argv[2]) << " bytes\n";
      break;
    }
    case Mode::verify: {
      const auto recorded = bake::load(argv[2], key);
      for (auto i : std::views::iota(0u, key.count)) {
        for (auto view : views(i, key.count)) {
          const auto camera = study::camera_for(view);
          for (const auto& v : recorded[i].mesh.vertices) {
            const auto p = camera.project(v.position);
            if (p.x < 140 || p.x >= 820 || p.y < 20 || p.y >= 620)
              throw std::runtime_error(
                  std::format("Outside the paired viewport margin at sample {} ({}, {})", i, p.x, p.y));
          }
        }
      }
      const auto cold = study::history_of(0);
      const auto serial = bake::capture<study::evaluate>(key, cold, 1, bake::Order::reverse);
      if (bake::encode(recorded) != bake::encode(serial))
        throw std::runtime_error("Strict replay mismatch");
      key.quality = bake::Quality::preview;
      const auto preview = bake::capture<study::evaluate>(key, study::history_of(1 << 20), 4);
      const auto errors = bake::preview_errors(recorded, preview);
      std::cerr << std::format("{} samples matched byte for byte. Preview max errors in position (mm), normal and "
                               "contact (mm) are {}, {} and {}.\n",
                               key.count, errors.position, errors.normal, errors.contact);
      if (!errors.within({1. / 32, 0, 0}))
        throw std::runtime_error("Preview tolerance exceeded");
      break;
    }
    case Mode::play: {
      auto clip = bake::load(argv[2], key);
      auto target = std::make_unique<Target>();
      for (auto i : std::views::iota(0u, clip.key().count)) {
        for (auto view : views(i, clip.key().count)) {
          study::paint(*target, clip[i], view);
          write(target->px);
        }
      }
      if (!std::cout.flush())
        return 1;
      break;
    }
    }
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
