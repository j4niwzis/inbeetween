// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.sewn_action;
import std;
export import inbetween.direction;
import inbetween.trousers;

export namespace ib::direction {
// One solver per player. Retain the settled initial state for deterministic backward seeks.
class SewnAction {
  using Solver = Simulation<trousers::Track>;
  Clip clip;
  Clock clock;
  trousers::Control control;
  std::optional<trousers::Track> seed;
  std::unique_ptr<Solver> simulation;

  static drape::V joint(trousers::Vector v) { return {v.x, v.y, v.z}; }
  static drape::Surface surface(const auto& points, const auto& faces) {
    drape::Surface out;
    out.points.reserve(points.size());
    out.faces.reserve(faces.size());
    // Keep the original display precision at the solver boundary. Dynamics stay double precision.
    for (auto v : points)
      out.points.push_back({float(v.x), float(v.y), float(v.z)});
    for (auto [a, b, c] : faces)
      out.faces.push_back({int(a), int(b), int(c)});
    return out;
  }

 public:
  template <class Subject, class... Id>
  SewnAction(const Shot<Subject, Id...>& story, std::istream& left, std::istream& right, std::istream& axes,
             std::istream& pattern, std::istream* shoes = nullptr)
      : clip(story.subject.clip), clock(story.subject.clothes.clock),
        control(trousers::read_control(left, right, axes, pattern, shoes, clip.first, clip.last - clip.first + 1,
                                       Rate(clip.fps))) {
    drape::require(control.suit->design.cut.anatomical, "Display requires the skin pattern");
  }
  Fit read(int k) {
    drape::require(k >= clip.first && k <= clip.last, "Frame outside motion");
    if (!seed)
      seed.emplace(trousers::track(control, Rate(clock.hz)));
    auto time = frame_time({k - clip.first}, Rate(clip.fps));
    if (simulation) {
      auto current = simulation->acquire();
      if (time < current.get().time)
        simulation.reset();
    }
    if (!simulation)
      simulation = std::make_unique<Solver>(*seed);
    auto state = simulation->advance_to(time);
    auto& cloth = state.get().get<trousers::Channel::trousers>();
    auto pose = control.motion.sample(time, Interpolate<trousers::between>{}, Outside::clamp);
    auto& suit = *control.suit;
    auto body = trousers::drive(suit, pose);
    Fit result;
    for (int i = 0; i < 2; ++i) {
      auto& l = pose.legs[i];
      result.legs[i] = {joint(l.hip), joint(l.knee), joint(l.ankle)};
    }
    auto& sample = result.sample;
    sample.body = surface(body.skin.x, body.skin.faces);
    sample.cloth = surface(cloth.x, suit.cloth.surface.faces);
    for (std::size_t i = 0; i < sample.cloth.faces.size(); ++i) {
      int row = int(i / (2 * suit.design.cut.divisions) % trousers::rows);
      sample.panels.push_back(row == 0 || row == trousers::rows - 1 ? 11.f : 10.f);
    }
    return result;
  }
};
} // namespace ib::direction
