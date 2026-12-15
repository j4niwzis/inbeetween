// SPDX-License-Identifier: AGPL-3.0-only
module;
#include <emscripten.h>
#include <emscripten/html5.h>
#include <skiff/app.h>
export module inbetween.browser;
import std;
import skiff.app;
import inbetween.editor;
import inbetween.page;
// The JS boundary is limited to browser operations missing from skiff.web.
// clang-format off
EM_JS(void, show_pixels, (const unsigned char *buf), {
  const c = document.getElementById('stage');
  const rgba = new Uint8ClampedArray(HEAPU8.buffer, buf, 960 * 640 * 4);
  c.getContext('2d', {alpha : false}).putImageData(new ImageData(rgba, 960, 640), 0, 0);
});
EM_JS(int, viewport_width, (), { return document.getElementById('stage').clientWidth; });
EM_JS(int, focused_widget, (), {
  const t = document.activeElement?.tagName;
  return t === 'INPUT' ? 1 : t === 'BUTTON' ? 2 : 0;
});
// clang-format on

using WebApp = skiff::app::App<&ib::page, ib::Hooks>;
SKIFF_APP_ENTRIES(WebApp)

namespace {
struct Shortcut {
  std::string_view name;
  ib::Button button;
};
std::optional<ib::Command> shortcut_of(std::string_view name, int focus) {
  using enum ib::Button;
  static constexpr std::array keys{Shortcut{"Space", play}, Shortcut{"ArrowRight", next}, Shortcut{"ArrowLeft", prev}};
  auto it = std::ranges::find(keys, name, &Shortcut::name);
  if (it == keys.end() || focus == 1 || (focus && it->button == play))
    return {};
  return ib::Command{it->button};
}
} // namespace
extern "C" void install_keyboard() {
  // The Emscripten DOM API requires a C callback.
  emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, false,
                                  [](int, const EmscriptenKeyboardEvent* e, void*) {
                                    if (e->altKey || e->ctrlKey || e->metaKey)
                                      return false;
                                    auto key = shortcut_of(e->code[0] ? e->code : e->key, focused_widget());
                                    if (!key)
                                      return false;
                                    (void)WebApp::model().apply(ib::edit(*key));
                                    WebApp::settle();
                                    return true;
                                  });
}
export int web_main(int argc, char** argv) {
  return WebApp::run(argc, argv);
}
