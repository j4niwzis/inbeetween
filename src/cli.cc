// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.cli;

import std;
import inbetween.arm;

namespace ib {
namespace {
struct Request {
  int frame;
  float bend, yaw, pitch;
  int mask;
};

template <class T> bool read_number(std::string_view text, T& value) {
  const auto end = text.data() + text.size();
  const auto [pos, error] = std::from_chars(text.data(), end, value);
  return error == std::errc{} && pos == end && std::isfinite(value);
}

Request sample_frame(int frame) {
  return {frame, angle(frame), (frame - 24) * 3.75f, 8, 1};
}

template <class R>
concept Arguments =
    std::ranges::input_range<R> && std::convertible_to<std::ranges::range_reference_t<R>, std::string_view>;

std::optional<Request> request_of(Arguments auto&& args) {
  auto next = std::ranges::begin(args);
  const auto end = std::ranges::end(args);
  auto read = [&](auto& value) {
    if (next == end)
      return true;
    if (!read_number(*next, value))
      return false;
    ++next;
    return true;
  };
  int frame;
  if (next == end || !read(frame) || frame < 0)
    return {};
  auto shot = sample_frame(frame);
  if (!read(shot.bend) || !read(shot.yaw) || !read(shot.pitch) || !read(shot.mask) || next != end || shot.mask < 0 ||
      shot.mask > 7)
    return {};
  return shot;
}

// Stream a scanline at a time so the CLI needs no second copy of the frame.
bool write_frame(Renderer<>& renderer, const Request& shot, std::ostream& out) {
  const auto& image = renderer.render({shot.frame, shot.bend}, {shot.yaw, shot.pitch},
                                      {bool(shot.mask & 1), bool(shot.mask & 2), bool(shot.mask & 4)});
  std::array<char, width * 4> row;
  for (auto y : std::views::iota(0, height)) {
    const auto first = image.rgba.begin() + y * row.size();
    std::ranges::transform(first, first + row.size(), row.begin(), [](auto byte) { return std::bit_cast<char>(byte); });
    if (!out.write(row.data(), row.size()))
      return false;
  }
  return true;
}
} // namespace

export int render_cli(int argc, char** argv) {
  auto args = std::ranges::subrange(argv + 1, argv + argc);
  Renderer<> renderer;
  if (args.empty()) {
    for (auto frame : std::views::iota(0, frames))
      if (!write_frame(renderer, sample_frame(frame), std::cout))
        return 1;
  } else {
    const auto shot = request_of(args);
    if (!shot) {
      std::cerr << "Usage: render [frame [bend [yaw [pitch [mask]]]]]\n"
                << "Frame must be nonnegative, angles finite, mask in [0, 7].\n";
      return 2;
    }
    if (!write_frame(renderer, *shot, std::cout))
      return 1;
  }
  return std::cout.flush() ? 0 : 1;
}
} // namespace ib
