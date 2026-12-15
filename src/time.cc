// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.time;
import std;

export namespace ib {
inline constexpr int frames = 96;
inline constexpr int fps = 24;
constexpr int wrap(int f) {
  return (f % frames + frames) % frames;
}
constexpr float phase(int f) {
  return static_cast<float>(wrap(f)) / frames;
}

// Round absolute timestamps once. Adding rounded deltas instead loses
// frames on clocks whose frequency does not divide the timeline rate.
class PlaybackClock {
  using Tick = std::chrono::duration<std::int64_t, std::ratio<1, 1'000'000'000LL * fps>>;
  static constexpr auto frame = std::chrono::duration_cast<Tick>(std::chrono::duration<int, std::ratio<1, fps>>{1});
  static Tick at(double seconds) { return std::chrono::round<Tick>(std::chrono::duration<double>(seconds)); }
  std::optional<Tick> last_;
  Tick remainder_{};

 public:
  void reset(double now) {
    last_ = at(now);
    remainder_ = Tick::zero();
  }
  int advance(double now, bool running) {
    if (!running || !last_ || at(now) < *last_) {
      reset(now);
      return 0;
    }
    const auto current = at(now);
    // A resumed tab may have missed minutes. Limit a single catch-up to six frames.
    remainder_ += std::min(current - *last_, Tick(std::chrono::milliseconds(250)));
    last_ = current;
    const auto steps = remainder_ / frame;
    remainder_ %= frame;
    return static_cast<int>(steps);
  }
  double delay_ms(double now) const {
    const auto due = last_.value_or(at(now)) + frame - remainder_;
    return std::max(0., std::chrono::duration<double, std::milli>(due - at(now)).count());
  }
};
} // namespace ib
