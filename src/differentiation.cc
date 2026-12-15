// SPDX-License-Identifier: AGPL-3.0-only
export module inbetween.differentiation;
import std;
export import inbetween.tensor;
export import inbetween.timeline;

export namespace ib::ad {
struct SourceId {
  std::uint64_t value;
  bool operator==(const SourceId&) const = default;
};
struct OperationId {
  std::uint64_t value;
};
enum class Event { opaque, cut, clamp, contact, active_set };
struct Unavailable : std::domain_error {
  OperationId operation;
  SourceId source;
  Event reason;
  std::size_t element;
  Unavailable(OperationId op, SourceId id, Event why, std::size_t i)
      : std::domain_error(
            std::format("Derivative unavailable at operation {} for source {}, element {}", op.value, id.value, i)),
        operation(op), source(id), reason(why), element(i) {}
};
struct Usage {
  std::size_t nodes{}, values{}, partials{}, layout{}, workspace{};
  std::size_t retained() const { return values + partials + layout; }
};
template <class F, class Derivative> struct WithPartials {
  F fn;
  Derivative rule;
  auto operator()(auto... x) const { return fn(x...); }
  auto partials(auto... x) const { return rule(x...); }
  std::optional<Event> event(auto... x) const {
    if constexpr (requires { fn.event(x...); })
      return fn.event(x...);
    else
      return {};
  }
};
struct Sine {
  auto operator()(auto x) const { return std::sin(x); }
  auto partials(auto x) const { return std::array{std::cos(x)}; }
};
struct Cosine {
  auto operator()(auto x) const { return std::cos(x); }
  auto partials(auto x) const { return std::array{-std::sin(x)}; }
};
struct Add {
  template <class T> T operator()(T a, T b) const { return a + b; }
  template <class T> auto partials(T, T) const { return std::array<T, 2>{1, 1}; }
};
struct Subtract {
  template <class T> T operator()(T a, T b) const { return a - b; }
  template <class T> auto partials(T, T) const { return std::array<T, 2>{1, -1}; }
};
template <std::floating_point T> struct Clamp {
  T low, high;
  T operator()(T x) const {
    if (!(low < high))
      throw std::invalid_argument("Invalid clamp interval");
    return std::clamp(x, low, high);
  }
  auto partials(T x) const { return std::array<T, 1>{T(low < x && x < high)}; }
  std::optional<Event> event(T x) const {
    if (x == low || x == high)
      return Event::clamp;
    return {};
  }
};
} // namespace ib::ad
namespace ib::ad::detail {
using Buffer = std::vector<std::size_t>;
struct Stop {
  Event reason;
  std::size_t element;
};
struct Product {
  Buffer sizes, strides;
  std::size_t outputs;
  // The consumer visits the producer's output axes in order. Append
  // only its reduction axes, broadcasting the side over those axes.
  template <class Plan> void append(const Plan& plan, bool side) {
    outputs = Plan::Output::rank;
    sizes.assign(plan.sizes.begin(), plan.sizes.end());
    for (const auto& row : plan.strides) {
      strides.insert(strides.end(), row.begin(), row.end());
      if (side)
        strides.push_back(0);
    }
  }
  template <class Plan> void attach(const Plan& plan, std::size_t inputs) {
    outputs = Plan::Output::rank;
    for (auto i : std::views::iota(std::size_t{}, Plan::rank))
      strides[i * inputs + inputs - 1] = plan.strides[i][1];
  }
};
template <class T> struct Operation {
  std::vector<T> values;
  Buffer parents;
  std::optional<SourceId> source;
  OperationId id{};
  std::optional<Stop> stop;
  std::variant<std::vector<T>, Product> rule;
};
template <class T> using Nodes = std::vector<Operation<T>>;
} // namespace ib::ad::detail
export namespace ib::ad {
template <std::floating_point T> class Tape;

// A small handle is also a read-only tensor operand. Storage belongs to
// the enclosing recording. No references into a growing vector are cached.
template <class Array> class Value {
 public:
  using Scalar = typename Array::Scalar;
  using Dimensions = typename Array::Dimensions;
  using Type = Array;

 private:
  friend class Tape<Scalar>;
  const detail::Nodes<Scalar>* owner_;
  std::size_t slot_;
  std::array<std::size_t, Array::rank> sizes_;
  Value(const detail::Nodes<Scalar>& owner, std::size_t slot, const Array& x)
      : owner_(&owner), slot_(slot), sizes_(x.sizes()) {}
  typename Array::Shape shape() const {
    typename Array::Shape result{};
    std::size_t k = 0;
    for (auto i : std::views::iota(std::size_t{}, Array::rank))
      if (Array::extents[i] == std::dynamic_extent)
        result[k++] = sizes_[i];
    return result;
  }

 public:
  const auto& sizes() const { return sizes_; }
  const auto& values() const { return owner_->at(slot_).values; }
  const Scalar* data() const { return values().data(); }
  Array tensor() const { return Array(shape(), values()); }
};
template <class Array> struct Parameter {
  const Value<Array> value;

 private:
  friend class Tape<typename Array::Scalar>;
  explicit Parameter(Value<Array> x) : value(x) {}
};
template <class T> struct Clock {
  const Value<tensor::Tensor<T>> value;
  const SceneTime scene, local;
  const TimeMap map;

 private:
  friend class Tape<T>;
  Clock(Value<tensor::Tensor<T>> x, SceneTime t, TimeMap mapping)
      : value(x), scene(t), local(mapping(t)), map(mapping) {}
};
} // namespace ib::ad
namespace ib::ad::detail {
// Reachability in both directions prevents an unrelated opaque branch
// from blocking a query. An absent dependency is a genuine zero.
template <class T> auto path(const Nodes<T>& nodes, std::size_t input, std::size_t output) {
  std::vector<unsigned char> live(nodes.size());
  live[input] = 1;
  for (auto i : std::views::iota(std::size_t{}, nodes.size()))
    for (auto p : nodes[i].parents)
      live[i] |= live[p];
  live[output] |= 2;
  for (auto i : std::views::iota(std::size_t{}, nodes.size()) | std::views::reverse)
    if (live[i] & 2)
      for (auto p : nodes[i].parents)
        live[p] |= 2;
  for (auto i : std::views::iota(std::size_t{}, nodes.size()))
    if (live[i] == 3 && nodes[i].stop) {
      auto problem = *nodes[i].stop;
      throw Unavailable(nodes[i].id, *nodes[input].source, problem.reason, problem.element);
    }
  return live;
}
template <class T> using Workspace = std::vector<std::vector<T>>;

// Stream scalar product rules over the original named-axis strides.
// Prefix/suffix products avoid division at zeros. A repeated parent gets
// a contribution from each occurrence, including broadcast reductions.
template <bool Reverse, class T>
void propagate(const Nodes<T>& nodes, std::size_t i, const auto& live, Workspace<T>& work) {
  const auto& op = nodes[i];
  const auto n = op.parents.size();
  if (!n)
    return;
  auto apply = [&](std::size_t j, std::size_t out, std::size_t in, T slope) {
    const auto p = op.parents[j];
    if (live[p] != 3)
      return;
    if constexpr (Reverse)
      work[p][in] += work[i][out] * slope;
    else
      work[i][out] += work[p][in] * slope;
  };
  if (auto* diagonal = std::get_if<std::vector<T>>(&op.rule)) {
    for (auto k : std::views::iota(std::size_t{}, op.values.size()))
      for (auto j : std::views::iota(std::size_t{}, n))
        apply(j, k, k, (*diagonal)[k * n + j]);
    return;
  }
  const auto& plan = std::get<Product>(op.rule);
  if (std::ranges::contains(plan.sizes, 0))
    return;
  Buffer offsets(n);
  std::vector<T> prefix(n + 1, T(1));
  std::size_t out = 0;
  auto loop = [&](this auto&& self, std::size_t level) -> void {
    if (level == plan.sizes.size()) {
      auto x = [&](auto j) { return nodes[op.parents[j]].values[offsets[j]]; };
      for (auto j : std::views::iota(std::size_t{}, n))
        prefix[j + 1] = prefix[j] * x(j);
      T right = 1;
      for (auto j : std::views::iota(std::size_t{}, n) | std::views::reverse) {
        apply(j, out, offsets[j], prefix[j] * right);
        right *= x(j);
      }
    } else {
      const auto size = plan.sizes[level];
      for ([[maybe_unused]] auto k : std::views::iota(std::size_t{}, size)) {
        self(level + 1);
        for (auto j : std::views::iota(std::size_t{}, n))
          offsets[j] += plan.strides[level * n + j];
      }
      for (auto j : std::views::iota(std::size_t{}, n))
        offsets[j] -= size * plan.strides[level * n + j];
    }
    if (level == plan.outputs)
      ++out;
  };
  loop(0);
}
} // namespace ib::ad::detail
export namespace ib::ad {
template <std::floating_point T> class Tape {
  using Op = detail::Operation<T>;
  detail::Nodes<T> nodes_;
  std::vector<Clock<T>> clocks_;
  std::size_t workspace_{};
  template <class A> std::size_t index(Value<A> v) const {
    if (v.owner_ != &nodes_)
      throw std::invalid_argument("Foreign differentiation handle");
    return v.slot_;
  }
  template <class A> Value<A> append(const A& output, Op op) {
    std::size_t count = 1;
    for (auto extent : output.sizes())
      count = tensor::detail::checked_product(count, extent);
    if (count != output.values().size())
      throw std::invalid_argument("Invalid tensor storage");
    if (!std::ranges::all_of(output.values(), [](T x) { return std::isfinite(x); }))
      throw std::domain_error("Non-finite primal");
    op.values = output.values();
    auto result = Value<A>(nodes_, nodes_.size(), output);
    nodes_.push_back(std::move(op));
    return result;
  }
  template <class A> auto source(SourceId id, const A& value) {
    if (std::ranges::any_of(nodes_, [&](const auto& op) { return op.source == id; }))
      throw std::invalid_argument("Duplicate derivative source");
    Op op;
    op.source = id;
    return append(value, std::move(op));
  }
  template <class Plan, class... In> auto product(const In&... values) {
    Op op;
    op.parents = {index(values)...};
    Plan plan;
    auto output = plan.template run<T>(values...);
    op.rule.template emplace<detail::Product>().append(plan, false);
    return append(output, std::move(op));
  }
  template <class Expr, class Producer, class Side, class... In> auto stream(const Side& side, const In&... inputs) {
    using Consumer = typename Expr::OperationType;
    Op op;
    op.parents = {index(inputs)..., index(side)};
    Producer producer;
    producer.prepare(inputs...);
    Consumer consumer;
    std::array<bool, Consumer::rank> bound{};
    consumer.template bind_sizes<0>(producer.sizes, bound);
    consumer.template bind<1>(side, bound);
    auto& p = op.rule.template emplace<detail::Product>();
    p.append(producer, true);
    p.attach(consumer, op.parents.size());
    auto output = tensor::detail::fused<Expr::kernel, Producer, Consumer>(side, inputs...);
    return append(output, std::move(op));
  }
  template <class A> auto lower(Value<A> v) {
    index(v);
    return v;
  }
  template <tensor::detail::Deferred Expr> auto lower(const Expr& expr) {
    if constexpr (Expr::kernel == tensor::Kernel::stream || Expr::kernel == tensor::Kernel::apply_four) {
      const auto& left = std::get<0>(expr.operands);
      using Producer = typename std::remove_cvref_t<decltype(left)>::OperationType;
      return std::apply(
          [&](const auto&... x) { return stream<Expr, Producer>(lower(std::get<1>(expr.operands)), lower(x)...); },
          left.operands);
    } else {
      return std::apply([&](const auto&... x) { return product<typename Expr::OperationType>(lower(x)...); },
                        expr.operands);
    }
  }
  template <bool Reverse, class A, class B>
  auto differentiate(Value<A> input, Value<B> output, const std::conditional_t<Reverse, B, A>& seed) {
    auto src = index(input), dst = index(output);
    if (!nodes_[src].source)
      throw std::invalid_argument("Expected a derivative source");
    auto live = detail::path(nodes_, src, dst);
    const auto start = Reverse ? dst : src, finish = Reverse ? src : dst;
    auto result = [&] {
      if constexpr (Reverse)
        return A(input.shape());
      else
        return B(output.shape());
    }();
    if constexpr (Reverse) {
      if (seed.sizes() != output.sizes())
        throw std::invalid_argument("Wrong adjoint shape");
    } else if (seed.sizes() != input.sizes())
      throw std::invalid_argument("Wrong tangent shape");
    if (seed.values().size() != nodes_[start].values.size() ||
        !std::ranges::all_of(seed.values(), [](T value) { return std::isfinite(value); }))
      throw std::invalid_argument("Invalid derivative seed");
    workspace_ = 0;
    if (live[start] != 3)
      return result;
    detail::Workspace<T> work(nodes_.size());
    std::size_t temporary = 0;
    for (auto i : std::views::iota(std::size_t{}, nodes_.size()))
      if (live[i] == 3) {
        work[i].resize(nodes_[i].values.size());
        workspace_ += work[i].capacity() * sizeof(T);
        if (std::holds_alternative<detail::Product>(nodes_[i].rule)) {
          const auto n = nodes_[i].parents.size();
          temporary = std::max(temporary, n * sizeof(std::size_t) + (n + 1) * sizeof(T));
        }
      }
    workspace_ += temporary + live.capacity() * sizeof(unsigned char) + work.capacity() * sizeof(std::vector<T>);
    std::ranges::copy(seed.values(), work[start].begin());
    for (auto k : std::views::iota(std::size_t{}, nodes_.size())) {
      auto i = Reverse ? nodes_.size() - k - 1 : k;
      if (live[i] == 3)
        detail::propagate<Reverse>(nodes_, i, live, work);
    }
    if (!std::ranges::all_of(work[finish], [](T value) { return std::isfinite(value); }))
      throw std::overflow_error("Non-finite derivative");
    std::ranges::copy(work[finish], result.data());
    return result;
  }

 public:
  Tape() = default;
  Tape(const Tape&) = delete;
  Tape& operator=(const Tape&) = delete;

  template <class... Axes> auto parameter(SourceId id, const tensor::Tensor<T, Axes...>& array) {
    return Parameter<tensor::Tensor<T, Axes...>>{source(id, array)};
  }
  template <class... Axes> auto constant(const tensor::Tensor<T, Axes...>& array) { return append(array, Op{}); }
  Clock<T> time(SourceId id, SceneTime scene, TimeMap map) {
    auto local = map(scene);
    auto value = source(id, tensor::Tensor<T>({}, {T(local.seconds.value())}));
    try {
      clocks_.push_back(Clock<T>(value, scene, map));
    } catch (...) {
      nodes_.pop_back();
      throw;
    }
    return clocks_.back();
  }
  template <tensor::detail::Deferred Expr> auto record(const Expr& expr) {
    // References to existing handles stay valid even if lowering a later
    // sibling fails after an earlier sibling has already been recorded.
    auto size = nodes_.size();
    try {
      return lower(expr);
    } catch (...) {
      nodes_.resize(size);
      throw;
    }
  }
  template <class F, class A, class... More>
    requires(std::same_as<A, More> && ...)
  Value<A> apply(OperationId id, const F& fn, Value<A> first, Value<More>... rest) {
    Op op;
    op.id = id;
    op.parents = {index(first), index(rest)...};
    if (((first.sizes() != rest.sizes()) || ...))
      throw std::invalid_argument("Mismatched elementwise shapes");
    A result(first.shape());
    constexpr auto count = 1 + sizeof...(More);
    constexpr bool known = requires { fn.partials(first.data()[0], rest.data()[0]...); };
    auto& diagonal = std::get<std::vector<T>>(op.rule);
    if constexpr (known)
      diagonal.reserve(tensor::detail::checked_product(result.values().size(), count));
    else
      op.stop = detail::Stop{Event::opaque, 0};
    for (auto i : std::views::iota(std::size_t{}, first.values().size())) {
      result.data()[i] = fn(first.data()[i], rest.data()[i]...);
      if constexpr (requires { fn.event(first.data()[i], rest.data()[i]...); })
        if (auto event = fn.event(first.data()[i], rest.data()[i]...); event && !op.stop)
          op.stop = detail::Stop{*event, i};
      if constexpr (known) {
        if (op.stop)
          continue;
        std::array<T, count> slopes = fn.partials(first.data()[i], rest.data()[i]...);
        for (T slope : slopes) {
          if (!std::isfinite(slope))
            throw std::domain_error("Invalid derivative rule");
          diagonal.push_back(slope);
        }
      }
    }
    return append(result, std::move(op));
  }
  template <class A> Value<A> discontinuity(OperationId id, Event why, Value<A> input) {
    Op op;
    op.id = id;
    op.parents = {index(input)};
    op.stop = detail::Stop{why, 0};
    op.values = input.values();
    input.slot_ = nodes_.size();
    nodes_.push_back(std::move(op));
    return input;
  }
  template <class A, class B> B jvp(Value<B> out, Parameter<A> in, const A& tangent) {
    return differentiate<false>(in.value, out, tangent);
  }
  template <class A, class B> A vjp(Value<B> out, Parameter<A> in, const B& cotangent) {
    return differentiate<true>(in.value, out, cotangent);
  }
  template <class B> B velocity(Value<B> out, const Clock<T>& clock) {
    return differentiate<false>(clock.value, out, tensor::Tensor<T>({}, {T(clock.map.scale.value())}));
  }
  // Shift all recorded scene samples by the same infinitesimal amount.
  template <class B> B velocity(Value<B> out) {
    index(out);
    if (clocks_.empty())
      throw std::invalid_argument("No recorded clock");
    B total(out.shape());
    for (const auto& clock : clocks_) {
      auto term = velocity(out, clock);
      for (auto i : std::views::iota(std::size_t{}, total.values().size()))
        total.data()[i] += term.data()[i];
    }
    return total;
  }
  Usage usage() const {
    Usage result{nodes_.size(), 0, 0, nodes_.capacity() * sizeof(Op) + clocks_.capacity() * sizeof(Clock<T>),
                 workspace_};
    for (const auto& op : nodes_) {
      result.values += op.values.capacity() * sizeof(T);
      result.layout += op.parents.capacity() * sizeof(std::size_t);
      if (auto* p = std::get_if<detail::Product>(&op.rule))
        result.layout += (p->sizes.capacity() + p->strides.capacity()) * sizeof(std::size_t);
      else
        result.partials += std::get<std::vector<T>>(op.rule).capacity() * sizeof(T);
    }
    return result;
  }
};
} // namespace ib::ad
