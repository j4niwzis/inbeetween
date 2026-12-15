// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.time;
import std;
export import inbetween.timeline;

export namespace ib {
inline constexpr int frames = 96;
inline constexpr int fps = 24;
constexpr int wrap(int f) {
  return (f % frames + frames) % frames;
}
inline constexpr Rate authored_rate{fps};
constexpr float phase_at(SceneTime time, Rate rate) {
  const auto cycles = time.seconds * (rate.hz() / Rational(frames));
  return static_cast<float>((cycles - Rational(cycles.floor())).value());
}
constexpr float phase(int f) {
  return phase_at(frame_time({f}, authored_rate), authored_rate);
}

// Round absolute timestamps once. Adding rounded deltas instead loses
// frames on clocks whose frequency does not divide the timeline rate.
class PlaybackClock {
  using Tick = std::chrono::duration<std::int64_t, std::ratio<1, 1'000'000'000LL * fps>>;
  static constexpr auto frame = std::chrono::duration_cast<Tick>(std::chrono::duration<int, std::ratio<1, fps>>{1});
  static Tick at(double seconds) {
    // Both UI hosts supply elapsed seconds since a local epoch.
    if (!(seconds >= 0 && seconds < std::chrono::duration<double>(Tick::max() - 2 * frame).count()))
      throw std::out_of_range("Invalid presentation timestamp");
    return std::chrono::round<Tick>(std::chrono::duration<double>(seconds));
  }
  std::optional<Tick> last_;
  Tick remainder_{};

 public:
  void reset(double now) {
    last_ = at(now);
    remainder_ = Tick::zero();
  }
  std::int64_t advance(double now, bool running) {
    if (!running || !last_ || at(now) < *last_) {
      reset(now);
      return 0;
    }
    const auto current = at(now);
    // A delayed callback can skip drawing, but it cannot discard elapsed scene time.
    remainder_ += current - *last_;
    last_ = current;
    const auto steps = remainder_ / frame;
    remainder_ %= frame;
    return steps;
  }
  double delay_ms(double now) const {
    const auto due = last_.value_or(at(now)) + frame - remainder_;
    return std::max(0., std::chrono::duration<double, std::milli>(due - at(now)).count());
  }
};
} // namespace ib
