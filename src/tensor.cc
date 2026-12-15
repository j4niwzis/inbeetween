// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.tensor;

import std;

export namespace ib::tensor {
// Derive a distinct type for each semantic axis, even at the same extent.
template <std::size_t Extent = std::dynamic_extent> struct Axis {
  static constexpr auto extent = Extent;
};

namespace detail {
template <std::size_t N> using Sizes = std::array<std::size_t, N>;

template <class... A> struct Axes {
  static constexpr auto rank = sizeof...(A);
  template <class X> static consteval std::size_t index() {
    constexpr std::array<bool, rank> match{std::same_as<X, A>...};
    return std::find(match.begin(), match.end(), true) - match.begin();
  }
  template <class X> static constexpr bool has = index<X>() < rank;
  template <class... B> consteval auto operator+(Axes<B...>) const { return Axes<A..., B...>{}; }

  // Keep the first occurrence of each axis, in declaration order.
  static consteval auto unique() {
    constexpr auto order = [] {
      Sizes<rank> first{index<A>()...};
      Sizes<rank> result{};
      std::size_t n = 0;
      for (auto i : std::views::iota(std::size_t{}, rank))
        if (first[i] == i)
          result[n++] = i;
      return std::pair{result, n};
    }();
    return [&]<std::size_t... I>(std::index_sequence<I...>) {
      return Axes<A...[order.first[I]]...>{};
    }(std::make_index_sequence<order.second>{});
  }
  static constexpr bool distinct = std::same_as<Axes, decltype(unique())>;
};

inline std::size_t checked_product(std::size_t a, std::size_t b) {
  if (b && a > std::numeric_limits<std::size_t>::max() / b)
    throw std::length_error("Tensor extent product overflow");
  return a * b;
}
} // namespace detail

template <class T, class... A>
  requires(detail::Axes<A...>::distinct && std::floating_point<T>)
class Tensor {
 public:
  using Scalar = T;
  using Dimensions = detail::Axes<A...>;
  static constexpr auto rank = Dimensions::rank;
  static constexpr detail::Sizes<rank> extents{A::extent...};
  using Shape = detail::Sizes<std::count(extents.begin(), extents.end(), std::dynamic_extent)>;

 private:
  detail::Sizes<rank> sizes_ = extents;
  std::vector<T> values_;
  std::size_t bind(Shape dynamic) {
    std::size_t next = 0, count = 1;
    for (auto& size : sizes_) {
      if (size == std::dynamic_extent)
        size = dynamic[next++];
      count = detail::checked_product(count, size);
    }
    return count;
  }

 public:
  Tensor() : Tensor(Shape{}) {}
  explicit Tensor(Shape dynamic) : values_(bind(dynamic)) {}
  Tensor(Shape dynamic, std::vector<T> values) : values_(std::move(values)) {
    if (bind(dynamic) != values_.size())
      throw std::invalid_argument("Tensor data does not match its shape");
  }
  template <class X>
    requires(Dimensions::template has<X>)
  std::size_t extent() const {
    return sizes_[Dimensions::template index<X>()];
  }
  const auto& sizes() const { return sizes_; }
  const auto& values() const { return values_; }
  T* data() { return values_.data(); }
  const T* data() const { return values_.data(); }
  bool operator==(const Tensor&) const = default;
};

namespace detail {
void multiply(float* out, const float* left, const float* right, std::size_t rows, std::size_t inner,
              std::size_t columns);

// Only loop numbers enter this decision. The same predicate can be used
// on a runtime schedule without reifying its axes as C++ types.
constexpr bool row_product(const auto& left, const auto& right, std::size_t rank, std::size_t outputs) {
  if (left.size() != 2 || right.empty() || rank != outputs + 1 || right.size() != outputs)
    return false;
  if (left[0] != 0 || left[1] != outputs || right[0] != outputs)
    return false;
  for (auto i : std::views::iota(std::size_t{1}, right.size()))
    if (right[i] != i)
      return false;
  return true;
}

void apply_four(float* out, const float* weights, const float* matrices, const float* vectors, std::size_t rows,
                std::size_t inner);

template <class Output, class... Inputs> struct Contraction;
template <class... Out, class... Inputs> struct Contraction<Axes<Out...>, Inputs...> {
  using Output = Axes<Out...>;
  template <std::size_t I> using InputAxes = Inputs...[I];
  using All = decltype((Axes<>{} + ... + Inputs{}).unique());
  using Loops = decltype((Output{} + All{}).unique());
  static constexpr auto count = sizeof...(Inputs);
  static constexpr auto rank = Loops::rank;

  // Dropping an unpaired axis in a product usually means a misspelled
  // contraction. Explicit unary reductions remain available.
  template <class A> static constexpr auto uses = (0 + ... + int(Inputs::template has<A>));
  static constexpr bool valid = Output::distinct && (All::template has<Out> && ...) && []<class... A>(Axes<A...>) {
    return count == 1 || ((Output::template has<A> || uses<A> > 1) && ...);
  }(All{});

  template <class... A> static consteval auto mapping(Axes<A...>) {
    return Sizes<sizeof...(A)>{Loops::template index<A>()...};
  }

  // A row-major [M,K] x [K,...] product needs no transposition or copies.
  static consteval bool matrix_product() {
    if constexpr (count != 2)
      return false;
    else
      return row_product(mapping(Inputs...[0]{}), mapping(Inputs...[1]{}), rank, Output::rank);
  }

  Sizes<rank> sizes{};
  bool empty = false;
  std::array<Sizes<count>, rank> strides{};

  template <std::size_t I> auto bind_sizes(const auto& shape, std::array<bool, rank>& bound) {
    using Input = Inputs...[I];
    constexpr auto axes = mapping(Input{});
    std::size_t stride = 1;
    for (auto offset : std::views::iota(std::size_t{}, axes.size())) {
      const auto i = axes.size() - 1 - offset;
      auto axis = axes[i], size = shape[i];
      if (bound[axis] && sizes[axis] != size)
        throw std::invalid_argument("Different extents for the same tensor axis");
      bound[axis] = true;
      sizes[axis] = size;
      // Missing axes keep a zero stride, broadcasting without a temporary.
      strides[axis][I] = stride;
      stride = checked_product(stride, size);
    }
    empty |= stride == 0;
    return stride;
  }
  template <std::size_t I> void bind(const auto& input, std::array<bool, rank>& bound) {
    if (bind_sizes<I>(input.sizes(), bound) != input.values().size())
      throw std::invalid_argument("Tensor storage does not match its shape");
  }

  template <std::size_t Level, class T>
  void visit(const std::array<const T*, count>& data, Sizes<count> offsets, T*& result) const {
    if constexpr (Level == rank) {
      T product = data[0][offsets[0]];
      for (auto i : std::views::iota(std::size_t{1}, count))
        product *= data[i][offsets[i]];
      *result += product;
    } else {
      for ([[maybe_unused]] auto i : std::views::iota(std::size_t{}, sizes[Level])) {
        visit<Level + 1>(data, offsets, result);
        for (auto k : std::views::iota(std::size_t{}, count))
          offsets[k] += strides[Level][k];
      }
    }
    if constexpr (Level == Output::rank)
      ++result;
  }

  template <class... Args> void prepare(const Args&... args) {
    std::array<bool, rank> bound{};
    [&]<std::size_t... I>(std::index_sequence<I...>) {
      (bind<I>(args, bound), ...);
    }(std::index_sequence_for<Args...>{});
  }

  template <class T> auto make_output() const {
    using Result = Tensor<T, Out...>;
    typename Result::Shape shape{};
    std::size_t next = 0;
    for (auto i : std::views::iota(std::size_t{}, Output::rank))
      if (Result::extents[i] == std::dynamic_extent)
        shape[next++] = sizes[i];
    return Result(shape);
  }

  template <class T, class... Args> auto run(const Args&... args) {
    prepare(args...);
    auto output = make_output<T>();
    if (empty)
      return output;
    if constexpr (std::same_as<T, float> && matrix_product()) {
      multiply(output.data(), args.data()..., sizes[0], sizes.back(), output.values().size() / sizes[0]);
    } else {
      auto result = output.data();
      visit<0>(std::array{args.data()...}, {}, result);
    }
    return output;
  }
};
} // namespace detail

template <class... Out, class First, class... Rest>
  requires((std::same_as<typename First::Scalar, typename Rest::Scalar> && ...) &&
           detail::Contraction<detail::Axes<Out...>, typename First::Dimensions, typename Rest::Dimensions...>::valid)
auto einsum(const First& first, const Rest&... rest) {
  using Plan = detail::Contraction<detail::Axes<Out...>, typename First::Dimensions, typename Rest::Dimensions...>;
  return Plan{}.template run<typename First::Scalar>(first, rest...);
}

// Expose the decision on each node so callers can inspect the compiled tree.
enum class Kernel { strided, product, stream, apply_four };

namespace detail {
template <class A> using Operand = std::remove_cvref_t<A>;
template <class A>
concept Deferred = requires { typename Operand<A>::OperationType; };
// Own the expression tree, including named nodes built in helper functions.
// Only the original lvalue tensors have to outlive evaluation.
template <class A>
using Capture = std::conditional_t<std::is_lvalue_reference_v<A> && !Deferred<A>, const Operand<A>&, Operand<A>>;

template <class Output, class... A> using Operation = Contraction<Output, typename Operand<A>::Dimensions...>;

template <class T, class Plan, class First> consteval Kernel select_kernel() {
  if constexpr (Plan::count == 2 && Deferred<First>) {
    using Producer = typename First::OperationType;
    // Each producer value is consumed once in row-major order. Additional
    // broadcast axes or a permutation would revisit or reorder the producer.
    if constexpr (std::same_as<typename Plan::Loops, typename Producer::Output>) {
      if constexpr (std::same_as<T, float> && Producer::matrix_product() && Plan::rank == 3 &&
                    Plan::Output::rank == 2) {
        constexpr auto side = Plan::mapping(typename Plan::template InputAxes<1>{});
        constexpr auto shape = []<class... A>(Axes<A...>) {
          return Sizes<sizeof...(A)>{A::extent...};
        }(typename Plan::Loops{});
        if constexpr (side.size() == 2 && side[0] == 0 && side[1] == 2 && shape[1] == 4 && shape[2] == 4)
          return Kernel::apply_four;
      }
      return Kernel::stream;
    }
  }
  return std::same_as<T, float> && Plan::matrix_product() ? Kernel::product : Kernel::strided;
}

// The producer reduces its inner axes before the consumer multiplies by
// the side operand. Flattening both into an einsum would change that order.
template <Kernel Selected, class Producer, class Consumer, class Side, class... Args>
auto fused(const Side& side, const Args&... args) {
  using T = typename Side::Scalar;
  Producer producer;
  producer.prepare(args...);
  Consumer consumer;
  std::array<bool, Consumer::rank> bound{};
  consumer.template bind_sizes<0>(producer.sizes, bound);
  consumer.template bind<1>(side, bound);
  auto output = consumer.template make_output<T>();
  if (consumer.empty)
    return output;
  if constexpr (Selected == Kernel::apply_four) {
    apply_four(output.data(), args.data()..., side.data(), producer.sizes[0], producer.sizes.back());
  } else {
    auto result = output.data();
    const std::array data{args.data()...};
    auto loop = [&]<std::size_t Level>(this auto&& self, Sizes<Producer::count> offsets, std::size_t index) -> void {
      if constexpr (Level == Consumer::rank) {
        T value{};
        auto cursor = &value;
        producer.template visit<Level>(data, offsets, cursor);
        *result += value * side.data()[index];
      } else {
        for ([[maybe_unused]] auto i : std::views::iota(std::size_t{}, consumer.sizes[Level])) {
          self.template operator()<Level + 1>(offsets, index);
          for (auto k : std::views::iota(std::size_t{}, Producer::count))
            offsets[k] += producer.strides[Level][k];
          index += consumer.strides[Level][1];
        }
      }
      if constexpr (Level == Consumer::Output::rank)
        ++result;
    };
    loop.template operator()<0>({}, 0);
  }
  return output;
}

template <class A> decltype(auto) resolve(const A& operand) {
  if constexpr (Deferred<A>)
    return operand.evaluate();
  else
    return (operand);
}

template <class Output, class First, class... Rest> struct Expression {
  using Scalar = typename Operand<First>::Scalar;
  using Dimensions = Output;
  using OperationType = Operation<Output, First, Rest...>;
  static constexpr auto kernel = select_kernel<Scalar, OperationType, Operand<First>>();
  std::tuple<First, Rest...> operands;

  auto evaluate() const {
    if constexpr (kernel == Kernel::stream || kernel == Kernel::apply_four) {
      using Producer = typename Operand<First>::OperationType;
      return std::apply(
          [&](const auto&... args) {
            return fused<kernel, Producer, OperationType>(resolve(std::get<1>(operands)), resolve(args)...);
          },
          std::get<0>(operands).operands);
    } else {
      return std::apply([](const auto&... args) { return OperationType{}.template run<Scalar>(resolve(args)...); },
                        operands);
    }
  }
};
} // namespace detail

// Borrow named tensors, own temporaries. Evaluation reads the current values.
template <class... Out, class First, class... Rest>
  requires((std::same_as<typename detail::Operand<First>::Scalar, typename detail::Operand<Rest>::Scalar> && ...) &&
           detail::Operation<detail::Axes<Out...>, First, Rest...>::valid)
auto contract(First&& first, Rest&&... rest) {
  using Expr = detail::Expression<detail::Axes<Out...>, detail::Capture<First>, detail::Capture<Rest>...>;
  return Expr{{std::forward<First>(first), std::forward<Rest>(rest)...}};
}
} // namespace ib::tensor
