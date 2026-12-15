// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.editor;

import std;
import inbetween.arm;

export namespace ib {
enum class Button {
  prev,
  play,
  next,
  ink,
  bones,
  wire,
  add,
  drop,
  clear,
  turn,
  home,
  joint_track,
  view_track,
  earlier,
  later,
  curve,
  orbit_keys
};
struct Seek {
  int frame;
};
struct Bend {
  int degrees;
};
struct Yaw {
  int degrees;
};
struct Pitch {
  int degrees;
};
struct Drag {
  float yaw, pitch;
};
// Skiff routes a bare variant by alternative. The editor handles one event type.
struct Command {
  std::variant<Button, Seek, Bend, Yaw, Pitch, Drag> action;
};

inline float wrap_yaw(float y) {
  return y - 360.f * std::floor((y + 180.f) / 360.f);
}

enum class Curve { smooth, linear, hold };
inline float progress(Curve curve, float u) {
  switch (curve) {
  case Curve::smooth:
    return u * u * (3 - 2 * u);
  case Curve::linear:
    return u;
  case Curve::hold:
    return 0;
  }
  std::unreachable();
}
inline float interpolate(float a, float b, float u) {
  return std::lerp(a, b, u);
}
inline View interpolate(View a, View b, float u) {
  // At exactly half a turn preserve the direction chosen by the author.
  return {static_cast<float>(degrees(a.yaw, b.yaw, u)), std::lerp(a.pitch, b.pitch, u)};
}

template <class T> struct Track {
  struct Key {
    T value;
    Curve outgoing = Curve::smooth;
    bool operator==(const Key&) const = default;
  };
  std::array<std::optional<Key>, frames> keys{};
  bool operator==(const Track&) const = default;
  int count() const {
    return int(std::ranges::count_if(keys, [](const auto& k) { return k.has_value(); }));
  }
  void set(int frame, T value) {
    auto& key = keys[frame];
    if (key)
      key->value = value;
    else
      key = Key{value};
  }
  std::optional<int> adjacent(int frame, int direction) const {
    for (auto offset : std::views::iota(1, frames)) {
      const int i = wrap(frame + direction * offset);
      if (keys[i])
        return i;
    }
    return {};
  }
  std::optional<T> sample(int frame) const {
    if (keys[frame])
      return keys[frame]->value;
    const auto left = adjacent(frame, -1);
    if (!left)
      return {};
    const int right = *adjacent(frame, 1);
    const auto& a = *keys[*left];
    if (*left == right || a.outgoing == Curve::hold)
      return a.value;
    const float u = float(wrap(frame - *left)) / wrap(right - *left);
    return interpolate(a.value, keys[right]->value, progress(a.outgoing, u));
  }
};

enum class Channel { elbow, camera };
struct Editor {
  int frame = 24, mask = 1;
  View camera{0, 8};
  bool playing = false, orbit = false;
  std::optional<int> preview;
  Track<float> elbow;
  Track<View> views;
  Channel channel = Channel::elbow;
  bool operator==(const Editor&) const = default;

  template <class Self> auto selected(this Self& self, auto action) {
    if (self.channel == Channel::camera)
      return action(self.views);
    return action(self.elbow);
  }
  int count() const {
    return selected([](const auto& track) { return track.count(); });
  }
  std::optional<Curve> curve() const {
    return selected([&](const auto& track) -> std::optional<Curve> {
      if (const auto& key = track.keys[frame])
        return key->outgoing;
      return {};
    });
  }
  float bend() const {
    if (preview)
      return float(*preview);
    if (auto value = elbow.sample(frame))
      return *value;
    return angle(frame);
  }
  void follow() {
    if (auto sample = views.sample(frame))
      camera = *sample;
  }
  void seek(int to) {
    frame = wrap(to);
    playing = false;
    orbit = false;
    preview.reset();
    follow();
  }
  void advance(std::int64_t steps) {
    if (playing) {
      frame = wrap(frame + static_cast<int>(steps % frames));
      follow();
    }
    if (orbit)
      camera.yaw = wrap_yaw(camera.yaw + static_cast<float>(steps % (2 * frames)) * (180.f / frames));
  }
  void apply(const Command& command) {
    std::visit([this](auto op) { apply(op); }, command.action);
  }
  void apply(Seek to) { seek(to.frame); }
  void apply(Bend bend) {
    channel = Channel::elbow;
    playing = false;
    preview = std::clamp(bend.degrees, 0, 135);
  }
  void preview_view(View view) {
    channel = Channel::camera;
    orbit = false;
    if (views.count())
      playing = false;
    camera = view;
  }
  void apply(Yaw angle) { preview_view({float(std::clamp(angle.degrees, -180, 180)), camera.pitch}); }
  void apply(Pitch angle) { preview_view({camera.yaw, float(std::clamp(angle.degrees, -65, 65))}); }
  void apply(Drag delta) {
    preview_view({wrap_yaw(camera.yaw + delta.yaw), std::clamp(camera.pitch + delta.pitch, -65.f, 65.f)});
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
      if (playing) {
        preview.reset();
        if (views.count())
          orbit = false;
        follow();
      }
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
    case Button::joint_track:
      channel = Channel::elbow;
      break;
    case Button::view_track:
      channel = Channel::camera;
      break;
    case Button::earlier:
    case Button::later:
      if (auto target = selected([&](const auto& t) { return t.adjacent(frame, button == Button::earlier ? -1 : 1); }))
        seek(*target);
      break;
    case Button::curve:
      selected([&](auto& t) {
        if (auto& key = t.keys[frame]) {
          playing = false;
          switch (key->outgoing) {
          case Curve::smooth:
            key->outgoing = Curve::linear;
            break;
          case Curve::linear:
            key->outgoing = Curve::hold;
            break;
          case Curve::hold:
            key->outgoing = Curve::smooth;
            break;
          }
        }
      });
      break;
    case Button::add:
      playing = false;
      if (channel == Channel::camera) {
        orbit = false;
        views.set(frame, camera);
      } else {
        elbow.set(frame, bend());
        preview.reset();
      }
      break;
    case Button::drop:
    case Button::clear:
      playing = false;
      selected([&](auto& t) {
        if (button == Button::drop)
          t.keys[frame].reset();
        else
          t.keys = {};
      });
      if (channel == Channel::camera) {
        orbit = false;
        follow();
      } else
        preview.reset();
      break;
    case Button::turn:
      orbit = !orbit;
      if (orbit && views.count())
        playing = false;
      break;
    case Button::home:
      preview_view({0, 8});
      break;
    case Button::orbit_keys:
      if (views.count())
        break;
      channel = Channel::camera;
      for (int i : std::views::iota(0, 4))
        views.keys[wrap(frame + i * frames / 4)] =
            Track<View>::Key{{wrap_yaw(camera.yaw + 90 * i), camera.pitch}, Curve::linear};
      orbit = false;
      follow();
      break;
    }
  }
};
} // namespace ib
