// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.hair_action;
import std;
export import inbetween.direction;
export import inbetween.hair;

export namespace ib::direction {
// Sample the same rig curve as the performance at solver instants, including
// the frames skipped during a seek. The player alone owns the mutable history.
template <auto Id, auto& Groom, auto& Sample> class HairAction {
  using Track = hair::Track<Id, Sample>;
  using Solver = Simulation<Track>;
  std::optional<Track> seed;
  std::unique_ptr<Solver> solver;

 public:
  hair::Surface locks;
  template <auto& Story, std::size_t I> static void read(HairAction& out, FrameTime frame) {
    constexpr auto part = std::get<I>(Story.parts);
    constexpr auto clip = part.interval();
    if (frame.value < clip.first || frame.value > clip.last) {
      out.locks.clear();
      return;
    }
    constexpr auto start = frame_time({clip.first}, Rate(clip.fps));
    auto t = frame_time({frame.value - clip.first}, Rate(clip.fps));
    if (!out.seed)
      out.seed.emplace(hair::track<Id, Sample>(Groom(), Rate(part.clock.hz), start));
    if (out.solver) {
      auto current = out.solver->acquire();
      if (t < current.get().time)
        out.solver.reset();
    }
    if (!out.solver)
      out.solver = std::make_unique<Solver>(*out.seed);
    auto state = out.solver->advance_to(t);
    auto boundary = Sample(SceneTime{start.seconds + t.seconds});
    hair::deform(out.locks, out.seed->control.groom, state.get().template get<Id>(), boundary.skull);
  }
};
template <auto Id, auto& Groom, auto& Sample> struct HairPart {
  Clip clip;
  Clock clock;
  constexpr Clip interval() const { return clip; }
  template <auto& Story, std::size_t I> using Bind = Node<Id, HairAction<Id, Groom, Sample>::template read<Story, I>>;
};
template <auto Id, auto& Groom, auto& Sample> consteval auto locks(Clip clip, Clock clock) {
  if (clip.fps <= 0 || clock.hz <= 0 || clock.hz % clip.fps != 0)
    throw "Hair steps must land on display frames";
  return HairPart<Id, Groom, Sample>{clip, clock};
}
} // namespace ib::direction
