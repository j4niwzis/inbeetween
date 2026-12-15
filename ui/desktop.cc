// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.desktop;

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
    const auto& e = *App::model().look<Editor>();
    return e.playing || e.orbit;
  }
  void after_event() {
    const bool active = running();
    Base::after_event();
    if (active != running()) {
      App::hooks().clock.reset(now());
    }
  }
  void before_frame() {
    App::hooks().frame(App::model(), now());
    Base::before_frame();
  }
  double wake_in() const {
    if (!running())
      return std::numeric_limits<double>::infinity();
    auto& h = App::hooks();
    return h.clock.delay_ms(now());
  }
};

struct CheckScene {};
struct OpenWindow {
  const char* fonts;
};
using Launch = std::variant<OpenWindow, CheckScene>;
Launch launch_of(int argc, char** argv) {
  struct Entry {
    std::string_view flag;
    Launch action;
  };
  static constexpr std::array flags{Entry{"--check-scene", CheckScene{}}};
  if (argc == 2) {
    auto it = std::ranges::find(flags, std::string_view(argv[1]), &Entry::flag);
    if (it != flags.end())
      return it->action;
  }
  return OpenWindow{argc > 1 ? argv[1] : nullptr};
}
int run(Window& window, CheckScene) {
  return check_scene(window);
}
int run(Window& window, OpenWindow open) {
  skiff::platform::window::options how;
  how.title = "Inbetween 02";
  how.width = 1024;
  how.height = 850;
  if (open.fonts)
    how.fonts = open.fonts;
  const skiff::platform::events::kinds events;
  return skiff::platform::window::run(window, how, events);
}
export int desktop_main(int argc, char** argv) {
  auto launch = launch_of(argc, argv);
  App::begin();
  Window window;
  return std::visit([&](auto mode) { return run(window, mode); }, launch);
}
} // namespace ib
