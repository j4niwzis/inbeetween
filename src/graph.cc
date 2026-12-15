// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.graph;

import std;

export namespace ib {
template <auto Id> struct Key {};

template <auto Id, class T> struct From {
  using Tag = Key<Id>;
  using Value = T;
  const T& value;
};

template <class... Ports> struct Inputs {};

namespace graph {
template <class Fn> struct Signature;
template <class R, class... In> struct Signature<R(In...)> {
  using Result = R;
  using Dependencies = Inputs<In...>;
  template <auto& Fn> static void invoke(R& out, In... args) { out = Fn(args...); }
};

// Allow large outputs to reuse their allocation across frames.
template <class R, class... In> struct Signature<void(R&, In...)> {
  using Result = R;
  using Dependencies = Inputs<In...>;
  template <auto& Fn> static void invoke(R& out, In... args) { Fn(out, args...); }
};
} // namespace graph

template <auto Id, auto& Fn> struct Node {
  using Call = graph::Signature<std::remove_reference_t<decltype(Fn)>>;
  using Output = From<Id, typename Call::Result>;
  using Dependencies = typename Call::Dependencies;
  static void run(typename Call::Result& out, auto... args) { Call::template invoke<Fn>(out, args...); }
};

namespace graph {
enum class Error { none, duplicate_writer, missing_input, type_mismatch, cycle };

template <std::size_t N, std::size_t Sources> struct Schedule {
  std::array<std::size_t, N> order{};
  std::array<std::array<bool, Sources + N>, N> edges{};
  Error status = Error::none;
};

template <class Sources, class... Nodes> struct Plan;

template <class... Source, class... Op> struct Plan<Inputs<Source...>, Op...> {
  static constexpr auto sources = sizeof...(Source);
  static constexpr auto count = sizeof...(Op);
  using Ports = std::tuple<Source..., typename Op::Output...>;
  using Values = std::tuple<typename Source::Value..., typename Op::Output::Value...>;
  using Nodes = std::tuple<Op...>;

  template <class Tag> static consteval std::size_t index() {
    constexpr std::array<bool, sources + count> match{std::same_as<Tag, typename Source::Tag>...,
                                                      std::same_as<Tag, typename Op::Output::Tag>...};
    return std::ranges::find(match, true) - match.begin();
  }
  template <class Port> static constexpr auto slot = index<typename Port::Tag>();
  template <class... T> static consteval bool unique(Inputs<T...>) {
    std::array<unsigned, sizeof...(T)> uses{};
    return ((++uses[slot<T>] == 1) && ...);
  }
  template <class... In> static consteval void connect(Inputs<In...>, auto& row, Error& status) {
    if constexpr (((slot<In> == sources + count) || ...))
      status = Error::missing_input;
    else if constexpr ((!std::same_as<In, std::tuple_element_t<slot<In>, Ports>> || ...))
      status = Error::type_mismatch;
    else
      ((row[slot<In>] = true), ...);
  }
  static consteval auto compile() {
    Schedule<count, sources> result;
    if (!unique(Inputs<Source..., typename Op::Output...>{})) {
      result.status = Error::duplicate_writer;
      return result;
    }
    auto& edges = result.edges;
    std::size_t row = 0;
    (connect(typename Op::Dependencies{}, edges[row++], result.status), ...);
    if (result.status != Error::none)
      return result;
    std::array<bool, count> done{};
    for (auto& next : result.order) {
      auto ready = [&](std::size_t n) {
        if (done[n])
          return false;
        for (auto parent : std::views::iota(std::size_t{}, count))
          if (edges[n][sources + parent] && !done[parent])
            return false;
        return true;
      };
      auto all = std::views::iota(std::size_t{}, count);
      auto found = std::ranges::find_if(all, ready);
      if (found == all.end()) {
        result.status = Error::cycle;
        return result;
      }
      next = *found;
      done[next] = true;
    }
    return result;
  }
  static constexpr auto layout = compile();
};

} // namespace graph

// Only values live in the cache. From references exist for the duration of a call.
template <class Sources, class... Nodes> class Pipeline;
template <class... Source, class... Nodes> class Pipeline<Inputs<Source...>, Nodes...> {
  using Program = graph::Plan<Inputs<Source...>, Nodes...>;
  static_assert(Program::layout.status == graph::Error::none, "Invalid dependency graph. Inspect Plan::layout.status.");
  struct Storage {
    typename Program::Values values;
    std::array<bool, Program::sources + Program::count> changed{};
    std::array<std::uint64_t, Program::count> revisions{};
    bool cold = true;
  };
  std::unique_ptr<Storage> data_ = std::make_unique<Storage>();
  template <class Port> static constexpr auto slot = Program::template slot<Port>;
  template <class Port> void update(Port next) {
    auto& last = std::get<slot<Port>>(data_->values);
    if (data_->cold || last != next.value) {
      last = next.value;
      data_->changed[slot<Port>] = true;
    }
  }
  template <class Op, class... In> void execute(Inputs<In...>) {
    if (!data_->cold && !(data_->changed[slot<In>] || ...))
      return;
    constexpr auto output = slot<typename Op::Output>;
    Op::run(std::get<output>(data_->values), In{std::get<slot<In>>(data_->values)}...);
    data_->changed[output] = true;
    ++data_->revisions[output - Program::sources];
  }
  template <std::size_t I> void step() {
    using Op = std::tuple_element_t<Program::layout.order[I], typename Program::Nodes>;
    execute<Op>(typename Op::Dependencies{});
  }

 public:
  template <auto Id> const auto& get() const {
    constexpr auto i = Program::template index<Key<Id>>();
    static_assert(i < Program::sources + Program::count);
    return std::get<i>(data_->values);
  }
  template <auto Id> std::uint64_t revision() const {
    constexpr auto i = Program::template index<Key<Id>>();
    static_assert(i >= Program::sources && i < Program::sources + Program::count);
    return data_->revisions[i - Program::sources];
  }
  void evaluate(Source... source) {
    // Leave dirty bits set on failure so a retry also rebuilds children.
    (update(source), ...);
    [&]<std::size_t... I>(std::index_sequence<I...>) { (step<I>(), ...); }(std::index_sequence_for<Nodes...>{});
    data_->changed.fill(false);
    data_->cold = false;
  }
};
} // namespace ib
