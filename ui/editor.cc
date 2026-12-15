// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.editor;

import std;
import inbetween.arm;

export namespace ib {
enum class Button { prev, play, next, ink, bones, wire, add, drop, clear, turn, home };
struct Seek {
  int frame;
};
struct Bend {
  int degrees;
};
struct Yaw {
  int degrees;
};
struct Drag {
  float yaw, pitch;
};
// Skiff routes a bare variant by alternative. The editor handles one event type.
struct Command {
  std::variant<Button, Seek, Bend, Yaw, Drag> action;
};
inline float wrap_yaw(float y) {
  return y - 360.f * std::floor((y + 180.f) / 360.f);
}

struct Editor {
  int frame = 24, mask = 1;
  float yaw = 0, pitch = 8;
  bool playing = false, orbit = false;
  std::optional<int> preview;
  std::array<std::optional<int>, frames> keys{};
  bool operator==(const Editor&) const = default;
  int count() const {
    return int(std::ranges::count_if(keys, [](auto v) { return v.has_value(); }));
  }
  float bend() const {
    if (preview)
      return float(*preview);
    if (keys[frame])
      return float(*keys[frame]);
    auto distance = [&](int direction) {
      auto offsets = std::views::iota(1, frames);
      return *std::ranges::find_if(offsets, [&](int n) { return keys[wrap(frame + direction * n)].has_value(); });
    };
    if (!count())
      return angle(frame);
    const int l = distance(-1), r = distance(1);
    const float u = float(l) / float(l + r);
    const int a = *keys[wrap(frame - l)], b = *keys[wrap(frame + r)];
    return a + (b - a) * u * u * (3 - 2 * u);
  }
  void seek(int to) {
    frame = wrap(to);
    playing = false;
    preview.reset();
  }
  void advance(int steps) {
    if (playing)
      frame = wrap(frame + steps);
    if (orbit)
      yaw = wrap_yaw(yaw + steps * 1.875f);
  }
  void apply(const Command& command) {
    std::visit([this](auto op) { apply(op); }, command.action);
  }
  void apply(Seek to) { seek(to.frame); }
  void apply(Bend bend) {
    playing = false;
    preview = std::clamp(bend.degrees, 0, 135);
  }
  void apply(Yaw angle) {
    orbit = false;
    yaw = angle.degrees;
  }
  void apply(Drag delta) {
    orbit = false;
    yaw = wrap_yaw(yaw + delta.yaw);
    pitch = std::clamp(pitch + delta.pitch, -65.f, 65.f);
  }
  void apply(Button button) {
    switch (button) {
    case Button::prev:
      seek(frame - 1);
      break;
    case Button::next:
      seek(frame + 1);
      break;
    case Button::play:
      playing = !playing;
      if (playing)
        preview.reset();
      break;
    case Button::ink:
      mask ^= 1;
      break;
    case Button::bones:
      mask ^= 2;
      break;
    case Button::wire:
      mask ^= 4;
      break;
    case Button::add:
      keys[frame] = int(std::round(bend()));
      seek(frame);
      break;
    case Button::drop:
      keys[frame].reset();
      seek(frame);
      break;
    case Button::clear:
      keys = {};
      seek(frame);
      break;
    case Button::turn:
      orbit = !orbit;
      break;
    case Button::home:
      orbit = false;
      yaw = 0;
      pitch = 8;
      break;
    }
  }
};
} // namespace ib
