export module inbetween.page;
import std;
import skiff.app;
import inbetween.arm;
import inbetween.editor;
import inbetween.controls;
#ifdef IB_DESKTOP
import inbetween.scene;
#else
extern "C" void show_pixels(const std::uint8_t *);
extern "C" void install_keyboard();
extern "C" int viewport_width();
#endif

export namespace ib {
using namespace skiff::ui;
#ifndef IB_DESKTOP
inline constexpr auto hint = "Drag to orbit. Press Space to play or pause and the arrow keys to step through frames.";
inline Look panel() {
  return vbox(14);
}
inline Look strip() {
  return hbox(10);
}
#endif
// A custom page leaf. Skiff handles event delivery and model observation.
template <Kind K> struct Element : skiff::web::Node {
  using Out = skiff::model::Types<Command>;
  Spec spec;
  Fields shown;
  Command pending{Action::none};
  bool dragging = false;
  float x = 0, y = 0;
  explicit Element(Spec s) : spec(s), shown(s.evaluate(Editor{})) {}
  static constexpr std::string_view tag() {
    if constexpr (K == Kind::range) return "input";
    if constexpr (K == Kind::button) return "button";
    if constexpr (K == Kind::viewport) return "canvas";
    return "span";
  }
  void read(const Editor &e) {
    Fields fresh = spec.evaluate(e);
    if (fresh != shown) {
      shown = std::move(fresh);
      markDirty();
    }
  }
  void markup(skiff::web::Markup &m) {
    m.attr("id", spec.id);
    if constexpr (K == Kind::range) {
      m.attr("type", "range");
      m.attr("min", std::to_string(spec.low));
      m.attr("max", std::to_string(spec.high));
      m.attr("aria-label", spec.label);
      m.value(std::to_string(shown.value));
      m.listen("input");
    } else if constexpr (K == Kind::viewport) {
      m.attr("width", "960");
      m.attr("height", "640");
      m.attr("aria-label", spec.label);
      for (auto name : {"pointerdown", "pointermove", "pointerup", "pointercancel", "pointerleave"})
        m.listen(name);
    } else {
      m.text(shown.text);
      if constexpr (K == Kind::button) {
        m.attr("type", "button");
        m.listen("click");
        if (shown.disabled) m.attr("disabled", "disabled");
        if (shown.pressed >= 0) m.attr("aria-pressed", shown.pressed ? "true" : "false");
      }
    }
  }
  bool onDom(skiff::web::Part, std::string_view event, std::string_view value) {
    pending = {spec.action};
    if constexpr (K == Kind::button) return event == "click" && !shown.disabled;
    if constexpr (K == Kind::range) {
      int n = 0;
      auto [p, err] = std::from_chars(value.data(), value.data() + value.size(), n);
      if (event != "input" || err != std::errc{} || p != value.data() + value.size()) return false;
      pending.x = float(std::clamp(n, spec.low, spec.high));
      return true;
    }
    if constexpr (K == Kind::viewport) {
      if (event != "pointerdown" && event != "pointermove") {
        dragging = false;
        return false;
      }
      if (event == "pointermove" && !dragging) return false;
#ifdef IB_DESKTOP
      return false; // Page type required for ModelOf. Only OnScene is mounted.
#else
      float a = 0, b = 0;
      const auto s = std::string(value);
      if (std::sscanf(s.c_str(), "%f,%f", &a, &b) != 2) return false;
      if (event == "pointerdown") {
        dragging = true;
        x = a;
        y = b;
      }
      pending = {Action::drag, (a - x) * 280.f / std::max(1, viewport_width()), (b - y) * .35f};
      x = a;
      y = b;
      return true;
#endif
    }
    return false;
  }
  Command onPress() const { return pending; }
};
template <Kind K> struct Leaf {
  Spec spec;
  auto on(OnPage) const { return Element<K>(spec); }
#ifdef IB_DESKTOP
  auto on(OnScene) const { return Native<K>(spec); }
#endif
};
template <Kind K> auto item(Spec spec) {
  return bound<Editor>(Leaf<K>{spec});
}
auto edit(Command c) {
  return model::over<Editor>([c](Editor e) {
    e.apply(c);
    return e;
  });
}
auto page() {
  auto button = [](const char *id, const char *name, Action a) { return item<Kind::button>({id, name, a}); };
  auto label = [](const char *id, const char *name, Action a = Action::none) {
    return item<Kind::label>({id, name, a});
  };
  auto slider = [](const char *id, const char *name, Action a, int lo, int hi) {
    return item<Kind::range>({id, name, a, lo, hi});
  };
  using enum Action;
  return state<Editor>(
      handlers(handle<Command>([](const Command &c) { return edit(c); })),
      column(panel(),
             row(strip(), label("brand", "INBETWEEN"), label("shot", "02   /   ELBOW FLEXION"), label("fps", "24 fps")),
             item<Kind::viewport>({"stage", "Arm preview. Drag to orbit the camera.", drag}),
             row(strip(), button("prev", "−1", prev), button("play", "Play", play), button("next", "+1", next),
                 slider("frame", "Frame", time, 0, 95), label("counter", "", counter)),
             row(strip(), label("joint", "Elbow"), slider("bend", "Elbow flexion", bend, 0, 135),
                 label("angle", "", angleLabel), button("ink", "Outline", ink), button("bones", "Bones", bones),
                 button("wire", "Mesh", wire)),
             row(strip(), label("keys", "Keys"), button("add", "Set key", add), button("drop", "Remove", drop),
                 button("clear", "Clear all", clear), label("count", "", count)),
             row(strip(), label("view", "Camera"), slider("yaw", "Camera yaw", yaw, -180, 180),
                 label("degrees", "", degrees), button("turn", "Orbit", turn), button("home", "Reset", home)),
             Text(hint)));
}
struct Hooks {
  std::optional<Editor> previous;
  double last = 0, credit = 0;
#ifndef IB_DESKTOP
  template <class M> void start(M &) { install_keyboard(); }
#endif
  template <class M> void frame(M &m, double seconds) {
    const auto &e = *m.template look<Editor>();
    if (previous && (e.playing || e.orbit)) {
      credit += std::clamp(seconds - last, 0., .25) * 24;
      // Suppress rounding noise when the clock lands exactly on a frame.
      int steps = int(credit + 1e-8);
      credit -= steps;
      if (steps)
        (void)m.apply(model::over<Editor>([steps](Editor x) {
          x.advance(steps);
          return x;
        }));
    } else
      credit = 0;
    last = seconds;
    const auto &now = *m.template look<Editor>();
#ifndef IB_DESKTOP
    if (!previous || *previous != now) show_pixels(pixels(now).rgba.data());
#endif
    previous = now;
  }
};
} // namespace ib
