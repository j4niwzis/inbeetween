import std;
import skiff.app.window;
import skiff.platform.window;
import skiff.platform.events;
import inbetween.editor;
import inbetween.page;
import inbetween.test.scene;
// The framework's stock window settles events but does not advance Hooks.
// Supply the next wake-up in milliseconds, including time spent presenting.
namespace ib {
using App = skiff::app::App<&page, Hooks>;
struct Window : skiff::app::window::Program<App> {
  using Base = skiff::app::window::Program<App>;
  using Clock = std::chrono::steady_clock;
  Clock::time_point epoch = Clock::now();
  double now() const { return std::chrono::duration<double>(Clock::now() - epoch).count(); }
  bool running() const {
    const auto &e = *App::model().look<Editor>();
    return e.playing || e.orbit;
  }
  void after_event() {
    const bool active = running();
    Base::after_event();
    if (active != running()) {
      App::hooks().last = now();
      App::hooks().credit = 0;
    }
  }
  void before_frame() {
    App::hooks().frame(App::model(), now());
    Base::before_frame();
  }
  double wake_in() const {
    if (!running()) return std::numeric_limits<double>::infinity();
    auto &h = App::hooks();
    return std::max(0., 1000. * ((1. - h.credit) / 24. - (now() - h.last)));
  }
};
} // namespace ib

int main(int argc, char **argv) {
  ib::App::begin();
  ib::Window window;
  if (argc == 2 && std::string_view(argv[1]) == "--check-scene") return ib::checkScene(window);
  skiff::platform::window::options how;
  how.title = "Inbetween 02";
  how.width = 1024;
  how.height = 850;
  if (argc > 1) how.fonts = argv[1];
  const skiff::platform::events::kinds events;
  return skiff::platform::window::run(window, how, events);
}
