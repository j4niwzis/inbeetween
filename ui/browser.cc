#include <emscripten.h>
#include <emscripten/html5.h>
#include <skiff/app.h>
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
extern "C" void keyboard(int code);
extern "C" void install_keyboard() {
  emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, false,
                                  [](int, const EmscriptenKeyboardEvent *e, void *) {
                                    if (e->altKey || e->ctrlKey || e->metaKey) return false;
                                    const int focus = focused_widget();
                                    if (focus == 1) return false;
                                    if (!std::strcmp(e->code, "Space") && !focus)
                                      keyboard(0);
                                    else if (!std::strcmp(e->key, "ArrowRight"))
                                      keyboard(1);
                                    else if (!std::strcmp(e->key, "ArrowLeft"))
                                      keyboard(-1);
                                    else
                                      return false;
                                    return true;
                                  });
}
SKIFF_APP(ib::page, ib::Hooks)
extern "C" void keyboard(int code) {
  using enum ib::Action;
  (void)skiff_app_t::model().apply(ib::edit({code == 0 ? play : code < 0 ? prev : next}));
  skiff_app_t::settle();
}
