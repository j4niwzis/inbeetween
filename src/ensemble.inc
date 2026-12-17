// SPDX-License-Identifier: AGPL-3.0-only
// Perspective shots use world coordinates. Span is the vertical extent at the target.
struct Perspective {
  geo::Vector pos, target;
  double span;
};
struct Tripod {
  int first;
  Perspective lens;
  geo::Vector dolly{}, pan{};
};
consteval Tripod perspective(int first, geo::Vector pos, geo::Vector target, double span,
                             geo::Vector dolly = {}, geo::Vector pan = {}) {
  return {first, {pos, target, span}, dolly, pan};
}
enum class Tracking { fixed, follow, aim };
template <class Mark> struct Framing {
  int first;
  Perspective lens;
  Tracking mode;
  Mark mark;
  geo::Vector dolly{}, pan{};

  template <class Locate> Perspective resolve(Locate locate) const {
    auto result = lens;
    if (mode != Tracking::fixed) {
      result.target = locate(mark);
      if (mode == Tracking::follow)
        result.pos = result.target + lens.pos;
    }
    if (!geo::finite(result.pos) || !geo::finite(result.target) || result.pos == result.target)
      throw std::domain_error("Invalid perspective landmark");
    return result;
  }
};
template <class Mark> consteval auto follow(int first, Mark mark, geo::Vector offset, double span) {
  return Framing<Mark>{first, {offset, {}, span}, Tracking::follow, mark};
}
template <class Mark> consteval auto aim_at(int first, Mark mark, geo::Vector position, double span) {
  return Framing<Mark>{first, {position, {}, span}, Tracking::aim, mark};
}
namespace detail {
template <class Mark> constexpr auto framing(Tripod v) {
  return Framing<Mark>{v.first, v.lens, Tracking::fixed, {}, v.dolly, v.pan};
}
template <class Mark> constexpr auto framing(Framing<Mark> v) { return v; }
constexpr bool finite(geo::Vector v) {
  constexpr auto valid = [](double x) {
    constexpr double limit = std::numeric_limits<double>::max();
    return x >= -limit && x <= limit;
  };
  return valid(v.x) && valid(v.y) && valid(v.z);
}
} // namespace detail

// Store one key per cut. A second track can take over partway through the edit.
template <class Mark, std::size_t N> struct Cuts {
  std::array<Framing<Mark>, N> keys;
  constexpr auto at(int k, int fps) const {
    auto next = std::ranges::upper_bound(keys, k, {}, &Framing<Mark>::first);
    if (next == keys.begin())
      throw std::out_of_range("Camera not active");
    auto cue = *std::prev(next);
    double seconds = double(k - cue.first) / fps;
    cue.lens.pos = cue.lens.pos + cue.dolly * seconds;
    cue.lens.target = cue.lens.target + cue.pan * seconds;
    return cue;
  }
};
template <class Mark, class... Keys> consteval auto cuts(Keys... keys) {
  static_assert(sizeof...(Keys) > 0, "Empty camera track");
  Cuts<Mark, sizeof...(Keys)> track{{detail::framing<Mark>(keys)...}};
  int previous = -1;
  for (auto v : track.keys) {
    if (v.first <= previous || !(v.lens.span > 0 && v.lens.span <= std::numeric_limits<double>::max()) ||
        !detail::finite(v.lens.pos) || !detail::finite(v.lens.target) || !detail::finite(v.dolly) ||
        !detail::finite(v.pan) || (v.mode != Tracking::aim && v.lens.pos == v.lens.target))
      throw "Invalid perspective cut";
    previous = v.first;
  }
  return track;
}

using FrameTime = From<Stage::time, int>;
template <class Actor, class T> using OnStage = From<Cast<Actor>{}, std::optional<T>>;
template <auto Id, auto& Fn> struct Prop {
  using Operation = Node<Id, Fn>;
};
template <auto Id, auto& Fn> consteval auto prop() { return Prop<Id, Fn>{}; }

namespace detail {
// Inject the actor's interval without asking the callback to repeat entrance checks.
template <auto& Fn, class Signature = std::remove_reference_t<decltype(Fn)>> struct Windowed;
template <auto& Fn, class T, class... In> struct Windowed<Fn, T(FrameTime, In...)> {
  template <auto& Story, std::size_t I> static std::optional<T> sample(FrameTime k, In... input) {
    constexpr auto clip = std::get<I>(Story.parts).interval();
    if (k.value < clip.first || k.value > clip.last)
      return {};
    return Fn(k, input...);
  }
};
} // namespace detail

template <auto& Fn, class Subject> struct Performance {
  using Name = Key<Cast<typename Subject::ActorId>{}>;
  Subject subject;
  constexpr Clip interval() const { return subject.clip; }
  template <auto& Story, std::size_t I>
  using Bind = Node<Cast<typename Subject::ActorId>{}, detail::Windowed<Fn>::template sample<Story, I>>;
};
template <auto& Fn, class Actor, class Suit> consteval auto perform(Subject<Actor, Suit> subject) {
  return Performance<Fn, Subject<Actor, Suit>>{subject};
}
template <auto Id, auto& Fn> struct Interaction {
  using Dependencies = typename graph::Signature<std::remove_reference_t<decltype(Fn)>>::Dependencies;
  Clip clip;
  constexpr Clip interval() const { return clip; }
  template <auto& Story, std::size_t I>
  using Bind = Node<Id, detail::Windowed<Fn>::template sample<Story, I>>;
};
template <auto Id, auto& Fn> consteval auto interaction(Clip clip) { return Interaction<Id, Fn>{clip}; }

template <class Main, class Alternate, class... Parts> struct Ensemble {
  Clip clip;
  Main main;
  Alternate alternate;
  std::tuple<Parts...> parts;
  auto camera_at(int k, bool preview) const {
    if (k < clip.first || k > clip.last)
      throw std::out_of_range("Frame outside authored clip");
    if (preview && k >= alternate.keys.front().first)
      return alternate.at(k, clip.fps);
    return main.at(k, clip.fps);
  }
};
namespace detail {
enum class Editing { alternate, camera };
using Preview = From<Editing::alternate, bool>;
template <auto& Story> auto choose(FrameTime k, Preview wide) { return Story.camera_at(k.value, wide.value); }
template <auto& Story, std::size_t I> consteval auto operation() {
  using Part = std::remove_cvref_t<decltype(std::get<I>(Story.parts))>;
  if constexpr (requires { typename Part::Operation; })
    return typename Part::Operation{};
  else
    return typename Part::template Bind<Story, I>{};
}
template <auto& Story, std::size_t... I>
auto ensemble_graph(std::index_sequence<I...>) -> FrameGraph<
    Inputs<FrameTime, Preview>, Store<decltype(operation<Story, I>()), Lifetime::retain>...,
    Node<Editing::camera, choose<Story>>>;

template <class T> constexpr bool is_performance = false;
template <auto& Fn, class S> constexpr bool is_performance<Performance<Fn, S>> = true;
// An interaction requires all participating actors for its entire duration.
// Props have scene-wide lifetimes. FrameGraph checks dependency types and cycles.
template <class Part, class... Ports>
constexpr void check_actor(Clip clip, const Part& part, Inputs<Ports...>) {
  if constexpr (is_performance<Part>) {
    if constexpr ((std::same_as<typename Part::Name, typename Ports::Tag> || ...)) {
      if (part.interval().first > clip.first || part.interval().last < clip.last)
        throw "Interaction outside actor lifetime";
    }
  }
}
template <class Part, class... Parts> constexpr void check_part(Clip range, const Part& part, const Parts&... all) {
  if constexpr (requires { typename Part::Dependencies; })
    (check_actor(part.interval(), all, typename Part::Dependencies{}), ...);
  if constexpr (requires { part.interval(); }) {
    auto c = part.interval();
    if (c.first < range.first || c.last > range.last || c.first > c.last || c.fps != range.fps)
      throw "Scene track outside timeline";
  }
}
} // namespace detail

template <class Mark, std::size_t N, std::size_t M, class... Parts>
consteval auto scene(Clip clip, Cuts<Mark, N> main, Cuts<Mark, M> alternate, Parts... parts) {
  static_assert((detail::is_performance<Parts> || ...), "Missing cast");
  if (clip.last == std::numeric_limits<int>::max() || clip.first < 0 || clip.last < clip.first || clip.fps <= 0 || main.keys.front().first != clip.first ||
      main.keys.back().first > clip.last || alternate.keys.front().first < clip.first ||
      alternate.keys.back().first > clip.last)
    throw "Invalid camera coverage";
  auto validate = [&](const auto& part) { detail::check_part(clip, part, parts...); };
  (validate(parts), ...);
  return Ensemble<decltype(main), decltype(alternate), Parts...>{clip, main, alternate, {parts...}};
}
template <class Mark, std::size_t N, class... Parts>
  requires(detail::is_performance<Parts> || ...)
consteval auto scene(Clip clip, Cuts<Mark, N> main, Parts... parts) {
  return scene(clip, main, main, parts...);
}

template <auto& Story> struct EnsemblePlan {
  static constexpr auto& tree = Story;
  using Graph = decltype(detail::ensemble_graph<Story>(
      std::make_index_sequence<std::tuple_size_v<decltype(Story.parts)>>{}));
  static constexpr auto& layout = Graph::layout;
  class Player {
    Graph graph;

   public:
    void evaluate(int frame, bool preview = false) {
      if (frame < Story.clip.first || frame > Story.clip.last)
        throw std::out_of_range("Frame outside authored clip");
      graph.evaluate({frame}, {preview});
    }
    const auto& camera() const { return graph.template get<detail::Editing::camera>(); }
    template <auto Id> const auto& get() const { return graph.template get<Id>(); }
    template <class Actor> const auto& actor() const { return get<Cast<Actor>{}>(); }
    template <auto Id> auto revision() const { return graph.template revision<Id>(); }
  };
  auto bind() const { return Player{}; }
};
