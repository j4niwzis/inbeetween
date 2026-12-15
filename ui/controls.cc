export module inbetween.controls;

import std;
import inbetween.editor;
import inbetween.arm;

export namespace ib {
enum class Kind { button, range, label, viewport };
struct Fields {
  std::string text;
  int value = 0;
  bool disabled = false;
  int pressed = -1;
  bool operator==(const Fields &) const = default;
};
struct Spec {
  const char *id;
  const char *label;
  Action action;
  int low = 0, high = 0;
  Fields evaluate(const Editor &e) const {
    Fields f{label};
    switch (action) {
    case Action::play:
      f.text = e.playing ? "Pause" : "Play";
      break;
    case Action::counter:
      f.text = std::format("{:03} / 096", e.frame + 1);
      break;
    case Action::time:
      f.value = e.frame;
      break;
    case Action::bend:
      f.value = int(std::round(e.bend()));
      break;
    case Action::angleLabel:
      f.text = std::to_string(int(std::round(e.bend()))) + "°";
      break;
    case Action::degrees:
      f.text = std::to_string(int(std::round(e.yaw))) + "°";
      break;
    case Action::yaw:
      f.value = int(std::round(e.yaw));
      break;
    case Action::ink:
      f.pressed = bool(e.mask & 1);
      break;
    case Action::bones:
      f.pressed = bool(e.mask & 2);
      break;
    case Action::wire:
      f.pressed = bool(e.mask & 4);
      break;
    case Action::turn:
      f.pressed = e.orbit;
      break;
    case Action::add:
      if (e.keys[e.frame]) f.text = "Replace";
      break;
    case Action::drop:
      f.disabled = !e.keys[e.frame];
      break;
    case Action::clear:
      f.disabled = !e.count();
      break;
    case Action::count:
      f.text = e.preview        ? "Angle changed. Set a key to keep it."
               : !e.count()     ? "Default loop"
               : e.count() == 1 ? "1 key · add a second key"
                                : std::format("{} keys · frame {}", e.count(), e.frame + 1);
      break;
    default:
      break;
    }
    return f;
  }
};
Frame &pixels(const Editor &e) {
  auto &p = render(e.frame, e.bend(), e.yaw, e.pitch, e.mask);
  constexpr unsigned ink = 0xff4c3424, muted = 0xffa3a292, accent = 0xff3049b7;
  for (int y = 616; y < 619; ++y)
    for (int x = 24; x < 936; ++x)
      p.put(y * width + x, (x - 24) * 95 <= e.frame * 912 ? ink : muted);
  for (int i = 0; i < frames; ++i) {
    int x = 24 + i * 912 / 95;
    if (e.keys[i])
      for (int j = -6; j <= 6; ++j)
        for (int k = std::abs(j) - 6; k <= 6 - std::abs(j); ++k)
          p.put((604 + j) * width + x + k, i == e.frame ? accent : ink);
    if (i == e.frame)
      for (int y = 612; y <= 622; ++y)
        for (int k = -2; k <= 2; ++k)
          p.put(y * width + x + k, ink);
  }
  return p;
}
} // namespace ib
