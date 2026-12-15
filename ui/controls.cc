// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.controls;

import std;
import inbetween.editor;
import inbetween.arm;

export namespace ib {

struct Fields {
  std::string text;
  int value = 0;
  bool disabled = false;
  int pressed = -1;
  bool operator==(const Fields&) const = default;
};
enum class Slider { time, bend, yaw, pitch };
enum class Caption { text, counter, angle, degrees, elevation, count };
struct ButtonSpec {
  const char* id;
  const char* label;
  Button action;
  Fields evaluate(const Editor& e) const {
    Fields f{label};
    switch (action) {
    case Button::play:
      f.text = e.playing ? "Pause" : "Play";
      break;
    case Button::ink:
      f.pressed = bool(e.mask & 1);
      break;
    case Button::bones:
      f.pressed = bool(e.mask & 2);
      break;
    case Button::wire:
      f.pressed = bool(e.mask & 4);
      break;
    case Button::turn:
      f.pressed = e.orbit;
      break;
    case Button::add:
      if (e.curve())
        f.text = "Replace";
      break;
    case Button::drop:
      f.disabled = !e.curve();
      break;
    case Button::clear:
      f.disabled = !e.count();
      break;
    case Button::joint_track:
      f.pressed = e.channel == Channel::elbow;
      break;
    case Button::view_track:
      f.pressed = e.channel == Channel::camera;
      break;
    case Button::orbit_keys:
      f.disabled = e.views.count() != 0;
      break;
    case Button::earlier:
    case Button::later:
      f.disabled = e.count() <= int(e.curve().has_value());
      break;
    case Button::curve:
      if (auto mode = e.curve()) {
        switch (*mode) {
        case Curve::smooth:
          f.text = "Smooth";
          break;
        case Curve::linear:
          f.text = "Linear";
          break;
        case Curve::hold:
          f.text = "Hold";
          break;
        }
      } else
        f.disabled = true;
      break;
    case Button::prev:
    case Button::next:
    case Button::home:
      break;
    }
    return f;
  }
};
struct RangeSpec {
  const char* id;
  const char* label;
  Slider action;
  int low, high;
  Fields evaluate(const Editor& e) const {
    switch (action) {
    case Slider::time:
      return {label, e.frame};
    case Slider::bend:
      return {label, int(std::round(e.bend()))};
    case Slider::yaw:
      return {label, int(std::round(e.camera.yaw))};
    case Slider::pitch:
      return {label, int(std::round(e.camera.pitch))};
    }
    std::unreachable();
  }
  Command change(int value) const {
    value = std::clamp(value, low, high);
    switch (action) {
    case Slider::time:
      return {Seek{value}};
    case Slider::bend:
      return {Bend{value}};
    case Slider::yaw:
      return {Yaw{value}};
    case Slider::pitch:
      return {Pitch{value}};
    }
    std::unreachable();
  }
};
struct LabelSpec {
  const char* id;
  const char* label;
  Caption action;
  Fields evaluate(const Editor& e) const {
    Fields f{label};
    switch (action) {
    case Caption::text:
      break;
    case Caption::counter:
      f.text = std::format("{:03} / {:03}", e.frame + 1, frames);
      break;
    case Caption::angle:
      f.text = std::to_string(int(std::round(e.bend()))) + "°";
      break;
    case Caption::degrees:
      f.text = std::to_string(int(std::round(e.camera.yaw))) + "°";
      break;
    case Caption::elevation:
      f.text = std::to_string(int(std::round(e.camera.pitch))) + "°";
      break;
    case Caption::count: {
      const auto n = e.count();
      const auto name = e.channel == Channel::camera ? "Camera" : "Elbow";
      f.text = std::format("{} · {} {}", name, n, n == 1 ? "key" : "keys");
      if (e.channel == Channel::elbow && e.preview)
        f.text += " · preview";
      if (e.channel == Channel::camera && n && e.views.sample(e.frame) != e.camera)
        f.text += " · preview";
      break;
    }
    }
    return f;
  }
};
struct ViewportSpec {
  const char* id;
  const char* label;
};
struct Timeline {
  int frame;
  std::bitset<frames> keys, views;
  bool operator==(const Timeline&) const = default;
  void draw(Frame& p) const {
    constexpr unsigned ink = 0xff4c3424, muted = 0xffa3a292, accent = 0xff3049b7;
    for (int y : std::views::iota(616, 619))
      for (int x : std::views::iota(24, 936))
        p.put(y * width + x, (x - 24) * 95 <= frame * 912 ? ink : muted);
    for (int i : std::views::iota(0, frames)) {
      int x = 24 + i * 912 / 95;
      if (keys[i])
        for (int j : std::views::iota(-6, 6 + 1))
          for (int k : std::views::iota(std::abs(j) - 6, 6 - std::abs(j) + 1))
            p.put((604 + j) * width + x + k, i == frame ? accent : ink);
      if (views[i])
        for (int j : std::views::iota(-4, 5))
          for (int k : std::views::iota(-4, 5))
            p.put((630 + j) * width + x + k, i == frame ? accent : 0xff786322);
      if (i == frame)
        for (int y : std::views::iota(612, 622 + 1))
          for (int k : std::views::iota(-2, 2 + 1))
            p.put(y * width + x + k, ink);
    }
  }
};
struct Preview {
  Renderer<Timeline> renderer;
  const Frame& pixels(const Editor& e) {
    Timeline timeline{e.frame, {}, {}};
    for (auto i : std::views::iota(0, frames)) {
      timeline.keys[i] = e.elbow.keys[i].has_value();
      timeline.views[i] = e.views.keys[i].has_value();
    }
    return renderer.render({e.frame, e.bend()}, e.camera, {bool(e.mask & 1), bool(e.mask & 2), bool(e.mask & 4)},
                           timeline);
  }
};
} // namespace ib
