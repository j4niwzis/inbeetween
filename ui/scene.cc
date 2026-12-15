// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.scene;

import std;
import skiff.ui;
import inbetween.arm;
import inbetween.editor;
import inbetween.controls;

export namespace ib {
using namespace skiff::ui;
namespace sc = skiff::scene;
inline constexpr auto hint =
    "Click the viewport first. Press Space to play or pause and the arrow keys to step through frames.";
inline Look panel() {
  return vbox(9, {.fill = true, .padding = {14, 18, 14, 18}, .background = 0xff151e27u});
}
inline Look strip() {
  return hbox(10, {.fillX = true, .height = 36});
}

template <class> struct Native;
template <> struct Native<ButtonSpec> : skiff::widgets::SendButton<Command> {
  ButtonSpec spec;
  explicit Native(ButtonSpec s) : SendButton(s.label, Command{s.action}), spec(s) {
    const float width = s.action == ib::Button::prev || s.action == ib::Button::next   ? 48
                        : s.action == ib::Button::add || s.action == ib::Button::clear ? 124
                                                                                       : 96;
    apply({.width = width, .height = 36});
  }
  void read(const Editor& e) {
    auto v = spec.evaluate(e);
    setLabel(std::move(v.text));
    setPrimary(v.pressed == 1 || spec.action == ib::Button::play);
    setEnabled(!v.disabled);
  }
};
struct SetValue {
  using Answer = Command;
  RangeSpec spec;
  Command operator()(float fraction) const {
    return spec.change(int(std::round(spec.low + std::clamp(fraction, 0.f, 1.f) * (spec.high - spec.low))));
  }
};
template <> struct Native<RangeSpec> : skiff::widgets::SliderBar<SetValue> {
  using Base = skiff::widgets::SliderBar<SetValue>;
  using Out = skiff::model::Types<Command>;
  RangeSpec spec;
  explicit Native(RangeSpec s) : Base(SetValue{s}), spec(s) {
    // Distribute the space left by the buttons and labels.
    apply({.width = 1, .height = 36, .relativeSize = sc::axes::kNone, .grow = sc::axes::kX});
  }
  void read(const Editor& e) { setFraction(float(spec.evaluate(e).value - spec.low) / (spec.high - spec.low)); }
  using Base::onKey;
  void onKey(sc::phase::target, const sc::key::down& key, sc::Reply& reply) {
    if (key.key == sc::keys::kLeft || key.key == sc::keys::kRight) {
      follow(std::clamp(fraction() + (key.key == sc::keys::kLeft ? -1.f : 1.f) / (spec.high - spec.low), 0.f, 1.f));
      reply.handle();
    }
  }
};
template <> struct Native<LabelSpec> : skiff::nodes::Text {
  LabelSpec spec;
  explicit Native(LabelSpec s) : skiff::nodes::Text(s.label, 16, 0xffdbe9f0u), spec(s) {}
  void read(const Editor& e) { setText(spec.evaluate(e).text); }
};
struct ImageSource {
  skia::Sp<skia::SkImage> frame;
  const auto* operator()() const { return &frame; }
};
template <> struct Native<ViewportSpec> : skiff::nodes::Image<ImageSource> {
  using Base = skiff::nodes::Image<ImageSource>;
  using Out = skiff::model::Types<Command>;
  std::optional<Editor> shown;
  Preview preview;

  Command pending{};
  bool dragging = false;
  float x = 0, y = 0;
  explicit Native(ViewportSpec) : Base(ImageSource{}, skiff::nodes::fit::contain{}) {
    apply({.fillX = true, .height = 1, .grow = sc::axes::kY, .background = 0xff202c38u});
  }
  void read(const Editor& e) {
    if (shown && *shown == e)
      return;
    // The rasterizer reuses one scratch buffer. Keep an immutable copy
    // while Skia may still replay the previous frame on worker threads.
    setSource(ImageSource{skia::imageFromRGBA(width, height, preview.pixels(e).rgba.data())});
    shown = e;
    markDamaged();
  }
  skia::SkRect area() const {
    auto b = fState.fBounds;
    float w = std::max(0.f, std::min(b.width(), 1.5f * b.height()));
    return skia::SkRect::MakeXYWH(b.centerX() - w / 2, b.centerY() - w / 3, w, w * 2 / 3);
  }
  bool acceptsInput() const { return true; }
  bool takesFocusOnPress() const { return true; }
  Command onPress() const { return pending; }
  void emit(Command c) {
    pending = c;
    sc::pressLater(fState);
  }
  using Base::onKey;
  void onKey(sc::phase::target, const sc::key::down& key, sc::Reply& reply) {
    if (key.key == sc::keys::kLeft)
      emit({ib::Button::prev});
    else if (key.key == sc::keys::kRight)
      emit({ib::Button::next});
    else if (key.key == sc::keys::kSpace) {
      if (!key.repeat)
        emit({ib::Button::play});
    } else
      return;
    reply.handle();
  }
  using Base::onPointer;
  void onPointer(sc::phase::target, const sc::pointer::down& p, sc::PointerReply& r) {
    dragging = true;
    x = p.x;
    y = p.y;
    r.capturePointer();
    r.requestFocus();
    r.handle();
  }
  void onPointer(sc::phase::target, const sc::pointer::move& p, sc::PointerReply& r) {
    if (!dragging)
      return;
    emit({Drag{(p.x - x) * 280.f / std::max(1.f, area().width()), (p.y - y) * .35f}});
    x = p.x;
    y = p.y;
    r.handle();
  }
  void stop(sc::PointerReply& r) {
    if (dragging) {
      dragging = false;
      r.releasePointer();
      r.handle();
    }
  }
  void onPointer(sc::phase::target, const sc::pointer::up&, sc::PointerReply& r) { stop(r); }
  void onPointer(sc::phase::target, const sc::pointer::cancel&, sc::PointerReply& r) { stop(r); }
};
} // namespace ib
