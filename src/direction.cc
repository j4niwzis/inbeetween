// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.direction;
import std;
export import inbetween.topology;
export import inbetween.expression;
export import inbetween.frame;
export import inbetween.illustration;

export namespace ib::direction {
using drape::Style;
using illustration::Camera;

struct Clip {
  int first, last, fps;
};
struct Clock {
  int hz;
};
struct Degrees {
  double value;
};
struct Curve {
  int begin, end;
  double from, to;
};
struct Eyelids {
  Curve curve;
};
struct Orbit {
  Curve curve;
};
struct Folds {
  Style style;
};
template <class Id> struct Cast {};
template <class Id> struct Wardrobe {};

consteval Clip animation(int first, int last, int fps) {
  if (first < 0 || last < first || last == std::numeric_limits<int>::max() || fps <= 0)
    throw "Invalid clip or frame rate";
  return {first, last, fps};
}
consteval Clock simulation(int hz) {
  if (hz <= 0)
    throw "Invalid cloth clock";
  return {hz};
}
consteval Eyelids eyelids(int begin, int end, double from, double to) {
  if (begin < 0 || end <= begin || !(from >= 0 && from <= 1 && to >= 0 && to <= 1))
    throw "Invalid lid curve";
  return {{begin, end, from, to}};
}
consteval Folds folds(Style s = {}) {
  if (!(s.strength >= 0 && s.strength <= 1 && s.cuff_radius > 0 && s.cuff_radius < .3 && s.cuff_strength >= 0 &&
        s.cuff_strength <= 1 && s.cuff_lift >= -.1 && s.cuff_lift <= .2 && s.clearance >= 0 &&
        s.clearance <= std::numeric_limits<double>::max()))
    throw "Invalid fold settings";
  return {s};
}
template <class Id> struct Garment {
  Clock clock;
  Folds folds;
};
template <class Id> consteval auto garment(Clock clock, Folds shape) {
  return Garment<Id>{clock, shape};
}
template <class Actor, class Suit> struct Subject {
  using ActorId = Actor;
  using SuitId = Suit;
  Clip clip;
  Eyelids lids;
  Garment<Suit> clothes;
};
template <class Id, class Suit> consteval auto character(Clip clip, Eyelids lids, Garment<Suit> clothes) {
  if (clip.fps <= 0 || clothes.clock.hz <= 0 || clothes.clock.hz % clip.fps)
    throw "Each image must fall on a simulation tick";
  return Subject<Id, Suit>{clip, lids, clothes};
}
template <class Id> struct Lens {};
template <class Id> struct View {
  Camera setup;
  Curve motion{};
};
consteval Orbit orbit(int begin, int end, Degrees from, Degrees to) {
  if (begin < 0 || end <= begin || !(from.value >= -360 && from.value <= 360 && to.value >= -360 && to.value <= 360))
    throw "Invalid orbit";
  return {{begin, end, from.value, to.value}};
}
template <class Id> consteval auto camera(Orbit arc, bool portrait = false) {
  return View<Id>{{arc.curve.from, portrait}, arc.curve};
}
template <class Id> consteval auto camera(Degrees azimuth, bool portrait = false) {
  if (!(azimuth.value >= -360 && azimuth.value <= 360))
    throw "Invalid camera angle";
  return View<Id>{{azimuth.value, portrait}};
}
template <class Subject, class... Id> struct Shot {
  Subject subject;
  std::tuple<View<Id>...> views;
  template <class Key> constexpr Camera view() const { return std::get<View<Key>>(views).setup; }
};
template <class Subject, class... Id> consteval auto scene(Subject subject, View<Id>... views) {
  static_assert(sizeof...(Id) > 0, "Select at least one camera");
  using Names = graph::Plan<Inputs<From<Lens<Id>{}, Camera>...>>;
  static_assert(Names::layout.status == graph::Error::none, "Repeated camera");
  return Shot<Subject, Id...>{subject, {views...}};
}
// A cut that only needs one view has no nodes or pixel buffers for other cameras.
template <class... Id, class Shot> consteval auto select(const Shot& shot) {
  return scene(shot.subject, std::get<View<Id>>(shot.views)...);
}

enum class Stage { time, source, style, override_pose, pose, cloth, actor, garment, lighting, lid, basis };
template <class Id> struct Image {};
struct Fit {
  illustration::Sample sample;
  drape::Legs legs;
};

namespace detail {
constexpr double difference(double a, double b) {
  return a - b;
}
constexpr double ease(int k, double begin, double duration, double from, double span) {
  double t = std::clamp((k - begin) / duration, 0., 1.);
  return from + span * (t * t * (3 - 2 * t));
}
using Time = From<Stage::time, int>;
consteval auto curve(Curve c) {
  expr::Builder<Inputs<Time>, expr::Operations<difference, ease>, 3> b;
  auto start = b.constant(double(c.begin)), base = b.constant(c.from);
  auto duration = b.call<difference>(b.constant(double(c.end)), start);
  auto span = b.call<difference>(b.constant(c.to), base);
  return b.finish(b.call<ease>(b.input<Stage::time>(), start, duration, base, span));
}
template <auto& Story> inline constexpr auto lid_plan = curve(Story.subject.lids.curve);
template <auto& Story, class Id> inline constexpr auto path = std::get<View<Id>>(Story.views).motion;
template <auto& Story, class Id> inline constexpr auto orbit_plan = curve(path<Story, Id>);
// A static camera has no motion program. The editable angle offsets an authored path.
template <auto& Story, class Id> constexpr Camera at(Camera setup, int k) {
  constexpr auto motion = path<Story, Id>;
  if constexpr (motion.end > motion.begin)
    setup.azimuth += expr::Executor<orbit_plan<Story, Id>>::run({k}) - motion.from;
  return setup;
}
template <auto& Story> constexpr double eyelid(Time k) {
  return expr::Executor<lid_plan<Story>>::run(k);
}

template <auto& Story> using SubjectOf = std::remove_cvref_t<decltype(Story.subject)>;
template <auto& Story> using Model = From<Cast<typename SubjectOf<Story>::ActorId>{}, const illustration::Take*>;
using Override = From<Stage::override_pose, std::shared_ptr<const illustration::Action>>;
using Pose = From<Stage::pose, illustration::Action>;
template <auto& Story>
using Guides = From<Wardrobe<typename SubjectOf<Story>::SuitId>{}, std::shared_ptr<const drape::Patterns>>;
using Settings = From<Stage::style, Style>;
struct Prepared {
  Fit fit;
  std::shared_ptr<const drape::Drape> topology;
};
using Cloth = From<Stage::cloth, std::shared_ptr<const Prepared>>;
using Actor = From<Stage::actor, illustration::Character>;
using Garment = From<Stage::garment, drape::Drawing>;
struct Light {
  drape::Scalars exposure;
  drape::Points upper, lower;
};
using Lighting = From<Stage::lighting, Light>;
using Lid = From<Stage::lid, double>;

// The solver owns its clock. A camera edit never reads the solver or advances a stream.
template <class Feed> struct Source {
  Feed feed;
  std::shared_ptr<const drape::Drape> drape;
  std::shared_ptr<const Prepared> previous;
  int last = -1;
  std::vector<float> panels;
  explicit Source(Feed input) : feed(std::move(input)) {}
  std::shared_ptr<const Prepared> read(int k) {
    // A failed downstream node invalidates the frame arena. Retrying must not
    // consume the next sample from a forward-only stream.
    if (previous && k == last)
      return previous;
    auto fit = feed.read(k);
    if (!drape) {
      panels = fit.sample.panels;
      drape = std::make_shared<const drape::Drape>(fit.sample.cloth, panels);
    }
    drape::require(fit.sample.panels == panels, "Panel tags changed");
    previous = std::make_shared<const Prepared>(Prepared{std::move(fit), drape});
    last = k;
    return previous;
  }
};
template <class Feed> using Input = From<Stage::source, Source<Feed>*>;
template <class Feed> std::shared_ptr<const Prepared> solve(Input<Feed> source, Time time) {
  return source.value->read(time.value);
}
template <auto& Story> illustration::Action sample_pose(Model<Story> model, Time time, Override edit) {
  return edit.value ? *edit.value : model.value->at(time.value);
}
template <auto& Story> illustration::Character skin(Model<Story> model, Pose pose, Time time, Cloth cloth) {
  return illustration::pose_actor(model.value->model, pose.value, time.value, cloth.value->fit.sample.cloth.points);
}
// The feed supplies the panel topology on its first successful read. Retain the
// three fields per player, independently of moving points, pose and cameras.
struct FoldBasis {
  std::shared_ptr<const drape::Drape> topology;
  std::shared_ptr<const drape::Patterns> patterns;
  double strength{};
  drape::Fields fields;
};
using Basis = From<Stage::basis, FoldBasis>;
template <auto& Story> void prepare(FoldBasis& out, Cloth state, Guides<Story> guides, Settings style) {
  const auto& topology = state.value->topology;
  double strength = style.value.strength;
  if (out.topology == topology && out.patterns == guides.value && out.strength == strength)
    return;
  out = {topology, guides.value, strength, topology->prepare(*guides.value, strength)};
}
inline drape::Drawing fit(Cloth state, Actor actor, Basis basis, Settings style) {
  auto& [sample, legs] = state.value->fit;
  return state.value->topology->evaluate_prepared(sample.cloth, sample.body, actor.value.mesh, legs, basis.value.fields,
                                                  style.value);
}
inline Light illuminate(Actor actor, Cloth state, Garment garment) {
  auto& lower = state.value->fit.sample.body;
  auto& upper = actor.value.mesh;
  return {illustration::exposure(*state.value->topology, actor.value, lower, garment.value),
          drape::normals(upper.points, upper.faces), drape::normals(lower.points, lower.faces)};
}
template <class Id> using Viewport = From<Lens<Id>{}, Camera>;
template <auto& Story, class Id>
illustration::Pixels render(Model<Story> model, Actor actor, Cloth cloth, Garment garment, Lighting light, Lid lid,
                            Viewport<Id> lens) {
  auto& l = light.value;
  return illustration::Scene::render(
      model.value->model,
      {actor.value, cloth.value->fit.sample.body, garment.value, l.exposure, l.upper, l.lower, lid.value}, lens.value);
}
template <auto& Story, class Feed, class... Id>
using Graph = FrameGraph<
    Inputs<Time, Model<Story>, Input<Feed>, Override, Guides<Story>, Settings, Viewport<Id>...>,
    Store<Node<Stage::pose, sample_pose<Story>>, Lifetime::retain>,
    Store<Node<Stage::cloth, solve<Feed>>, Lifetime::retain>, Store<Node<Stage::actor, skin<Story>>, Lifetime::retain>,
    Store<Node<Stage::basis, prepare<Story>>, Lifetime::retain>, Store<Node<Stage::garment, fit>, Lifetime::retain>,
    Store<Node<Stage::lighting, illuminate>, Lifetime::retain>,
    Store<Node<Stage::lid, eyelid<Story>>, Lifetime::retain>, Node<Image<Id>{}, render<Story, Id>>...>;
} // namespace detail

template <auto& Story, class Feed, class... Id> class Player {
  using Graph = detail::Graph<Story, Feed, Id...>;
  illustration::Take take;
  detail::Source<Feed> source;
  std::shared_ptr<const drape::Patterns> guides;
  std::shared_ptr<const illustration::Action> edit;
  std::tuple<View<Id>...> cameras = Story.views;
  Graph graph;

 public:
  Style style = Story.subject.clothes.folds.style;
  static constexpr auto& layout = Graph::layout;
  Player(illustration::Take model, Feed feed, drape::Patterns patterns)
      : take(std::move(model)), source(std::move(feed)),
        guides(std::make_shared<const drape::Patterns>(std::move(patterns))) {
    take.at(Story.subject.clip.first);
    take.at(Story.subject.clip.last);
  }
  Player(const Player&) = delete;
  Player& operator=(const Player&) = delete;
  template <class Key> Camera& camera() { return std::get<View<Key>>(cameras).setup; }
  void patterns(drape::Patterns next) { guides = std::make_shared<const drape::Patterns>(std::move(next)); }
  void pose(illustration::Action value) { edit = std::make_shared<const illustration::Action>(std::move(value)); }
  void follow_track() { edit.reset(); }
  void evaluate(int k) {
    constexpr auto clip = Story.subject.clip;
    drape::require(k >= clip.first && k <= clip.last, "Frame outside authored clip");
    graph.evaluate({k}, {&take}, {&source}, {edit}, {guides}, {style},
                   detail::Viewport<Id>{detail::at<Story, Id>(camera<Id>(), k)}...);
  }
  template <class Key> const illustration::Pixels& pixels() const { return graph.template get<Image<Key>{}>(); }
  const drape::Drawing& garment() const { return graph.template get<Stage::garment>(); }
  template <auto Node> auto revision() const { return graph.template revision<Node>(); }
};

// Keep the authored tree alongside the lowered plan for inspection and editing.
template <auto& Story, class... Id> struct Plan {
  static constexpr auto& tree = Story;
  static constexpr auto& eyelid = detail::lid_plan<Story>;
  static constexpr auto views = sizeof...(Id);
  template <class Key> static constexpr Camera camera_at(int k) {
    return detail::at<Story, Key>(Story.template view<Key>(), k);
  }
  template <class Feed> static consteval auto layout() { return detail::Graph<Story, Feed, Id...>::layout; }
  template <class Feed> auto bind(illustration::Take take, Feed feed, drape::Patterns patterns) const {
    return Player<Story, Feed, Id...>(std::move(take), std::move(feed), std::move(patterns));
  }
};
#include "ensemble.inc"

template <auto& Story> consteval auto compile() {
  if constexpr (requires { Story.parts; })
    return EnsemblePlan<Story>{};
  else
    return []<class Subject, class... Id>(const Shot<Subject, Id...>&) { return Plan<Story, Id...>{}; }(Story);
}
} // namespace ib::direction
