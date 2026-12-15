// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.test.scene;

import inbetween.arm;
import std;
import skiff.app;
import inbetween.editor;
import inbetween.page;

// Exercise the mounted scene and input router without a display server.
export namespace ib {
namespace sc = skiff::scene;
using App = skiff::app::App<&page, Hooks>;
template <class Window> int check_scene(Window& w) {
  skia::SkFont font;
  auto* saved = std::exchange(skiff::paint::defaultFont(), &font);
  auto& scene = w.window();
  sc::InputRouter router;
  std::array layers{sc::InputRouter::Layer{scene.handle(), false}};
  router.setLayers(layers);
  auto layout = [&] {
    w.before_frame();
    scene.update(0);
    scene.layoutIfNeeded(skia::SkRect::MakeWH(1024, 850));
  };
  auto state = [] { return *App::model().look<Editor>(); };
  auto click = [&](sc::Rect b) {
    router.pointer(sc::pointer::down{b.centerX(), b.centerY(), 1});
    w.after_event();
    router.pointer(sc::pointer::up{b.centerX(), b.centerY(), 1});
    w.after_event();
    layout();
  };
  auto press = [&](std::string_view text) {
    for (const auto& n : scene.semanticsTree())
      if (n.fLabel == text && !n.fDisabled && !n.fBounds.isEmpty()) {
        click(n.fBounds);
        return true;
      }
    return false;
  };
  auto run = [&] {
    layout();
    if (!press("Play") || !state().playing || !std::isfinite(w.wake_in()))
      return 1;
    const int before = state().frame;
    App::hooks().clock.reset(0);
    App::hooks().frame(App::model(), 2. / 24.);
    if (state().frame != wrap(before + 2))
      return 2;
    router.pointer(sc::pointer::down{330, 240, 1});
    w.after_event();
    router.pointer(sc::pointer::move{350, 270});
    w.after_event();
    router.pointer(sc::pointer::up{350, 270, 1});
    w.after_event();
    if (state().camera.yaw == 0)
      return 3;
    router.key(sc::key::down{sc::keys::kSpace});
    w.after_event();
    router.key(sc::key::up{sc::keys::kSpace});
    w.after_event();
    if (state().playing || std::isfinite(w.wake_in()))
      return 4;
    int bars = 0;
    for (const auto& n : scene.semanticsTree()) {
      if (n.fValue.empty())
        continue;
      ++bars;
      click(n.fBounds);
    }
    if (bars != 4 || state().frame != 48 || state().bend() != 68 || state().camera.yaw != 0)
      return 5;
    if (!press("Elbow") || !press("Set key") || state().elbow.sample(48) != 68 || !press("Remove") || state().count())
      return 6;
    if (!press("Orbit") || !std::isfinite(w.wake_in()) || !press("Reset") || state().orbit)
      return 7;
    if (!press("360° loop") || state().views.count() != 4 || !press("Next key") || state().frame != 72 ||
        state().camera.yaw != 90 || !press("Linear") || state().curve() != Curve::hold || !press("Clear track") ||
        state().views.count())
      return 8;
    return 0;
  };
  int result = run();
  skiff::paint::defaultFont() = saved;
  std::printf("Skiff scene test: %d\n", result);
  return result;
}
} // namespace ib
