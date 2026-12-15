// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.expression;

import std;
export import inbetween.graph;

export namespace ib::expr {
template <auto&... Fn> struct Operations {};

namespace detail {
// Only indexed access is needed. A flat aggregate avoids instantiating
// tuple conversions and comparisons for each combination of operand types.
template <std::size_t I, class T> struct Field {
  T value;
};
template <class Sequence, class... T> struct Fields;
template <std::size_t... I, class... T> struct Fields<std::index_sequence<I...>, T...> : Field<I, T>... {
  template <std::size_t J> constexpr auto& get(this auto& self) {
    using Base = Field<J, T...[J]>;
    return std::forward_like<decltype(self)>(self.Base::value);
  }
};
template <class... T> using Pack = Fields<std::index_sequence_for<T...>, T...>;

// A slot names an input or a previous instruction. Constants travel with their uses.
template <class T> struct Operand {
  std::optional<T> literal;
  std::size_t slot{};
};

template <auto& Fn, class Signature = std::remove_reference_t<decltype(Fn)>> struct Call;
template <auto& Fn, class R, class... Args> struct Call<Fn, R(Args...)> {
  static_assert(std::is_object_v<R>, "An expression must return an owned value");
  using Result = R;
  using Arguments = std::tuple<std::remove_cvref_t<Args>...>;
  static constexpr auto arity = sizeof...(Args);
  Pack<Operand<std::remove_cvref_t<Args>>...> args;
  static constexpr R invoke(const std::remove_cvref_t<Args>&... values) { return Fn(values...); }
};
template <auto& Fn, class R, class... Args> struct Call<Fn, R(Args...) noexcept> : Call<Fn, R(Args...)> {};

// These payloads live only during constant evaluation. The opcode selects
// the active member. No visitation table is needed by the reverse walk.
template <class... T> union Payload;
template <> union Payload<> {
  unsigned char empty;
};
template <class Head, class... Tail> union Payload<Head, Tail...> {
  unsigned char empty;
  Head head;
  Payload<Tail...> tail;
  template <std::size_t I> constexpr const auto& get() const {
    if constexpr (I == 0)
      return head;
    else
      return tail.template get<I - 1>();
  }
  template <std::size_t I> static consteval Payload make(const auto& op) {
    if constexpr (I == 0)
      return {.head = op};
    else
      return {.tail = Payload<Tail...>::template make<I - 1>(op)};
  }
};

template <class... Ops> struct Instruction {
  std::size_t opcode{};
  Payload<Ops...> payload{};
  template <std::size_t I> constexpr const auto& get() const { return payload.template get<I>(); }
};
template <class Want, class... Candidates> consteval std::size_t index() {
  constexpr std::array<bool, sizeof...(Candidates)> matches{std::same_as<Want, Candidates>...};
  // std::ranges::find here added ~100 ms to each small consumer on Clang 22 with libc++.
  return std::find(matches.begin(), matches.end(), true) - matches.begin();
}

template <class Ports, class Instruction, std::size_t Limit, class T> struct Plan {
  using Sources = Ports;
  using Result = T;
  // Only the first live instructions execute. Position maps the original
  // slot numbers to their dense indices after dead code removal.
  std::array<Instruction, Limit> code{};
  std::array<std::size_t, Limit> position{};
  Operand<T> output;
  std::size_t emitted{}, folded{}, live{};
};
} // namespace detail

template <class Ports, class Registry, std::size_t Limit> class Builder;
template <class T> class Value {
  template <class, class, std::size_t> friend class Builder;
  const void* owner_;
  detail::Operand<T> operand_;
  consteval Value(const void* owner, detail::Operand<T> op) : owner_(owner), operand_(op) {}
};

// Value handles belong to one builder. The returned plan contains no builder references.
template <class... Port, auto&... Fn, std::size_t Limit> class Builder<Inputs<Port...>, Operations<Fn...>, Limit> {
  using Ports = Inputs<Port...>;
  static constexpr auto inputs = sizeof...(Port);
  // Sources are the only externally named slots. Computed slots are
  // appended in dependency order, so there is no second graph to sort.
  template <class Tag> static consteval std::size_t index() { return detail::index<Tag, typename Port::Tag...>(); }
  static_assert(
      [] {
        std::array<bool, inputs> seen{};
        return ((!std::exchange(seen[index<typename Port::Tag>()], true)) && ...);
      }(),
      "Duplicate input");
  using Instruction = detail::Instruction<detail::Call<Fn>...>;
  static_assert(std::is_trivially_copyable_v<Instruction>, "Use trivially copyable operands or a handle");
  static constexpr auto arity = std::max({std::size_t{}, detail::Call<Fn>::arity...});
  struct Edges {
    std::array<std::size_t, arity> slots{};
    std::size_t count{};
    constexpr void add(const auto& arg) {
      if (!arg.literal)
        slots[count++] = arg.slot;
    }
  };
  std::array<Edges, Limit> parents_{};
  std::array<Instruction, Limit> code_{};
  std::size_t count_{}, folded_{};

  template <class T> consteval auto read(Value<T> v) const {
    if (v.owner_ != this)
      throw "Value belongs to another expression";
    return v.operand_;
  }
  template <auto& Op, class... T> consteval auto emit(Value<T>... values) {
    using Call = detail::Call<Op>;
    static_assert(std::same_as<typename Call::Arguments, std::tuple<T...>>,
                  "Expression argument types must match the function signature");
    static_assert((std::same_as<detail::Call<Fn>, Call> || ...), "Register the function in Operations");
    if (count_ == Limit)
      throw "Expression instruction capacity exceeded";
    constexpr auto opcode = detail::index<Call, detail::Call<Fn>...>();
    Call op{};
    op.args = {{read(values)}...};
    (parents_[count_].add(values.operand_), ...);
    code_[count_] = {opcode, decltype(Instruction::payload)::template make<opcode>(op)};
    return Value<typename Call::Result>{this, {{}, inputs + count_++}};
  }

 public:
  Builder() = default;
  Builder(const Builder&) = delete;

  template <auto Id> consteval auto input() const {
    constexpr auto slot = index<Key<Id>>();
    static_assert(slot < inputs, "Unknown expression input");
    using Input = Port...[slot];
    using T = typename Input::Value;
    return Value<T>{this, {{}, slot}};
  }
  template <class T> consteval auto constant(T value) const { return Value<T>{this, {value}}; }

  // Only pure operations can be folded. Mark runtime-only functions explicitly.
  template <auto& Op, class... T> consteval auto call(Value<T>... values) {
    if ((read(values).literal.has_value() && ...)) {
      ++folded_;
      return constant(Op(*values.operand_.literal...));
    }
    return emit<Op>(values...);
  }
  template <auto& Op, class... T> consteval auto defer(Value<T>... values) { return emit<Op>(values...); }

  template <class T> consteval auto finish(Value<T> result) const {
    detail::Plan<Ports, Instruction, Limit, T> plan;
    plan.output = read(result);
    plan.emitted = count_;
    plan.folded = folded_;
    // Construction order is topological. A single backwards walk finds every live producer.
    std::array<bool, inputs + Limit> used{};
    if (!plan.output.literal)
      used[plan.output.slot] = true;
    auto indices = std::views::iota(std::size_t{}, count_);
    for (auto i : indices | std::views::reverse) {
      if (!used[inputs + i])
        continue;
      const auto& edges = parents_[i];
      for (auto j : std::views::iota(std::size_t{}, edges.count))
        used[edges.slots[j]] = true;
    }
    for (auto i : indices) {
      if (!used[inputs + i])
        continue;
      plan.position[i] = plan.live;
      plan.code[plan.live++] = code_[i];
    }
    return plan;
  }
};

namespace detail {
template <auto& Program, std::size_t I> struct Step {
  static constexpr auto& op = Program.code[I].template get<Program.code[I].opcode>();
  using CallType = std::remove_cvref_t<decltype(op)>;
  using Result = typename CallType::Result;
};

template <auto& Program, class Ports> struct Executor;
template <auto& Program, class... Port> struct Executor<Program, Inputs<Port...>> {
  static constexpr auto inputs = sizeof...(Port);
  template <std::size_t Slot> static constexpr const auto& fetch(const auto& external, const auto& local) {
    if constexpr (Slot < inputs)
      return external.template get<Slot>();
    else
      return *local.template get<Program.position[Slot - inputs]>();
  }
  template <std::size_t I, std::size_t J>
  static constexpr const auto& argument(const auto& external, const auto& local) {
    constexpr auto& arg = Step<Program, I>::op.args.template get<J>();
    if constexpr (arg.literal.has_value())
      return *arg.literal;
    else
      return fetch<arg.slot>(external, local);
  }
  template <std::size_t I> static constexpr void step(const auto& external, auto& local) {
    using Call = typename Step<Program, I>::CallType;
    [&]<std::size_t... J>(std::index_sequence<J...>) {
      local.template get<I>().emplace(Call::invoke(argument<I, J>(external, local)...));
    }(std::make_index_sequence<Call::arity>{});
  }
  static constexpr auto run(Port... source) {
    if constexpr (Program.output.literal.has_value())
      return *Program.output.literal;
    else
      // The pack is expanded once per live instruction. Multiple reads share its result.
      return [&]<std::size_t... I>(std::index_sequence<I...>) {
        const Pack<const typename Port::Value&...> external{{source.value}...};
        Pack<std::optional<typename Step<Program, I>::Result>...> local;
        (step<I>(external, local), ...);
        return fetch<Program.output.slot>(external, local);
      }(std::make_index_sequence<Program.live>{});
  }
};
} // namespace detail

template <auto& Program>
using Executor = detail::Executor<Program, typename std::remove_cvref_t<decltype(Program)>::Sources>;
} // namespace ib::expr
