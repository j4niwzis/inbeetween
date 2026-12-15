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

template <class Output, class... Inputs> struct Contraction;
template <class... Out, class... Inputs> struct Contraction<Axes<Out...>, Inputs...> {
  using Output = Axes<Out...>;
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

  template <std::size_t I> void bind(const auto& input, std::array<bool, rank>& bound) {
    using Input = Inputs...[I];
    constexpr auto axes = mapping(Input{});
    std::size_t stride = 1;
    for (auto offset : std::views::iota(std::size_t{}, axes.size())) {
      const auto i = axes.size() - 1 - offset;
      auto axis = axes[i], size = input.sizes()[i];
      if (bound[axis] && sizes[axis] != size)
        throw std::invalid_argument("Different extents for the same tensor axis");
      bound[axis] = true;
      sizes[axis] = size;
      // Missing axes keep a zero stride, broadcasting without a temporary.
      strides[axis][I] = stride;
      stride = checked_product(stride, size);
    }
    empty |= stride == 0;
    if (stride != input.values().size())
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

  template <class T, class... Args> auto run(const Args&... args) {
    std::array<bool, rank> bound{};
    [&]<std::size_t... I>(std::index_sequence<I...>) {
      (bind<I>(args, bound), ...);
    }(std::index_sequence_for<Args...>{});
    using Result = Tensor<T, Out...>;
    typename Result::Shape shape{};
    std::size_t next = 0;
    for (auto i : std::views::iota(std::size_t{}, Output::rank))
      if (Result::extents[i] == std::dynamic_extent)
        shape[next++] = sizes[i];
    Result output(shape);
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
} // namespace ib::tensor
