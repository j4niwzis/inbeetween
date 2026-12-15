export module inbetween.editor;

import std;
import inbetween.arm;

export namespace ib {
enum class Action {
  none,
  prev,
  play,
  next,
  time,
  bend,
  ink,
  bones,
  wire,
  add,
  drop,
  clear,
  yaw,
  turn,
  home,
  drag,
  counter,
  degrees,
  angleLabel,
  count
};
struct Command {
  Action action;
  float x = 0, y = 0;
};
constexpr int wrap(int f) {
  return (f % frames + frames) % frames;
}
inline float wrapYaw(float y) {
  return y - 360.f * std::floor((y + 180.f) / 360.f);
}

struct Editor {
  int frame = 24, mask = 1;
  float yaw = 0, pitch = 8;
  bool playing = false, orbit = false;
  std::optional<int> preview;
  std::array<std::optional<int>, frames> keys{};
  bool operator==(const Editor &) const = default;
  int count() const {
    return int(std::ranges::count_if(keys, [](auto v) { return v.has_value(); }));
  }
  float bend() const {
    if (preview) return float(*preview);
    if (keys[frame]) return float(*keys[frame]);
    int l = 1, r = 1;
    while (l < frames && !keys[wrap(frame - l)])
      ++l;
    if (l == frames) return angle(frame);
    while (!keys[wrap(frame + r)])
      ++r;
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
    if (playing) frame = wrap(frame + steps);
    if (orbit) yaw = wrapYaw(yaw + steps * 1.875f);
  }
  void apply(Command c) {
    switch (c.action) {
    case Action::prev:
      seek(frame - 1);
      break;
    case Action::next:
      seek(frame + 1);
      break;
    case Action::play:
      playing = !playing;
      if (playing) preview.reset();
      break;
    case Action::time:
      seek(int(c.x));
      break;
    case Action::bend:
      playing = false;
      preview = std::clamp(int(c.x), 0, 135);
      break;
    case Action::ink:
      mask ^= 1;
      break;
    case Action::bones:
      mask ^= 2;
      break;
    case Action::wire:
      mask ^= 4;
      break;
    case Action::add:
      keys[frame] = int(std::round(bend()));
      seek(frame);
      break;
    case Action::drop:
      keys[frame].reset();
      seek(frame);
      break;
    case Action::clear:
      keys = {};
      seek(frame);
      break;
    case Action::yaw:
      orbit = false;
      yaw = c.x;
      break;
    case Action::turn:
      orbit = !orbit;
      break;
    case Action::home:
      orbit = false;
      yaw = 0;
      pitch = 8;
      break;
    case Action::drag:
      orbit = false;
      yaw = wrapYaw(yaw + c.x);
      pitch = std::clamp(pitch + c.y, -65.f, 65.f);
      break;
    default:
      break;
    }
  }
};
} // namespace ib
