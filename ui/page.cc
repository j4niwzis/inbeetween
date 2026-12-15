// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.page;
import std;
import skiff.app;
import skiff.widgets.web;
import inbetween.arm;
import inbetween.editor;
import inbetween.controls;
#ifdef IB_DESKTOP
import inbetween.scene;
#else
extern "C" void show_pixels(const std::uint8_t*);
extern "C" void install_keyboard();
extern "C" int viewport_width();
#endif

export namespace ib {
using namespace skiff::ui;
#ifndef IB_DESKTOP
inline constexpr auto hint =
    "Drag to orbit · Space to play · Arrows to step · Diamonds mark elbow keys, squares mark camera keys.";
inline Look panel() {
  return vbox(14);
}
inline Look strip() {
  return hbox(10);
}
#endif

template <class Spec> struct Element;
template <> struct Element<ButtonSpec> : skiff::widgets::web::SendButton<Command> {
  using Base = skiff::widgets::web::SendButton<Command>;
  ButtonSpec spec;
  Fields shown;
  explicit Element(ButtonSpec s) : Base(s.label, Command{s.action}), spec(s), shown(s.evaluate(Editor{})) {}
  void read(const Editor& e) {
    auto fresh = spec.evaluate(e);
    if (fresh == shown)
      return;
    shown = std::move(fresh);
    setLabel(shown.text);
    markDirty();
  }
  void markup(skiff::web::Markup& m) {
    Base::markup(m);
    m.attr("id", spec.id);
    if (shown.disabled)
      m.attr("disabled", "disabled");
    if (shown.pressed >= 0)
      m.attr("aria-pressed", shown.pressed ? "true" : "false");
  }
  bool onDom(skiff::web::Part part, std::string_view event, std::string_view value) {
    return !shown.disabled && Base::onDom(part, event, value);
  }
};
template <class Spec> struct Field : skiff::web::Node {
  Spec spec;
  Fields shown;
  explicit Field(Spec s) : spec(s), shown(s.evaluate(Editor{})) {}
  void read(const Editor& e) {
    auto fresh = spec.evaluate(e);
    if (fresh == shown)
      return;
    shown = std::move(fresh);
    markDirty();
  }
};
template <> struct Element<LabelSpec> : Field<LabelSpec> {
  using Field::Field;
  static constexpr std::string_view tag() { return "span"; }
  void markup(skiff::web::Markup& m) {
    m.attr("id", spec.id);
    m.text(shown.text);
  }
};

struct Input {};
struct Down {};
struct Move {};
struct Release {};
using Event = std::variant<Input, Down, Move, Release>;
struct Binding {
  std::string_view name;
  Event event;
};
inline constexpr std::array bindings{Binding{"input", Input{}},           Binding{"pointerdown", Down{}},
                                     Binding{"pointermove", Move{}},      Binding{"pointerup", Release{}},
                                     Binding{"pointercancel", Release{}}, Binding{"pointerleave", Release{}}};
std::optional<Event> event_of(std::string_view name) {
  auto it = std::ranges::find(bindings, name, &Binding::name);
  if (it == bindings.end())
    return {};
  return it->event;
}
template <class T> std::optional<T> number_of(std::string_view text) {
  if (text.empty())
    return {};
  T value;
  auto end = text.data() + text.size();
  auto [pos, err] = std::from_chars(text.data(), end, value);
  if (err != std::errc{} || pos != end || !std::isfinite(value))
    return {};
  return value;
}
// SliderField normalizes values. Frame stepping needs an exact integer range.
template <> struct Element<RangeSpec> : Field<RangeSpec> {
  using Field::Field;
  using Out = skiff::model::Types<Command>;
  Command pending{};
  static constexpr std::string_view tag() { return "input"; }
  void markup(skiff::web::Markup& m) {
    m.attr("id", spec.id);
    m.attr("type", "range");
    m.attr("min", std::to_string(spec.low));
    m.attr("max", std::to_string(spec.high));
    m.attr("aria-label", spec.label);
    m.value(std::to_string(shown.value));
    m.listen("input");
  }
  bool accept(Input, std::string_view value) {
    auto n = number_of<int>(value);
    if (!n)
      return false;
    pending = spec.change(*n);
    return true;
  }
  bool accept(Down, std::string_view) { return false; }
  bool accept(Move, std::string_view) { return false; }
  bool accept(Release, std::string_view) { return false; }
  bool onDom(skiff::web::Part, std::string_view name, std::string_view value) {
    auto event = event_of(name);
    return event && std::visit([&](auto e) { return accept(e, value); }, *event);
  }
  Command onPress() const { return pending; }
};
struct Position {
  float x, y;
};
std::optional<Position> position_of(std::string_view s) {
  auto comma = s.find(',');
  if (comma == s.npos)
    return {};
  auto x = number_of<float>(s.substr(0, comma));
  // Skiff's canvas events carry x,y,button. Pointer moves can have button -1.
  auto tail = s.substr(comma + 1);
  auto sep = tail.find(',');
  if (sep == tail.npos)
    return {};
  auto y = number_of<float>(tail.substr(0, sep));
  auto button = number_of<int>(tail.substr(sep + 1));
  if (!x || !y || !button)
    return {};
  return Position{*x, *y};
}
template <> struct Element<ViewportSpec> : skiff::web::Node {
  using Out = skiff::model::Types<Command>;
  ViewportSpec spec;
  Drag pending{};
  std::optional<Position> last;
  explicit Element(ViewportSpec s) : spec(s) {}
  static constexpr std::string_view tag() { return "canvas"; }
  void read(const Editor&) {}
  void markup(skiff::web::Markup& m) {
    m.attr("id", spec.id);
    m.attr("width", std::to_string(width));
    m.attr("height", std::to_string(height));
    m.attr("aria-label", spec.label);
    for (auto name : {"pointerdown", "pointermove", "pointerup", "pointercancel", "pointerleave"})
      m.listen(name);
  }
  bool accept(Down, std::string_view text) {
    last = position_of(text);
    pending = {};
    return last.has_value();
  }
  bool accept(Move, std::string_view text) {
#ifdef IB_DESKTOP
    return false;
#else
    if (!last)
      return false;
    auto p = position_of(text);
    if (!p)
      return false;
    pending = {(p->x - last->x) * 280.f / std::max(1, viewport_width()), (p->y - last->y) * .35f};
    last = p;
    return true;
#endif
  }
  bool accept(Release, std::string_view) {
    last.reset();
    return false;
  }
  bool accept(Input, std::string_view) { return false; }
  bool onDom(skiff::web::Part, std::string_view name, std::string_view value) {
    auto event = event_of(name);
    return event && std::visit([&](auto e) { return accept(e, value); }, *event);
  }
  Command onPress() const { return {pending}; }
};
template <class Spec> struct Leaf {
  Spec spec;
  auto on(OnPage) const { return Element<Spec>(spec); }
#ifdef IB_DESKTOP
  auto on(OnScene) const { return Native<Spec>(spec); }
#endif
};
template <class Spec> auto item(Spec spec) {
  return bound<Editor>(Leaf<Spec>{spec});
}
auto edit(Command c) {
  return model::over<Editor>([c](Editor e) {
    e.apply(c);
    return e;
  });
}
auto page() {
  auto button = [](const char* id, const char* name, Button a) { return item(ButtonSpec{id, name, a}); };
  auto label = [](const char* id, const char* name, Caption a = Caption::text) { return item(LabelSpec{id, name, a}); };
  auto slider = [](const char* id, const char* name, Slider a, int lo, int hi) {
    return item(RangeSpec{id, name, a, lo, hi});
  };
  using enum Button;
  using enum Caption;
  using enum Slider;
  return state<Editor>(
      handlers(handle<Command>([](const Command& c) { return edit(c); })),
      column(panel(),
             row(strip(), label("brand", "INBETWEEN"), label("shot", "02   /   ELBOW FLEXION"), label("fps", "24 fps")),
             item(ViewportSpec{"stage", "Arm preview. Drag to orbit the camera."}),
             row(strip(), button("prev", "−1", prev), button("play", "Play", play), button("next", "+1", next),
                 slider("frame", "Frame", Slider::time, 0, frames - 1), label("counter", "", counter)),
             row(strip(), label("joint", "Elbow"), slider("bend", "Elbow flexion", bend, 0, 135),
                 label("angle", "", Caption::angle), button("ink", "Outline", ink), button("bones", "Bones", bones),
                 button("wire", "Mesh", wire)),
             row(strip(), label("view", "Yaw"), slider("yaw", "Camera yaw", yaw, -180, 180),
                 label("degrees", "", degrees), label("tilt", "Pitch"), slider("pitch", "Camera pitch", pitch, -65, 65),
                 label("elevation", "", elevation), button("turn", "Orbit", turn), button("home", "Reset", home),
                 button("loop", "360° loop", orbit_keys)),
             row(strip(), label("keys", "Track"), button("joint-track", "Elbow", joint_track),
                 button("view-track", "Camera", view_track), button("earlier", "Prev key", earlier),
                 button("later", "Next key", later), label("count", "", count)),
             row(strip(), label("key", "Key"), button("add", "Set key", add), button("drop", "Remove", drop),
                 button("clear", "Clear track", clear), label("outgoing", "To next key"),
                 button("curve", "Curve", curve)),
             Text(hint)));
}
struct Hooks {
  std::optional<Editor> previous;
  PlaybackClock clock;
#ifndef IB_DESKTOP
  Preview preview;
  template <class M> void start(M&) { install_keyboard(); }
#endif
  template <class M> void frame(M& m, double seconds) {
    const auto& e = *m.template look<Editor>();
    const auto steps = clock.advance(seconds, e.playing || e.orbit);
    if (steps)
      (void)m.apply(model::over<Editor>([steps](Editor x) {
        x.advance(steps);
        return x;
      }));
    const auto& now = *m.template look<Editor>();
#ifndef IB_DESKTOP
    if (!previous || *previous != now)
      show_pixels(preview.pixels(now).rgba.data());
#endif
    previous = now;
  }
};
} // namespace ib
